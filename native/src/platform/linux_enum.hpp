// SPDX-License-Identifier: Apache-2.0
//
// The attached UVC capture devices as Linux's sysfs lists them (open, owner
// 2026-12-03): no /dev/video* node is opened to list them - opening one, even
// for QUERYCAP, disturbs other programs and a camera under firmware work, and
// a device that is not a DEPZ camera is never touched. uvcvideo gives every
// streaming interface a capture node (sysfs "index" 0) and a metadata node
// (index 1): only the capture node is listed. The USB strings come from the
// USB device above the node (its interface string, product, serial number,
// idVendor, idProduct), never from V4L2's card name, which the kernel cuts to
// 32 bytes. Which of them is a DEPZ camera is the name rule's
// (cameras/name_rule.hpp). Python: platform.linux (_read_usb_strings and the
// scan of LinuxBackend.list_cameras).
//
// Internal: never installed.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "cameras/name_rule.hpp"

namespace depz::platform {

struct UsbVideoDevice {
  std::string os_id;  // "/dev/videoN"
  std::optional<std::string> product, interface, usb_serial, vid, pid;  // vid, pid lower case
  std::optional<std::string> usb_port;  // the sysfs name of the USB device ("3-3.1"): the write lock's key
  // The camera's name: the one of the interface and the product string that
  // is a DEPZ name (cameras::camera_identity, the reference's rule); none
  // when the device has neither string.
  std::optional<std::string> label() const {
    std::string name = cameras::camera_identity(vid, pid, interface, product, usb_serial).name;
    if (name.empty()) return std::nullopt;
    return name;
  }
};

// Every capture node on a USB bus with a name, in the order videoN (video2
// before video10). sysfs_root: "/sys" (tests give a tree of their own).
std::vector<UsbVideoDevice> list_usb_video_devices(const std::string &sysfs_root = "/sys");

// The first capture node (as above, named or not: a camera on its factory firmware too) of
// the USB device whose sysfs name is usb_port ("3-3.3"); none when there is none. Python:
// LinuxBackend.video_device_on_port.
std::optional<UsbVideoDevice> usb_video_device_on_port(const std::string &usb_port,
                                                       const std::string &sysfs_root = "/sys");

// The sysfs folder of the USB device behind a capture node ("/dev/videoN"):
// the first ancestor of the node's device with an idVendor; none when the node
// is not on a USB bus. (The closed flash read takes the camera's descriptors,
// vendor id and lock from it; Python: _flash_read._usb_device_dir.)
std::optional<std::string> usb_device_dir(const std::string &os_id, const std::string &sysfs_root = "/sys");

}  // namespace depz::platform
