// SPDX-License-Identifier: Apache-2.0
//
// The host clock, ns: the reference's host_clock_ns() (time.perf_counter_ns /
// time.monotonic_ns): CLOCK_MONOTONIC on Linux, QueryPerformanceCounter on Windows,
// mach_absolute_time on macOS (contracts/camera-timing/timing.json). One
// implementation for depz_host_clock_ns and the capture's arrival times.
//
// Internal: never installed.
#pragma once

#include <cstdint>

namespace depz::timing {

int64_t host_clock_ns() noexcept;

// ticks * 1e9 / freq without overflow and without rounding through a double, as
// Python's _PyTime_MulDiv: (ticks / freq) * 1e9 + (ticks % freq) * 1e9 / freq.
constexpr int64_t ticks_to_ns(int64_t ticks, int64_t freq) noexcept {
  return (ticks / freq) * 1000000000 + (ticks % freq) * 1000000000 / freq;
}

}  // namespace depz::timing
