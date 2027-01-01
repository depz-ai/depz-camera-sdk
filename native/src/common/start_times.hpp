// SPDX-License-Identifier: Apache-2.0
//
// How long the preparations of a model took on this machine: <cache>/start-times.json, the file the
// viewer of 0.9.7 began (depz_camera_app/first_start.py: the same fields and rules).
//   {"prepare": [{"engine", "family", "variant", "building", "seconds", "at"}, ...], "starts": {...}}
// "starts" (each program's last start) and whatever else is in it is the programs' own and stays. A file that cannot be read or written
// costs only the hint: nothing here fails. Internal.
#pragma once

#include <string>

namespace depz::start_times {

// Shorter ones are a load, not a preparation: not kept (a build always is).
inline constexpr double kKeptFromS = 5.0;
inline constexpr int kKeptTimes = 5;     // of one engine, model and kind of work
inline constexpr size_t kKeptAll = 100;

struct Work {
  std::string engine, family, variant;
  bool building = false;
};

struct Earlier {
  double seconds = -1;       // below 0: never done here
  bool other_model = false;  // another model's on this engine
};

// The last time of the same work here, else of the same engine with another model.
Earlier earlier(const std::string &cache_root, const Work &w);

// Keeps it (kKeptFromS). Written beside and renamed, one writer after the other (start-times.json.lock; the
// programs hold it too).
void keep(const std::string &cache_root, const Work &w, double seconds);

}  // namespace depz::start_times
