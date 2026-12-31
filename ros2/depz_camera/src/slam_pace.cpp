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

#include "slam_pace.hpp"

#include <string>

#include "stream_report.hpp"

namespace depz_ros2
{
namespace
{

// Between two counts kept: the status is read far more often.
constexpr double kStepS = 0.1;

double seconds(SlamPace::Time from, SlamPace::Time to)
{
  return std::chrono::duration<double>(to - from).count();
}

}  // namespace

void SlamPace::begin()
{
  seen_.clear();
  share_.reset();
  too_many_ = false;
}

void SlamPace::take(int64_t taken, int64_t skipped, Time now)
{
  if (taken + skipped == 0 || (!seen_.empty() && seconds(seen_.back().at, now) < kStepS)) {return;}
  seen_.push_back({now, taken, skipped});
  // the first one left is the newest that is old enough
  while (seen_.size() > 1 && seconds(seen_[1].at, now) >= kOverS) {
    seen_.pop_front();
  }
  const Count & from = seen_.front();
  if (seconds(from.at, now) < kFromS) {return;}
  const int64_t left = skipped - from.skipped, all = taken - from.taken + left;
  share_.reset();
  if (all > 0) {share_ = static_cast<double>(left) / static_cast<double>(all);}
  too_many_ = share_ && *share_ >= (too_many_ ? kFewAgain : kTooMany);
}

std::string SlamPace::trouble() const
{
  if (!too_many_) {return "";}
  return "slam: the computer cannot keep up: " + number("%.0f", 100 * *share_) +
         " of 100 frames left out in the last 5 s; lower frame_rate or depth load";
}

std::optional<SlamPace::News> SlamPace::news(Time now)
{
  const std::string wrong = trouble();
  if (!wrong.empty()) {
    if (said_at_ && seconds(*said_at_, now) < kSayEveryS) {return std::nullopt;}
    said_at_ = now;
    said_ = true;
    return News{true, wrong};
  }
  if (!said_ || !share_) {return std::nullopt;}
  said_ = false;
  return News{false, "slam: the computer keeps up again"};
}

}  // namespace depz_ros2
