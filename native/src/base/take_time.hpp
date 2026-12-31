// SPDX-License-Identifier: Apache-2.0
//
// When the pipeline's worker takes the next picture while every run of the engine is under way
// (docs/architecture/fresh-depth-frame.md): late enough that the picture does not age before the
// engine, early enough that the engine does not wait for it. The times are this pipeline's own.
// Worker only.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace depz::base {

class TakeTime {
 public:
  // A run of the engine, start to end.
  void run_took(int64_t ns) { runs_.add(ns); }
  // A wait for the time to look came back this long after it (0: in time, or the run's end woke it).
  // macOS brings a wait back up to 10 ms late, Windows by its timer's step: part of the preparation,
  // or the engine would stand idle that long.
  void woke_late(int64_t ns) { late_ns_ = std::max<int64_t>(ns, 0); }
  // The worker looks at the source for the next frame (again: still the same look).
  void look(int64_t now_ns) {
    if (!looking_) looked_ns_ = now_ns;
    looking_ = true;
  }
  // That frame is the engine's now: the look, with the wait for a source that has none yet, the
  // decoding, the rectification and the hand-over took this long, and the wait before it was late.
  void handed_over(int64_t now_ns) {
    if (looking_) ready_.add(now_ns - looked_ns_ + late_ns_);
    forget_look();
  }
  // The frame never got to an engine (dropped, no stage wanted): it tells nothing.
  void forget_look() {
    looking_ = false;
    late_ns_ = 0;
  }

  // How long the worker leaves the source alone, given when the run that ends first began;
  // <= 0: it takes a picture now. The shortest run and the longest preparation: a wrong guess is
  // early, which costs age and never a run.
  int64_t wait_ns(int64_t now_ns, int64_t run_began_ns) const {
    if (runs_.n == 0 || ready_.n == 0) return 0;
    return run_began_ns + runs_.min() - ready_.max() - now_ns;
  }

 private:
  struct Last {  // the last few times
    std::array<int64_t, 8> v{};
    size_t n = 0, next = 0;
    void add(int64_t x) {
      v[next] = x;
      next = (next + 1) % v.size();
      n = std::min(n + 1, v.size());
    }
    int64_t min() const { return *std::min_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(n)); }
    int64_t max() const { return *std::max_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(n)); }
  };
  Last runs_, ready_;
  bool looking_ = false;
  int64_t looked_ns_ = 0;
  int64_t late_ns_ = 0;
};

}  // namespace depz::base
