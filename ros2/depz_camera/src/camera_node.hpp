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

// One DEPZ camera as a ROS 2 node (and a component): what the SDK gives, published.
#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <depz/depz.hpp>
#include <diagnostic_msgs/msg/diagnostic_array.hpp>
#include <rclcpp/rclcpp.hpp>

#include "calibration_file.hpp"
#include "depth_model.hpp"
#include "exposure_parameters.hpp"
#include "frame_publisher.hpp"
#include "messages.hpp"
#include "node_config.hpp"
#include "recording_services.hpp"
#include "slam.hpp"
#include "stream_report.hpp"
#include "supervisor.hpp"

namespace depz_ros2
{

class CameraNode : public rclcpp::Node
{
public:
  explicit CameraNode(const rclcpp::NodeOptions & options = rclcpp::NodeOptions());
  // on_exit(code) is what a program that runs the node alone does when the node is done: 1 for a
  // failure it cannot mend (with exit_on_failure), 0 for the end of a recording. A container gives
  // none: its other nodes go on.
  CameraNode(const rclcpp::NodeOptions & options, std::function<void(int)> on_exit);
  ~CameraNode() override;

private:
  depz::Source choose_source(const std::string & serial);
  std::shared_ptr<Connection> start_connection(depz::Source source);
  std::shared_ptr<Connection> connect(const std::string & serial);
  void follow_streams();
  void diagnose();
  void publish_status(const StreamReport & report);
  void say_blind();
  void use_calibration_file(depz::Pipeline & pipeline);
  void check_calibration_serial(const std::string & serial);

  // the SDK's log lines (the context's handler) go here: before the context
  rclcpp::Logger sdk_log_;
  const NodeConfig config_;
  depz::Context ctx_;
  DepthModel depth_model_;
  // the depth stage, or none; every connection's pipeline has it
  std::vector<const depz::StageHandle *> stages_;
  // input:=ros: the pair from ROS; the pipeline starts with its first
  std::shared_ptr<RosInput> input_;
  ExposureParameters exposure_;  // every connection's camera gets them
  std::unique_ptr<FramePublisher> publisher_;
  // calibration:= , read when the node starts (a file it cannot use stops it there)
  std::optional<CalibrationFile> calibration_file_;
  std::atomic<bool> said_unchecked_{false};
  rclcpp::TimerBase::SharedPtr timer_;
  rclcpp::Publisher<diagnostic_msgs::msg::DiagnosticArray>::SharedPtr diag_;
  rclcpp::TimerBase::SharedPtr diag_timer_;
  // blind_range_m: blind/points ten times a second
  rclcpp::TimerBase::SharedPtr blind_timer_;
  // its thread is stopped (in the destructor) before the parts it uses
  Supervisor supervisor_;
  // slam:=true, else none. It and the next ask the supervisor for the connection: last
  std::unique_ptr<Slam> slam_;
  std::unique_ptr<RecordingServices> recording_services_;  // recording:=, else none
};

}  // namespace depz_ros2
