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

#include "slam.hpp"

#include <tf2/LinearMath/Quaternion.h>
#include <tf2_ros/buffer.h>
#include <tf2_ros/transform_broadcaster.h>
#include <tf2_ros/transform_listener.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include <geometry_msgs/msg/pose_stamped.hpp>
#include <nav_msgs/msg/odometry.hpp>
#include <nav_msgs/msg/path.hpp>
#include <sensor_msgs/msg/point_cloud2.hpp>
#include <std_srvs/srv/trigger.hpp>

#include "slam_axes.hpp"
#include "slam_library.hpp"
#include "slam_pace.hpp"
#include "stream_report.hpp"

namespace depz_ros2
{
namespace
{

using Trigger = std_srvs::srv::Trigger;
using SteadyClock = std::chrono::steady_clock;
namespace fs = std::filesystem;

// How often the session is asked for a new pose: later than the pose by this much at most.
constexpr std::chrono::milliseconds kPoll(4);
// The path and the map's points are sent at most this often.
constexpr std::chrono::seconds kMapPeriod(1);
constexpr double kPathStepM = 0.02;  // between two poses of slam/path
// Two poses further apart than this have no speed between them.
constexpr double kSpeedGapS = 0.5;

// nav_msgs/Odometry has no way to leave the covariance out, and zeros would say "exact". -1 on the
// diagonal is sensor_msgs' sign for "not known" (Imu.msg).
template<class Covariance>
void not_known(Covariance & covariance)
{
  for (size_t k = 0; k < covariance.size(); k += 7) {
    covariance[k] = -1.0;
  }
}

const char * state_name(depz_slam_state s)
{
  switch (s) {
    case DEPZ_SLAM_WAITING: return "WAITING";
    case DEPZ_SLAM_LOOKING: return "LOOKING";
    case DEPZ_SLAM_TRACKING: return "TRACKING";
    case DEPZ_SLAM_LOST: return "LOST";
    case DEPZ_SLAM_NO_DEPTH: return "NO_DEPTH";
    case DEPZ_SLAM_STOPPED: return "STOPPED";
    default: return "FAILED";
  }
}

sensor_msgs::msg::PointCloud2 cloud_of(
  const std::vector<tf2::Vector3> & points, const Header & header)
{
  sensor_msgs::msg::PointCloud2 m;
  m.header = header;
  m.height = 1;
  m.width = static_cast<uint32_t>(points.size());
  for (const char * name : {"x", "y", "z"}) {
    sensor_msgs::msg::PointField f;
    f.name = name;
    f.offset = static_cast<uint32_t>(4 * m.fields.size());
    f.datatype = sensor_msgs::msg::PointField::FLOAT32;
    f.count = 1;
    m.fields.push_back(f);
  }
  m.point_step = 12;
  m.row_step = m.point_step * m.width;
  m.is_dense = true;
  m.data.resize(m.row_step);
  uint8_t * at = m.data.data();
  for (const tf2::Vector3 & p : points) {
    const float xyz[3] = {static_cast<float>(p.x()), static_cast<float>(p.y()),
      static_cast<float>(p.z())};
    std::memcpy(at, xyz, sizeof xyz);
    at += sizeof xyz;
  }
  return m;
}

class SessionSlam : public Slam
{
public:
  SessionSlam(
    rclcpp::Node & node, const NodeConfig & config,
    std::function<std::shared_ptr<Connection>()> connection);
  ~SessionSlam() override;

  void frame_out(const depz::Frame & frame, const rclcpp::Time & stamp) override;
  void report(StreamReport & out) const override;

private:
  using Session = std::shared_ptr<depz_slam_session>;

  // One session and what has been read of it.
  struct Walk
  {
    std::shared_ptr<Connection> connection;  // the session goes first: end_walk
    Session session;
    int64_t pts_us = -1, path_version = -1, map_version = -1;
    int64_t path_read = 0;  // poses of the path taken into path_
    bool placed = false;    // the place in the map was known once: the poses are in the map's axes
    std::optional<std::pair<int64_t, tf2::Transform>> before;  // the last pose and its time, ns
  };

