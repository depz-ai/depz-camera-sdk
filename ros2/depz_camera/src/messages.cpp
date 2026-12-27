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

#include "messages.hpp"

#include <tf2/LinearMath/Quaternion.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>

namespace depz_ros2
{

namespace
{

sensor_msgs::msg::Image image_of(
  const depz_image_t & img, const Header & header,
  const char * encoding, size_t pixel)
{
  sensor_msgs::msg::Image m;
  m.header = header;
  m.height = static_cast<uint32_t>(img.height);
  m.width = static_cast<uint32_t>(img.width);
  m.encoding = encoding;
  m.is_bigendian = 0;
  m.step = static_cast<uint32_t>(pixel * m.width);
  m.data.resize(static_cast<size_t>(m.step) * m.height);
  return m;
}

const uint8_t * row_of(const depz_image_t & img, int32_t y)
{
  return static_cast<const uint8_t *>(img.data) + static_cast<size_t>(y) *
         static_cast<size_t>(img.stride_bytes);
}

// One row of BGR8 as mono8 (the weights are in messages.hpp). A plain loop for the compiler's
// vectorizer (-O3, this package's default build). The baseline x86-64 (SSE2) cannot take apart
// pixels of three bytes, SSSE3 and AVX2 can: so on x86-64 the row is compiled three times and the
// dynamic loader picks the best the processor runs (measured on AVX2: 2.5x the baseline copy).
#if defined(__x86_64__) && defined(__GNUC__)
__attribute__((target_clones("avx2", "ssse3", "default")))
#endif
void mono8_row(const uint8_t * __restrict bgr, uint8_t * __restrict gray, int32_t width)
{
  for (int32_t x = 0; x < width; x++) {
    gray[x] =
      static_cast<uint8_t>((3735u * bgr[3 * x] + 19235u * bgr[3 * x + 1] + 9798u *
      bgr[3 * x + 2] + (1u << 14)) >> 15);
  }
}

}  // namespace

sensor_msgs::msg::Image bgr8(const depz_image_t & bgr, const Header & header)
{
  sensor_msgs::msg::Image m = image_of(bgr, header, "bgr8", 3);
  for (int32_t y = 0; y < bgr.height; y++) {
    std::memcpy(&m.data[static_cast<size_t>(y) * m.step], row_of(bgr, y), m.step);
  }
  return m;
}

sensor_msgs::msg::Image mono8(const depz_image_t & bgr, const Header & header)
{
  sensor_msgs::msg::Image m = image_of(bgr, header, "mono8", 1);
  for (int32_t y = 0; y < bgr.height; y++) {
    mono8_row(row_of(bgr, y), &m.data[static_cast<size_t>(y) * m.step], bgr.width);
  }
  return m;
}

sensor_msgs::msg::Image depth32(const depz_image_t & depth, const Header & header)
{
  sensor_msgs::msg::Image m = image_of(depth, header, "32FC1", sizeof(float));
  for (int32_t y = 0; y < depth.height; y++) {
    const float * in = reinterpret_cast<const float *>(row_of(depth, y));
    float * out = reinterpret_cast<float *>(&m.data[static_cast<size_t>(y) * m.step]);
    for (int32_t x = 0; x < depth.width; x++) {
      out[x] = in[x] > 0.0f &&
        std::isfinite(in[x]) ? in[x] : std::numeric_limits<float>::quiet_NaN();
    }
  }
  return m;
}

sensor_msgs::msg::Image time_offset(const TimeOffsets & offsets, const Header & header)
{
  const depz_image_t & in = offsets.image;
  sensor_msgs::msg::Image m;
  m.header = header;
  m.height = static_cast<uint32_t>(in.height);
  m.width = static_cast<uint32_t>(in.width);
  m.encoding = "32FC1";
  m.is_bigendian = false;
  m.step = m.width * static_cast<uint32_t>(sizeof(float));
  m.data.resize(static_cast<size_t>(m.step) * m.height);
  for (int32_t y = 0; y < in.height; y++) {
    const float * row = reinterpret_cast<const float *>(row_of(in, y));
    float * out = reinterpret_cast<float *>(&m.data[static_cast<size_t>(y) * m.step]);
    for (int32_t x = 0; x < in.width; x++) {
      out[x] = offsets.seconds(row + x);
    }
  }
  return m;
}

sensor_msgs::msg::PointCloud2 point_cloud(
  const depz_image_t & xyz, const depz_image_t * bgr, const std::optional<TimeOffsets> & offsets,
  const CloudOptions & options, const Header & header)
{
  const size_t k = static_cast<size_t>(options.decimation);
  sensor_msgs::msg::PointCloud2 m;
  m.header = header;
  m.height = static_cast<uint32_t>(xyz.height) / static_cast<uint32_t>(k);
  m.width = static_cast<uint32_t>(xyz.width) / static_cast<uint32_t>(k);
  m.is_bigendian = false;
  m.is_dense = false;
  const bool color = bgr != nullptr && bgr->width == xyz.width && bgr->height == xyz.height;
  const bool timed = offsets && offsets->image.width == xyz.width &&
    offsets->image.height == xyz.height;
  for (const char * name : {"x", "y", "z", "rgb", "time"}) {
    if ((name[0] == 'r' && !color) || (name[0] == 't' && !options.time)) {continue;}
    sensor_msgs::msg::PointField f;
    f.name = name;
    f.offset = static_cast<uint32_t>(m.fields.size() * sizeof(float));
    f.datatype = sensor_msgs::msg::PointField::FLOAT32;
    f.count = 1;
    m.fields.push_back(f);
  }
  m.point_step = static_cast<uint32_t>(m.fields.size() * sizeof(float));
  m.row_step = m.point_step * m.width;
  m.data.resize(static_cast<size_t>(m.row_step) * m.height);
  const float lo = options.min_range_m >
    0 ? static_cast<float>(options.min_range_m) : -std::numeric_limits<float>::infinity();
  const float hi = options.max_range_m >
    0 ? static_cast<float>(options.max_range_m) : std::numeric_limits<float>::infinity();
  const float none = std::numeric_limits<float>::quiet_NaN();
  for (size_t v = 0; v < m.height; v++) {
    const float * in = reinterpret_cast<const float *>(row_of(xyz, static_cast<int32_t>(v * k)));
    const uint8_t * rgb = color ? row_of(*bgr, static_cast<int32_t>(v * k)) : nullptr;
    const uint8_t * times = timed ? row_of(offsets->image, static_cast<int32_t>(v * k)) : nullptr;
    const float * when = reinterpret_cast<const float *>(times);
    float * out = reinterpret_cast<float *>(&m.data[v * m.row_step]);
    for (size_t u = 0; u < m.width; u++, out += m.point_step / sizeof(float)) {
      const float * p = in + 3 * u * k;
      const bool point = (p[0] != 0.0f || p[1] != 0.0f || p[2] != 0.0f) && std::isfinite(p[2]) &&
        p[2] >= lo && p[2] <= hi;
      for (int i = 0; i < 3; i++) {
        out[i] = point ? p[i] : none;
      }
      if (options.time) {
        out[color ? 4 : 3] = when ? offsets->seconds(when + u * k) : none;
      }
      if (!color) {continue;}
      // b g r in the bytes of 0x00RRGGBB, little endian: as ZED, depth_image_proc
      const uint8_t * c = rgb + 3 * u * k;
      const uint32_t packed = (uint32_t{c[2]} << 16) | (uint32_t{c[1]} << 8) | c[0];
      std::memcpy(out + 3, &packed, sizeof packed);
    }
  }
  return m;
}

double picture_texture(const depz_image_t & bgr)
{
  constexpr int32_t kStep = 4;
  const auto luma = [](const uint8_t * p) {return (p[0] + 2 * p[1] + p[2]) / 4;};
  int64_t sum = 0, samples = 0;
  for (int32_t y = 0; y < bgr.height; y += kStep) {
    const uint8_t * row = row_of(bgr, y);
    for (int32_t x = 0; x + kStep < bgr.width; x += kStep, samples++) {
      sum += std::abs(luma(row + 3 * x) - luma(row + 3 * (x + kStep)));
    }
  }
  return samples ? static_cast<double>(sum) / static_cast<double>(samples) : 0.0;
}

sensor_msgs::msg::PointCloud2 blind_cloud(
  const depz_frame_info_t & pinhole, int32_t width, int32_t height, int decimation,
  double range_m, const Header & header)
{
  const size_t k = static_cast<size_t>(decimation);
  sensor_msgs::msg::PointCloud2 m;
  m.header = header;
  m.height = static_cast<uint32_t>(height) / static_cast<uint32_t>(k);
  m.width = static_cast<uint32_t>(width) / static_cast<uint32_t>(k);
  m.is_bigendian = false;
  m.is_dense = true;
  for (const char * name : {"x", "y", "z"}) {
    sensor_msgs::msg::PointField f;
    f.name = name;
    f.offset = static_cast<uint32_t>(m.fields.size() * sizeof(float));
    f.datatype = sensor_msgs::msg::PointField::FLOAT32;
    f.count = 1;
    m.fields.push_back(f);
  }
  m.point_step = static_cast<uint32_t>(m.fields.size() * sizeof(float));
  m.row_step = m.point_step * m.width;
  m.data.resize(static_cast<size_t>(m.row_step) * m.height);
  float * out = reinterpret_cast<float *>(m.data.data());
  for (size_t v = 0; v < m.height; v++) {
    for (size_t u = 0; u < m.width; u++, out += 3) {
      // the pixel (u k, v k) looking at a plane z = range_m
      const double x = static_cast<double>(u * k) - pinhole.intrinsics_cx;
      const double y = static_cast<double>(v * k) - pinhole.intrinsics_cy;
      out[0] = static_cast<float>(x / pinhole.intrinsics_fx * range_m);
      out[1] = static_cast<float>(y / pinhole.intrinsics_fy * range_m);
      out[2] = static_cast<float>(range_m);
    }
  }
  return m;
}

sensor_msgs::msg::CameraInfo rectified_info(
  const depz_frame_info_t & pinhole, int32_t width, int32_t height,
  double tx, const Header & header)
{
  sensor_msgs::msg::CameraInfo m;
  m.header = header;
  m.width = static_cast<uint32_t>(width);
  m.height = static_cast<uint32_t>(height);
  m.distortion_model = "plumb_bob";
  m.d.assign(5, 0.0);
  const double fx = pinhole.intrinsics_fx, fy = pinhole.intrinsics_fy, cx = pinhole.intrinsics_cx,
    cy = pinhole.intrinsics_cy;
  m.k = {fx, 0, cx, 0, fy, cy, 0, 0, 1};
  m.r = {1, 0, 0, 0, 1, 0, 0, 0, 1};
  m.p = {fx, 0, cx, tx, 0, fy, cy, 0, 0, 0, 1, 0};
  return m;
}

sensor_msgs::msg::CameraInfo raw_info(const depz_eye_rectification_t & eye, const Header & header)
{
  sensor_msgs::msg::CameraInfo m;
  m.header = header;
  m.width = static_cast<uint32_t>(eye.width);
  m.height = static_cast<uint32_t>(eye.height);
  const bool rational = eye.D[5] != 0.0 || eye.D[6] != 0.0 || eye.D[7] != 0.0;
  m.distortion_model = rational ? "rational_polynomial" : "plumb_bob";
  m.d.assign(eye.D, eye.D + (rational ? 8 : 5));
  std::copy(eye.K, eye.K + 9, m.k.begin());
  std::copy(eye.R, eye.R + 9, m.r.begin());
  std::copy(eye.P, eye.P + 12, m.p.begin());
  return m;
}

const char * first_row_at(int32_t eye_rotation_deg)
{
  return eye_rotation_deg == 0 ? "top" : eye_rotation_deg > 0 ? "left" : "right";
}

geometry_msgs::msg::TransformStamped mount_transform(
  const Mount & mount, const std::string & child,
  const builtin_interfaces::msg::Time & stamp)
{
  tf2::Quaternion q;
  q.setRPY(mount.rpy[0], mount.rpy[1], mount.rpy[2]);
  geometry_msgs::msg::TransformStamped t;
  t.header.stamp = stamp;
  t.header.frame_id = mount.parent;
  t.child_frame_id = child;
  t.transform.translation.x = mount.xyz[0];
  t.transform.translation.y = mount.xyz[1];
  t.transform.translation.z = mount.xyz[2];
  t.transform.rotation.x = q.x();
  t.transform.rotation.y = q.y();
  t.transform.rotation.z = q.z();
  t.transform.rotation.w = q.w();
  return t;
}

}  // namespace depz_ros2
