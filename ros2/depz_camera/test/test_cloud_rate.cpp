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

// cloud_max_rate_hz: the node on the tiny recording sends frames at a rate of its own (about 18 a
// second with the classical matcher) and points at no more than the limit. With the limit at 3 Hz
// the points' stamps (the time the node published them) must come 3 a second.
//
// Why 3 Hz +- 10 %: the limiter lets a frame go when it is within a tenth of a period of the
// time the next cloud is due, and the due time advances by exactly one period per cloud
// (frame_publisher.cpp, cloud_due), so n clouds span n periods give or take a tenth of a period
// and a frame interval: with the period 333 ms and the frame interval 55 ms that is 88 ms in
// 5000 ms, 2 % of the rate. A tenth leaves room for a busy computer; no limit at all gives 18 Hz.
// The count starts at the second cloud: the limiter has nothing due at the start, so the first
// two clouds of a run come one frame apart (cloud_due sets the next due time to "now", not to
// "now + a period", after a cloud that came much later than due), which the first interval shows.
// The frames are counted as well: they must come at more than twice the limit, or the limit is
// not what holds the points back (a node whose frames came at 3 Hz would pass with no limit).
#include <gtest/gtest.h>

#include <chrono>
#include <cstdio>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <thread>
#include <vector>

#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/msg/image.hpp>
#include <sensor_msgs/msg/point_cloud2.hpp>

#include "camera_node.hpp"
#include "probe.hpp"

namespace
{

using sensor_msgs::msg::Image;
using sensor_msgs::msg::PointCloud2;

constexpr double kLimitHz = 3.0;
constexpr size_t kClouds = 17;  // the first is the start's; 15 periods: 5 s

double seconds(const builtin_interfaces::msg::Time & t) {return t.sec + 1e-9 * t.nanosec;}

// How many messages per second the stamps of these say, first to last.
double rate_hz(const std::vector<double> & stamps)
{
  return static_cast<double>(stamps.size() - 1) / (stamps.back() - stamps.front());
}

TEST(CloudRate, points_come_at_cloud_max_rate_hz_while_frames_come_faster) {
  if (!std::filesystem::is_regular_file(depz_test::recording())) {
    GTEST_SKIP() << "no stereo recording: set DEPZ_TEST_RECORDING";
  }
  depz_test::init_ros("75");
  std::vector<double> clouds, frames;
  {
    // before the node: the node builds the cloud only for those who listen
    auto probe = std::make_shared<depz_test::Probe>();
    probe->listen<PointCloud2>(
      depz_test::kNamespace + "/points", rclcpp::QoS(100),
      [&clouds](const PointCloud2 & m) {clouds.push_back(seconds(m.header.stamp));});
    probe->listen<Image>(
      depz_test::kNamespace + "/left/image_rect", rclcpp::QoS(100),
      [&frames](const Image & m) {frames.push_back(seconds(m.header.stamp));});
    auto node = std::make_shared<depz_ros2::CameraNode>(
      depz_test::recording_node_options({"-p", "cloud_max_rate_hz:=3.0"}));
    rclcpp::executors::SingleThreadedExecutor executor;
    executor.add_node(node);
    executor.add_node(probe);
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    while (clouds.size() < kClouds && std::chrono::steady_clock::now() < until) {
      executor.spin_some();
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    executor.remove_node(node);
  }
  rclcpp::shutdown();
  ASSERT_GE(clouds.size(), kClouds);
  clouds.erase(clouds.begin());
  // the frames of the same span
  std::vector<double> span;
  for (const double stamp : frames) {
    if (stamp >= clouds.front() && stamp <= clouds.back()) {span.push_back(stamp);}
  }
  ASSERT_GT(span.size(), 2u);
  std::printf("points %.2f Hz, frames %.1f Hz\n", rate_hz(clouds), rate_hz(span));
  EXPECT_NEAR(rate_hz(clouds), kLimitHz, 0.1 * kLimitHz);
  EXPECT_GT(rate_hz(span), 2 * kLimitHz) << "the frames are no faster than the limit";
}

}  // namespace
