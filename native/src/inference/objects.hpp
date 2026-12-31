// SPDX-License-Identifier: Apache-2.0
//
// The objects behind the handles of libdepz_inference.
#pragma once

#include <depz/inference.h>

#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "common/abi.hpp"
#include "common/context.hpp"
#include "common/controls.hpp"
#include "common/thread_name.hpp"

// A registered engine: shared by the registry and its open sessions.
struct DepzEngine {
  std::string slug, kind, precisions;
  depz_engine_vtable_t vt{};
  DepzEngine() = default;
  DepzEngine(const DepzEngine &) = delete;
  DepzEngine &operator=(const DepzEngine &) = delete;
  ~DepzEngine() {
    if (vt.release) vt.release(vt.user);
  }
};

// A slot of a session: the caller's buffers bound once (depz_engine_session_bind), run
// with no allocation (depz_engine_session_run_bound); one run per slot at a time.
struct DepzSlot {
  std::mutex mutex;
  bool bound = false;
  std::vector<depz_tensor_t> inputs, outputs;  // the caller's tensors (their data stays the caller's)
};

struct depz_engine_session : depz::detail::Object {
  std::shared_ptr<DepzEngine> engine;
  void *session = nullptr;
  std::vector<std::unique_ptr<DepzSlot>> slots;  // parallel_runs of them
  std::string precision_option;  // the "precision" option it was opened with ("" none): running_info's default
  ~depz_engine_session() override {
    if (session && engine->vt.close) engine->vt.close(session);
  }
};

// The outputs of one depz_engine_session_run_outputs: each tensor's data is one of buffers.
struct depz_engine_outputs : depz::detail::Object {
  std::vector<depz_tensor_t> tensors;
  std::vector<std::unique_ptr<std::byte[]>> buffers;
};

struct depz_engine_list : depz::detail::Object {
  std::vector<depz_engine_info_t> engines;
};

namespace depz::inference_async {

// One frame's run of a network in flight (N5; Python: the engine's InferenceFuture):
// the map once done. The runner fills it on its run thread; the depth stage reads it on
// the pipeline's worker.
struct Job {
  std::mutex mu;
  std::condition_variable cv;
  bool started = false, finished = false, cancelled = false;
  bool aborted = false;  // the pipeline stopped (abort): its runner ends a started run when it can
  int64_t began_ns = 0, ended_ns = 0;  // take and finish, on the steady clock (0: not yet)
  depz_status code = DEPZ_OK;  // the run's failure (finished only)
  std::string message, details = "{}";
  std::vector<float> map;  // the canvas's height rows of width floats (finished, DEPZ_OK only)
  // The depth_scale / depth_offset the map was made with, when the model told them (an own
  // model's complete_with_scale); NaN: not told. As map: written before finished, read after.
  double scale = std::numeric_limits<double>::quiet_NaN(), offset = std::numeric_limits<double>::quiet_NaN();

  static int64_t steady_ns() {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
  }
  bool done() {
    std::lock_guard<std::mutex> lock(mu);
    return finished;
  }
  bool wait(int64_t timeout_ms) {
    std::unique_lock<std::mutex> lock(mu);
    return cv.wait_for(lock, std::chrono::milliseconds(timeout_ms), [&] { return finished; });
  }
  // The runner: true when the job is to run now; a cancelled one is finished aborted.
  bool take() {
    std::lock_guard<std::mutex> lock(mu);
    if (cancelled) {
      code = DEPZ_E_ABORTED;
      message = "the frame was dropped before its run";
      finished = true;
      cv.notify_all();
      return false;
    }
    started = true;
    began_ns = steady_ns();
    return true;
  }
  void finish(depz_status c, std::string m, std::string d = "{}") {
    std::lock_guard<std::mutex> lock(mu);
    code = c;
    message = std::move(m);
    details = std::move(d);
    ended_ns = steady_ns();
    finished = true;
    cv.notify_all();
  }
  // The pipeline dropped the frame: not run if it has not started.
  void cancel() {
    std::lock_guard<std::mutex> lock(mu);
    if (!started) cancelled = true;
  }
  // The pipeline stops: as cancel, and a started run is ended by its runner when it can (an own
  // model's run: cancelled; an engine's run cannot be interrupted and goes on to its end).
  void abort() {
    std::lock_guard<std::mutex> lock(mu);
    aborted = true;
    if (!started) cancelled = true;
  }
  bool abort_requested() {
    std::lock_guard<std::mutex> lock(mu);
    return aborted;
  }
};

// A network's runs on its engine's slots, several at once (the session's parallel_runs):
// the closed part's (depz_inference::runner, owned by vt.user). submit is called under
// depz_inference::mutex: the model's controls are taken as they are then.
class Runner {
 public:
  virtual ~Runner() = default;
  virtual int32_t parallel_runs() const = 0;
  // The canvases (BGR8, the model's input size; right NULL for a mono model) are copied:
  // the job owns what it runs on.
  virtual std::shared_ptr<Job> submit(const depz_image_t *left, const depz_image_t *right) = 0;
  // The inference ends on the runner's own thread (a callback of a run dropped the last
  // reference: a program's garbage collector): it cannot wait for itself. true: the
  // runner took itself over - it ends its runs, then calls release(user) and frees
  // itself on that thread; false: not on its thread (end it as usual).
  virtual bool end_on_own_thread(void (*release)(void *), void *user) {
    (void)release;
    (void)user;
    return false;
  }
};

}  // namespace depz::inference_async

