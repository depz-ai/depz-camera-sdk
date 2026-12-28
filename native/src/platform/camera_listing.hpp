// SPDX-License-Identifier: Apache-2.0
//
// The attached DEPZ cameras, found without opening any device: the shared,
// OS-independent part of the listing (open). Each system's backend gathers
// its raw facts (below) with its own calls and hands them here; what becomes
// of them is decided here alone, so every system lists alike. Python: the
// list_cameras of platform.linux / .windows / .darwin, match_usb_device of
// platform.base, and system._attached_cameras. The vectors that pin it:
// contracts/cameras/listing.json (made by the reference, raw facts in, the
// AttachedCamera list out); every system's vectors run on any host.
//
// Backends:
//  - Linux:   linux_enum.cpp (sysfs; list_usb_video_devices) -> LinuxFacts
//  - Windows: DirectShow video input names, in enumeration order, and the
//             CfgMgr32 USB device nodes -> NamedCaptureFacts   (N-win)
//  - macOS:   AVFoundation video devices (index, localized name), and the
//             IORegistry IOUSBHostDevice nodes -> NamedCaptureFacts (macOS agent)
//
// A backend that cannot read its USB devices passes an empty usb_devices (the
// reference fails open: the name alone then decides). A backend that cannot
// list at all returns an error before calling here.
//
// Internal: never installed.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include <depz/depz.h>

#include "linux_enum.hpp"
#include "platform/avf_rules.hpp"

