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

#include "preparing.hpp"

#include <algorithm>
#include <cstdio>

#include "stream_report.hpp"

namespace depz_ros2
{
namespace
{

constexpr double kMegabyte = 1e6;
constexpr auto kTellEvery = std::chrono::seconds(1), kLogEvery = std::chrono::seconds(10);
constexpr double kLogAfterS = 1.0;

const char * step_word(depz_progress_step step)
{
  switch (step) {
    case DEPZ_PROGRESS_STEP_CAMERA: return "camera";
    case DEPZ_PROGRESS_STEP_DOWNLOAD: return "download";
    case DEPZ_PROGRESS_STEP_PREPARE: return "prepare";
    case DEPZ_PROGRESS_STEP_PICTURE: return "picture";
    default: return "engines";
  }
}

std::string what(const depz_progress_event_t & e)
{
  const std::string name = e.name ? e.name : "";
  if (e.step == DEPZ_PROGRESS_STEP_PREPARE) {
    return "preparing the depth model on " + name;
  }
  if (e.step == DEPZ_PROGRESS_STEP_CAMERA) {
    return e.detail == DEPZ_PROGRESS_DETAIL_STARTING_AGAIN ?
           "starting camera " + name + " again, one eye sent no picture" : "opening camera " + name;
  }
  std::string text = e.step == DEPZ_PROGRESS_STEP_ENGINES ? "installing " : "downloading ";
  text += name;
  if (e.items > 1) {text += " (" + std::to_string(e.item) + " of " + std::to_string(e.items) + ")";}
  return text;
}

}  // namespace

std::string preparing_text(const depz_progress_event_t & e)
{
  std::string text = what(e);
  if (e.state == DEPZ_PROGRESS_END) {
    return text + ": done in " + number("%.0f", e.elapsed_s) + " s";
  }
  if (e.state == DEPZ_PROGRESS_STOPPED) {return text + ": stopped";}
  if (e.step == DEPZ_PROGRESS_STEP_PREPARE) {
    text += ": " + number("%.0f", std::max(0.0, e.elapsed_s)) + " s so far";
    if (e.earlier_s > 0 && e.earlier_other_model == 0) {
      text += ", " + number("%.0f", e.earlier_s) + " s the last time";
    } else if (e.detail == DEPZ_PROGRESS_DETAIL_BUILDING) {
      text += ", it can take minutes, once";
    }
    return text;
  }
  if (e.detail == DEPZ_PROGRESS_DETAIL_WAITING_FOR_OTHER) {
    return text + ": another program fetches the same, waiting for it";
  }
  if (e.detail == DEPZ_PROGRESS_DETAIL_CHECKING) {return text + ": checking the file";}
  if (e.detail == DEPZ_PROGRESS_DETAIL_UNPACKING) {return text + ": unpacking";}
  if (e.total > 0 && e.done >= 0) {
    text += ": " + number("%.0f", static_cast<double>(e.done) / kMegabyte) + " of " +
      number("%.0f", static_cast<double>(e.total) / kMegabyte) + " MB";
  }
  if (e.quiet_s >= 5) {
    return text + ", no data for " + number("%.0f", e.quiet_s) + " s: is the network there?";
  }
  if (e.bytes_per_s > 0) {text += ", " + number("%.1f", e.bytes_per_s / kMegabyte) + " MB/s";}
  if (e.seconds_left >= 0) {text += ", about " + number("%.0f", e.seconds_left) + " s left";}
  return text;
}

std::vector<std::pair<std::string, std::string>> preparing_values(const depz_progress_event_t & e)
{
  std::vector<std::pair<std::string, std::string>> values{
    {"preparing", step_word(e.step)}, {"preparing_name", e.name ? e.name : ""}};
  if (e.done >= 0) {
    values.emplace_back(
      "preparing_done_mb", number("%.1f", static_cast<double>(e.done) / kMegabyte));
  }
  if (e.total >= 0) {
    values.emplace_back(
      "preparing_total_mb", number("%.1f", static_cast<double>(e.total) / kMegabyte));
  }
  if (e.elapsed_s >= 0) {values.emplace_back("preparing_elapsed_s", number("%.0f", e.elapsed_s));}
  if (e.earlier_s > 0 && e.earlier_other_model == 0) {
    values.emplace_back("preparing_last_time_s", number("%.0f", e.earlier_s));
  }
  return values;
}

int32_t Preparing::on_event(void * self, const depz_progress_event_t * event)
{
  Preparing & me = *static_cast<Preparing *>(self);
  if (!me.ros_.is_valid()) {return 1;}
  me.event(*event);
  return 0;
}

void Preparing::event(const depz_progress_event_t & e)
{
  const Clock::time_point now = Clock::now();
  const bool over = e.state == DEPZ_PROGRESS_END || e.state == DEPZ_PROGRESS_STOPPED;
  const bool change = e.state != DEPZ_PROGRESS_GOING || e.detail != detail_ || e.item != item_;
  detail_ = e.detail, item_ = e.item;
  if (e.state == DEPZ_PROGRESS_BEGIN) {in_log_ = false;}
  if (change || now - told_ >= kTellEvery) {
    told_ = now;
    tell_(preparing_text(e), preparing_values(e));
  }
  const bool late = e.elapsed_s >= kLogAfterS;  // a step of less than a second is nobody's concern
  if (late && (over || !in_log_ || now - logged_ >= kLogEvery)) {
    in_log_ = true, logged_ = now;
    RCLCPP_INFO(log_, "depth: %s", preparing_text(e).c_str());
  }
}

}  // namespace depz_ros2
