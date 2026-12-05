// SPDX-License-Identifier: Apache-2.0
//
// The camera specifications as data: camera_specs.hpp.
#include "cameras/camera_specs.hpp"

#include <nlohmann/json.hpp>

namespace depz::cameras {

namespace {
#include "cameras/camera_specs.inc"
}  // namespace

const FamilyData *spec_by_camera_family(std::string_view camera_family) noexcept {
  for (const FamilyData &f : kFamilies)
    if (camera_family == f.camera_family) return &f;
  return nullptr;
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

const ModeData *removed_mode(const FamilyData &f, std::string_view slug) noexcept {
  for (size_t i = 0; i < f.n_removed; i++)
    if (slug == f.removed[i].slug) return &f.removed[i];
  return nullptr;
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
  if (kind == "native" || kind == "scale") return std::nullopt;  // OFFERED_KINDS
  const std::string why = kind == "anisotropic" ? "the whole picture squeezed unevenly"
                          : kind == "crop"      ? "a crop of the picture"
                                                : "a crop of the picture, squeezed unevenly";
  const std::string eye = m.eye;
  const std::string side = eye.empty() ? "" : ", the " + eye + " eye";
  OfferRefusal r;
  r.message = (what.empty() ? std::string() : std::string(what) + ": ") + "capture mode " + m.slug + " of the " +
              f.camera_family + " shows " + why + side;
  nlohmann::ordered_json offered = nlohmann::ordered_json::array();
  for (size_t i = 0; i < f.n_modes; i++) offered.push_back(f.modes[i].slug);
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
