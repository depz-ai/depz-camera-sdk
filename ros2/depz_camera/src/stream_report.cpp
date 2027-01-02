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

#include "stream_report.hpp"

#include <cstdio>
#include <utility>

#include <diagnostic_msgs/msg/key_value.hpp>

namespace depz_ros2
{

std::string number(const char * format, double value)
{
  char text[64];
  std::snprintf(text, sizeof text, format, value);
  return text;
}

diagnostic_msgs::msg::DiagnosticStatus diagnostic_status(
  const std::string & name,
  const StreamReport & report)
{
  using Status = diagnostic_msgs::msg::DiagnosticStatus;
  constexpr double kSilentS = 2.0;
  // a topic may be quiet by itself; a camera that is silent is not well
  const uint8_t quiet = report.from_ros ? Status::WARN : Status::ERROR;
  Status status;
  status.name = name;
  status.hardware_id = report.hardware_id;
  if (report.state == State::FAILED) {
    status.level = Status::ERROR, status.message = "FAILED: " + report.error;
  } else if (report.state == State::LOST) {
    status.level = quiet,
    status.message = (report.from_ros ? "input quiet: " : "camera lost: ") + report.error;
  } else if (report.state == State::ENDED) {
    status.level = Status::WARN, status.message = "the recording has ended";
  } else if (report.state == State::STARTING) {
    status.level = Status::WARN,
    status.message = !report.waiting_for.empty() || report.from_ros ?
      "starting: " + report.waiting_for : "starting";
  } else if (report.silent_s > kSilentS) {
    status.level = quiet, status.message = "no frame for " + number("%.1f", report.silent_s) + " s";
  } else if (report.blind) {
    status.level = Status::ERROR,
    status.message = "blind: the picture has no texture (" + number("%.1f", report.texture) +
      " grey levels): the lens covered, or the dark";
  } else if (report.late) {
    status.level = Status::ERROR,
    status.message = "late: the last cloud is " + number("%.1f", report.cloud_age_s) +
      " s old, more than stall_timeout_s: blind/points is a wall";
  } else if (report.paused) {
    status.level = Status::OK, status.message = "the recording is paused";
  } else if (!report.slam_trouble.empty()) {
    status.level = Status::WARN, status.message = report.slam_trouble;
  } else if (report.publish_errors > 0) {
    status.level = Status::WARN,
    status.message = number("%.1f", report.camera_hz) + " Hz; " +
      std::to_string(report.publish_errors) + " frame(s) not published: " + report.publish_error;
  } else {
    status.level = Status::OK, status.message = number("%.1f", report.camera_hz) + " Hz";
  }
  const auto add = [&status](const char * key, std::string value) {
      diagnostic_msgs::msg::KeyValue pair;
      pair.key = key;
      pair.value = std::move(value);
      status.values.push_back(std::move(pair));
    };
  const char * const names[] = {"STARTING", "STREAMING", "LOST", "FAILED", "ENDED"};
  add("state", names[static_cast<int>(report.state)]);
  add("camera_hz", number("%.1f", report.camera_hz));        // what the camera sends
  // what the node got out of it (a frame that does not decode is lost here)
  add("published_hz", number("%.1f", report.published_hz));
  add("depth_hz", number("%.1f", report.depth_hz));          // frames that carry a depth map
  add("camera_drops", std::to_string(report.totals.camera_drops));
  add("output_drops", std::to_string(report.totals.output_drops));
  add("usb_frames_lost", std::to_string(report.totals.usb_frames_lost));
  add("reconnects", std::to_string(report.reconnects));
  add("seconds_since_last_frame", number("%.2f", report.silent_s));
  add("last_error", report.error);
  add("publish_errors", std::to_string(report.publish_errors));
  if (!report.publish_error.empty()) {add("last_publish_error", report.publish_error);}
  if (report.texture >= 0) {add("texture", number("%.1f", report.texture));}
  if (report.cloud_age_s >= 0) {add("cloud_age_s", number("%.2f", report.cloud_age_s));}
  if (!report.calibration.empty()) {add("calibration", report.calibration);}
  if (!report.calibration_note.empty()) {add("calibration_note", report.calibration_note);}
  for (const auto & values :
    {report.preparing, report.recording, report.recalibration, report.slam})
  {
    for (const auto & [key, value] : values) {
      add(key.c_str(), value);
    }
  }
  return status;
}

}  // namespace depz_ros2
