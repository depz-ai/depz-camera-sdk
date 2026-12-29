// SPDX-License-Identifier: Apache-2.0
//
// Calibration. The handle is open: a reference-counted value around the
// geometry's calibration object (src/geometry/calibration.hpp, whose
// implementation is closed: native-private, N2). A camera's calibration is
// closed (its storage); a pipeline's is the one its source has in force (a
// replay: its calibration track), none without the closed part. Reading one
// from its JSON goes through the closed geometry's table (unavailable without
// it); every change (rescaled, a control, a canvas) makes a new value from a
// copy (N8a: contracts/sdk/porting.md).
#include <depz/depz.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <memory>
#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "base/in_flight.hpp"
#include "base/objects.hpp"
#include "common/abi.hpp"
#include "common/closed.hpp"
#include "geometry/calibration.hpp"
#include "geometry/hooks.hpp"
#include "geometry/view.hpp"
#include "platform/camera_listing.hpp"
#include "recording/replay.hpp"
#include "sources/remap_bgr.hpp"

using depz::closed::base_hooks;
using depz::detail::fail;
using depz::detail::guarded;
using depz::detail::null_argument;

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

// A C function's body over the geometry: its Error is the call's status (guarded()
// takes every other exception).
template <class F>
depz_status geometry_call(F &&f) noexcept {
  return guarded([&]() -> depz_status {
    try {
      return f();
    } catch (const depz::geometry::Error &e) {
      return fail(e.code(), e.what());
    }
  });
}

depz_status give(std::unique_ptr<depz::geometry::Calibration> c, depz_calibration **out) {
  auto *h = new depz_calibration();
  h->cal = std::shared_ptr<const depz::geometry::Calibration>(std::move(c));
  *out = h;
  return DEPZ_OK;
}

// The eye of an argument: DEFAULT is left (maps, rectify); nothing else.
std::optional<depz::geometry::Eye> eye_of(depz_eye e, bool default_left = true) {
  if (e == DEPZ_EYE_LEFT || (e == DEPZ_EYE_DEFAULT && default_left)) return depz::geometry::Eye::left;
  if (e == DEPZ_EYE_RIGHT) return depz::geometry::Eye::right;
  return std::nullopt;
}

depz_status bad_eye(depz_eye e) {
  return fail(DEPZ_E_INVALID_ARGUMENT, "not an eye", "{\"eye\": " + std::to_string(e) + "}");
}

depz_status no_canvas() {
  return fail(DEPZ_E_INVALID_STATE, "the calibration has no canvas (depz_calibration_with_canvas)");
}

// Where the rectified eye sits in c's canvas (depz_canvas_layout_t); false: c has no canvas.
bool layout_of(const depz::geometry::Calibration &c, depz_canvas_layout_t &v) {
  const depz::geometry::CanvasLayout *l = c.layout();
  const depz::geometry::FixedMap *m = c.map(depz::geometry::Eye::left);
  if (l == nullptr || m == nullptr) return false;
  v = depz_canvas_layout_t{};
  v.struct_size = sizeof v;
  v.scale = l->scale;
  v.valid_w = l->valid_w;
  v.valid_h = l->valid_h;
  v.pad_x = l->pad_x;
  v.pad_y = l->pad_y;
  v.eye_w = l->eye_w;
  v.eye_h = l->eye_h;
  v.frame_x = l->frame_x;
  v.frame_y = l->frame_y;
  v.frame_w = l->frame_w;
  v.frame_h = l->frame_h;
  v.right_shift_px = l->right_shift_px;
  v.eye = l->eye == depz::geometry::Eye::right ? DEPZ_EYE_RIGHT : DEPZ_EYE_LEFT;
  v.canvas_width = m->width;
  v.canvas_height = m->height;
  v.is_view = c.view_geometry() ? 1 : 0;
  v.is_border_replicate = c.border() == depz::geometry::Border::replicate ? 1 : 0;
  return true;
}

const depz::geometry::ControlInfo *find_control(const std::vector<depz::geometry::ControlInfo> &cs,
                                                const char *name) {
  for (const auto &c : cs)
    if (c.name == name) return &c;
  return nullptr;
}

depz_status unknown_control(const char *name) {
  return fail(DEPZ_E_NOT_FOUND, "the calibration has no such control",
              "{\"control\": " + depz::detail::json_string(name) + "}");
}

}  // namespace

