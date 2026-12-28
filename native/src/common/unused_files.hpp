// SPDX-License-Identifier: Apache-2.0
//
// What the SDK prepared in its cache and nobody has used for 30 days (header only: libdepz and the
// engine plugins). Python: depz_camera_sdk.cache_dir._drop_unused, the same rule and numbers.
#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#if !defined(_WIN32)
#include <utime.h>
#endif

#include "common/u8path.hpp"

namespace depz::cache {

inline constexpr std::chrono::hours kUnused{30 * 24};
inline constexpr size_t kAtOnce = 16;  // per call: it follows a build and must not hold a start up

// A use of a cache file: its modification time is now (fail-open).
inline void touch(const std::filesystem::path &file) {
#if defined(_WIN32)
  std::error_code ec;
  std::filesystem::last_write_time(file, std::filesystem::file_time_type::clock::now(), ec);
#else
  ::utime(file.c_str(), nullptr);  // (a file of another owner that may be written, too)
#endif
}

// Deletes the files of `folder` whose name `ours` accepts and that were last used more than kUnused
// before `now`, the oldest first, with each its <name><companion>. Files only, of this folder only; a
// link is neither deleted nor followed. How many went; never throws.
template <class Ours>
size_t drop_unused(const std::filesystem::path &folder, Ours &&ours, const std::string &companion = "",
                   std::filesystem::file_time_type now = std::filesystem::file_time_type::clock::now()) noexcept {
  namespace fs = std::filesystem;
  size_t dropped = 0;
  try {
    std::error_code ec;
    if (fs::symlink_status(folder, ec).type() != fs::file_type::directory) return 0;
    std::vector<std::pair<fs::file_time_type, fs::path>> old;
    for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
      std::error_code one;
      const fs::path p = it->path();
      if (!ours(u8::str(p.filename())) || fs::symlink_status(p, one).type() != fs::file_type::regular) continue;
      const fs::file_time_type used = fs::last_write_time(p, one);
      if (!one && used < now - kUnused) old.emplace_back(used, p);
    }
    std::sort(old.begin(), old.end());
    if (old.size() > kAtOnce) old.resize(kAtOnce);
    for (const auto &[used, p] : old) {
      std::error_code one;
      if (!fs::remove(p, one) || one) continue;  // in use (Windows), read-only: it stays
      dropped++;
      if (!companion.empty()) fs::remove(folder / u8::path(u8::str(p.filename()) + companion), one);
    }
  } catch (...) {  // a clean-up is never the caller's failure
  }
  return dropped;
}

}  // namespace depz::cache
