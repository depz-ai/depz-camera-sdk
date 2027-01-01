// SPDX-License-Identifier: Apache-2.0
//
// Cameras: a camera's info and modes, and the modes of a camera family (the
// family's spec, cameras/camera_specs.hpp). Finding the cameras: cameras.cpp.
#include <depz/depz.h>

#include <nlohmann/json.hpp>

#include "base/objects.hpp"
#include "cameras/camera_specs.hpp"
#include "common/abi.hpp"
#include "common/closed.hpp"
#include "common/py_repr.hpp"
#include "platform/camera_link.hpp"

using depz::detail::fail;
using depz::detail::guarded;
namespace cam = depz::cameras;
using json = nlohmann::json;

namespace {

// A mode into the caller's struct (write_out: the bytes its struct_size covers). eyes: the camera's (a one-eye
// mode's eye follows them; none for a family's table).
depz_status put_mode(const cam::ModeData &m, depz_mode_t *out, const depz::sources::EyeLayout &eyes = {}) {
  depz_mode_t v{};
  v.struct_size = sizeof v;
  if (depz_status bad = depz::detail::copy_text(v.slug, m.slug, "slug")) return bad;
  v.width = m.width;
  v.height = m.height;
  v.eye_width = m.eye_w;
  v.eye_height = m.eye_h;
  v.fps = m.fps;
  if (depz_status bad = depz::detail::copy_text(v.fourcc, m.fourcc, "fourcc")) return bad;
  v.stereo = m.stereo ? 1 : 0;
  v.is_default = m.is_default ? 1 : 0;
  v.scale_x = m.scale_x;
  v.scale_y = m.scale_y;
  v.crop_x = m.crop_x;
  v.crop_y = m.crop_y;
  if (depz_status bad = depz::detail::copy_text(v.eye, m.eye[0] == 0 ? "" : cam::shows_right_eye(m, eyes) ? "right" : "left", "eye")) return bad;
  if (depz_status bad = depz::detail::copy_text(v.kind, m.kind, "kind")) return bad;
  depz::detail::write_out(out, v);
  return DEPZ_OK;
}

}  // namespace

