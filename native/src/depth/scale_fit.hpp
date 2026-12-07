// SPDX-License-Identifier: Apache-2.0
//
// The scale of a monocular model's depth, fitted to known distances (open: the reference's
// depz_camera_sdk_depth/scale_fit.py; the depth stage's depz_depth_stage_fit_scale).
//
// The fit reads the model's depth map of the last result (before the filters) at a few pixels
// whose true distance the caller knows, and gives the model's two controls depth_scale /
// depth_offset that make the depth there metres:
//
//   a relative_inverse model (Depth Anything: depth = 1 / (s * raw + o)): each pixel's raw
//   value recovered from its depth and the controls in force, raw = (1 / depth - o) / s, and
//   s, o the least squares fit of s * raw + o = 1 / distance (2 points or more at different
//   depths);
//   a metric model (Metric3D: depth = s * m + o): m = (depth - o) / s, a trim of the scale
//   alone, s = sum(m * d) / sum(m * m), the offset back to 0 (1 point or more).
//
// A point (x, y, distance_m) is in the pixel floor(x + 0.5), floor(y + 0.5). Refusals:
// DepzError invalid_argument with details.reason too_few_points, invalid_point,
// point_outside, no_depth_at_point (details.point), fit_out_of_range (contracts/errors.json).
// float64, in the reference's order of operations (NumPy's mean and sum of a few values:
// left to right). Parity: contracts/neural-depth/scale_fit_vectors.json (family scale-fit).
//
// Header only: internal C++, not the C ABI.
#pragma once

#include <depz/depth.h>

#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "common/abi.hpp"

namespace depz::depth {

struct ScaleSample {
  double depth, distance_m;
};

namespace scale_fit_detail {

inline std::string num(double v) {
  return std::isfinite(v) ? nlohmann::json(v).dump() : std::string("null");
}

[[noreturn]] inline void refuse(const char *reason, const std::string &message, const std::string &more = "") {
  throw detail::DepzError(DEPZ_E_INVALID_ARGUMENT, message,
                          "{\"reason\": \"" + std::string(reason) + "\"" + (more.empty() ? "" : ", " + more) + "}");
}

inline double mean(const std::vector<double> &v) {
  double s = 0.0;
  for (const double x : v) s += x;
  return s / static_cast<double>(v.size());
}

}  // namespace scale_fit_detail

// [(the depth at the point, distance_m), ...]: each point's pixel of the depth map (w x h,
// row-major). Refuses a malformed point, one outside the map and one where the map has no
// depth (0 or not finite).
inline std::vector<ScaleSample> depth_at_points(const float *depth, int32_t w, int32_t h,
                                                const depz_scale_point_t *pts, size_t n) {
  namespace d = scale_fit_detail;
  std::vector<ScaleSample> out;
  out.reserve(n);
  for (size_t i = 0; i < n; i++) {
    const double x = pts[i].x, y = pts[i].y, dist = pts[i].distance_m;
    const std::string at = "\"point\": " + std::to_string(i);
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(dist) || !(dist > 0))
      d::refuse("invalid_point",
                "point " + std::to_string(i) + " must be (x, y, distance_m) with finite numbers and a distance > 0",
                at);
    const double fx = std::floor(x + 0.5), fy = std::floor(y + 0.5);
    if (!(fx >= 0 && fx < w && fy >= 0 && fy < h))
      d::refuse("point_outside",
                "point " + std::to_string(i) + " is outside the depth map (" + std::to_string(w) + "x" +
                    std::to_string(h) + ")",
                at + ", \"width\": " + std::to_string(w) + ", \"height\": " + std::to_string(h));
    const double value = static_cast<double>(depth[static_cast<size_t>(fy) * static_cast<size_t>(w) +
                                                   static_cast<size_t>(fx)]);
    if (!(std::isfinite(value) && value > 0))
      d::refuse("no_depth_at_point", "the depth map has no depth at point " + std::to_string(i), at);
    out.push_back({value, dist});
  }
  return out;
}

// (depth_scale, depth_offset) from samples, each pixel's depth as the model gave it with the
// controls scale / offset in force and its true distance. A result outside the controls'
// ranges ([min, max]; a scale <= 0: the distances contradict the model's order) is refused,
// fit_out_of_range.
inline std::pair<double, double> fit_scale(depz_depth_output output, const std::vector<ScaleSample> &samples,
                                           double scale, double offset, double scale_min, double scale_max,
                                           double offset_min, double offset_max) {
  namespace d = scale_fit_detail;
  const std::string given = std::to_string(samples.size());
  double new_scale = 0.0, new_offset = 0.0;
  if (output == DEPZ_DEPTH_OUTPUT_RELATIVE_INVERSE) {
    if (samples.size() < 2)
      d::refuse("too_few_points", "a relative model's scale needs at least 2 points",
                "\"needed\": 2, \"given\": " + given);
    std::vector<double> raw, target;
    for (const ScaleSample &s : samples) {
      raw.push_back((1.0 / s.depth - offset) / scale);
      target.push_back(1.0 / s.distance_m);
    }
    const double mean_raw = d::mean(raw), mean_target = d::mean(target);
    std::vector<double> sq, cross;
    for (size_t i = 0; i < raw.size(); i++) {
      sq.push_back((raw[i] - mean_raw) * (raw[i] - mean_raw));
      cross.push_back((raw[i] - mean_raw) * (target[i] - mean_target));
    }
    const double spread = d::mean(sq);
    const double distinct = 1e-6 * std::fabs(mean_raw);  // the reference's _DISTINCT
    if (!(spread > distinct * distinct))
      d::refuse("too_few_points",
                "the points are all at the same depth of the model: at least 2 points at different depths are needed",
                "\"needed\": 2, \"given\": " + given);
    new_scale = d::mean(cross) / spread;
    new_offset = mean_target - new_scale * mean_raw;
  } else {
    if (samples.empty()) d::refuse("too_few_points", "the scale needs at least 1 point", "\"needed\": 1, \"given\": 0");
    double num = 0.0, den = 0.0;
    std::vector<double> base;
    for (const ScaleSample &s : samples) base.push_back((s.depth - offset) / scale);
    for (size_t i = 0; i < base.size(); i++)
      if (!(base[i] > 0))
        d::refuse("no_depth_at_point", "the model's depth without the offset is not positive at a point",
                  "\"point\": " + std::to_string(i));
    for (size_t i = 0; i < base.size(); i++) {
      num += base[i] * samples[i].distance_m;
      den += base[i] * base[i];
    }
    new_scale = num / den;
    new_offset = 0.0;
  }
  if (!(std::isfinite(new_scale) && std::isfinite(new_offset) && scale_min <= new_scale && new_scale <= scale_max &&
        offset_min <= new_offset && new_offset <= offset_max))
    d::refuse("fit_out_of_range",
              "the fitted depth_scale / depth_offset is outside the controls' ranges: the distances do not fit the "
              "model's depth",
              "\"depth_scale\": " + d::num(new_scale) + ", \"depth_offset\": " + d::num(new_offset));
  return {new_scale, new_offset};
}

}  // namespace depz::depth