namespace depz::detail {

std::shared_ptr<const depz::geometry::Calibration> pipeline_base_calibration(depz_pipeline *p) {
  // (a replay's, a camera's, a program's own source's)
  const std::shared_ptr<const depz::geometry::Calibration> src = p->source->base_calibration();
  if (!src) return nullptr;
  {
    std::lock_guard<std::mutex> lock(p->calmu);
    if (p->base_view.from == src) return p->base_view.out;
  }
  // Calibration._from_dict(calibration._to_dict()): the reference's pipeline keeps a copy
  // of its own, which the JSON's round trip may move by an ulp (a rotation's angles)
  std::shared_ptr<const depz::geometry::Calibration> out = src;
  if (const auto *hooks = depz::geometry::geometry_hooks(); hooks != nullptr && hooks->calibration_from_json != nullptr)
    out = std::shared_ptr<const depz::geometry::Calibration>(hooks->calibration_from_json(src->to_json()));
  std::lock_guard<std::mutex> lock(p->calmu);
  if (p->base_view.from != src) {
    p->base_view.from = src;
    p->base_view.out = std::move(out);
  }
  return p->base_view.out;
}

std::shared_ptr<const depz::geometry::Calibration> pipeline_active_calibration(depz_pipeline *p) {
  // Once a frame was placed: the calibration in force with the canvas on it (the reference's
  // active_calibration carries _canvas_layout), while the canvas was built from that one.
  // While the worker adopts the source's calibration (a recording's next calibration packet)
  // and has not built the canvas on it yet: still the canvas's, the one the frames put out
  // so far were placed with (the reference adopts and builds in one step). The calibration
  // in force and the canvas are under two locks: read again when the calibration changed
  // between them (a handful of times at most: the worker adopts once per frame).
  std::shared_ptr<const depz::geometry::Calibration> out;
  for (int tries = 0; tries < 8; tries++) {
    const std::shared_ptr<const depz::geometry::Calibration> c = pipeline_calibration(p);
    bool adopting = false;
    {
      std::lock_guard<std::mutex> lock(p->calmu);
      adopting = p->adopting && p->adopting == p->in_force;  // not replaced since (the user's, a correction)
    }
    out = c;
    {
      std::lock_guard<std::mutex> lock(p->mmu);
      if (adopting && p->canvas_cal)
        out = p->canvas_cal;
      else if (c && p->canvas_cal && p->canvas_from == c)
        out = p->canvas_cal;
    }
    if (pipeline_calibration(p) == c) break;
  }
  return out;
}

void pipeline_active_calibration_fields(depz_pipeline *p, std::string &fit_mode,
                                        std::optional<depz_canvas_layout_t> &layout) {
  fit_mode.clear();
  layout.reset();
  const std::shared_ptr<const depz::geometry::Calibration> c = pipeline_active_calibration(p);
  if (!c) return;
  for (const auto &ctl : c->control_list())
    if (ctl.name == "canvas_fit_mode") fit_mode = ctl.value_text;
  depz_canvas_layout_t v{};
  if (layout_of(*c, v)) layout = v;
}

std::shared_ptr<const depz::geometry::Calibration> pipeline_calibration(depz_pipeline *p) {
  std::shared_ptr<const depz::geometry::Calibration> c;
  {
    std::lock_guard<std::mutex> lock(p->calmu);
    c = p->in_force;  // the pipeline's own (Python: _calibration_override)
  }
  if (!c) c = pipeline_base_calibration(p);
  if (!c) return c;
  // The controls set on the pipeline, on top (the reference's calibration keeps them
  // across recalibration's updates: they change the object in place)
  std::lock_guard<std::mutex> lock(p->calmu);
  if (p->cal_controls.empty()) return c;
  if (p->cal_view.from == c && p->cal_view.version == p->cal_controls_version) return p->cal_view.out;
  std::unique_ptr<depz::geometry::Calibration> next = c->clone();
  for (const auto &[name, value] : p->cal_controls) {
    if (value.is_text)
      next->set_control_text(name, value.text);
    else
      next->set_control_number(name, value.number);
  }
  p->cal_view.from = c;
  p->cal_view.version = p->cal_controls_version;
  p->cal_view.out = std::shared_ptr<const depz::geometry::Calibration>(std::move(next));
  return p->cal_view.out;
}

bool sync_calibration_to_source(depz_pipeline *p, bool placing, const depz::recording::ReplayEpoch *at) {
  {
    std::lock_guard<std::mutex> lock(p->qmu);
    if (p->replay_calibration_mode == "none") return false;  // the pipeline keeps its own
  }
  // A replay's at one frame: its calibration, its packet and the correction it says (the
  // source's _active_correction; none for a source that does not say)
  std::shared_ptr<const depz::geometry::Calibration> target;
  int64_t index = -1;
  std::optional<std::array<double, 4>> correction;
  if (p->source->replay) {
    depz::recording::ReplayEpoch e = at != nullptr ? *at : p->source->replay->active_epoch();
    target = std::move(e.calibration);
    index = e.index;
    correction = e.correction;
  } else {
    target = p->source->active_calibration();
  }
  if (!target) return false;
  {
    std::lock_guard<std::mutex> lock(p->calmu);
    // made before the source had one (a program's source gives its first at its open):
    // the source's base is what the pipeline's own was made from
    if (!p->last_source_cal) p->last_source_cal = p->source->base_calibration();
    if (target == p->last_source_cal) return false;  // the same epoch (one object per packet)
  }
  // The eye layout is the source's, fixed at the open: a calibration whose number of eyes
  // differs mid-replay (a recording that does not follow the format) is not adopted - the
  // pipeline stops on it (Python: _sync_calibration_to_source; porting.md "Its calibration").
  {
    const std::shared_ptr<const depz::geometry::Calibration> base = pipeline_base_calibration(p);
    std::lock_guard<std::mutex> lock(p->calmu);
    const std::shared_ptr<const depz::geometry::Calibration> &current = p->in_force ? p->in_force : base;
    if (current && current->is_stereo() != target->is_stereo()) {
      const bool was = current->is_stereo(), now = target->is_stereo();
      throw DepzError(DEPZ_E_CALIBRATION_MALFORMED,
                      std::string("the source's calibration changed its eye layout (") +
                          (was ? "two eyes" : "one eye") + " -> " + (now ? "two eyes" : "one eye") + ")",
                      std::string("{\"calibration\": \"is_stereo\", \"was\": ") + (was ? "true" : "false") +
                          ", \"now\": " + (now ? "true" : "false") + "}");
    }
  }
  // A new epoch: adopted through the calibration's update (Python: target._to_dict(), then
  // _apply_update on the override), as the runtime patches are.
  nlohmann::ordered_json patch = nlohmann::ordered_json::parse(target->to_json());
  // Frames in flight were rectified with the old layout: put out with it.
  if (depz::base::complete_in_flight(p)) return true;  // a seek or a step adopted its own position's
  // Recalibration on: it owns the stereo geometry; a replayed patch would overwrite its
  // correction, so the SDK parameters flow but the recorded cameras block does not.
  const bool cameras_kept = p->recal_session && p->recal_session->owns_geometry();
  if (cameras_kept) patch.erase("cameras");
  std::string mode;
  {
    std::lock_guard<std::mutex> lock(p->qmu);
    mode = p->replay_calibration_mode;
  }
  const std::shared_ptr<const depz::geometry::Calibration> base = pipeline_base_calibration(p);
  {
    std::lock_guard<std::mutex> lock(p->calmu);
    const std::shared_ptr<const depz::geometry::Calibration> &current = p->in_force ? p->in_force : base;
    if (!current) return false;
    if (mode == "exclude_controls") {
      // the pipeline's control values stay (the user's preferences win)
      for (const auto &c : current->control_list()) patch.erase(c.name);
    }
    std::unique_ptr<depz::geometry::Calibration> next = current->clone();
    next->apply_update(patch.dump());
    p->in_force = std::shared_ptr<const depz::geometry::Calibration>(std::move(next));
    // in the same lock as in_force: no reader sees the new calibration before its canvas
    if (placing) p->adopting = p->in_force;
    p->adopted_whole = mode == "all" && !cameras_kept ? p->in_force : nullptr;
    p->adopted_index = index;
    p->last_source_cal = std::move(target);
    p->correction = correction;
    if (mode == "all") {
      // the packet's control values replace the pipeline's (the reference sets them on the
      // override, where its controls live)
      bool changed = false;
      for (auto it = p->cal_controls.begin(); it != p->cal_controls.end();) {
        if (patch.contains(it->first)) {
          it = p->cal_controls.erase(it);
          changed = true;
        } else {
          ++it;
        }
      }
      if (changed) p->cal_controls_version++;
    }
  }
#if DEPZ_BASE_TEST_SEAMS
  if (placing && p->after_adoption) p->after_adoption();  // the test seam (objects.hpp)
#endif
  return false;
}

}  // namespace depz::detail

