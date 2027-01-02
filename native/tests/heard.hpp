// SPDX-License-Identifier: Apache-2.0
//
// What a progress function was told, in short words, and what it answers.
#pragma once

#include <depz/depz.h>

#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace depz::testing {

struct Heard {
  std::vector<std::string> steps;   // "download begin", "download checking", ..., each once in a row
  std::vector<int64_t> done;        // of every event, where it was known
  int calls = 0;
  bool one_thread = true;           // every event on the thread that made this
  std::function<bool(const depz_progress_event_t &)> cancel;  // true: cancel here

  static int32_t fn(void *user, const depz_progress_event_t *e) { return static_cast<Heard *>(user)->tell(*e); }

  static std::string word(const depz_progress_event_t &e) {
    static const char *const kSteps[] = {"camera", "download", "prepare", "picture", "engines"};
    static const char *const kStates[] = {"begin", "", "end", "stopped"};
    static const char *const kDetails[] = {"", "waiting_for_other", "checking", "unpacking", "building", "warmup", "starting_again"};
    std::string w = kSteps[e.step];
    if (*kStates[e.state] != 0) w += std::string(" ") + kStates[e.state];
    if (*kDetails[e.detail] != 0) w += std::string(" ") + kDetails[e.detail];
    return w;
  }
  bool has(const std::string &w) const {
    for (const auto &s : steps)
      if (s == w) return true;
    return false;
  }

 private:
  int32_t tell(const depz_progress_event_t &e) {
    calls++;
    one_thread = one_thread && std::this_thread::get_id() == mine_;
    if (const std::string w = word(e); steps.empty() || steps.back() != w) steps.push_back(w);
    if (e.done >= 0) done.push_back(e.done);
    return cancel && cancel(e) ? 1 : 0;
  }
  std::thread::id mine_ = std::this_thread::get_id();
};

}  // namespace depz::testing
