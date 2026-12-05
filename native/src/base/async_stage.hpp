// SPDX-License-Identifier: Apache-2.0
//
// An asynchronous stage (N5): the SDK's own stages only (the depth stage on a
// network); the C ABI's depz_stage_vtable_t stays synchronous (pipeline.md:
// no future in the C ABI). Python: Stage.process returning a StagePending, and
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
  // The work is complete (no wait).
  virtual bool done() = 0;
  // Waits up to timeout_ms; true when complete.
  virtual bool wait(int64_t timeout_ms) = 0;
  // Writes the stage's streams into the frame; the work's failure as a status
  // (depz_error_set's message on this thread).
  virtual depz_status finish(depz_frame *f) = 0;
};

// What an SDK stage gives the pipeline beside its vtable (depz_stage::async; the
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