extern "C" {

DEPZ_API void depz_camera_release(depz_camera *c) {
  depz::detail::guarded_void([&] {
    depz::detail::release(c);
  });
}

DEPZ_API depz_status depz_camera_info(const depz_camera *c, depz_camera_info_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (c == nullptr) return depz::detail::null_argument("c");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    depz_camera_info_t v{};
    v.struct_size = sizeof v;
    if (depz_status bad = depz::detail::copy_text(v.serial, c->serial, "serial")) return bad;
    if (depz_status bad = depz::detail::copy_text(v.name, c->name, "name")) return bad;
    if (depz_status bad = depz::detail::copy_text(v.camera_family, c->camera_family, "camera_family")) return bad;
    v.eye_rotations_deg[0] = c->eyes.rotations[0];
    v.eye_rotations_deg[1] = c->eyes.rotations[1];
    v.eyes_swapped = c->eyes.swapped ? 1 : 0;
    v.is_stereo = c->spec->mono ? 0 : 1;
    // the stored calibration's facts (Python: CameraInfo.firmware ... calibration_source, from
    // its _base_record); none without the closed part's record
    if (const depz::closed::CameraRecord *r = c->base ? c->base->record.get() : nullptr) {
      const auto put_int = [](const std::optional<int64_t> &from, int32_t &has, int32_t &to) {
        if (!from) return true;
        if (*from < INT32_MIN || *from > INT32_MAX) return false;
        has = 1;
        to = static_cast<int32_t>(*from);
        return true;
      };
      if (!put_int(r->firmware, v.has_firmware, v.firmware) ||
          !put_int(r->number, v.has_calibration_number, v.calibration_number) ||
          !put_int(r->scheme, v.has_calibration_scheme, v.calibration_scheme))
        return fail(DEPZ_E_INVALID_DATA, "the camera's calibration record has a number out of range");
      if (r->crc)
        if (depz_status bad = depz::detail::copy_text(v.calibration_crc, *r->crc, "calibration_crc")) return bad;
      if (r->source) {
        if (*r->source == "name")
          v.calibration_source = DEPZ_CALIBRATION_SOURCE_NAME;
        else if (*r->source == "flash")
          v.calibration_source = DEPZ_CALIBRATION_SOURCE_FLASH;
        else if (*r->source == "web")
          v.calibration_source = DEPZ_CALIBRATION_SOURCE_WEB;
        else if (*r->source == "frames")
          v.calibration_source = DEPZ_CALIBRATION_SOURCE_FRAMES;
        else if (*r->source == "cache")
          v.calibration_source = DEPZ_CALIBRATION_SOURCE_CACHE;
        else  // Python: CalibrationSource(source) raises ValueError
          return fail(DEPZ_E_INVALID_DATA, "the camera's calibration source is none of name, flash, web, frames, cache",
                      json{{"source", *r->source}}.dump());
      }
    }
    if (c->port_firmware) {  // opened by its USB port: what its name says (Python: CameraInfo.firmware)
      v.has_firmware = 1;
      v.firmware = *c->port_firmware;
    }
    depz::detail::write_out(out, v);
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_camera_mode_count(const depz_camera *c, size_t *n) {
  return depz::detail::guarded([&]() -> depz_status {
    if (c == nullptr) return depz::detail::null_argument("c");
    if (n == nullptr) return depz::detail::null_argument("n");
    *n = depz::platform::link_mode(c->os_id, *c->spec) != nullptr ? 1 : c->spec->n_modes;
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_camera_mode_at(const depz_camera *c, size_t i, depz_mode_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (c == nullptr) return depz::detail::null_argument("c");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    if (const cam::ModeData *own = depz::platform::link_mode(c->os_id, *c->spec); own != nullptr && i == 0) {
      cam::ModeData m = *own;
      m.is_default = true;
      return put_mode(m, out, c->eyes);
    } else if (i >= (own != nullptr ? 1 : c->spec->n_modes))
      return fail(DEPZ_E_INVALID_ARGUMENT, "no such mode", json{{"index", i}}.dump());
    if (depz_status bad = put_mode(c->spec->modes[i], out, c->eyes)) return bad;
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_camera_family_modes_count(const char *camera_family, size_t *n) {
  return depz::detail::guarded([&]() -> depz_status {
    if (camera_family == nullptr) return depz::detail::null_argument("camera_family");
    if (n == nullptr) return depz::detail::null_argument("n");
    const cam::FamilyData *f = cam::spec_by_camera_family(camera_family);
    *n = f != nullptr ? f->n_modes : 0;
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_camera_family_mode_at(const char *camera_family, size_t i, depz_mode_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (camera_family == nullptr) return depz::detail::null_argument("camera_family");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    const cam::FamilyData *f = cam::spec_by_camera_family(camera_family);
    if (f == nullptr || i >= f->n_modes)
      return fail(DEPZ_E_INVALID_ARGUMENT, "no such mode", json{{"camera_family", camera_family}, {"index", i}}.dump());
    if (depz_status bad = put_mode(f->modes[i], out)) return bad;
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_camera_family_mode(const char *camera_family, const char *slug, depz_mode_t *out) {
  return guarded([&]() -> depz_status {
    if (camera_family == nullptr) return depz::detail::null_argument("camera_family");
    if (slug == nullptr) return depz::detail::null_argument("slug");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    const cam::FamilyData *f = cam::spec_by_camera_family(camera_family);
    if (f == nullptr)
      return fail(DEPZ_E_NOT_FOUND, ("no camera family " + std::string(camera_family)).c_str(),
                  json{{"camera_family", camera_family}}.dump());
    if (const cam::ModeData *m = cam::find_mode(*f, slug)) {
      if (depz_status bad = put_mode(*m, out)) return bad;
      return DEPZ_OK;
    }
    if (const cam::ModeData *m = cam::removed_mode(*f, slug)) {
      if (depz_status bad = put_mode(*m, out)) return bad;
      if (const auto r = cam::check_offered(*f, *m)) return fail(DEPZ_E_MODE_NOT_OFFERED, r->message.c_str(), r->details);
      return DEPZ_OK;  // (never: a removed mode is not an offered kind; the generator's reference checks it)
    }
    // one its newest firmware has and no camera offers (held_back_modes): refused with the reason, not as unknown
    const cam::FamilyData newest = cam::with_fast_modes(cam::with_added_modes(*f));
    if (const cam::ModeData *m = cam::held_back_mode(newest, slug)) {
      if (depz_status bad = put_mode(*m, out)) return bad;
      const auto r = cam::check_offered(newest, *m);
      return fail(DEPZ_E_MODE_NOT_OFFERED, r->message.c_str(), r->details);
    }
    // CameraSpec.get_mode's refusal: its message (every offered slug, as Python's list repr) and details
    std::string available = "[";
    for (size_t i = 0; i < f->n_modes; i++) available += (i ? ", " : "") + depz::py::str_repr(f->modes[i].slug);
    available += "]";
    const std::string message = "no mode " + depz::py::str_repr(slug) + " in spec " +
                                depz::py::str_repr(f->camera_family) + "; available slugs: " + available;
    return fail(DEPZ_E_NOT_FOUND, message.c_str(),
                nlohmann::ordered_json{{"mode", slug}, {"camera_family", f->camera_family}}.dump());
  });
}

}  // extern "C"
