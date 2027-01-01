// SPDX-License-Identifier: Apache-2.0
//
// What a blocking call tells of itself (depz/base/callbacks.h: depz_progress_event_t; the words and the
// numbers: contracts/sdk/progress.json; what comes out of what: contracts/sdk/progress_vectors.json).
//
// A Teller belongs to one call and to the thread of that call. Without a function every method is a
// comparison and a return: no clock is read, nothing is allocated, no thread is started for it.
// Internal.
#pragma once

#include <depz/depz.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

#include "common/abi.hpp"

namespace depz::progress {

// Two events of a step that differ in nothing but their numbers are this far apart at least (a change is
// told at once), and whatever waits asks this often.
inline constexpr double kEveryS = 0.2;
inline constexpr std::chrono::milliseconds kSlice{200};
// The speed is that of the last seconds; nothing is said of it before this much of them since the first bytes.
inline constexpr double kSpeedWindowS = 5.0, kSpeedMinS = 3.0;
// Hashing, unpacking and copying ask after each such piece.
inline constexpr uint64_t kPieceBytes = 4u << 20;

inline double steady_seconds() {
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

struct Listener {
  depz_progress_event_fn fn = nullptr;
  void *user = nullptr;
};

class Teller {
 public:
  using Clock = double (*)();  // seconds, never back; tests give their own
  explicit Teller(Listener to = {}, Clock clock = &steady_seconds) : to_(to), clock_(clock) {}
  Teller(const Teller &) = delete;
  Teller &operator=(const Teller &) = delete;

  bool listens() const noexcept { return to_.fn != nullptr; }
  bool cancelled() const noexcept { return cancelled_; }
  // The program has heard something.
  bool has_told() const noexcept { return e_.struct_size != 0; }
  // A step has begun and not ended.
  bool in_step() const noexcept { return open_; }

  // All of them: false once the program has cancelled (the step ends without another word).
  bool begin(depz_progress_step step, std::string name, int32_t item = 1, int32_t items = 1,
             depz_progress_detail detail = DEPZ_PROGRESS_DETAIL_NONE) {
    if (!listens()) return true;
    if (cancelled_) return false;
    open_ = true;
    e_ = {};
    e_.struct_size = sizeof e_;
    e_.step = step;
    e_.detail = detail;
    e_.earlier_s = -1;
    began_ = clock_();
    set_file(std::move(name), item, items);
    return tell(DEPZ_PROGRESS_BEGIN);
  }
  // A step that goes on in another call: `began` and `told` as its begin's Teller had them.
  void go_on(depz_progress_step step, double began, double told) {
    if (!listens()) return;
    open_ = true;
    e_ = {};
    e_.struct_size = sizeof e_;
    e_.step = step;
    e_.earlier_s = -1;
    set_file("", 1, 1);
    began_ = began;
    told_ = told;
  }
  double began() const noexcept { return began_; }
  double told() const noexcept { return told_; }
  // The next file of the step.
  bool file(std::string name, int32_t item, int32_t items) {
    if (!telling()) return !cancelled_;
    e_.detail = DEPZ_PROGRESS_DETAIL_NONE;
    set_file(std::move(name), item, items);
    return tell(DEPZ_PROGRESS_GOING);
  }
  bool detail(depz_progress_detail d) {
    if (!telling()) return !cancelled_;
    if (d == e_.detail) return going();
    e_.detail = d;
    awaited_ = false;
    n_ = 0;
    return tell(DEPZ_PROGRESS_GOING);
  }
  // Bytes of the file that are there, and all of them (below 0: not known). done as before: none came.
  bool bytes(int64_t done, int64_t total) {
    if (!telling()) return !cancelled_;
    const double now = clock_();
    const bool from_other = e_.detail != DEPZ_PROGRESS_DETAIL_NONE;
    if (from_other) e_.detail = DEPZ_PROGRESS_DETAIL_NONE;
    if (!awaited_ || done < e_.done) {  // the first news, or it starts again
      n_ = 0;
      flows_ = false;
      moved_ = now;
    } else if (done > e_.done) {
      flows_ = true;
      moved_ = now;
    }
    awaited_ = true;
    e_.done = done;
    if (total >= 0) e_.total = total;
    return !from_other && now - told_ < kEveryS - 1e-9 ? true : tell(DEPZ_PROGRESS_GOING);
  }
  // Nothing new; asked while something is waited for, as often as the caller likes.
  bool going() {
    if (!telling()) return !cancelled_;
    return clock_() - told_ < kEveryS - 1e-9 ? true : tell(DEPZ_PROGRESS_GOING);
  }
  // How long the same took on this machine before (below 0: never).
  void earlier(double seconds, bool other_model) {
    e_.earlier_s = seconds;
    e_.earlier_other_model = seconds >= 0 && other_model ? 1 : 0;
  }
  void end() { finish(DEPZ_PROGRESS_END); }
  // Never throws: a destructor calls it. The failure it is told for stays the thread's last error.
  void stopped() noexcept {
    try {
      if (!telling()) return finish(DEPZ_PROGRESS_STOPPED);
      depz::detail::CallbackScope keep;
      finish(DEPZ_PROGRESS_STOPPED);
      keep.finish(DEPZ_OK, "progress");
    } catch (...) {
    }
  }

 private:
  bool telling() const noexcept { return listens() && open_ && !cancelled_; }
  void set_file(std::string name, int32_t item, int32_t items) {
    name_ = std::move(name);
    e_.item = item;
    e_.items = items;
    e_.done = e_.total = -1;
    awaited_ = false;
    n_ = 0;
  }
  void finish(depz_progress_state s) {
    if (telling()) {
      e_.detail = DEPZ_PROGRESS_DETAIL_NONE;
      awaited_ = false;
      n_ = 0;
      tell(s);
    }
    open_ = false;
  }
  bool tell(depz_progress_state s) {
    const double now = clock_();
    told_ = now;
    e_.state = s;
    e_.name = name_.c_str();
    e_.elapsed_s = now - began_;
    e_.bytes_per_s = e_.seconds_left = e_.quiet_s = -1;
    if (awaited_ && !(e_.total > 0 && e_.done >= e_.total)) {
      e_.quiet_s = now - moved_;
      if (flows_) measure(now);
    }
    const int32_t answer = to_.fn(to_.user, &e_);
    if (answer != 0 && s != DEPZ_PROGRESS_END && s != DEPZ_PROGRESS_STOPPED) cancelled_ = true;
    return !cancelled_;
  }
  void measure(double now) {
    sample(now);
    const At &from = at_[first_];
    if (now - from.t < kSpeedMinS) return;
    e_.bytes_per_s = static_cast<double>(e_.done - from.done) / (now - from.t);
    if (e_.total > 0 && e_.bytes_per_s > 0) e_.seconds_left = static_cast<double>(e_.total - e_.done) / e_.bytes_per_s;
  }
  // The bytes at the last told events, those of the window and the one before it.
  void sample(double now) {
    if (n_ == 0) first_ = 0;
    if (n_ == kSamples) {
      first_ = (first_ + 1) % kSamples;
      n_--;
    }
    at_[(first_ + n_) % kSamples] = {now, e_.done};
    n_++;
    while (n_ > 2 && now - at_[first_].t > kSpeedWindowS) {
      first_ = (first_ + 1) % kSamples;
      n_--;
    }
  }

  struct At {
    double t;
    int64_t done;
  };
  static constexpr size_t kSamples = 32;  // more than kSpeedWindowS / kEveryS

  const Listener to_;
  const Clock clock_;
  bool cancelled_ = false, open_ = false, awaited_ = false;
  bool flows_ = false;  // bytes have come since they began to be awaited
  depz_progress_event_t e_{};
  std::string name_;
  double began_ = 0, told_ = 0, moved_ = 0;
  At at_[kSamples];
  size_t first_ = 0, n_ = 0;
};

// A step that ends with its scope: end() when the work is done, else (an exception, a return) it is stopped.
class Step {
 public:
  explicit Step(Teller &t) : t_(t) {}
  ~Step() {
    if (!ended_) t_.stopped();
  }
  Step(const Step &) = delete;
  Step &operator=(const Step &) = delete;
  void end() {
    ended_ = true;
    t_.end();
  }

 private:
  Teller &t_;
  bool ended_ = false;
};

}  // namespace depz::progress
