// SPDX-License-Identifier: Apache-2.0
//
// The depth stage: a stage like a program's own (depz_stage_create), over an
// inference of libdepz_inference. Python: depz_camera_sdk_depth.DepthStage with
// its Postprocessor (postprocess.py).
//
// It asks for a canvas of the model's input size (requested_canvas), runs the
// model on the pipeline's canvases, and makes of its output, cropped to the
// layout's valid region: the disparity (the offset added back, the disparity
// filters), the depth (from the canvas's calibration, the depth filters) and the
// point cloud (the cloud filters), each when the frame wants it or a wanted one
// needs it. The canvas's calibration, the streams the frame wants and the
// offset rule are libdepz's (common/image_ops.h). A source without a
// calibration (a program's own) gives canvases as captured, no layout: the
// stage then gives the model's map of the whole canvas, and depth only from a
// model that outputs depth.
//
// Its scopes of controls (depz_control_*): the stage's own (disparity_offset_px,
// mono_eye: kept in the pipeline's configuration), the inference's, and one per filter
// of its chain (DEPZ_SCOPE_FILTER with the filter's slug).
#include <depz/depth.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>
#include <mutex>
#include <string_view>
#include <string>
#include <vector>

#include "base/objects.hpp"
#include "common/abi.hpp"
#include "common/controls.hpp"
#include "common/image_ops.h"
#include "depth/depth_maps.hpp"
#include "filters/filter_controls.hpp"
#include "filters/filters.hpp"
#include "inference/objects.hpp"

namespace {

namespace ctl = depz::controls;
namespace fl = depz::filters;
using depz::detail::DepzError;

// depz_stage and depz_pipeline are libdepz's objects (base/objects.hpp), depz_inference and
// its controls' owner libdepz_inference's (inference/objects.hpp; one build, one layout);
// their type information stays hidden in those libraries, so UBSan's vptr check, which
// needs it, is off where this library reaches into them.
#if defined(__GNUC__) || defined(__clang__)
#define DEPZ_LIBDEPZ_OBJECT __attribute__((no_sanitize("vptr")))
#else
#define DEPZ_LIBDEPZ_OBJECT
#endif

ctl::ControlDef number(std::string name, std::string label, std::string unit, ctl::Type type, double def, double min,
                       double max, double step) {
  ctl::ControlDef c;
  c.name = std::move(name);
  c.label = std::move(label);
  c.unit = std::move(unit);
  c.type = type;
  c.default_value = ctl::Value::of(def);
  c.min = min;
  c.max = max;
  c.step = step;
  return c;
}

// The depth stage's own controls (stage.py DepthStage): the pipeline's config holds their
// values (the worker reads them for each frame's info), so the stage stores them there.
const std::vector<ctl::ControlDef> &stage_definitions() {
  static const std::vector<ctl::ControlDef> defs = [] {
    std::vector<ctl::ControlDef> d;
    d.push_back(number("disparity_offset_px", "Disparity offset", "px", ctl::Type::int_, 0, 0, 1024, 1));
    ctl::ControlDef eye;
    eye.name = "mono_eye";
    eye.label = "Eye of a mono model";
    eye.type = ctl::Type::enum_;
    eye.members = {{ctl::Value::of(std::string("left")), "Left"}, {ctl::Value::of(std::string("right")), "Right"}};
    eye.default_value = eye.members.front().value;
    d.push_back(eye);
    return d;
  }();
  return defs;
}

class StageControls : public ctl::Owner {
 public:
  depz_pipeline *p = nullptr;  // set by Scopes::owner, under p->ctlmu
  std::span<const ctl::ControlDef> definitions() const override { return stage_definitions(); }
  DEPZ_LIBDEPZ_OBJECT std::optional<ctl::Value> get(const ctl::ControlDef &c) const override {
    if (c.name == "disparity_offset_px") return ctl::Value::of(static_cast<double>(p->config.disparity_offset_px));
    return ctl::Value::of(std::string(p->config.mono_eye == DEPZ_EYE_RIGHT ? "right" : "left"));
  }
  // Both shape the canvas (requested_canvas): a change builds it again before the next
  // frame (the reference's _change_stage, when the merged request changed). Once the canvas
  // is built, a value it refuses (a disparity offset on a fisheye or splined calibration:
  // no shifted window) is taken back and is this set's error (_set_stage_control_now's
  // undo), so the next rebuild never meets it.
  DEPZ_LIBDEPZ_OBJECT void store(const ctl::ControlDef &c, const ctl::Value &v) override {
    if (c.name == "disparity_offset_px") {
      const auto offset = static_cast<int32_t>(v.number);
      const int32_t previous = p->config.disparity_offset_px;
      if (offset == previous) return;
      p->config.disparity_offset_px = offset;
      if (const depz_status s = check_canvas(); s != DEPZ_OK) {
        p->config.disparity_offset_px = previous;
        throw_last_error(s);
      }
      p->canvas_dirty = true;
    } else {
      const depz_eye eye = v.text == "right" ? DEPZ_EYE_RIGHT : DEPZ_EYE_LEFT;
      const depz_eye previous = p->config.mono_eye;
      const bool was_pinned = p->mono_eye_pinned;
      // the caller's choice now: a replay stops following the recorded eye (DepthStage._pin)
      p->mono_eye_pinned = true;
      if (eye == previous) return;
      p->config.mono_eye = eye;
      if (const depz_status s = check_canvas(); s != DEPZ_OK) {
        p->config.mono_eye = previous;
        p->mono_eye_pinned = was_pinned;
        throw_last_error(s);
      }
      p->canvas_dirty = true;
    }
  }
  std::string owner_name() const override { return "depth"; }

