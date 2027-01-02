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

// Where the node's camera is, and what /diagnostics says of it: the state and the numbers in, one
// DiagnosticStatus out.
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include <diagnostic_msgs/msg/diagnostic_status.hpp>

namespace depz_ros2
{

// Where the node's camera is (README, Reliability): STARTING until the first frame; STREAMING; LOST
// (the camera went or went silent: the node looks for it and rebuilds the pipeline); FAILED (what
// no camera coming back mends); ENDED (a recording that does not loop).
enum class State { STARTING, STREAMING, LOST, FAILED, ENDED };

// What the connections that ended counted (the counters of a pipeline start from 0).
struct Totals
{
  int64_t camera_drops = 0, output_drops = 0, usb_frames_lost = 0;
};

// One look at the stream: the state, the rates since the last look and the totals since the start.
struct StreamReport
{
  State state = State::STARTING;
  bool from_ros = false;                     // input:=ros: a quiet topic is a warning, not an error
  // the last error; the serial (or the frame); what a start waits for: the topics a ROS input has
  // not got yet, the depth model that is being prepared ("": nothing to say)
  std::string error, hardware_id, waiting_for;
  double camera_hz = 0, published_hz = 0, depth_hz = 0;
  double silent_s = 0;                       // since the last frame
  // blind_range_m is on: the texture of the last picture whose cloud was made (-1: none yet), and
  // whether it was blind (a covered lens)
  double texture = -1;
  bool blind = false;
  // blind_range_m is on: the age of the last cloud by its stamp (-1: off), and whether it is more
  // than stall_timeout_s
  double cloud_age_s = -1;
  bool late = false;
  Totals totals;
  int64_t reconnects = 0;
  // frames lost on the way out (a message that could not be built or sent), and the last reason
  int64_t publish_errors = 0;
  std::string publish_error;
  // the recalibration's status as values (recalibration, recalibration_state, ...); none without a
  // pipeline
  std::vector<std::pair<std::string, std::string>> recalibration;
  // slam:=true: its state and numbers as values
  std::vector<std::pair<std::string, std::string>> slam;
  // the depth model is being downloaded or prepared: how far it is, as values (preparing.hpp)
  std::vector<std::pair<std::string, std::string>> preparing;
  // it leaves out too many pictures, or a correction of the calibration waits ("": neither)
  std::string slam_trouble;
  // a recording: recording/pause holds it; its place as values (recording, recording_frame, ...)
  bool paused = false;
  std::vector<std::pair<std::string, std::string>> recording;
  // where the calibration comes from: "camera", "file <path>" ("": a pair from ROS), and what that
  // means for the recalibration
  std::string calibration, calibration_note;
};

// ERROR: the camera is lost, or has failed, or was silent for more than two seconds, or its picture
// is blind or its last cloud too old, blind_range_m (WARN for a ROS input that is quiet: it may
// come back by itself); WARN when SLAM leaves out too many frames or a correction of the
// calibration waits, or when a frame could not be published (since the start); the values say
// why. `name` is the node's place in the graph (its namespace names the camera).
diagnostic_msgs::msg::DiagnosticStatus diagnostic_status(
  const std::string & name,
  const StreamReport & report);

// A number as text, in a printf format of one double.
std::string number(const char * format, double value);

}  // namespace depz_ros2
