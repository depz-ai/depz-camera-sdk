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

#include "capture_mode.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "stream_report.hpp"

namespace depz_ros2
{

depz::CaptureMode mode_at_rate(const std::vector<depz::CaptureMode> & modes, double rate)
{
  int default_width = 0;
  double default_rate = 0;
  for (const depz::CaptureMode & m : modes) {
    if (m.is_default) {
      default_width = m.eye_width;
      default_rate = m.fps;
    }
  }
  std::set<double, std::greater<double>> rates;
  const depz::CaptureMode * best = nullptr;
  // faster than the default: the largest picture; else the distance from the default size, a
  // smaller picture after every larger one
  const auto away = [&](const depz::CaptureMode & m) {
      if (rate > default_rate + 0.01) {return -m.eye_width;}
      const int more = m.eye_width - default_width;
      return more >= 0 ? more : 100000 - more;
    };
  for (const depz::CaptureMode & m : modes) {
    if (!m.stereo || std::string(m.fourcc) != "MJPG") {continue;}
    rates.insert(m.fps);
    if (std::abs(m.fps - rate) < 0.01 && (!best || away(m) < away(*best))) {best = &m;}
  }
  if (best) {return *best;}
  std::string has;
  for (const double r : rates) {
    has += (has.empty() ? "" : ", ") + number("%g", r);
  }
  throw std::runtime_error(
          "frame_rate: this camera has no " + number("%g", rate) + " frames a second, it has " +
          (has.empty() ? "none with two eyes" : has));
}

}  // namespace depz_ros2
