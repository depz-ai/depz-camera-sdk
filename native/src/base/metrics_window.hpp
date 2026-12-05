// SPDX-License-Identifier: Apache-2.0
//
// The pipeline metrics' windows, the reference's (depz_camera_sdk/pipeline/metrics.py):
// RateCounter (its _RollingCounter) and LatencyRing (its _LatencyRing).
//
// RateCounter: a rate of events per second, smoothed: the reference's _RollingCounter
// (depz_camera_sdk/pipeline/metrics.py), the same window (1/3 s), the same EWMA
// (alpha 0.85) and the same reading: the window rolls forward lazily when the rate is
// read, the count since the last roll over the time since it, blended into the smoothed
// rate (the first non-zero reading taken as it is). Frames slower than the window come
// out as the reference's do: the rate decays reading by reading, never a 0 in between.
//
// LatencyRing: the last 256 timings (microseconds, each at least 1: a sub-microsecond
// stage would pull the percentiles to "instant"), a percentile p the sorted ring's element
// round(p * (n - 1)), rounded half to even as Python's round().
//
// contracts/sdk/metrics_vectors.json (tools/native/make_metrics_vectors.py, from the
// reference's classes): parity family metrics.
#pragma once

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <deque>
#include <vector>

namespace depz::base {

// Seconds of the steady clock (the reference's time.monotonic).
inline double monotonic_s() {
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

class RateCounter {
 public:
  static constexpr double kWindowS = 1.0 / 3.0;
  static constexpr double kAlpha = 0.85;

  explicit RateCounter(double now_s) : last_window_t_(now_s) {}

  void tick(int64_t n = 1) { count_ += n; }

  // The smoothed rate at now_s (seconds of a monotonic clock).
  double rate(double now_s) {
    const double dt = now_s - last_window_t_;
    if (dt >= kWindowS) {
      double inst = static_cast<double>(count_ - last_window_count_) / dt;
      if (inst < 0.0) inst = 0.0;
      if (smoothed_ == 0.0)
        smoothed_ = inst;
      else
        smoothed_ = kAlpha * inst + (1 - kAlpha) * smoothed_;
      last_window_count_ = count_;
      last_window_t_ = now_s;
    }
    return smoothed_;
  }

  int64_t count() const { return count_; }

  void reset(double now_s) {
    count_ = 0;
    last_window_count_ = 0;
    last_window_t_ = now_s;
    smoothed_ = 0.0;
  }

 private:
  int64_t count_ = 0;
  int64_t last_window_count_ = 0;
  double last_window_t_;
  double smoothed_ = 0.0;
};

class LatencyRing {
 public:
  static constexpr size_t kSize = 256;

  void add(int64_t us) {
    buf_.push_back(std::max<int64_t>(1, us));
    while (buf_.size() > kSize) buf_.pop_front();
  }

  int64_t percentile(double p) const {
    if (buf_.empty()) return 0;
    std::vector<int64_t> s(buf_.begin(), buf_.end());
    std::sort(s.begin(), s.end());
    const double at = std::nearbyint(p * static_cast<double>(s.size() - 1));  // half to even
    const auto k = static_cast<size_t>(std::clamp(at, 0.0, static_cast<double>(s.size() - 1)));
    return s[k];
  }

  void reset() { buf_.clear(); }

 private:
  std::deque<int64_t> buf_;
};

}  // namespace depz::base
