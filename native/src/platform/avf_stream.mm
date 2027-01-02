// SPDX-License-Identifier: Apache-2.0
//
// macOS: a camera's capture stream through AVFoundation: see avf_stream.hpp.
// FFmpeg 8.1's libavdevice/avfoundation.m, step by step where the reference
// depends on it (getDevicesWithMediaType, avf_read_header, add_video_device,
// configure_video_device, get_video_config, avf_read_packet); the choices are
// avf_rules'. Compiled with ARC.
#import <AVFoundation/AVFoundation.h>
#include <TargetConditionals.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>
#import <Foundation/Foundation.h>
#include <dispatch/dispatch.h>
#include <dlfcn.h>
#import <objc/runtime.h>

#include <atomic>
#include <cstdio>
#include <memory>

#include "common/abi.hpp"
#include "platform/avf_stream.hpp"
#include "platform/camera_listing.hpp"

#if !__has_feature(objc_arc)
#error "avf_stream.mm is compiled with ARC (-fobjc-arc)"
#endif

using depz::detail::DepzError;
namespace avf = depz::platform::avf;

namespace {

// A retained sample, released with its owner.
struct Sample {
  CMSampleBufferRef ref = nullptr;
  Sample() = default;
  explicit Sample(CMSampleBufferRef r) : ref(r) {
    if (ref != nullptr) CFRetain(ref);
  }
  Sample(Sample &&o) noexcept : ref(o.ref) { o.ref = nullptr; }
  Sample &operator=(Sample &&o) noexcept {
    if (this != &o) {
      reset();
      ref = o.ref;
      o.ref = nullptr;
    }
    return *this;
  }
  Sample(const Sample &) = delete;
  Sample &operator=(const Sample &) = delete;
  ~Sample() { reset(); }
  void reset() {
    if (ref != nullptr) CFRelease(ref);
    ref = nullptr;
  }
};

[[noreturn]] void raise(const avf::Refusal &r) {
  throw DepzError(r.code, r.message, r.details);
}

// The open failed: the refusal says so when another program has the camera (the system tells it without a permission).
[[noreturn]] void raise_open(const avf::Refusal &r, AVCaptureDevice *device) {
  const DepzError refusal(r.code, r.message, r.details);
#if !TARGET_OS_IPHONE
  if (device != nil && device.isInUseByAnotherApplication) throw depz::platform::in_use(refusal);
#else
  (void)device;
#endif
  throw refusal;
}

std::string text(NSString *s) {
  if (s == nil) return std::string();
  const char *utf8 = [s UTF8String];
  return utf8 != nullptr ? std::string(utf8) : std::string();
}

std::string describe(NSError *e) {
  return e != nil ? text(e.localizedDescription) : std::string("unknown error");
}

// AVFoundation takes in the cameras that came, left or restarted from notifications delivered on
// the main thread's run loop alone: a program whose main thread never runs it keeps the list of
// its start. So a listing asked on the main thread runs the loop's waiting work first, without
// waiting for more. Not where the loop runs anyway (an app, or this call came from the loop
// itself): its work must not run inside this call. On another thread nothing can be done here.
// (depz_camera_tools.runloop, for the reference.)
void deliver_device_changes() {
#if !TARGET_OS_IPHONE  // (an app's main loop always runs)
  if (!NSThread.isMainThread) return;
  if (CFStringRef mode = CFRunLoopCopyCurrentMode(CFRunLoopGetMain())) {
    CFRelease(mode);
    return;
  }
  // NSApp by name: the SDK does not link AppKit, and [NSApplication sharedApplication] would make one
  if (void *app = dlsym(RTLD_DEFAULT, "NSApp")) {
    id running = *static_cast<__unsafe_unretained id *>(app);
    if (running != nil && [[running valueForKey:@"running"] boolValue]) return;
  }
  for (int i = 0; i < 100; i++)  // one piece of work a pass; bounded, should work make more work
    if (CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0, true) != kCFRunLoopRunHandledSource) return;
#endif
}