  void run();
  void step();
  Session open(const Connection & connection, const std::string & map) const;
  void begin(const std::shared_ptr<Connection> & connection);
  void away();
  void end_walk();
  void failed(const std::string & why);
  bool find_eye();
  void place(const depz_slam_session_status_t & now);
  void read_path(const depz_slam_session_status_t & now);
  void read_points(const depz_slam_session_status_t & now);
  void check(depz_status status) const;
  rclcpp::Time stamp(int64_t time_ns) const;
  std::string map_file() const;
  void save(const Trigger::Request &, Trigger::Response & answer);
  void load(const Trigger::Request &, Trigger::Response & answer);
  void clear(const Trigger::Request &, Trigger::Response & answer);
  std::shared_ptr<Connection> new_walk(const std::string & map);

  rclcpp::Node & node_;
  const SlamConfig config_;
  const Frames frames_;
  const bool replay_;
  const std::function<std::shared_ptr<Connection>()> connection_;
  const SlamLibrary library_;
  const std::string base_frame_;
  const std::string kept_map_;  // the map of a camera that went, for when it is back

  rclcpp::Publisher<nav_msgs::msg::Odometry>::SharedPtr odometry_;
  rclcpp::Publisher<geometry_msgs::msg::PoseStamped>::SharedPtr pose_;
  rclcpp::Publisher<nav_msgs::msg::Path>::SharedPtr path_publisher_;
  rclcpp::Publisher<sensor_msgs::msg::PointCloud2>::SharedPtr points_publisher_;
  rclcpp::Service<Trigger>::SharedPtr save_service_, load_service_, clear_service_;
  std::unique_ptr<tf2_ros::TransformBroadcaster> tf_;
  // slam_base_frame:= a frame the node does not place itself: asked of /tf
  std::unique_ptr<tf2_ros::Buffer> tf_buffer_;
  std::unique_ptr<tf2_ros::TransformListener> tf_listener_;

  // stamp of a frame - its time in the SDK, ns
  std::atomic<int64_t> to_stamp_{0};
  std::atomic<bool> stamped_{false};

  mutable std::mutex m_;  // everything below
  Walk walk_;
  std::optional<tf2::Transform> eye_;         // the left eye in the base
  // where the walk began in the odom frame: a camera that comes back goes on where it went
  tf2::Transform start_ = tf2::Transform::getIdentity();
  tf2::Transform base_in_odom_ = tf2::Transform::getIdentity();
  nav_msgs::msg::Path path_;
  // slam/clear_map: the file's map is not this walk's, also after an unplug, until it is saved or
  // loaded
  bool cleared_ = false;
  SlamPace pace_;
  bool path_changed_ = false, points_changed_ = false;
  SteadyClock::time_point sent_at_{};
  std::string error_;
  depz_slam_session_status_t last_{};

