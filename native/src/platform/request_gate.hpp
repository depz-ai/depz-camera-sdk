// SPDX-License-Identifier: Apache-2.0
//
// Windows: one request to a camera at a time. Every read and write of a control and every
// request of the camera's clock (the closed part's command_clock) is sent under the lock of
// the camera's USB port, one per process; Windows' own order is not relied on. A camera that
// does not answer holds only its own. Python: platform/windows.py request_gate.
//
// Internal: never installed.
#pragma once

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <unordered_map>

namespace depz::platform {

// lock: a control's read or write. lock_clock: a request of the camera's clock, which lets every waiting
// control go first: a plain mutex can be taken again by the thread that has just let it go, and a control
// waited for a whole row of the clock's requests. After kClockWait the clock has its turn: controls sent
// without a pause would keep it out for ever. Python: platform/base.py RequestGate.
class RequestGate {
 public:
  void lock() {
    std::unique_lock<std::mutex> l(mu_);
    ++controls_;
    cv_.wait(l, [this] { return !held_ && !clock_due_; });
    --controls_;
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
