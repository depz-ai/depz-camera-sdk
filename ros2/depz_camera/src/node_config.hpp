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

// What the node's parameters say, read once and checked: they are read-only, so a node never reads
// them again (those that change while it runs: exposure_parameters.hpp).
#pragma once

#include <string>

#include <depz/depz.hpp>
#include <rclcpp/rclcpp.hpp>

#include "depth_model.hpp"
#include "messages.hpp"
#include "ros_input.hpp"

namespace depz_ros2
{

// The names of the camera's frames: <prefix>_link, <prefix>_left_optical_frame,
// <prefix>_right_optical_frame.
struct Frames
{
  std::string link, left, right;
};

// The README's Reliability parameters: how long a camera may be silent or away, and what a failure
// it cannot mend does.
struct Reliability
{
  double reconnect_period_s = 1.0;   // how often a lost camera is looked for
  double reconnect_timeout_s = 0.0;  // 0: for ever; else a camera away this long is a failure
  double stall_timeout_s = 3.0;      // a camera that sends nothing this long is lost
  // a program run alone exits with 1; a container's node only says FAILED
  bool exit_on_failure = true;
};

// slam:=true (slam.hpp). The map's file is not here: the parameter slam_map_file may change while
// the node runs.
struct SlamConfig
{
  bool on = false;
  std::string library;                  // "": the SDK's, found by its name
  std::string map_frame = "map", odom_frame = "odom";
  std::string base_frame;               // "": parent_frame, or <prefix>_link without one
  bool publish_tf = true;               // map -> odom -> base
};

struct NodeConfig
{
  bool from_ros = false;  // input:=ros, a pair from ROS; input:=camera, a camera or a recording
  RosInputOptions ros;    // input:=ros only
  std::string serial;     // "": the only camera attached
  std::string recording;  // a .mkv recording in place of a camera
  // recalibration:= off (nothing measured into a correction), memory (corrected while the node
  // runs, never stored), store (corrected and stored in the camera, with a copy on the website
  // unless recalibration_web_copy:=false)
  std::string recalibration = "memory";
  bool recalibration_web_copy = true;
  // calibration:= a file with the camera's calibration (the SDK calibration JSON); "": the camera's
  std::string calibration_file;
  bool loop = true;       // the recording again, at its end
  double frame_rate = 0.0;  // the camera's frames a second; 0: its default mode
  // false: a camera's frames are timed by their arrival, never by the camera's own clock
  bool camera_clock = true;
  Reliability reliability;
  CloudOptions cloud;
  double cloud_max_rate_hz = 0.0;  // points at most this often; 0: no limit
  // 0: off. Else a picture with less texture than blind_texture (a covered lens), a last cloud
  // older than stall_timeout_s and a lost camera are a wall in blind/points this far ahead of the
  // lens, m (README, With Nav2 Collision Monitor)
  double blind_range_m = 0.0;
  double blind_texture = 4.0;  // grey levels, picture_texture() of messages.hpp
  Frames frames;
  bool publish_tf = true;  // false: the robot's URDF owns every frame of the camera
  Mount mount;             // where <prefix>_link hangs on the robot
  DepthRequest depth;
  SlamConfig slam;

  bool replay() const {return !recording.empty();}
};

// Declares the node's parameters and reads them. Throws std::runtime_error, in words, for a value
// or a combination the node cannot run with.
NodeConfig read_config(rclcpp::Node & node);

// The recalibration of the pipeline these parameters ask for: off for a pair from ROS (no camera to
// measure and correct) and for a recording (it plays as it was recorded, the SDK's rule); a
// camera's by recalibration:=.
depz::RecalibrationConfig recalibration_of(const NodeConfig & config);

}  // namespace depz_ros2
