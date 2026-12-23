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

// A wide-angle lens (the SDK's kb4 recording, contracts/golden/kb4_fit.mkv): somebody listens to
// every topic, the raw eyes' camera_info too. The node streams on (no FATAL), its images, depth and
// points come, and no camera_info is published: its view window has no pinhole and its raw eyes no
// OpenCV model, and a camera_info of NaN is never sent (README, Limitations).
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>

#include <diagnostic_msgs/msg/diagnostic_array.hpp>
#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/msg/camera_info.hpp>
#include <sensor_msgs/msg/image.hpp>
#include <sensor_msgs/msg/point_cloud2.hpp>

#include "camera_node.hpp"
#include "probe.hpp"

namespace
{

using sensor_msgs::msg::CameraInfo;
using sensor_msgs::msg::Image;
using sensor_msgs::msg::PointCloud2;
using diagnostic_msgs::msg::DiagnosticArray;
using depz_test::kNamespace;

std::filesystem::path wide_recording()
{
  if (const char * given = std::getenv("DEPZ_TEST_WIDE_RECORDING"); given && *given) {return given;}
  return depz_test::recording().parent_path().parent_path() / "golden" / "kb4_fit.mkv";
}

TEST(WideLens, streams_with_every_topic_listened_to_and_publishes_no_camera_info) {
  if (!std::filesystem::is_regular_file(wide_recording())) {
    GTEST_SKIP() << "no wide-angle recording: set DEPZ_TEST_WIDE_RECORDING";
  }
  depz_test::init_ros("79");
  std::atomic<int> exit_code{-1};
  {
    const auto camera = std::make_shared<depz_ros2::CameraNode>(
      depz_test::node_options(
        kNamespace, {rclcpp::Parameter("recording", wide_recording().string())}),
      [&exit_code](int code) {exit_code = code;});
    const auto probe = std::make_shared<depz_test::Probe>();
    std::atomic<int> infos{0};
    for (const char * topic : depz_test::kInfoTopics) {
      probe->listen<CameraInfo>(
        kNamespace + "/" + topic, rclcpp::QoS(10),
        [&infos](const CameraInfo &) {infos++;});
    }
    const char * const images[] = {"left/image_rect_color", "left/image_rect",
      "right/image_rect_color", "left_raw/image_raw", "right_raw/image_raw", "depth/image_rect"};
    for (const char * topic : images) {
      probe->listen<Image>(kNamespace + "/" + topic);
    }
    probe->listen<PointCloud2>(kNamespace + "/points");
    rclcpp::executors::SingleThreadedExecutor executor;
    executor.add_node(camera);
    executor.add_node(probe);
    const auto heard = [&probe, &images] {
        for (const char * topic : images) {
          if (!probe->latest<Image>(kNamespace + "/" + topic)) {return false;}
        }
        return probe->latest<PointCloud2>(kNamespace + "/points") != nullptr;
      };
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(90);
    while (std::chrono::steady_clock::now() < deadline && !heard() && exit_code < 0) {
      executor.spin_some();
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    // a few more frames, with every camera_info listened to
    deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    while (std::chrono::steady_clock::now() < deadline && exit_code < 0) {
      executor.spin_some();
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    EXPECT_EQ(exit_code, -1) << "the node gave up";
    EXPECT_TRUE(heard()) << "an image, the depth or the points did not come";
    EXPECT_EQ(infos, 0) << "a camera_info of a wide-angle lens was published";
  }
  rclcpp::shutdown();
}

}  // namespace
