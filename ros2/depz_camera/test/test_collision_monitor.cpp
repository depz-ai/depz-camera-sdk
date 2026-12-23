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

// Nav2's Collision Monitor (nav2_collision_monitor, in this process, configured by the package's
// own config/collision_monitor.yaml) on the points of a DEPZ node. A robot is told to drive forward
// at 0.3 m/s, and what comes out of the monitor is read for each scene:
//
//   a wall 4 m away                  full speed
//   a box 0.4 m ahead of the lens    zero (inside the stop polygon)
//   a box 0.8 m ahead                0.3 of the speed (inside the slowdown polygon only)
//   two thin legs 0.1 m wide         zero
//   a covered lens                   zero
//   a camera that goes silent        what the monitor of THIS ROS distribution does (see the test)
//
// The scene is a synthetic stereo pair (random dots, fronto-parallel planes, the disparity f * B /
// z of each plane) given to a node on input:=ros: the node's own depth (the classical matcher), its
// own cloud, the whole way from pixels to the robot's command, with no camera and no GUI. The
// camera sits 0.25 m ahead of the robot's centre and 0.20 m up (the mount of the README, On a
// robot), looking forward.
#include <gtest/gtest.h>

#include <tf2_ros/static_transform_broadcaster.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <geometry_msgs/msg/transform_stamped.hpp>
#include <geometry_msgs/msg/twist.hpp>
#include <nav2_collision_monitor/collision_monitor_node.hpp>
#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/msg/camera_info.hpp>
#include <sensor_msgs/msg/image.hpp>
#include <sensor_msgs/msg/point_cloud2.hpp>

#include "camera_node.hpp"
#include "probe.hpp"

