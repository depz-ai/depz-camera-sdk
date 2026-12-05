// SPDX-License-Identifier: Apache-2.0
#include "timing/host_clock.hpp"

#include <ctime>

#if defined(_WIN32)
#include <windows.h>
#elif defined(__APPLE__)
#include <mach/mach_time.h>
#endif

namespace depz::timing {

int64_t host_clock_ns() noexcept {
#if defined(_WIN32)
  static const int64_t freq = [] {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    return static_cast<int64_t>(f.QuadPart);
  }();
  LARGE_INTEGER now;
  QueryPerformanceCounter(&now);
  return ticks_to_ns(static_cast<int64_t>(now.QuadPart), freq);
#elif defined(__APPLE__)
  static const mach_timebase_info_data_t tb = [] {
    mach_timebase_info_data_t t;
    mach_timebase_info(&t);
    return t;
  }();
  return static_cast<int64_t>(mach_absolute_time() * tb.numer / tb.denom);
#else
  timespec ts{};
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<int64_t>(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
#endif
}

}  // namespace depz::timing
