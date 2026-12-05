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

}  // namespace

std::optional<Refusal> resolve_device(const DeviceFacts &d, const ReadCalibration &read_calibration, Resolved &out) {
  const NameVerdict v = is_legacy_camera(d.vid, d.pid, d.label, d.usb_serial);
  if (v.legacy) {
    const std::string serial = v.serial.value_or("").empty() ? d.serial : *v.serial;
    return Refusal{DEPZ_E_LEGACY_CAMERA, "camera " + serial + " has old firmware", json{{"serial", serial}}.dump(),
                   serial};
  }
  if (v.reason == "not-of-the-scheme") {
    const std::string serial = !d.serial.empty() ? d.serial : v.serial.value_or("");
    return Refusal{DEPZ_E_UNRECOGNISED_CAMERA,
                   "device " + depz::py::str_repr(v.name) + " is not of a DEPZ camera's name or USB serial form",
                   json{{"serial", serial}, {"name", v.name}, {"usb_serial", opt(d.usb_serial)}}.dump(), serial};
  }
  if (const auto wrong = invalid_camera(d.vid, d.pid, d.label, d.usb_serial)) {
    const std::string text = wrong->reason == "wrong-product-id"
                                 ? "camera " + wrong->serial + ": USB product id " + wrong->pid.value_or("None") +
                                       ", its serial's variant has " + wrong->expected_pid.value_or("None")
                                 : "camera serial " + depz::py::str_repr(wrong->serial) + " is not a valid DEPZ serial";
    return Refusal{DEPZ_E_INVALID_SERIAL, text,
                   json{{"serial", wrong->serial}, {"reason", wrong->reason}, {"pid", opt(wrong->pid)},
                        {"expected_pid", opt(wrong->expected_pid)}}
                       .dump(),
                   wrong->serial};
  }
  const std::optional<int> fmt = record_format(d.label, d.usb_serial);
  if (fmt && !is_usable_scheme(*fmt))
    return Refusal{DEPZ_E_UNSUPPORTED_SCHEME,
                   "camera " + d.serial + " carries a calibration of scheme " + std::to_string(*fmt) +
                       ", which this SDK cannot use",
                   "{}", d.serial};
  if (read_calibration)
    if (auto refused = read_calibration()) return refused;
  const CameraModel *model = camera_model_of_serial(d.serial);
  const FamilyData *spec = model ? spec_by_camera_family(model->camera_family) : nullptr;
  if (spec == nullptr)
    return Refusal{DEPZ_E_UNKNOWN_CAMERA_FAMILY, "the serial of camera " + d.serial + " names no model this SDK knows",
                   "{}", d.serial};
  out = Resolved{model->camera_family, model->eye_rotation_deg, spec};
  return std::nullopt;
}

}  // namespace depz::cameras