  std::mutex wake_m_;
  std::condition_variable wake_;
  bool running_ = true;
  std::thread thread_;  // last
};

std::string file_name(const rclcpp::Node & node)
{
  std::string name = node.get_fully_qualified_name();
  std::replace(name.begin(), name.end(), '/', '_');
  return "depz_slam" + name + "_" + std::to_string(getpid()) + ".map";
}

SessionSlam::SessionSlam(
  rclcpp::Node & node, const NodeConfig & config,
  std::function<std::shared_ptr<Connection>()> connection)
: node_(node),
  config_(config.slam),
  frames_(config.frames),
  replay_(config.replay()),
  connection_(std::move(connection)),
  library_(config.slam.library),
  base_frame_(
    !config.slam.base_frame.empty() ? config.slam.base_frame :
    !config.mount.parent.empty() ? config.mount.parent : config.frames.link),
  kept_map_((fs::temp_directory_path() / file_name(node)).string())
{
  // Where the eye is in the base, where the node says so itself (send_frames of
  // frame_publisher.cpp); any other base is the URDF's.
  if (base_frame_ == config.frames.link) {
    eye_ = optical_in_link();
  } else if (base_frame_ == config.mount.parent) {
    tf2::Quaternion turn;
    turn.setRPY(config.mount.rpy[0], config.mount.rpy[1], config.mount.rpy[2]);
    eye_ = tf2::Transform(
      turn, tf2::Vector3(config.mount.xyz[0], config.mount.xyz[1], config.mount.xyz[2])) *
      optical_in_link();
  } else {
    tf_buffer_ = std::make_unique<tf2_ros::Buffer>(node.get_clock());
    tf_listener_ = std::make_unique<tf2_ros::TransformListener>(*tf_buffer_);
  }

  rclcpp::PublisherOptions overridable;
  overridable.qos_overriding_options = rclcpp::QosOverridingOptions::with_default_policies();
  const rclcpp::QoS latched = rclcpp::QoS(1).reliable().transient_local();
  odometry_ = node.create_publisher<nav_msgs::msg::Odometry>("slam/odom", 10, overridable);
  pose_ = node.create_publisher<geometry_msgs::msg::PoseStamped>("slam/pose", 10, overridable);
  path_publisher_ = node.create_publisher<nav_msgs::msg::Path>("slam/path", latched, overridable);
  points_publisher_ =
    node.create_publisher<sensor_msgs::msg::PointCloud2>("slam/points", latched, overridable);
  if (config_.publish_tf) {tf_ = std::make_unique<tf2_ros::TransformBroadcaster>(node);}
  save_service_ = node.create_service<Trigger>(
    "slam/save_map",
    [this](const std::shared_ptr<Trigger::Request> asked, std::shared_ptr<Trigger::Response> out) {
      save(*asked, *out);
    });
  load_service_ = node.create_service<Trigger>(
    "slam/load_map",
    [this](const std::shared_ptr<Trigger::Request> asked, std::shared_ptr<Trigger::Response> out) {
      load(*asked, *out);
    });
  clear_service_ = node.create_service<Trigger>(
    "slam/clear_map",
    [this](const std::shared_ptr<Trigger::Request> asked, std::shared_ptr<Trigger::Response> out) {
      clear(*asked, *out);
    });
  RCLCPP_INFO(
    node.get_logger(), "slam: on, %s -> %s -> %s%s", config_.map_frame.c_str(),
    config_.odom_frame.c_str(), base_frame_.c_str(), config_.publish_tf ? "" : ", not on /tf");
  thread_ = std::thread([this] {run();});
}

SessionSlam::~SessionSlam()
{
  {
    std::lock_guard<std::mutex> lock(wake_m_);
    running_ = false;
  }
  wake_.notify_all();
  thread_.join();
  end_walk();
  std::error_code none;
  fs::remove(kept_map_, none);
}

void SessionSlam::check(depz_status status) const
{
  if (status != DEPZ_OK) {throw depz::DepzError::last(status);}
}

std::string SessionSlam::map_file() const
{
  return node_.get_parameter("slam_map_file").as_string();
}

// The capture thread's. A frame's time in the SDK is the middle of its exposure, or its pts for a
// frame without timing (depz_slam_session_status_t.time_ns).
void SessionSlam::frame_out(const depz::Frame & frame, const rclcpp::Time & when)
{
  int64_t time_ns = 1000 * frame.info().pts_us;
  try {
    time_ns = frame.timing().mid_exposure_ns;
  } catch (const depz::DepzError &) {  // a frame without timing
  }
  to_stamp_ = when.nanoseconds() - time_ns;
  stamped_ = true;
}

rclcpp::Time SessionSlam::stamp(int64_t time_ns) const
{
  return rclcpp::Time(time_ns + to_stamp_, node_.get_clock()->get_clock_type());
}

// ---- the thread ---------------------------------------------------------------

void SessionSlam::run()
{
  std::unique_lock<std::mutex> lock(wake_m_);
  while (!wake_.wait_for(lock, kPoll, [this] {return !running_;})) {
    lock.unlock();
    try {
      step();
    } catch (const std::exception & e) {
      std::lock_guard<std::mutex> hold(m_);
      failed(e.what());
    }
    lock.lock();
  }
}

void SessionSlam::step()
{
  const std::shared_ptr<Connection> connection = connection_();
  std::lock_guard<std::mutex> hold(m_);
  if (connection != walk_.connection && (connection || !replay_)) {  // an ended recording's stays
    if (walk_.connection) {away();}
    if (connection) {begin(connection);}
  }
  if (!walk_.session) {return;}
  auto now = depz_slam_session_status_t{};
  now.struct_size = sizeof now;
  check(library_.status(walk_.session.get(), &now));
  last_ = now;
  const SteadyClock::time_point at = SteadyClock::now();
  pace_.take(now.frames_taken, now.frames_skipped, at);
  if (const std::optional<SlamPace::News> news = pace_.news(at)) {
    if (news->warning) {
      RCLCPP_WARN(node_.get_logger(), "%s", news->text.c_str());
    } else {
      RCLCPP_INFO(node_.get_logger(), "%s", news->text.c_str());
    }
  }
  if (now.state == DEPZ_SLAM_FAILED) {check(library_.check(walk_.session.get()));}
  if (!stamped_ || !find_eye()) {return;}
  if (now.pts_us != walk_.pts_us) {
    walk_.pts_us = now.pts_us;
    place(now);
  }
  if (SteadyClock::now() - sent_at_ < kMapPeriod) {return;}
  sent_at_ = SteadyClock::now();
  read_path(now);
  read_points(now);
}

// A session of the connection's source, in the calibration its pipeline rectifies with now: a
// file's (calibration:=), or the camera's with the latest correction.
SessionSlam::Session SessionSlam::open(
  const Connection & connection, const std::string & map) const
{
  depz_slam_session_options_t options;
  depz_slam_session_options_init(&options);
  if (!map.empty()) {options.map_path = map.c_str();}
  depz::Calibration calibration;
  depz_calibration * active = nullptr;
  if (depz_pipeline_calibration(connection.pipeline.get(), &active) == DEPZ_OK) {
    calibration = depz::Calibration(active);
    options.calibration = calibration.get();
  }
  depz_slam_session * session = nullptr;
  check(library_.create(connection.source.get(), &options, &session));
  return Session(session, library_.release);
}

// The camera is there (again). The map: that of the camera that went, else the file's, if there is
// one, else a new one.
void SessionSlam::begin(const std::shared_ptr<Connection> & connection)
{
  end_walk();
  walk_.connection = connection;
  start_ = base_in_odom_;
  std::string map = cleared_ ? "" : map_file();
  std::error_code none;
  if (fs::exists(kept_map_, none)) {
    map = kept_map_;
  } else if (!fs::exists(map, none)) {
    map.clear();
  }
  try {
    walk_.session = open(*connection, map);
    if (!map.empty()) {
      RCLCPP_INFO(
        node_.get_logger(), "slam: goes on in the map %s once the camera recognises it",
        map == kept_map_ ? "it had" : map.c_str());
    }
  } catch (const depz::DepzError & e) {
    fs::remove(kept_map_, none);
    if (map.empty()) {throw;}
    // a robot that would silently begin a second map in place of its own is worse than one without
    throw std::runtime_error("the map " + map + " cannot be used: " + e.what());
  }
  error_.clear();
  path_ = nav_msgs::msg::Path();
}

// The camera went: the session and the connection hold it open, and it is looked for again, so they
// end here. Its map is kept for the next one. A walk that did not find its place in the map it was
// given has only itself to save: the map stays the one it was.
void SessionSlam::away()
{
  depz_status saved = DEPZ_OK;
  if (walk_.session && walk_.placed) {
    saved = library_.save_map(walk_.session.get(), kept_map_.c_str());
  }
  if (saved != DEPZ_OK) {
    RCLCPP_WARN(
      node_.get_logger(), "slam: the map is not kept over the loss of the camera: %s",
      depz::DepzError::last(saved).what());
    std::error_code none;
    fs::remove(kept_map_, none);
  }
  end_walk();
}

void SessionSlam::end_walk()
{
  walk_.session.reset();
  walk_ = Walk{};
  pace_.begin();
}

// Said once; the next connection tries again.
void SessionSlam::failed(const std::string & why)
{
  walk_.session.reset();
  pace_.begin();
  last_ = depz_slam_session_status_t{};
  last_.state = DEPZ_SLAM_FAILED;
  if (error_ == why) {return;}
  error_ = why;
  RCLCPP_ERROR(node_.get_logger(), "slam: stopped: %s", why.c_str());
}

// The left eye in the base, from the robot's own description.
bool SessionSlam::find_eye()
{
  if (eye_) {return true;}
  try {
    const geometry_msgs::msg::Transform t =
      tf_buffer_->lookupTransform(base_frame_, frames_.left, tf2::TimePointZero).transform;
    eye_ = tf2::Transform(
      tf2::Quaternion(t.rotation.x, t.rotation.y, t.rotation.z, t.rotation.w),
      tf2::Vector3(t.translation.x, t.translation.y, t.translation.z));
    tf_listener_.reset();
    return true;
  } catch (const tf2::TransformException & e) {
    RCLCPP_WARN_THROTTLE(
      node_.get_logger(), *node_.get_clock(), 5000, "slam: waiting for %s -> %s on /tf: %s",
      base_frame_.c_str(), frames_.left.c_str(), e.what());
    return false;
  }
}

// A new pose: the odometry and the transforms. Nothing while the camera is lost or without depth:
// its pose is a guess or stands still, and an old transform says so better than a wrong one.
void SessionSlam::place(const depz_slam_session_status_t & now)
{
  if (now.state != DEPZ_SLAM_TRACKING && now.state != DEPZ_SLAM_LOOKING) {
    walk_.before.reset();
    return;
  }
  double tracked[16];
  size_t count = 0;
  check(
    library_.path(
      walk_.session.get(), DEPZ_SLAM_PATH_TRACKED, static_cast<size_t>(now.path_count - 1),
      tracked, nullptr, 1, &count));
  if (count == 0) {return;}
  const tf2::Transform base = start_ * base_in_start(tracked, *eye_);
  base_in_odom_ = base;
  const rclcpp::Time when = stamp(now.time_ns);

  if (walk_.before) {
    const double seconds = 1e-9 * static_cast<double>(now.time_ns - walk_.before->first);
    if (seconds > 0 && seconds < kSpeedGapS) {
      auto odometry = std::make_unique<nav_msgs::msg::Odometry>();
      odometry->header.stamp = when;
      odometry->header.frame_id = config_.odom_frame;
      odometry->child_frame_id = base_frame_;
      odometry->pose.pose = pose_message(base);
      odometry->twist.twist = speed_between(walk_.before->second, base, seconds);
      not_known(odometry->pose.covariance);
      not_known(odometry->twist.covariance);
      odometry_->publish(std::move(odometry));
    }
  }
  walk_.before = {now.time_ns, base};

  std::vector<geometry_msgs::msg::TransformStamped> transforms(1);
  transforms[0].header.stamp = when;
  transforms[0].header.frame_id = config_.odom_frame;
  transforms[0].child_frame_id = base_frame_;
  transforms[0].transform = transform_message(base);
  if (now.state == DEPZ_SLAM_TRACKING) {  // LOOKING: where the map is, is not known yet
    walk_.placed = true;
    const tf2::Transform in_map = base_in_start(now.camera_from_world, *eye_);
    auto pose = std::make_unique<geometry_msgs::msg::PoseStamped>();
    pose->header.stamp = when;
    pose->header.frame_id = config_.map_frame;
    pose->pose = pose_message(in_map);
    pose_->publish(std::move(pose));
    geometry_msgs::msg::TransformStamped map;
    map.header.stamp = when;
    map.header.frame_id = config_.map_frame;
    map.child_frame_id = config_.odom_frame;
    map.transform = transform_message(in_map * base.inverse());
    transforms.push_back(map);
  }
  if (tf_) {tf_->sendTransform(transforms);}
}

// The path in the map frame, a pose every kPathStepM: read again from its start when earlier poses
// moved.
void SessionSlam::read_path(const depz_slam_session_status_t & now)
{
  if (!walk_.placed) {return;}
  if (now.path_version != walk_.path_version) {
    walk_.path_version = now.path_version;
    walk_.path_read = 0;
    path_.poses.clear();
    path_changed_ = true;
  }
  constexpr size_t kChunk = 1024;
  std::vector<double> poses(16 * kChunk);
  std::vector<int64_t> times(kChunk);
  for (size_t count = kChunk; count == kChunk; ) {
    check(
      library_.path(
        walk_.session.get(), DEPZ_SLAM_PATH_CORRECTED, static_cast<size_t>(walk_.path_read),
        poses.data(), times.data(), kChunk, &count));
    for (size_t n = 0; n < count; n++) {
      const tf2::Transform at = base_in_start(&poses[16 * n], *eye_);
      if (!path_.poses.empty()) {
        const auto & last = path_.poses.back().pose.position;
        if (at.getOrigin().distance(tf2::Vector3(last.x, last.y, last.z)) < kPathStepM) {continue;}
      }
      geometry_msgs::msg::PoseStamped pose;
      pose.header.stamp = stamp(times[n]);
      pose.header.frame_id = config_.map_frame;
      pose.pose = pose_message(at);
      path_.poses.push_back(pose);
      path_changed_ = true;
    }
    walk_.path_read += static_cast<int64_t>(count);
  }
  if (!path_changed_) {return;}
  path_.header.stamp = stamp(now.time_ns);
  path_.header.frame_id = config_.map_frame;
  path_publisher_->publish(path_);
  path_changed_ = false;
}

void SessionSlam::read_points(const depz_slam_session_status_t & now)
{
  if (now.map_version == walk_.map_version) {return;}
  std::vector<float> xyz(3 * static_cast<size_t>(now.map_points_count));
  size_t count = 0;
  check(library_.map_points(walk_.session.get(), xyz.data(), xyz.size() / 3, &count));
  std::vector<tf2::Vector3> points;
  points.reserve(count);
  for (size_t n = 0; n < count; n++) {
    points.push_back(*eye_ * tf2::Vector3(xyz[3 * n], xyz[3 * n + 1], xyz[3 * n + 2]));
  }
  Header header;
  header.stamp = stamp(now.time_ns);
  header.frame_id = config_.map_frame;
  points_publisher_->publish(cloud_of(points, header));
  walk_.map_version = now.map_version;
}

// ---- the executor's threads ---------------------------------------------------

void SessionSlam::save(const Trigger::Request &, Trigger::Response & answer)
{
  const std::string file = map_file();
  std::shared_ptr<Connection> connection;
  Session session;  // not under the lock: writing a large map takes a while, the poses go on
  bool placed = false, blind = false;
  {
    std::lock_guard<std::mutex> hold(m_);
    connection = walk_.connection;
    session = walk_.session;
    placed = walk_.placed;
    blind = last_.state == DEPZ_SLAM_NO_DEPTH;
  }
  if (file.empty()) {
    answer.message = "no file: set the parameter slam_map_file";
  } else if (!session) {
    answer.message = "there is no map: the camera is away or SLAM has stopped";
  } else if (!placed && blind) {
    answer.message = "not saved: the two eyes find no common points, there is no depth";
  } else if (!placed) {  // it would hold this walk alone, in place of the map that was loaded
    answer.message = "not saved: the camera has not found its place in the map yet";
  } else if (const depz_status s = library_.save_map(session.get(), file.c_str()); s != DEPZ_OK) {
    answer.message = depz::DepzError::last(s).what();
  } else {
    answer.success = true;
    answer.message = "saved to " + file;
    std::lock_guard<std::mutex> hold(m_);
    if (walk_.session == session) {cleared_ = false;}  // the file's map is this walk's now
  }
  RCLCPP_INFO(node_.get_logger(), "slam: save_map: %s", answer.message.c_str());
}

// A new walk in the map of a file, or in an empty one (""): the odometry goes on where it is. Under
// m_. Throws DepzError, and then the walk that was goes on. None: the camera is away.
std::shared_ptr<Connection> SessionSlam::new_walk(const std::string & map)
{
  const std::shared_ptr<Connection> connection = connection_();
  if (!connection) {return nullptr;}
  Session session = open(*connection, map);
  end_walk();
  walk_.session = std::move(session);
  walk_.connection = connection;
  start_ = base_in_odom_;
  path_ = nav_msgs::msg::Path();
  error_.clear();
  cleared_ = map.empty();
  std::error_code none;
  fs::remove(kept_map_, none);
  return connection;
}

// A new walk in the file's map; the one that was goes on when the file cannot be used.
void SessionSlam::load(const Trigger::Request &, Trigger::Response & answer)
{
  const std::string file = map_file();
  std::lock_guard<std::mutex> hold(m_);
  if (file.empty()) {
    answer.message = "no file: set the parameter slam_map_file";
  } else {
    try {
      answer.success = new_walk(file) != nullptr;
      answer.message = answer.success ?
        "loaded " + file + ", the camera looks for its place in it" : "the camera is away";
    } catch (const depz::DepzError & e) {
      answer.message = e.what();
    }
  }
  RCLCPP_INFO(node_.get_logger(), "slam: load_map: %s", answer.message.c_str());
}

// An empty map from where the camera is. The latched topics are emptied too: a program that comes
// later would get the old map from them.
void SessionSlam::clear(const Trigger::Request &, Trigger::Response & answer)
{
  std::lock_guard<std::mutex> hold(m_);
  try {
    answer.success = new_walk("") != nullptr;
    answer.message = answer.success ? "the map is empty, a new one begins here" :
      "the camera is away";
  } catch (const depz::DepzError & e) {
    answer.message = e.what();
  }
  if (answer.success) {
    Header header;
    header.stamp = node_.now();
    header.frame_id = config_.map_frame;
    path_.header = header;
    path_publisher_->publish(path_);
    points_publisher_->publish(cloud_of({}, header));
  }
  RCLCPP_INFO(node_.get_logger(), "slam: clear_map: %s", answer.message.c_str());
}

void SessionSlam::report(StreamReport & to) const
{
  std::lock_guard<std::mutex> hold(m_);
  std::vector<std::pair<std::string, std::string>> & out = to.slam;
  out.emplace_back("slam", state_name(last_.state));
  out.emplace_back("slam_agreed_points", std::to_string(last_.agreed_points));
  out.emplace_back("slam_map_points", std::to_string(last_.map_points_count));
  out.emplace_back("slam_frames_skipped", std::to_string(last_.frames_skipped));
  out.emplace_back("slam_frames_at_start", std::to_string(last_.frames_at_start));
  out.emplace_back(
    "slam_skipped_share", pace_.share() ? number("%.0f", 100 * *pace_.share()) : "");
  out.emplace_back("slam_frame_ms", number("%.1f", last_.frame_ms));
  out.emplace_back("slam_nearest_m", number("%.2f", last_.nearest_m));
  if (!error_.empty()) {out.emplace_back("slam_error", error_);}
  to.slam_trouble = pace_.trouble();
}

}  // namespace

std::unique_ptr<Slam> start_slam(
  rclcpp::Node & node, const NodeConfig & config,
  std::function<std::shared_ptr<Connection>()> connection)
{
  return std::make_unique<SessionSlam>(node, config, std::move(connection));
}

}  // namespace depz_ros2