extern "C" {

// The base calibration read when the camera was resolved; without one (a build
// without the closed part) the closed call says unavailable.
DEPZ_API depz_status depz_camera_calibration(const depz_camera *c, depz_calibration **out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (c != nullptr && out != nullptr && c->base) {
      *out = depz::detail::Ref<depz_calibration>::share(c->base.get()).give();
      return DEPZ_OK;
    }
    if (c != nullptr && depz::platform::devices_blocked())  // a test run: the camera's flash is not read
      return guarded([&]() -> depz_status {
        depz::platform::refuse_if_devices_blocked(c->os_id);
        return DEPZ_OK;
      });
    DEPZ_CLOSED_CALL(base_hooks(), camera_calibration, c, out);
  });
}

// A camera's stored correction without a pipeline: the closed part's (its correction store).
DEPZ_API depz_status depz_camera_stored_correction(const depz_camera *c, int32_t *stored, double terms[4]) {
  DEPZ_CLOSED_CALL(base_hooks(), camera_stored_correction, c, stored, terms);
}

DEPZ_API depz_status depz_camera_corrected_calibration(const depz_camera *c, depz_calibration **out) {
  DEPZ_CLOSED_CALL(base_hooks(), camera_corrected_calibration, c, out);
}

DEPZ_API depz_status depz_camera_clear_correction(depz_camera *c) {
  DEPZ_CLOSED_CALL(base_hooks(), camera_clear_correction, c);
}

