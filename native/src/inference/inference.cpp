// SPDX-License-Identifier: Apache-2.0
//
// Inference: a model of the catalog (closed: the neural model integration) or
// a program's own model (open), run by the depth stage.
#include <depz/inference.h>

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "common/abi.hpp"
#include "common/closed.hpp"
#include "common/controls.hpp"
#include "inference/objects.hpp"
#include "models/catalog.hpp"
#include "common/thread_name.hpp"

using depz::closed::inference_hooks;
using depz::detail::fail;
using depz::detail::guarded;

namespace {

namespace ia = depz::inference_async;

// The thread's last error message (after a failed callback).
std::string last_message() {
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  return e.message;
}

// An own model's asynchronous runs (its vtable's submit / wait / complete / cancel; the
// header's rules): submit on the pipeline's worker under the inference's lock; one run
// thread waits for the runs and completes them in submit order, and cancels the dropped
// ones and every run left at the end.
class OwnRunner final : public ia::Runner {
 public:
  explicit OwnRunner(const depz_model_vtable_t &vt) : vt_(vt), thread_([this] { run_thread(); }) {}
  ~OwnRunner() override {
    {
      std::lock_guard<std::mutex> lock(mu_);
      stop_ = true;
    }
    cv_.notify_all();
    if (thread_.joinable()) thread_.join();  // not when its own thread frees it (end_on_own_thread)
  }

  bool end_on_own_thread(void (*release)(void *), void *user) override {
    if (std::this_thread::get_id() != thread_.get_id()) return false;
    {
      std::lock_guard<std::mutex> lock(mu_);
      stop_ = true;
      orphan_ = true;
      orphan_release_ = release;
      orphan_user_ = user;
    }
    thread_.detach();
    return true;
  }

  int32_t parallel_runs() const override { return vt_.max_concurrent_runs > 0 ? vt_.max_concurrent_runs : 1; }

  std::shared_ptr<ia::Job> submit(const depz_image_t *left, const depz_image_t *right) override {
    auto run = std::make_unique<Run>();
    run->job = std::make_shared<ia::Job>();
    run->width = left->width;
    run->height = left->height;
    copy(*left, run->left_bytes, run->left);
    if (right != nullptr) copy(*right, run->right_bytes, run->right);
    void *handle = nullptr;
    // an own model's runtime may start its pools at any run: under the process's name
    const depz::threads::Neutral neutral;
    const depz_status s = depz::detail::call_extension("model.submit", [&] {
      return vt_.submit(vt_.user, &run->left, right != nullptr ? &run->right : nullptr, &handle);
    });
    if (s != DEPZ_OK) {  // no run started: the frame fails with it
      run->job->take();
      run->job->finish(s, last_message());
      return run->job;
    }
    run->handle = handle;
    std::shared_ptr<ia::Job> job = run->job;
    {
      std::lock_guard<std::mutex> lock(mu_);
      queue_.push_back(std::move(run));
    }
    cv_.notify_all();
    return job;
  }

 private:
  struct Run {
    std::shared_ptr<ia::Job> job;
    void *handle = nullptr;
    int32_t width = 0, height = 0;
    std::vector<uint8_t> left_bytes, right_bytes;
    depz_image_t left{}, right{};
  };

  static void copy(const depz_image_t &in, std::vector<uint8_t> &bytes, depz_image_t &out) {
    const size_t row = static_cast<size_t>(in.width) * 3;  // BGR8
    bytes.resize(row * static_cast<size_t>(in.height));
    for (int32_t y = 0; y < in.height; ++y)
      std::memcpy(bytes.data() + row * static_cast<size_t>(y),
                  static_cast<const uint8_t *>(in.data) + static_cast<size_t>(in.stride_bytes) * static_cast<size_t>(y),
                  row);
    out = in;
    out.data = bytes.data();
    out.stride_bytes = static_cast<int32_t>(row);
  }

