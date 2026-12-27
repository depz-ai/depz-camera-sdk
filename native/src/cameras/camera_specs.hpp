// SPDX-License-Identifier: Apache-2.0
//
// The camera specifications as data (open: boundary.md, cameras.camera_spec):
// each camera family's capture modes, the default flagged, and the modes the
// firmware advertises but the SDK does not offer (removed: a crop of the
// sensor's picture, or squeezed unevenly) with their geometry's kind.
// Generated into camera_specs.inc by scripts/export_contracts.py from
// contracts/cameras.json through the reference's CameraSpec, with each
// family's controls. Python: cameras.camera_spec (CameraSpec.modes,
// default_mode, get_mode, check_offered, platform_controls;
// spec_by_camera_family, camera_family_controls).
//
// Internal C++ (not the C ABI).
#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>

namespace depz::cameras {

struct ModeData {
  const char *slug;   // "640x360@30/MJPG/stereo"
  int32_t width, height;  // the raw frame (both eyes side by side when stereo)
  int32_t eye_w, eye_h;
  double fps;
  const char *fourcc;  // "MJPG", "YUYV"
  bool stereo;
  bool is_default;
  const char *kind;  // the geometry's kind: native, scale, anisotropic, crop, crop_anisotropic
  // ModeGeometry: the sensor's point of the eye's pixel (x, y) is
  // (crop_x + (x + 0.5) * scale_x - 0.5, crop_y + (y + 0.5) * scale_y - 0.5)
  double scale_x, scale_y, crop_x, crop_y;
  const char *eye;  // a single-eye mode of a two-eye camera: "left" / "right"; "" otherwise
};

// A member of an enum control: its value and its caption.
struct EnumData {
  double value;
  const char *label;
};

// A camera control as the SDK describes it (Python: Control; value aside).
inline constexpr double kNone = std::numeric_limits<double>::quiet_NaN();  // Python None
struct ControlData {
  const char *name;
  const char *label;
  const char *type;  // "int", "float", "bool", "enum"
  double default_value, min, max, step;  // kNone: none
  const char *unit;
  const EnumData *members;
  size_t n_members;
  const char *auto_companion;  // "" none
  bool updatable_by_auto;
  bool writable;
};

struct FamilyData {
  const char *camera_family;
  const char *family_word;
  bool mono;
  const ModeData *modes;
  size_t n_modes;
  const ModeData *removed;
  size_t n_removed;
  int32_t sensor_w, sensor_h;  // CameraSpec.sensor_eye: the picture the geometry is in
  // Its controls: the V4L2 table and, when it reports other units, Windows'
  // (CameraSpec.controls, windows_controls; platform_controls picks).
  const ControlData *controls;
  size_t n_controls;
  const ControlData *windows_controls;
  size_t n_windows_controls;
  // CameraSpec.white_balance_settle_frames: the frames of a new stream before its white balance is
  // locked; 0: a lock holds as it is
  int32_t white_balance_settle_frames;
};

// The spec of a camera family ("varius", ...), or nullptr.
const FamilyData *spec_by_camera_family(std::string_view camera_family) noexcept;
// The family's default mode (exactly one per family; the generator's reference checks it).
const ModeData &default_mode(const FamilyData &f) noexcept;
// An offered mode by its slug, or nullptr (also for a removed one: see removed_mode).
const ModeData *find_mode(const FamilyData &f, std::string_view slug) noexcept;
// A removed mode by its slug, or nullptr.
const ModeData *removed_mode(const FamilyData &f, std::string_view slug) noexcept;
// The family's controls on this system (CameraSpec.platform_controls: Windows'
// table on Windows when there is one); n: how many.
const ControlData *platform_controls(const FamilyData &f, size_t *n) noexcept;

// CameraSpec.check_offered: for a mode whose eye is not the sensor's whole picture at one
// scale, the reference's refusal (mode_not_offered): its message (`what`, e.g. a recording's
// path, prefixes it) and its details as JSON, byte for byte; none for an offered kind.
struct OfferRefusal {
  std::string message;
  std::string details;
};
std::optional<OfferRefusal> check_offered(const FamilyData &f, const ModeData &m, std::string_view what = {});

}  // namespace depz::cameras