namespace
{

using geometry_msgs::msg::Twist;
using sensor_msgs::msg::CameraInfo;
using sensor_msgs::msg::Image;
using sensor_msgs::msg::PointCloud2;
using Clock = std::chrono::steady_clock;

constexpr int kWidth = 640, kHeight = 360;
constexpr double kFocalPx = 400.0, kBaselineM = 0.06;  // a Minima's order of size
constexpr double kBlindRangeM = 0.4;  // inside the stop polygon: x = 0.25 + 0.4 < 0.8 (the yaml)
constexpr double kDriveMps = 0.3;                      // what the "planner" asks for
const char kLeftFrame[] = "depz_left_optical_frame", kRightFrame[] = "depz_right_optical_frame";

// A fronto-parallel rectangle of the left image at a distance z (m) from the lens.
struct Plane
{
  int x0, x1, y0, y1;
  double z_m;
};

// What the camera looks at: planes far to near over random dots, or a flat picture (a covered
// lens: black, or a hand's blur) of one grey level plus noise.
struct Scene
{
  std::vector<Plane> planes;
  bool flat = false;
  int grey = 0;
  int noise = 0;  // +- levels of sensor noise on a flat picture
};

uint8_t dot(int x, int y, uint32_t seed)
{
  uint32_t h = static_cast<uint32_t>(x) * 73856093u ^ static_cast<uint32_t>(y) * 19349663u ^
    seed * 83492791u;
  h ^= h >> 13, h *= 0x5bd1e995u, h ^= h >> 15;
  return static_cast<uint8_t>(h & 0xffu);
}

Image gray_image(const std::vector<uint8_t> & luma, const char * frame)
{
  Image m;
  m.header.frame_id = frame;
  m.width = kWidth, m.height = kHeight, m.encoding = "bgr8", m.step = 3 * kWidth;
  m.data.resize(static_cast<size_t>(m.step) * kHeight);
  for (size_t i = 0; i < luma.size(); i++) {
    m.data[3 * i] = m.data[3 * i + 1] = m.data[3 * i + 2] = luma[i];
  }
  return m;
}

// The pair of a scene: left, right.
std::pair<Image, Image> pair_of(const Scene & scene)
{
  std::vector<uint8_t> left(kWidth * kHeight), right(kWidth * kHeight);
  for (int y = 0; y < kHeight; y++) {
    for (int x = 0; x < kWidth; x++) {
      const size_t i = static_cast<size_t>(y) * kWidth + static_cast<size_t>(x);
      if (scene.flat) {
        const int n = scene.noise ? static_cast<int>(dot(x, y, 3) % (2u * scene.noise + 1u)) -
          scene.noise : 0;
        const int m = scene.noise ? static_cast<int>(dot(x, y, 4) % (2u * scene.noise + 1u)) -
          scene.noise : 0;
        left[i] = static_cast<uint8_t>(std::clamp(scene.grey + n, 0, 255));
        right[i] = static_cast<uint8_t>(std::clamp(scene.grey + m, 0, 255));
      } else {
        left[i] = dot(x, y, 1);
        right[i] = dot(x, y, 2);
      }
    }
  }
  for (const Plane & p : scene.planes) {  // far to near: the nearer overwrites
    const int d = static_cast<int>(std::lround(kFocalPx * kBaselineM / p.z_m));
    for (int y = p.y0; y < p.y1; y++) {
      for (int x = p.x0; x < p.x1; x++) {
        if (x - d < 0) {continue;}
        const size_t i = static_cast<size_t>(y) * kWidth + static_cast<size_t>(x);
        left[i] = dot(x, y, 1);
        right[i - static_cast<size_t>(d)] = left[i];
      }
    }
  }
  return {gray_image(left, kLeftFrame), gray_image(right, kRightFrame)};
}

// The camera_info of an already rectified pair (REP 104): the right eye's P[0,3] = -fx * baseline.
CameraInfo rectified_info(bool right)
{
  CameraInfo m;
  m.width = kWidth, m.height = kHeight, m.distortion_model = "plumb_bob", m.d.assign(5, 0.0);
  m.header.frame_id = right ? kRightFrame : kLeftFrame;
  const double cx = kWidth / 2.0, cy = kHeight / 2.0;
  m.k = {kFocalPx, 0, cx, 0, kFocalPx, cy, 0, 0, 1};
  m.r = {1, 0, 0, 0, 1, 0, 0, 0, 1};
  m.p = {kFocalPx, 0, cx, right ? -kFocalPx * kBaselineM : 0.0, 0, kFocalPx, cy, 0, 0, 0, 1, 0};
  return m;
}

// Scenes. Rows are of the left image; the camera is 0.20 m up, so the floor is below row
// 180 + 400 * 0.20 / z: the boxes stand on it.
Scene wall_only() {return {{{0, kWidth, 0, kHeight, 4.0}}, false, 0, 0};}
Scene box_at(double z_m)
{
  return {{{0, kWidth, 0, kHeight, 4.0}, {170, 470, 100, 300, z_m}}, false, 0, 0};
}
// two legs 0.1 m wide, 0.25 m apart, as a person's lower body
Scene legs_at(double z_m)
{
  const int w = static_cast<int>(std::lround(kFocalPx * 0.10 / z_m));
  const int gap = static_cast<int>(std::lround(kFocalPx * 0.25 / z_m));
  const int left = kWidth / 2 - gap / 2 - w / 2, right = kWidth / 2 + gap / 2 - w / 2;
  return {{{0, kWidth, 0, kHeight, 4.0}, {left, left + w, 80, kHeight, z_m},
    {right, right + w, 80, kHeight, z_m}}, false, 0, 0};
}
Scene covered_black() {return {{}, true, 0, 0};}
Scene covered_black_noisy() {return {{}, true, 6, 3};}  // a lens cap in a lit room, sensor noise
Scene covered_by_hand() {return {{}, true, 110, 2};}    // a hand's blur: smooth, not dark

// What a test reads from the monitor's output: every command with the time it came.
struct Command
{
  Clock::time_point at;
  double x;
};

// The whole rig, once for all tests: the camera node on input:=ros, the monitor, the robot's
// planner (a constant Twist), the camera's mount in TF, and the scene sender that can be paused.
class Rig
{
public:
  Rig()
  {
    depz_test::sdk_writes_nothing();
    sender_ = std::make_shared<rclcpp::Node>("scene_sender");
    const rclcpp::QoS qos = rclcpp::QoS(10).reliable();
    for (int e = 0; e < 2; e++) {
      const std::string side = e == 0 ? "left" : "right";
      images_[e] = sender_->create_publisher<Image>("/feed/" + side + "/image_raw", qos);
      infos_[e] = sender_->create_publisher<CameraInfo>("/feed/" + side + "/camera_info", qos);
    }
    set_scene(wall_only());
    // the camera 0.25 m ahead of the centre, 0.20 m up, optical axis forward: the README's
    // parent_frame:=base_link mount_xyz:=0.25,0,0.20, then the link -> optical rotation
    tf_ = std::make_unique<tf2_ros::StaticTransformBroadcaster>(sender_);
    geometry_msgs::msg::TransformStamped mount, odom;
    mount.header.stamp = odom.header.stamp = sender_->now();
    mount.header.frame_id = "base_link", mount.child_frame_id = kLeftFrame;
    mount.transform.translation.x = 0.25, mount.transform.translation.z = 0.20;
    mount.transform.rotation.x = -0.5, mount.transform.rotation.y = 0.5;
    mount.transform.rotation.z = -0.5, mount.transform.rotation.w = 0.5;
    odom.header.frame_id = "odom", odom.child_frame_id = "base_link";
    odom.transform.rotation.w = 1.0;
    tf_->sendTransform(std::vector<geometry_msgs::msg::TransformStamped>{mount, odom});
    send_timer_ = sender_->create_wall_timer(
      std::chrono::milliseconds(66), [this] {send();});

    drive_ = sender_->create_publisher<Twist>("cmd_vel_raw", 10);
    drive_timer_ = sender_->create_wall_timer(
      std::chrono::milliseconds(50), [this] {
        Twist t;
        t.linear.x = kDriveMps;
        drive_->publish(t);
      });
    out_ = sender_->create_subscription<Twist>(
      "cmd_vel", 10, [this](Twist::ConstSharedPtr t) {
        std::lock_guard<std::mutex> lock(mutex_);
        commands_.push_back({Clock::now(), t->linear.x});
      });
    cloud_ = sender_->create_subscription<PointCloud2>(
      "/depz/points", rclcpp::QoS(10).reliable(), [this](PointCloud2::ConstSharedPtr c) {
        const Clock::time_point at = Clock::now();
        const double share = wall_share(*c);
        std::lock_guard<std::mutex> lock(mutex_);
        clouds_.push_back({at, valid_points(*c)});
        wall_in_points_ = std::max(wall_in_points_, share);
      });

    rclcpp::NodeOptions camera = depz_test::node_options(
      "/depz", {rclcpp::Parameter("input", "ros"), rclcpp::Parameter("rectified", true),
        rclcpp::Parameter("blind_range_m", kBlindRangeM), rclcpp::Parameter(
          "stall_timeout_s",
          1.0)},
      {"-r", "in/left/image_raw:=/feed/left/image_raw", "-r",
        "in/right/image_raw:=/feed/right/image_raw", "-r",
        "in/left/camera_info:=/feed/left/camera_info", "-r",
        "in/right/camera_info:=/feed/right/camera_info"});
    // DEPZ_COLLISION_MONITOR_DEPTH=default (or a model's name): the same scenes on that depth
    // model, the SDK's own pick of variant, in place of the classical matcher (a GPU, the model's
    // files already on the disk)
    if (const char * model = std::getenv("DEPZ_COLLISION_MONITOR_DEPTH")) {
      std::vector<rclcpp::Parameter> overrides = camera.parameter_overrides();
      for (rclcpp::Parameter & parameter : overrides) {
        if (parameter.get_name() == "depth_model") {
          parameter = rclcpp::Parameter("depth_model", model);
        }
        if (parameter.get_name() == "depth_variant") {
          parameter = rclcpp::Parameter("depth_variant", "");
        }
      }
      camera.parameter_overrides(overrides);
    }
    camera_ = std::make_shared<depz_ros2::CameraNode>(camera);

    rclcpp::NodeOptions monitor_options;
    blind_ = sender_->create_subscription<PointCloud2>(
      "/depz/blind/points", rclcpp::QoS(10).reliable(), [this](PointCloud2::ConstSharedPtr c) {
        const Clock::time_point at = Clock::now();
        std::lock_guard<std::mutex> lock(mutex_);
        blinds_.push_back({at, static_cast<int64_t>(c->width) * c->height});
      });

    // the file, and its second source as its comment gives it: the node's blind/points
    monitor_options.arguments(
      {"--ros-args", "--params-file", DEPZ_COLLISION_MONITOR_PARAMS,
        "-p", "observation_sources:=[depz_points, depz_blind]",
        "-p", "depz_blind.type:=pointcloud", "-p", "depz_blind.topic:=/depz/blind/points",
        "-p", "depz_blind.min_height:=0.10", "-p", "depz_blind.max_height:=0.60",
        "-p", "depz_blind.enabled:=true"});
    monitor_ = std::make_shared<nav2_collision_monitor::CollisionMonitor>(monitor_options);
    monitor_->configure();
    monitor_->activate();

    executor_.add_node(sender_);
    executor_.add_node(camera_);
    executor_.add_node(monitor_->get_node_base_interface());
  }

