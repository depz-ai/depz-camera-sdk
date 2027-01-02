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

// The services of a recording (README, Without a camera: a recording), in the types of
// `ros2 bag play`, relative to the node's namespace:
//
//   recording/pause, recording/resume (rosbag2_interfaces/Pause, Resume)
//   recording/seek (rosbag2_interfaces/Seek)
//       to a time from the recording's beginning; with SLAM a new walk begins there
#pragma once

#include <cstdint>
#include <functional>
#include <memory>

#include <rclcpp/rclcpp.hpp>
#include <rosbag2_interfaces/srv/pause.hpp>
#include <rosbag2_interfaces/srv/resume.hpp>
#include <rosbag2_interfaces/srv/seek.hpp>

#include "stream_report.hpp"
#include "supervisor.hpp"

namespace depz_ros2
{

class RecordingServices
{
public:
  // jump(connection, to_us) seeks there and does what else a jump needs.
  using Jump = std::function<void (const std::shared_ptr<Connection> &, int64_t to_us)>;

  // connection() is the node's current one (none once the recording has ended).
  RecordingServices(
    rclcpp::Node & node, std::function<std::shared_ptr<Connection>()> connection, Jump jump);

  // its part of /diagnostics: paused and recording
  void report(StreamReport & out) const;

private:
  using Pause = rosbag2_interfaces::srv::Pause;
  using Resume = rosbag2_interfaces::srv::Resume;
  using Seek = rosbag2_interfaces::srv::Seek;

  void ask(const char * what, const std::function<void(Connection &)> & of);
  bool seek(const builtin_interfaces::msg::Time & to);

  const rclcpp::Logger log_;
  const std::function<std::shared_ptr<Connection>()> connection_;
  const Jump jump_;
  rclcpp::Service<Pause>::SharedPtr pause_service_;
  rclcpp::Service<Resume>::SharedPtr resume_service_;
  rclcpp::Service<Seek>::SharedPtr seek_service_;
};

}  // namespace depz_ros2
