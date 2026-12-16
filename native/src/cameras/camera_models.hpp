// SPDX-License-Identifier: Apache-2.0
//
// The catalog's camera models and the serial rule (open, owner 2026-12-03):
// one record per camera variant - id, sku, former skus, serial prefix, family,
// firmware image, USB product id, eye rotation, mono, lens class, nominal
// baseline - generated into camera_models.inc by scripts/export_contracts.py
// from the reference's catalog (contracts/camera_models.json). A valid serial
// is a catalog prefix + exactly 8 characters A-Z 0-9; the SDK refuses a camera
// without one (invalid_serial). Python: depz_camera_metadata_codec.codec.CameraModel,
// camera_model_of_serial / _of_pid / _of_sku, is_valid_serial, CATALOG_COMMIT.
//
// Internal C++ (not the C ABI).
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "sources/decode.hpp"

namespace depz::cameras {

struct CameraModel {
  std::string id, sku;
  std::vector<std::string> former_skus;
  std::string serial_prefix, camera_family, firmware_image, usb_pid;
  // the left and the right eye's turn (0, 90, -90): not {0, 0} for a camera with turned
  // sensors (the Varius V); eyes_swapped: the left eye arrives in the frame's right half
  // (the Ultra Short Varius V). Of sensors that send the picture as they are mounted: the
  // layout of a camera is eye_layout(model, firmware)
  std::array<int32_t, 2> eye_rotations_deg{0, 0};
  bool eyes_swapped = false;
  bool mono = false;
  std::string lens_class;
  std::optional<double> baseline_m;
  std::string name, short_name;  // the catalog's Full Model Name; without kind words and version
};

// Every model, in the catalog's order.
const std::vector<CameraModel> &camera_models();
// How the eyes of a camera of this model on this firmware number are put upright: the one
// place that decides it (Python: depz_camera_metadata_codec.codec.eye_layout). The model's
// own columns, but with a firmware that turns the picture of the frame's right half by 180
// degrees in the sensor (contracts/camera_models.json right_half_turned_firmware) the eye of
// that half is turned the other way. No firmware (the maker's, a recording that names none)
// turns nothing; no model: no turn.
sources::EyeLayout eye_layout(const CameraModel *model, std::optional<int64_t> firmware) noexcept;
// The first firmware number a camera of this model is run with (contracts/camera_models.json
// min_firmware: its firmware image's, "turned_eyes" for a Varius V); none: not judged (an Odin).
// Python: depz_camera_metadata_codec.codec.min_firmware.
std::optional<int> min_firmware(const CameraModel *model) noexcept;
// True when an attached camera of this model on this firmware number is not opened until its
// firmware is updated (it is below min_firmware); a recording made with it plays. No firmware:
// not judged.
bool needs_firmware_update(const CameraModel *model, std::optional<int64_t> firmware) noexcept;
// The firmware number for eye_layout(model, ...) of a camera that names itself `serial` on
// `firmware` and is looked at as a camera of `model`: none when only one of the serial's own
// model and `model` has turned eyes (the number counts another kind of image). Python:
// depz_camera_metadata_codec.codec.carried_firmware.
std::optional<int> carried_firmware(const CameraModel *model, std::string_view serial,
                                    std::optional<int> firmware) noexcept;
// The website catalog's commit the table was made from.
const char *catalog_commit() noexcept;

inline constexpr int SERIAL_SUFFIX_CHARS = 8;
// The model a serial names (prefix + 8 characters A-Z 0-9), or nullptr.
const CameraModel *camera_model_of_serial(std::string_view serial) noexcept;
const CameraModel *camera_model_of_pid(std::string_view pid) noexcept;  // 4 hex digits, any case
const CameraModel *camera_model_of_pid(int64_t pid) noexcept;
const CameraModel *camera_model_of_sku(std::string_view sku) noexcept;  // a former sku too
bool is_valid_serial(std::string_view serial) noexcept;

}  // namespace depz::cameras
