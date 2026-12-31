// SPDX-License-Identifier: Apache-2.0
//
// Sleeping on macOS to within a millisecond. macOS puts timers together: a sleep of 26 ms ended 10.0 ms late (median;
// measured, contracts/camera-timing/FORMAT.md section 6.1). In the first latency class and by halves it is 0.4 ms.
// Elsewhere both do nothing but cap one sleep at 50 ms.
//
// Internal: never installed.
#pragma once

#include <algorithm>
#include <cstdint>

#if defined(__APPLE__)
#include <mach/mach.h>
#include <mach/thread_policy.h>
#endif

namespace depz::wake {

// This thread's timers are in the first latency class while it lives; then as before (the thread may be the program's).
class OnTime {
 public:
#if defined(__APPLE__)
  OnTime() noexcept {
    mach_msg_type_number_t n = THREAD_LATENCY_QOS_POLICY_COUNT;
    boolean_t by_default = FALSE;
    thread_latency_qos_policy_data_t was{LATENCY_QOS_TIER_UNSPECIFIED};
    if (thread_policy_get(self_, THREAD_LATENCY_QOS_POLICY, reinterpret_cast<thread_policy_t>(&was), &n, &by_default) ==
        KERN_SUCCESS)
      was_ = was;
    set({LATENCY_QOS_TIER_0});
  }
  ~OnTime() {
    set(was_);
    mach_port_deallocate(mach_task_self(), self_);
  }
#else
  OnTime() noexcept {}
  ~OnTime() {}
#endif
  OnTime(const OnTime &) = delete;
  OnTime &operator=(const OnTime &) = delete;

#if defined(__APPLE__)
 private:
  void set(thread_latency_qos_policy_data_t to) noexcept {
    thread_policy_set(self_, THREAD_LATENCY_QOS_POLICY, reinterpret_cast<thread_policy_t>(&to),
                      THREAD_LATENCY_QOS_POLICY_COUNT);
  }
  const mach_port_t self_ = mach_thread_self();
  thread_latency_qos_policy_data_t was_{LATENCY_QOS_TIER_UNSPECIFIED};
#endif
};

// How long to sleep now when left_ns are left.
inline int64_t nap_ns(int64_t left_ns) noexcept {
#if defined(__APPLE__)
  if (left_ns > 4000000) left_ns /= 2;
#endif
  return std::min<int64_t>(left_ns, 50000000);
}

}  // namespace depz::wake
