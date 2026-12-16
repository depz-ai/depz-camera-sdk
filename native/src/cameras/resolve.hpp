// SPDX-License-Identifier: Apache-2.0
//
// Resolving a listed camera (the reference's camera_info.resolve_camera), the
// open parts, in their order: the refusals of the device itself (refuse_unusable
// and the scheme it names), then, after the calibration (closed: the
// camera_calibration hook, depz::cal::camera_base_calibration), the model and
// its family's spec. src/base/cameras.cpp runs them for depz_scan_cameras /
// depz_find_camera; the parity family camera-resolve
// (contracts/cameras/resolve.json) runs them with the closed calibration read.
#pragma once

#include <depz/depz.h>

#include <functional>
#include <optional>
#include <string>

#include "cameras/camera_specs.hpp"
#include "cameras/name_rule.hpp"
#include "sources/decode.hpp"

namespace depz::cameras {

// A listed device (contracts/cameras/listing.json's fields; Python: VideoDeviceInfo).
struct DeviceFacts {
  std::string serial, name, label;
  OptText usb_serial, vid, pid;
};

// Why a device is not a usable camera: the code, the message, the details (strict JSON).
struct Refusal {
  depz_status code;
  std::string message, details;
  std::string serial;  // what the camera shows of a serial
};

// What the camera is once resolved.
struct Resolved {
  std::string camera_family;
  sources::EyeLayout eyes;  // the model's eye layout on the camera's firmware (eye_layout)
  const FamilyData *spec = nullptr;
};

// The calibration step: none, or its refusal.
using ReadCalibration = std::function<std::optional<Refusal>()>;

// The refusals of the device itself, by its identity alone (the reference's refuse_unusable):
// old firmware (legacy_camera), another DEPZ form (unrecognised_camera), a serial that is not
// valid or another product id than its variant's (invalid_serial); none for a camera of today.
std::optional<Refusal> refuse_identity(const DeviceFacts &d);

// refuse_unusable + resolve_camera of the reference, in its order: old firmware,
// another DEPZ form, a serial that is not valid, a scheme the SDK cannot read,
// the calibration (read_calibration; a build without the closed part has none:
// pass an empty function), the family's spec.
std::optional<Refusal> resolve_device(const DeviceFacts &d, const ReadCalibration &read_calibration, Resolved &out);

}  // namespace depz::cameras
