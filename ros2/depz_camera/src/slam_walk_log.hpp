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

// The lines of a walk for the log: the place lost and found again, the place found in a loaded map,
// and the walk's end with its numbers.
#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

#include "slam_pace.hpp"

namespace depz_ros2
{

class SlamWalkLog
{
public:
  using Time = std::chrono::steady_clock::time_point;
  // A place away for less than this is not worth a line: a jolt of a few pictures.
  static constexpr double kLostFromS = 0.5;

  // What the walk knows of the camera's place.
  enum class Place
  {
    NONE,      // no picture yet
    LOOKING,   // for it in a loaded map
    KNOWN,
    LOST,      // too few points agree
    NO_DEPTH,  // the two eyes find no common points
  };

  // A new walk.
  void begin() {*this = SlamWalkLog();}
  // The place now; a line when it is news.
  std::optional<SlamPace::News> take(Place place, Time now);
  // It has begun and its end is not said.
  bool running() const {return began_ && !over_;}
  // The walk is over: why, and its numbers. "": it had not begun, or its end is said already.
  std::string end(
    const std::string & why, Time now, double way_m, int64_t taken, int64_t left_out);

private:
  std::optional<Time> began_, looking_since_, away_since_;
  Place said_ = Place::KNOWN;  // the last line: KNOWN, LOST or NO_DEPTH
  int lost_ = 0;
  bool over_ = false;
};

}  // namespace depz_ros2