namespace depz::platform {

// One USB device as the system's USB layer describes it (Windows: a CfgMgr32
// device node; macOS: an IOUSBHostDevice). Python: platform.base.UsbDevice.
struct UsbDescriptor {
  std::optional<std::string> name;        // the USB product string
  std::optional<std::string> usb_serial;  // the USB serial number string
  std::optional<std::string> vid, pid;    // lower-case hex, 4 digits ("1d6b")
  // its USB port as the system names it (Windows: the first location path; macOS: the
  // locationID "0x%08x"): the camera's write-lock key (camera_lock.hpp); none when not given
  std::optional<std::string> usb_port;
};

// Windows and macOS: capture devices known by a name only.
struct NamedCapture {
  std::string name;  // DirectShow FriendlyName / AVFoundation localizedName, verbatim
  int index = 0;     // Windows: the DirectShow enumeration index; macOS: the AVFoundation index
};
struct NamedCaptureFacts {
  std::vector<NamedCapture> captures;     // in the system's order
  std::vector<UsbDescriptor> usb_devices; // any order; empty when unreadable
};

// Linux: the capture nodes (sysfs) and whether this user may open each (R+W),
// as access(2) says; std::nullopt when not asked.
struct LinuxFacts {
  std::vector<UsbVideoDevice> devices;
  std::vector<std::optional<bool>> accessible;  // parallel to devices (empty: unknown)
};

// One listed DEPZ camera. The public C entry (depz_attached_camera_t) is
// name, serial, device, os_id, accessible; the rest is for the scan.
struct ListedCamera {
  std::string os_id;        // Linux "/dev/videoN"; Windows "<enum>\x1f<n-th of name>\x1f<FriendlyName>"
                            // (the reference's _encode_os_id); macOS "<index>:none"
  std::string device;       // os_id for people (Windows: the FriendlyName)
  std::string name, serial; // what the name rule makes of the label ("DEPZ Minima", the serial)
  std::string label;        // the name the identity was read from (the USB product string if matched)
  std::optional<std::string> usb_serial, vid, pid;
  std::optional<bool> accessible;
  // The USB port as the system names it (Linux: the sysfs name; Python:
  // VideoDeviceInfo.usb_port): the key of the camera's write lock
  // (platform/camera_lock.hpp); none where the backend gives none (then the serial).
  std::optional<std::string> usb_port;
  // The program handed the library this camera's usbfs descriptor (depz_usb_device_add,
  // platform/app_devices.hpp); listed after the system's cameras.
  bool app_provided = false;
};
// A USB device as its descriptors' strings describe it, listed as the V4L2 / usbfs backends
// list one (Python: platform.base.listed_device: camera_identity of both strings), or none
// when it is no DEPZ camera (kind "unknown"). device = os_id.
std::optional<ListedCamera> listed_usb_device(const std::optional<std::string> &interface,
                                              const std::optional<std::string> &product,
                                              const std::optional<std::string> &usb_serial,
                                              const std::optional<std::string> &vid,
                                              const std::optional<std::string> &pid, const std::string &os_id,
                                              const std::optional<std::string> &port);

// The USB device a capture device of this reported name belongs to, or none
// when no device or more than one matches (never a guess). Python:
// platform.base.match_usb_device.
std::optional<UsbDescriptor> match_usb_device(const std::string &reported,
                                              const std::vector<UsbDescriptor> &devices);

std::vector<ListedCamera> list_linux(const LinuxFacts &facts);
// Windows: a capture's DirectShow enumeration index is its position in captures
// (NamedCapture::index is not read; it must equal the position).
std::vector<ListedCamera> list_windows(const NamedCaptureFacts &facts);
std::vector<ListedCamera> list_macos(const NamedCaptureFacts &facts);
// iOS and iPadOS: the external video devices (uniqueID, localizedName; avf_video_device_ids). An app is told no
// USB ids and no port: the camera is its name's. os_id: prefix + the uniqueID (a camera link's: its own prefix).
inline constexpr const char *kAvfPrefix = "avf:";
std::vector<ListedCamera> list_ios(const std::vector<std::pair<std::string, std::string>> &devices,
                                   const std::string &prefix = kAvfPrefix);

// macOS's facts from what the system answers (Python: DarwinBackend.list_cameras
// before the name rule): the AVFoundation devices as FFmpeg numbers them
// (avf_video_devices: index, localizedName) and the IORegistry's IOUSBHostDevice
// nodes (registry_usb_devices), of which the DEPZ vendor's only (avf::depz_usb_devices).
NamedCaptureFacts macos_listing_facts(const std::vector<std::pair<int, std::string>> &devices,
                                      const std::vector<avf::RegistryDevice> &registry);

// This system's DEPZ cameras now: its backend's facts through the list_* above.
// Linux: sysfs (linux_enum) and access(2). Windows: DirectShow and CfgMgr32
// (windows_enum). macOS: AVFoundation and the IORegistry (macos_listing_facts).
// DEPZ_TEST_NO_DEVICES set (not empty, not "0"): a test run outside the
// `hardware` tier (the root conftest.py's block, for the library's own opens,
// which Python's audit hook does not see). list_attached() then lists no real
// camera (on Linux only a stand-in tree of DEPZ_TEST_SYSFS_ROOT), and
// open_capture_stream / open_frame_clock / open_camera_controls refuse with
// camera_permission_denied before any system call. Test-only (c_api.md § 7).
bool devices_blocked();
// Throws that refusal when devices_blocked(); `what`: the device asked for.
void refuse_if_devices_blocked(const std::string &what);

// usbfs (Linux; depz_config_t.linux_backend DEPZ_LINUX_BACKEND_USBFS): the cameras as the
// usbfs backend lists them (sysfs, os_id the /dev/bus/usb node; usbfs::list_sysfs); other
// systems ignore it.
std::vector<ListedCamera> list_attached(bool usbfs = false);

// The capture device on the USB port usb_port now (depz_camera_on_usb_port; Python:
// PlatformBackend.video_device_on_port): its os_id and name, or none. Linux (not usbfs): any
// UVC capture node of the USB device of that sysfs name (usb_video_device_on_port; its name
// the interface string, else the product string, else ""); Windows any DirectShow video
// input of the USB device on that port (win::input_on_port; its FriendlyName); macOS any
// AVFoundation device whose uniqueID carries that locationID (avf::device_on_port; its
// localizedName); with usbfs, and with the stand-in camera, the first of list_attached() on
// that port (its name). Nothing is opened. The test switches of
// list_attached hold (DEPZ_TEST_STAND_IN_CAMERA, DEPZ_TEST_SYSFS_ROOT, DEPZ_TEST_NO_DEVICES).
struct PortDevice {
  std::string os_id, name;
};
std::optional<PortDevice> video_device_on_port(const std::string &usb_port, bool usbfs = false);

// The public entry of a listed camera (depz_attached_camera_t), each text whole,
// never cut: nullptr, or the name of the first field its value does not fit
// (the C API makes that invalid_data). out: the library's own struct
// (struct_size = its sizeof).
const char *to_c(const ListedCamera &c, depz_attached_camera_t &out);

}  // namespace depz::platform