struct depz_inference : depz::detail::Object {
  std::string slug, variant, engine, label;  // label: the vtable's, "" for the default rule
  depz_model_vtable_t vt{};
  std::mutex mutex;  // one infer at a time, or one call of controls' owner
  // The model's controls: a model of the catalog's (the closed part's, owned by vt.user: it
  // lives as long as the inference), an own model's (own_controls: its vtable's control_*),
  // nullptr for an own model without them. Set while the inference is created, before its
  // handle is handed out (depz_inference_create_custom; the closed part's create right after
  // it), never changed after, freed with the inference: whether it is nullptr is read without
  // the mutex, its calls are made under it (depz_inference_control_set_*, the depth stage's
  // InferenceControls, DepthStage::scale_control and scale_pair). The depth stage's DEPZ_SCOPE_INFERENCE
  // (libdepz_depth) and depz_inference_control_set_* reach the model through it (porting.md,
  // n/inference-controls).
  depz::controls::Owner *controls = nullptr;
  // The asynchronous runs: a network's (owned by vt.user) or an own model's whose vtable has them
  // (own_runner); nullptr: infer only (a classical matcher, an own model without them).
  depz::inference_async::Runner *runner = nullptr;
  // A metric model whose depth is metres only with the canvas's focal length
  // (depz_inference_set_intrinsics; Metric3D: set by the closed part). Python:
  // DepthInferenceBase.METRIC_NEEDS_INTRINSICS (an own model: its vtable's).
  bool metric_needs_intrinsics = false;
  // What its depth is (the catalog's depth_output for a slug it has; an own model's: its vtable's).
  // Python: DepthInferenceBase.depth_output.
  depz_depth_output depth_output = DEPZ_DEPTH_OUTPUT_METRIC;
  // The context it was made in (its log records: the depth stage's "depth-no-intrinsics").
  depz::detail::Ref<depz_context> ctx;
  // An own model's asynchronous runs (its vtable's submit / wait / complete / cancel):
  // the runner above; ended (every run completed or cancelled) before release.
  std::unique_ptr<depz::inference_async::Runner> own_runner;
  // An own model's controls (its vtable's control_*): controls above; nullptr without them.
  std::unique_ptr<depz::controls::Owner> own_controls;
  ~depz_inference() override {
    if (own_runner && own_runner->end_on_own_thread(vt.release, vt.user)) {
      (void)own_runner.release();  // its thread frees it, after its runs and release
      return;
    }
    own_runner.reset();
    if (vt.release) vt.release(vt.user);
  }
};

namespace depz::detail {

// One synchronous run (depz_inference_infer; the depth stage's of a model without asynchronous
// runs), the caller holding inf.mutex: so the controls read in the same lock are the run's.
inline depz_status infer_locked(depz_inference &inf, const depz_image_t *left, const depz_image_t *right, float *out,
                                int32_t out_stride_bytes) {
  if (left->format != DEPZ_PIX_BGR8 || (right && right->format != DEPZ_PIX_BGR8))
    return fail(DEPZ_E_INVALID_ARGUMENT, "the canvas images are BGR8");
  if (right && (right->width != left->width || right->height != left->height))
    return fail(DEPZ_E_INVALID_ARGUMENT, "the two eyes differ in size");
  if (inf.vt.input_width > 0 && (left->width != inf.vt.input_width || left->height != inf.vt.input_height))
    return fail(DEPZ_E_INVALID_ARGUMENT, "the canvas is not the model's input size",
                "{\"input_width\": " + std::to_string(inf.vt.input_width) +
                    ", \"input_height\": " + std::to_string(inf.vt.input_height) + "}");
  if (out_stride_bytes < left->width * static_cast<int32_t>(sizeof(float)))
    return fail(DEPZ_E_INVALID_ARGUMENT, "out_stride_bytes is less than a row");
  // a model's runtime may start or grow its pools at any run: under the process's name
  // (common/thread_name.hpp; an engine's own calls are covered in engines.cpp too)
  const depz::threads::Neutral neutral;
  return depz::detail::call_extension("model.infer", [&] {
    return inf.vt.infer(inf.vt.user, left, inf.vt.mono ? nullptr : right, out, out_stride_bytes);
  });
}

}  // namespace depz::detail
