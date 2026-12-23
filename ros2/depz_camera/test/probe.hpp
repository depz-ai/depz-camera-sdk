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

// What the tests that run the node on the SDK's tiny stereo recording share: where the recording
// is, and a probe node that listens to topics. The recording has 6 frames and loops.
#pragma once

#include <cstdlib>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include <rclcpp/rclcpp.hpp>

namespace depz_test
{

inline const std::string kNamespace = "/depz";

// Where the tiny stereo recording is: the variable, else the monorepo's contracts/recording (five
// folders up from this file).
inline std::filesystem::path recording()
{
  if (const char * given = std::getenv("DEPZ_TEST_RECORDING"); given && *given) {return given;}
  std::filesystem::path root = __FILE__;
  for (int up = 0; up < 5; up++) {
    root = root.parent_path();
  }
  return root / "contracts" / "recording" / "tiny_stereo.mkv";
}

// What the node publishes of the pair, relative to its namespace.
inline const std::vector<const char *> kImageTopics =
{"left/image_rect", "left/image_rect_color", "right/image_rect", "right/image_rect_color",
  "left_raw/image_raw", "right_raw/image_raw", "depth/image_rect"};
inline const std::vector<const char *> kInfoTopics =
{"left/camera_info", "right/camera_info", "left_raw/camera_info", "right_raw/camera_info",
  "depth/camera_info"};

// The SDK is told to write nothing to a camera or to the correction store: the environment is set
// before the node reads it.
inline void sdk_writes_nothing()
{
  setenv("DEPZ_RECALIBRATION", "off", 1);
  setenv("DEPZ_CORRECTION_STORE", "off", 1);
}

// rclcpp::init on the test's own ROS domain: no other ROS graph on this machine (a simulator, a
// running node) joins it. Each test its own number, 70-82 (the sensors' package holds 87-100), so
// tests run side by side (ctest -j) stay apart too.
inline void init_ros(const char * domain)
{
  setenv("ROS_DOMAIN_ID", domain, 1);
  rclcpp::init(0, nullptr);
}

// A node in the namespace ns, with the classical matcher at the recording's size (no GPU needed);
// source is the node's own parameters (the recording, or input:=ros), extra_arguments are more ROS
// arguments ("-p", "cloud_decimation:=2", "-r", "in/left/image_raw:=/feed/left/image_raw").
inline rclcpp::NodeOptions node_options(
  const std::string & ns, std::vector<rclcpp::Parameter> source,
  const std::vector<std::string> & extra_arguments = {})
{
  sdk_writes_nothing();
  std::vector<std::string> arguments = {"--ros-args", "-r", "__ns:=" + ns};
  arguments.insert(arguments.end(), extra_arguments.begin(), extra_arguments.end());
  rclcpp::NodeOptions options;
  options.arguments(arguments);
  source.push_back(rclcpp::Parameter("depth_model", "sgbm"));
  source.push_back(rclcpp::Parameter("depth_variant", "360x640"));
  options.parameter_overrides(source);
  return options;
}

// The node on the recording, in the namespace ns (/depz).
inline rclcpp::NodeOptions recording_node_options(
  const std::vector<std::string> & extra_arguments = {}, const std::string & ns = kNamespace)
{
  return node_options(
    ns, {rclcpp::Parameter("recording", recording().string())}, extra_arguments);
}

// Subscribes to topics and keeps the latest message of each, with the type it was asked for; a tap
// sees every message.
class Probe : public rclcpp::Node
{
public:
  Probe()
  : Node("contract_probe") {}

  template<class M>
  void listen(
    const std::string & topic, const rclcpp::QoS & qos = rclcpp::QoS(10),
    std::function<void(const M &)> tap = nullptr)
  {
    types_[topic] = std::string(rosidl_generator_traits::name<M>());  // "sensor_msgs::msg::Image"
    subscriptions_.push_back(
      create_subscription<M>(
        topic, qos, [this, topic, tap](std::shared_ptr<const M> message) {
          std::lock_guard<std::mutex> lock(mutex_);
          latest_[topic] = message;
          if (tap) {tap(*message);}
        }));
  }

  template<class M>
  std::shared_ptr<const M> latest(const std::string & topic) const
  {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto found = latest_.find(topic);
    return found == latest_.end() ? nullptr : std::static_pointer_cast<const M>(found->second);
  }

  bool heard_all() const
  {
    std::lock_guard<std::mutex> lock(mutex_);
    return latest_.size() == types_.size();
  }

  const std::map<std::string, std::string> & types() const {return types_;}

private:
  mutable std::mutex mutex_;
  std::map<std::string, std::string> types_;
  std::map<std::string, std::shared_ptr<const void>> latest_;
  std::vector<rclcpp::SubscriptionBase::SharedPtr> subscriptions_;
};

}  // namespace depz_test
