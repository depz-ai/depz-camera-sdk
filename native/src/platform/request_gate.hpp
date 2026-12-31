// SPDX-License-Identifier: Apache-2.0
//
// Windows and macOS: one request to a camera at a time. Every read and write of a control and every
// request of the camera's clock (the closed part's command_clock) is sent under the lock of
// the camera's USB port, one per process; the system's own order is not relied on. A camera that
// does not answer holds only its own. Python: platform/base.py request_gate.
//
// Internal: never installed.
#pragma once

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <unordered_map>

#include "common/abi.hpp"

namespace depz::platform {

// lock: a control's read or write. lock_clock: a request of the camera's clock, which lets every waiting
// control go first: a plain mutex can be taken again by the thread that has just let it go, and a control
// waited for a whole row of the clock's requests. After kClockWait the clock has its turn: controls sent
// without a pause would keep it out for ever. A control waits kControlWait at most, then DEPZ_E_TIMEOUT:
// longer than the 5 s after which Windows ends a request without an answer. Python: platform/base.py RequestGate.
class RequestGate {
 public:
  static constexpr std::chrono::milliseconds kControlWait{6000};
  explicit RequestGate(std::chrono::milliseconds control_wait = kControlWait) : control_wait_(control_wait) {}
  void lock() {
    std::unique_lock<std::mutex> l(mu_);
    ++controls_;
    const bool turn = cv_.wait_for(l, control_wait_, [this] { return !held_ && !clock_due_; });
    --controls_;
    if (!turn) {
      const double s = static_cast<double>(control_wait_.count()) / 1000;
      throw detail::DepzError(DEPZ_E_TIMEOUT, "the camera does not answer an earlier request: the control was not sent in time",
                              "{\"timeout_s\": " + std::to_string(s) + "}");
    }
    held_ = true;
  }
  void lock_clock() {
    std::unique_lock<std::mutex> l(mu_);
    if (!cv_.wait_for(l, kClockWait, [this] { return !held_ && controls_ == 0; })) {
      clock_due_ = true;
      cv_.wait(l, [this] { return !held_; });
      clock_due_ = false;
    }
    held_ = true;
  }
  void unlock() {
    {
      std::lock_guard<std::mutex> l(mu_);
      held_ = false;
    }
    cv_.notify_all();
  }

 private:
  static constexpr std::chrono::milliseconds kClockWait{50};
  const std::chrono::milliseconds control_wait_;
  std::mutex mu_;
  std::condition_variable cv_;
  bool held_ = false;
  int controls_ = 0;  // waiting
  bool clock_due_ = false;  // the clock has waited long enough: it is next
};

// usb_port as the camera's listing names it. The lock is never destroyed: a request without
// an answer may outlive main.
inline RequestGate &request_gate(const std::string &usb_port) {
  static std::mutex *const mu = new std::mutex;
  static auto *const gates = new std::unordered_map<std::string, RequestGate>;
  std::string key = usb_port;
  for (char &c : key)
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
  std::lock_guard<std::mutex> lock(*mu);
  return (*gates)[key];  // a map's node stays where it is
}

}  // namespace depz::platform