  void cancel(Run &r, depz_status code, const std::string &message) {
    {
      const depz::threads::Neutral neutral;  // a model's cancel may start its pools' threads too
      vt_.cancel(vt_.user, r.handle);
    }
    r.job->finish(code, message);
  }

  // One run, the front of the queue: waited for (a stop seen between two waits), then
  // completed; a dropped frame's or a failed wait's run cancelled.
  void finish(Run &r) {
    if (!r.job->take()) {  // the frame was dropped before its run's turn
      const depz::threads::Neutral neutral;
      vt_.cancel(vt_.user, r.handle);
      return;
    }
    for (;;) {
      {
        std::lock_guard<std::mutex> lock(mu_);
        if (stop_) return cancel(r, DEPZ_E_ABORTED, "the inference ended before the run");
      }
      if (r.job->abort_requested()) return cancel(r, DEPZ_E_ABORTED, "the pipeline stopped before the run ended");
      const depz::threads::Neutral neutral;
      const depz_status s =
          depz::detail::call_extension("model.wait", [&] { return vt_.wait(vt_.user, r.handle, kWaitMs); });
      if (s == DEPZ_E_TIMEOUT) continue;
      if (s != DEPZ_OK) return cancel(r, s, last_message());
      break;
    }
    // a wait begun before the pipeline stopped may return after it: the stop cancels it all the same
    if (r.job->abort_requested()) return cancel(r, DEPZ_E_ABORTED, "the pipeline stopped before the run ended");
    std::vector<float> map(static_cast<size_t>(r.width) * static_cast<size_t>(r.height), 0.0f);
    const depz::threads::Neutral neutral;
    const depz_status s = depz::detail::call_extension("model.complete", [&] {
      return vt_.complete(vt_.user, r.handle, map.data(), r.width * static_cast<int32_t>(sizeof(float)));
    });
    if (s == DEPZ_OK) r.job->map.swap(map);
    r.job->finish(s, s == DEPZ_OK ? std::string() : last_message());
  }

  // The thread: the runs; then, when the inference ended on this thread, what its
  // destructor could not do here: release (every run ended) and this runner freed.
  void run_thread() {
    const depz::threads::Named thread_name(depz::threads::kInference);
    loop();
    void (*release)(void *) = nullptr;
    void *user = nullptr;
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (!orphan_) return;
      release = orphan_release_;
      user = orphan_user_;
    }
    if (release) release(user);
    delete this;
  }

  void loop() {
    for (;;) {
      std::unique_ptr<Run> r;
      {
        std::unique_lock<std::mutex> lock(mu_);
        cv_.wait(lock, [&] { return stop_ || !queue_.empty(); });
        if (queue_.empty()) return;  // stopped, every run ended
        r = std::move(queue_.front());
        queue_.pop_front();
      }
      finish(*r);  // its copies freed after complete or cancel returned
    }
  }

  static constexpr int32_t kWaitMs = 50;
  const depz_model_vtable_t vt_;
  std::mutex mu_;
  std::condition_variable cv_;
  std::deque<std::unique_ptr<Run>> queue_;
  bool stop_ = false;
  bool orphan_ = false;  // the inference ended on this thread: it frees the runner
  void (*orphan_release_)(void *) = nullptr;
  void *orphan_user_ = nullptr;
  std::thread thread_;  // last: started once the rest is made
};

namespace ctl = depz::controls;
using depz::detail::DepzError;
using depz::detail::json_string;

// A program's callback that failed: its error (message, details), thrown.
void check_callback(depz_status st) {
  if (st == DEPZ_OK) return;
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  std::string message = e.code == st ? std::string(e.message) : std::string(depz_status_name(st));
  std::string details = "{}";
  size_t needed = 0;
  if (e.code == st && depz_last_error_details(nullptr, 0, &needed) == DEPZ_E_INVALID_ARGUMENT && needed > 0) {
    std::string buf(needed, '\0');
    if (depz_last_error_details(buf.data(), buf.size(), &needed) == DEPZ_OK) {
      buf.resize(std::strlen(buf.c_str()));
      details = buf;
    }
  }
  throw DepzError(st, message, details);
}

