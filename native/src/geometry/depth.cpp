// SPDX-License-Identifier: Apache-2.0
#include "geometry/depth.hpp"

#include <cmath>
#include <cstddef>

#include "geometry/lens.hpp"

namespace depz::geometry {

namespace {
size_t at(int32_t u, int32_t v, int32_t w) {
  return static_cast<size_t>(v) * static_cast<size_t>(w) + static_cast<size_t>(u);
}
}  // namespace

void pinhole_disparity_to_depth(const float *disp, int32_t w, int32_t h, double baseline_m, double focal_px,
                                float *depth) {
  const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
  const float factor = static_cast<float>(baseline_m * focal_px);
  for (size_t i = 0; i < n; i++) depth[i] = disp[i] > kDisparityValidPx ? factor / disp[i] : 0.0f;
}

void latlon_disparity_to_depth(const float *disp, int32_t w, int32_t h, double baseline_m, double hfov_rad,
                               float *depth) {
  const float per_px = static_cast<float>(hfov_rad / w);
  const float hf = static_cast<float>(hfov_rad), fw = static_cast<float>(w), b = static_cast<float>(baseline_m);
  const float tiny = static_cast<float>(1e-9);
  for (int32_t v = 0; v < h; v++)
    for (int32_t u = 0; u < w; u++) {
      const size_t i = at(u, v, w);
      const float theta_l = (static_cast<float>(u) / fw - 0.5f) * hf;
      const float dtheta = disp[i] * per_px;
      const float sin_d = std::sin(dtheta);
      const bool ok = disp[i] > kDisparityValidPx && sin_d > tiny;
      depth[i] = ok ? (b * std::cos(theta_l - dtheta)) / sin_d : 0.0f;
    }
}

void pinhole_point_cloud(const float *depth, int32_t w, int32_t h, double fx, double fy, double cx, double cy,
                         float *pts) {
  const float fcx = static_cast<float>(cx), fcy = static_cast<float>(cy);
  const float ffx = static_cast<float>(fx), ffy = static_cast<float>(fy);
  for (int32_t v = 0; v < h; v++) {
    const float yv = (static_cast<float>(v) - fcy) / ffy;
    for (int32_t u = 0; u < w; u++) {
      const size_t i = at(u, v, w);
      const float xu = (static_cast<float>(u) - fcx) / ffx;
      const float z = depth[i];
      pts[3 * i] = xu * z;
      pts[3 * i + 1] = yv * z;
      pts[3 * i + 2] = z;
    }
  }
}

void latlon_point_cloud(const float *range, int32_t w, int32_t h, double hfov_rad, double vfov_rad, float *pts) {
  for (int32_t v = 0; v < h; v++)
    for (int32_t u = 0; u < w; u++) {
      const size_t i = at(u, v, w);
      const lens::Vec3 ray = lens::latlon_ray(u, v, w, h, hfov_rad, vfov_rad);
      const float r = range[i];
      pts[3 * i] = static_cast<float>(ray[0]) * r;
      pts[3 * i + 1] = static_cast<float>(ray[1]) * r;
      pts[3 * i + 2] = static_cast<float>(ray[2]) * r;
    }
}

}  // namespace depz::geometry
