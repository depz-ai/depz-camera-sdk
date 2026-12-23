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

// The node's contract, what the README promises, read from a running node: the component in this
// process, on the SDK's tiny stereo recording (no camera), with the classical matcher. A probe node
// subscribes to everything the camera publishes and keeps the latest message of each topic; once
// the node streams, each test reads one clause of the contract.
//
//   colcon test --packages-select depz_camera          (or ctest, in the build directory)
//   DEPZ_TEST_RECORDING=<a stereo .mkv>   where the monorepo's contracts/recording/ is not here
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include <diagnostic_msgs/msg/diagnostic_array.hpp>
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
using diagnostic_msgs::msg::DiagnosticArray;
using diagnostic_msgs::msg::DiagnosticStatus;
using tf2_msgs::msg::TFMessage;
using depz_test::kNamespace, depz_test::Probe, depz_test::recording;

const char kLink[] = "depz_link";
const char kLeft[] = "depz_left_optical_frame";
const char kRight[] = "depz_right_optical_frame";

class Contract : public testing::Test
{
protected:
  static void SetUpTestSuite()
  {
    if (!std::filesystem::is_regular_file(recording())) {
      return;                                                     // each test skips, saying why
    }
    depz_test::init_ros("70");
    camera_ = std::make_shared<depz_ros2::CameraNode>(depz_test::recording_node_options());
    probe_ = std::make_shared<Probe>();
    for (const char * topic : depz_test::kImageTopics) {
      probe_->listen<Image>(kNamespace + "/" + topic);
    }
    for (const char * topic : depz_test::kInfoTopics) {
      probe_->listen<CameraInfo>(kNamespace + "/" + topic);
    }
    probe_->listen<PointCloud2>(kNamespace + "/points");
    probe_->listen<DiagnosticArray>("/diagnostics");
    probe_->listen<TFMessage>("/tf_static", rclcpp::QoS(100).transient_local());
    // after rclcpp::init: it needs the context
    executor_ = std::make_unique<rclcpp::executors::SingleThreadedExecutor>();
    executor_->add_node(camera_);
    executor_->add_node(probe_);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    while (std::chrono::steady_clock::now() < deadline &&
      !(probe_->heard_all() && state() == "STREAMING"))
    {
      executor_->spin_some();
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
  }

  static void TearDownTestSuite()
  {
    if (!probe_) {return;}
    executor_.reset();
    probe_.reset();
    camera_.reset();
    rclcpp::shutdown();
  }

  void SetUp() override
  {
    if (!probe_) {GTEST_SKIP() << "no stereo recording: set DEPZ_TEST_RECORDING";}
    ASSERT_TRUE(probe_->heard_all()) << "a topic is silent";
  }

  // The camera's status in the latest /diagnostics.
  static std::optional<DiagnosticStatus> status()
  {
    if (const auto array = probe_->latest<DiagnosticArray>("/diagnostics")) {
      for (const DiagnosticStatus & s : array->status) {
        if (s.name == kNamespace + "/camera: stream") {return s;}}
    }
    return std::nullopt;
  }

  static std::string state()
  {
    for (const auto & pair :
      status() ? status()->values : std::vector<diagnostic_msgs::msg::KeyValue>{})
    {
      if (pair.key == "state") {return pair.value;}}
    return "";
  }

  // The latest message of a topic of the node (relative to its namespace) or an absolute one.
  template<class M>
  static std::shared_ptr<const M> latest(const std::string & topic)
  {
    return probe_->latest<M>(topic.front() == '/' ? topic : kNamespace + "/" + topic);
  }

  static std::shared_ptr<Probe> probe_;
  static std::shared_ptr<depz_ros2::CameraNode> camera_;
  static std::unique_ptr<rclcpp::executors::SingleThreadedExecutor> executor_;
};

std::shared_ptr<Probe> Contract::probe_;
std::shared_ptr<depz_ros2::CameraNode> Contract::camera_;
std::unique_ptr<rclcpp::executors::SingleThreadedExecutor> Contract::executor_;

TEST_F(Contract, every_topic_has_its_type) {
  const auto graph = probe_->get_topic_names_and_types();
  for (const auto &[topic, type] : probe_->types()) {
    // "sensor_msgs::msg::Image" -> "sensor_msgs/msg/Image", as the graph names it
    std::string slashed = type;
    for (size_t at; (at = slashed.find("::")) != std::string::npos; ) {
      slashed.replace(at, 2, "/");
    }
    ASSERT_TRUE(graph.count(topic)) << topic;
    EXPECT_NE(
      std::find(graph.at(topic).begin(), graph.at(topic).end(), slashed), graph.at(
        topic).end()) << topic << " is not " << slashed;
  }
}

TEST_F(Contract, frame_ids_are_the_eyes_optical_frames) {
  for (const auto &[topic, type] : probe_->types()) {
    if (topic.rfind(kNamespace, 0) != 0) {
      // the node's own topics: /diagnostics and /tf_static carry no frame
      continue;
    }
    const std::string expected = topic.find("/right") != std::string::npos ? kRight : kLeft;
    if (type.find("Image") != std::string::npos) {
      EXPECT_EQ(latest<Image>(topic)->header.frame_id, expected) << topic;
    }
    if (type.find("CameraInfo") != std::string::npos) {
      EXPECT_EQ(latest<CameraInfo>(topic)->header.frame_id, expected) << topic;
    }
  }
  EXPECT_EQ(latest<PointCloud2>("points")->header.frame_id, kLeft);
}

TEST_F(Contract, the_pair_shares_a_size_and_the_right_eye_has_tx_minus_fx_times_baseline) {
  const auto left = latest<CameraInfo>("left/camera_info");
  const auto right = latest<CameraInfo>("right/camera_info");
  EXPECT_EQ(std::make_pair(left->width, left->height), std::make_pair(right->width, right->height));
  double baseline = 0.0;
  for (const auto & t : latest<TFMessage>("/tf_static")->transforms) {
    if (t.child_frame_id == kRight) {baseline = t.transform.translation.x;}}
  EXPECT_EQ(left->p[3], 0.0);
  EXPECT_LT(right->p[3], 0.0);
  // REP 104: Tx = -fx * B, the fx of the same message (the recording's fx changes from frame to
  // frame)
  EXPECT_NEAR(right->p[3], -right->p[0] * baseline, 1e-6 * std::abs(right->p[3]));
}

TEST_F(Contract, depth_is_32FC1_metres_or_nan_in_the_size_of_the_left_image) {
  const auto depth = latest<Image>("depth/image_rect");
  const auto left = latest<Image>("left/image_rect");
  EXPECT_EQ(depth->encoding, "32FC1");
  EXPECT_EQ(std::make_pair(depth->width, depth->height), std::make_pair(left->width, left->height));
  const float * metres = reinterpret_cast<const float *>(depth->data.data());
  size_t finite = 0;
  for (size_t i = 0; i < size_t{depth->width} *depth->height; i++) {
    EXPECT_TRUE(
      std::isnan(metres[i]) ||
      // REP 118
      (std::isfinite(metres[i]) && metres[i] > 0.0f)) << "pixel " << i << ": " << metres[i];
    finite += std::isfinite(metres[i]);
  }
  EXPECT_GT(finite, 0u) << "no pixel has a depth";
}

TEST_F(Contract, points_are_organized_x_y_z_rgb_in_the_depths_size) {
  const auto cloud = latest<PointCloud2>("points");
  const auto depth = latest<Image>("depth/image_rect");
  EXPECT_EQ(
    std::make_pair(cloud->width, cloud->height),
    std::make_pair(depth->width, depth->height));
  std::vector<std::string> names;
  for (const auto & field : cloud->fields) {
    names.push_back(field.name);
  }
  EXPECT_EQ(names, (std::vector<std::string>{"x", "y", "z", "rgb"}));
  EXPECT_EQ(cloud->point_step, 16u);
  EXPECT_FALSE(cloud->is_dense);
}

TEST_F(Contract, tf_static_is_link_then_left_then_right_optical) {
  std::set<std::pair<std::string, std::string>> edges;
  for (const auto & t : latest<TFMessage>("/tf_static")->transforms) {
    edges.insert({t.header.frame_id, t.child_frame_id});
    // REP 103: the optical frame of a body frame (x forward, y left, z up)
    if (t.child_frame_id == kLeft) {
      EXPECT_EQ(
        std::make_tuple(
          t.transform.rotation.x, t.transform.rotation.y, t.transform.rotation.z,
          t.transform.rotation.w),
        std::make_tuple(-0.5, 0.5, -0.5, 0.5));
    }
    if (t.child_frame_id == kRight) {  // one baseline along x
      EXPECT_GT(t.transform.translation.x, 0.0);
    }
  }
  EXPECT_EQ(
    edges,
    (std::set<std::pair<std::string, std::string>>{{kLink, kLeft}, {kLeft, kRight}}));
}

TEST_F(Contract, diagnostics_say_ok_and_streaming) {
  ASSERT_TRUE(status());
  EXPECT_EQ(status()->level, DiagnosticStatus::OK);
  EXPECT_EQ(state(), "STREAMING");
}

}  // namespace
