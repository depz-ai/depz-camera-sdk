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

std::vector<float> view_column_factors(const view::Window &w) {
  std::vector<float> cols(static_cast<size_t>(w.width));
  const double f = w.focal()[0];
  for (int32_t u = 0; u < w.width; u++) {
    double c;
    if (w.projection == view::Projection::plane)
      c = f;
    else if (w.projection == view::Projection::cylinder)
      c = f / std::cos(std::atan(std::tan(w.theta0) + (u - w.cx()) / f));
    else
      c = w.theta0 + (u - w.cx()) * w.pitch;
    cols[static_cast<size_t>(u)] = static_cast<float>(c);
  }
  return cols;
}

void view_disparity_to_depth(const float *disp, int32_t w, int32_t h, const view::Window &win, double baseline_m,
                             const std::vector<float> &cols, const std::vector<uint8_t> &mask, float *depth) {
  const float b = static_cast<float>(baseline_m);
  const bool sphere = win.projection == view::Projection::sphere;
  for (int32_t v = 0; v < h; v++)
    for (int32_t u = 0; u < w; u++) {
      const size_t i = at(u, v, w);
      const float d = disp[i];
      float r = 0.0f;
      if (sphere) {  // in double, as the reference (float32 sin / cos differ between machines)
        const double dth = static_cast<double>(d) * win.pitch;
        r = static_cast<float>(static_cast<double>(b) * std::cos(static_cast<double>(cols[static_cast<size_t>(u)]) - dth) /
                               std::sin(dth));
      } else {
        r = cols[static_cast<size_t>(u)] * b / d;
      }
      const bool ok = d > kDisparityValidPx && mask[i] && std::isfinite(r) && r > 0;
      depth[i] = ok ? r : 0.0f;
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

void view_point_cloud(const float *depth, int32_t w, int32_t h, const std::vector<float> &dirs, float *pts) {
  const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
  for (size_t i = 0; i < n; i++) {
    const float r = depth[i];
    pts[3 * i] = dirs[3 * i] * r;
    pts[3 * i + 1] = dirs[3 * i + 1] * r;
    pts[3 * i + 2] = dirs[3 * i + 2] * r;
  }
}

}  // namespace depz::geometry
