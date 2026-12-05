// SPDX-License-Identifier: Apache-2.0
//
// The classical stereo matchers (open): the reference's SgbmInference ("sgbm",
// inference/inferences/sgbm.py) and StereoBMInference ("stereo-bm",
// stereo_bm.py) on their common base ClassicStereoInferenceBase
// (inference/base.py). The matching itself is OpenCV's cv::StereoSGBM /
// cv::StereoBM (calib3d), never reimplemented (contracts/sdk/porting.md); what is
// ported is the wrapper: the controls (descriptors, defaults, ranges, the
// coercion of ControlOwner._coerce), the parameter mapping (SGBM's automatic
// P1 / P2), the conversion to gray (cv::cvtColor BGR -> gray), and the
// postprocess (the int16 output / 16 as float32, cut to the canvas layout's
// valid region).
// Parity: contracts/imaging/classical_depth.json (family classical-depth), exact.
//
// Internal C++, not the C ABI: the pipeline's wiring (the depth stage, the
// inference's controls) comes after the reference's Stage (porting.md, N6a).
#pragma once

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include <opencv2/core.hpp>

#include "inference/classical_controls.hpp"

namespace cv {
class StereoMatcher;
}

namespace depz::classical {

// Where the valid region of the canvas is (CanvasLayout pad_x, pad_y, valid_w, valid_h).
struct ValidRegion {
  int32_t pad_x = 0, pad_y = 0, valid_w = 0, valid_h = 0;
};

// An 8-bit BGR picture over the caller's bytes (3 bytes a pixel, rows stride bytes apart).
struct BgrView {
  const uint8_t *data = nullptr;
  int32_t width = 0, height = 0;
  int64_t stride = 0;
};

// The parameters the OpenCV matcher is given (what its getters read back).
struct MatcherParams {
  int32_t min_disparity, num_disparities, block_size, speckle_window_size, speckle_range, disp12_max_diff;
  int32_t pre_filter_cap, uniqueness_ratio;
  int32_t p1, p2, mode;                                          // SGBM
  int32_t pre_filter_type, pre_filter_size, texture_threshold;   // StereoBM
};

// A matcher on a fixed canvas: SgbmInference / StereoBMInference(canvas_size).
// One object per stream, used from one thread at a time (as the reference's,
// which the pipeline's worker alone calls). The OpenCV matcher, the gray
// pictures and the int16 output are kept and reused from call to call; the
// matcher is made at the first compute and made anew at each control change
// (as the reference's _rebuild_matcher).
class Matcher {
 public:
  // canvas_h, canvas_w > 0, else DepzError invalid_argument (the reference's ValueError).
  Matcher(Kind kind, int32_t canvas_h, int32_t canvas_w);
  ~Matcher();
  Matcher(const Matcher &) = delete;
  Matcher &operator=(const Matcher &) = delete;

  Kind kind() const noexcept { return kind_; }
  int32_t canvas_h() const noexcept { return h_; }
  int32_t canvas_w() const noexcept { return w_; }
  // The instance's label: "SGBM (360x640)", "StereoBM (360x640)".
  std::string label() const;

  // The value in force of a control (DepzError not_found for an unknown name).
  int32_t control(std::string_view name) const;
  // control_set: coerce (above), store, make the new matcher. Returns the value
  // stored. Unknown name: DepzError not_found (the reference's KeyError); a value
  // OpenCV refuses at making the matcher: DepzError invalid_argument with the
  // previous value and matcher kept (R9-02).
  int32_t control_set(std::string_view name, double value);
  // Every control back to its default.
  void controls_reset();
  // What the OpenCV matcher is given for the controls in force.
  MatcherParams params() const;

  // submit + postprocess: left and right are canvas-sized BGR pictures; the
  // disparity of the valid region (canvas pixels, float32; 0 where the matcher
  // finds no match or below min_disparity) is written to out, region.valid_h rows of
  // region.valid_w floats, out_stride_bytes apart. DepzError invalid_argument for
  // pictures of another size or a region outside the canvas; DepzError
  // invalid_argument with details {"opencv": ...} where OpenCV refuses the
  // parameters for this picture (the reference's cv2.error).
  void compute(const BgrView &left, const BgrView &right, const ValidRegion &region, float *out,
               int64_t out_stride_bytes);

  // The matcher's int16 output of the last compute (16 x disparity, the whole canvas).
  const cv::Mat &raw() const noexcept { return raw_; }

 private:
  cv::Ptr<cv::StereoMatcher> make_matcher() const;
  size_t index_of(std::string_view name) const;

  // Unit tests only (tests/unit_classical.cpp defines MatcherTestAccess; nothing else
  // does): makes the matcher in place of make_matcher, to reach control_set's rollback,
  // which OpenCV's create never takes for a coerced value (the reference's test patches
  // cv2.StereoSGBM_create the same way).
  friend struct MatcherTestAccess;
  cv::Ptr<cv::StereoMatcher> (*factory_for_tests_)(const Matcher &) = nullptr;

  Kind kind_;
  int32_t h_, w_;
  std::vector<int32_t> values_;     // per control, in controls(kind) order
  cv::Ptr<cv::StereoMatcher> matcher_;
  cv::Mat gray_l_, gray_r_, raw_;
};

}  // namespace depz::classical
