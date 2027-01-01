// SPDX-License-Identifier: Apache-2.0
//
// Resolving a listed camera, the open parts (resolve.hpp).
#include "cameras/resolve.hpp"

#include <nlohmann/json.hpp>

#include "cameras/camera_models.hpp"
#include "common/py_repr.hpp"

namespace depz::cameras {

namespace {

using json = nlohmann::json;

json opt(const OptText &t) { return t ? json(*t) : json(nullptr); }

// The end of every refusal of a camera that waits for a firmware update (the reference's words).
std::string how_to_update(const std::string &serial) {
  return "update it in a DEPZ Camera program (Viewer or SLAM), or with 'python -m depz_camera_tools.update_firmware " + serial +
         "' (pip install -U depz-camera-tools)";
}

}  // namespace

std::optional<Refusal> refuse_identity(const DeviceFacts &d) {
  const CameraIdentity v = camera_identity(d.vid, d.pid, std::nullopt, d.label, d.usb_serial);
  if (v.kind == "legacy") {
    const std::string serial = v.serial.value_or("");
    return Refusal{DEPZ_E_LEGACY_CAMERA, "camera " + serial + " has old firmware: " + how_to_update(serial),
                   json{{"serial", serial}}.dump(),
                   serial};
  }
  if (v.kind == "unrecognised") {
    const std::string serial = v.serial.value_or("");
    return Refusal{DEPZ_E_UNRECOGNISED_CAMERA,
                   "device " + depz::py::str_repr(v.name) + " is not of a DEPZ camera's name or USB serial form",
                   json{{"serial", serial}, {"name", v.name}, {"usb_serial", opt(d.usb_serial)}}.dump(), serial};
  }
  if (v.reason == "invalid-serial" || v.reason == "wrong-product-id") {
    const std::string serial = v.serial.value_or("");
    const bool wrong_pid = v.reason == "wrong-product-id";
    const OptText pid = wrong_pid ? v.pid : std::nullopt;
    const std::string text = wrong_pid ? "camera " + serial + ": USB product id " + pid.value_or("None") +
                                             ", its serial's variant has " + v.expected_pid.value_or("None")
                                       : "camera serial " + depz::py::str_repr(serial) + " is not a valid DEPZ serial";
    return Refusal{DEPZ_E_INVALID_SERIAL, text,
                   json{{"serial", serial}, {"reason", v.reason}, {"pid", opt(pid)},
                        {"expected_pid", opt(v.expected_pid)}}
                       .dump(),
                   serial};
  }
  if (v.kind == "current") {
    const std::string serial = v.serial.value_or("");
    const std::optional<int> firmware = record_firmware(d.label, d.usb_serial);
    const CameraModel *model = camera_model_of_serial(serial);
    if (needs_firmware_update(model, firmware)) {
      const int least = *min_firmware(model);
      return Refusal{DEPZ_E_LEGACY_CAMERA,
                     "camera " + serial + " has firmware " + std::to_string(*firmware) +
                         "; it is used from firmware " + std::to_string(least) + " on: " + how_to_update(serial),
                     json{{"serial", serial}, {"firmware", *firmware}, {"min_firmware", least}}.dump(), serial};
    }
  }
  return std::nullopt;
}

std::optional<Refusal> resolve_device(const DeviceFacts &d, const ReadCalibration &read_calibration, Resolved &out) {
  if (auto refused = refuse_identity(d)) return refused;
  const std::optional<int> fmt = record_format(d.label, d.usb_serial);
  if (fmt && !is_usable_scheme(*fmt))
    return Refusal{DEPZ_E_UNSUPPORTED_SCHEME,
                   "camera " + d.serial + " carries a calibration of scheme " + std::to_string(*fmt) +
                       ", which this SDK cannot use",
                   "{}", d.serial};
  if (read_calibration)
    if (auto refused = read_calibration()) return refused;
  const CameraModel *model = camera_model_of_serial(d.serial);
  const std::optional<int> firmware = record_firmware(d.label, d.usb_serial);
  const FamilyData *spec = spec_of_camera(model, firmware);
  if (spec == nullptr)
    return Refusal{DEPZ_E_UNKNOWN_CAMERA_FAMILY, "the serial of camera " + d.serial + " names no model this SDK knows",
                   "{}", d.serial};
  out = Resolved{model->camera_family, eye_layout(model, firmware), spec};
  return std::nullopt;
}

}  // namespace depz::cameras
