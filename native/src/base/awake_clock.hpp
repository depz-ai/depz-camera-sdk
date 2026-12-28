// SPDX-License-Identifier: Apache-2.0
//
// The time the pipeline's worker has been awake: what an engine's run is waited for by
// (the reference's _AwakeClock, depz_camera_sdk/pipeline/pipeline.py; contracts/sdk/pipeline.md,
// stage rule 9). The worker reads it every 100 ms or so while a run is in flight; a gap far
// longer than that is the computer's sleep or a stopped process, in which the engine could not
// work either: at most kStepNs of it counts.
#pragma once

#include <algorithm>
#include <cstdint>

namespace depz::base {

class AwakeClock {
 public:
  static constexpr int64_t kStepNs = 1'000'000'000;

  // The time awake so far, `now_ns` being the steady clock's now; the first reading is 0.
  int64_t read(int64_t now_ns) {
    if (started_) awake_ns_ += std::min(now_ns - read_at_ns_, kStepNs);
    started_ = true;
    read_at_ns_ = now_ns;
    return awake_ns_;
  }

 private:
  bool started_ = false;
  int64_t read_at_ns_ = 0;
  int64_t awake_ns_ = 0;
};

}  // namespace depz::base