DEPZ_API depz_status depz_calibration_info(const depz_calibration *cal, depz_calibration_info_t *out) {
  return guarded([&]() -> depz_status {
    if (cal == nullptr) return depz::detail::null_argument("cal");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    const depz::geometry::Calibration &c = *cal->cal;
    depz_calibration_info_t v{};
    v.struct_size = sizeof v;
    v.is_stereo = c.is_stereo() ? 1 : 0;
    v.baseline_m = c.baseline_m();  // 0 for a mono calibration, as the reference's Calibration.baseline_m
    const auto size = c.image_size();
    v.image_width = size[0];
    v.image_height = size[1];
    // LensModel: opencv5, opencv8, kb4, eucm, splined
    if (depz_status bad = depz::detail::copy_text(v.lens_model, c.lens_model(), "lens_model")) return bad;
    v.focal_native_px = c.focal_native_px();
    v.focal_canvas_px = c.layout() != nullptr ? c.focal_canvas_px() : kNaN;
    // Python Calibration.range_factor_m(): focal * baseline / image width, None (NaN) unless
    // stereo and above 0
    const double rf = size[0] > 0 ? v.focal_native_px * v.baseline_m / size[0] : kNaN;
    v.range_factor_m = v.is_stereo && rf > 0.0 ? rf : kNaN;
    depz::detail::write_out(out, v);
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_calibration_to_json(const depz_calibration *cal, char *buf, size_t cap, size_t *needed) {
  return guarded([&]() -> depz_status {
    if (cal == nullptr) return depz::detail::null_argument("cal");
    return depz::detail::write_text(cal->cal->to_json(), buf, cap, needed);
  });
}

DEPZ_API void depz_calibration_release(depz_calibration *cal) {
  depz::detail::guarded_void([&] {
    depz::detail::release(cal);
  });
}

DEPZ_API depz_status depz_calibration_from_json(const char *json, depz_calibration **out) {
  return depz::detail::guarded([&]() -> depz_status {
    const auto *hooks = depz::geometry::geometry_hooks();
    if (hooks == nullptr || hooks->calibration_from_json == nullptr)
      return depz::detail::closed_unavailable("depz_calibration_from_json");
    return geometry_call([&]() -> depz_status {
      if (out == nullptr) return null_argument("out");
      *out = nullptr;
      if (json == nullptr) return null_argument("json");
      return give(hooks->calibration_from_json(json), out);
    });
  });
}

DEPZ_API depz_status depz_calibration_rescaled(const depz_calibration *cal, int32_t width, int32_t height,
                                               depz_calibration **out) {
  return depz::detail::guarded([&]() -> depz_status {
    return geometry_call([&]() -> depz_status {
      if (out == nullptr) return null_argument("out");
      *out = nullptr;
      if (cal == nullptr) return null_argument("cal");
      if (width < 1 || height < 1)
        return fail(DEPZ_E_INVALID_ARGUMENT, "the image size must be whole numbers > 0",
                    "{\"width\": " + std::to_string(width) + ", \"height\": " + std::to_string(height) + "}");
      // Python: type(self)._from_dict(self._to_dict()) adapted to the size (no canvas)
      const auto *hooks = depz::geometry::geometry_hooks();
      if (hooks == nullptr || hooks->calibration_from_json == nullptr)
        return depz::detail::closed_unavailable("depz_calibration_rescaled");
      auto c = hooks->calibration_from_json(cal->cal->to_json());
      const auto size = c->image_size();
      if (std::fabs(static_cast<double>(width) / size[0] - static_cast<double>(height) / size[1]) >= 1e-6)
        return fail(DEPZ_E_INVALID_ARGUMENT, "not a uniform scale of the calibration's image size",
                    "{\"calibration_width\": " + std::to_string(size[0]) + ", \"calibration_height\": " +
                        std::to_string(size[1]) + ", \"eye_width\": " + std::to_string(width) +
                        ", \"eye_height\": " + std::to_string(height) + "}");
      c->adapt_to_resolution(width, height);
      return give(std::move(c), out);
    });
  });
}

DEPZ_API depz_status depz_calibration_control_count(const depz_calibration *cal, size_t *n) {
  return depz::detail::guarded([&]() -> depz_status {
    return geometry_call([&]() -> depz_status {
      if (cal == nullptr) return null_argument("cal");
      if (n == nullptr) return null_argument("n");
      *n = cal->cal->control_list().size();
      return DEPZ_OK;
    });
  });
}

DEPZ_API depz_status depz_calibration_control_at(const depz_calibration *cal, size_t i, depz_control_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    return geometry_call([&]() -> depz_status {
      if (cal == nullptr) return null_argument("cal");
      if (depz_status bad = depz::detail::check_out(out)) return bad;
      const auto cs = cal->cal->control_list();
      if (i >= cs.size())
        return fail(DEPZ_E_INVALID_ARGUMENT, "no control at this index",
                    "{\"index\": " + std::to_string(i) + ", \"count\": " + std::to_string(cs.size()) + "}");
      const auto &c = cs[i];
      depz_control_t v{};
      v.struct_size = sizeof v;
      if (depz_status bad = depz::detail::copy_text(v.name, c.name, "name")) return bad;
      if (depz_status bad = depz::detail::copy_text(v.label, c.label, "label")) return bad;
      if (depz_status bad = depz::detail::copy_text(v.unit, c.unit, "unit")) return bad;
      v.writable = 1;
      if (c.is_text) {
        v.type = DEPZ_CONTROL_ENUM;
        v.is_text = 1;
        v.min = v.max = v.step = v.value = v.default_value = kNaN;
        if (depz_status bad = depz::detail::copy_text(v.value_text, c.value_text, "value_text")) return bad;
        if (depz_status bad = depz::detail::copy_text(v.default_text, c.default_text, "default_text")) return bad;
        v.enum_count = static_cast<int32_t>(c.members.size());
      } else {
        v.type = DEPZ_CONTROL_FLOAT;
        v.min = c.min;
        v.max = c.max;
        v.step = c.step;
        v.value = c.value;
        v.default_value = c.default_value;
      }
      // Python's Control: a value and a default are None or given. A calibration's control
      // (a ControlOwner's descriptor) has the default it is declared with and the value it was
      // seeded with or set to; the record says which it has (a word: not empty; a number: not
      // NaN), as the pipeline's DEPZ_SCOPE_CALIBRATION does (common/controls.cpp fill).
      v.has_value = (c.is_text ? !c.value_text.empty() : !std::isnan(c.value)) ? 1 : 0;
      v.has_default = (c.is_text ? !c.default_text.empty() : !std::isnan(c.default_value)) ? 1 : 0;
      depz::detail::write_out(out, v);
      return DEPZ_OK;
    });
  });
}

DEPZ_API depz_status depz_calibration_control_enum_member(const depz_calibration *cal, const char *name, size_t i,
                                                          depz_enum_member_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    return geometry_call([&]() -> depz_status {
      if (cal == nullptr) return null_argument("cal");
      if (name == nullptr) return null_argument("name");
      if (depz_status bad = depz::detail::check_out(out)) return bad;
      const auto cs = cal->cal->control_list();
      const auto *c = find_control(cs, name);
      if (c == nullptr) return unknown_control(name);
      if (i >= c->members.size())
        return fail(DEPZ_E_INVALID_ARGUMENT, "no enum member at this index",
                    "{\"control\": " + depz::detail::json_string(name) + ", \"index\": " + std::to_string(i) + "}");
      depz_enum_member_t v{};
      v.struct_size = sizeof v;
      v.value = kNaN;
      if (depz_status bad = depz::detail::copy_text(v.value_text, c->members[i], "value_text")) return bad;
      if (depz_status bad = depz::detail::copy_text(v.label, c->members[i], "label")) return bad;
      depz::detail::write_out(out, v);
      return DEPZ_OK;
    });
  });
}

