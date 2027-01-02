// SPDX-License-Identifier: Apache-2.0
//
// The camera specifications as data: camera_specs.hpp.
#include "cameras/camera_specs.hpp"

#include <algorithm>
#include <array>
#include <iterator>
#include <utility>

#include <nlohmann/json.hpp>

#include "cameras/camera_models.hpp"

#if defined(__APPLE__)
#include <TargetConditionals.h>  // camera_specs.inc asks for an iPhone and an iPad
#endif

namespace depz::cameras {

namespace {
#include "cameras/camera_specs.inc"
}  // namespace

const FamilyData *spec_by_camera_family(std::string_view camera_family) noexcept {
  for (const FamilyData &f : kFamilies)
    if (camera_family == f.camera_family) return &f;
  return nullptr;
}

bool sends_calibration_strip(const FamilyData &f, std::optional<int64_t> firmware) noexcept {
  return f.calibration_strip_firmware > 0 && firmware && *firmware >= f.calibration_strip_firmware;
}

namespace {

bool has_turned_eyes(const CameraModel &m) noexcept {
  return m.eye_rotations_deg[0] != 0 || m.eye_rotations_deg[1] != 0;
}

}  // namespace

FamilyData with_fast_modes(const FamilyData &f, bool turned_eyes) noexcept {
  FamilyData out = f;
  if (turned_eyes) {
    out.modes = f.turned_eyes_modes;
    out.n_modes = f.n_turned_eyes_modes;
    out.n_fast_modes = f.n_modes + f.n_fast_modes - f.n_turned_eyes_modes;
    out.n_withdrawn = out.n_phone = 0;  // (they do not follow this list)
    out.n_held_back = f.n_held_back_turned_eyes;
  } else {
    out.n_modes += f.n_fast_modes - f.n_held_back;
    out.n_fast_modes = f.n_held_back;
  }
  out.withheld = out.n_fast_modes != 0;
  out.n_removed += std::exchange(out.n_fast_removed, 0);
  return out;
}

const FamilyData &with_added_modes(const FamilyData &f) noexcept {
  for (const FamilyData &x : kFamiliesAdded)
    if (std::string_view(f.camera_family) == x.camera_family) return x;
  return f;  // (it has none)
}

FamilyData with_known_modes(const FamilyData &f) noexcept {
  FamilyData out = with_fast_modes(f);
  out.n_modes += std::exchange(out.n_fast_modes, 0);  // (those held back)
  out.n_held_back = 0;
  out.withheld = false;
  out.n_modes += std::exchange(out.n_withdrawn, 0);
  out.n_modes += std::exchange(out.n_phone, 0);
  return out;
}

namespace {

using Families = std::array<FamilyData, std::size(kFamilies)>;

Families families_with(FamilyData (*more)(const FamilyData &) noexcept) noexcept {
  Families a{};
  std::transform(std::begin(kFamilies), std::end(kFamilies), a.begin(), more);
  return a;
}

const FamilyData *family_of(const Families &all, std::string_view camera_family) noexcept {
  for (const FamilyData &f : all)
    if (camera_family == f.camera_family) return &f;
  return nullptr;
}

}  // namespace

bool has_fast_modes(const FamilyData &f, const CameraModel &model, std::optional<int64_t> firmware) noexcept {
  const int64_t since = has_turned_eyes(model) ? f.fast_modes_firmware_turned_eyes : f.fast_modes_firmware;
  return f.n_fast_modes != 0 && since != 0 && firmware && *firmware >= since;
}

bool has_added_modes(const FamilyData &f, const CameraModel &model, std::optional<int64_t> firmware) noexcept {
  const int64_t since = has_turned_eyes(model) ? f.added_modes_firmware_turned_eyes : f.added_modes_firmware;
  return since != 0 && firmware && *firmware >= since;
}

const FamilyData *spec_of_camera(const CameraModel *model, std::optional<int64_t> firmware) noexcept {
  static const Families fast = families_with([](const FamilyData &x) noexcept { return with_fast_modes(x); });
  static const Families turned = families_with([](const FamilyData &x) noexcept { return with_fast_modes(x, true); });
  static const Families added =
      families_with([](const FamilyData &x) noexcept { return with_fast_modes(with_added_modes(x)); });
  static const Families added_turned =
      families_with([](const FamilyData &x) noexcept { return with_fast_modes(with_added_modes(x), true); });
  const FamilyData *f = model != nullptr ? spec_by_camera_family(model->camera_family) : nullptr;
  if (f == nullptr) return f;
  const bool eyes = has_turned_eyes(*model);
  if (has_added_modes(*f, *model, firmware)) return family_of(eyes ? added_turned : added, f->camera_family);
  if (has_fast_modes(*f, *model, firmware)) return family_of(eyes ? turned : fast, f->camera_family);
  return f;
}

const FamilyData *spec_of_recording(std::string_view camera_family, std::string_view mode_slug) noexcept {
  const FamilyData *f = spec_by_camera_family(camera_family);
  if (f == nullptr || find_mode(*f, mode_slug) != nullptr || removed_mode(*f, mode_slug) != nullptr) return f;
  static const Families known =
      families_with([](const FamilyData &x) noexcept { return with_known_modes(with_added_modes(x)); });
  const FamilyData *all = family_of(known, camera_family);
  return find_mode(*all, mode_slug) != nullptr || removed_mode(*all, mode_slug) != nullptr ? all : f;
}

const ModeData &default_mode(const FamilyData &f) noexcept {
  for (size_t i = 0; i < f.n_modes; i++)
    if (f.modes[i].is_default) return f.modes[i];
  return f.modes[0];  // (never: every family has its default; the generator checks it)
}

const ModeData *find_mode(const FamilyData &f, std::string_view slug) noexcept {
  for (size_t i = 0; i < f.n_modes; i++)
    if (slug == f.modes[i].slug) return &f.modes[i];
  return nullptr;
}

const ModeData *phone_mode(const FamilyData &f, std::string_view slug) noexcept {
  if (const ModeData *m = find_mode(f, slug)) return m;
  const ModeData *phone = f.modes + f.n_modes + f.n_fast_modes + f.n_withdrawn;
  for (size_t i = 0; i < f.n_phone; i++)
    if (slug == phone[i].slug) return &phone[i];
  return nullptr;
}

bool shows_right_eye(const ModeData &m, const sources::EyeLayout &eyes) noexcept {
  const std::string_view eye = m.eye;
  return !eye.empty() && (eye == "right") != eyes.swapped;
}

// What the camera's firmware has and the SDK does not offer: held back, or not for turned eyes.
static const ModeData *withheld_mode(const FamilyData &f, std::string_view slug) noexcept {
  if (f.withheld)
    for (size_t i = f.n_modes; i < f.n_modes + f.n_fast_modes; i++)
      if (slug == f.modes[i].slug) return &f.modes[i];
  return nullptr;
}

const ModeData *held_back_mode(const FamilyData &f, std::string_view slug) noexcept {
  const ModeData *m = withheld_mode(f, slug);
  return m != nullptr && m >= f.modes + f.n_modes + f.n_fast_modes - f.n_held_back ? m : nullptr;
}

const ModeData *removed_mode(const FamilyData &f, std::string_view slug) noexcept {
  for (size_t i = 0; i < f.n_removed; i++)
    if (slug == f.removed[i].slug) return &f.removed[i];
  return withheld_mode(f, slug);
}

const ControlData *platform_controls(const FamilyData &f, size_t *n) noexcept {
#ifdef _WIN32
  if (f.n_windows_controls > 0) {
    *n = f.n_windows_controls;
    return f.windows_controls;
  }
#endif
  *n = f.n_controls;
  return f.controls;
}

std::optional<OfferRefusal> check_offered(const FamilyData &f, const ModeData &m, std::string_view what) {
  const std::string kind = m.kind;
  const std::string prefix = what.empty() ? std::string() : std::string(what) + ": ";
  nlohmann::ordered_json offered = nlohmann::ordered_json::array();
  for (size_t i = 0; i < f.n_modes; i++) offered.push_back(f.modes[i].slug);
  if (withheld_mode(f, m.slug) != nullptr) {
    OfferRefusal r;
    r.message = prefix + "the SDK does not offer the capture mode " + m.slug + " on a " + f.camera_family +
                (held_back_mode(f, m.slug) != nullptr ? std::string(": ") + f.held_back_why
                           : std::string(" with turned eyes: the two eyes' pictures lie up to half a pixel apart in it, "
                                         "a wrong distance"));
    r.details =
        nlohmann::ordered_json{{"mode", m.slug}, {"camera_family", f.camera_family}, {"offered", offered}}.dump();
    return r;
  }
  if (kind == "native" || kind == "scale") return std::nullopt;  // OFFERED_KINDS
  const std::string why = kind == "anisotropic" ? "the whole picture squeezed unevenly"
                          : kind == "crop"      ? "a crop of the picture"
                                                : "a crop of the picture, squeezed unevenly";
  const std::string eye = m.eye;
  const std::string side = eye.empty() ? "" : ", the " + eye + " eye";
  OfferRefusal r;
  r.message = prefix + "capture mode " + m.slug + " of the " +
              f.camera_family + " shows " + why + side;
  r.details = nlohmann::ordered_json{{"mode", m.slug},
                                     {"camera_family", f.camera_family},
                                     {"kind", kind},
                                     {"eye", eye},
                                     {"scale", {m.scale_x, m.scale_y}},
                                     {"crop", {m.crop_x, m.crop_y}},
                                     {"sensor_eye", {f.sensor_w, f.sensor_h}},
                                     {"offered", offered}}
                  .dump();
  return r;
}

}  // namespace depz::cameras
