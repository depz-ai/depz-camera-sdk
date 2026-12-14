// SPDX-License-Identifier: Apache-2.0
//
// The catalog's camera models through the C ABI (open, owner 2026-12-03): the
// lookups by serial, USB product id and sku over the generated table
// (src/cameras/camera_models.{hpp,cpp,inc}). Data only: no I/O, no context.
// Python: depz_camera_metadata_codec.codec.CameraModel, camera_model_of_serial / _of_pid / _of_sku.
#include <depz/depz.h>

#include <limits>
#include <string>

#include "cameras/camera_models.hpp"
#include "common/abi.hpp"

using depz::detail::fail;
using depz::detail::guarded;
using depz::detail::null_argument;

namespace {

depz_status fill(const depz::cameras::CameraModel *m, const char *what, const char *key, depz_camera_model_t *out) {
  if (m == nullptr)
    return fail(DEPZ_E_NOT_FOUND, "the catalog has no camera model for it",
                std::string("{\"") + what + "\": " + depz::detail::json_string(key) + "}");
  depz_camera_model_t v{};
  v.struct_size = sizeof v;
  if (depz_status bad = depz::detail::copy_text(v.id, m->id, "id")) return bad;
  if (depz_status bad = depz::detail::copy_text(v.sku, m->sku, "sku")) return bad;
  v.former_sku_count = static_cast<int32_t>(m->former_skus.size());
  if (depz_status bad = depz::detail::copy_text(v.serial_prefix, m->serial_prefix, "serial_prefix")) return bad;
  if (depz_status bad = depz::detail::copy_text(v.camera_family, m->camera_family, "camera_family")) return bad;
  if (depz_status bad = depz::detail::copy_text(v.firmware_image, m->firmware_image, "firmware_image")) return bad;
  if (depz_status bad = depz::detail::copy_text(v.usb_pid, m->usb_pid, "usb_pid")) return bad;
  v.eye_rotations_deg[0] = m->eye_rotations_deg[0];
  v.eye_rotations_deg[1] = m->eye_rotations_deg[1];
  v.eyes_swapped = m->eyes_swapped ? 1 : 0;
  v.mono = m->mono ? 1 : 0;
  if (depz_status bad = depz::detail::copy_text(v.lens_class, m->lens_class, "lens_class")) return bad;
  v.baseline_m = m->baseline_m ? *m->baseline_m : std::numeric_limits<double>::quiet_NaN();
  if (depz_status bad = depz::detail::copy_text(v.name, m->name, "name")) return bad;
  if (depz_status bad = depz::detail::copy_text(v.short_name, m->short_name, "short_name")) return bad;
  depz::detail::write_out(out, v);
  return DEPZ_OK;
}

template <class F>
depz_status lookup(const char *key, const char *what, depz_camera_model_t *out, F &&find) {
  return guarded([&]() -> depz_status {
    if (key == nullptr) return null_argument(what);
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    return fill(find(key), what, key, out);
  });
}

}  // namespace

extern "C" {

DEPZ_API depz_status depz_camera_model_of_serial(const char *serial, depz_camera_model_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    return lookup(serial, "serial", out, [](const char *k) { return depz::cameras::camera_model_of_serial(k); });
  });
}

DEPZ_API depz_status depz_camera_model_of_pid(const char *pid, depz_camera_model_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    return lookup(pid, "pid", out, [](const char *k) { return depz::cameras::camera_model_of_pid(std::string_view(k)); });
  });
}

DEPZ_API depz_status depz_camera_model_of_sku(const char *sku, depz_camera_model_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    return lookup(sku, "sku", out, [](const char *k) { return depz::cameras::camera_model_of_sku(k); });
  });
}

DEPZ_API depz_status depz_camera_model_former_sku(const char *id, size_t i, char *buf, size_t cap, size_t *needed) {
  return guarded([&]() -> depz_status {
    if (id == nullptr) return null_argument("id");
    for (const depz::cameras::CameraModel &m : depz::cameras::camera_models()) {
      if (m.id != id) continue;
      if (i >= m.former_skus.size())
        return fail(DEPZ_E_INVALID_ARGUMENT, "no former sku at this index",
                    "{\"id\": " + depz::detail::json_string(id) + ", \"index\": " + std::to_string(i) +
                        ", \"count\": " + std::to_string(m.former_skus.size()) + "}");
      return depz::detail::write_text(m.former_skus[i], buf, cap, needed);
    }
    return fail(DEPZ_E_NOT_FOUND, "the catalog has no camera model with this id",
                "{\"id\": " + depz::detail::json_string(id) + "}");
  });
}

}  // extern "C"
