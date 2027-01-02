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

// slam:=true (README, Path and map). Off, the node is the node it was: no topic, no service, no
// frame, no value of /diagnostics. Without the SDK's SLAM library it says so and does not start.
// With one (slam_stand_in.cpp, a camera that goes 1 cm ahead and turns 0.01 rad left a frame):
//   the axes of REP 103 and the frames of REP 105: odom -> base never jumps, map -> odom does when
//   the map moves the walk; with a mount, the base is the robot's
//   the covariance says "not known"
//   the map's file: gone on in at the start, saved, loaded, refused; not written over while the
//   camera has not found its place in it; cleared, the file stays
//   too many pictures left out: the share, a warning in /diagnostics and in the log, and its end
//   a camera that goes and comes back goes on in the odom frame where it was
//   the log says when the place is lost and found and when the walk is over
//   the calibration is held in a walk; a correction that is due is said and taken by the service
// And a recording's services, with SLAM and without: paused it is not lost, and it jumps.
#include <gtest/gtest.h>
#include <tf2/LinearMath/Matrix3x3.h>
#include <tf2/LinearMath/Quaternion.h>
#include <unistd.h>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <diagnostic_msgs/msg/diagnostic_array.hpp>
#include <geometry_msgs/msg/pose_stamped.hpp>
#include <nav_msgs/msg/odometry.hpp>
#include <nav_msgs/msg/path.hpp>
#include <rcl_interfaces/msg/log.hpp>
#include <rclcpp/rclcpp.hpp>
#include <rosbag2_interfaces/srv/pause.hpp>
#include <rosbag2_interfaces/srv/resume.hpp>
#include <rosbag2_interfaces/srv/seek.hpp>
#include <sensor_msgs/msg/image.hpp>
#include <sensor_msgs/msg/point_cloud2.hpp>
#include <std_srvs/srv/trigger.hpp>
#include <tf2_msgs/msg/tf_message.hpp>

#include "camera_node.hpp"
#include "node_config.hpp"
#include "probe.hpp"
#include "slam_axes.hpp"
#include "slam_pace.hpp"
#include "slam_walk_log.hpp"
#include "stream_report.hpp"

#ifndef DEPZ_SLAM_STAND_IN
#define DEPZ_SLAM_STAND_IN ""  // the SDK has no depz/slam.h
#endif

namespace
{

using diagnostic_msgs::msg::DiagnosticArray;
using geometry_msgs::msg::PoseStamped;
using nav_msgs::msg::Odometry;
using nav_msgs::msg::Path;
using rosbag2_interfaces::srv::Pause;
using rosbag2_interfaces::srv::Resume;
using rosbag2_interfaces::srv::Seek;
using sensor_msgs::msg::PointCloud2;
using std_srvs::srv::Trigger;
using tf2_msgs::msg::TFMessage;
using Clock = std::chrono::steady_clock;

double yaw_of(const geometry_msgs::msg::Quaternion & q)
{
  double roll, pitch, yaw;
  tf2::Matrix3x3(tf2::Quaternion(q.x, q.y, q.z, q.w)).getRPY(roll, pitch, yaw);
  EXPECT_NEAR(roll, 0, 1e-6);
  EXPECT_NEAR(pitch, 0, 1e-6);
  return yaw;
}

class SlamNode : public testing::Test
{
protected:
  static void SetUpTestSuite()
  {
    setenv("DEPZ_TEST_NO_DEVICES", "1", 1);  // a plugged-in camera changes nothing
    if (std::filesystem::is_regular_file(depz_test::recording())) {depz_test::init_ros("85");}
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
      ("depz_slam_test_" + std::to_string(getpid()));
    std::filesystem::create_directories(folder_);
  }

  void TearDown() override
  {
    unsetenv("DEPZ_TEST_STAND_IN_CAMERA");
    node_.reset();
    std::error_code ignored;
    std::filesystem::remove_all(folder_, ignored);
  }

  static std::string topic(const std::string & name) {return depz_test::kNamespace + "/" + name;}

  void listen()
  {
    probe_ = std::make_shared<depz_test::Probe>();
    const rclcpp::QoS latched = rclcpp::QoS(1).reliable().transient_local();
    probe_->listen<Odometry>(
      topic("slam/odom"), 100, [this](const Odometry & m) {odometry_.push_back(m);});
    probe_->listen<PoseStamped>(topic("slam/pose"), 100);
    probe_->listen<Path>(topic("slam/path"), latched);
    probe_->listen<PointCloud2>(topic("slam/points"), latched);
    probe_->listen<TFMessage>(
      "/tf", 100, [this](const TFMessage & m) {
        for (const auto & t : m.transforms) {
          edges_[{t.header.frame_id, t.child_frame_id}].push_back(t.transform);
        }
      });
    probe_->listen<DiagnosticArray>(
      "/diagnostics", 100, [this](const DiagnosticArray & m) {
        level_ = m.status.at(0).level;
        message_ = m.status.at(0).message;
        values_.clear();
        for (const auto & pair : m.status.at(0).values) {
          values_[pair.key] = pair.value;
        }
      });
    probe_->listen<rcl_interfaces::msg::Log>(
      "/rosout", 100, [this](const rcl_interfaces::msg::Log & m) {log_.push_back(m.msg);});
    executor_->add_node(probe_);
  }

