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

// frame_rate (capture_mode.hpp, README, Frame rate): the mode a rate is on each kind of camera, and
// what a rate the camera has not does.
#include <gtest/gtest.h>
#include <unistd.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <diagnostic_msgs/msg/diagnostic_array.hpp>
#include <rclcpp/rclcpp.hpp>

#include "camera_node.hpp"
#include "capture_mode.hpp"
#include "node_config.hpp"
#include "probe.hpp"

namespace
{

using diagnostic_msgs::msg::DiagnosticArray;
using Clock = std::chrono::steady_clock;

std::string slug_at(const std::vector<depz::CaptureMode> & modes, double rate)
{
  return depz_ros2::mode_at_rate(modes, rate).slug;
}

// A Varius with the firmware that has the fast modes; the SDK lists the others without a camera.
std::vector<depz::CaptureMode> fast_varius()
{
  std::vector<depz::CaptureMode> modes = depz::camera_family_modes("varius");
  const std::vector<const char *> fast = {
    "1280x720@60/MJPG/stereo", "640x360@90/MJPG/stereo", "640x360@60/MJPG/stereo"};
  for (const char * slug : fast) {
    depz::CaptureMode m = modes.front();
    std::snprintf(m.slug, sizeof m.slug, "%s", slug);
    m.eye_width = std::atoi(slug);
    m.fps = std::atof(std::string(slug).substr(std::string(slug).find('@') + 1).c_str());
    std::snprintf(m.fourcc, sizeof m.fourcc, "MJPG");
    m.stereo = 1;
    m.is_default = 0;
    modes.push_back(m);
  }
  return modes;
}

TEST(FrameRate, the_mode_of_a_rate) {
  const auto varius = fast_varius();
  EXPECT_EQ(slug_at(varius, 30), "640x360@30/MJPG/stereo") << "the default mode's size";
  EXPECT_EQ(slug_at(varius, 7.5), "640x360@7.5/MJPG/stereo");
  EXPECT_EQ(slug_at(varius, 60), "1280x720@60/MJPG/stereo") << "the largest at a fast rate";
  EXPECT_EQ(slug_at(varius, 90), "640x360@90/MJPG/stereo");
  EXPECT_EQ(slug_at(depz::camera_family_modes("clarity"), 30), "1280x720@30/MJPG/stereo");
}

TEST(FrameRate, a_rate_the_camera_has_not_is_refused_with_those_it_has) {
  try {
    slug_at(depz::camera_family_modes("clarity"), 60);
    FAIL() << "a Clarity has no 60";
  } catch (const std::runtime_error & e) {
    const std::string why = e.what();
    EXPECT_NE(why.find("no 60 frames"), std::string::npos) << why;
    EXPECT_NE(why.find("30, 25, 20, 15, 10, 7.5, 5"), std::string::npos) << why;
  }
}

class FrameRateNode : public testing::Test
{
protected:
  static void SetUpTestSuite()
  {
    setenv("DEPZ_TEST_NO_DEVICES", "1", 1);  // a plugged-in camera changes nothing
    depz_test::init_ros("86");
  }
  static void TearDownTestSuite() {rclcpp::shutdown();}

  // The state of /diagnostics once it is one of STREAMING and FAILED, and its error.
  static std::pair<std::string, std::string> state_at(double rate)
  {
    const auto node = std::make_shared<depz_ros2::CameraNode>(
      depz_test::node_options(depz_test::kNamespace, {rclcpp::Parameter("frame_rate", rate)}));
    const auto probe = std::make_shared<depz_test::Probe>();
    std::string state, error;
    probe->listen<DiagnosticArray>(
      "/diagnostics", rclcpp::QoS(10), [&](const DiagnosticArray & m) {
        for (const auto & pair : m.status.at(0).values) {
          if (pair.key == "state") {state = pair.value;}
        }
        error = m.status.at(0).message;
      });
    rclcpp::executors::SingleThreadedExecutor executor;
    executor.add_node(node);
    executor.add_node(probe);
    const Clock::time_point until = Clock::now() + std::chrono::seconds(30);
    while (state != "STREAMING" && state != "FAILED" && Clock::now() < until) {
      executor.spin_some();
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    executor.remove_node(node);
    return {state, error};
  }
};

TEST_F(FrameRateNode, a_camera_runs_at_it_or_the_node_stops) {
  if (!std::filesystem::is_regular_file(depz_test::recording())) {
    GTEST_SKIP() << "no stereo recording: set DEPZ_TEST_RECORDING";
  }
  const std::filesystem::path file = std::filesystem::temp_directory_path() /
    ("depz_frame_rate_" + std::to_string(getpid()) + ".json");
  std::ofstream(file) << "{\"recording\": \"" << depz_test::recording().string() << "\"}\n";
  setenv("DEPZ_TEST_STAND_IN_CAMERA", file.c_str(), 1);
  EXPECT_EQ(state_at(15).first, "STREAMING");
  const auto [state, why] = state_at(77);
  EXPECT_EQ(state, "FAILED");
  EXPECT_NE(why.find("no 77 frames a second"), std::string::npos) << why;
  unsetenv("DEPZ_TEST_STAND_IN_CAMERA");
  std::filesystem::remove(file);
}

TEST_F(FrameRateNode, what_has_a_rate_of_its_own_takes_none) {
  const auto read = [](std::vector<rclcpp::Parameter> parameters) {
      rclcpp::Node node("rate", rclcpp::NodeOptions().parameter_overrides(parameters));
      return depz_ros2::read_config(node).frame_rate;
    };
  EXPECT_EQ(read({}), 0);
  EXPECT_EQ(read({{"frame_rate", 60}}), 60);
  EXPECT_THROW(read({{"frame_rate", -1.0}}), std::runtime_error);
  EXPECT_THROW(read({{"frame_rate", 60}, {"recording", "clip.mkv"}}), std::runtime_error);
  EXPECT_THROW(read({{"frame_rate", 60}, {"input", "ros"}}), std::runtime_error);
}

}  // namespace