 private:
  depz_status check_canvas() const { return ops != nullptr ? ops->pipeline_check_canvas(p) : DEPZ_OK; }
  // libdepz's failure (its code, message and details on this thread) as this store's DepzError.
  [[noreturn]] static void throw_last_error(depz_status s) {
    depz_error_t e{};
    e.struct_size = sizeof e;
    depz_last_error(&e);
    std::string details;
    size_t needed = 0;
    if (depz_last_error_details(nullptr, 0, &needed) == DEPZ_E_INVALID_ARGUMENT && needed > 0) {
      details.assign(needed, '\0');
      if (depz_last_error_details(details.data(), details.size(), &needed) == DEPZ_OK) details.resize(needed - 1);
      else details.clear();
    }
    throw DepzError(s, e.code == s ? std::string(e.message) : std::string(depz_status_name(s)), details);
  }

 public:
  const depz_internal_image_ops_t *ops = nullptr;  // set with p (libdepz's table)
};

// The inference scope of the depth stage (Python: DepthStage._scopes()["inference"], the
// stage's model, a ControlOwner): the model's own controls, never a copy. The closed part
// keeps them on the inference object (depz_inference::controls: its model's declarations,
// values and coercion); an own model has none. Every call is under the inference's mutex,
// so a set waits for a running infer. The same owner without a pipeline:
// depz_inference_control_set_number / _text (src/inference/inference.cpp; porting.md,
// n/inference-controls).
class InferenceControls : public ctl::Owner {
 public:
  DEPZ_LIBDEPZ_OBJECT InferenceControls(depz_inference *inf, std::string slug)
      : inf_(inf), slug_(std::move(slug)) {}
  DEPZ_LIBDEPZ_OBJECT std::span<const ctl::ControlDef> definitions() const override {
    std::lock_guard<std::mutex> lock(inf_->mutex);
    return inf_->controls ? inf_->controls->definitions() : std::span<const ctl::ControlDef>{};
  }
  DEPZ_LIBDEPZ_OBJECT std::optional<ctl::Value> get(const ctl::ControlDef &c) const override {
    std::lock_guard<std::mutex> lock(inf_->mutex);
    return inf_->controls ? inf_->controls->get(c) : std::nullopt;
  }
  DEPZ_LIBDEPZ_OBJECT void store(const ctl::ControlDef &c, const ctl::Value &v) override {
    std::lock_guard<std::mutex> lock(inf_->mutex);
    if (inf_->controls) inf_->controls->store(c, v);
  }
  // The model's control_set (its coercion), not this owner's.
  DEPZ_LIBDEPZ_OBJECT std::optional<ctl::Value> set(std::string_view name, double value) override {
    std::unique_lock<std::mutex> lock(inf_->mutex);
    if (!inf_->controls) {
      lock.unlock();
      return Owner::set(name, value);  // no controls: NOT_FOUND
    }
    return inf_->controls->set(name, value);
  }
  DEPZ_LIBDEPZ_OBJECT std::optional<ctl::Value> set(std::string_view name, std::string_view value) override {
    std::unique_lock<std::mutex> lock(inf_->mutex);
    if (!inf_->controls) {
      lock.unlock();
      return Owner::set(name, value);
    }
    return inf_->controls->set(name, value);
  }
  DEPZ_LIBDEPZ_OBJECT std::string owner_name() const override {
    std::lock_guard<std::mutex> lock(inf_->mutex);
    return inf_->controls ? inf_->controls->owner_name() : slug_;
  }

