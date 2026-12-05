// SPDX-License-Identifier: Apache-2.0
//
// macOS: the USB devices of the IORegistry (IOUSBHostDevice nodes) with the
// properties the listing reads, opening none (Python: darwin._usb_devices and
// _iokit_str_prop / _iokit_int_prop). Which of them count is avf_rules'
// (depz_usb_devices). A failure of IOKit: no devices (the reference fails open).
//
// HARDWARE-TESTED 2026-12-04 on a Mac with the DEPZ Clarity CN7U6JFABC (porting.md). Internal; macOS only.
#include "platform/darwin_registry.hpp"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>

#include <vector>

namespace depz::platform {

namespace {

// A property of a registry node, released with its owner.
struct Property {
  CFTypeRef ref = nullptr;
  Property(io_service_t svc, const char *key) {
    CFStringRef k = CFStringCreateWithCString(kCFAllocatorDefault, key, kCFStringEncodingUTF8);
    if (k == nullptr) return;
    ref = IORegistryEntryCreateCFProperty(svc, k, kCFAllocatorDefault, 0);
    CFRelease(k);
  }
  ~Property() {
    if (ref != nullptr) CFRelease(ref);
  }
  Property(const Property &) = delete;
  Property &operator=(const Property &) = delete;
};

// A string property; none when absent, not a string or not convertible. The
// buffer is sized from the string (a USB string is up to 126 UTF-16 units).
std::optional<std::string> str_prop(io_service_t svc, const char *key) {
  Property p(svc, key);
  if (p.ref == nullptr || CFGetTypeID(p.ref) != CFStringGetTypeID()) return std::nullopt;
  const auto s = static_cast<CFStringRef>(p.ref);
  const CFIndex size = CFStringGetMaximumSizeForEncoding(CFStringGetLength(s), kCFStringEncodingUTF8);
  if (size < 0) return std::nullopt;
  std::vector<char> buf(static_cast<size_t>(size) + 1);
  if (!CFStringGetCString(s, buf.data(), size + 1, kCFStringEncodingUTF8)) return std::nullopt;
  return std::string(buf.data());
}

// A number property as a signed 32-bit number (kCFNumberSInt32Type, as the
// reference reads it); none when absent or not a number.
std::optional<int64_t> int_prop(io_service_t svc, const char *key) {
  Property p(svc, key);
  if (p.ref == nullptr || CFGetTypeID(p.ref) != CFNumberGetTypeID()) return std::nullopt;
  int32_t v = 0;
  if (!CFNumberGetValue(static_cast<CFNumberRef>(p.ref), kCFNumberSInt32Type, &v)) return std::nullopt;
  return v;
}

}  // namespace

std::vector<avf::RegistryDevice> registry_usb_devices() {
  std::vector<avf::RegistryDevice> out;
  CFMutableDictionaryRef matching = IOServiceMatching("IOUSBHostDevice");
  if (matching == nullptr) return out;
  io_iterator_t it = 0;
  // (the default main port, 0, as the reference passes it; the call consumes the dictionary)
  if (IOServiceGetMatchingServices(MACH_PORT_NULL, matching, &it) != KERN_SUCCESS) return out;
  while (io_service_t svc = IOIteratorNext(it)) {
    avf::RegistryDevice d;
    d.vid = int_prop(svc, "idVendor");
    d.pid = int_prop(svc, "idProduct");
    d.name = str_prop(svc, "USB Product Name");
    d.usb_serial = str_prop(svc, "USB Serial Number");
    d.location_id = int_prop(svc, "locationID");  // the write lock's key (avf::macos_port)
    out.push_back(std::move(d));
    IOObjectRelease(svc);
  }
  IOObjectRelease(it);
  return out;
}

}  // namespace depz::platform