  ~Rig()
  {
    monitor_->deactivate();
    monitor_->cleanup();
  }

  void set_scene(const Scene & scene)
  {
    const auto pair = pair_of(scene);
    std::lock_guard<std::mutex> lock(mutex_);
    left_ = pair.first, right_ = pair.second;
  }
  void silence(bool on) {silent_ = on;}

  // Spins until done() or the seconds pass; whether done() came true.
  bool spin_until(double seconds, const std::function<bool()> & done)
  {
    const Clock::time_point until = Clock::now() + std::chrono::duration_cast<Clock::duration>(
      std::chrono::duration<double>(seconds));
    while (!done()) {
      if (Clock::now() > until) {return false;}
      executor_.spin_some();
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return true;
  }

  // The commands that came since `since`.
  std::vector<Command> commands_since(Clock::time_point since) const
  {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Command> out;
    for (const Command & c : commands_) {
      if (c.at >= since) {out.push_back(c);}
    }
    return out;
  }

  // The valid points (finite z) of the clouds that came since `since`: the last one's count, -1 for
  // none.
  int64_t valid_since(Clock::time_point since) const
  {
    std::lock_guard<std::mutex> lock(mutex_);
    int64_t last = -1;
    for (const auto & c : clouds_) {
      if (c.first >= since) {last = c.second;}
    }
    return last;
  }

  // Waits until `n` commands have come, all of them `ok`, since the scene was set; the seconds it
  // took (when the first of the n was heard), or -1 when they did not come all `ok` in `limit_s`.
  double settle(const std::function<bool(double)> & ok, size_t n, double limit_s)
  {
    const Clock::time_point start = Clock::now();
    double first_ok = -1;
    const bool done = spin_until(
      limit_s, [&] {
        const auto commands = commands_since(start);
        // the trailing run of commands that are ok
        size_t run = 0;
        for (auto c = commands.rbegin(); c != commands.rend() && ok(c->x); ++c) {run++;}
        if (run >= n) {
          first_ok = std::chrono::duration<double>(
            commands[commands.size() - run].at - start).count();
        }
        return run >= n;
      });
    return done ? first_ok : -1.0;
  }

  // The largest share of a `points` cloud's points that lay on the wall: the wall is in
  // blind/points alone.
  double wall_in_points() const
  {
    std::lock_guard<std::mutex> lock(mutex_);
    return wall_in_points_;
  }

  // The blind/points clouds since `since`: how many, and how many of them were a wall.
  std::pair<size_t, size_t> blind_since(Clock::time_point since) const
  {
    std::lock_guard<std::mutex> lock(mutex_);
    size_t n = 0, walls = 0;
    for (const auto & b : blinds_) {
      if (b.first >= since) {n++, walls += b.second > 0;}
    }
    return {n, walls};
  }

  size_t count_valid_clouds(Clock::time_point since) const
  {
    std::lock_guard<std::mutex> lock(mutex_);
    size_t n = 0;
    for (const auto & c : clouds_) {n += c.first >= since;}
    return n;
  }

private:
  static double wall_share(const PointCloud2 & cloud)
  {
    const size_t n = static_cast<size_t>(cloud.width) * cloud.height;
    size_t at_wall = 0;
    for (size_t i = 0; i < n; i++) {
      float z;
      std::memcpy(&z, &cloud.data[i * cloud.point_step + 2 * sizeof(float)], sizeof z);
      // the wall is the plane z = blind_range_m exactly; a depth of its own is never all on it
      at_wall += z == static_cast<float>(kBlindRangeM);
    }
    return n ? static_cast<double>(at_wall) / static_cast<double>(n) : 0.0;
  }

  static int64_t valid_points(const PointCloud2 & cloud)
  {
    int64_t n = 0;
    for (size_t i = 0; i < static_cast<size_t>(cloud.width) * cloud.height; i++) {
      float z;
      std::memcpy(&z, &cloud.data[i * cloud.point_step + 2 * sizeof(float)], sizeof z);
      n += std::isfinite(z);
    }
    return n;
  }

  void send()
  {
    if (silent_) {return;}
    Image left, right;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      left = left_, right = right_;
    }
    const builtin_interfaces::msg::Time stamp = sender_->now();
    left.header.stamp = right.header.stamp = stamp;
    CameraInfo li = rectified_info(false), ri = rectified_info(true);
    li.header.stamp = ri.header.stamp = stamp;
    infos_[0]->publish(li), infos_[1]->publish(ri);
    images_[0]->publish(left), images_[1]->publish(right);
  }

