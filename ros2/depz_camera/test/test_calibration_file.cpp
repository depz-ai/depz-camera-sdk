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
// calibration:= . A file of the SDK calibration JSON is read and its camera found (serial_number,
// depz.serial, depz_calibration_report.serial); the node rectifies with it and says so in
// /diagnostics; another camera's file stops the node, never a silent fall back to the camera's own;
// with a file the recalibration starts from zero each run (/diagnostics says so) and
// recalibration:=store is refused. On the tiny recording.
#include <gtest/gtest.h>

#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <depz/depz.hpp>
#include <diagnostic_msgs/msg/diagnostic_array.hpp>
#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/msg/camera_info.hpp>
#include <sensor_msgs/msg/image.hpp>

#include "calibration_file.hpp"
#include "camera_node.hpp"
#include "probe.hpp"

namespace
{

using depz_test::kNamespace;
using diagnostic_msgs::msg::DiagnosticArray;
using sensor_msgs::msg::CameraInfo;
using sensor_msgs::msg::Image;
using Clock = std::chrono::steady_clock;

TEST(CalibrationFileSerial, is_found_where_the_programs_write_it) {
  EXPECT_EQ(
    depz_ros2::serial_in(R"({"cameras": [], "depz": {"serial": "RRA1", "number": 4}})"), "RRA1");
  EXPECT_EQ(
    depz_ros2::serial_in(R"({"serial_number": "RRA1", "cameras": [{"serial": "X"}]})"), "RRA1");
  // two places, one camera (letter case ignored): either spelling
  EXPECT_TRUE(
    depz_ros2::same_serial(
      depz_ros2::serial_in(
        R"({"depz_calibration_report": {"serial": "rra1"}, "depz": {"serial": "RRA1"}})"),
      "RRA1"));
  EXPECT_EQ(
    depz_ros2::serial_in(R"({"cameras": [1, 2.5e-3, true, null], "depz": {"serial": ""}})"), "");
  EXPECT_THROW(
    depz_ros2::serial_in(R"({"serial_number": "RRA1", "depz": {"serial": "RRB2"}})"),
    std::runtime_error);
  EXPECT_THROW(depz_ros2::serial_in(R"({"depz": )"), std::runtime_error);
  EXPECT_TRUE(depz_ros2::same_serial("RRA1", "rra1"));
  EXPECT_FALSE(depz_ros2::same_serial("RRA1", "RRA12"));
}

TEST(CalibrationFileSerial, a_file_that_is_not_a_calibration_is_refused) {
  const std::filesystem::path path = std::filesystem::temp_directory_path() /
    ("depz-not-a-calibration-" + std::to_string(getpid()) + ".json");
  std::ofstream(path) << R"({"depz": {"serial": "RRA1"}})";
  EXPECT_THROW(depz_ros2::read_calibration_file(path.string()), std::runtime_error);
  std::filesystem::remove(path);
  EXPECT_THROW(depz_ros2::read_calibration_file(path.string()), std::runtime_error);
}

class CalibrationParameters : public testing::Test
{
protected:
  static void SetUpTestSuite()
  {
    depz_test::sdk_writes_nothing();
    if (std::filesystem::is_regular_file(depz_test::recording())) {depz_test::init_ros("82");}
  }
  static void TearDownTestSuite() {rclcpp::shutdown();}

  void SetUp() override
  {
    if (!std::filesystem::is_regular_file(depz_test::recording())) {
      GTEST_SKIP() << "no stereo recording: set DEPZ_TEST_RECORDING";
    }
    // the recording's own calibration and serial, as the SDK gives them
    depz::Context ctx = depz::Context::create();
    depz::Source source = depz::mkv_source(ctx, depz_test::recording().string());
    depz::PipelineConfig config = depz::pipeline_config();
    config.streams = DEPZ_STREAM_RECTIFIED;
    depz::Pipeline pipeline = depz::Pipeline::create(source, {}, &config);
    pipeline.start();
    serial_ = pipeline.source_info().serial;
    json_ = pipeline.active_calibration().to_json();
    pipeline.stop();
  }

  void TearDown() override
  {
    for (const auto & p : files_) {std::filesystem::remove(p);}
  }

  // The recording's calibration as a file that names the camera `serial` ("": none).
  // `moved`: the right eye twice as far from the left one.
  std::string file(const std::string & serial, bool moved = false)
  {
    std::string text = json_;
    if (moved) {
      // the right eye's translation: the largest one of the file
      size_t at = std::string::npos, end = 0;
      double x = 0.0;
      for (size_t t = text.find("\"translation\""); t != std::string::npos;
        t = text.find("\"translation\"", t + 1))
      {
        const size_t from = text.find(':', text.find("\"x\"", t)) + 1;
        size_t used = 0;
        const double value = std::stod(text.substr(from, 40), &used);
        if (std::abs(value) > std::abs(x)) {x = value, at = from, end = from + used;}
      }
      if (at == std::string::npos) {throw std::runtime_error("no translation in the calibration");}
      text.replace(at, end - at, std::to_string(2 * x));
    }
    if (!serial.empty()) {text.insert(1, "\"depz\": {\"serial\": \"" + serial + "\"}, ");}
    files_.push_back(
      std::filesystem::temp_directory_path() /
      ("depz-calibration-" + std::to_string(getpid()) + "-" + std::to_string(files_.size()) +
      ".json"));
    std::ofstream(files_.back()) << text;
    return files_.back().string();
  }

