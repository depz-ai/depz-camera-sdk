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

#include "node_config.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <depz/depz.hpp>

namespace depz_ros2
{
namespace
{

// The node's parameters, each one read-only: it cannot change while the node runs.
struct Parameters
{
  rclcpp::Node & node;

  template<class T>
  T fixed(const std::string & name, const T & value) const
  {
    rcl_interfaces::msg::ParameterDescriptor d;
    d.read_only = true;
    return node.declare_parameter<T>(name, value, d);
  }
};

template<>
// -p stall_timeout_s:=3 as well as 3.0
double Parameters::fixed<double>(const std::string & name, const double & value) const
{
  rcl_interfaces::msg::ParameterDescriptor d;
  d.read_only = true;
  d.dynamic_typing = true;
  const rclcpp::ParameterValue v = node.declare_parameter(name, rclcpp::ParameterValue(value), d);
  return v.get_type() == rclcpp::ParameterType::PARAMETER_INTEGER ?
         static_cast<double>(v.get<int64_t>()) : v.get<double>();
}

template<>
std::vector<double> Parameters::fixed<std::vector<double>>(
  const std::string & name,
  // [1, 0, 0] as well as [1.0, 0.0, 0.0]
  const std::vector<double> & value) const
{
  rcl_interfaces::msg::ParameterDescriptor d;
  d.read_only = true;
  d.dynamic_typing = true;
  const rclcpp::ParameterValue v = node.declare_parameter(name, rclcpp::ParameterValue(value), d);
  if (v.get_type() != rclcpp::ParameterType::PARAMETER_INTEGER_ARRAY) {
    return v.get<std::vector<double>>();
  }
  const std::vector<int64_t> whole = v.get<std::vector<int64_t>>();
  return {whole.begin(), whole.end()};
}

// ROS reads a value on the command line as YAML, where off, no and false are a boolean, not text.
// For recalibration that is its off; any other value that is no text is refused in words that say
// how to write it.
template<>
std::string Parameters::fixed<std::string>(
  const std::string & name, const std::string & value) const
{
  rcl_interfaces::msg::ParameterDescriptor d;
  d.read_only = true;
  d.dynamic_typing = true;
  const rclcpp::ParameterValue v = node.declare_parameter(name, rclcpp::ParameterValue(value), d);
  if (v.get_type() == rclcpp::ParameterType::PARAMETER_STRING) {return v.get<std::string>();}
  const bool boolean = v.get_type() == rclcpp::ParameterType::PARAMETER_BOOL;
  if (boolean && !v.get<bool>() && name == "recalibration") {return "off";}
  throw std::runtime_error(
          name + " is text, and ROS read its value as " + rclcpp::to_string(v) +
          (boolean ? " (YAML: on, yes, true and off, no, false are booleans)" : "") +
          ": write it in two pairs of quotes, -p " + name + ":=\"'...'\"");
}

// "/minima" -> "minima", "/a/b" -> "a_b", "/" -> "depz": the prefix of every frame name when none
// is asked.
std::string prefix_of(const std::string & ns)
{
  std::string p;
  for (char c : ns) {
    p += c == '/' ? (p.empty() || p.back() == '_' ? '\0' : '_') : c;
  }
  p.erase(std::remove(p.begin(), p.end(), '\0'), p.end());
  while (!p.empty() && p.back() == '_') {p.pop_back();}
  return p.empty() ? "depz" : p;
}

// The threads of the depth model beside SLAM on this computer; 0: the engine's own number.
int depth_threads_beside_slam()
{
  static const std::pair<std::string, int> kBoards[] = {
#include "depth_threads.inc"
  };
  const std::string board = depz::board_info().board;
  for (const auto & [id, threads] : kBoards) {
    if (id == board) {return threads;}
  }
  return 0;
}

// The three numbers of a mount_xyz or mount_rpy.
std::array<double, 3> triple(const char * name, const std::vector<double> & v)
{
  if (v.size() != 3) {
    throw std::runtime_error(
            std::string(name) + " is three numbers, not " + std::to_string(
              v.size()));
  }
  return {v[0], v[1], v[2]};
}

}  // namespace

NodeConfig read_config(rclcpp::Node & node)
{
  const Parameters p{node};
  NodeConfig c;
  // "camera": serial or recording; "ros": a pair from ROS
  const std::string input = p.fixed<std::string>("input", "camera");
  // input:=ros: the images are rectified already
  c.ros.rectified = p.fixed<bool>("rectified", false);
  // input:=ros: stamps within sync_slop, not equal
  c.ros.approx_sync = p.fixed<bool>("approx_sync", false);
  c.ros.sync_slop_s = p.fixed<double>("sync_slop", 0.01);             // s
  // input:=ros: reliable, not best-effort, subscriptions
  c.ros.reliable = p.fixed<bool>("input_reliable", false);
  c.serial = p.fixed<std::string>("serial", "");
  c.recording = p.fixed<std::string>("recording", "");
  c.loop = p.fixed<bool>("loop", true);
  c.camera_clock = p.fixed<bool>("camera_clock", true);
  c.frame_rate = p.fixed<double>("frame_rate", 0.0);
  // off, memory (the default: nothing stored), store
  c.recalibration = p.fixed<std::string>("recalibration", "memory");
  // store: the correction's copy on the website too
  c.recalibration_web_copy = p.fixed<bool>("recalibration_web_copy", true);
  // a file with the camera's calibration, in place of the one the camera stores ("": the camera's)
  c.calibration_file = p.fixed<std::string>("calibration", "");
  Reliability & r = c.reliability;
  r.reconnect_period_s = p.fixed<double>("reconnect_period_s", 1.0);
  r.reconnect_timeout_s = p.fixed<double>("reconnect_timeout_s", 0.0);
  r.stall_timeout_s = p.fixed<double>("stall_timeout_s", 3.0);
  r.exit_on_failure = p.fixed<bool>("exit_on_failure", true);
  // 1, 2 or 4: every n-th pixel of every n-th row
  c.cloud.decimation = static_cast<int>(p.fixed<int64_t>("cloud_decimation", 1));
  c.cloud_max_rate_hz = p.fixed<double>("cloud_max_rate_hz", 0.0);
  c.blind_range_m = p.fixed<double>("blind_range_m", 0.0);
  c.blind_texture = p.fixed<double>("blind_texture", 4.0);
  c.cloud.min_range_m = p.fixed<double>("cloud_min_range_m", 0.0);  // by z; 0: no bound
  c.cloud.max_range_m = p.fixed<double>("cloud_max_range_m", 0.0);
  c.cloud.color = p.fixed<bool>("cloud_color", true);
  c.cloud.time = p.fixed<bool>("cloud_time", false);
  std::string prefix = p.fixed<std::string>("frame_prefix", "");  // "": the namespace
  c.publish_tf = p.fixed<bool>("publish_tf", true);
  // "": <prefix>_link is a root, nobody places it
  c.mount.parent = p.fixed<std::string>("parent_frame", "");
  // m, in parent_frame
  c.mount.xyz = triple("mount_xyz", p.fixed<std::vector<double>>("mount_xyz", {0.0, 0.0, 0.0}));
  // rad, roll pitch yaw
  c.mount.rpy = triple("mount_rpy", p.fixed<std::vector<double>>("mount_rpy", {0.0, 0.0, 0.0}));
  // "default": the SDK's; "none": no depth
  c.depth.model = p.fixed<std::string>("depth_model", "default");
  c.depth.variant = p.fixed<std::string>("depth_variant", "");     // "": the SDK's
  c.depth.engine = p.fixed<std::string>("depth_engine", "");       // "": the SDK picks
  // 0: not given
  const int64_t depth_threads = p.fixed<int64_t>("depth_threads", 0);
  c.slam.on = p.fixed<bool>("slam", false);
  c.slam.library = p.fixed<std::string>("slam_library", "");
  c.slam.map_frame = p.fixed<std::string>("slam_map_frame", "map");
  c.slam.odom_frame = p.fixed<std::string>("slam_odom_frame", "odom");
  c.slam.base_frame = p.fixed<std::string>("slam_base_frame", "");
  c.slam.publish_tf = p.fixed<bool>("slam_publish_tf", true);
  // the one that may change: slam/save_map and slam/load_map take the file it names then
  node.declare_parameter<std::string>("slam_map_file", "");

  if (prefix.empty()) {prefix = prefix_of(node.get_namespace());}
  c.frames = {prefix + "_link", prefix + "_left_optical_frame", prefix + "_right_optical_frame"};
  if (input != "camera" && input != "ros") {
    throw std::runtime_error("input is camera or ros, not '" + input + "'");
  }
  c.from_ros = input == "ros";
  if (depth_threads < 0 || depth_threads > 1024) {
    throw std::runtime_error(
            "depth_threads is 0 (not given) or 1 to 1024, not " + std::to_string(depth_threads));
  }
  c.depth.threads = static_cast<int>(depth_threads);
  if (c.depth.threads == 0 && c.slam.on) {c.depth.threads = depth_threads_beside_slam();}
  if (!(r.reconnect_period_s > 0.0 && r.stall_timeout_s > 0.0 && r.reconnect_timeout_s >= 0.0)) {
    throw std::runtime_error(
            "reconnect_period_s and stall_timeout_s are above 0; "
            "reconnect_timeout_s is 0 (for ever) or more");
  }
  if (c.cloud.decimation != 1 && c.cloud.decimation != 2 && c.cloud.decimation != 4) {
    throw std::runtime_error(
            "cloud_decimation is 1, 2 or 4, not " +
            std::to_string(c.cloud.decimation));
  }
  if (c.cloud.min_range_m < 0.0 || c.cloud.max_range_m < 0.0 ||
    (c.cloud.max_range_m > 0.0 && c.cloud.max_range_m <= c.cloud.min_range_m))
  {
    throw std::runtime_error(
            "cloud_min_range_m and cloud_max_range_m are 0 (no bound) or above 0, "
            "the maximum above the minimum");
  }
  if (c.blind_range_m < 0.0 || c.blind_texture <= 0.0) {
    throw std::runtime_error(
            "blind_range_m is 0 (off) or above 0 metres, blind_texture above 0 grey levels");
  }
  if (c.cloud_max_rate_hz < 0.0) {
    throw std::runtime_error("cloud_max_rate_hz is 0 (no limit) or above 0");
  }
  if (c.mount.moved() && c.mount.parent.empty()) {
    throw std::runtime_error("mount_xyz and mount_rpy place the camera in parent_frame: name it");
  }
  if (!c.mount.parent.empty() && (!c.publish_tf || c.from_ros)) {
    throw std::runtime_error(
            "parent_frame needs publish_tf:=true and input:=camera: "
            "the URDF (or the pair's sender) owns the frames otherwise");
  }
  if (c.from_ros && (!c.serial.empty() || !c.recording.empty())) {
    throw std::runtime_error("serial and recording name a camera: they go with input:=camera");
  }
  if (!(c.frame_rate >= 0.0)) {
    throw std::runtime_error("frame_rate is 0 (the camera's default) or above 0");
  }
  if (c.frame_rate > 0.0 && (c.from_ros || c.replay())) {
    throw std::runtime_error(
            "frame_rate is a camera's: a recording and a pair from ROS have their own");
  }
  if (c.recalibration != "off" && c.recalibration != "memory" && c.recalibration != "store") {
    throw std::runtime_error(
            "recalibration is off, memory or store, not '" + c.recalibration + "'");
  }
  if (!c.calibration_file.empty() && c.from_ros) {
    throw std::runtime_error(
            "calibration goes with input:=camera: a pair from ROS has its own camera_info");
  }
  if (!c.calibration_file.empty() && c.recalibration == "store") {
    // a correction is stored against the camera's own calibration, not against a file's
    throw std::runtime_error(
            "calibration (a file) goes with recalibration:=memory or off: store would write into "
            "the camera a correction of a calibration it does not have");
  }
  if (c.slam.on && c.from_ros) {
    throw std::runtime_error("slam goes with input:=camera: it takes the camera's own frames");
  }
  if (c.slam.on && c.slam.publish_tf && !c.publish_tf && c.slam.base_frame.empty()) {
    throw std::runtime_error(
            "slam with publish_tf:=false: the URDF owns the camera's frames, so name the robot's "
            "base with slam_base_frame (or slam_publish_tf:=false)");
  }
  if (c.slam.on && (c.slam.map_frame.empty() || c.slam.odom_frame.empty() ||
    c.slam.map_frame == c.slam.odom_frame))
  {
    throw std::runtime_error("slam_map_frame and slam_odom_frame are two different frames");
  }
  if (!c.from_ros && (c.ros.rectified || c.ros.approx_sync || c.ros.reliable)) {
    throw std::runtime_error("rectified, approx_sync and input_reliable go with input:=ros");
  }
  return c;
}

depz::RecalibrationConfig recalibration_of(const NodeConfig & config)
{
  depz::RecalibrationConfig recalibration = depz::recalibration_config();
  if (config.from_ros || config.replay()) {
    recalibration.mode = DEPZ_RECAL_OFF;
    return recalibration;
  }
  // off: the stored correction stays in force, nothing is measured into it; memory: corrected
  // while the node runs, never stored; store: corrected and stored in the camera (and on the
  // website, unless recalibration_web_copy:=false). With SLAM it is measured and not corrected: a
  // correction would move the picture under the map (slam/recalibrate takes it).
  recalibration.mode = config.recalibration == "off" ? DEPZ_RECAL_OFF :
    config.slam.on ? DEPZ_RECAL_MANUAL : DEPZ_RECAL_CONTINUOUS;
  const bool store = config.recalibration == "store";
  recalibration.persist = store ? DEPZ_SWITCH_ON : DEPZ_SWITCH_OFF;
  recalibration.web_copy = store && config.recalibration_web_copy ? DEPZ_SWITCH_ON :
    DEPZ_SWITCH_OFF;
  return recalibration;
}

}  // namespace depz_ros2
