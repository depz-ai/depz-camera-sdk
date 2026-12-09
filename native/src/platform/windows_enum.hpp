// SPDX-License-Identifier: Apache-2.0
//
// The attached capture devices as Windows lists them (open), the reference's
// platform/windows.py: _list_video_input_names (DirectShow's System Device
// Enumerator, video input category, in its order: the index is the one
// FFmpeg's dshow and the reference's os_id count) and _usb_devices (CfgMgr32:
// the present USB devices of the DEPZ vendor id, each with its bus-reported
// description, its USB serial number and its ids). No device is opened: the
// enumerator's monikers are read through their property bags only.
//
// The parsing (REG_MULTI_SZ lists, device instance ids, DEVPROP strings) is
// plain code, built and tested on every system; the calls are Windows only.
//
// Internal: never installed.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "platform/camera_listing.hpp"

namespace depz::platform::win {

// A USB device of the DEPZ vendor id (the reference's UsbDevice).
struct UsbDeviceFacts {
  std::optional<std::string> name;        // DEVPKEY_Device_BusReportedDeviceDesc, UTF-8
  std::optional<std::string> usb_serial;  // the instance id's last part (none when Windows made one up: '&')
  std::string vid, pid;                   // lower-case hex
  // the USB port (windows_port): the write lock's key, the flasher's port name; none when unknown
  std::optional<std::string> usb_port;
};

// The port of a Windows USB device node (the reference's depz_camera_metadata_codec._camlock.windows_port): its
// first DEVPKEY_Device_LocationPaths entry; without one, its parent's (the hub's) instance id,
// "#" and its DEVPKEY_Device_LocationInfo ("?" for an unknown parent).
std::string windows_port(const std::vector<std::string> &location_paths, const std::string &parent_id,
                         const std::string &location);

// One DirectShow video input: its FriendlyName and its device path (the
// interface's symbolic link, which Media Foundation opens; "" when the
// moniker has none, e.g. a virtual camera).
struct VideoInput {
  std::string friendly_name, device_path;
};

// ---- parsing (every system) -------------------------------------------------------

// The strings of a REG_MULTI_SZ buffer (UTF-16 code units): NUL-separated, an
// empty one ends it (_parse_multi_sz). UTF-8 out.
std::vector<std::string> parse_multi_sz(const std::u16string &raw);

// A device instance id "USB\VID_xxxx&PID_xxxx\<tail>" (any letter case):
// {vid, pid lower case, tail}; none for anything else (an interface node's
// "USB\VID_..&PID_..&MI_00\..." included).
struct UsbInstanceId {
  std::string vid, pid, tail;
};
std::optional<UsbInstanceId> parse_usb_instance_id(const std::string &id);

// The text of a DEVPROP_TYPE_STRING property (UTF-16, NUL-terminated, trimmed);
// none for another type or an empty text (_devprop_string).
constexpr uint32_t kDevpropTypeString = 0x12;
std::optional<std::string> devprop_string(uint32_t prop_type, const std::u16string &raw);

// The instance id of the device node behind a device interface's symbolic link
// (a DirectShow DevicePath, "\\?\usb#vid_046d&pid_0825&mi_00#7&2a5e9f3&0&0000#{guid}\global"
// -> "USB\VID_046D&PID_0825&MI_00\7&2A5E9F3&0&0000", capitals as Windows spells instance
// ids); none for a path of another form ("" of a virtual camera). The reference's
// _instance_id_of_device_path.
std::optional<std::string> instance_id_of_device_path(const std::string &device_path);

// The first video input (inputs in the enumerator's order) whose USB device is on the
// port usb_port (compared without letter case), whatever its FriendlyName: its os_id
// (encode_os_id, as the listing would give it) and its FriendlyName; none when none is.
// port_of: the USB port of a device node by its instance id (usb_port_of_node; none:
// unknown). The reference's _input_on_port.
struct InputOnPort {
  std::string os_id, name;
};
std::optional<InputOnPort> input_on_port(const std::vector<VideoInput> &inputs, const std::string &usb_port,
                                         const std::function<std::optional<std::string>(const std::string &)> &port_of);

// The facts of one listed device id with its description (or none): the
// reference's per-device step of _usb_devices. none: not a DEPZ USB device node.
std::optional<UsbDeviceFacts> usb_device_facts(const std::string &instance_id, const std::optional<std::string> &description);

// UTF-16 <-> UTF-8 (unpaired surrogates become U+FFFD, as Python's "replace").
std::string utf8_of(const std::u16string &s);
std::u16string utf16_of(const std::string &s);

// A Windows camera os_id, the reference's _encode_os_id / _decode_os_id:
// "<enumerator index>\x1f<n-th of this FriendlyName>\x1f<FriendlyName>".
struct WindowsOsId {
  std::string friendly_name;
  int enum_index = 0, name_index = 0;
};
std::string encode_os_id(int enum_index, int name_index, const std::string &friendly_name);
// Throws DepzError invalid_argument for anything else.
WindowsOsId decode_os_id(const std::string &os_id);

// The listing's facts from the two lists (camera_listing.hpp): the captures in
// their order (index = position), the USB devices as they are.
NamedCaptureFacts listing_facts(const std::vector<VideoInput> &inputs, const std::vector<UsbDeviceFacts> &usb);

// ---- the system's lists (Windows; elsewhere: empty) -------------------------------

// DirectShow's video inputs in enumerator order. COM is initialised on the
// calling thread for the call (and given back). Throws DepzError io_error when
// the enumerator cannot be created.
std::vector<VideoInput> video_inputs();

// The present USB devices of the DEPZ vendor id. Throws DepzError io_error when
// the device list cannot be read (the caller fails open: no USB facts); a
// device whose description cannot be read is listed without a name.
std::vector<UsbDeviceFacts> depz_usb_devices();

// The USB port (windows_port) of the USB device the device node instance_id is, or
// is a part of (a capture interface "..&MI_00\.." of a composite device: the USB
// device node among its parents, within four levels); none when there is none or it
// cannot be found. The reference's _usb_port_of_node. Elsewhere: none.
std::optional<std::string> usb_port_of_node(const std::string &instance_id);

// This machine's listing facts: video_inputs() and depz_usb_devices(), the USB
// part failing open (none when the device list cannot be read), as the
// reference's list_cameras.
NamedCaptureFacts listing_facts();

// The video input an os_id names, checked again as the reference's
// _open_camera_filter does (the enumerator index still holds that
// FriendlyName): DepzError camera_not_found (details: name, index, now) when
// not; invalid_argument for an os_id of another form.
VideoInput video_input_of(const std::string &os_id);
// The same check against a given list (every system; video_input_of's with
// video_inputs()).
VideoInput video_input_at(const std::string &os_id, const std::vector<VideoInput> &inputs);

}  // namespace depz::platform::win
