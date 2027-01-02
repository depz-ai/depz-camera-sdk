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

// recalibration:= : its values are checked when the node starts, and /diagnostics gives the
// recalibration's mode and state (a recording plays with it off, as the SDK's rule says). On the
// tiny recording.
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <diagnostic_msgs/msg/diagnostic_array.hpp>
#include <rclcpp/rclcpp.hpp>

#include "camera_node.hpp"
#include "node_config.hpp"
#include "probe.hpp"

namespace
{

using depz_test::kNamespace;
using diagnostic_msgs::msg::DiagnosticArray;
using Clock = std::chrono::steady_clock;

class Recalibration : public testing::Test
{
protected:
  static void SetUpTestSuite()
  {
    depz_test::sdk_writes_nothing();
    if (std::filesystem::is_regular_file(depz_test::recording())) {depz_test::init_ros("81");}
  }
  static void TearDownTestSuite() {rclcpp::shutdown();}

  void SetUp() override
  {
    if (!std::filesystem::is_regular_file(depz_test::recording())) {
      GTEST_SKIP() << "no stereo recording: set DEPZ_TEST_RECORDING";
    }
  }

  static rclcpp::NodeOptions options(const std::string & value)
  {
    return depz_test::node_options(
      kNamespace, {rclcpp::Parameter("recording", depz_test::recording().string()),
        rclcpp::Parameter("recalibration", value)});
  }

  // The node's /diagnostics values once they carry recalibration_state (60 s at most).
  static std::map<std::string, std::string> diagnostics(const std::string & value)
  {
    std::atomic<int> exit_code{-1};
    const auto camera = std::make_shared<depz_ros2::CameraNode>(
      options(value), [&exit_code](int code) {exit_code = code;});
    const auto probe = std::make_shared<depz_test::Probe>();
    probe->listen<DiagnosticArray>("/diagnostics");
    rclcpp::executors::SingleThreadedExecutor executor;
    executor.add_node(camera);
    executor.add_node(probe);
    std::map<std::string, std::string> values;
    const Clock::time_point until = Clock::now() + std::chrono::seconds(60);
    while (Clock::now() < until && exit_code < 0 && !values.count("recalibration_state")) {
      executor.spin_some();
      if (const auto d = probe->latest<DiagnosticArray>("/diagnostics")) {
        for (const auto & s : d->status) {
          for (const auto & kv : s.values) {values[kv.key] = kv.value;}
        }
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    EXPECT_EQ(exit_code, -1) << "the node gave up";
    return values;
  }
};

TEST_F(Recalibration, diagnostics_give_its_mode_and_state) {
  for (const char * value : {"memory", "store", "off"}) {
    const auto v = diagnostics(value);
    ASSERT_TRUE(v.count("recalibration_state")) << value << ": no recalibration in /diagnostics";
    // a recording: off whatever is asked
    EXPECT_EQ(v.at("recalibration"), "off") << value;
    EXPECT_EQ(v.at("recalibration_stored"), "no") << value;
    EXPECT_FALSE(v.at("recalibration_state").empty());
  }
}

// What a camera's pipeline is made with: only store writes into the camera or on the website.
TEST(RecalibrationOf, a_camera_is_corrected_and_stored_as_the_parameters_say) {
  struct Case
  {
    std::string recalibration;
    bool web_copy;
    int mode, persist, web;
  };
  for (const Case & c : std::vector<Case>{
      {"off", true, DEPZ_RECAL_OFF, DEPZ_SWITCH_OFF, DEPZ_SWITCH_OFF},
      {"memory", true, DEPZ_RECAL_CONTINUOUS, DEPZ_SWITCH_OFF, DEPZ_SWITCH_OFF},
      {"store", true, DEPZ_RECAL_CONTINUOUS, DEPZ_SWITCH_ON, DEPZ_SWITCH_ON},
      {"store", false, DEPZ_RECAL_CONTINUOUS, DEPZ_SWITCH_ON, DEPZ_SWITCH_OFF}})
  {
    depz_ros2::NodeConfig config;
    config.recalibration = c.recalibration;
    config.recalibration_web_copy = c.web_copy;
    const auto r = depz_ros2::recalibration_of(config);
    EXPECT_EQ(static_cast<int>(r.mode), c.mode) << c.recalibration;
    EXPECT_EQ(static_cast<int>(r.persist), c.persist) << c.recalibration;
    EXPECT_EQ(static_cast<int>(r.web_copy), c.web) << c.recalibration;
    // in a walk of SLAM it is measured and waits for slam/recalibrate
    config.slam.on = true;
    const auto held = depz_ros2::recalibration_of(config);
    EXPECT_EQ(
      static_cast<int>(held.mode), c.mode == DEPZ_RECAL_OFF ? DEPZ_RECAL_OFF : DEPZ_RECAL_MANUAL);
    EXPECT_EQ(static_cast<int>(held.persist), c.persist) << c.recalibration;
    config.slam.on = false;
    config.recording = "a.mkv";
    EXPECT_EQ(static_cast<int>(depz_ros2::recalibration_of(config).mode), DEPZ_RECAL_OFF);
    config.recording.clear();
    config.from_ros = true;
    EXPECT_EQ(static_cast<int>(depz_ros2::recalibration_of(config).mode), DEPZ_RECAL_OFF);
  }
  EXPECT_EQ(depz_ros2::NodeConfig().recalibration, "memory");
}

TEST_F(Recalibration, another_value_is_refused_when_the_node_starts) {
  for (const char * value : {"sometimes", "default", "continuous", ""}) {
    EXPECT_THROW(
      std::make_shared<depz_ros2::CameraNode>(options(value)),
      std::runtime_error) << value;
  }
}

// As a user types it: -p recalibration:=off is a YAML boolean, not text.
depz_ros2::NodeConfig typed(const std::string & parameter)
{
  const auto node = std::make_shared<rclcpp::Node>(
    "typed", rclcpp::NodeOptions().arguments({"--ros-args", "-p", parameter}));
  return depz_ros2::read_config(*node);
}

TEST_F(Recalibration, off_on_the_command_line_is_off) {
  for (const char * value : {"off", "Off", "no", "false", "'off'"}) {
    EXPECT_EQ(typed(std::string("recalibration:=") + value).recalibration, "off") << value;
  }
  EXPECT_EQ(typed("recalibration:=store").recalibration, "store");
}

TEST_F(Recalibration, a_text_parameter_ros_reads_as_no_text_is_refused_in_words) {
  for (const char * name : {"input", "serial", "recording", "calibration", "frame_prefix",
      "parent_frame", "depth_model", "depth_variant", "depth_engine", "recalibration"})
  {
    for (const std::string value : {"on", "yes", "off", "no", "12"}) {
      if (std::string(name) == "recalibration" && (value == "off" || value == "no")) {continue;}
      try {
        typed(std::string(name) + ":=" + value);
        ADD_FAILURE() << name << ":=" << value << " is taken";
      } catch (const std::runtime_error & e) {
        EXPECT_EQ(std::string(e.what()).rfind(std::string(name) + " is text, ", 0), 0u) << e.what();
      }
    }
    // quoted twice it is text: what the parameter makes of it is its own affair
    try {
      typed(std::string(name) + ":='on'");
    } catch (const std::runtime_error & e) {
      EXPECT_EQ(std::string(e.what()).find(" is text, "), std::string::npos) << e.what();
    }
  }
  EXPECT_EQ(typed("frame_prefix:='on'").frames.link, "on_link");
}

}  // namespace