 private:
  depz_inference *inf_;  // the stage's reference
  std::string slug_;
};

using depz::filters::FilterControls;

struct DepthStage : ctl::Scopes, depz::base::AsyncStage {
  depz_inference *inf = nullptr;  // one reference
  depz_inference_info_t info{};
  std::mutex inf_mu;  // prepare (intrinsics) and warmup may run at once: start's two threads
  const depz_internal_image_ops_t *ops = nullptr;
  std::vector<std::unique_ptr<fl::Filter>> filters = fl::default_chain();
  std::vector<std::unique_ptr<FilterControls>> filter_controls;  // one per filter, in the chain's order
  depz_stage_geometry_t geometry{};
  std::vector<float> out, disparity, depth, cloud;
  StageControls stage_controls;
  std::unique_ptr<InferenceControls> inference_controls;

  // depz_pipeline_filter_reset: asked from any thread, done by process before its next frame.
  std::unique_ptr<std::atomic<bool>[]> reset_asked;

  DepthStage() : reset_asked(new std::atomic<bool>[filters.size()]) {
    for (auto &f : filters) filter_controls.push_back(std::make_unique<FilterControls>(*f));
    for (size_t i = 0; i < filters.size(); i++) reset_asked[i] = false;
  }

  bool reset_filter(std::string_view slug) override {
    for (size_t i = 0; i < filters.size(); i++)
      if (slug == filters[i]->slug()) {
        reset_asked[i] = true;
        return true;
      }
    return false;
  }

  // The resets asked since the last frame (the worker, before it runs the filters).
  void take_resets() {
    for (size_t i = 0; i < filters.size(); i++)
      if (reset_asked[i].exchange(false)) filters[i]->reset();
  }

  // Called under the pipeline's ctlmu, which the worker holds while the stages run.
  ctl::Owner *owner(depz_pipeline *p, depz_scope sc, std::string_view name) override {
    if (sc == DEPZ_SCOPE_STAGE) {
      stage_controls.p = p;
      stage_controls.ops = ops;
      return &stage_controls;
    }
    if (sc == DEPZ_SCOPE_INFERENCE) return inference_controls.get();
    if (sc == DEPZ_SCOPE_FILTER)
      for (size_t i = 0; i < filters.size(); i++)
        if (name == filters[i]->slug()) return filter_controls[i].get();
    return nullptr;
  }

  ~DepthStage() override { depz_inference_release(inf); }