// FFmpeg's getDevicesWithMediaType: the discovery session of the device types
// FFmpeg asks for (its compile-time choice by deployment target, here by the
// running system).
NSArray<AVCaptureDevice *> *devices_of(AVMediaType media) {
  NSMutableArray<AVCaptureDeviceType> *types = [NSMutableArray array];
#if TARGET_OS_IPHONE
  if (![media isEqualToString:AVMediaTypeVideo]) return @[];  // no muxed device there
  [types addObject:AVCaptureDeviceTypeExternal];               // a USB camera; iPads with USB-C alone have them
#else
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
  if ([media isEqualToString:AVMediaTypeVideo]) {
    [types addObject:AVCaptureDeviceTypeBuiltInWideAngleCamera];
    if (@available(macOS 13.0, *)) [types addObject:AVCaptureDeviceTypeDeskViewCamera];
    if (@available(macOS 14.0, *)) {
      [types addObject:AVCaptureDeviceTypeContinuityCamera];
      [types addObject:AVCaptureDeviceTypeExternal];
    } else {
      [types addObject:AVCaptureDeviceTypeExternalUnknown];
    }
  } else {
    if (@available(macOS 14.0, *)) {
      [types addObject:AVCaptureDeviceTypeExternal];
    } else {
      [types addObject:AVCaptureDeviceTypeExternalUnknown];
    }
  }
#pragma clang diagnostic pop
#endif
  AVCaptureDeviceDiscoverySession *s =
      [AVCaptureDeviceDiscoverySession discoverySessionWithDeviceTypes:types
                                                             mediaType:media
                                                              position:AVCaptureDevicePositionUnspecified];
  return s.devices != nil ? s.devices : @[];
}

std::vector<std::string> names_of(NSArray<AVCaptureDevice *> *devices) {
  std::vector<std::string> out;
  for (AVCaptureDevice *d in devices) out.push_back(text(d.localizedName));
  return out;
}

}  // namespace

namespace {

using ReceiverSlot = avf::LatestSlot<Sample>;
ptrdiff_t g_receiver_slot_offset = 0;  // of the receiver class's _slot

// The delegate's one method: every sample into the slot (FFmpeg's AVFFrameReceiver).
void receiver_did_output(id self, SEL, AVCaptureOutput *, CMSampleBufferRef sample, AVCaptureConnection *) {
  ReceiverSlot *slot =
      *reinterpret_cast<ReceiverSlot **>(static_cast<char *>((__bridge void *)self) + g_receiver_slot_offset);
  slot->put(Sample(sample));
}

// The sample delegate's class, made at run time under a name of this image's own. Declared
// with @interface it was one name in two images: libdepz and a program that links the capture
// code itself as well (the parity runner) each registered "DepzAvfReceiver", and the
// Objective-C runtime keeps one of the two ("Class DepzAvfReceiver is implemented in both
// ... This may cause spurious casting failures"). Here each image has its class, once.
Class receiver_class() {
  static Class cls = [] {
    char name[64];
    std::snprintf(name, sizeof name, "DepzAvfReceiver_%p", static_cast<const void *>(&g_receiver_slot_offset));
    Class c = objc_allocateClassPair([NSObject class], name, 0);
    static_assert(alignof(ReceiverSlot *) == 8, "the ivar's alignment below is log2(8)");
    class_addIvar(c, "_slot", sizeof(ReceiverSlot *), 3, @encode(void *));
    Protocol *delegate = @protocol(AVCaptureVideoDataOutputSampleBufferDelegate);
    class_addProtocol(c, delegate);
    const SEL sel = @selector(captureOutput:didOutputSampleBuffer:fromConnection:);
    const objc_method_description m = protocol_getMethodDescription(delegate, sel, NO, YES);
    class_addMethod(c, sel, reinterpret_cast<IMP>(receiver_did_output), m.types);
    objc_registerClassPair(c);
    g_receiver_slot_offset = ivar_getOffset(class_getInstanceVariable(c, "_slot"));
    return c;
  }();
  return cls;
}

id<AVCaptureVideoDataOutputSampleBufferDelegate> make_receiver(ReceiverSlot *slot) {
  id r = [[receiver_class() alloc] init];
  *reinterpret_cast<ReceiverSlot **>(static_cast<char *>((__bridge void *)r) + g_receiver_slot_offset) = slot;
  return r;
}

}  // namespace

