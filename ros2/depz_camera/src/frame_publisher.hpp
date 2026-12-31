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

// What a frame of the pipeline becomes on the topics. Topics, relative to the node's namespace:
//
//   left/ and right/ image_rect, image_rect_color, camera_info
//       the rectified pair of the SDK's pipeline (camera_info: the pinhole of its pixels, REP 104;
//       none for a wide-angle lens, whose view window has no pinhole)
//   left_raw/image_raw, left_raw/camera_info (and right_raw/...)
//       the eye as the camera sends it, with K, D, R, P (camera_info: none for a wide-angle lens)
//   depth/image_rect, depth/camera_info
//       the depth of the left rectified image (REP 118)
//   points
//       the cloud of that depth, organized, with the colour
//   metadata
//       the exposure and the gain of the frame, with the stamp of its images (not for input:=ros)
//   /tf_static
//       the camera's frames (once)
//
// depth/image_rect and the colour images are image_transport publishers: with its plugins installed
// they are also on depth/image_rect/compressedDepth and left/image_rect_color/compressed (the
// README, Point cloud: the other computer). What nobody listens to is not built: raw_wanted() and
// cloud_wanted() tell the node what the pipeline has to make.
#pragma once

#include <tf2_ros/static_transform_broadcaster.h>

#include <array>
#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include <depz/depz.hpp>
#include <diagnostic_msgs/msg/diagnostic_array.hpp>
#include <image_transport/image_transport.hpp>
#include <rclcpp/rclcpp.hpp>
#include <sensor_msgs/msg/camera_info.hpp>
#include <sensor_msgs/msg/image.hpp>
#include <sensor_msgs/msg/point_cloud2.hpp>

#include "messages.hpp"
#include "node_config.hpp"
#include "ros_input.hpp"

namespace depz_ros2
{

class FramePublisher
{
public:
  // The publishers (and the transform broadcaster) of `node`. depth: the node runs a depth stage;
  // without one there are no depth topics. input: the pair from ROS (input:=ros) or none; the
  // stamps and frame names of its pair stand in for the camera's.
  FramePublisher(
    rclcpp::Node & node, const NodeConfig & config, bool depth,
    const RosInput * input);

  // The capture thread's alone. Throws StreamError (supervisor.hpp) when the frame has no
  // calibration to rectify with; anything else it throws loses this frame alone.
  void publish(const depz::Frame & frame);

  // The turn of the left and the right eye of the connection (messages.hpp, first_row_at); none:
  // not known. The capture thread's, before the connection's first frame.
  void set_eye_rotations(std::optional<std::array<int32_t, 2>> deg) {eye_rotations_deg_ = deg;}

  // The stamp of the frame published last. The capture thread's.
  const rclcpp::Time & last_stamp() const {return last_stamp_;}

  bool raw_wanted() const;    // somebody listens to a raw eye
  bool cloud_wanted() const;  // somebody listens to the points

  // blind_range_m (node_config.hpp): the last picture was blind, and its texture (-1: none yet)
  bool blind() const {return blind_;}
  double texture() const {return texture_;}
  // How old the picture is that a listener of `points` acts on: the seconds from the stamp of the
  // newest cloud sent to `now` (while no cloud is made, of the newest frame); infinite before the
  // first. The stamp is the exposure's, so the depth's own time is in it.
  double age_s(const rclcpp::Time & now) const;
  // blind_range_m: blind/points now, a wall (the picture is blind, the last cloud too old, the
  // camera lost or not streaming yet) or empty.
  void publish_blind(const rclcpp::Time & stamp, bool wall);

private:
  using Image = sensor_msgs::msg::Image;
  using CameraInfo = sensor_msgs::msg::CameraInfo;
  using Clock = std::chrono::steady_clock;
  struct Eye    // one eye: what the SDK calls it and its publishers
  {
    Eye(
      const char * topic_folder, depz_eye eye, depz_image_kind rectified_kind,
      depz_image_kind raw_kind)
    : folder(topic_folder), id(eye), rectified(rectified_kind), raw(raw_kind) {}
    const char * folder;  // left, right: the topics' folder
    depz_eye id;
    depz_image_kind rectified, raw;  // which images of the frame are this eye's
    // also in whatever image_transport plugin is installed (.../compressed)
    image_transport::Publisher rect_color;
    rclcpp::Publisher<Image>::SharedPtr rect, raw_image;
    rclcpp::Publisher<CameraInfo>::SharedPtr info, raw_info;
    // latched: when each pixel of image_rect and of image_raw was exposed, from their stamp
    rclcpp::Publisher<Image>::SharedPtr time, raw_time;
    const void * sent_time = nullptr, * sent_raw_time = nullptr;  // the offsets of the last ones
  };

