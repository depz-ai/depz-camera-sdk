// SPDX-License-Identifier: Apache-2.0
//
// macOS: UVC class requests to a DEPZ camera on its default control pipe
// through IOUSBHost (open, 2026-12-04; Python: darwin._UvcTransport). The
// device is opened WITHOUT capture, so the requests travel beside a running
// AVFoundation stream (a libusb open would seize the device and stop it). The
// camera controls (UVC GET_CUR / SET_CUR of the control table) and the
// extension unit's flash read (closed: calibration/darwin_flash) both send
// through it. Which device: avf::pick_usb_device (by the serial its product
// string parses to).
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
  // The serial a USB product string parses to as a DEPZ camera's (the name
  // rule's parse_depz_iproduct), none for another device. Given by the caller:
  // the name rule lives in the cameras module.
  using SerialOf = std::function<std::optional<std::string>(const std::string &product)>;

  // Opens the IOUSBHostDevice of the camera with this serial (none: the first
  // DEPZ camera). Throws DepzError camera_not_found (no such camera attached),
  // unavailable (IOUSBHost cannot be used), io_error (the device did not open).
  DarwinUsb(const std::optional<std::string> &serial, const SerialOf &serial_of);
  ~DarwinUsb();
  DarwinUsb(const DarwinUsb &) = delete;
  DarwinUsb &operator=(const DarwinUsb &) = delete;

  // One control transfer: wLength = size; a SET sends the first size bytes
  // of data (padded with zeros), a GET fills data with size bytes. False when
  // the system refuses it (Python: control() returning None).
  bool control(uint8_t bm_request_type, uint8_t b_request, uint16_t w_value, uint16_t w_index, std::string &data,
               uint16_t size);
  void close();

  const std::string &product() const noexcept { return product_; }
  bool ambiguous() const noexcept { return ambiguous_; }  // several DEPZ cameras and no serial given

  struct Impl;

 private:
  std::unique_ptr<Impl> impl_;
  std::string product_;
  bool ambiguous_ = false;
};

}  // namespace depz::platform
