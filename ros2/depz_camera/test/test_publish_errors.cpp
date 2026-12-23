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

// A frame that cannot be published loses that frame alone (supervisor.hpp): the stream goes on, the
// count and the reason are in /diagnostics (WARN). StreamError, what the stream cannot go on with,
// still fails the node. The supervisor on the tiny recording, with a publish that throws.
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <depz/depz.hpp>
#include <rclcpp/rclcpp.hpp>

#include "probe.hpp"
#include "stream_report.hpp"
#include "supervisor.hpp"

namespace
{

using depz_ros2::State;
using depz_ros2::Supervisor;
using Clock = std::chrono::steady_clock;

class PublishErrors : public testing::Test
{
protected:
  static void SetUpTestSuite()
  {
    depz_test::sdk_writes_nothing();
    if (std::filesystem::is_regular_file(depz_test::recording())) {depz_test::init_ros("80");}
  }
  static void TearDownTestSuite() {rclcpp::shutdown();}

  void SetUp() override
  {
    if (!std::filesystem::is_regular_file(depz_test::recording())) {
      GTEST_SKIP() << "no stereo recording: set DEPZ_TEST_RECORDING";
    }
    config_.recording = depz_test::recording().string();
  }

  // A connection on the recording, looping, rectified only.
  Supervisor::Hooks hooks(std::function<void(const depz::Frame &)> publish)
  {
    return {[this](const std::string &) {
        depz::ReplayOptions replay = depz::replay_options();
        replay.loop = DEPZ_SWITCH_ON;
        depz::Source source = depz::mkv_source(ctx_, config_.recording, &replay);
        depz::PipelineConfig config = depz::pipeline_config();
        config.streams = DEPZ_STREAM_RECTIFIED;
        depz::Pipeline pipeline = depz::Pipeline::create(source, {}, &config);
        pipeline.start();
        return std::make_shared<depz_ros2::Connection>(
          depz_ros2::Connection{std::move(source), std::move(pipeline), "", false, false});
      }, std::move(publish), [this](int code) {exit_code_ = code;}};
  }

  template<class Done>
  static void wait(double seconds, Done done)
  {
    const Clock::time_point until = Clock::now() +
      std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(seconds));
    while (!done() && Clock::now() < until) {
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
  }

  depz::Context ctx_ = depz::Context::create();
  depz_ros2::NodeConfig config_;
  std::atomic<int> exit_code_{-1};
};

TEST_F(PublishErrors, a_frame_that_fails_is_counted_and_the_stream_goes_on) {
  std::atomic<int> frames{0}, published{0};
  Supervisor supervisor(
    rclcpp::get_logger("publish_errors"), config_,
    hooks(
      [&](const depz::Frame &) {
        if (++frames == 2) {throw std::runtime_error("the message could not be sent");}
        published++;
      }));
  supervisor.start();
  wait(30, [&] {return published >= 5;});
  const depz_ros2::StreamReport report = supervisor.report();
  supervisor.stop();
  supervisor.join();
  EXPECT_GE(published, 5) << "the stream stopped after the failed frame";
  EXPECT_EQ(exit_code_, -1);
  EXPECT_EQ(report.state, State::STREAMING);
  EXPECT_EQ(report.publish_errors, 1);
  EXPECT_EQ(report.publish_error, "the message could not be sent");
  const auto status = depz_ros2::diagnostic_status("/depz/camera: stream", report);
  EXPECT_EQ(status.level, diagnostic_msgs::msg::DiagnosticStatus::WARN);
  EXPECT_NE(status.message.find("1 frame(s) not published"), std::string::npos) << status.message;
  bool counted = false;
  for (const auto & pair : status.values) {
    counted = counted || (pair.key == "publish_errors" && pair.value == "1");
  }
  EXPECT_TRUE(counted);
}

TEST_F(PublishErrors, a_stream_error_still_fails_the_node) {
  Supervisor supervisor(
    rclcpp::get_logger("publish_errors"), config_,
    hooks([](const depz::Frame &) {throw depz_ros2::StreamError("nothing to rectify with");}));
  supervisor.start();
  wait(30, [&] {return exit_code_ >= 0;});
  supervisor.stop();
  supervisor.join();
  EXPECT_EQ(exit_code_, 1);
  EXPECT_EQ(supervisor.state(), State::FAILED);
}

}  // namespace