template <size_t N>
std::string field(const char (&text)[N]) {
  return std::string(text, static_cast<size_t>(std::find(text, text + N, '\0') - text));
}

// An own model's controls (its vtable's control_*; the header's rules): the declarations read
// once at create, the values read and stored through the callbacks, the coercion the
// library's (ctl::Owner::set). Used under the inference's mutex only.
class OwnControls final : public ctl::Owner {
 public:
  OwnControls(const depz_model_vtable_t &vt, std::string slug) : vt_(vt), slug_(std::move(slug)) {
    size_t n = 0;
    check_callback(depz::detail::call_extension("model.control_count", [&] {
      n = vt_.control_count(vt_.user);
      // a count has no status: a failure is the error it set (depz_error_set)
      depz_error_t e{};
      e.struct_size = sizeof e;
      depz_last_error(&e);
      return e.code;
    }));
    for (size_t i = 0; i < n; i++) {
      const depz_control_t c = read(i);
      const std::string name = field(c.name);
      const auto refuse = [&](const std::string &why) {
        throw DepzError(DEPZ_E_INVALID_ARGUMENT, "a model's control " + name + ": " + why,
                        "{\"control\": " + json_string(name) + "}");
      };
      if (name.empty()) refuse("it has no name");
      if (ctl::find(defs_, name) != nullptr) refuse("two controls of one name");
      ctl::ControlDef d;
      d.name = name;
      d.label = field(c.label);
      d.unit = field(c.unit);
      switch (c.type) {
        case DEPZ_CONTROL_INT: d.type = ctl::Type::int_; break;
        case DEPZ_CONTROL_FLOAT: d.type = ctl::Type::float_; break;
        case DEPZ_CONTROL_BOOL: d.type = ctl::Type::bool_; break;
        case DEPZ_CONTROL_ENUM: d.type = ctl::Type::enum_; break;
        default: refuse("an unknown type " + std::to_string(c.type));
      }
      const bool text = d.type == ctl::Type::enum_ && c.is_text != 0;
      d.min = c.min;
      d.max = c.max;
      d.step = c.step;
      if (c.has_default)
        d.default_value = text ? ctl::Value::of(field(c.default_text)) : ctl::Value::of(c.default_value);
      if (d.type == ctl::Type::enum_) {
        if (c.enum_count <= 0) refuse("an enum without members");
        if (vt_.control_enum_member == nullptr) refuse("an enum, and the vtable has no control_enum_member");
        for (int32_t j = 0; j < c.enum_count; j++) {
          depz_enum_member_t m{};
          m.struct_size = sizeof m;
          check_callback(depz::detail::call_extension("model.control_enum_member", [&] {
            return vt_.control_enum_member(vt_.user, d.name.c_str(), static_cast<size_t>(j), &m);
          }));
          d.members.push_back({text ? ctl::Value::of(field(m.value_text)) : ctl::Value::of(m.value), field(m.label)});
        }
      }
      d.writable = c.writable != 0 && (text ? vt_.control_set_text != nullptr : vt_.control_set_number != nullptr);
      d.auto_companion = field(c.auto_companion);
      d.updatable_by_auto = c.updatable_by_auto != 0;
      defs_.push_back(std::move(d));
    }
  }
  std::span<const ctl::ControlDef> definitions() const override { return defs_; }
  std::optional<ctl::Value> get(const ctl::ControlDef &c) const override {
    const size_t i = static_cast<size_t>(&c - defs_.data());
    if (i >= defs_.size()) throw DepzError(DEPZ_E_INTERNAL, "a control that is not the model's");
    const depz_control_t now = read(i);
    if (field(now.name) != c.name)
      throw DepzError(DEPZ_E_INTERNAL, "the model's control " + std::to_string(i) + " is no longer " + c.name,
                      "{\"control\": " + json_string(c.name) + ", \"now\": " + json_string(field(now.name)) + "}");
    if (!now.has_value) return std::nullopt;
    return c.is_text() ? ctl::Value::of(field(now.value_text)) : ctl::Value::of(now.value);
  }
  void store(const ctl::ControlDef &c, const ctl::Value &v) override {
    if (v.is_text)
      check_callback(depz::detail::call_extension("model.control_set_text", [&] {
        return vt_.control_set_text(vt_.user, c.name.c_str(), v.text.c_str());
      }));
    else
      check_callback(depz::detail::call_extension("model.control_set_number", [&] {
        return vt_.control_set_number(vt_.user, c.name.c_str(), v.number);
      }));
  }
  std::string owner_name() const override { return slug_; }