DEPZ_API depz_status depz_calibration_with_control_number(const depz_calibration *cal, const char *name,
                                                          double value, depz_calibration **out) {
  return depz::detail::guarded([&]() -> depz_status {
    return geometry_call([&]() -> depz_status {
      if (out == nullptr) return null_argument("out");
      *out = nullptr;
      if (cal == nullptr) return null_argument("cal");
      if (name == nullptr) return null_argument("name");
      if (find_control(cal->cal->control_list(), name) == nullptr) return unknown_control(name);
      auto c = cal->cal->clone();
      c->set_control_number(name, value);
      return give(std::move(c), out);
    });
  });
}

DEPZ_API depz_status depz_calibration_with_control_text(const depz_calibration *cal, const char *name,
                                                        const char *value, depz_calibration **out) {
  return depz::detail::guarded([&]() -> depz_status {
    return geometry_call([&]() -> depz_status {
      if (out == nullptr) return null_argument("out");
      *out = nullptr;
      if (cal == nullptr) return null_argument("cal");
      if (name == nullptr) return null_argument("name");
      if (value == nullptr) return null_argument("value");
      if (find_control(cal->cal->control_list(), name) == nullptr) return unknown_control(name);
      auto c = cal->cal->clone();
      c->set_control_text(name, value);
      return give(std::move(c), out);
    });
  });
}

