// SPDX-License-Identifier: Apache-2.0
//
// Depth from disparity and the point cloud (open, owner 2026-12-03): the
// arithmetic of the reference's Calibration.disparity_to_depth /
// depth_to_point_cloud (calibration/base.py: a pinhole canvas; calibration/
// wide_angle.py: a wide-angle camera's view window, view.hpp), which the depth stage's postprocess.py runs.
// float32 as NumPy computes it (NEP 50: a Python float against a float32 array
// is a float32). All maps are w x h, row major; points are w x h x 3.
//
// Internal C++ (not the C ABI).
#pragma once

#include <cstdint>
#include <vector>

#include "geometry/view.hpp"

namespace depz::geometry {

// DISPARITY_VALID_PX: a disparity at or below it has no depth (0).
inline constexpr float kDisparityValidPx = 0.1f;

// Pinhole canvas: z = baseline * focal / disparity (factor taken in float32 once).
void pinhole_disparity_to_depth(const float *disparity, int32_t w, int32_t h, double baseline_m, double focal_px,
                                float *depth);
// A view window's per-column factor of its depth formula (float32): the plane's fx, the
// cylinder's f / cos(theta), the sphere's theta (wide_angle.py _view_cols).
std::vector<float> view_column_factors(const view::Window &w);
// A view window (the true disparity, canvas px): the plane's z = fx b / d, the cylinder's range
// f b / d / cos(theta), the sphere's range b cos(theta - d pitch) / sin(d pitch); 0 outside the
// mask (h x w, 1: seen), at d <= kDisparityValidPx, not finite or not positive. float32.
void view_disparity_to_depth(const float *disparity, int32_t w, int32_t h, const view::Window &win, double baseline_m,
                             const std::vector<float> &cols, const std::vector<uint8_t> &mask, float *depth);
// Pinhole back-projection with the canvas eye's intrinsics (the principal point
// already in the map's own pixels).
void pinhole_point_cloud(const float *depth, int32_t w, int32_t h, double fx, double fy, double cx, double cy,
                         float *points);
// A view window: each pixel's direction (view::grid_rays: the unit ray for a range, the ray with
// the window frame's z = 1 for a plane's z) times its depth.
void view_point_cloud(const float *depth, int32_t w, int32_t h, const std::vector<float> &dirs, float *points);

}  // namespace depz::geometry