 private:
  depz_control_t read(size_t i) const {
    depz_control_t c{};
    c.struct_size = sizeof c;
    check_callback(depz::detail::call_extension("model.control_at", [&] { return vt_.control_at(vt_.user, i, &c); }));
    return c;
  }
  const depz_model_vtable_t vt_;
  std::string slug_;
  std::vector<ctl::ControlDef> defs_;
};

// Outside extern "C": a function with C linkage cannot return a C++ class (MSVC C4190, an
// error with /WX: the release's Windows build).
// The display name by the reference's rules: a classical matcher "SGBM (360x640)" / "StereoBM
// (360x640)" (its input, h x w: depz_camera_sdk_depth.models.sgbm / stereo_bm), a model on an
// engine "<slug> on <engine>" (models.base NeuralInferenceBase.label), else its slug
// (InferenceBase.label); an own model's vtable label first.
std::string label_of(const depz_inference &inf) {
  if (!inf.label.empty()) return inf.label;
  const char *classical = inf.slug == "sgbm" ? "SGBM" : inf.slug == "stereo-bm" ? "StereoBM" : nullptr;
  if (classical != nullptr && inf.vt.input_width > 0 && inf.vt.input_height > 0)
    return std::string(classical) + " (" + std::to_string(inf.vt.input_height) + "x" +
           std::to_string(inf.vt.input_width) + ")";
  if (!inf.engine.empty()) return inf.slug + " on " + inf.engine;
  return inf.slug;
}

}  // namespace