namespace depz::platform {

avf::Access camera_authorization(double wait_s) {
  @autoreleasepool {
    const AVAuthorizationStatus st = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo];
    if (st != AVAuthorizationStatusNotDetermined) return static_cast<avf::Access>(static_cast<int>(st));
    auto answer = std::make_shared<std::atomic<int>>(-1);
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    [AVCaptureDevice requestAccessForMediaType:AVMediaTypeVideo
                             completionHandler:^(BOOL granted) {
                               answer->store(granted ? 1 : 0);
                               dispatch_semaphore_signal(done);
                             }];
    const long waited =
        dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, static_cast<int64_t>(wait_s * 1e9)));
    if (waited != 0) return avf::Access::not_determined;
    return answer->load() == 1 ? avf::Access::authorized : avf::Access::prompt_refused;
  }
}

std::vector<std::pair<int, std::string>> avf_video_devices() {
  @autoreleasepool {
    deliver_device_changes();
    return avf::number_devices(names_of(devices_of(AVMediaTypeVideo)), names_of(devices_of(AVMediaTypeMuxed)));
  }
}

std::vector<std::pair<std::string, std::string>> avf_video_device_ids() {
  @autoreleasepool {
    deliver_device_changes();
    std::vector<std::pair<std::string, std::string>> out;
    for (AVCaptureDevice *d in devices_of(AVMediaTypeVideo)) out.emplace_back(text(d.uniqueID), text(d.localizedName));
    for (AVCaptureDevice *d in devices_of(AVMediaTypeMuxed)) out.emplace_back(text(d.uniqueID), text(d.localizedName));
    return out;
  }
}

struct AvfStream::Impl {
  avf::LatestSlot<Sample> slot;
  AVCaptureSession *session = nil;
  AVCaptureDevice *device = nil;
  AVCaptureVideoDataOutput *output = nil;
  id<AVCaptureVideoDataOutputSampleBufferDelegate> receiver = nil;  // make_receiver
  dispatch_queue_t queue = nil;
  id disconnected = nil, failed = nil, interrupted = nil;  // the notification observers
  bool locked = false;

  ~Impl() { shutdown(); }

  void shutdown() {
    @autoreleasepool {
      if (session != nil && session.running) [session stopRunning];
      if (output != nil) [output setSampleBufferDelegate:nil queue:nil];
      if (queue != nil)
        dispatch_sync(queue, ^{
                      });  // no delegate call outlives the slot
      NSNotificationCenter *nc = [NSNotificationCenter defaultCenter];
      if (disconnected != nil) [nc removeObserver:disconnected];
      if (failed != nil) [nc removeObserver:failed];
      if (interrupted != nil) [nc removeObserver:interrupted];
      disconnected = failed = interrupted = nil;
      if (locked && device != nil) [device unlockForConfiguration];
      locked = false;
      receiver = nil;
      output = nil;
      session = nil;
      device = nil;
      queue = nil;
    }
  }
};

