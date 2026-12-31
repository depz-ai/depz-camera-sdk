// SPDX-License-Identifier: Apache-2.0
//
// macOS: UVC class requests to a DEPZ camera on its default control pipe
// through IOUSBHost (open, 2026-12-04; Python: darwin._UvcTransport). The
// device is opened WITHOUT capture, so the requests travel beside a running
// AVFoundation stream (a libusb open would seize the device and stop it). The
// camera controls (UVC GET_CUR / SET_CUR of the control table) and the
// extension unit's flash read (closed: calibration/darwin_flash) both send
// through it. Which device: avf::pick_usb_device (by the serial its product
// string parses to), or the one on a USB port.
//
// macOS opens a camera's device once, in the same program too (measured, macOS 27.2.1): everyone
// here shares the open one (shared_open.hpp), so the flash and the camera's clock are read while the
// controls hold it. One request to a camera at a time: control() takes its request_gate.
//
// HARDWARE-TESTED 2026-12-04 (porting.md; the DEPZ Clarity CN7U6JFABC on a
// Mac): macOS lets the class requests through to the interface its UVC driver
// holds, from a client without capture and beside a running AVFoundation
// stream - the storage controls (1-8 bytes) and the flash record reads.
//
// Internal: never installed. macOS only.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace depz::platform {

class DarwinUsb {
 public:
  // The serial of a USB product string as a DEPZ camera's (the name rule's
  // camera_identity), none for another device. Given by the caller:
  // the name rule lives in the cameras module.
  using SerialOf = std::function<std::optional<std::string>(const std::string &product)>;

  // Opens the IOUSBHostDevice of the camera with this serial (none: the first
  // DEPZ camera). Throws DepzError camera_not_found (no such camera attached),
  // unavailable (IOUSBHost cannot be used), io_error (the device did not open).
  // usb_port ("0x" + the locationID): the camera on that port only.
  DarwinUsb(const std::optional<std::string> &serial, const SerialOf &serial_of,
            const std::optional<std::string> &usb_port = std::nullopt);
  ~DarwinUsb();
  DarwinUsb(const DarwinUsb &) = delete;
  DarwinUsb &operator=(const DarwinUsb &) = delete;

  // One control transfer: wLength = size; a SET sends the first size bytes
  // of data (padded with zeros), a GET fills data with size bytes. False when
  // the system refuses it (Python: control() returning None).
  bool control(uint8_t bm_request_type, uint8_t b_request, uint16_t w_value, uint16_t w_index, std::string &data,
               uint16_t size);
  // The same without the camera's gate, which the caller holds. timeout_s: the system ends the request
  // after it (false); 0: IOUSBHost's own limit.
  bool send(uint8_t bm_request_type, uint8_t b_request, uint16_t w_value, uint16_t w_index, std::string &data,
            uint16_t size, double timeout_s = 0);
  void close();

  struct Impl;

 private:
  std::unique_ptr<Impl> impl_;
  std::string product_;
};

}  // namespace depz::platform
