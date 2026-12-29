// SPDX-License-Identifier: Apache-2.0
//
// macOS capture, the rules without the system (open, 2026-12-04): what FFmpeg's
// avfoundation demuxer (libavdevice/avfoundation.m, FFmpeg 8.1: PyAV's) does for
// the reference's DarwinBackend, and the capture format both choose themselves
// (choose_format), in plain C++ so that every system's build and tests check it;
// the Objective-C++ layer (avf_stream.mm) only asks AVFoundation and hands the
// answers to these functions.
//
// Internal: never installed.
#pragma once

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <depz/depz.h>

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

namespace depz::platform::avf {

// A refusal as the reference raises it: DepzError(code, message, details).
struct Refusal {
  depz_status code;
  std::string message, details;
};

// The capture devices as FFmpeg numbers them: the video devices of the
// discovery session first (index = position), then the muxed devices after them
// (index = video count + position). Screens come after both and are never
// listed (no DEPZ camera is one). Each name: AVCaptureDevice.localizedName.
std::vector<std::pair<int, std::string>> number_devices(const std::vector<std::string> &video,
                                                        const std::vector<std::string> &muxed);

// The os_id of device index i ("<i>:none": video i, no audio), and back: the
// index FFmpeg reads from the video part ("%d" of the text before ':'); none for
// text that does not start with a number.
std::string os_id_of(int index);
std::optional<int> index_of(const std::string &os_id);

// One of a device's formats: its media subtype (CMFormatDescriptionGetMediaSubType),
// its size and its frame-rate ranges (fps).
struct Range {
  double min_fps = 0, max_fps = 0;
};
struct Format {
  int32_t width = 0, height = 0;
  std::vector<Range> ranges;
  uint32_t subtype = 0;
};

// The media subtypes the rule knows (four-character codes).
inline constexpr uint32_t kSubtypeJpeg = 0x6a706567;  // 'jpeg': compressed JPEG samples
inline constexpr uint32_t kSubtypeDmb1 = 0x646d6231;  // 'dmb1': compressed (UVC MJPEG)
inline constexpr uint32_t kSubtype420v = 0x34323076;  // '420v': MJPEG decoded by macOS, NV12 (video range)
inline constexpr uint32_t kSubtype420f = 0x34323066;  // '420f': the same, full range
inline constexpr uint32_t kSubtypeYuvs = 0x79757673;  // 'yuvs': YUYV as the camera sends it
inline constexpr uint32_t kSubtype2vuy = 0x32767579;  // '2vuy': UYVY

#if defined(__APPLE__) && TARGET_OS_IPHONE
inline constexpr bool kIos = true;
#else
inline constexpr bool kIos = false;
#endif

// The format a mode is captured in (contracts/sdk/porting.md § "macOS: the
// capture format"; the reference's DarwinBackend makes the same choice through
// pyobjc). Candidates: the formats of exactly width x height (0 x 0: any size)
// with a frame-rate range whose maximum is within 0.01 of fps; the range is
// always the chosen format's own (FFmpeg instead takes the LAST format of the
// size and may borrow another format's range: the 5 fps of 2560x720 on a Mac).
// An MJPG mode: the first candidate whose subtype is 'jpeg' or 'dmb1' (the
// camera's own samples), else '420v', else '420f' (NV12); a YUYV mode: 'yuvs',
// else '2vuy' (asked as 'yuvs'). No fallback to another fourcc; no candidate:
// none (mode_not_offered). The frame duration (minimum = maximum): the range's
// minFrameDuration.
struct Choice {
  std::optional<size_t> format;
  size_t range = 0;           // in the chosen format's ranges
  std::string delivers;       // "MJPG", "NV12", "YUYV"
  uint32_t pixel_format = 0;  // the output's pixel format ('420v', 'yuvs'); 0: the camera's own samples
  bool inside = false;        // ios: fps lies inside the range, below its maximum: the frame duration is 1 / fps
};
// ios: iPadOS names a format by the pixels it hands out, never 'jpeg' or 'yuvs': the camera's MJPG modes are
// '420f' and its YUYV modes '420v' there (seen on an iPad, 2026-12): an MJPG mode takes '420f' before '420v',
// a YUYV mode '420v' last (delivered as NV12). It also gives a size's rates as one range (a fast Varius: 30 to 60,
// seen on an iPad, 2026-12-28): with no range that ends at fps, the first one fps lies in (Choice::inside).
Choice choose_format(const std::vector<Format> &formats, int32_t width, int32_t height, double fps,
                     const std::string &mode_fourcc, bool ios = kIos);

// The format the camera sends, from the first sample: a sample without an
// image buffer is the camera's own compressed MJPEG (the mode's fourcc); an
// image buffer of '420v' / '420f' is the MJPEG macOS decoded ("NV12"); any
// other image buffer is YUYV.
std::string detect_fourcc(bool has_image_buffer, uint32_t pixel_format, const std::string &mode_fourcc);

// The wire format the timing model knows a delivered format by: NV12 went over
// USB as MJPEG (macOS decoded it).
std::string wire_fourcc(const std::string &delivered);

// A sample's presentation time in µs (FFmpeg: av_rescale_q(value, 1/timescale,
// 1/1000000), rounded to the nearest, halves away from zero); none for a time
// that is not valid or a timescale that is not positive (the packet then has no
// pts: skipped and counted).
std::optional<int64_t> pts_us(int64_t value, int32_t timescale, bool valid);

// An uncompressed frame's rows packed without their padding (FFmpeg's
// av_image_copy_to_buffer, align 1): height rows of row_bytes from base, each
// bytes_per_row apart.
std::string pack_rows(const uint8_t *base, size_t bytes_per_row, size_t row_bytes, size_t height);

// The pixel formats asked of AVFoundation: kCVPixelFormatType_422YpCbCr8_yuvs
// ('yuvs') for YUYV, kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange ('420v') for NV12.
inline constexpr uint32_t kPixelFormatYuvs = kSubtypeYuvs;
inline constexpr uint32_t kPixelFormat420v = kSubtype420v;

// An NV12 frame packed without padding: the Y plane (height rows of width bytes),
// then the interleaved CbCr plane (height / 2 rows of width bytes).
std::string pack_nv12(const uint8_t *y, size_t y_bytes_per_row, const uint8_t *uv, size_t uv_bytes_per_row,
                      size_t width, size_t height);

// USB ids as the listing gives them: four lower-case hex digits of the low 16 bits.
std::string usb_hex(int64_t id);

// One IOUSBHostDevice of the IORegistry as its properties read ("idVendor",
// "idProduct", "USB Product Name", "USB Serial Number"; none: absent or of
// another type), and what the listing takes of it (Python: darwin._usb_devices):
// the devices of the DEPZ vendor id only, the ids as usb_hex.
struct RegistryDevice {
  std::optional<int64_t> vid, pid;
  std::optional<std::string> name, usb_serial;
  std::optional<int64_t> location_id;  // IOKit "locationID"
};
struct UsbFacts {
  std::optional<std::string> name, usb_serial, vid, pid;
  std::optional<std::string> usb_port;  // the locationID as "0x%08x" (depz_camera_metadata_codec._camlock.macos_port)
};
// The port of a macOS USB device: its locationID as "0x" + 8 lower-case hex digits.
std::string macos_port(int64_t location_id);
std::vector<UsbFacts> depz_usb_devices(const std::vector<RegistryDevice> &registry, const std::string &depz_vid);

// The USB port (macos_port) a USB camera's AVCaptureDevice.uniqueID carries: macOS's
// UVC driver writes it as "0x" + the locationID (8 hex digits) + the vendor and
// product ids (4 each), "0x142000001bcf2c99"; none for another form (a built-in,
// Continuity or virtual camera). Python: darwin._port_of_unique_id.
std::optional<std::string> port_of_unique_id(const std::string &unique_id);

// The capture device on the USB port usb_port (compared without letter case), of
// devices: each (uniqueID, localizedName) in FFmpeg's numbering (number_devices:
// the video devices, then the muxed ones): its os_id (os_id_of its index) and its
// name; none when none is. Python: DarwinBackend.video_device_on_port (which finds
// FFmpeg's index by the name; the library opens a device by its index).
struct DeviceOnPort {
  std::string os_id, name;
};
std::optional<DeviceOnPort> device_on_port(const std::vector<std::pair<std::string, std::string>> &devices,
                                           const std::string &usb_port);

// The USB device the camera controls and the extension unit talk to (Python:
// darwin._UvcTransport._find_depz_service): of the IOUSBHostDevice nodes in
// registry order, each with the serial its product string parses to (none: not
// a DEPZ camera's name), the one whose serial is the camera's; with no serial
// asked, the first DEPZ camera (ambiguous is set when there are several: the
// binding is then ambiguous). A serial asked and not attached, or no DEPZ
// camera at all: camera_not_found.
struct Pick {
  std::optional<size_t> index;
  std::optional<Refusal> refused;
  bool ambiguous = false;
};
Pick pick_usb_device(const std::vector<std::optional<std::string>> &parsed_serials,
                     const std::optional<std::string> &serial);

// A UVC class request on the default control pipe (Python: darwin._UvcTransport.control):
// wValue = selector << 8, wIndex = entity << 8 | interface (UVC 1.1 section 4.2).
inline constexpr uint8_t kUvcGet = 0xA1, kUvcSet = 0x21, kGetCur = 0x81, kSetCur = 0x01;
inline constexpr uint16_t uvc_wvalue(uint8_t selector) {
  return static_cast<uint16_t>(selector << 8);
}
inline constexpr uint16_t uvc_windex(uint8_t entity, uint8_t interface) {
  return static_cast<uint16_t>((entity << 8) | interface);
}

// ---- the choices the reference makes (one constant each) -------------------

// How long the first open waits for the person to answer macOS's camera
// permission prompt (Python: darwin.ACCESS_WAIT_S).
inline constexpr double kAccessWaitS = 30.0;
// How long an open waits for the camera's first sample (Python:
// darwin.FIRST_FRAME_WAIT_S; FFmpeg's own wait has no limit).
inline constexpr double kFirstFrameWaitS = 5.0;

// AVAuthorizationStatus, and prompt_refused (not one of its values): not
// determined before, and the request made now was refused - the person
// declined the prompt, or macOS could not show it (no window session, e.g.
// ssh). Python: darwin._AUTH_PROMPT_REFUSED.
enum class Access : int { prompt_refused = -1, not_determined = 0, restricted = 1, denied = 2, authorized = 3 };

// The camera permission (Python: darwin.check_camera_access): none when this
// program may use the camera, else camera_permission_denied (reason
// "macos_privacy", status "denied" / "restricted" / "prompt_refused" /
// "not_determined").
// ios: its own words, reason "ios_privacy".
std::optional<Refusal> access_refusal(Access status, const std::string &os_id, double wait_s = kAccessWaitS,
                                      bool ios = kIos);
// FFmpeg's EINVAL of configure_video_device (Python: DarwinBackend.open_stream):
// mode_not_offered (details os_id, mode).
Refusal mode_refusal(const std::string &os_id, int32_t width, int32_t height, double fps, const std::string &mode_slug);
// No first sample in time: no_frames (reason "no_first_frame").
Refusal first_frame_refusal(const std::string &os_id, double wait_s = kFirstFrameWaitS);
// Any other failure of the open (FFmpeg's EIO: no such device index, the input
// or output not added, ...): camera_busy after the one attempt (Python:
// PlatformBackend.open_stream). why: what the system said.
Refusal open_refusal(const std::string &os_id, const std::string &why);
// The camera unplugged or the capture session failed while streaming:
// capture_stopped (details os_id). Native only: FFmpeg never notices (porting.md).
Refusal stopped_refusal(const std::string &os_id, const std::string &why);

// The newest sample only (FFmpeg's current_frame: a sample replaces the one
// not yet read), and the stream's end. T: the system's sample handle (a
// retained CMSampleBufferRef in a small owner), plain data in the tests.
template <class T>
class LatestSlot {
 public:
  // A new sample; the one not taken yet is dropped. Counts every sample.
  void put(T v) {
    std::lock_guard<std::mutex> lock(mu_);
    if (stop_) return;
    cur_ = std::move(v);
    captured_++;
    cv_.notify_all();
  }
  // The stream ended (unplugged, failed): wakes a waiting take. The first reason stays.
  void fail(Refusal why) {
    std::lock_guard<std::mutex> lock(mu_);
    if (!stop_) stop_ = std::move(why);
    cv_.notify_all();
  }
  // The newest sample, waiting up to timeout_ms; none within the time. A sample
  // left before the end is still handed over; after it, the end's refusal.
  std::optional<T> take(int32_t timeout_ms, std::optional<Refusal> *ended = nullptr) {
    std::unique_lock<std::mutex> lock(mu_);
    cv_.wait_for(lock, std::chrono::milliseconds(timeout_ms < 0 ? 0 : timeout_ms),
                 [&] { return cur_.has_value() || stop_.has_value(); });
    if (cur_) {
      std::optional<T> v = std::move(cur_);
      cur_.reset();
      return v;
    }
    if (ended != nullptr) *ended = stop_;
    return std::nullopt;
  }
  int64_t captured() const {
    std::lock_guard<std::mutex> lock(mu_);
    return captured_;
  }

 private:
  mutable std::mutex mu_;
  std::condition_variable cv_;
  std::optional<T> cur_;
  std::optional<Refusal> stop_;
  int64_t captured_ = 0;
};

}  // namespace depz::platform::avf
