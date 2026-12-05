// SPDX-License-Identifier: Apache-2.0
//
// The depth stage's rules on a disparity before depth (open: the reference's
// pipeline/postprocessor.py, Postprocessor.process and _checked_disparity):
// the disparity offset added back, and the left-right check. float32 as NumPy
// computes it (a Python float against a float32 array is a float32). Depth
// from disparity and the point cloud are geometry/depth.hpp's.
// Parity: contracts/imaging/classical_depth.json (family classical-depth:
// disparity_offset, left_right), exact.
//
// Internal C++, not the C ABI: the depth stage takes them when it runs natively.
#pragma once

#include <cstdint>

#include <opencv2/core.hpp>

#include "geometry/depth.hpp"

namespace depz::depth {

// DISPARITY_VALID_PX (geometry/depth.hpp): a disparity at or below it is no match.
using geometry::kDisparityValidPx;

// A model's map made finite and positive or 0 (NaN, infinity, 0 and negative
// values: no value; porting.md N6a), then the canvas layout's right_shift_px
// added back (the network saw every disparity reduced by it), in place:
// d > 0.1 gives d + shift, anything else 0. A shift of 0 adds nothing.
// h rows of w floats, stride_bytes apart.
void add_disparity_offset(float *disparity, int32_t w, int32_t h, int64_t stride_bytes, int32_t right_shift_px);

// The left-right check (_checked_disparity): left is the disparity of the left
// eye on the whole canvas, mirrored the output of the second pass on the
// mirrored pair (the right eye's disparity, mirrored); both w x h floats. A pixel
// is kept where the right eye, at the place left points to, reports the same
// disparity within tolerance_px (left_right_consistent: cv::remap INTER_LINEAR,
// outside the canvas -1e6); the others are 0. The valid region (pad_x, pad_y,
// valid_w, valid_h) of the result is written to out (valid_h rows of valid_w
// floats, out_stride_bytes apart). The work maps are this object's, reused
// while the canvas size stays. DepzError invalid_argument for a region outside
// the canvas.
class LeftRightCheck {
 public:
  void run(const float *left, const float *mirrored, int32_t w, int32_t h, double tolerance_px, int32_t pad_x,
           int32_t pad_y, int32_t valid_w, int32_t valid_h, float *out, int64_t out_stride_bytes);

  // left_right_consistent alone: keep (w x h bytes, 1 where consistent) of left
  // against the right eye's own disparity right (not mirrored).
  void consistent(const cv::Mat &left, const cv::Mat &right, double tolerance_px, cv::Mat &keep);

 private:
  cv::Mat right_, xs_, ys_, seen_, keep_;
};

}  // namespace depz::depth