DEPZ_API depz_status depz_calibration_with_canvas(const depz_calibration *cal, const depz_canvas_options_t *opt,
                                                  depz_calibration **out) {
  return depz::detail::guarded([&]() -> depz_status {
    return geometry_call([&]() -> depz_status {
      if (out == nullptr) return null_argument("out");
      *out = nullptr;
      if (cal == nullptr) return null_argument("cal");
      if (opt == nullptr) return null_argument("opt");
      if (opt->struct_size < offsetof(depz_canvas_options_t, eye_width))
        return fail(DEPZ_E_UNSUPPORTED_VERSION, "the struct_size of depz_canvas_options_t is too small to read");
      const depz_canvas_options_t o = depz::detail::read_in(opt, depz_canvas_options_init);
      const auto eye = eye_of(o.eye);
      if (!eye) return bad_eye(o.eye);
      std::optional<std::array<int32_t, 2>> eye_size;
      if (o.eye_width != 0 || o.eye_height != 0) eye_size = std::array<int32_t, 2>{o.eye_width, o.eye_height};
      std::optional<depz::geometry::InferenceRoi> roi;
      if (o.roi != nullptr) {
        if (o.roi->struct_size < sizeof(depz_roi_t))
          return fail(DEPZ_E_UNSUPPORTED_VERSION, "the struct_size of depz_roi_t is too small to read");
        roi = depz::geometry::InferenceRoi{o.roi->x, o.roi->y, o.roi->w, o.roi->h, o.roi->frame_width};
      }
      if (o.right_shift_px < 0)
        return fail(DEPZ_E_INVALID_ARGUMENT, "right_shift_px must not be negative");
      // The view window (a wide-angle calibration; a pinhole one ignores it): view_set 0,
      // or a struct_size before it, is the default window.
      depz::view::Request view;
      if (o.view_set != 0) {
        const depz::view::Projection all[] = {depz::view::Projection::plane, depz::view::Projection::cylinder,
                                              depz::view::Projection::sphere,
                                              depz::view::Projection::stereographic};
        if (o.view_projection != DEPZ_VIEW_AUTO) {
          bool known = false;
          for (auto p : all)
            if (static_cast<int32_t>(p) == o.view_projection) {
              view.projection = depz::view::projection_name(p);
              known = true;
            }
          if (!known)
            return fail(DEPZ_E_INVALID_ARGUMENT, "not a view projection",
                        "{\"view_projection\": " + std::to_string(o.view_projection) + "}");
        }
        view.coverage = o.view_coverage;
        view.azimuth_deg = o.view_azimuth_deg;
        view.elevation_deg = o.view_elevation_deg;
        view.check_and_clamp();
      }
      auto c = cal->cal->clone();
      c->prepare_canvas(eye_size, o.canvas_width, o.canvas_height, roi ? &*roi : nullptr, o.right_shift_px, *eye,
                        c->supports_view() ? &view : nullptr);
      return give(std::move(c), out);
    });
  });
}

DEPZ_API depz_status depz_calibration_canvas_layout(const depz_calibration *cal, depz_canvas_layout_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    return geometry_call([&]() -> depz_status {
      if (cal == nullptr) return null_argument("cal");
      if (depz_status bad = depz::detail::check_out(out)) return bad;
      depz_canvas_layout_t v{};
      if (!layout_of(*cal->cal, v)) return no_canvas();
      depz::detail::write_out(out, v);
      return DEPZ_OK;
    });
  });
}

DEPZ_API depz_status depz_calibration_canvas_projection(const depz_calibration *cal, depz_eye eye, double out[12]) {
  return depz::detail::guarded([&]() -> depz_status {
    return geometry_call([&]() -> depz_status {
      if (cal == nullptr) return null_argument("cal");
      if (out == nullptr) return null_argument("out");
      const auto &c = *cal->cal;
      if (c.layout() == nullptr) return no_canvas();
      std::optional<depz::geometry::Mat34> P;
      if (eye == DEPZ_EYE_DEFAULT) {
        P = c.P_eye_canvas();
      } else {
        const auto e = eye_of(eye, false);
        if (!e) return bad_eye(eye);
        if (*e == depz::geometry::Eye::right && !c.is_stereo())
          return fail(DEPZ_E_INVALID_ARGUMENT, "a mono calibration has no right eye");
        P = c.P_canvas(*e);
      }
      if (!P) return fail(DEPZ_E_UNAVAILABLE, "a view window has no projection matrix (depz_calibration_view)");
      std::memcpy(out, P->data(), sizeof(double) * 12);
      return DEPZ_OK;
    });
  });
}

