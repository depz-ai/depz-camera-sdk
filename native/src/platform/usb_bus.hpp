// SPDX-License-Identifier: Apache-2.0
//
// Who shares a camera's USB 2 bus now, and how much of it each has reserved. A camera reserves room for its
// largest packets when its stream starts, whatever it then sends. A host that refuses what does not fit says
// so (usb_bandwidth at the open); one that takes it all, as the Raspberry Pi 4's does, lets every picture of
// one camera come damaged and says nothing. Read from sysfs alone: no device is opened, no stream touched,
// and another program's camera is seen as well as this one's.
//
// Internal: never installed.
#pragma once

#include <optional>
#include <string>
#include <vector>

namespace depz::platform {

// What a high-speed USB bus gives reserved transfers in one interval of 125 us: 80 % of its 7500 bytes.
inline constexpr int kUsbBusCarries = 6000;

// A device that has reserved room on the camera's bus.
struct BusNeighbour {
  std::string usb_port, name, serial;  // the product's name ("" : it tells none); a DEPZ camera's serial, else ""
  int bytes = 0;                       // reserved in one interval
  bool same_link = false;              // behind the same port of the computer's USB controller as the camera
  // "camera RNIVBOJTEV", "USB2.0 Hub Audio", "a device at USB port 1-1.2"
  std::string words() const;
};

struct BusLoad {
  std::string usb_port;
  int own_bytes = 0;  // the camera's own, 0 while it does not stream
  std::vector<BusNeighbour> others;
  // What is reserved on the camera's own link. (A controller may give each of its ports a bus of its own
  // under one bus number: a neighbour at another port does not count here.)
  int link_bytes() const;
  // The reserved sums exceed what the bus carries: the camera and its neighbours cannot all work.
  bool over() const { return own_bytes > 0 && link_bytes() > own_bytes && link_bytes() > kUsbBusCarries; }
  // "camera RNIVBOJTEV and USB Microphone": of the camera's link alone, or of the whole bus.
  std::string names(bool link_only) const;
  // [{"usb_port", "name", "serial", "bytes"}] as JSON.
  std::string others_json() const;
};

// The bus of the camera os_id ("/dev/videoN", or the usbfs node "/dev/bus/usb/BBB/DDD"); none where the system
// does not say (not Linux, an app on Android) and for a camera that is not on a USB 2 bus.
std::optional<BusLoad> usb_bus_load(const std::string &os_id, const std::string &sysfs_root = "/sys");

// The port of the computer's controller a USB port hangs on, which is what shares one bus for certain:
// "1-1.2.3" -> "1-1".
std::string usb_link_of(const std::string &usb_port);

// What to do about two cameras that do not fit on one USB bus, on this computer: a sentence without a full
// stop, which starts small. board: the device tree's model ("" : this computer's own, where it has one).
std::string usb_bus_advice(const std::string &board = "");

}  // namespace depz::platform
