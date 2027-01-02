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

#include "slam_walk_log.hpp"

#include <optional>
#include <string>

#include "stream_report.hpp"

namespace depz_ros2
{
namespace
{

double seconds(SlamWalkLog::Time from, SlamWalkLog::Time to)
{
  return std::chrono::duration<double>(to - from).count();
}

}  // namespace

std::optional<SlamPace::News> SlamWalkLog::take(Place place, Time now)
{
  if (place == Place::NONE) {return std::nullopt;}
  if (!began_) {began_ = now;}
  if (place == Place::LOOKING) {
    if (!looking_since_) {looking_since_ = now;}
    return std::nullopt;
  }
  if (place == Place::KNOWN) {
    const std::optional<Time> looked = looking_since_, away = away_since_;
    const bool was_lost = said_ != Place::KNOWN;
    looking_since_.reset();
    away_since_.reset();
    said_ = Place::KNOWN;
    if (looked) {
      return SlamPace::News{
        false, "slam: the place in the map is found after " + number(
          "%.1f", seconds(*looked, now)) + " s"};
    }
    if (!was_lost) {return std::nullopt;}
    return SlamPace::News{
      false, "slam: the place is found again after " + number("%.1f", seconds(*away, now)) + " s"};
  }
  if (!away_since_) {away_since_ = now;}
  if (said_ == place || said_ == Place::NO_DEPTH || seconds(*away_since_, now) < kLostFromS) {
    return std::nullopt;
  }
  if (said_ == Place::KNOWN) {lost_++;}
  said_ = place;
  return SlamPace::News{
    true, place == Place::LOST ?
    "slam: the place is lost: too few points of the picture agree" :
    "slam: the place is lost: the two eyes find no common points, there is no depth"};
}

std::string SlamWalkLog::end(
  const std::string & why, Time now, double way_m, int64_t taken, int64_t left_out)
{
  if (!running()) {return "";}
  over_ = true;
  return "slam: the walk is over (" + why + "): " + number("%.0f", seconds(*began_, now)) +
         " s, " + number("%.1f", way_m) + " m, " + std::to_string(taken) + " frames, " +
         std::to_string(left_out) + " left out, the place lost " + std::to_string(lost_) +
         (lost_ == 1 ? " time" : " times");
}

}  // namespace depz_ros2
