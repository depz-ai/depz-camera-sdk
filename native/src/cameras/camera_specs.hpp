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

#include "sources/decode.hpp"

namespace depz::cameras {

struct CameraModel;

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
  bool check_right_eye;  // a start can leave the right eye without rows (contracts/cameras.json right_eye_check)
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
  // CameraSpec.fast_modes: the modes a newer firmware adds, right behind modes[n_modes - 1], and what it
  // adds to the removed ones; from firmware number fast_modes_firmware on (0: no firmware has them yet)
  size_t n_fast_modes = 0;
  size_t n_fast_removed = 0;
  int64_t fast_modes_firmware = 0;
  // CameraSpec.fast_modes_firmware_turned_eyes: the same for a camera with turned eyes (a Varius V)
  int64_t fast_modes_firmware_turned_eyes = 0;
  // CameraSpec.withdrawn_modes: behind the fast ones; for recordings only, no camera offers them
  size_t n_withdrawn = 0;
  // CameraSpec.calibration_strip_firmware: from this firmware number on a camera sends its calibration in the
  // first pictures of a stream (contracts/first-frames); 0: no firmware does yet
  int64_t calibration_strip_firmware = 0;
  // CameraSpec.fast_modes_turned_eyes: the whole list of a camera with turned eyes (a Varius V) whose firmware
  // has the fast modes: modes and those of the fast ones it offers; behind them the fast ones it does not
  const ModeData *turned_eyes_modes = nullptr;
  size_t n_turned_eyes_modes = 0;
  // The firmware numbers from which on a camera has the added modes too (contracts/cameras.json added_modes; 0: no
  // firmware has them yet). They are not in this row's lists but in with_added_modes'.
  int64_t added_modes_firmware = 0;
  int64_t added_modes_firmware_turned_eyes = 0;
  // Behind the withdrawn ones: what a camera has only where it sends its pictures over USB MIDI 2.0 (an iPhone), not
  // as a webcam (contracts/cameras.json phone_modes). For that link (phone_mode) and for recordings
  size_t n_phone = 0;
  // Of the fast ones, the last n_held_back: the firmware has them and the SDK does not offer them
  // (contracts/cameras.json held_back_modes); the same at the end of turned_eyes_modes' rest; why: ends the refusal
  size_t n_held_back = 0;
  size_t n_held_back_turned_eyes = 0;
  const char *held_back_why = "";
  // with_fast_modes made it: its n_fast_modes are then what the firmware has and the SDK does not offer
  // (removed_mode finds them, check_offered refuses them), the last n_held_back of them held back, the others
  // not offered with turned eyes
  bool withheld = false;
};

// The spec of a camera family ("varius", ...), or nullptr.
const FamilyData *spec_by_camera_family(std::string_view camera_family) noexcept;
// The spec of a camera of this catalog model on this firmware number: its family's, with the fast
// and the added modes when the firmware has them; never for an unknown firmware (Python: camera_spec.spec_of_camera).
// nullptr for no model and an unknown family.
const FamilyData *spec_of_camera(const CameraModel *model, std::optional<int64_t> firmware) noexcept;
// Its rule, for any table (a test's).
bool has_fast_modes(const FamilyData &f, const CameraModel &model, std::optional<int64_t> firmware) noexcept;
// The same rule for the added modes. A firmware with them has the fast ones too.
bool has_added_modes(const FamilyData &f, const CameraModel &model, std::optional<int64_t> firmware) noexcept;
// The family's row with its added modes among the fast ones (the same modes when it has none): what the functions
// below make of the fast ones holds for both.
const FamilyData &with_added_modes(const FamilyData &f) noexcept;
// CameraSpec.sends_calibration_strip: never for an unknown firmware.
bool sends_calibration_strip(const FamilyData &f, std::optional<int64_t> firmware) noexcept;
// A family's spec with its fast modes counted among modes and removed, but those held back; turned_eyes: with those a camera with
// turned eyes offers.
FamilyData with_fast_modes(const FamilyData &f, bool turned_eyes = false) noexcept;
// A family's spec with every mode a recording can be of: the fast, those held back, the withdrawn and an iPhone's ones too (the added
// ones of with_added_modes(f)).
FamilyData with_known_modes(const FamilyData &f) noexcept;
// The spec a recording is read with: its family's, with_known_modes when it was made in one of those (Python:
// spec_of_recording). nullptr for an unknown family.
const FamilyData *spec_of_recording(std::string_view camera_family, std::string_view mode_slug) noexcept;
// The family's default mode (exactly one per family; the generator's reference checks it).
const ModeData &default_mode(const FamilyData &f) noexcept;
// An offered mode by its slug, or nullptr (also for a removed one: see removed_mode).
const ModeData *find_mode(const FamilyData &f, std::string_view slug) noexcept;
// The mode by its slug of a camera that sends over USB MIDI 2.0: an offered one or one of n_phone; or nullptr.
const ModeData *phone_mode(const FamilyData &f, std::string_view slug) noexcept;
// Of a spec made by with_fast_modes: the mode of this slug held back (contracts/cameras.json held_back_modes), or nullptr.
const ModeData *held_back_mode(const FamilyData &f, std::string_view slug) noexcept;
// Whether a one-eye mode of a camera with these eyes shows the RIGHT one: the mode's eye (contracts/cameras.json:
// the half of the pair with its picture), the other one where the eyes come in swapped halves (the Ultra Short
// Varius V). false for both eyes and for a camera of one. The one place that says which calibration, turn and
// name a one-eye picture gets (depz_source::right_eye_alone).
bool shows_right_eye(const ModeData &m, const sources::EyeLayout &eyes) noexcept;
// A removed mode by its slug (or one held back or not offered with turned eyes), or nullptr.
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