namespace {

// The capture format (avf::choose_format: porting.md § "macOS: the capture
// format"), its frame duration, the device kept locked so that the session keeps
// them. Returns the choice: the output's pixel format follows it.
avf::Choice configure(AvfStream::Impl &s, const StreamRequest &r) {
  NSArray<AVCaptureDeviceFormat *> *formats = s.device.formats != nil ? s.device.formats : @[];
  std::vector<avf::Format> fs;
  for (AVCaptureDeviceFormat *f in formats) {
    const CMVideoDimensions d = CMVideoFormatDescriptionGetDimensions(f.formatDescription);
    avf::Format x{
        d.width, d.height, {}, static_cast<uint32_t>(CMFormatDescriptionGetMediaSubType(f.formatDescription))};
    for (AVFrameRateRange *range in f.videoSupportedFrameRateRanges)
      x.ranges.push_back({range.minFrameRate, range.maxFrameRate});
    fs.push_back(std::move(x));
  }
  const avf::Choice c = avf::choose_format(fs, r.width, r.height, r.fps, r.fourcc);
  if (!c.format) raise(avf::mode_refusal(r.os_id, r.width, r.height, r.fps, r.mode_slug));
  if (![s.device lockForConfiguration:nil]) raise(avf::mode_refusal(r.os_id, r.width, r.height, r.fps, r.mode_slug));
  s.locked = true;
  @try {
    s.device.activeFormat = formats[*c.format];
    AVFrameRateRange *range = formats[*c.format].videoSupportedFrameRateRanges[c.range];
    CMTime duration = range.minFrameDuration;
    if (c.inside) {  // at the range's lower end its own duration: 1 / fps may lie a hair outside and is refused then
      duration = CMTimeMakeWithSeconds(1.0 / r.fps, 10000000);
      if (CMTimeCompare(duration, range.maxFrameDuration) > 0) duration = range.maxFrameDuration;
    }
    s.device.activeVideoMinFrameDuration = duration;
    s.device.activeVideoMaxFrameDuration = duration;
  } @catch (NSException *e) {
    raise_open(avf::open_refusal(r.os_id, "the device refused its configuration: " + text(e.reason)), s.device);
  }
  return c;
}

}  // namespace

