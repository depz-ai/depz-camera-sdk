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

// SLAM (README, Path and map): where the camera is and the map of the place, by the SDK's SLAM
// library on the node's own source, beside its pipeline. Off by default (slam:=true). The library
// is not a part of the driver: it is loaded when it is asked for, and a node without it is the same
// node (slam_library.hpp). Topics and services, relative to the node's namespace:
//
//   slam/odom       the camera's (robot's) place in the odom frame, which never jumps
//   slam/pose       its place in the map frame, which jumps when a place is recognised
//   slam/path       the way so far, in the map frame, corrected
//   slam/points     the map's points
//   slam/save_map, slam/load_map (std_srvs/Trigger)
//       the map into, and from, the file of the parameter slam_map_file
//   slam/clear_map (std_srvs/Trigger)
//       an empty map and a new walk in it; the file stays as it is
//   slam/recalibrate (std_srvs/Trigger)
//       the calibration corrected, which a walk holds, and a new walk in the same map
//   /tf             map -> odom -> base (REP 105)
#pragma once

#include <cstdint>
#include <functional>
#include <memory>

#include <depz/depz.hpp>
#include <rclcpp/rclcpp.hpp>

#include "node_config.hpp"
#include "stream_report.hpp"
#include "supervisor.hpp"

namespace depz_ros2
{

class Slam
{
public:
  virtual ~Slam() = default;
  // A frame went out with this stamp: how the poses' times become stamps.
  virtual void frame_out(const depz::Frame & frame, const rclcpp::Time & stamp) = 0;
  // A recording jumps, and a new walk begins there, in the saved map this one goes on in or in an
  // empty one. Throws when it cannot.
  virtual void jump(const std::shared_ptr<Connection> & connection, int64_t to_us) = 0;
  // its part of /diagnostics: slam and slam_trouble
  virtual void report(StreamReport & out) const = 0;
};

// Starts it. connection() is the node's current one (none while the camera is away). Throws
// std::runtime_error, in words, where there is no SLAM library to load or its map cannot be read.
std::unique_ptr<Slam> start_slam(
  rclcpp::Node & node, const NodeConfig & config,
  std::function<std::shared_ptr<Connection>()> connection);

}  // namespace depz_ros2
