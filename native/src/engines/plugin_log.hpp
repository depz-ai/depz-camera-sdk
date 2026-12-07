// SPDX-License-Identifier: Apache-2.0
//
// An engine plugin's records for the host's log (plugin_abi.h: depz_engine_plugin_take_log): a
// plugin has no context to log through, so it notes them on the opening thread and the host
// takes them after the open. Header-only: each plugin module has its own queue.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include <depz/depz.h>

namespace depz::engines::plugin_log {

// The calling thread's records not taken yet (at most 16: a host that never takes them).
inline thread_local std::vector<std::pair<depz_log_level, std::string>> t_records;

inline void note(depz_log_level level, std::string line) {
  if (t_records.size() >= 16) t_records.erase(t_records.begin());
  t_records.emplace_back(level, std::move(line));
}

// depz_engine_plugin_take_log: the oldest record into out (cap bytes, NUL-terminated, cut short)
// and *level_out; its length (at least 1), 0 when none is left. Never throws (a failure, out of
// memory: 0).
inline size_t take(depz_log_level *level_out, char *out, size_t cap) noexcept {
  try {
    if (t_records.empty()) return 0;
    std::pair<depz_log_level, std::string> r = std::move(t_records.front());
    t_records.erase(t_records.begin());
    if (level_out != nullptr) *level_out = r.first;
    if (out != nullptr && cap > 0) {
      const size_t n = std::min(cap - 1, r.second.size());
      std::memcpy(out, r.second.data(), n);
      out[n] = '\0';
    }
    return r.second.empty() ? 1 : r.second.size();
  } catch (...) {
    return 0;
  }
}

}  // namespace depz::engines::plugin_log