  rclcpp::Time stamp(const depz::Frame & frame) const;
  void publish_metadata(const depz::Frame & frame, const Header & header);
  void publish_time_offsets(const depz::Frame & frame, const Stamped & when);
  void send_frames(const depz::Calibration & calibration);
  void publish_raw_info(Eye & eye, const depz::Calibration & calibration, const Header & header);
  void publish_cloud(
    const depz::Frame & frame, const depz_frame_info_t & info,
    const Header & header, const Stamped & when);
  bool cloud_due();
  // blind_range_m: the picture's texture and the pinhole of the wall.
  void see(const depz::Frame & frame, const depz_frame_info_t & info, const Stamped & when);

  rclcpp::Node & node_;
  const NodeConfig & config_;
  const RosInput * input_;
  Eye eyes_[2] = {{"left", DEPZ_EYE_LEFT, DEPZ_IMAGE_RECTIFIED_LEFT, DEPZ_IMAGE_LEFT},
    {"right", DEPZ_EYE_RIGHT, DEPZ_IMAGE_RECTIFIED_RIGHT, DEPZ_IMAGE_RIGHT}};
  // also in whatever image_transport plugin is installed (.../compressedDepth)
  image_transport::Publisher depth_;
  rclcpp::Publisher<CameraInfo>::SharedPtr depth_info_;
  rclcpp::Publisher<sensor_msgs::msg::PointCloud2>::SharedPtr points_;
  rclcpp::Publisher<diagnostic_msgs::msg::DiagnosticArray>::SharedPtr metadata_;
  // blind_range_m: a wall in place of a blind picture or a lost camera, else empty (none: off)
  rclcpp::Publisher<sensor_msgs::msg::PointCloud2>::SharedPtr blind_points_;
  std::optional<std::array<int32_t, 2>> eye_rotations_deg_;
  rclcpp::Time last_stamp_;
  // the frame of the offsets sent last: it holds their memory, so another address is another map
  depz::Frame timed_frame_;
  std::chrono::duration<double> cloud_period_;  // 1 / cloud_max_rate_hz; 0: every frame
  Clock::time_point cloud_due_;
  // none: publish_tf:=false, or the pair's sender owns the frames
  std::unique_ptr<tf2_ros::StaticTransformBroadcaster> tf_;
  bool sent_frames_ = false;
  double sent_baseline_m_ = 0.0;  // the baseline of the frames sent: a correction may change it
  // a wide-angle lens: said once that its camera_info is not published
  bool said_no_pinhole_ = false, said_no_raw_model_ = false;
  std::atomic<bool> blind_{false};
  std::atomic<double> texture_{-1.0};
  std::atomic<int64_t> newest_ns_{0};  // the stamp age_s() counts from; 0: nothing sent yet
  // what a blind cloud needs of the last cloud made: its pinhole, size and frame
  struct Seen
  {
    depz_frame_info_t pinhole;
    int32_t width, height;
    std::string frame;
  };
  std::mutex seen_mutex_;
  std::optional<Seen> seen_;
};

}  // namespace depz_ros2
