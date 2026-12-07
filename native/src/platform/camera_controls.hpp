// SPDX-License-Identifier: Apache-2.0
//
// A camera's control handle: the controls of an attached camera, read and
// written by name, on a handle of the device of its own (beside the stream).
// Python: platform.base.CameraControls and PlatformBackend.open_controls; the
// control table is platform.control_table's (contracts/controls.json, generated
// into controls.inc by scripts/export_contracts.py).
//
// Linux: V4L2 controls on the camera's video node (linux_controls.hpp).
// Windows: IAMVideoProcAmp / IAMCameraControl of the camera's media source
// (windows_controls.hpp, the rules in dshow_controls.hpp). macOS: UVC class
// requests through IOUSBHost beside the AVFoundation stream (darwin_controls.hpp,
// the rules in uvc_controls.hpp).
//
// Internal: never installed.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace depz::platform {

// One control of the table (contracts/controls.json).
struct ControlRow {
  const char *name;     // the SDK's canonical name
  uint32_t v4l2_id;     // Linux V4L2 control id
  const char *unit;     // the UVC entity: "processing" or "camera"
  int selector;         // the UVC control selector
  int size;             // the payload bytes of the UVC request
  bool is_signed;       // the value is a signed integer
  const char *storage;  // the correction term it stores ("pan", "tilt", "focus", "zoom"), or ""
  int uvc_interface;    // the UVC entity as a raw request addresses it: interface number,
  int uvc_entity;       // and unit / terminal id (control_table.PROCESSING_UNIT, CAMERA_TERMINAL)
  int half;             // pan / tilt share one 8-byte control: this name's byte offset; -1 none
  const char *dshow;    // Windows: "vpa" (IAMVideoProcAmp), "cc" (IAMCameraControl), "" none
  int dshow_property;   // its property id; -1 none
  bool windows_scaled;  // Windows hands this storage control divided by kPanTiltUnit
};

// Windows hands a UVC pan / tilt value to programs divided by this (arc seconds
// -> degrees) and multiplies it back on the way in (control_table.PAN_TILT_UNIT).
inline constexpr int64_t kPanTiltUnit = 3600;

// The row of a control by its canonical name; null for a name the SDK does not know.
const ControlRow *control_row(std::string_view name) noexcept;

// Python: platform.base.CameraControls. Safe to call from several threads.
// Told once when a control handle opens degraded: why (the open's last failure).
using ControlsDegraded = std::function<void(const std::string &why)>;

class CameraControls {
 public:
  virtual ~CameraControls() = default;
  // The control's value; none when the system does not give it (an unknown
  // name, or the system refused the read).
  virtual std::optional<int64_t> get(const std::string &name) = 0;
  // false: an unknown name, or the system refused the write. May throw for a
  // value the control cannot carry (Python's struct.error).
  virtual bool set(const std::string &name, int64_t value) = 0;
  // Gives the device back; get / set then answer none / false.
  virtual void close() = 0;
};

// The control handle of the camera behind os_id (Linux: "/dev/videoN", the
// node the capture and the flash read use; Windows: the listing's os_id; macOS:
// the USB device whose product string parses to serial, none: the first DEPZ
// camera). Throws DepzError: io_error when the node cannot be opened (Linux),
// open_media_source's codes (Windows), camera_not_found for a serial not on USB
// (macOS; any other failure there is a degraded handle), unavailable on a
// system without one yet.
// degraded (macOS): told, with why, when the handle opened is a degraded one
// (frames flow, every get none and every set refused; darwin_controls.hpp).
std::unique_ptr<CameraControls> open_camera_controls(const std::string &os_id, const std::string &serial = "",
                                                     const ControlsDegraded &degraded = {});

}  // namespace depz::platform