DEPZ_API depz_status depz_calibration_view_direction_of_raw(const depz_calibration *cal, double x, double y,
                                                            depz_eye eye, double *azimuth_deg,
                                                            double *elevation_deg) {
  return depz::detail::guarded([&]() -> depz_status {
    return geometry_call([&]() -> depz_status {
      if (cal == nullptr) return null_argument("cal");
      if (azimuth_deg == nullptr) return null_argument("azimuth_deg");
      if (elevation_deg == nullptr) return null_argument("elevation_deg");
      if (!std::isfinite(x)) return fail(DEPZ_E_INVALID_ARGUMENT, "x must be a finite number");
      if (!std::isfinite(y)) return fail(DEPZ_E_INVALID_ARGUMENT, "y must be a finite number");
      const auto e = eye_of(eye);
      if (!e) return bad_eye(eye);
      const auto &c = *cal->cal;
      if (*e == depz::geometry::Eye::right && !c.is_stereo())
        return fail(DEPZ_E_INVALID_ARGUMENT, "a mono calibration has no right eye");
      if (!c.supports_view()) return fail(DEPZ_E_UNAVAILABLE, "a pinhole calibration has no view window");
      const std::array<double, 2> d = c.view_direction_of_raw(x, y, *e);
      *azimuth_deg = d[0];
      *elevation_deg = d[1];
      return DEPZ_OK;
    });
  });
}

DEPZ_API depz_status depz_calibration_eye_rectification(const depz_calibration *cal, depz_eye eye,
                                                        depz_eye_rectification_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    return geometry_call([&]() -> depz_status {
      if (cal == nullptr) return null_argument("cal");
      if (depz_status bad = depz::detail::check_out(out)) return bad;
      const auto &c = *cal->cal;
      // The reference's order: the lens (a wide-angle one has no pinhole eye whichever eye is named), then the eye.
      const auto r = c.eye_rectification(depz::geometry::Eye::left);
      if (!r) return fail(DEPZ_E_UNAVAILABLE, "a wide-angle lens has no pinhole model of its raw eye");
      const auto e = eye_of(eye);
      if (!e) return bad_eye(eye);
      if (*e == depz::geometry::Eye::right && !c.is_stereo())
        return fail(DEPZ_E_INVALID_ARGUMENT, "a mono calibration has no right eye");
      const auto er = *e == depz::geometry::Eye::right ? c.eye_rectification(*e) : r;
      depz_eye_rectification_t v{};
      v.width = c.image_size()[0];
      v.height = c.image_size()[1];
      std::memcpy(v.K, er->K.data(), sizeof v.K);
      std::memcpy(v.D, er->D.data(), sizeof v.D);
      std::memcpy(v.R, er->R.data(), sizeof v.R);
      std::memcpy(v.P, er->P.data(), sizeof v.P);
      depz::detail::write_out(out, v);
      return DEPZ_OK;
    });
  });
}

DEPZ_API depz_status depz_calibration_canvas_map(const depz_calibration *cal, depz_eye eye, int16_t *xy,
                                                 uint16_t *index, size_t pixels) {
  return depz::detail::guarded([&]() -> depz_status {
    return geometry_call([&]() -> depz_status {
      if (cal == nullptr) return null_argument("cal");
      if (xy == nullptr) return null_argument("xy");
      if (index == nullptr) return null_argument("index");
      const auto e = eye_of(eye);
      if (!e) return bad_eye(eye);
      const auto &c = *cal->cal;
      if (c.layout() == nullptr) return no_canvas();
      const depz::geometry::FixedMap *m = c.map(*e);
      if (m == nullptr) return fail(DEPZ_E_INVALID_ARGUMENT, "a mono calibration has no right eye");
      const size_t n = static_cast<size_t>(m->width) * static_cast<size_t>(m->height);
      if (pixels != n)
        return fail(DEPZ_E_INVALID_ARGUMENT, "pixels is not canvas_width * canvas_height",
                    "{\"pixels\": " + std::to_string(pixels) + ", \"expected\": " + std::to_string(n) + "}");
      std::memcpy(xy, m->xy.data(), sizeof(int16_t) * 2 * n);
      std::memcpy(index, m->index.data(), sizeof(uint16_t) * n);
      return DEPZ_OK;
    });
  });
}