  // N5 (base/async_stage.hpp): a network's frame runs on the model's run threads; a
  // classical matcher and an own model as process (the reference's synchronous models).
  depz_status submit(depz_frame *f, std::unique_ptr<depz::base::StagePending> *pending) override;
  int32_t parallel_runs() const override { return inf->runner != nullptr ? inf->runner->parallel_runs() : 1; }
};

// _left_room_px: the columns of real scene the right eye shows left of the maps'
// first column, but never more than the frame has.
int32_t left_room_px(const depz_stage_geometry_t &g) {
  int32_t in_frame = 0;
  if (g.layout_frame_w > 0) {  // a region
    in_frame = g.layout_frame_x;
  } else {
    const double v =
        (static_cast<double>(g.layout_eye_w) * g.layout_scale - static_cast<double>(g.layout_valid_w)) / 2.0;
    in_frame = std::max(0, static_cast<int32_t>(v));  // int() truncates
  }
  return std::min(in_frame, g.layout_pad_x + g.layout_right_shift_px);
}

depz_status requested_canvas(void *user, depz_canvas_request_t *req, int32_t *wanted) {
  auto *st = static_cast<DepthStage *>(user);
  if (st->info.input_width <= 0 || st->info.input_height <= 0) return DEPZ_OK;  // any size: no wish
  req->width = st->info.input_width;
  req->height = st->info.input_height;
  // A mono model sees one eye (the left; on a stereo source libdepz gives the pipeline's
  // mono_eye instead), a stereo one both.
  req->eyes = st->info.mono ? DEPZ_CANVAS_EYE_LEFT : (DEPZ_CANVAS_EYE_LEFT | DEPZ_CANVAS_EYE_RIGHT);
  *wanted = 1;
  return DEPZ_OK;
}

depz_status prepare(void *user, const depz_stage_geometry_t *g) {
  auto *st = static_cast<DepthStage *>(user);
  if (!st->info.mono && !g->is_stereo)
    return depz::detail::fail(DEPZ_E_MODEL_NEEDS_STEREO, "a stereo depth model on a source with one eye",
                              "{\"model\": " + depz::detail::json_string(st->info.model) + "}");
  st->geometry = *g;
  if (g->has_layout) {  // tell the filters what the maps they get now look like
    fl::Context c;
    c.left_room_px = left_room_px(*g);
    c.disparity_floor_px = static_cast<double>(g->layout_right_shift_px);
    // the model's ceiling (the catalog's max_disparity_px, else the own model's; none: 0)
    // plus the shift, as the reference's DepthStage.prepare
    if (st->info.max_disparity_px > 0.0) c.disparity_ceiling_px = st->info.max_disparity_px + c.disparity_floor_px;
    for (auto &f : st->filters) f->set_context(c);
  }
  for (auto &f : st->filters) f->reset();  // the maps changed: no state carries over
  if (!std::isnan(g->fx) && !std::isnan(g->fy)) {
    std::lock_guard<std::mutex> lock(st->inf_mu);
    if (const depz_status s = depz_inference_set_intrinsics(st->inf, g->fx, g->fy, g->cx, g->cy); s != DEPZ_OK)
      return s;
  }
  return DEPZ_OK;
}

// Stage._reset (a replay's seek): the filters forget their frames (temporal_ema's).
void reset(void *user) {
  for (auto &f : static_cast<DepthStage *>(user)->filters) f->reset();
}

depz_status warmup(void *user) {
  auto *st = static_cast<DepthStage *>(user);
  std::lock_guard<std::mutex> lock(st->inf_mu);
  return depz_inference_warmup(st->inf);
}

void run_filters(DepthStage &st, fl::Domain domain, float *data, int32_t w, int32_t h) {
  const int64_t stride = int64_t(w) * (domain == fl::Domain::point_cloud ? 3 : 1) * int64_t(sizeof(float));
  for (auto &f : st.filters)
    if (f->domain() == domain) f->apply(data, w, h, stride);
}

depz_status put(depz_frame *f, depz_image_kind kind, std::vector<float> &data, int32_t w, int32_t h,
                depz_pixel_format format) {
  depz_image_t img{};
  img.struct_size = sizeof img;
  img.data = data.data();
  img.width = w;
  img.height = h;
  img.stride_bytes = w * (format == DEPZ_PIX_XYZ_F32 ? 3 : 1) * static_cast<int32_t>(sizeof(float));
  img.format = format;
  return depz_frame_put_image(f, kind, &img);
}

// The frame's canvases the model reads: a mono model's eye (mono_eye right: the right
// eye's canvas), a stereo model's both.
depz_status canvases(const DepthStage &st, depz_frame *f, depz_image_t &left, depz_image_t &right) {
  const bool stereo_model = !st.info.mono;
  left.struct_size = right.struct_size = sizeof(depz_image_t);
  const depz_image_kind first = !stereo_model && st.geometry.eye == DEPZ_EYE_RIGHT ? DEPZ_IMAGE_CANVAS_RIGHT
                                                                                  : DEPZ_IMAGE_CANVAS_LEFT;
  depz_status s = depz_frame_image(f, first, &left);
  if (s != DEPZ_OK) return s;
  if (stereo_model && (s = depz_frame_image(f, DEPZ_IMAGE_CANVAS_RIGHT, &right)) != DEPZ_OK) return s;
  return DEPZ_OK;
}

depz_status post(DepthStage *st, depz_frame *f, int32_t cw, int32_t ch);

depz_status process(void *user, depz_frame *f) {
  auto *st = static_cast<DepthStage *>(user);
  return depz::detail::guarded([&]() -> depz_status {
    const bool stereo_model = !st->info.mono;
    depz_image_t left{}, right{};
    depz_status s = canvases(*st, f, left, right);
    if (s != DEPZ_OK) return s;
    const int32_t cw = left.width, ch = left.height;
    st->out.assign(size_t(cw) * size_t(ch), 0.0f);
    {
      std::lock_guard<std::mutex> lock(st->inf_mu);
      s = depz_inference_infer(st->inf, &left, stereo_model ? &right : nullptr, st->out.data(),
                               cw * static_cast<int32_t>(sizeof(float)));
    }
    if (s != DEPZ_OK) return s;
    return post(st, f, cw, ch);
  });
}

// The model's map (st->out, the canvas's ch rows of cw floats) into the frame's streams:
// the valid region, the offset, the filters, depth, the cloud (Python: _finish).
depz_status post(DepthStage *st, depz_frame *f, int32_t cw, int32_t ch) {
  return depz::detail::guarded([&]() -> depz_status {
    // the filter resets asked since the last frame, before the filters run (on either path:
    // process's own, an asynchronous inference's completion)
    st->take_resets();
    const depz_stage_geometry_t &g = st->geometry;
    depz_status s = DEPZ_OK;
    // The inference's postprocess: the valid region of the canvas.
    int32_t x0 = 0, y0 = 0, w = cw, h = ch;
    if (g.has_layout) {
      x0 = g.layout_pad_x;
      y0 = g.layout_pad_y;
      w = g.layout_valid_w;
      h = g.layout_valid_h;
      if (x0 < 0 || y0 < 0 || w <= 0 || h <= 0 || x0 + w > cw || y0 + h > ch)
        throw DepzError(DEPZ_E_INTERNAL, "the layout's valid region is not inside the canvas");
    }
    std::vector<float> &map = st->info.outputs_depth ? st->depth : st->disparity;
    map.resize(size_t(w) * size_t(h));
    for (int32_t y = 0; y < h; y++)
      std::copy_n(st->out.data() + size_t(y0 + y) * size_t(cw) + size_t(x0), size_t(w),
                  map.data() + size_t(y) * size_t(w));
    // Postprocessor.process: the maps and which of them the frame gets (depth/depth_maps.hpp).
    const int32_t shift = g.has_layout ? g.layout_right_shift_px : 0;
    depz::depth::MapsMade made;
    s = depz::depth::make_maps(
        st->info.outputs_depth != 0, g.has_layout != 0, shift, st->ops->frame_wanted(f), w, h, st->disparity,
        st->depth, st->cloud, made,
        [&](depz_filter_domain d, float *data, int32_t mw, int32_t mh) {
          run_filters(*st, d == DEPZ_FILTER_DISPARITY ? fl::Domain::disparity
                           : d == DEPZ_FILTER_DEPTH   ? fl::Domain::depth
                                                      : fl::Domain::point_cloud,
                      data, mw, mh);
        },
        [&](float *d, int32_t mw, int32_t mh, int32_t sh) {
          return st->ops->add_disparity_offset(d, mw, mh, int64_t(mw) * 4, sh);
        },
        [&](const float *d, int32_t mw, int32_t mh, float *z) { return st->ops->canvas_depth(f, d, mw, mh, z); },
        [&](const float *z, int32_t mw, int32_t mh, float *pts) {
          return st->ops->canvas_point_cloud(f, z, mw, mh, pts);
        });
    if (s != DEPZ_OK) return s;
    if (made.disparity && (s = put(f, DEPZ_IMAGE_DISPARITY, st->disparity, w, h, DEPZ_PIX_F32)) != DEPZ_OK) return s;
    if (made.depth && (s = put(f, DEPZ_IMAGE_DEPTH, st->depth, w, h, DEPZ_PIX_F32)) != DEPZ_OK) return s;
    if (made.cloud && (s = put(f, DEPZ_IMAGE_POINT_CLOUD, st->cloud, w, h, DEPZ_PIX_XYZ_F32)) != DEPZ_OK) return s;
    return DEPZ_OK;
  });
}

depz_status info(void *user, char *buf, size_t cap, size_t *needed) {
  const auto *st = static_cast<DepthStage *>(user);
  // Python DepthStage.info: engine null without one, input_size [h, w] (null: any size)
  const std::string engine = st->info.engine[0] ? depz::detail::json_string(st->info.engine) : "null";
  const std::string input = st->info.input_width > 0 && st->info.input_height > 0
                                ? "[" + std::to_string(st->info.input_height) + ", " +
                                      std::to_string(st->info.input_width) + "]"
                                : "null";
  std::string text = "{\"name\": \"depth\", \"kind\": \"depth\", \"model\": " +
                     depz::detail::json_string(st->info.model) +
                     ", \"model_label\": " + depz::detail::json_string(st->info.label) +
                     ", \"variant\": " + depz::detail::json_string(st->info.variant) + ", \"engine\": " + engine +
                     ", \"input_size\": " + input + "}";
  return depz::detail::write_text(text, buf, cap, needed);
}

// A frame's run in flight (Python _DepthPending): finished on the worker, in frame order.
struct DepthPending final : depz::base::StagePending {
  DepthStage *st;
  std::shared_ptr<depz::inference_async::Job> job;
  int32_t cw, ch;
  DepthPending(DepthStage *s, std::shared_ptr<depz::inference_async::Job> j, int32_t w, int32_t h)
      : st(s), job(std::move(j)), cw(w), ch(h) {}
  ~DepthPending() override { job->cancel(); }  // dropped: a run not started never runs
  bool done() override { return job->done(); }
  bool wait(int64_t timeout_ms) override { return job->wait(timeout_ms); }
  depz_status finish(depz_frame *f) override {
    if (!job->done()) return depz::detail::fail(DEPZ_E_INTERNAL, "a depth frame finished before its run");
    if (job->code != DEPZ_OK) return depz::detail::fail(job->code, job->message.c_str());
    st->out.swap(job->map);
    return post(st, f, cw, ch);
  }
};

// A synchronous model's frame (a classical matcher, a program's own model): its run is over
// at submit, its finish is the stage's post. The reference's synchronous models return a
// pre-completed EventFuture and the pipeline finishes it as any other (_drain_completed):
// inference_p50 is the model's run alone, postprocess_p50 the finish.
struct RanPending final : depz::base::StagePending {
  DepthStage *st;
  std::vector<float> map;
  int32_t cw, ch;
  RanPending(DepthStage *s, std::vector<float> m, int32_t w, int32_t h) : st(s), map(std::move(m)), cw(w), ch(h) {}
  bool done() override { return true; }
  bool wait(int64_t) override { return true; }
  depz_status finish(depz_frame *f) override {
    st->out.swap(map);
    return post(st, f, cw, ch);
  }
};

depz_status DepthStage::submit(depz_frame *f, std::unique_ptr<depz::base::StagePending> *pending) {
  if (inf->runner == nullptr) {
    return depz::detail::guarded([&]() -> depz_status {
      depz_image_t left{}, right{};
      if (const depz_status s = canvases(*this, f, left, right); s != DEPZ_OK) return s;
      const int32_t cw = left.width, ch = left.height;
      std::vector<float> map(size_t(cw) * size_t(ch), 0.0f);
      depz_status s;
      {
        std::lock_guard<std::mutex> lock(inf_mu);
        s = depz_inference_infer(inf, &left, info.mono ? nullptr : &right, map.data(),
                                 cw * static_cast<int32_t>(sizeof(float)));
      }
      if (s != DEPZ_OK) return s;
      *pending = std::make_unique<RanPending>(this, std::move(map), cw, ch);
      return DEPZ_OK;
    });
  }
  return depz::detail::guarded([&]() -> depz_status {
    depz_image_t left{}, right{};
    if (const depz_status s = canvases(*this, f, left, right); s != DEPZ_OK) return s;
    std::shared_ptr<depz::inference_async::Job> job;
    {
      std::lock_guard<std::mutex> lock(inf->mutex);  // the model's controls as they are now
      job = inf->runner->submit(&left, info.mono ? nullptr : &right);
    }
    *pending = std::make_unique<DepthPending>(this, std::move(job), left.width, left.height);
    return DEPZ_OK;
  });
}

void release(void *user) { delete static_cast<DepthStage *>(user); }

// The stage's own scopes, for libdepz's dispatch (base/control_scopes.cpp).
DEPZ_LIBDEPZ_OBJECT void give_scopes(depz_stage *stage, DepthStage *st) {
  stage->scopes = st;
  stage->async = st;  // N5: the pipeline submits its frames (async_stage.hpp)
}

}  // namespace

