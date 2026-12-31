// SPDX-License-Identifier: Apache-2.0
//
// An asynchronous stage: the SDK's depth stage on a network, or a program's stage
// whose vtable has submit / wait / complete / cancel (stages.cpp, own_async). Python: Stage.process returning a StagePending, and
// the pipeline's frames in flight (_inflight, pipeline_depth).
#pragma once

#include <depz/depz.h>

#include <cstdint>
#include <memory>

namespace depz::base {

// A frame's work in flight (Python StagePending): polled by the worker, finished
// once, on the worker, in frame order.
struct StagePending {
  virtual ~StagePending() = default;
  // When the engine began and ended the work (the steady clock's nanoseconds); 0: not yet, or the
  // stage cannot tell (a program's own: the pipeline then never holds a picture back for it).
  struct RunTimes {
    int64_t began_ns = 0, ended_ns = 0;
  };
  virtual RunTimes run_times() { return {}; }
  // The work is complete (no wait).
  virtual bool done() = 0;
  // Waits up to timeout_ms; true when complete.
  virtual bool wait(int64_t timeout_ms) = 0;
  // The pipeline stops: the work ends as soon as it can - not started, it never starts; under
  // way, ended when its owner can end it (a program's or an own model's cancel), else it runs
  // to its end (an engine's run) and the pipeline waits for it. No effect on work that is done.
  virtual void cancel() {}
  // After cancel: whether the stop waits for the work (an engine's run, which goes on in the
  // SDK). false: the work is the program's (an own model's run, cancelled on the runner's thread
  // when the model's wait returns): never waited for - its callbacks may need the very thread
  // that called stop (a binding's main thread or looper).
  virtual bool waited_at_stop() const { return true; }
  // Writes the stage's streams into the frame; the work's failure as a status
  // (depz_error_set's message on this thread).
  virtual depz_status finish(depz_frame *f) = 0;
};

// What an asynchronous stage gives the pipeline beside its vtable (depz_stage::async; the
// stage's user owns it). submit replaces vtable.process: *out empty and DEPZ_OK when
// the frame is done (its streams written), else the pending. The canvases are read
// inside submit only (they are the next frame's afterwards).
struct AsyncStage {
  virtual ~AsyncStage() = default;
  virtual depz_status submit(depz_frame *f, std::unique_ptr<StagePending> *out) = 0;
  // The frames it computes at once (Python: info()["parallel_runs"]); at least 1.
  virtual int32_t parallel_runs() const = 0;
};

}  // namespace depz::base
