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

// The camera's exposure, gain, white balance and mains frequency as parameters of the node, the
// only ones that change while it runs (README, Exposure).
//
// What a person set (at the start or later) is written to the camera, again after it was unplugged;
// what nobody set stays as the camera has it. Afterwards the parameters read what is in force: a
// limit as the camera's own step, a setting the camera has not as its default.
#pragma once

#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <depz/depz.hpp>
#include <rclcpp/rclcpp.hpp>

namespace depz_ros2
{

class ExposureParameters
{
public:
  // Declares the parameters. Throws std::runtime_error for values that contradict each other.
  // camera: false for a recording and for a pair from ROS, which have nothing to set.
  // moves: the camera is carried or driven (slam:=true): what nobody gave of the automatic is the
  // SDK's set for motion, EXPOSURE_LOW_BLUR.
  ExposureParameters(rclcpp::Node & node, bool camera, bool moves = false);

  // A camera has been opened: it gets what was set, and the parameters read what it has. A setting
  // it refuses is a warning, never a failure.
  void attach(const std::shared_ptr<depz::Source> & source);

private:
  // The settings in the units of the SDK's camera controls, by parameter.
  using Settings = std::map<std::string, double>;
  using Written = std::vector<std::pair<std::string, double>>;  // controls, as they were written
  using Result = rcl_interfaces::msg::SetParametersResult;

  Result set(const std::vector<rclcpp::Parameter> & parameters);
  void write(depz::Source & camera, const Settings & settings, Written & before) const;
  void hold(depz::Source & camera);
  void read_back();

  rclcpp::Node & node_;
  const bool camera_;
  std::mutex mutex_;                    // the members down to held_, and the writes to the camera
  std::weak_ptr<depz::Source> source_;  // none while the camera is away
  Settings asked_;                      // what a person set, as they set it
  bool automatic_ = true;               // the automatic exposure is on, as last known
  // exposure_lock: the exposure and gain controls it holds, for a camera that comes back
  std::optional<std::pair<double, double>> held_;
  bool said_no_limits_ = false;
  std::mutex read_mutex_;               // one read_back at a time
  std::atomic<std::thread::id> reader_{};  // the thread whose set_parameters are read_back's own
  rclcpp::TimerBase::SharedPtr read_soon_;  // read_back, once a parameter call is over
  rclcpp::node_interfaces::OnSetParametersCallbackHandle::SharedPtr on_set_;
};

}  // namespace depz_ros2