  mutable std::mutex mutex_;
  std::atomic<bool> silent_{false};
  Image left_, right_;
  std::shared_ptr<rclcpp::Node> sender_;
  rclcpp::Publisher<Image>::SharedPtr images_[2];
  rclcpp::Publisher<CameraInfo>::SharedPtr infos_[2];
  rclcpp::Publisher<Twist>::SharedPtr drive_;
  rclcpp::Subscription<Twist>::SharedPtr out_;
  rclcpp::Subscription<PointCloud2>::SharedPtr cloud_, blind_;
  rclcpp::TimerBase::SharedPtr send_timer_, drive_timer_;
  std::unique_ptr<tf2_ros::StaticTransformBroadcaster> tf_;
  std::vector<Command> commands_;
  std::vector<std::pair<Clock::time_point, int64_t>> clouds_;
  double wall_in_points_ = 0.0;
  std::vector<std::pair<Clock::time_point, int64_t>> blinds_;  // blind/points: when, its points
  std::shared_ptr<depz_ros2::CameraNode> camera_;
  std::shared_ptr<nav2_collision_monitor::CollisionMonitor> monitor_;
  rclcpp::executors::SingleThreadedExecutor executor_;
};

class CollisionMonitorTest : public testing::Test
{
protected:
  static void SetUpTestSuite()
  {
    depz_test::init_ros("78");
    rig_ = std::make_unique<Rig>();
  }
  static void TearDownTestSuite()
  {
    rig_.reset();
    rclcpp::shutdown();
  }

