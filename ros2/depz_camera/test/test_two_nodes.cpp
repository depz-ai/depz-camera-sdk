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

// Two cameras in one process, as a robot with two runs them (two nodes, each in a namespace of its
// own, here both on the tiny recording): "nothing is shared with another node but /tf_static". Both
// publish; every frame name starts with the node's own prefix (<namespace>_link,
// <namespace>_left_optical_frame, <namespace>_right_optical_frame) on every topic; /tf_static holds
// exactly the two chains, none across; and a parameter of one node (cloud_decimation:=2 on the
// first) does not reach the other.
#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <utility>

#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/msg/camera_info.hpp>
#include <sensor_msgs/msg/image.hpp>
#include <sensor_msgs/msg/point_cloud2.hpp>
#include <tf2_msgs/msg/tf_message.hpp>

#include "camera_node.hpp"
#include "probe.hpp"

namespace
{

using sensor_msgs::msg::CameraInfo;
using sensor_msgs::msg::Image;
using sensor_msgs::msg::PointCloud2;
using tf2_msgs::msg::TFMessage;

const char * const kNamespaces[] = {"/cam_a", "/cam_b"};
const char * const kPrefixes[] = {"cam_a", "cam_b"};
constexpr int kFramesEach = 5;  // frames each node must have published, both running at once

TEST(TwoNodes, each_publishes_with_the_frames_of_its_namespace_and_the_tf_has_no_cross_talk) {
  if (!std::filesystem::is_regular_file(depz_test::recording())) {
    GTEST_SKIP() << "no stereo recording: set DEPZ_TEST_RECORDING";
  }
  depz_test::init_ros("77");
  auto probe = std::make_shared<depz_test::Probe>();
  std::set<std::pair<std::string, std::string>> edges;
  std::map<std::string, int> depth_frames;
  probe->listen<TFMessage>(
    "/tf_static", rclcpp::QoS(100).transient_local(), [&edges](const TFMessage & message) {
      for (const auto & t : message.transforms) {
        edges.insert({t.header.frame_id, t.child_frame_id});
      }
    });
  for (const std::string ns : kNamespaces) {
    probe->listen<Image>(
      ns + "/depth/image_rect", rclcpp::QoS(100), [&depth_frames, ns](const Image &) {
        depth_frames[ns]++;
      });
    probe->listen<Image>(ns + "/left/image_rect");
    probe->listen<CameraInfo>(ns + "/left/camera_info");
    probe->listen<CameraInfo>(ns + "/right/camera_info");
    probe->listen<PointCloud2>(ns + "/points");
  }
  // the first node alone has a parameter of its own
  auto first = std::make_shared<depz_ros2::CameraNode>(
    depz_test::recording_node_options({"-p", "cloud_decimation:=2"}, kNamespaces[0]));
  auto second = std::make_shared<depz_ros2::CameraNode>(
    depz_test::recording_node_options({}, kNamespaces[1]));
  rclcpp::executors::SingleThreadedExecutor executor;
  executor.add_node(first);
  executor.add_node(second);
  executor.add_node(probe);
  const auto spin_for = [&](double seconds, const auto & done) {
      const auto until = std::chrono::steady_clock::now() +
        std::chrono::duration_cast<std::chrono::steady_clock::duration>(
        std::chrono::duration<double>(seconds));
      while (!done() && std::chrono::steady_clock::now() < until) {
        executor.spin_some();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
      }
    };
  spin_for(
    60, [&] {
      const bool first_done = depth_frames[kNamespaces[0]] >= kFramesEach;
      return first_done && depth_frames[kNamespaces[1]] >= kFramesEach && probe->heard_all();
    });
  ASSERT_TRUE(probe->heard_all()) << "a topic is silent";
  ASSERT_GE(depth_frames[kNamespaces[0]], kFramesEach) << kNamespaces[0] << " is slow or silent";
  ASSERT_GE(depth_frames[kNamespaces[1]], kFramesEach) << kNamespaces[1] << " is slow or silent";
  // the chains of both nodes reach the probe (a latched topic: once each)
  spin_for(3, [&] {return edges.size() >= 4;});

  for (int n = 0; n < 2; n++) {
    const std::string ns = kNamespaces[n], prefix = kPrefixes[n];
    EXPECT_EQ(
      probe->latest<Image>(ns + "/left/image_rect")->header.frame_id,
      prefix + "_left_optical_frame") << ns;
    EXPECT_EQ(
      probe->latest<Image>(ns + "/depth/image_rect")->header.frame_id,
      prefix + "_left_optical_frame") << ns;
    EXPECT_EQ(
      probe->latest<CameraInfo>(ns + "/left/camera_info")->header.frame_id,
      prefix + "_left_optical_frame") << ns;
    EXPECT_EQ(
      probe->latest<CameraInfo>(ns + "/right/camera_info")->header.frame_id,
      prefix + "_right_optical_frame") << ns;
    EXPECT_EQ(
      probe->latest<PointCloud2>(ns + "/points")->header.frame_id,
      prefix + "_left_optical_frame") << ns;
  }
  // exactly the two chains: nothing of one prefix under a frame of the other, no shared root
  EXPECT_EQ(
    edges,
    (std::set<std::pair<std::string, std::string>>{
      {"cam_a_link", "cam_a_left_optical_frame"},
      {"cam_a_left_optical_frame", "cam_a_right_optical_frame"},
      {"cam_b_link", "cam_b_left_optical_frame"},
      {"cam_b_left_optical_frame", "cam_b_right_optical_frame"}}));
  // cloud_decimation:=2 of the first: half the depth's columns; the second keeps them all
  const auto depth_width = [&](int n) {
      return probe->latest<Image>(std::string(kNamespaces[n]) + "/depth/image_rect")->width;
    };
  const auto cloud_width = [&](int n) {
      return probe->latest<PointCloud2>(std::string(kNamespaces[n]) + "/points")->width;
    };
  EXPECT_EQ(cloud_width(0), depth_width(0) / 2);
  EXPECT_EQ(cloud_width(1), depth_width(1));

  executor.remove_node(first);
  executor.remove_node(second);
  first.reset();
  second.reset();
  rclcpp::shutdown();
}

}  // namespace
