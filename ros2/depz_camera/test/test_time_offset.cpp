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

// When each pixel was exposed (README, The time of a pixel): the images
// left|right[_raw]/time_offset and the cloud's field `time`, on the SDK's recordings of an upright
// pair and of a Varius V with firmware 2 and 3 (its two eyes read out from opposite sides, or from
// the same one).
#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <diagnostic_msgs/msg/diagnostic_array.hpp>
#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/msg/image.hpp>
#include <sensor_msgs/msg/point_cloud2.hpp>

#include "camera_node.hpp"
#include "probe.hpp"

namespace
{

using diagnostic_msgs::msg::DiagnosticArray;
using sensor_msgs::msg::Image;
using sensor_msgs::msg::PointCloud2;

const char * const kEyes[] = {"left", "right"};

float at(const Image & image, uint32_t u, uint32_t v)
{
  float value;
  std::memcpy(&value, &image.data[v * image.step + u * sizeof value], sizeof value);
  return value;
}

class TimeOffset : public ::testing::Test
{
protected:
  static void SetUpTestSuite() {depz_test::init_ros("84");}
  static void TearDownTestSuite() {rclcpp::shutdown();}

  static std::string topic(const std::string & name) {return depz_test::kNamespace + "/" + name;}

  // Runs the node on a recording until done() or 60 s.
  template<class Done>
  static bool run(
    const std::string & clip, const std::shared_ptr<depz_test::Probe> & probe,
    std::vector<rclcpp::Parameter> parameters, Done done)
  {
    const auto file = depz_test::recording().parent_path() / clip;
    parameters.push_back(rclcpp::Parameter("recording", file.string()));
    const auto node = std::make_shared<depz_ros2::CameraNode>(
      depz_test::node_options(depz_test::kNamespace, parameters));
    rclcpp::executors::SingleThreadedExecutor executor;
    executor.add_node(node);
    executor.add_node(probe);
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    while (!done() && std::chrono::steady_clock::now() < until) {
      executor.spin_some();
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    executor.remove_node(node);
    executor.remove_node(probe);
    return done();
  }
};

const rclcpp::QoS kLatched = rclcpp::QoS(1).reliable().transient_local();

TEST_F(TimeOffset, each_picture_has_the_time_of_its_pixels_once_per_change) {
  for (const std::string clip : {"tiny_stereo.mkv", "tiny_varius_v.mkv", "tiny_varius_v_f3.mkv"}) {
    SCOPED_TRACE(clip);
    if (!std::filesystem::is_regular_file(depz_test::recording().parent_path() / clip)) {
      GTEST_SKIP() << "no recording " << clip;
    }
    const auto probe = std::make_shared<depz_test::Probe>();
    int offsets = 0, pictures = 0;
    for (const std::string eye : kEyes) {
      for (const std::string & folder : {eye, eye + "_raw"}) {
        probe->listen<Image>(
          topic(folder + "/time_offset"), kLatched, [&](const Image &) {offsets++;});
      }
      probe->listen<Image>(topic(eye + "/image_rect"));
      probe->listen<Image>(topic(eye + "_raw/image_raw"), 10, [&](const Image &) {pictures++;});
    }
    probe->listen<DiagnosticArray>(topic("metadata"));
    ASSERT_TRUE(run(clip, probe, {}, [&] {return probe->heard_all() && pictures > 20;}));
    if (clip != "tiny_stereo.mkv") {  // its calibration changes on the way, and they with it
      EXPECT_EQ(offsets, 4) << "not once each";
    }

    std::map<std::string, std::string> v;
    const auto metadata = probe->latest<DiagnosticArray>(topic("metadata"));
    for (const auto & pair : metadata->status.at(0).values) {
      v[pair.key] = pair.value;
    }
    const double rows = std::stod(v.at("rows")), row_s = std::stod(v.at("row_time_us")) * 1e-6;
    for (const std::string eye : kEyes) {
      const auto raw = probe->latest<Image>(topic(eye + "_raw/time_offset"));
      const auto picture = probe->latest<Image>(topic(eye + "_raw/image_raw"));
      ASSERT_EQ(raw->encoding, "32FC1");
      ASSERT_EQ(raw->width, picture->width);
      ASSERT_EQ(raw->height, picture->height);
      EXPECT_EQ(raw->header.frame_id, picture->header.frame_id);
      // from one pixel to another as many captured rows as lie between them
      const std::string first = v.at(eye + "_first_row_at");
      const double w = raw->width, h = raw->height;
      const auto row = [&](double x, double y) {
          return first == "top" ? (y + 0.5) * rows / h :
                 first == "left" ? (x + 0.5) * rows / w : (w - x - 0.5) * rows / w;
        };
      EXPECT_NEAR(at(*raw, 7, 3) - at(*raw, 2, 9), (row(7, 3) - row(2, 9)) * row_s, 1e-7);
      // the middle of the picture is what the stamp says
      const double corners = at(*raw, 0, 0) + at(*raw, raw->width - 1, raw->height - 1);
      const double first_row = std::stod(v.at("first_row_offset_ms")) * 1e-3;
      EXPECT_NEAR(corners / 2, first_row + (rows - 1) / 2 * row_s, 2e-6);

      const auto rectified = probe->latest<Image>(topic(eye + "/time_offset"));
      const auto rect = probe->latest<Image>(topic(eye + "/image_rect"));
      EXPECT_EQ(rectified->width, rect->width);
      EXPECT_EQ(rectified->height, rect->height);
      const float middle = at(*rectified, rectified->width / 2, rectified->height / 2);
      EXPECT_LT(std::abs(middle - corners / 2), 0.5 * rows * row_s);
    }
  }
}

TEST_F(TimeOffset, a_cloud_has_the_time_of_its_points_when_asked) {
  if (!std::filesystem::is_regular_file(depz_test::recording())) {
    GTEST_SKIP() << "no stereo recording: set DEPZ_TEST_RECORDING";
  }
  for (const bool color : {true, false}) {
    const auto probe = std::make_shared<depz_test::Probe>();
    probe->listen<PointCloud2>(topic("points"));
    probe->listen<Image>(topic("left/time_offset"), kLatched);
    ASSERT_TRUE(
      run(
        depz_test::recording().filename().string(), probe,
        {{"cloud_time", true}, {"cloud_color", color}, {"cloud_decimation", 2}},
        [&] {return probe->heard_all();}));
    const auto cloud = probe->latest<PointCloud2>(topic("points"));
    const auto offsets = probe->latest<Image>(topic("left/time_offset"));
    const auto & field = cloud->fields.back();
    EXPECT_EQ(cloud->fields.size(), color ? 5u : 4u);
    EXPECT_EQ(field.name, "time");
    EXPECT_EQ(field.datatype, sensor_msgs::msg::PointField::FLOAT32);
    ASSERT_EQ(cloud->point_step, field.offset + sizeof(float));
    ASSERT_EQ(cloud->width, offsets->width / 2);
    int timed = 0;
    for (uint32_t v = 0; v < cloud->height; v++) {
      for (uint32_t u = 0; u < cloud->width; u++) {
        float time;
        std::memcpy(
          &time, &cloud->data[v * cloud->row_step + u * cloud->point_step + field.offset],
          sizeof time);
        const float want = at(*offsets, 2 * u, 2 * v);
        if (std::isnan(want)) {
          ASSERT_TRUE(std::isnan(time));
          continue;
        }
        ASSERT_NEAR(time, want, 1e-7);
        timed++;
      }
    }
    EXPECT_GT(timed, 0);
  }
}

}  // namespace