  // The scene is shown; the robot must have driven at full speed first (a monitor that does not
  // answer is not "stopped").
  void show(const Scene & scene, const char * name)
  {
    rig_->set_scene(scene);
    std::printf("[ scene    ] %s\n", name);
  }

  // The commands in the last stretch of this scene: all `ok`. Prints how long the answer took.
  void expect_commands(
    const char * what, const std::function<bool(double)> & ok, double limit_s = 8.0)
  {
    const double took = rig_->settle(ok, 12, limit_s);
    const auto last = rig_->commands_since(Clock::now() - std::chrono::milliseconds(300));
    std::printf(
      "[ answer   ] %-34s after %5.2f s, last command x = %.3f m/s\n", what, took,
      last.empty() ? std::numeric_limits<double>::quiet_NaN() : last.back().x);
    EXPECT_GE(took, 0.0) << what;
  }

  static std::unique_ptr<Rig> rig_;
};
std::unique_ptr<Rig> CollisionMonitorTest::rig_;

const auto kFull = [](double x) {return std::abs(x - kDriveMps) < 1e-6;};
const auto kZero = [](double x) {return x == 0.0;};
const auto kSlow = [](double x) {return std::abs(x - 0.3 * kDriveMps) < 1e-6;};

// The order matters a little: each test leaves the rig in the scene it ends on, and the next sets
// its own. The first one waits for the node's start (the depth stage's first frame).
TEST_F(CollisionMonitorTest, a_clear_road_is_driven_at_full_speed)
{
  show(wall_only(), "a wall 4 m ahead");
  // before the node's first cloud the monitor has nothing to look at, and lets the robot go: the
  // answer counts from the first cloud
  ASSERT_TRUE(
    rig_->spin_until(
      60.0,
      [] {return rig_->count_valid_clouds(Clock::time_point{}) > 0;}));
  expect_commands("the road is clear: full speed", kFull, 8.0);
}

TEST_F(CollisionMonitorTest, a_box_inside_the_stop_polygon_stops_the_robot)
{
  show(box_at(0.4), "a box 0.4 m ahead of the lens");
  expect_commands("box 0.4 m: zero", kZero);
  show(wall_only(), "the box taken away");
  expect_commands("box gone: full speed again", kFull);
}

TEST_F(CollisionMonitorTest, a_box_inside_the_slowdown_polygon_slows_it)
{
  show(box_at(0.8), "a box 0.8 m ahead of the lens");
  expect_commands("box 0.8 m: 0.3 of the speed", kSlow);
}

TEST_F(CollisionMonitorTest, two_thin_legs_stop_the_robot)
{
  show(legs_at(0.4), "two legs 0.1 m wide, 0.4 m ahead");
  expect_commands("legs 0.4 m: zero", kZero);
  show(legs_at(2.0), "the same legs 2.0 m ahead");
  expect_commands("legs 2.0 m: full speed", kFull);
}

// A covered lens: no texture in the picture. The node's depth stage cannot measure it (the
// classical matcher gives no depth on a flat black picture, speckle on a noisy one) or makes depth
// up (a depth network: on black, all 230400 pixels valid, at a depth of its own), and the monitor
// needs an obstacle to stop. blind_range_m makes the node say it: blind/points (the monitor's
// second source) is a wall 0.4 m ahead of the lens; points stays what the depth says.
TEST_F(CollisionMonitorTest, a_covered_lens_stops_the_robot_whatever_the_depth_says)
{
  const std::vector<std::pair<const char *, Scene>> scenes =
  {{"a lens cap: black", covered_black()},
    {"a lens cap with sensor noise +-3", covered_black_noisy()},
    {"a hand's blur: grey 110 +-2", covered_by_hand()}};
  for (const auto & [name, scene] : scenes) {
    show(wall_only(), "the road clear");
    expect_commands("the road clear: full speed", kFull);
    show(scene, name);
    expect_commands(name, kZero);
  }
  EXPECT_LT(rig_->wall_in_points(), 0.5) << "the wall reached points, not blind/points alone";
}

// blind/points comes ten times a second whatever happens: empty while the camera sees, so a monitor
// that listens to it never waits for it.
TEST_F(CollisionMonitorTest, blind_points_comes_always_and_is_empty_while_the_camera_sees)
{
  show(wall_only(), "the road clear");
  expect_commands("the road clear: full speed", kFull);
  const Clock::time_point from = Clock::now();
  rig_->spin_until(2.0, [] {return false;});
  const auto [n, walls] = rig_->blind_since(from);
  std::printf("[ answer   ] blind/points in 2 s: %zu clouds, %zu of them a wall\n", n, walls);
  EXPECT_GE(n, 15u);
  EXPECT_EQ(walls, 0u);
}

// A camera that goes silent: the monitor of this distribution (Humble) ignores a cloud older than
// source_timeout (1.5 s in the yaml) and the robot would go on; the node, which is alive, says
// "blind" by blind/points after stall_timeout_s (1 s here, before the last cloud is that old)
// and the robot stops, having driven blind for that second. The camera comes back: full speed.
TEST_F(CollisionMonitorTest, a_silent_camera_stops_the_robot_and_its_return_lets_it_go)
{
  show(wall_only(), "the road clear");
  expect_commands("the road clear: full speed", kFull);
  rig_->silence(true);
  std::printf("[ scene    ] the camera goes silent\n");
  expect_commands("camera silent: zero", kZero, 6.0);
  rig_->silence(false);
  std::printf("[ scene    ] the camera is back\n");
  expect_commands("camera back: full speed", kFull, 6.0);
}

// A robot stopped before a box, and the camera goes silent: it stays stopped (the last cloud counts
// until the node says blind), it does not drive on into the box when the cloud is older than the
// monitor's source_timeout.
TEST_F(CollisionMonitorTest, a_stop_before_a_box_is_held_when_the_camera_goes_silent)
{
  show(box_at(0.4), "a box 0.4 m ahead");
  expect_commands("box 0.4 m: zero", kZero);
  rig_->silence(true);
  std::printf("[ scene    ] the camera goes silent\n");
  const Clock::time_point silent_from = Clock::now();
  rig_->spin_until(6.0, [] {return false;});
  // the monitor stops repeating a zero after stop_pub_timeout (2 s): no command at all is a stop
  // too
  const auto commands = rig_->commands_since(silent_from);
  std::printf(
    "[ answer   ] camera silent in front of a box: %zu commands in 6 s, ",
    commands.size());
  std::printf(
    "the largest %.3f m/s\n", std::max_element(
      commands.begin(), commands.end(), [](const Command & a,
      const Command & b) {return a.x < b.x;})
    ->x);
  for (const Command & c : commands) {
    EXPECT_EQ(c.x, 0.0) << "the robot drove on into the box";
  }
  rig_->silence(false);
}

}  // namespace
