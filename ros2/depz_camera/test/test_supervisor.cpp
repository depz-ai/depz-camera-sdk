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

// The lifecycle of the stream (supervisor.hpp), as a program that runs the node alone sees it: the
// exit code the node asks for. No camera is opened: the SDK's test switch lists none, and the
// recording is a file.
//   a recording that does not loop     -> 0, at its end
//   a camera that never comes          -> 1, once reconnect_timeout_s has passed
//                                         (the retry's words: "no camera yet" ... FATAL)
//   a node that waits for a camera     -> is destroyed at once (the capture thread leaves its
//                                         pause)
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <thread>
#include <vector>

#include <rclcpp/rclcpp.hpp>

#include "camera_node.hpp"
#include "probe.hpp"

namespace
{

using Clock = std::chrono::steady_clock;

class Lifecycle : public testing::Test
{
protected:
  static void SetUpTestSuite()
  {
    setenv("DEPZ_TEST_NO_DEVICES", "1", 1);
    depz_test::init_ros("73");
  }
  static void TearDownTestSuite() {rclcpp::shutdown();}

  // The node with these parameters; its exit code once it asks for one (-1 until then), waiting at
  // most `seconds`.
  static int exit_code_within(
    double seconds, const std::vector<rclcpp::Parameter> & parameters,
    const std::vector<std::string> & arguments = {})
  {
    std::atomic<int> code{-1};
    rclcpp::NodeOptions options = depz_test::recording_node_options(arguments);
    options.parameter_overrides(parameters);
    const auto node = std::make_shared<depz_ros2::CameraNode>(
      options, [&code](int exit_code) {
        code = exit_code;
      });
    const Clock::time_point until = Clock::now() + std::chrono::duration_cast<Clock::duration>(
      std::chrono::duration<double>(
        seconds));
    while (code < 0 && Clock::now() < until) {
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return code;
  }
};

TEST_F(Lifecycle, a_recording_that_does_not_loop_ends_with_exit_0) {
  if (!std::filesystem::is_regular_file(depz_test::recording())) {
    GTEST_SKIP() << "no stereo recording: set DEPZ_TEST_RECORDING";
  }
  EXPECT_EQ(
    exit_code_within(
      30,
      {rclcpp::Parameter("recording", depz_test::recording().string()),
        rclcpp::Parameter("loop", false),
        rclcpp::Parameter("depth_model", "none")}),
    0);
}

TEST_F(Lifecycle, a_camera_that_never_comes_fails_with_exit_1_after_reconnect_timeout_s) {
  const Clock::time_point start = Clock::now();
  const int code = exit_code_within(
    30, {rclcpp::Parameter("recording", ""), rclcpp::Parameter("serial", "NOSUCH"),
      rclcpp::Parameter("depth_model", "none"), rclcpp::Parameter("reconnect_period_s", 0.2),
      rclcpp::Parameter("reconnect_timeout_s", 1.0)});
  const double seconds = std::chrono::duration<double>(Clock::now() - start).count();
  EXPECT_EQ(code, 1);
  EXPECT_GE(seconds, 1.0) << "it gave up before the timeout";
}

TEST_F(Lifecycle, a_node_that_waits_for_a_camera_is_destroyed_at_once) {
  const Clock::time_point start = Clock::now();
  EXPECT_EQ(
    exit_code_within(
      1.5,
      {rclcpp::Parameter("recording", ""), rclcpp::Parameter("serial", "NOSUCH"),
        rclcpp::Parameter("depth_model", "none"),
        rclcpp::Parameter("reconnect_period_s", 30.0)}),
    // still looking, with a pause of 30 s ahead of it: the destructor must not wait for it
    -1);
  EXPECT_LT(std::chrono::duration<double>(Clock::now() - start).count(), 15.0);
}

}  // namespace
