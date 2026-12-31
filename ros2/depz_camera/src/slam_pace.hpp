// Copyright 2026 DEPZ
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

// Whether the computer keeps up with the pictures SLAM is given: the share of them left out lately,
// not over the whole walk (a good hour would hide a bad minute). The same counting and the same
// limits as the viewer's SLAM page (pace.ts; tests/ci/test_ros2_scripts.py compares them).
#pragma once

#include <chrono>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>

namespace depz_ros2
{

class SlamPace
{
public:
  using Time = std::chrono::steady_clock::time_point;
  static constexpr double kOverS = 5.0;   // the share is counted over so long
  static constexpr double kFromS = 2.0;   // and first known after so long
  static constexpr double kTooMany = 0.2;  // from this share on the path suffers,
  static constexpr double kFewAgain = 0.15;  // and it is over below this one
  static constexpr double kSayEveryS = 30.0;  // a log line at most so often

  // A new walk: the counters start from 0, nothing is known yet.
  void begin();
  // The walk's counters now.
  void take(int64_t taken, int64_t skipped, Time now);
  // The share left out, 0 to 1; none: not known yet, or no picture came.
  const std::optional<double> & share() const {return share_;}
  // What is wrong, in words; "": it keeps up, or that is not known.
  std::string trouble() const;

  struct News
  {
    bool warning;
    std::string text;
  };
  // A line for the log: the trouble, at most every kSayEveryS, and once that it is over.
  std::optional<News> news(Time now);

private:
  struct Count
  {
    Time at;
    int64_t taken, skipped;
  };
  std::deque<Count> seen_;
  std::optional<double> share_;
  bool too_many_ = false;
  std::optional<Time> said_at_;
  bool said_ = false;  // the trouble is in the log, its end is not
};

}  // namespace depz_ros2