AvfStream::AvfStream(const StreamRequest &r)
    : impl_(std::make_unique<Impl>()), os_id_(r.os_id), width_(r.width), height_(r.height) {
  // the permission first (Python: DarwinBackend.open_stream, check_camera_access)
  if (auto refused = avf::access_refusal(camera_authorization(), r.os_id)) raise(*refused);
  Impl &s = *impl_;
  std::optional<avf::Refusal> failure;
  @autoreleasepool {
    @try {
      NSArray<AVCaptureDevice *> *video = devices_of(AVMediaTypeVideo);
#if TARGET_OS_IPHONE
      const std::string unique_id = r.os_id.rfind(kAvfPrefix, 0) == 0 ? r.os_id.substr(std::string(kAvfPrefix).size()) : "";
      for (AVCaptureDevice *d in video)
        if (text(d.uniqueID) == unique_id) s.device = d;
      if (s.device == nil)
        throw DepzError(DEPZ_E_CAMERA_NOT_FOUND, "the camera " + r.os_id + " is not attached any more",
                        "{\"os_id\": " + depz::detail::json_string(r.os_id) + "}");
#else
      NSArray<AVCaptureDevice *> *muxed = devices_of(AVMediaTypeMuxed);
      const std::optional<int> index = avf::index_of(r.os_id);
      if (!index || static_cast<NSUInteger>(*index) >= video.count + muxed.count)
        raise(avf::open_refusal(r.os_id, "Invalid device index"));
      const bool is_muxed = static_cast<NSUInteger>(*index) >= video.count;
      s.device =
          is_muxed ? muxed[static_cast<NSUInteger>(*index) - video.count] : video[static_cast<NSUInteger>(*index)];
#endif
      s.session = [[AVCaptureSession alloc] init];
      NSError *error = nil;
      AVCaptureDeviceInput *input = [AVCaptureDeviceInput deviceInputWithDevice:s.device error:&error];
      if (input == nil)
        raise_open(avf::open_refusal(r.os_id, "Failed to create AV capture input device: " + describe(error)), s.device);
      if (![s.session canAddInput:input])
        raise_open(avf::open_refusal(r.os_id, "can't add video input to capture session"), s.device);
      [s.session addInput:input];
#if TARGET_OS_IPHONE
      s.session.sessionPreset = AVCaptureSessionPresetInputPriority;  // the format set below, not one of a preset
      // beside another app on an iPad's screen too (iPadOS stops the camera there otherwise)
      if (s.session.multitaskingCameraAccessSupported) s.session.multitaskingCameraAccessEnabled = YES;
#endif
      s.output = [[AVCaptureVideoDataOutput alloc] init];
      const avf::Choice choice = configure(s, r);
      // a compressed format: the camera's own samples; else the chosen format's pixels (NV12, YUYV)
      if (choice.pixel_format == 0)
        s.output.videoSettings = @{};
      else
        s.output.videoSettings = @{(id)kCVPixelBufferPixelFormatTypeKey : @(choice.pixel_format)};
      s.output.alwaysDiscardsLateVideoFrames = YES;  // FFmpeg's drop_late_frames
      s.receiver = make_receiver(&s.slot);
      s.queue = dispatch_queue_create("ai.depz.avf", DISPATCH_QUEUE_SERIAL);
      [s.output setSampleBufferDelegate:s.receiver queue:s.queue];
      if (![s.session canAddOutput:s.output])
        raise(avf::open_refusal(r.os_id, "can't add video output to capture session"));
      [s.session addOutput:s.output];
      // the camera unplugged, the session failed: the stream's end (FFmpeg never notices)
      avf::LatestSlot<Sample> *slot = &s.slot;
      const std::string os_id = r.os_id;
      NSNotificationCenter *nc = [NSNotificationCenter defaultCenter];
      s.disconnected = [nc addObserverForName:AVCaptureDeviceWasDisconnectedNotification
                                       object:s.device
                                        queue:nil
                                   usingBlock:^(NSNotification *n) {
                                     (void)n;
                                     slot->fail(avf::stopped_refusal(os_id, "the camera was disconnected"));
                                   }];
      s.failed = [nc addObserverForName:AVCaptureSessionRuntimeErrorNotification
                                 object:s.session
                                  queue:nil
                             usingBlock:^(NSNotification *n) {
                               NSError *e = n.userInfo[AVCaptureSessionErrorKey];
                               const std::string which =
                                   e != nil ? " (" + text(e.domain) + " " + std::to_string(e.code) + ")" : "";
                               slot->fail(avf::stopped_refusal(
                                   os_id, "the capture session failed: " + describe(e) + which));
                             }];
#if TARGET_OS_IPHONE
      // no frame comes while the app is off the screen: the stream's end, said at once
      s.interrupted = [nc addObserverForName:AVCaptureSessionWasInterruptedNotification
                                      object:s.session
                                       queue:nil
                                  usingBlock:^(NSNotification *n) {
                                    NSNumber *why = n.userInfo[AVCaptureSessionInterruptionReasonKey];
                                    slot->fail(avf::stopped_refusal(
                                        os_id, "the system took the camera from the app (reason " +
                                                   std::to_string(why.integerValue) +
                                                   (why.integerValue ==
                                                            AVCaptureSessionInterruptionReasonVideoDeviceNotAvailableInBackground
                                                        ? ": the app is not on the screen)"
                                                        : ")")));
                                  }];
#endif
      [s.session startRunning];
    } @catch (NSException *e) {
      failure = avf::open_refusal(r.os_id, text(e.reason));
    }
  }
  if (failure) raise_open(*failure, s.device);
  // FFmpeg's get_video_config: the first sample says what the camera sends; it is not delivered.
  std::optional<avf::Refusal> ended;
  std::optional<Sample> first = s.slot.take(static_cast<int32_t>(avf::kFirstFrameWaitS * 1000), &ended);
  if (!first) raise(ended ? *ended : avf::first_frame_refusal(r.os_id));
  CVImageBufferRef first_image = CMSampleBufferGetImageBuffer(first->ref);
  fourcc_ = avf::detect_fourcc(first_image != nullptr,
                               first_image != nullptr ? CVPixelBufferGetPixelFormatType(first_image) : 0, r.fourcc);
}

