// SPDX-License-Identifier: Apache-2.0
//
// A camera's controls on macOS: UvcControls (uvc_controls.hpp) over UVC class
// requests on the camera's default control pipe through IOUSBHost (DarwinUsb,
// opened without capture, so the requests travel beside a running AVFoundation
// stream). Python: platform.darwin _DarwinCameraControls over _UvcTransport.
//
// The opening rule (Python: _DarwinCameraControls.__init__): a serial given and
// no such camera on USB raises camera_not_found (never bind to another camera);
// any other failure to reach the device gives a degraded handle (get none, set
// false), so the stream still runs and the correction is not kept in the camera.
//
// The rule and the transfer are portable (unit-tested on every system with
// stand-ins); open_darwin_controls itself is macOS only.
//
// Internal: never installed.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "platform/camera_controls.hpp"
#include "platform/uvc_controls.hpp"

namespace depz::platform {

// One control transfer as DarwinUsb::control sends it: a SET sends the first
// size bytes of data, a GET fills data with size bytes; false when the system
// refuses it.
using UsbControlFn = std::function<bool(uint8_t bm_request_type, uint8_t b_request, uint16_t w_value, uint16_t w_index,
                                        std::string &data, uint16_t size)>;

// What DarwinUsb::control hands back in data: a SET leaves data as sent; a GET the bytes
// the device answered (transferred, at most the buffer's length), never the zero-padded
// buffer, so a short answer stays short (UsbRequestTransfer refuses it).
std::string usb_control_answer(uint8_t bm_request_type, const std::string &sent, const char *bytes, size_t length,
                               size_t transferred);

// UvcTransfer over such a function (the device it reaches stays the caller's;
// release() runs when the transfer is dropped: UvcControls::close, or the handle's end).
class UsbRequestTransfer final : public UvcTransfer {
 public:
  explicit UsbRequestTransfer(UsbControlFn control, std::function<void()> release = {});
  ~UsbRequestTransfer() override;
  UsbRequestTransfer(const UsbRequestTransfer &) = delete;
  UsbRequestTransfer &operator=(const UsbRequestTransfer &) = delete;
  std::optional<std::string> control(uint8_t bm_request_type, uint8_t b_request, uint16_t w_value, uint16_t w_index,
                                     uint16_t size, const std::string *payload) override;

 private:
  UsbControlFn control_;
  std::function<void()> release_;
};

// The opening rule above: open() reaches the device (throws DepzError when it
// cannot); serial_given says whether a serial named the camera.
std::unique_ptr<CameraControls> uvc_controls_or_degraded(const std::function<std::unique_ptr<UvcTransfer>()> &open,
                                                         bool serial_given);

#if defined(__APPLE__)
// The control handle of the camera with this serial (the USB device whose
// product string parses to it; none: the first DEPZ camera). os_id (the
// AVFoundation "<index>:none") is not needed: the USB device is found by serial.
// Throws DepzError camera_not_found when a serial is given and no such camera
// is on USB; else never (a degraded handle).
std::unique_ptr<CameraControls> open_darwin_controls(const std::string &os_id, const std::string &serial);
#endif

}  // namespace depz::platform