  struct Run
  {
    int exit_code = -1;
    bool image = false;
    double baseline = 0.0;  // of the right eye's camera_info, m
    std::map<std::string, std::string> values;  // the node's last /diagnostics values
  };

  // The node on the recording with these parameters, until an image and a /diagnostics with
  // `key` have come, or the node has given up, or 60 s.
  static Run run(std::vector<rclcpp::Parameter> parameters, const std::string & key)
  {
    Run out;
    std::atomic<int> exit_code{-1};
    parameters.push_back(rclcpp::Parameter("recording", depz_test::recording().string()));
    const auto camera = std::make_shared<depz_ros2::CameraNode>(
      depz_test::node_options(kNamespace, parameters),
      [&exit_code](int code) {exit_code = code;});
    const auto probe = std::make_shared<depz_test::Probe>();
    probe->listen<Image>(kNamespace + "/left/image_rect");
    probe->listen<CameraInfo>(kNamespace + "/right/camera_info");
    probe->listen<DiagnosticArray>("/diagnostics");
    rclcpp::executors::SingleThreadedExecutor executor;
    executor.add_node(camera);
    executor.add_node(probe);
    const auto values = [&probe] {
        std::map<std::string, std::string> v;
        if (const auto d = probe->latest<DiagnosticArray>("/diagnostics")) {
          for (const auto & s : d->status) {
            for (const auto & kv : s.values) {v[kv.key] = kv.value;}
          }
        }
        return v;
      };
    const Clock::time_point until = Clock::now() + std::chrono::seconds(60);
    while (Clock::now() < until && exit_code < 0) {
      executor.spin_some();
      if (probe->latest<Image>(kNamespace + "/left/image_rect") &&
        probe->latest<CameraInfo>(kNamespace + "/right/camera_info") && values().count(key))
      {
        break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    out.exit_code = exit_code;
    out.image = probe->latest<Image>(kNamespace + "/left/image_rect") != nullptr;
    if (const auto info = probe->latest<CameraInfo>(kNamespace + "/right/camera_info")) {
      out.baseline = -info->p[3] / info->p[0];
    }
    out.values = values();
    return out;
  }

  std::string serial_, json_;
  std::vector<std::filesystem::path> files_;
};

TEST_F(CalibrationParameters, the_cameras_own_file_is_used_and_said_in_diagnostics) {
  for (const std::string & named : {serial_, std::string()}) {
    const std::string path = file(named);
    const Run r = run({rclcpp::Parameter("calibration", path)}, "calibration");
    EXPECT_EQ(r.exit_code, -1) << "the node gave up (file naming '" << named << "')";
    EXPECT_TRUE(r.image) << "no image";
    EXPECT_EQ(r.values.count("calibration") ? r.values.at("calibration") : "", "file " + path);
  }
}

TEST_F(CalibrationParameters, the_pictures_are_rectified_with_the_files_calibration) {
  const Run own = run({}, "calibration");
  const Run moved = run({rclcpp::Parameter("calibration", file(serial_, true))}, "calibration");
  ASSERT_GT(own.baseline, 0.0);
  EXPECT_NEAR(moved.baseline / own.baseline, 2.0, 0.05);
}

TEST_F(CalibrationParameters, another_cameras_file_stops_the_node) {
  if (serial_.empty()) {
    GTEST_SKIP() << "the recording names no camera: its serial cannot be checked";
  }
  const Run r = run({rclcpp::Parameter("calibration", file("RRNOTTHIS1"))}, "calibration");
  EXPECT_EQ(r.exit_code, 1) << "another camera's calibration was taken";
  EXPECT_FALSE(r.image) << "an image rectified with another camera's calibration was published";
}

TEST_F(CalibrationParameters, a_file_of_another_serial_than_the_named_one_is_refused_at_once) {
  EXPECT_THROW(
    std::make_shared<depz_ros2::CameraNode>(
      depz_test::node_options(
        kNamespace, {rclcpp::Parameter("recording", depz_test::recording().string()),
          rclcpp::Parameter("serial", "RRTHISONE1"),
          rclcpp::Parameter("calibration", file("RRNOTTHIS1"))})),
    std::runtime_error);
}

TEST_F(CalibrationParameters, a_file_says_in_diagnostics_that_recalibration_starts_from_zero) {
  const std::string path = file(serial_);
  const Run memory = run({rclcpp::Parameter("calibration", path)}, "calibration_note");
  EXPECT_EQ(memory.exit_code, -1);
  EXPECT_EQ(
    memory.values.count("calibration_note") ? memory.values.at("calibration_note") : "",
    "calibration from file; auto-recalibration starts from zero each run");
  const Run camera = run({}, "calibration");
  EXPECT_EQ(camera.values.count("calibration") ? camera.values.at("calibration") : "", "camera");
  EXPECT_EQ(camera.values.count("calibration_note"), 0u);
}

TEST_F(CalibrationParameters, a_file_with_store_or_a_ros_input_is_refused_at_once) {
  const std::string path = file(serial_);
  EXPECT_THROW(
    std::make_shared<depz_ros2::CameraNode>(
      depz_test::node_options(
        kNamespace, {rclcpp::Parameter("recording", depz_test::recording().string()),
          rclcpp::Parameter("recalibration", "store"), rclcpp::Parameter("calibration", path)})),
    std::runtime_error);
  EXPECT_THROW(
    std::make_shared<depz_ros2::CameraNode>(
      depz_test::node_options(
        kNamespace, {rclcpp::Parameter("input", "ros"), rclcpp::Parameter("calibration", path)})),
    std::runtime_error);
}

}  // namespace