extern "C" {

DEPZ_DEPTH_API depz_status depz_depth_stage_create(depz_inference *inf, depz_stage **out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
    if (inf == nullptr) return depz::detail::null_argument("inf");
    const depz_internal_image_ops_t *ops = depz_internal_image_ops(DEPZ_INTERNAL_IMAGE_OPS_ABI);
    if (ops == nullptr || ops->struct_size < sizeof(depz_internal_image_ops_t))
      return depz::detail::fail(DEPZ_E_INTERNAL, "libdepz is not of this build (its internal image functions)");
    auto st = std::make_unique<DepthStage>();
    st->ops = ops;
    st->info.struct_size = sizeof st->info;
    if (const depz_status s = depz_inference_info(inf, &st->info); s != DEPZ_OK) return s;
    st->inf = depz_inference_retain(inf);
    st->inference_controls = std::make_unique<InferenceControls>(st->inf, st->info.model);
    depz_stage_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.name = "depth";
    vt.streams = st->info.outputs_depth ? (DEPZ_STREAM_DEPTH | DEPZ_STREAM_CLOUD)
                                        : (DEPZ_STREAM_DISPARITY | DEPZ_STREAM_DEPTH | DEPZ_STREAM_CLOUD);
    vt.user = st.get();
    vt.prepare = prepare;
    vt.process = process;
    vt.info = info;
    vt.release = release;
    vt.requested_canvas = requested_canvas;
    vt.warmup = warmup;
    vt.reset = reset;
    const depz_status s = depz_stage_create(&vt, out);
    if (s != DEPZ_OK) return s;  // a create that fails does not release
    give_scopes(*out, st.release());  // the stage's now; its own scopes: stage, inference, filters
    return DEPZ_OK;
  });
}

}  // extern "C"
