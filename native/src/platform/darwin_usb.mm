// SPDX-License-Identifier: Apache-2.0
//
// macOS: UVC class requests through IOUSBHost: see darwin_usb.hpp. Python:
// darwin._UvcTransport (_find_depz_service, control, close). Compiled with ARC.
//
// HARDWARE-TESTED 2026-12-04 on a Mac with the DEPZ Clarity CN7U6JFABC (porting.md).
#import <Foundation/Foundation.h>
#import <IOKit/IOKitLib.h>
#import <IOUSBHost/IOUSBHost.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

#include "common/abi.hpp"
#include "platform/avf_rules.hpp"
#include "platform/darwin_controls.hpp"
#include "platform/darwin_usb.hpp"
#include "platform/request_gate.hpp"
#include "platform/shared_open.hpp"

#if !__has_feature(objc_arc)
#error "darwin_usb.mm is compiled with ARC (-fobjc-arc)"
#endif

using depz::detail::DepzError;
namespace avf = depz::platform::avf;

namespace depz::platform {

namespace {

struct OpenDevice {
  IOUSBHostDevice *device = nil;
  ~OpenDevice() {
    @autoreleasepool {
      [device destroy];
    }
  }
};

SharedOpen<OpenDevice> &open_devices() {
  static auto *const all = new SharedOpen<OpenDevice>;  // a stream may close after main
  return *all;
}

std::optional<std::string> port_of(io_service_t svc) {
  CFTypeRef v = IORegistryEntryCreateCFProperty(svc, CFSTR("locationID"), kCFAllocatorDefault, 0);
  if (v == nullptr) return std::nullopt;
  int64_t location = 0;
  const bool ok = CFGetTypeID(v) == CFNumberGetTypeID() &&
                  CFNumberGetValue(static_cast<CFNumberRef>(v), kCFNumberSInt64Type, &location);
  CFRelease(v);
  if (!ok) return std::nullopt;
  return avf::macos_port(location);
}

std::optional<std::string> product_of(io_service_t svc) {
  CFTypeRef v = IORegistryEntryCreateCFProperty(svc, CFSTR("USB Product Name"), kCFAllocatorDefault, 0);
  if (v == nullptr) return std::nullopt;
  std::optional<std::string> out;
  if (CFGetTypeID(v) == CFStringGetTypeID()) {
    NSString *s = (__bridge NSString *)v;
    if (const char *c = [s UTF8String]) out = std::string(c);
  }
  CFRelease(v);
  return out;
}

}  // namespace

struct DarwinUsb::Impl {
  std::shared_ptr<OpenDevice> open;
  RequestGate *gate = nullptr;
};

DarwinUsb::DarwinUsb(const std::optional<std::string> &serial, const SerialOf &serial_of,
                     const std::optional<std::string> &usb_port)
    : impl_(std::make_unique<Impl>()) {
  @autoreleasepool {
    CFMutableDictionaryRef matching = IOServiceMatching("IOUSBHostDevice");
    if (matching == nullptr) throw DepzError(DEPZ_E_CAMERA_NOT_FOUND, "no DEPZ camera found among USB devices");
    io_iterator_t it = 0;
    if (IOServiceGetMatchingServices(MACH_PORT_NULL, matching, &it) != KERN_SUCCESS)
      throw DepzError(DEPZ_E_CAMERA_NOT_FOUND, "no DEPZ camera found among USB devices");
    std::vector<io_service_t> services;
    std::vector<std::optional<std::string>> products, serials;
    while (io_service_t svc = IOIteratorNext(it)) {
      services.push_back(svc);
      products.push_back(product_of(svc));
      serials.push_back(products.back() && (!usb_port || port_of(svc) == usb_port) ? serial_of(*products.back())
                                                                                   : std::nullopt);
    }
    IOObjectRelease(it);
    const avf::Pick pick = avf::pick_usb_device(serials, serial);
    io_service_t chosen = pick.index ? services[*pick.index] : 0;
    for (io_service_t s : services)
      if (s != chosen) IOObjectRelease(s);
    if (pick.refused) throw DepzError(pick.refused->code, pick.refused->message, pick.refused->details);
    product_ = products[*pick.index].value_or("");
    uint64_t entry = 0;  // of this attachment: another one after a replug
    IORegistryEntryGetRegistryEntryID(chosen, &entry);
    impl_->gate = &request_gate(port_of(chosen).value_or(""));
    try {
      impl_->open = open_devices().take(entry, [&] {
        auto open = std::make_unique<OpenDevice>();
        NSError *error = nil;
        // no capture (no IOUSBHostObjectInitOptionsDeviceCapture): beside the running stream
        open->device = [[IOUSBHostDevice alloc] initWithIOService:chosen queue:nil error:&error interestHandler:nil];
        if (open->device == nil)
          throw DepzError(DEPZ_E_IO_ERROR,
                          "IOUSBHostDevice open failed for " + depz::detail::json_string(product_) + " (" +
                              std::string(error != nil ? [error.localizedDescription UTF8String] : "unknown error") +
                              ")",
                          "{\"name\": " + depz::detail::json_string(product_) + "}");
        return open;
      });
    } catch (...) {
      IOObjectRelease(chosen);
      throw;
    }
    IOObjectRelease(chosen);
  }
}

DarwinUsb::~DarwinUsb() {
  close();
}

void DarwinUsb::close() {
  if (impl_) impl_->open.reset();
}

bool DarwinUsb::control(uint8_t bm_request_type, uint8_t b_request, uint16_t w_value, uint16_t w_index,
                        std::string &data, uint16_t size) {
  if (!impl_ || !impl_->open) return false;
  std::lock_guard<RequestGate> one(*impl_->gate);
  return send(bm_request_type, b_request, w_value, w_index, data, size);
}

bool DarwinUsb::send(uint8_t bm_request_type, uint8_t b_request, uint16_t w_value, uint16_t w_index, std::string &data,
                     uint16_t size, double timeout_s) {
  if (!impl_ || !impl_->open) return false;
  IOUSBHostDevice *const device = impl_->open->device;
  @autoreleasepool {
    IOUSBDeviceRequest req;
    req.bmRequestType = bm_request_type;
    req.bRequest = b_request;
    req.wValue = w_value;
    req.wIndex = w_index;
    req.wLength = size;
    NSMutableData *buf = [NSMutableData dataWithLength:size];
    if (bm_request_type == avf::kUvcSet)
      std::memcpy(buf.mutableBytes, data.data(), std::min<size_t>(data.size(), size));
    NSUInteger transferred = 0;
    NSError *error = nil;
    const BOOL ok = timeout_s > 0 ? [device sendDeviceRequest:req
                                                         data:buf
                                             bytesTransferred:&transferred
                                            completionTimeout:timeout_s
                                                        error:&error]
                                  : [device sendDeviceRequest:req data:buf bytesTransferred:&transferred error:&error];
    if (!ok) return false;
    data = usb_control_answer(bm_request_type, data, static_cast<const char *>(buf.bytes), buf.length, transferred);
    return true;
  }
}

}  // namespace depz::platform
