// SPDX-License-Identifier: Apache-2.0
//
// Inference: a model of the catalog (closed: the neural model integration) or
// a program's own model (open), run by the depth stage.
#include <depz/inference.h>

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
    vt_.cancel(vt_.user, r.handle);
    r.job->finish(code, message);
  }

  // One run, the front of the queue: waited for (a stop seen between two waits), then
  // completed; a dropped frame's or a failed wait's run cancelled.
  void finish(Run &r) {
    if (!r.job->take()) {  // the frame was dropped before its run's turn
      vt_.cancel(vt_.user, r.handle);
      return;
    }
    for (;;) {
      {
        std::lock_guard<std::mutex> lock(mu_);
        if (stop_) return cancel(r, DEPZ_E_ABORTED, "the inference ended before the run");
      }
      const depz_status s =
          depz::detail::call_extension("model.wait", [&] { return vt_.wait(vt_.user, r.handle, kWaitMs); });
      if (s == DEPZ_E_TIMEOUT) continue;
      if (s != DEPZ_OK) return cancel(r, s, last_message());
      break;
    }
    std::vector<float> map(static_cast<size_t>(r.width) * static_cast<size_t>(r.height), 0.0f);
    const depz_status s = depz::detail::call_extension("model.complete", [&] {
      return vt_.complete(vt_.user, r.handle, map.data(), r.width * static_cast<int32_t>(sizeof(float)));
    });
    if (s == DEPZ_OK) r.job->map.swap(map);
    r.job->finish(s, s == DEPZ_OK ? std::string() : last_message());
  }

  // The thread: the runs; then, when the inference ended on this thread, what its
  // destructor could not do here: release (every run ended) and this runner freed.
  void run_thread() {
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
    v.max_disparity_px = depz::models::Catalog::instance().builtin(inf->slug, &family) ? family.max_disparity_px
                                                                                       : inf->vt.max_disparity_px;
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

// The model's control_set under the inference's mutex (as the depth stage's
// DEPZ_SCOPE_INFERENCE: InferenceControls, src/depth/depth_stage.cpp).
template <class V>
depz_status set_control(depz_inference *inf, const char *name, V value) {
  return guarded([&]() -> depz_status {
    if (inf == nullptr) return depz::detail::null_argument("inf");
    if (name == nullptr) return depz::detail::null_argument("name");
    std::lock_guard<std::mutex> lock(inf->mutex);
    if (inf->controls != nullptr) {
      inf->controls->set(std::string_view(name), value);
    } else {
      NoControls none(inf->slug);
      none.set(std::string_view(name), value);
    }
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
