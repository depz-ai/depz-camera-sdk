// SPDX-License-Identifier: Apache-2.0
//
// Depth from disparity and the point cloud (open, owner 2026-12-03): the
// arithmetic of the reference's Calibration.disparity_to_depth /
// depth_to_point_cloud (calibration/base.py: a pinhole canvas; calibration/
// latlon.py: a latitude-longitude canvas), which pipeline.postprocessor runs.
// float32 as NumPy computes it (NEP 50: a Python float against a float32 array
// is a float32). All maps are w x h, row major; points are w x h x 3.
//
// Internal C++ (not the C ABI).
#pragma once

#include <cstdint>

namespace depz::geometry {

// DISPARITY_VALID_PX: a disparity at or below it has no depth (0).
inline constexpr float kDisparityValidPx = 0.1f;

// Pinhole canvas: z = baseline * focal / disparity (factor taken in float32 once).
void pinhole_disparity_to_depth(const float *disparity, int32_t w, int32_t h, double baseline_m, double focal_px,
                                float *depth);
// Latitude-longitude canvas: the slant range r = b cos(theta_l - dtheta) / sin(dtheta),
// dtheta the disparity in radians of longitude (hfov / w per pixel).
void latlon_disparity_to_depth(const float *disparity, int32_t w, int32_t h, double baseline_m, double hfov_rad,
                               float *depth);
// Pinhole back-projection with the canvas eye's intrinsics (the principal point
// already in the map's own pixels).
void pinhole_point_cloud(const float *depth, int32_t w, int32_t h, double fx, double fy, double cx, double cy,
                         float *points);
// A latitude-longitude map: each pixel's ray (lens.hpp latlon_ray) times its range.
void latlon_point_cloud(const float *range, int32_t w, int32_t h, double hfov_rad, double vfov_rad, float *points);

}  // namespace depz::geometry