AvfStream::~AvfStream() {
  close();
}

void AvfStream::close() {
  if (impl_) impl_->shutdown();
}

std::optional<StreamFrame> AvfStream::next(int32_t timeout_ms) {
  if (!impl_ || impl_->session == nil) throw DepzError(DEPZ_E_INVALID_STATE, "the stream is closed");
  Impl &s = *impl_;
  std::optional<avf::Refusal> ended;
  std::optional<Sample> got = s.slot.take(timeout_ms, &ended);
  if (!got) {
    if (ended) raise(*ended);
    // no notification came (no run loop to post it on, say): the device says it is gone
    if (s.device != nil && !s.device.connected) {
      s.slot.fail(avf::stopped_refusal(os_id_, "the camera was disconnected"));
      raise(avf::stopped_refusal(os_id_, "the camera was disconnected"));
    }
    return std::nullopt;
  }
  StreamFrame f;
  CMSampleTimingInfo timing;
  CMItemCount count = 0;
  if (CMSampleBufferGetOutputSampleTimingInfoArray(got->ref, 1, &timing, &count) == noErr) {
    const CMTime &t = timing.presentationTimeStamp;
    if (const auto us = avf::pts_us(t.value, t.timescale, (t.flags & kCMTimeFlags_Valid) != 0)) f.ts_ns = *us * 1000;
  }
  CVImageBufferRef image = CMSampleBufferGetImageBuffer(got->ref);
  CMBlockBufferRef block = CMSampleBufferGetDataBuffer(got->ref);
  if (image != nullptr) {
    // the rows without their padding (av_image_copy_to_buffer, align 1): YUYV, or NV12's two planes
    const bool nv12 = fourcc_ == "NV12";
    if (CVPixelBufferIsPlanar(image) != (nv12 ? YES : NO) || (nv12 && CVPixelBufferGetPlaneCount(image) != 2) ||
        CVPixelBufferLockBaseAddress(image, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess) {
      f.error = true;  // not the format the stream delivers: dropped (empty payload)
      return f;
    }
    const size_t w = CVPixelBufferGetWidth(image), h = CVPixelBufferGetHeight(image);
    if (nv12)
      f.payload = avf::pack_nv12(static_cast<const uint8_t *>(CVPixelBufferGetBaseAddressOfPlane(image, 0)),
                                 CVPixelBufferGetBytesPerRowOfPlane(image, 0),
                                 static_cast<const uint8_t *>(CVPixelBufferGetBaseAddressOfPlane(image, 1)),
                                 CVPixelBufferGetBytesPerRowOfPlane(image, 1), w, h);
    else
      f.payload = avf::pack_rows(static_cast<const uint8_t *>(CVPixelBufferGetBaseAddress(image)),
                                 CVPixelBufferGetBytesPerRow(image), w * 2, h);
    CVPixelBufferUnlockBaseAddress(image, kCVPixelBufferLock_ReadOnly);
  } else if (block != nullptr) {
    // the camera's own sample (capture_raw_data): its bytes untouched
    const size_t n = CMBlockBufferGetDataLength(block);
    f.payload.resize(n);
    if (n > 0 && CMBlockBufferCopyDataBytes(block, 0, n, f.payload.data()) != kCMBlockBufferNoErr)
      raise(avf::stopped_refusal(os_id_, "a sample's data could not be read"));
  } else {
    raise(avf::stopped_refusal(os_id_, "a sample without data"));
  }
  return f;
}

}  // namespace depz::platform
