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

#include "recording_services.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace depz_ros2
{

RecordingServices::RecordingServices(
  rclcpp::Node & node, std::function<std::shared_ptr<Connection>()> connection, Jump jump)
: log_(node.get_logger()), connection_(std::move(connection)), jump_(std::move(jump))
{
  pause_service_ = node.create_service<Pause>(
    "recording/pause",
    [this](const std::shared_ptr<Pause::Request>, std::shared_ptr<Pause::Response>) {
      ask("paused", [](Connection & now) {now.pipeline.replay_pause();});
    });
  resume_service_ = node.create_service<Resume>(
    "recording/resume",
    [this](const std::shared_ptr<Resume::Request>, std::shared_ptr<Resume::Response>) {
      ask("goes on", [](Connection & now) {now.pipeline.replay_resume();});
    });
  seek_service_ = node.create_service<Seek>(
    "recording/seek",
    [this](const std::shared_ptr<Seek::Request> asked, std::shared_ptr<Seek::Response> out) {
      out->success = seek(asked->time);
    });
}

// The answers of these types have no words: what went wrong is in the log.
void RecordingServices::ask(const char * what, const std::function<void(Connection &)> & of)
{
  try {
    const std::shared_ptr<Connection> now = connection_();
    if (!now) {throw std::runtime_error("it does not play");}
    of(*now);
    RCLCPP_INFO(log_, "recording: %s", what);
  } catch (const std::exception & e) {
    RCLCPP_WARN(log_, "recording: not %s: %s", what, e.what());
  }
}

bool RecordingServices::seek(const builtin_interfaces::msg::Time & to)
{
  const double seconds = to.sec + 1e-9 * to.nanosec;
  const std::string where = number("%.2f", seconds) + " s";
  try {
    const std::shared_ptr<Connection> now = connection_();
    if (!now) {throw std::runtime_error("it does not play");}
    const int64_t end_us = now->source.replay_info().duration_us;
    const double length = 1e-6 * static_cast<double>(end_us);
    // /diagnostics says the length rounded to 0.01 s: a jump to that is to the end
    if (seconds < 0 || seconds > length + 0.01) {
      throw std::runtime_error("it is " + number("%.2f", length) + " s long");
    }
    jump_(now, std::min(static_cast<int64_t>(std::llround(1e6 * seconds)), end_us));
    RCLCPP_INFO(log_, "recording: at %s", where.c_str());
    return true;
  } catch (const std::exception & e) {
    RCLCPP_WARN(log_, "recording: no jump to %s: %s", where.c_str(), e.what());
    return false;
  }
}

void RecordingServices::report(StreamReport & out) const
{
  const std::shared_ptr<Connection> now = connection_();
  if (!now) {return;}
  try {
    const depz_replay_info_t file = now->source.replay_info();
    out.paused = file.is_paused && !file.at_eof;
    out.recording.emplace_back("recording", out.paused ? "paused" : "playing");
    out.recording.emplace_back("recording_frame", std::to_string(file.current_frame + 1));
    out.recording.emplace_back("recording_frames", std::to_string(file.frame_count));
    out.recording.emplace_back(
      "recording_length_s", number("%.2f", 1e-6 * static_cast<double>(file.duration_us)));
  } catch (const depz::DepzError &) {  // it has just ended
  }
}

}  // namespace depz_ros2
