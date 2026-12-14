// SPDX-License-Identifier: Apache-2.0
//
// Whether two stage geometries are the same (the pipeline's "did the geometry the stages get
// change": a second prepare only then, as the reference's). Field by field: a memcmp would read
// the padding of depz_stage_geometry_t and depz_canvas_layout_t, which a copy need not carry.
// NaN equals NaN (an unknown focal length stays unknown).
//
// Internal: never installed.
#pragma once

#include <cmath>

#include <depz/depz.h>

namespace depz::detail {

inline bool same_geometry(const depz_stage_geometry_t &a, const depz_stage_geometry_t &b) {
  const auto same = [](double x, double y) { return x == y || (std::isnan(x) && std::isnan(y)); };
  return a.canvas_width == b.canvas_width && a.canvas_height == b.canvas_height && same(a.fx, b.fx) &&
         same(a.fy, b.fy) && same(a.cx, b.cx) && same(a.cy, b.cy) && same(a.baseline_m, b.baseline_m) &&
         same(a.px_per_rad_x, b.px_per_rad_x) && same(a.px_per_rad_y, b.px_per_rad_y) &&
         a.eye_rotations_deg[0] == b.eye_rotations_deg[0] && a.eye_rotations_deg[1] == b.eye_rotations_deg[1] &&
         a.eyes_swapped == b.eyes_swapped && a.is_stereo == b.is_stereo &&
         a.is_rectified == b.is_rectified && a.eye == b.eye && a.has_layout == b.has_layout &&
         (a.has_layout == 0 ||
          (same(a.layout_scale, b.layout_scale) && a.layout_valid_w == b.layout_valid_w &&
           a.layout_valid_h == b.layout_valid_h && a.layout_pad_x == b.layout_pad_x &&
           a.layout_pad_y == b.layout_pad_y && a.layout_eye_h == b.layout_eye_h && a.layout_eye_w == b.layout_eye_w &&
           a.layout_frame_x == b.layout_frame_x && a.layout_frame_y == b.layout_frame_y &&
           a.layout_frame_w == b.layout_frame_w && a.layout_frame_h == b.layout_frame_h &&
           a.layout_right_shift_px == b.layout_right_shift_px && a.layout_eye == b.layout_eye &&
           a.layout_canvas_width == b.layout_canvas_width && a.layout_canvas_height == b.layout_canvas_height &&
           a.layout_is_view == b.layout_is_view && a.layout_is_border_replicate == b.layout_is_border_replicate));
}

}  // namespace depz::detail