  void run_node(std::vector<rclcpp::Parameter> parameters, bool recording = true)
  {
    if (recording) {
      parameters.push_back(rclcpp::Parameter("recording", depz_test::recording().string()));
    }
    node_ = std::make_shared<depz_ros2::CameraNode>(
      depz_test::node_options(depz_test::kNamespace, parameters));
    executor_->add_node(node_);
  }

  static std::vector<rclcpp::Parameter> slam(std::vector<rclcpp::Parameter> more = {})
  {
    more.push_back(rclcpp::Parameter("slam", true));
    more.push_back(rclcpp::Parameter("slam_library", DEPZ_SLAM_STAND_IN));
    return more;
  }

  bool spin_until(double seconds, const std::function<bool()> & done)
  {
    const Clock::time_point until = Clock::now() + std::chrono::duration_cast<Clock::duration>(
      std::chrono::duration<double>(seconds));
    while (!done()) {
      if (Clock::now() > until) {return false;}
      executor_->spin_some();
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return true;
  }

  template<class Service = Trigger>
  typename Service::Response call(
    const std::string & service,
    const typename Service::Request & request = typename Service::Request())
  {
    const auto client = probe_->create_client<Service>(topic(service));
    if (!client->wait_for_service(std::chrono::seconds(10))) {
      ADD_FAILURE() << "no service " << service;
      return typename Service::Response();
    }
    auto answer =
      client->async_send_request(std::make_shared<typename Service::Request>(request));
    if (executor_->spin_until_future_complete(answer, std::chrono::seconds(30)) !=
      rclcpp::FutureReturnCode::SUCCESS)
    {
      ADD_FAILURE() << service << " does not answer";
      return typename Service::Response();
    }
    return *answer.get();
  }

  bool seek(double seconds)
  {
    Seek::Request to;
    to.time.sec = static_cast<int32_t>(std::floor(seconds));
    to.time.nanosec = static_cast<uint32_t>(std::lround(1e9 * (seconds - to.time.sec)));
    return call<Seek>("recording/seek", to).success;
  }

  // The lines of the log that begin so.
  std::vector<std::string> said(const std::string & begin) const
  {
    std::vector<std::string> lines;
    for (const std::string & line : log_) {
      if (line.rfind(begin, 0) == 0) {lines.push_back(line);}
    }
    return lines;
  }

  // The odometry has made no step longer than `most` metres.
  void expect_no_jump(double most)
  {
    const auto & base = edges_[{"odom", "depz_link"}];
    for (size_t k = 1; k < base.size(); k++) {
      EXPECT_LT(
        std::hypot(
          base[k].translation.x - base[k - 1].translation.x,
          base[k].translation.y - base[k - 1].translation.y), most) << k;
    }
  }

  std::string map_file(const std::string & text)
  {
    const std::filesystem::path file = folder_ / "place.map";
    std::ofstream(file) << text << "\n";
    return file.string();
  }

  static std::string text_of(const std::string & file)
  {
    std::ifstream in(file);
    std::string line;
    std::getline(in, line);
    return line;
  }

  std::filesystem::path folder_;
  std::shared_ptr<depz_test::Probe> probe_;
  std::shared_ptr<depz_ros2::CameraNode> node_;
  std::unique_ptr<rclcpp::executors::SingleThreadedExecutor> executor_;
  std::vector<Odometry> odometry_;
  std::vector<std::string> log_;
  std::map<std::pair<std::string, std::string>, std::vector<geometry_msgs::msg::Transform>> edges_;
  // of the last /diagnostics
  std::map<std::string, std::string> values_;
  std::string message_;
  uint8_t level_ = 0;
};

const std::pair<std::string, std::string> kMapOdom{"map", "odom"}, kOdomBase{"odom", "depz_link"};

#define NEEDS_A_LIBRARY() \
  if (!DEPZ_SLAM_STAND_IN[0]) {GTEST_SKIP() << "the SDK has no depz/slam.h";}

TEST(SlamPace, the_share_is_of_the_last_five_seconds) {
  using depz_ros2::SlamPace;
  SlamPace pace;
  const SlamPace::Time start{};
  int64_t taken = 0, skipped = 0;
  double t = 0;
  int at = 100;
  std::vector<std::pair<double, std::string>> log;
  // 30 frames a second, `left` of every 10 left out
  const auto run = [&](double seconds, int left) {
      for (const double end = t + seconds; t < end; t += 1.0 / 3) {
        taken += 10 - left;
        skipped += left;
        const auto now = start + std::chrono::milliseconds(static_cast<int>(1000 * t));
        pace.take(taken, skipped, now);
        if (const auto news = pace.news(now)) {
          log.emplace_back(t, news->text);
          EXPECT_EQ(news->warning, news->text.find("cannot") != std::string::npos);
        }
      }
    };
  run(1.9, 5);
  EXPECT_FALSE(pace.share()) << "too early to say";
  run(1, 5);
  ASSERT_TRUE(pace.share());
  EXPECT_NEAR(*pace.share(), 0.5, 1e-9);
  EXPECT_EQ(
    pace.trouble(), "slam: the computer cannot keep up: 50 of 100 frames left out in the last 5 s; "
    "lower frame_rate or depth load");
  run(60, 5);
  EXPECT_EQ(log.size(), 3u) << "one line, and again after 30 and 60 s";
  run(6, 1);
  EXPECT_NEAR(*pace.share(), 0.1, 1e-9) << "the bad minute before does not count";
  EXPECT_EQ(pace.trouble(), "");
  ASSERT_EQ(log.size(), 4u);
  EXPECT_EQ(log.back().second, "slam: the computer keeps up again");
  run(6, 2);
  EXPECT_NE(pace.trouble(), "") << "the limit itself is too many";
  // between the two limits it stays as it is, so that it does not flicker
  const auto of_100 = [&](int left) {
      pace.take(taken += 100 - left, skipped += left, start + std::chrono::seconds(at += 5));
      return !pace.trouble().empty();
    };
  EXPECT_TRUE(of_100(16));
  EXPECT_TRUE(of_100(15));
  EXPECT_FALSE(of_100(14));
  EXPECT_FALSE(of_100(19));
  EXPECT_TRUE(of_100(20));
  pace.begin();
  EXPECT_FALSE(pace.share()) << "another walk";
}

TEST(SlamPace, the_status_warns_and_a_lost_camera_goes_first) {
  using diagnostic_msgs::msg::DiagnosticStatus;
  depz_ros2::StreamReport report;
  report.state = depz_ros2::State::STREAMING;
  report.publish_errors = 1;
  report.slam_trouble = "slam: too slow";
  EXPECT_EQ(depz_ros2::diagnostic_status("n", report).level, DiagnosticStatus::WARN);
  EXPECT_EQ(depz_ros2::diagnostic_status("n", report).message, "slam: too slow");
  report.state = depz_ros2::State::LOST;
  EXPECT_EQ(depz_ros2::diagnostic_status("n", report).level, DiagnosticStatus::ERROR);
}

TEST(SlamAxes, a_camera_that_goes_ahead_and_turns_left) {
  // 2 m ahead (z), 1 m to the left (-x), turned left by 0.3 rad
  const double c = std::cos(0.3), s = std::sin(0.3);
  const double pose[16] = {c, 0, s, -(c * -1 + s * 2), 0, 1, 0, 0, -s, 0, c, s * -1 - c * 2,
    0, 0, 0, 1};
  const auto link =
    depz_ros2::pose_message(depz_ros2::base_in_start(pose, depz_ros2::optical_in_link()));
  EXPECT_NEAR(link.position.x, 2, 1e-9);
  EXPECT_NEAR(link.position.y, 1, 1e-9);
  EXPECT_NEAR(link.position.z, 0, 1e-9);
  EXPECT_NEAR(yaw_of(link.orientation), 0.3, 1e-9);

  // on a mast 0.5 m behind the robot's middle: the robot turns about its own middle
  const tf2::Transform eye = tf2::Transform(
    tf2::Quaternion::getIdentity(), tf2::Vector3(-0.5, 0, 1)) * depz_ros2::optical_in_link();
  const auto robot = depz_ros2::pose_message(depz_ros2::base_in_start(pose, eye));
  EXPECT_NEAR(robot.position.x, 2 - 0.5 + 0.5 * c, 1e-9);
  EXPECT_NEAR(robot.position.y, 1 + 0.5 * s, 1e-9);
  EXPECT_NEAR(robot.position.z, 0, 1e-9);
}

// The depth model beside SLAM: a board's number of threads, a given one before it, and without SLAM
// the engine's own (0) as ever.
TEST_F(SlamNode, depth_threads_are_the_boards_beside_slam) {
  const auto threads = [](std::vector<rclcpp::Parameter> parameters) {
      rclcpp::Node node("threads", rclcpp::NodeOptions().parameter_overrides(parameters));
      return depz_ros2::read_config(node).depth.threads;
    };
  const rclcpp::Parameter slam_on("slam", true), three("depth_threads", 3);
  const std::filesystem::path tree = folder_ / "proc" / "device-tree";
  std::filesystem::create_directories(tree);
  std::ofstream(tree / "model") << "Raspberry Pi 5 Model B Rev 1.0";
  std::ofstream(tree / "compatible") << "brcm,bcm2712";
  setenv("DEPZ_TEST_MACHINE_ROOT", folder_.c_str(), 1);
  EXPECT_EQ(threads({}), 0);
  EXPECT_EQ(threads({slam_on}), 1);
  EXPECT_EQ(threads({slam_on, three}), 3);
  EXPECT_EQ(threads({three}), 3);
  std::ofstream(tree / "model") << "another board";
  std::ofstream(tree / "compatible") << "another,board";
  EXPECT_EQ(threads({slam_on}), 0);
  unsetenv("DEPZ_TEST_MACHINE_ROOT");
  EXPECT_THROW(threads({rclcpp::Parameter("depth_threads", -1)}), std::runtime_error);
}

TEST(SlamAxes, the_speed_is_in_the_axes_of_the_base) {
  tf2::Quaternion west;
  west.setRPY(0, 0, M_PI / 2);
  tf2::Quaternion a_little_more;
  a_little_more.setRPY(0, 0, M_PI / 2 + 0.1);
  const auto speed = depz_ros2::speed_between(
    tf2::Transform(west, tf2::Vector3(5, 5, 0)),
    tf2::Transform(a_little_more, tf2::Vector3(5, 5.2, 0)), 0.1);
  EXPECT_NEAR(speed.linear.x, 2, 1e-9);
  EXPECT_NEAR(speed.linear.y, 0, 1e-9);
  EXPECT_NEAR(speed.angular.z, 1, 1e-9);
  EXPECT_NEAR(speed.angular.x, 0, 1e-9);
}

TEST_F(SlamNode, off_it_adds_nothing) {
  listen();
  run_node({});
  ASSERT_TRUE(spin_until(30, [&] {return values_["state"] == "STREAMING";}));
  for (const auto & [name, types] : node_->get_topic_names_and_types()) {
    if (name.rfind(topic("slam/"), 0) == 0) {
      EXPECT_EQ(node_->count_publishers(name), 0u) << name;
    }
  }
  for (const auto & [name, types] : node_->get_service_names_and_types()) {
    EXPECT_EQ(name.find("/slam/"), std::string::npos) << name;
  }
  EXPECT_TRUE(edges_.empty());
  for (const auto & [key, value] : values_) {
    EXPECT_NE(key.rfind("slam", 0), 0u) << key;
  }
}

TEST_F(SlamNode, without_the_library_the_node_says_so) {
  try {
    run_node(
      {rclcpp::Parameter("slam", true), rclcpp::Parameter("slam_library", "/none/libslam.so")});
    FAIL() << "the node started";
  } catch (const std::exception & e) {
    EXPECT_EQ(std::string(e.what()).rfind("slam: ", 0), 0u) << e.what();
  }
}

TEST_F(SlamNode, what_does_not_go_together_is_refused) {
  EXPECT_THROW(
    run_node({rclcpp::Parameter("slam", true), rclcpp::Parameter("input", "ros")}, false),
    std::runtime_error);
  EXPECT_THROW(run_node(slam({rclcpp::Parameter("publish_tf", false)})), std::runtime_error);
  EXPECT_THROW(run_node(slam({rclcpp::Parameter("slam_map_frame", "odom")})), std::runtime_error);
}

TEST_F(SlamNode, the_frames_the_path_and_the_points) {
  NEEDS_A_LIBRARY();
  listen();
  std::vector<rclcpp::Time> pictures;
  probe_->listen<sensor_msgs::msg::Image>(
    topic("left/image_rect"), 100,
    [&](const sensor_msgs::msg::Image & m) {pictures.push_back(m.header.stamp);});
  run_node(slam());
  ASSERT_TRUE(
    spin_until(
      60, [&] {
        const auto path = probe_->latest<Path>(topic("slam/path"));
        return odometry_.size() > 30 && path && path->poses.size() > 10;
      }));

  // odom -> base: ahead and to the left turn, a step of 1 cm and 0.01 rad a frame, never a jump
  const auto & base = edges_.at(kOdomBase);
  for (size_t k = 1; k < base.size(); k++) {
    const double frames = std::round((base[k].translation.x - base[k - 1].translation.x) / 0.01);
    EXPECT_GE(frames, 1);
    EXPECT_NEAR(base[k].translation.x - base[k - 1].translation.x, 0.01 * frames, 1e-6);
    EXPECT_NEAR(base[k].translation.y, 0, 1e-6);
    EXPECT_NEAR(yaw_of(base[k].rotation), base[k].translation.x, 1e-6);  // rad as metres
  }
  // map -> odom: nothing, then half a metre to the left
  const auto & map = edges_.at(kMapOdom);
  EXPECT_NEAR(map.back().translation.y, 0.5, 1e-6);
  EXPECT_NEAR(map.back().translation.x, 0, 1e-6);
  EXPECT_EQ(edges_.size(), 2u);
  EXPECT_NEAR(probe_->latest<PoseStamped>(topic("slam/pose"))->pose.position.y, 0.5, 1e-6);

  const Odometry & last = odometry_.back();
  EXPECT_EQ(last.header.frame_id, "odom");
  EXPECT_EQ(last.child_frame_id, "depz_link");
  EXPECT_GT(last.twist.twist.linear.x, 0);
  EXPECT_GT(last.twist.twist.angular.z, 0);
  for (int k = 0; k < 6; k++) {  // "not known", never "exact"
    EXPECT_EQ(last.pose.covariance[static_cast<size_t>(7 * k)], -1);
    EXPECT_EQ(last.twist.covariance[static_cast<size_t>(7 * k)], -1);
  }
  // the stamps are of the same clock as the pictures'
  ASSERT_FALSE(pictures.empty());
  for (const Odometry & m : odometry_) {
    EXPECT_GT((rclcpp::Time(m.header.stamp) - pictures.front()).seconds(), -1);
    EXPECT_LT((rclcpp::Time(m.header.stamp) - pictures.back()).seconds(), 1);
  }

  const auto path = probe_->latest<Path>(topic("slam/path"));
  EXPECT_EQ(path->header.frame_id, "map");
  for (size_t k = 1; k < path->poses.size(); k++) {
    EXPECT_GE(
      path->poses[k].pose.position.x - path->poses[k - 1].pose.position.x, 0.02 - 1e-6);
    EXPECT_NEAR(path->poses[k].pose.position.y, 0.5, 1e-6);  // the earlier poses moved too
  }
  const auto points = probe_->latest<PointCloud2>(topic("slam/points"));
  EXPECT_EQ(points->header.frame_id, "map");
  ASSERT_EQ(points->width, 2u);
  float xyz[6];
  std::memcpy(xyz, points->data.data(), sizeof xyz);
  const float expected[6] = {2, 0, 0, 0, -1, -1};  // ahead; right and down
  for (int k = 0; k < 6; k++) {
    EXPECT_NEAR(xyz[k], expected[k], 1e-6) << k;
  }
  EXPECT_TRUE(spin_until(3, [&] {return values_["slam"] == "TRACKING";}));
}

TEST_F(SlamNode, on_a_robot_the_base_is_the_robots) {
  NEEDS_A_LIBRARY();
  listen();
  run_node(
    slam(
      {rclcpp::Parameter("parent_frame", "base_link"),
        rclcpp::Parameter("mount_xyz", std::vector<double>{-0.5, 0.0, 1.0})}));
  const std::pair<std::string, std::string> robot{"odom", "base_link"};
  ASSERT_TRUE(spin_until(60, [&] {return edges_[robot].size() > 10;}));
  const auto & t = edges_[robot].back();
  const double a = yaw_of(t.rotation);
  EXPECT_NEAR(t.translation.x, a - 0.5 + 0.5 * std::cos(a), 1e-6);
  EXPECT_NEAR(t.translation.y, 0.5 * std::sin(a), 1e-6);
  EXPECT_EQ(edges_.count(kOdomBase), 0u);
}

TEST_F(SlamNode, the_transforms_can_be_left_to_others) {
  NEEDS_A_LIBRARY();
  listen();
  run_node(slam({rclcpp::Parameter("slam_publish_tf", false)}));
  ASSERT_TRUE(spin_until(60, [&] {return odometry_.size() > 10;}));
  EXPECT_TRUE(edges_.empty());
}

TEST_F(SlamNode, the_map_is_saved_loaded_and_never_written_over_unrecognised) {
  NEEDS_A_LIBRARY();
  listen();
  const std::string file = map_file("map to look for");
  run_node(slam({rclcpp::Parameter("slam_map_file", file)}));
  ASSERT_TRUE(spin_until(60, [&] {return !edges_[kOdomBase].empty();}));
  // looking for its place: the odometry goes, where the map is, is not said, and the file is safe
  EXPECT_TRUE(edges_[kMapOdom].empty());
  EXPECT_FALSE(call("slam/save_map").success);
  EXPECT_EQ(text_of(file), "map to look for");

  ASSERT_TRUE(spin_until(60, [&] {return !edges_[kMapOdom].empty();}));
  EXPECT_TRUE(call("slam/save_map").success);
  EXPECT_EQ(text_of(file), "map");

  // loaded: a new walk in the map, the odometry goes on
  const double before = edges_[kOdomBase].back().translation.x;
  const auto answer = call("slam/load_map");
  EXPECT_TRUE(answer.success) << answer.message;
  const size_t count = edges_[kOdomBase].size();
  ASSERT_TRUE(spin_until(60, [&] {return edges_[kOdomBase].size() > count + 3;}));
  EXPECT_GE(edges_[kOdomBase].back().translation.x, before - 1e-6);

  // no map: refused, and the walk goes on
  map_file("something else");
  EXPECT_FALSE(call("slam/load_map").success);
  const size_t then = odometry_.size();
  EXPECT_TRUE(spin_until(30, [&] {return odometry_.size() > then + 3;}));
  node_->set_parameter(rclcpp::Parameter("slam_map_file", ""));
  EXPECT_FALSE(call("slam/save_map").success);
}

TEST_F(SlamNode, a_cleared_map_begins_where_the_camera_is_and_the_file_stays) {
  NEEDS_A_LIBRARY();
  const std::string file = map_file("map of the first floor");
  std::ofstream(file) << "map";  // (no line end: not what the library writes)
  listen();
  bool path_emptied = false, points_emptied = false;
  const rclcpp::QoS latched = rclcpp::QoS(1).reliable().transient_local();
  probe_->listen<Path>(
    topic("slam/path"), latched, [&](const Path & m) {path_emptied |= m.poses.empty();});
  probe_->listen<PointCloud2>(
    topic("slam/points"), latched, [&](const PointCloud2 & m) {points_emptied |= m.width == 0;});
  run_node(slam({rclcpp::Parameter("slam_map_file", file)}));
  const auto & way = edges_[kOdomBase];
  ASSERT_TRUE(spin_until(60, [&] {return !way.empty() && way.back().translation.x > 0.2;}));
  EXPECT_NEAR(edges_[kMapOdom].back().translation.x, 0, 1e-6);
  EXPECT_FALSE(path_emptied);
  const double before = way.back().translation.x;

  const auto answer = call("slam/clear_map");
  ASSERT_TRUE(answer.success) << answer.message;
  EXPECT_TRUE(spin_until(5, [&] {return path_emptied && points_emptied;}));
  // the new map begins where the camera is, and the odometry goes on
  ASSERT_TRUE(spin_until(30, [&] {return edges_[kMapOdom].back().translation.x < -0.1;}));
  EXPECT_GE(way.back().translation.x, before - 1e-6);
  EXPECT_EQ(std::filesystem::file_size(file), 3u) << "the saved map was written";
  EXPECT_TRUE(call("slam/save_map").success);
  EXPECT_EQ(std::filesystem::file_size(file), 4u);
}

TEST_F(SlamNode, without_depth_it_says_so_and_goes_on_by_itself) {
  NEEDS_A_LIBRARY();
  listen();
  const std::string file = map_file("map in the dark");
  run_node(slam({rclcpp::Parameter("slam_map_file", file)}));
  ASSERT_TRUE(spin_until(60, [&] {return values_["slam"] == "NO_DEPTH";}));
  EXPECT_EQ(values_["slam_nearest_m"], "0.25");
  EXPECT_TRUE(odometry_.empty());  // a pose that stands still is not sent as a new one
  EXPECT_TRUE(edges_.empty());
  const auto answer = call("slam/save_map");
  EXPECT_FALSE(answer.success);
  EXPECT_NE(answer.message.find("no depth"), std::string::npos) << answer.message;
  EXPECT_EQ(text_of(file), "map in the dark");

  EXPECT_TRUE(spin_until(60, [&] {return values_["slam"] == "TRACKING";}));
  EXPECT_FALSE(odometry_.empty());
}

TEST_F(SlamNode, a_computer_that_cannot_keep_up_is_told) {
  NEEDS_A_LIBRARY();
  listen();
  run_node(slam({rclcpp::Parameter("slam_map_file", map_file("map on a slow computer"))}));
  const auto warned = [&] {
      return level_ == diagnostic_msgs::msg::DiagnosticStatus::WARN &&
             message_.find("slam: the computer cannot keep up: 50 of 100") == 0;
    };
  ASSERT_TRUE(spin_until(60, warned)) << message_;
  EXPECT_EQ(values_["slam_skipped_share"], "50");
  EXPECT_EQ(values_["state"], "STREAMING");
  // it keeps up from the 90th picture on: the share falls, the total stays
  ASSERT_TRUE(spin_until(60, [&] {return values_["slam_skipped_share"] == "0";}));
  EXPECT_EQ(level_, diagnostic_msgs::msg::DiagnosticStatus::OK) << message_;
  EXPECT_EQ(values_["slam_frames_skipped"], "90");
  EXPECT_EQ(values_["slam_frames_at_start"], "3");
  const std::vector<std::string> log = said("slam: the computer");
  ASSERT_GE(log.size(), 2u);
  EXPECT_NE(log.front().find("cannot keep up"), std::string::npos) << log.front();
  EXPECT_EQ(log.back(), "slam: the computer keeps up again");
}

TEST_F(SlamNode, a_file_that_is_no_map_stops_slam_and_not_the_camera) {
  NEEDS_A_LIBRARY();
  listen();
  const std::string file = map_file("something else");
  run_node(slam({rclcpp::Parameter("slam_map_file", file)}));
  ASSERT_TRUE(spin_until(60, [&] {return !values_["slam_error"].empty();}));
  EXPECT_NE(values_["slam_error"].find("place.map"), std::string::npos) << values_["slam_error"];
  EXPECT_EQ(values_["slam"], "FAILED");
  EXPECT_TRUE(spin_until(10, [&] {return values_["state"] == "STREAMING";}));
  EXPECT_TRUE(odometry_.empty());
  EXPECT_EQ(text_of(file), "something else");
}

TEST_F(SlamNode, a_camera_that_comes_back_goes_on_where_it_was) {
  NEEDS_A_LIBRARY();
  // the SDK's stand-in camera: unplugged after 30 frames, there again at the next look
  const std::filesystem::path camera = folder_ / "stand_in.json";
  std::ofstream(camera) << "{\"recording\": \"" << depz_test::recording().string() <<
    "\", \"failures\": {\"unplug_after_frames\": 30}}\n";
  setenv("DEPZ_TEST_STAND_IN_CAMERA", camera.c_str(), 1);
  listen();
  run_node(slam({rclcpp::Parameter("reconnect_period_s", 0.3)}), false);
  const auto far = [&] {
      const auto & way = edges_[kOdomBase];
      return !way.empty() && way.back().translation.x > 0.35;
    };
  const auto back = [&] {return values_["reconnects"] != "" && values_["reconnects"] != "0";};
  const bool went_on = spin_until(60, [&] {return back() && far();});
  ASSERT_TRUE(went_on) << "the odometry did not go on past the 30 frames of one connection";
  expect_no_jump(0.15);
  EXPECT_FALSE(said("slam: the walk is over (the camera went): ").empty());
}

TEST(SlamWalkLog, says_the_place_lost_and_found_and_the_end_once) {
  using depz_ros2::SlamWalkLog;
  using Place = SlamWalkLog::Place;
  SlamWalkLog walk;
  const auto at = [](double s) {
      return SlamWalkLog::Time{} + std::chrono::milliseconds(std::lround(1000 * s));
    };
  std::vector<std::string> lines;
  const auto take = [&](Place place, double s) {
      if (const auto news = walk.take(place, at(s))) {
        lines.push_back((news->warning ? "W " : "I ") + news->text);
      }
    };
  take(Place::NONE, 0);
  EXPECT_EQ(walk.end("x", at(0), 0, 0, 0), "") << "it has not begun";
  take(Place::LOOKING, 1);
  take(Place::KNOWN, 4.2);
  take(Place::LOST, 10);
  take(Place::KNOWN, 10.4);
  EXPECT_EQ(lines, std::vector<std::string>{"I slam: the place in the map is found after 3.2 s"}) <<
    "a jolt of less than half a second is no news";
  lines.clear();
  for (double s = 20; s < 30; s += 0.1) {
    take(s < 23 ? Place::LOST : Place::NO_DEPTH, s);
  }
  take(Place::KNOWN, 30.5);
  EXPECT_EQ(
    lines, (std::vector<std::string>{
      "W slam: the place is lost: too few points of the picture agree",
      "W slam: the place is lost: the two eyes find no common points, there is no depth",
      "I slam: the place is found again after 10.5 s"}));
  EXPECT_EQ(
    walk.end("the map is cleared", at(61), 12.34, 1800, 7),
    "slam: the walk is over (the map is cleared): 60 s, 12.3 m, 1800 frames, 7 left out, "
    "the place lost 1 time");
  EXPECT_EQ(walk.end("again", at(62), 0, 0, 0), "");
}

TEST_F(SlamNode, the_log_says_lost_found_and_over) {
  NEEDS_A_LIBRARY();
  listen();
  run_node(slam({rclcpp::Parameter("slam_map_file", map_file("map with a dark corner"))}));
  ASSERT_TRUE(
    spin_until(60, [&] {return !said("slam: the place is found again after ").empty();}));
  EXPECT_EQ(said("slam: the place is lost: too few points").size(), 1u);
  EXPECT_TRUE(said("slam: the walk is over").empty());
  EXPECT_TRUE(call("slam/clear_map").success);
  ASSERT_TRUE(spin_until(5, [&] {return !said("slam: the walk is over").empty();}));
  const std::string end = said("slam: the walk is over").front();
  EXPECT_EQ(end.rfind("slam: the walk is over (the map is cleared): ", 0), 0u) << end;
  EXPECT_NE(end.find("the place lost 1 time"), std::string::npos) << end;
}

// A camera whose calibration is off by some rows: in a walk that is said and not corrected, until
// somebody asks for it.
TEST_F(SlamNode, a_correction_waits_for_the_service) {
  NEEDS_A_LIBRARY();
  std::filesystem::path pictures = __FILE__;
  for (int up = 0; up < 5; up++) {
    pictures = pictures.parent_path();
  }
  pictures = pictures / "tools" / "ui_smoke" / "recal_stereo.mkv";
  if (!std::filesystem::is_regular_file(pictures)) {GTEST_SKIP() << "no " << pictures;}
  const std::filesystem::path camera = folder_ / "stand_in.json";
  std::ofstream(camera) << "{\"recording\": \"" << pictures.string() << "\"}\n";
  setenv("DEPZ_TEST_STAND_IN_CAMERA", camera.c_str(), 1);
  listen();
  run_node(slam(), false);
  ASSERT_TRUE(spin_until(60, [&] {return values_["slam_recalibration"] == "due";})) <<
    values_["recalibration_state"] << " " << values_["recalibration_reason"];
  EXPECT_EQ(level_, diagnostic_msgs::msg::DiagnosticStatus::WARN);
  EXPECT_EQ(message_.rfind("slam: a correction of the calibration is due", 0), 0u) << message_;
  // nobody asked: the walk goes on as it is, and it is said once
  const size_t poses = odometry_.size();
  EXPECT_FALSE(spin_until(4, [&] {return values_["recalibration_corrections"] != "0";}));
  EXPECT_GT(odometry_.size(), poses + 20);
  EXPECT_EQ(said("slam: a correction of the calibration is due").size(), 1u);
  EXPECT_TRUE(said("slam: the walk is over").empty());

  const auto before = edges_[kOdomBase].back().translation;
  const auto answer = call("slam/recalibrate");
  EXPECT_TRUE(answer.success) << answer.message;
  EXPECT_EQ(answer.message.rfind("corrected, a new walk begins", 0), 0u) << answer.message;
  ASSERT_TRUE(
    spin_until(
      20, [&] {
        const bool held = values_["slam_recalibration"] == "held";
        return held && values_["recalibration_corrections"] == "1";
      }));
  EXPECT_EQ(level_, diagnostic_msgs::msg::DiagnosticStatus::OK) << message_;
  EXPECT_EQ(said("slam: the walk is over (the calibration is corrected): ").size(), 1u);
  const auto goes_on = [&] {
      const auto & now = edges_[kOdomBase].back().translation;
      return std::hypot(now.x - before.x, now.y - before.y) > 0.2;
    };
  EXPECT_TRUE(spin_until(20, goes_on));
  expect_no_jump(0.3);

  const auto again = call("slam/recalibrate");
  EXPECT_TRUE(again.success) << again.message;
  EXPECT_EQ(again.message, "there is nothing to correct, the walk goes on");
  EXPECT_EQ(said("slam: the walk is over").size(), 1u);
}

TEST_F(SlamNode, a_recording_is_not_recalibrated) {
  NEEDS_A_LIBRARY();
  listen();
  run_node(slam());
  ASSERT_TRUE(spin_until(60, [&] {return !odometry_.empty();}));
  EXPECT_FALSE(call("slam/recalibrate").success);
  EXPECT_TRUE(spin_until(5, [&] {return values_["slam_recalibration"] == "off";}));
}

TEST_F(SlamNode, a_recording_is_paused_and_jumps) {
  listen();
  size_t pictures = 0;
  probe_->listen<sensor_msgs::msg::Image>(
    topic("left/image_rect"), 100, [&](const sensor_msgs::msg::Image &) {pictures++;});
  run_node({rclcpp::Parameter("stall_timeout_s", 1.0)});
  ASSERT_TRUE(spin_until(60, [&] {return pictures > 5 && values_["recording"] == "playing";}));
  call<Pause>("recording/pause");
  ASSERT_TRUE(spin_until(5, [&] {return values_["recording"] == "paused";}));
  pictures = 0;
  EXPECT_FALSE(spin_until(4, [&] {return pictures > 0;}));
  EXPECT_EQ(values_["state"], "STREAMING");
  EXPECT_EQ(message_, "the recording is paused");
  EXPECT_EQ(level_, diagnostic_msgs::msg::DiagnosticStatus::OK);

  // it stays paused where it jumps to, with the picture there
  ASSERT_EQ(values_["recording_frames"], "6");
  EXPECT_TRUE(seek(0.0));
  EXPECT_TRUE(spin_until(5, [&] {return values_["recording_frame"] == "1";}));
  EXPECT_TRUE(seek(std::stod(values_["recording_length_s"])));
  EXPECT_TRUE(spin_until(5, [&] {return values_["recording_frame"] == "6";}));
  EXPECT_EQ(pictures, 2u);
  EXPECT_EQ(values_["recording"], "paused");
  EXPECT_FALSE(seek(1000));
  EXPECT_FALSE(seek(-1));

  call<Resume>("recording/resume");
  EXPECT_TRUE(spin_until(10, [&] {return pictures > 10;}));
  EXPECT_TRUE(spin_until(5, [&] {return values_["recording"] == "playing";}));
}

TEST_F(SlamNode, a_jump_of_the_recording_begins_a_new_walk) {
  NEEDS_A_LIBRARY();
  listen();
  const std::string file = map_file("map to look for");
  run_node(slam({rclcpp::Parameter("slam_map_file", file)}));
  ASSERT_TRUE(spin_until(60, [&] {return !edges_[kMapOdom].empty();}));
  const double before = edges_[kOdomBase].back().translation.x;
  EXPECT_TRUE(seek(0.0));
  EXPECT_TRUE(
    spin_until(5, [&] {return !said("slam: the walk is over (the recording jumps): ").empty();}));
  // in the same saved map, where the place is looked for again; the odometry goes on
  EXPECT_TRUE(spin_until(5, [&] {return values_["slam"] == "LOOKING";}));
  EXPECT_TRUE(spin_until(30, [&] {return values_["slam"] == "TRACKING";}));
  EXPECT_GT(edges_[kOdomBase].back().translation.x, before);
  expect_no_jump(0.15);
  EXPECT_EQ(text_of(file), "map to look for");
}

}  // namespace