DEPZ_API depz_status depz_calibration_rectify(const depz_calibration *cal, depz_eye eye, const depz_image_t *raw,
                                              void *out, int32_t out_stride_bytes) {
  return depz::detail::guarded([&]() -> depz_status {
    return geometry_call([&]() -> depz_status {
      if (cal == nullptr) return null_argument("cal");
      if (raw == nullptr) return null_argument("raw");
      if (out == nullptr) return null_argument("out");
      const auto e = eye_of(eye);
      if (!e) return bad_eye(eye);
      if (raw->struct_size < sizeof(depz_image_t))
        return fail(DEPZ_E_UNSUPPORTED_VERSION, "the struct_size of depz_image_t is too small to read");
      if (raw->format != DEPZ_PIX_BGR8 || raw->data == nullptr || raw->width < 1 || raw->height < 1 ||
          raw->stride_bytes < int64_t{3} * raw->width)
        return fail(DEPZ_E_INVALID_ARGUMENT, "the raw eye must be a BGR8 image");
      const auto &c = *cal->cal;
      if (c.layout() == nullptr) return no_canvas();
      const depz::geometry::FixedMap *m = c.map(*e);
      if (m == nullptr) return fail(DEPZ_E_INVALID_ARGUMENT, "a mono calibration has no right eye");
      if (out_stride_bytes < 3 * m->width)
        return fail(DEPZ_E_INVALID_ARGUMENT, "out_stride_bytes is less than 3 * canvas_width");
      const cv::Mat src(raw->height, raw->width, CV_8UC3, const_cast<void *>(raw->data),
                        static_cast<size_t>(raw->stride_bytes));
      const cv::Mat m1(m->height, m->width, CV_16SC2, const_cast<int16_t *>(m->xy.data()));
      const cv::Mat m2(m->height, m->width, CV_16UC1, const_cast<uint16_t *>(m->index.data()));
      cv::Mat dst(m->height, m->width, CV_8UC3, out, static_cast<size_t>(out_stride_bytes));
      const int border = c.border() == depz::geometry::Border::replicate ? cv::BORDER_REPLICATE : cv::BORDER_CONSTANT;
      depz::sources::remap_bgr(src, dst, m1, m2, border);
      if (dst.data != out) return fail(DEPZ_E_INTERNAL, "remap did not write the caller's buffer");
      return DEPZ_OK;
    });
  });
}

DEPZ_API depz_status depz_calibration_disparity_to_depth(const depz_calibration *cal, const float *disparity,
                                                         int32_t width, int32_t height, float *depth) {
  return depz::detail::guarded([&]() -> depz_status {
    return geometry_call([&]() -> depz_status {
      if (cal == nullptr) return null_argument("cal");
      if (disparity == nullptr) return null_argument("disparity");
      if (depth == nullptr) return null_argument("depth");
      if (width < 1 || height < 1) return fail(DEPZ_E_INVALID_ARGUMENT, "width and height must be > 0");
      cal->cal->disparity_to_depth(disparity, width, height, depth);
      return DEPZ_OK;
    });
  });
}

DEPZ_API depz_status depz_calibration_depth_to_point_cloud(const depz_calibration *cal, const float *depth,
                                                           int32_t width, int32_t height, float *points) {
  return depz::detail::guarded([&]() -> depz_status {
    return geometry_call([&]() -> depz_status {
      if (cal == nullptr) return null_argument("cal");
      if (depth == nullptr) return null_argument("depth");
      if (points == nullptr) return null_argument("points");
      if (width < 1 || height < 1) return fail(DEPZ_E_INVALID_ARGUMENT, "width and height must be > 0");
      cal->cal->depth_to_point_cloud(depth, width, height, points);
      return DEPZ_OK;
    });
  });
}


DEPZ_API depz_status depz_pipeline_calibration(depz_pipeline *p, depz_calibration **out) {
  return guarded([&]() -> depz_status {
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
    if (p == nullptr) return depz::detail::null_argument("p");
    return depz::detail::give_snapshot(depz::detail::pipeline_active_calibration(p),
                                       "no calibration: its source has none (a program's own source), or the "
                                       "calibration needs the closed part",
                                       out);
  });
}

DEPZ_API depz_status depz_pipeline_set_calibration(depz_pipeline *p, const depz_calibration *cal) {
  DEPZ_CLOSED_CALL(base_hooks(), pipeline_set_calibration, p, cal);
}

DEPZ_API depz_status depz_pipeline_apply_correction(depz_pipeline *p, double pitch, double roll, double yaw,
                                                    double ty) {
  DEPZ_CLOSED_CALL(base_hooks(), pipeline_apply_correction, p, pitch, roll, yaw, ty);
}

}  // extern "C"
