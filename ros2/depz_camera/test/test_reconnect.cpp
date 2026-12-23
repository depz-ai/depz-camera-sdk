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

// A camera that goes and comes back, with no camera: the SDK's stand-in camera (a test switch of
// the SDK: DEPZ_TEST_STAND_IN_CAMERA names a JSON file) plays the tiny recording as a camera that
// "unplugs" after a number of frames, as an unplugged one does (capture_stopped), and is found
// again by the next listing, as a replugged one is. /diagnostics says what the node went through
// (supervisor.hpp has the states):
//   the camera comes back   STREAMING, LOST, STREAMING with reconnects >= 1; the node does not exit
//   the camera does not     STREAMING, LOST, FAILED, and the exit code 1 once reconnect_timeout_s
//                           has passed (as the lifecycle test's camera that never came)
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <diagnostic_msgs/msg/diagnostic_array.hpp>
#include <rclcpp/rclcpp.hpp>

#include "camera_node.hpp"
#include "probe.hpp"

namespace
{

using diagnostic_msgs::msg::DiagnosticArray;
using Clock = std::chrono::steady_clock;

class Reconnect : public testing::Test
{
protected:
  static void SetUpTestSuite()
  {
    setenv("DEPZ_TEST_NO_DEVICES", "1", 1);  // a plugged-in camera changes nothing
    if (std::filesystem::is_regular_file(depz_test::recording())) {depz_test::init_ros("76");}
  }
  static void TearDownTestSuite()
  {
    if (rclcpp::ok()) {rclcpp::shutdown();}
  }

  void SetUp() override
  {
    if (!rclcpp::ok()) {GTEST_SKIP() << "no stereo recording: set DEPZ_TEST_RECORDING";}
    executor_ = std::make_unique<rclcpp::executors::SingleThreadedExecutor>();
    folder_ = std::filesystem::temp_directory_path() /
      ("depz_reconnect_" + std::to_string(getpid()));
    std::filesystem::create_directories(folder_);
    stand_in_ = folder_ / "stand_in.json";
    // the camera stops after 30 frames of each stream (a second); a new stream starts again
    std::ofstream(stand_in_) << "{\"recording\": \"" << depz_test::recording().string() <<
      "\", \"failures\": {\"unplug_after_frames\": 30}}\n";
    setenv("DEPZ_TEST_STAND_IN_CAMERA", stand_in_.c_str(), 1);
  }

  void TearDown() override
  {
    unsetenv("DEPZ_TEST_STAND_IN_CAMERA");
    std::error_code ignored;
    std::filesystem::remove_all(folder_, ignored);
  }

  // The node on the stand-in camera: it looks for a camera lost every reconnect_period_s, and
  // gives up after reconnect_timeout_s (0: never). Its /diagnostics are kept as they come.
  void run_node(double reconnect_period_s, double reconnect_timeout_s)
  {
    probe_ = std::make_shared<depz_test::Probe>();
    probe_->listen<DiagnosticArray>(
      "/diagnostics", rclcpp::QoS(100), [this](const DiagnosticArray & array) {
        for (const auto & status : array.status) {
          if (status.name != depz_test::kNamespace + "/camera: stream") {continue;}
          for (const auto & pair : status.values) {
            if (pair.key == "state") {states_.push_back(pair.value);}
            if (pair.key == "reconnects") {reconnects_ = std::stoi(pair.value);}
            if (pair.key == "last_error") {last_error_ = pair.value;}
          }
        }
      });
    node_ = std::make_shared<depz_ros2::CameraNode>(
      depz_test::node_options(
        depz_test::kNamespace,
        {rclcpp::Parameter("reconnect_period_s", reconnect_period_s),
          rclcpp::Parameter("reconnect_timeout_s", reconnect_timeout_s)}),
      [this](int code) {exit_code_ = code;});
    executor_->add_node(node_);
    executor_->add_node(probe_);
  }

  // Spins until done() or the seconds pass; whether done() came true.
  template<class Done>
  bool spin_until(double seconds, Done done)
  {
    const Clock::time_point until = Clock::now() + std::chrono::duration_cast<Clock::duration>(
      std::chrono::duration<double>(seconds));
    while (!done()) {
      if (Clock::now() > until) {return false;}
      executor_->spin_some();
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return true;
  }

  // The state the node says it is in now, after the last one it said.
  bool said(const std::string & state, size_t & from) const
  {
    for (; from < states_.size(); from++) {
      if (states_[from] == state) {return true;}
    }
    return false;
  }

  std::filesystem::path folder_, stand_in_;
  std::shared_ptr<depz_test::Probe> probe_;
  std::shared_ptr<depz_ros2::CameraNode> node_;
  // made in SetUp: an executor needs ROS initialized, which a run without a recording is not
  std::unique_ptr<rclcpp::executors::SingleThreadedExecutor> executor_;
  std::vector<std::string> states_;  // what the node said, one per second
  int reconnects_ = 0;
  std::string last_error_;
  std::atomic<int> exit_code_{-1};
};

TEST_F(Reconnect, a_camera_that_goes_and_comes_back_is_lost_then_streaming_again) {
  run_node(1.5, 0.0);
  size_t at = 0;
  // the loss lasts a reconnect_period_s: /diagnostics, once a second, cannot miss it
  ASSERT_TRUE(spin_until(20, [&] {return said("STREAMING", at);})) << "the camera never streamed";
  ASSERT_TRUE(spin_until(20, [&] {return said("LOST", at);})) << "the camera's loss was not said";
  EXPECT_NE(last_error_.find("stopped"), std::string::npos) << last_error_;
  ASSERT_TRUE(
    spin_until(
      30,
      [&] {return said("STREAMING", at);})) << "the camera did not come back";
  EXPECT_GE(reconnects_, 1);
  EXPECT_EQ(exit_code_, -1) << "a camera that came back ends the node";
  executor_->remove_node(node_);
}

TEST_F(Reconnect, a_camera_that_does_not_come_back_fails_the_node_with_exit_1) {
  run_node(0.3, 2.0);
  size_t at = 0;
  ASSERT_TRUE(spin_until(20, [&] {return said("STREAMING", at);})) << "the camera never streamed";
  // unplugged for good: the stand-in's file is the camera's presence, and its stream stops after 30
  // frames
  std::filesystem::remove(stand_in_);
  ASSERT_TRUE(spin_until(20, [&] {return exit_code_ >= 0;})) << "the node never gave up";
  EXPECT_EQ(exit_code_, 1);
  // /diagnostics follow within a second
  ASSERT_TRUE(spin_until(5, [&] {return said("LOST", at);})) << "the camera's loss was not said";
  ASSERT_TRUE(spin_until(5, [&] {return said("FAILED", at);})) << "the failure was not said";
  EXPECT_NE(last_error_.find("did not come back"), std::string::npos) << last_error_;
  executor_->remove_node(node_);
}

}  // namespace
