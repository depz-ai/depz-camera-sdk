// SPDX-License-Identifier: Apache-2.0
//
// The attached DEPZ cameras from each system's raw facts (camera_listing.hpp):
// the reference's platform.base.match_usb_device and the list_cameras of
// platform.linux / .windows / .darwin, which contracts/cameras/listing.json
// pins (parity family camera-listing).
#include "camera_listing.hpp"

#include "platform/camera_link.hpp"
#include "platform/stand_in_camera.hpp"

#include <cstdlib>
#include <string_view>

#include "cameras/name_rule.hpp"
#include "common/abi.hpp"
#include "common/u8path.hpp"
#if defined(_WIN32)
#include "platform/windows_enum.hpp"
#elif defined(__APPLE__)
#include <TargetConditionals.h>

#include "platform/avf_stream.hpp"
#if !TARGET_OS_IPHONE
#include "platform/darwin_registry.hpp"
#endif
#endif

#if defined(__linux__)
#include <unistd.h>

#include "platform/usbfs.hpp"
#endif

namespace depz::platform {

namespace cam = depz::cameras;

namespace {

bool is_ascii(std::string_view s) {
  for (char c : s)
    if (static_cast<unsigned char>(c) >= 0x80) return false;
  return true;
}

// The word of a camera's name that is its USB serial number, in lower case:
// "<serial>-<F>-<N>-<V>-<crc>" of a name of the scheme, the serial of an old
// camera (camera_identity), else the last word. Python:
// platform.base._serial_number_word.
std::string serial_number_word(const std::string &name) {
  const cam::NameReading today = cam::read_name(name);
  if (today.status == "ok" && today.serial_word && today.crc)
    return cam::lower_text(*today.serial_word + "-" + *today.crc);
  const cam::CameraIdentity ident = cam::camera_identity(std::nullopt, std::nullopt, std::nullopt, name);
  if (ident.kind == "legacy" && ident.serial) return cam::lower_text(*ident.serial);
  const std::string_view s = cam::strip_text(name);
  const size_t space = s.rfind(' ');
  return cam::lower_text(space == std::string_view::npos ? s : s.substr(space + 1));
}

// The bare serial, in lower case, of a USB serial number or of a name's word
// that is one. Python: platform.base._bare_serial.
std::string bare_serial(const std::optional<std::string> &word) {
  return cam::lower_text(cam::split_serial_word(cam::strip_text(word.value_or(""))).serial);
}

bool starts_with(const std::string &s, const std::string &prefix) { return s.compare(0, prefix.size(), prefix) == 0; }

// The listed camera of a USB device's strings (platform.base.listed_device),
// none when it is no DEPZ camera (camera_identity kind "unknown").
std::optional<ListedCamera> identify(const std::optional<std::string> &interface_string,
                                     const std::optional<std::string> &product_string,
                                     const std::optional<std::string> &usb_serial,
                                     const std::optional<std::string> &vid, const std::optional<std::string> &pid) {
  const cam::CameraIdentity ident = cam::camera_identity(vid, pid, interface_string, product_string, usb_serial);
  if (ident.kind == "unknown") return std::nullopt;
  ListedCamera c;
  c.name = ident.display_name.value_or("");
  c.serial = ident.serial.value_or("");
  c.label = ident.name;
  c.usb_serial = usb_serial;
  c.vid = vid;
  c.pid = pid;
  return c;
}

// Windows and macOS: a capture known by its name, with the USB device that is its.
std::optional<ListedCamera> identify_named(const std::string &reported, const std::vector<UsbDescriptor> &usb) {
  UsbDescriptor d = match_usb_device(reported, usb).value_or(UsbDescriptor{reported, {}, {}, {}, {}});
  const std::string label = d.name && !d.name->empty() ? *d.name : reported;
  auto c = identify(std::nullopt, label, d.usb_serial, d.vid, d.pid);
  if (c) c->usb_port = d.usb_port;  // the write lock's key, as the reference's VideoDeviceInfo.usb_port
  return c;
}

}  // namespace

std::optional<UsbDescriptor> match_usb_device(const std::string &reported, const std::vector<UsbDescriptor> &devices) {
  const std::string_view stripped = cam::strip_text(reported);
  if (stripped.empty()) return std::nullopt;
  const std::string word = serial_number_word(reported);
  std::vector<const UsbDescriptor *> same;
  for (const UsbDescriptor &d : devices)
    if (d.usb_serial && !d.usb_serial->empty() && cam::lower_text(cam::strip_text(*d.usb_serial)) == word)
      same.push_back(&d);
  if (same.size() == 1) return *same[0];
  if (same.empty() && stripped.find(' ') != std::string_view::npos && is_ascii(word)) {
    const std::string serial = bare_serial(word);
    for (const UsbDescriptor &d : devices)
      if (d.usb_serial && !d.usb_serial->empty() && !serial.empty() && bare_serial(d.usb_serial) == serial)
        same.push_back(&d);
    if (same.size() == 1) return *same[0];
  }
  if (!same.empty()) return std::nullopt;
  std::vector<const UsbDescriptor *> hits, exact;
  for (const UsbDescriptor &d : devices)
    if (d.name && !d.name->empty() && starts_with(*d.name, reported)) {
      hits.push_back(&d);
      if (*d.name == reported) exact.push_back(&d);
    }
  if (exact.size() == 1) return *exact[0];
  if (hits.size() == 1 && exact.empty()) return *hits[0];
  return std::nullopt;
}

std::vector<ListedCamera> list_linux(const LinuxFacts &facts) {
  std::vector<ListedCamera> out;
  for (size_t i = 0; i < facts.devices.size(); i++) {
    const UsbVideoDevice &d = facts.devices[i];
    if (!d.label()) continue;
    auto c = identify(d.interface, d.product, d.usb_serial, d.vid, d.pid);
    if (!c) continue;
    c->os_id = d.os_id;
    c->device = d.os_id;
    c->usb_port = d.usb_port;
    if (i < facts.accessible.size()) c->accessible = facts.accessible[i];
    out.push_back(std::move(*c));
  }
  return out;
}

std::vector<ListedCamera> list_windows(const NamedCaptureFacts &facts) {
  std::vector<ListedCamera> out;
  std::vector<std::string> seen;  // the names so far: the n-th capture of a name
  for (size_t position = 0; position < facts.captures.size(); position++) {
    const std::string &name = facts.captures[position].name;
    size_t name_index = 0;
    for (const std::string &s : seen) name_index += s == name ? 1 : 0;
    seen.push_back(name);
    auto c = identify_named(name, facts.usb_devices);
    if (!c) continue;
    // the reference's _encode_os_id: ffmpeg's dshow input binds on the name as it is
    c->os_id = std::to_string(position) + "\x1f" + std::to_string(name_index) + "\x1f" + name;
    c->device = name;
    out.push_back(std::move(*c));
  }
  return out;
}

std::vector<ListedCamera> list_macos(const NamedCaptureFacts &facts) {
  std::vector<ListedCamera> out;
  for (const NamedCapture &n : facts.captures) {
    auto c = identify_named(n.name, facts.usb_devices);
    if (!c) continue;
    c->os_id = std::to_string(n.index) + ":none";
    c->device = c->os_id;
    out.push_back(std::move(*c));
  }
  return out;
}

std::vector<ListedCamera> list_ios(const std::vector<std::pair<std::string, std::string>> &devices,
                                   const std::string &prefix) {
  std::vector<ListedCamera> out;
  for (const auto &[unique_id, name] : devices) {
    auto c = identify_named(name, {});
    if (!c) continue;
    c->os_id = prefix + unique_id;
    c->device = name;
    out.push_back(std::move(*c));
  }
  return out;
}

NamedCaptureFacts macos_listing_facts(const std::vector<std::pair<int, std::string>> &devices,
                                      const std::vector<avf::RegistryDevice> &registry) {
  NamedCaptureFacts f;
  for (const auto &[index, name] : devices) f.captures.push_back({name, index});
  for (const avf::UsbFacts &u : avf::depz_usb_devices(registry, "1bcf"))  // depz_camera_metadata_codec.codec.DEPZ_VID
    f.usb_devices.push_back({u.name, u.usb_serial, u.vid, u.pid, u.usb_port});
  return f;
}

const char *to_c(const ListedCamera &c, depz_attached_camera_t &out) {
  using depz::detail::copy_whole;
  out = depz_attached_camera_t{};
  out.struct_size = sizeof out;
  if (!copy_whole(out.name, sizeof out.name, c.name)) return "name";
  if (!copy_whole(out.serial, sizeof out.serial, c.serial)) return "serial";
  if (!copy_whole(out.device, sizeof out.device, c.device)) return "device";
  if (!copy_whole(out.os_id, sizeof out.os_id, c.os_id)) return "os_id";
  out.accessible = c.accessible ? (*c.accessible ? 1 : 0) : -1;
  out.app_provided = c.app_provided ? 1 : 0;
  return nullptr;
}

bool devices_blocked() {
  const char *v = depz::u8::getenv("DEPZ_TEST_NO_DEVICES");
  return v != nullptr && *v != '\0' && std::string_view(v) != "0";
}

void refuse_if_devices_blocked(const std::string &what) {
  if (!devices_blocked()) return;
  throw depz::detail::DepzError(DEPZ_E_CAMERA_PERMISSION_DENIED,
                                "tests outside `-m hardware` may not open a camera or USB device (" + what +
                                    "): DEPZ_TEST_NO_DEVICES is set (the root conftest.py's block)",
                                "{}");
}

std::optional<ListedCamera> listed_usb_device(const std::optional<std::string> &interface,
                                              const std::optional<std::string> &product,
                                              const std::optional<std::string> &usb_serial,
                                              const std::optional<std::string> &vid,
                                              const std::optional<std::string> &pid, const std::string &os_id,
                                              const std::optional<std::string> &port) {
  const cam::CameraIdentity ident = cam::camera_identity(vid, pid, interface, product, usb_serial);
  if (ident.kind == "unknown") return std::nullopt;
  ListedCamera c;
  c.os_id = os_id;
  c.device = os_id;
  c.name = ident.display_name.value_or("");
  c.serial = ident.serial.value_or("");
  c.label = ident.name;
  c.usb_serial = usb_serial;
  c.vid = vid;
  c.pid = pid;
  c.usb_port = port;
  return c;
}

namespace {

// The system's own capture devices (list_attached without the test switches).
std::vector<ListedCamera> list_system(bool usbfs, [[maybe_unused]] const char *sysfs_root);

}  // namespace

std::vector<ListedCamera> list_attached(bool usbfs) {
  // TESTS ONLY (DEPZ_TEST_STAND_IN_CAMERA, stand_in_camera.hpp): the stand-in camera alone,
  // also while DEPZ_TEST_NO_DEVICES blocks the real ones (it is none)
  if (std::optional<StandInCamera> stand_in = stand_in_camera()) return {std::move(stand_in->listed)};
  // DEPZ_TEST_SYSFS_ROOT: a test's own sysfs tree (a stand-in camera); unset: /sys
  const char *root = depz::u8::getenv("DEPZ_TEST_SYSFS_ROOT");
  const bool stand_in = root != nullptr && *root != '\0';
#if defined(__linux__)
  if (devices_blocked() && !stand_in) return {};  // a test run: no real camera is listed
#else
  (void)stand_in;
  if (devices_blocked()) return {};               // the stand-in tree is Linux's alone
#endif
  std::vector<ListedCamera> out = list_system(usbfs, stand_in ? root : nullptr);
  // the cameras that come another way than the system's capture (camera_link.hpp); one that comes both ways
  // is listed by the system's
  if (const CameraLink *link = camera_link(); link != nullptr && !stand_in)
    for (ListedCamera &c : link->list()) {
      bool known = false;
      for (const ListedCamera &o : out) known = known || (!c.serial.empty() && o.serial == c.serial);
      if (!known) out.push_back(std::move(c));
    }
  return out;
}

namespace {

std::vector<ListedCamera> list_system(bool usbfs, [[maybe_unused]] const char *sysfs_root) {
#if defined(__linux__)
  const char *const root = sysfs_root != nullptr ? sysfs_root : "/sys";
  if (usbfs) return usbfs::list_sysfs(std::string(root) + "/bus/usb/devices");
  LinuxFacts facts;
  facts.devices = list_usb_video_devices(root);
  for (const UsbVideoDevice &d : facts.devices)
    facts.accessible.emplace_back(::access(d.os_id.c_str(), R_OK | W_OK) == 0);
  return list_linux(facts);
#elif defined(_WIN32)
  (void)usbfs;
  return list_windows(win::listing_facts());
#elif defined(__APPLE__) && TARGET_OS_IPHONE
  (void)usbfs;
  return list_ios(avf_video_device_ids());
#elif defined(__APPLE__)
  (void)usbfs;
  return list_macos(macos_listing_facts(avf_video_devices(), registry_usb_devices()));
#else
  (void)usbfs;
  return {};
#endif
}

}  // namespace

std::optional<PortDevice> video_device_on_port(const std::string &usb_port, bool usbfs) {
#if defined(__linux__)
  if (!usbfs && !stand_in_camera()) {
    const char *root = depz::u8::getenv("DEPZ_TEST_SYSFS_ROOT");
    const bool stand_in = root != nullptr && *root != '\0';
    if (devices_blocked() && !stand_in) return std::nullopt;  // a test run: no real device
    std::optional<UsbVideoDevice> d = usb_video_device_on_port(usb_port, stand_in ? root : "/sys");
    if (!d) return std::nullopt;
    return PortDevice{d->os_id, d->interface.value_or(d->product.value_or(""))};
  }
#elif defined(_WIN32)
  (void)usbfs;
  if (!stand_in_camera()) {  // any DirectShow video input of the USB device on the port
    if (devices_blocked()) return std::nullopt;  // a test run: no real device
    std::optional<win::InputOnPort> f = win::input_on_port(win::video_inputs(), usb_port, win::usb_port_of_node);
    if (!f) return std::nullopt;
    return PortDevice{std::move(f->os_id), std::move(f->name)};
  }
#elif defined(__APPLE__) && !TARGET_OS_IPHONE  // (iOS tells an app no USB port)
  (void)usbfs;
  if (!stand_in_camera()) {  // any AVFoundation device whose uniqueID carries the port
    if (devices_blocked()) return std::nullopt;  // a test run: no real device
    std::optional<avf::DeviceOnPort> f = avf::device_on_port(avf_video_device_ids(), usb_port);
    if (!f) return std::nullopt;
    return PortDevice{std::move(f->os_id), std::move(f->name)};
  }
#endif
  for (ListedCamera &c : list_attached(usbfs))
    if (c.usb_port && *c.usb_port == usb_port) return PortDevice{std::move(c.os_id), std::move(c.name)};
  return std::nullopt;
}

}  // namespace depz::platform
