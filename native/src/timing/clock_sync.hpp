// SPDX-License-Identifier: Apache-2.0
//
// A device clock on the host clock: the lower envelope of (host - device) per
// bucket of host time, and a least-squares line through it.
// contracts/camera-timing/FORMAT.md section 3; Python:
// depz_camera_sdk.timing.clock_sync.ClockSync (a straight port: the same
// integer and float operations in the same order).
//
// Internal: never installed.
#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "timing/timing_data.hpp"

namespace depz::timing {

class ClockSync {
 public:
  // Device ticks (u32, wrapping) -> host nanoseconds. Throws std::invalid_argument
  // for clock_hz <= 0.
  explicit ClockSync(int64_t clock_hz, const ClockSyncParams &params = kClockSync);

  void reset();  // a new stream
  void add(int64_t ticks, int64_t host_ns);

  bool synced() const noexcept { return has_origin_; }
  int64_t buckets() const noexcept { return static_cast<int64_t>(buckets_.size()); }
  double drift_ppm() const noexcept { return (b_ - 1.0) * 1e6; }
  int64_t uncertainty_ns() const noexcept;
  // The host time of camera time `ticks` (the turn nearest the last sample); none
  // before the first sample.
  std::optional<int64_t> to_host_ns(int64_t ticks) const;
  // A duration in camera ticks as host nanoseconds (drift applied).
  int64_t ticks_to_ns(int64_t ticks) const;

  int64_t clock_hz() const noexcept { return clock_hz_; }
  int64_t restarts = 0;
  bool dropped = false;  // the last sample was dropped (late by more than max_jump_ns)

 private:
  struct Bucket {
    int64_t k;
    double x;   // device ns since the origin
    int64_t y;  // host ns since the origin
  };
  void restart(int64_t ticks, int64_t host_ns);
  int64_t unwrap(int64_t ticks, int64_t near_ticks, int64_t elapsed_ns) const;
  double x_of(int64_t full_ticks) const;
  void take(int64_t full, int64_t host_ns);
  void fit();
  double line(double x) const noexcept { return a_ + b_ * x; }

  int64_t clock_hz_;
  ClockSyncParams p_;
  bool has_origin_ = false;
  int64_t origin_ticks_ = 0, origin_host_ = 0;
  int64_t last_ticks_ = 0, last_host_ = 0;
  std::vector<Bucket> buckets_;
  double a_ = 0.0, b_ = 1.0;
  double residual_ns_ = 0.0, trend_ns_ = 0.0, early_ns_ = 0.0;
  int64_t late_run_ = 0;
};

}  // namespace depz::timing
