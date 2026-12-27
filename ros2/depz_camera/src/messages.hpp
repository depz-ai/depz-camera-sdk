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

// SDK images and calibrations -> ROS messages: one copy each, rows packed.
#pragma once

#include <array>
#include <optional>
#include <string>

#include <builtin_interfaces/msg/time.hpp>
#include <depz/depz.hpp>
#include <geometry_msgs/msg/transform_stamped.hpp>
#include <sensor_msgs/msg/camera_info.hpp>
#include <sensor_msgs/msg/image.hpp>
#include <sensor_msgs/msg/point_cloud2.hpp>
#include <std_msgs/msg/header.hpp>

namespace depz_ros2
{

using Header = std_msgs::msg::Header;

// A BGR8 image as "bgr8".
sensor_msgs::msg::Image bgr8(const depz_image_t & bgr, const Header & header);

// A BGR8 image as "mono8": Y = (3735 B + 19235 G + 9798 R + 2^14) >> 15, the weights 0.114, 0.587,
// 0.299 in 15-bit fixed point as OpenCV's COLOR_BGR2GRAY takes them, so cv_bridge's conversion
// gives the same bytes.
sensor_msgs::msg::Image mono8(const depz_image_t & bgr, const Header & header);

// A depth map (F32, metres, 0 = no depth) as "32FC1" with NaN for no depth (REP 118).
sensor_msgs::msg::Image depth32(const depz_image_t & depth, const Header & header);

// What the cloud keeps of the SDK's: every decimation-th pixel of every decimation-th row, the
// points whose z lies in [min_range_m, max_range_m] (0: no bound), the colour of the same pixel.
struct CloudOptions
{
  int decimation = 1;
  double min_range_m = 0.0, max_range_m = 0.0;
  bool color = true;
  bool time = false;  // a field `time`: when each point was exposed, seconds from the stamp
};

// The start of every pixel's exposure (Frame::point_time_offsets_ns: F32, ns from
// exposure_start_ns, NaN = no time) and what makes it the middle of the exposure from the stamp.
struct TimeOffsets
{
  depz_image_t image;
  double shift_ns;  // exposure_start_ns + exposure_ns / 2 - the stamp
  float seconds(const float * offset_ns) const
  {
    return static_cast<float>((static_cast<double>(*offset_ns) + shift_ns) * 1e-9);
  }
};

// They as "32FC1", seconds from the header's stamp, NaN for a pixel without a time.
sensor_msgs::msg::Image time_offset(const TimeOffsets & offsets, const Header & header);

// The SDK's point cloud (XYZ_F32, metres, (0, 0, 0) = no point) as an organized PointCloud2 of
// (height / decimation) x (width / decimation) points, x y z float32 and, with bgr (the rectified
// eye of the same size), rgb packed in a float32 as ZED and depth_image_proc do; NaN x y z for no
// point, is_dense false. With options.time a last field `time`, float32 seconds from the stamp (the
// name and unit of the Velodyne driver, which lidar SLAM programs read): the point's in offsets
// (the grid of the cloud), NaN without them. One pass, one copy.
sensor_msgs::msg::PointCloud2 point_cloud(
  const depz_image_t & xyz, const depz_image_t * bgr, const std::optional<TimeOffsets> & offsets,
  const CloudOptions & options, const Header & header);

// How much there is to see in a picture: the mean of |Y(x + 4) - Y(x)| (Y = (B + 2 G + R) / 4 grey
// levels) over every 4th pixel of every 4th row. 0 for a black or a flat picture, 2 to 3 for a lens
// cap's sensor noise, tens for a room.
double picture_texture(const depz_image_t & bgr);

// The cloud of a lens that sees nothing (README, With Nav2 Collision Monitor): a wall of points a
// range_m ahead of the lens, every pixel (every decimation-th of every decimation-th row) of the
// pinhole width x height at z = range_m; x y z float32, is_dense.
sensor_msgs::msg::PointCloud2 blind_cloud(
  const depz_frame_info_t & pinhole, int32_t width, int32_t height, int decimation,
  double range_m, const Header & header);

// The camera_info of a rectified image: the pinhole of the frame (depz_frame_info_t intrinsics, in
// the pixels of that very image), no distortion, R = I, P = K | (tx 0 0)^T; the right eye has tx =
// -fx * baseline (REP 104).
sensor_msgs::msg::CameraInfo rectified_info(
  const depz_frame_info_t & pinhole, int32_t width, int32_t height,
  double tx, const Header & header);

// The camera_info of a raw eye: K, D, R, P exactly as the calibration gives them
// (Calibration::eye_rectification), at the eye's own size. D has 8 coefficients
// (rational_polynomial) unless k4 .. k6 are 0 (plumb_bob, 5).
sensor_msgs::msg::CameraInfo raw_info(const depz_eye_rectification_t & eye, const Header & header);

// Where the first captured row of an eye lies in its upright picture, by the turn the SDK gives the
// eye (depz_camera_info_t.eye_rotations_deg, + = counter-clockwise): "top"; "left" or "right" for a
// turned sensor (a Varius V), whose captured rows are columns of the picture.
const char * first_row_at(int32_t eye_rotation_deg);

// Where a camera hangs on a robot: the pose of its link in parent, a translation xyz [m] and roll,
// pitch, yaw [rad] about the parent's fixed x, y, z (REP 103, the rpy of a URDF joint: R = Rz(yaw)
// Ry(pitch) Rx(roll)). No parent: no transform.
struct Mount
{
  std::string parent;
  std::array<double, 3> xyz{}, rpy{};
  bool moved() const {return xyz != std::array<double, 3>{} || rpy != std::array<double, 3>{};}
};

// The transform parent -> child of a mount, with the stamp.
geometry_msgs::msg::TransformStamped mount_transform(
  const Mount & mount, const std::string & child,
  const builtin_interfaces::msg::Time & stamp);

}  // namespace depz_ros2