extern "C" {

DEPZ_INFERENCE_API depz_status depz_inference_create(depz_context *ctx, const char *slug, const char *variant,
                                                     const char *engine, int32_t in_w, int32_t in_h,
                                                     depz_progress_fn progress, void *user, depz_inference **out) {
  DEPZ_CLOSED_CALL(inference_hooks(), inference_create, ctx, slug, variant, engine, in_w, in_h, progress, user, out);
}

DEPZ_INFERENCE_API depz_status depz_inference_create_with_options(depz_context *ctx, const char *slug,
                                                                  const char *variant, const char *engine,
                                                                  int32_t in_w, int32_t in_h,
                                                                  const depz_engine_options_t *options,
                                                                  depz_progress_fn progress, void *user,
                                                                  depz_inference **out) {
  DEPZ_CLOSED_CALL(inference_hooks(), inference_create_with_options, ctx, slug, variant, engine, in_w, in_h, options,
                   progress, user, out);
}

DEPZ_INFERENCE_API depz_status depz_inference_create_custom(depz_context *ctx, const depz_model_vtable_t *vt,
                                                            depz_inference **out) {
  return guarded([&]() -> depz_status {
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
    if (ctx == nullptr) return depz::detail::null_argument("ctx");
    if (vt == nullptr) return depz::detail::null_argument("vt");
    if (vt->struct_size < sizeof(uint32_t)) return fail(DEPZ_E_UNSUPPORTED_VERSION, "vt->struct_size is not set");
    depz_model_vtable_t v = depz::detail::read_vtable(vt);
    if (v.slug == nullptr || *v.slug == '\0') return fail(DEPZ_E_INVALID_ARGUMENT, "a model needs a slug");
    if (v.infer == nullptr) return fail(DEPZ_E_INVALID_ARGUMENT, "a model needs infer");
    {  // the asynchronous four: all, or none
      std::string missing;
      int set = 0;
      const auto note = [&](bool has, const char *name) {
        set += has ? 1 : 0;
        if (!has) missing += std::string(missing.empty() ? "" : ", ") + "\"" + name + "\"";
      };
      note(v.submit != nullptr, "submit");
      note(v.wait != nullptr, "wait");
      note(v.complete != nullptr, "complete");
      note(v.cancel != nullptr, "cancel");
      if (set != 0 && set != 4)
        return fail(DEPZ_E_INVALID_ARGUMENT, "a model's asynchronous runs need submit, wait, complete and cancel",
                    "{\"vtable\": \"submit,wait,complete,cancel\", \"missing\": [" + missing + "]}");
    }
    if (v.input_width < 0 || v.input_height < 0 || (v.input_width == 0) != (v.input_height == 0))
      return fail(DEPZ_E_INVALID_ARGUMENT, "input_width, input_height: both > 0, or both 0 (any size)");
    if (!std::isfinite(v.max_disparity_px) || v.max_disparity_px < 0.0)
      return fail(DEPZ_E_INVALID_ARGUMENT, "max_disparity_px: a finite number >= 0 (0: no ceiling)");
    if (v.depth_output != DEPZ_DEPTH_OUTPUT_METRIC && v.depth_output != DEPZ_DEPTH_OUTPUT_RELATIVE_INVERSE)
      return fail(DEPZ_E_INVALID_ARGUMENT, "depth_output: DEPZ_DEPTH_OUTPUT_METRIC or _RELATIVE_INVERSE",
                  "{\"depth_output\": " + std::to_string(v.depth_output) + "}");
    if ((v.control_count == nullptr) != (v.control_at == nullptr))
      return fail(DEPZ_E_INVALID_ARGUMENT, "a model's controls need control_count and control_at",
                  std::string("{\"vtable\": \"control_count,control_at\", \"missing\": [\"") +
                      (v.control_count == nullptr ? "control_count" : "control_at") + "\"]}");
    // the declarations, read before the inference exists: a refusal leaves user the caller's
    std::unique_ptr<OwnControls> controls;
    if (v.control_count != nullptr) controls = std::make_unique<OwnControls>(v, v.slug);
    auto *inf = new depz_inference();
    inf->slug = v.slug;
    inf->variant = depz::detail::text_or(v.variant, "");
    inf->engine = depz::detail::text_or(v.engine, "");
    inf->label = depz::detail::text_or(v.label, "");
    v.slug = inf->slug.c_str();
    v.variant = inf->variant.c_str();
    v.engine = inf->engine.c_str();
    v.label = inf->label.c_str();
    inf->vt = v;
    inf->ctx = depz::detail::Ref<depz_context>::share(ctx);
    inf->depth_output = v.depth_output;
    inf->metric_needs_intrinsics = v.metric_needs_intrinsics != 0;
    {  // the catalog's fact for a slug it has (the reference's _catalog_fact), else the model's
      depz_model_info_t family{};
      family.struct_size = sizeof family;
      if (depz::models::Catalog::instance().builtin(inf->slug, &family)) inf->depth_output = family.depth_output;
    }
    inf->own_controls = std::move(controls);
    inf->controls = inf->own_controls.get();
    if (v.submit != nullptr) {
      try {
        inf->own_runner = std::make_unique<OwnRunner>(inf->vt);
      } catch (...) {
        inf->vt.release = nullptr;  // the caller keeps user on a failure
        delete inf;
        throw;
      }
      inf->runner = inf->own_runner.get();
    }
    *out = inf;
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API void depz_inference_release(depz_inference *inf) {
  depz::detail::guarded_void([&] {
    depz::detail::release(inf);
  });
}

DEPZ_INFERENCE_API depz_inference *depz_inference_retain(depz_inference *inf) {
  return depz::detail::guarded_or<depz_inference *>(inf, [&]() -> depz_inference * {
    return depz::detail::retain(inf);
  });
}

DEPZ_INFERENCE_API depz_status depz_inference_info(const depz_inference *inf, depz_inference_info_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (inf == nullptr) return depz::detail::null_argument("inf");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    depz_inference_info_t v{};
    v.struct_size = sizeof v;
    if (depz_status bad = depz::detail::copy_text(v.model, inf->slug, "model")) return bad;
    if (depz_status bad = depz::detail::copy_text(v.variant, inf->variant, "variant")) return bad;
    if (depz_status bad = depz::detail::copy_text(v.engine, inf->engine, "engine")) return bad;
    depz::detail::copy_message(v.label, label_of(*inf));  // a display name: cut to fit, never refused
    v.input_width = inf->vt.input_width;
    v.input_height = inf->vt.input_height;
    v.mono = inf->vt.mono ? 1 : 0;
    v.outputs_depth = inf->vt.outputs_depth ? 1 : 0;
    v.max_concurrent_runs = inf->vt.max_concurrent_runs > 0 ? inf->vt.max_concurrent_runs : 1;
    // The catalog's fact for a slug it has, else the own model's (the reference's _catalog_fact).
    depz_model_info_t family{};
    const bool in_catalog = depz::models::Catalog::instance().builtin(inf->slug, &family);
    v.max_disparity_px = in_catalog ? family.max_disparity_px : inf->vt.max_disparity_px;
    v.disparity_offset_verified = in_catalog ? family.disparity_offset_verified : 0;  // an own model: 0
    depz::detail::write_out(out, v);
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API depz_status depz_inference_engine_info(const depz_inference *inf,
                                                          depz_running_engine_info_t *out) {
  return guarded([&]() -> depz_status {
    if (inf == nullptr) return depz::detail::null_argument("inf");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    depz_running_engine_info_t v{};
    v.struct_size = sizeof v;
    v.fp32_layers = v.total_layers = v.opt_level = -1;  // has_engine 0: Python None
    v.max_concurrent_runs = 1;
    if (inf->vt.engine_info != nullptr) {
      auto *self = const_cast<depz_inference *>(inf);  // the lock: never during warmup / infer
      std::lock_guard<std::mutex> lock(self->mutex);
      const depz_status st = depz::detail::call_extension(
          "model.engine_info", [&] { return inf->vt.engine_info(inf->vt.user, &v); });
      if (st != DEPZ_OK) return st;
      v.struct_size = sizeof v;
    }
    depz::detail::write_out(out, v);
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API depz_status depz_inference_infer(depz_inference *inf, const depz_image_t *left,
                                                    const depz_image_t *right, float *out, int32_t out_stride_bytes) {
  return guarded([&]() -> depz_status {
    if (inf == nullptr) return depz::detail::null_argument("inf");
    if (left == nullptr) return depz::detail::null_argument("left");
    if (out == nullptr) return depz::detail::null_argument("out");
    if (!inf->vt.mono && right == nullptr) return fail(DEPZ_E_MODEL_NEEDS_STEREO, "a stereo model needs both eyes");
    if (left->format != DEPZ_PIX_BGR8 || (right && right->format != DEPZ_PIX_BGR8))
      return fail(DEPZ_E_INVALID_ARGUMENT, "the canvas images are BGR8");
    if (right && (right->width != left->width || right->height != left->height))
      return fail(DEPZ_E_INVALID_ARGUMENT, "the two eyes differ in size");
    if (inf->vt.input_width > 0 && (left->width != inf->vt.input_width || left->height != inf->vt.input_height))
      return fail(DEPZ_E_INVALID_ARGUMENT, "the canvas is not the model's input size",
                  "{\"input_width\": " + std::to_string(inf->vt.input_width) +
                      ", \"input_height\": " + std::to_string(inf->vt.input_height) + "}");
    if (out_stride_bytes < left->width * static_cast<int32_t>(sizeof(float)))
      return fail(DEPZ_E_INVALID_ARGUMENT, "out_stride_bytes is less than a row");
    std::lock_guard<std::mutex> lock(inf->mutex);
    // a model's runtime may start or grow its pools at any run: under the process's name
    // (common/thread_name.hpp; an engine's own calls are covered in engines.cpp too)
    const depz::threads::Neutral neutral;
    return depz::detail::call_extension("model.infer", [&] {
      return inf->vt.infer(inf->vt.user, left, inf->vt.mono ? nullptr : right, out, out_stride_bytes);
    });
  });
}

DEPZ_INFERENCE_API depz_status depz_inference_warmup(depz_inference *inf) {
  return guarded([&]() -> depz_status {
    if (inf == nullptr) return depz::detail::null_argument("inf");
    if (inf->vt.warmup == nullptr) return DEPZ_OK;
    std::lock_guard<std::mutex> lock(inf->mutex);
    const depz::threads::Neutral neutral;  // a warmup starts what the runs need: its pools too
    return depz::detail::call_extension("model.warmup", [&] { return inf->vt.warmup(inf->vt.user); });
  });
}

DEPZ_INFERENCE_API depz_status depz_inference_set_intrinsics(depz_inference *inf, double fx, double fy, double cx,
                                                             double cy) {
  return guarded([&]() -> depz_status {
    if (inf == nullptr) return depz::detail::null_argument("inf");
    if (inf->vt.set_intrinsics == nullptr) return DEPZ_OK;
    std::lock_guard<std::mutex> lock(inf->mutex);
    return depz::detail::call_extension("model.set_intrinsics",
                                        [&] { return inf->vt.set_intrinsics(inf->vt.user, fx, fy, cx, cy); });
  });
}

}  // extern "C"

namespace {

// An own model's controls: none (depz_inference::controls nullptr), so every name is
// DEPZ_E_NOT_FOUND with the message of the depth stage's DEPZ_SCOPE_INFERENCE for it.
class NoControls : public depz::controls::Owner {
 public:
  explicit NoControls(std::string slug) : slug_(std::move(slug)) {}
  std::span<const depz::controls::ControlDef> definitions() const override { return {}; }
  std::optional<depz::controls::Value> get(const depz::controls::ControlDef &) const override {
    return std::nullopt;
  }
  void store(const depz::controls::ControlDef &, const depz::controls::Value &) override {}
  std::string owner_name() const override { return slug_; }

 private:
  std::string slug_;
};

// The model's control_set under the inference's mutex; a model without controls answers
// NOT_FOUND without it (as the depth stage's DEPZ_SCOPE_INFERENCE: InferenceControls,
// src/depth/depth_stage.cpp).
template <class V>
depz_status set_control(depz_inference *inf, const char *name, V value) {
  return guarded([&]() -> depz_status {
    if (inf == nullptr) return depz::detail::null_argument("inf");
    if (name == nullptr) return depz::detail::null_argument("name");
    if (inf->controls == nullptr) {  // set once at creation: no controls, nothing for the lock to guard
      NoControls none(inf->slug);    // (a run may hold it while it waits for the caller's thread)
      none.set(std::string_view(name), value);
      return DEPZ_OK;
    }
    std::lock_guard<std::mutex> lock(inf->mutex);
    inf->controls->set(std::string_view(name), value);
    return DEPZ_OK;
  });
}

}  // namespace

extern "C" {

DEPZ_INFERENCE_API depz_status depz_inference_control_set_number(depz_inference *inf, const char *name,
                                                                 double value) {
  return guarded([&]() -> depz_status { return set_control(inf, name, value); });
}

DEPZ_INFERENCE_API depz_status depz_inference_control_set_text(depz_inference *inf, const char *name,
                                                               const char *value) {
  return guarded([&]() -> depz_status {
    if (value == nullptr) return depz::detail::null_argument("value");
    return set_control(inf, name, std::string_view(value));
  });
}

}  // extern "C"
