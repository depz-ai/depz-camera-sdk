// SPDX-License-Identifier: Apache-2.0
#include "inference/classical_stereo.hpp"

#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>

#include <opencv2/calib3d.hpp>
#include <opencv2/imgproc.hpp>

#include "common/abi.hpp"
#include "common/controls.hpp"
#include "common/pynum.hpp"

namespace depz::classical {

namespace {

using detail::DepzError;
using detail::json_string;

[[noreturn]] void unknown_control(Kind kind, std::string_view name) {
  std::string valid;
  for (const ControlSpec &c : controls(kind)) valid += (valid.empty() ? "" : ", ") + json_string(c.name);
  throw DepzError(DEPZ_E_NOT_FOUND, "unknown control " + std::string(name) + " for " + slug(kind),
                  "{\"control\": " + json_string(name) + ", \"model\": " + json_string(slug(kind)) +
                      ", \"valid\": [" + valid + "]}");
}

}  // namespace

// The values the controls' table (classical_controls.cpp) gives without OpenCV.
static_assert(cv::StereoSGBM::MODE_SGBM == 0 && cv::StereoSGBM::MODE_HH == 1 &&
              cv::StereoSGBM::MODE_SGBM_3WAY == 2 && cv::StereoSGBM::MODE_HH4 == 3);
static_assert(cv::StereoBM::PREFILTER_NORMALIZED_RESPONSE == 0 && cv::StereoBM::PREFILTER_XSOBEL == 1);

Matcher::Matcher(Kind kind, int32_t canvas_h, int32_t canvas_w) : kind_(kind), h_(canvas_h), w_(canvas_w) {
  if (canvas_h <= 0 || canvas_w <= 0)
    throw DepzError(DEPZ_E_INVALID_ARGUMENT, "canvas_size must be (H, W) of positive ints",
                    "{\"canvas_size\": [" + std::to_string(canvas_h) + ", " + std::to_string(canvas_w) + "]}");
  controls_reset();
}

Matcher::~Matcher() = default;

std::string Matcher::label() const {
  return std::string(kind_ == Kind::sgbm ? "SGBM" : "StereoBM") + " (" + std::to_string(h_) + "x" +
         std::to_string(w_) + ")";
}

size_t Matcher::index_of(std::string_view name) const {
  const auto cs = controls(kind_);
  for (size_t i = 0; i < cs.size(); i++)
    if (name == cs[i].name) return i;
  unknown_control(kind_, name);
}

int32_t Matcher::control(std::string_view name) const { return values_[index_of(name)]; }

int32_t Matcher::control_set(std::string_view name, double value) {
  const size_t i = index_of(name);
  const int32_t v = coerce(controls(kind_)[i], value);
  const int32_t previous = values_[i];
  values_[i] = v;
  // ClassicStereoInferenceBase.control_set (R9-02): a new matcher at once; one OpenCV
  // refuses leaves the previous value and matcher in force.
  try {
    matcher_ = factory_for_tests_ != nullptr ? factory_for_tests_(*this) : make_matcher();
  } catch (const cv::Exception &e) {
    values_[i] = previous;
    throw DepzError(DEPZ_E_INVALID_ARGUMENT, "the matcher refuses control " + std::string(name),
                    "{\"control\": " + json_string(name) + ", \"value\": " + std::to_string(v) +
                        ", \"kept\": " + std::to_string(previous) + ", \"opencv\": " + json_string(e.err) + "}");
  }
  return v;
}

void Matcher::controls_reset() {
  values_.clear();
  for (const ControlSpec &c : controls(kind_)) values_.push_back(c.default_value);
  matcher_.reset();  // made at the next compute
}

MatcherParams Matcher::params() const {
  auto at = [&](const char *n) { return values_[index_of(n)]; };
  MatcherParams p{};
  p.min_disparity = at("min_disparity");
  p.num_disparities = at("num_disparities");
  p.block_size = at("block_size");
  p.speckle_window_size = at("speckle_window_size");
  p.speckle_range = at("speckle_range");
  p.disp12_max_diff = at("disp12_max_diff");
  p.pre_filter_cap = at("pre_filter_cap");
  p.uniqueness_ratio = at("uniqueness_ratio");
  if (kind_ == Kind::sgbm) {
    // sgbm.py _rebuild_matcher: 0 = automatic, 8 and 32 x block_size^2 (one channel: gray);
    // P2 above P1.
    const int32_t bs = p.block_size;
    p.p1 = at("P1") > 0 ? at("P1") : 8 * bs * bs;
    p.p2 = at("P2") > 0 ? at("P2") : 32 * bs * bs;
    if (p.p2 <= p.p1) p.p2 = p.p1 + 1;
    p.mode = at("mode");
  } else {
    p.pre_filter_type = at("pre_filter_type");
    p.pre_filter_size = at("pre_filter_size");
    p.texture_threshold = at("texture_threshold");
  }
  return p;
}

cv::Ptr<cv::StereoMatcher> Matcher::make_matcher() const {
  const MatcherParams p = params();
  if (kind_ == Kind::sgbm) {
    return cv::StereoSGBM::create(p.min_disparity, p.num_disparities, p.block_size, p.p1, p.p2, p.disp12_max_diff,
                                      p.pre_filter_cap, p.uniqueness_ratio, p.speckle_window_size, p.speckle_range,
                                      p.mode);
  } else {
    // stereo_bm.py _rebuild_matcher: create(numDisparities, blockSize), then the setters in its order.
    cv::Ptr<cv::StereoBM> m = cv::StereoBM::create(p.num_disparities, p.block_size);
    m->setMinDisparity(p.min_disparity);
    m->setPreFilterType(p.pre_filter_type);
    m->setPreFilterSize(p.pre_filter_size);
    m->setPreFilterCap(p.pre_filter_cap);
    m->setTextureThreshold(p.texture_threshold);
    m->setUniquenessRatio(p.uniqueness_ratio);
    m->setSpeckleWindowSize(p.speckle_window_size);
    m->setSpeckleRange(p.speckle_range);
    m->setDisp12MaxDiff(p.disp12_max_diff);
    return m;
  }
}

void Matcher::compute(const BgrView &left, const BgrView &right, const ValidRegion &region, float *out,
                      int64_t out_stride_bytes) {
  for (const BgrView *v : {&left, &right})
    if (v->data == nullptr || v->width != w_ || v->height != h_ || v->stride < 3 * static_cast<int64_t>(w_))
      throw DepzError(DEPZ_E_INVALID_ARGUMENT, "the matcher takes two BGR pictures of its canvas size",
                      "{\"canvas_size\": [" + std::to_string(h_) + ", " + std::to_string(w_) + "], \"given\": [" +
                          std::to_string(v->height) + ", " + std::to_string(v->width) + "]}");
  if (region.pad_x < 0 || region.pad_y < 0 || region.valid_w <= 0 || region.valid_h <= 0 ||
      region.pad_x > w_ - region.valid_w || region.pad_y > h_ - region.valid_h)
    throw DepzError(DEPZ_E_INVALID_ARGUMENT, "the valid region is not inside the canvas");
  if (out == nullptr || out_stride_bytes < static_cast<int64_t>(region.valid_w) * 4)
    throw DepzError(DEPZ_E_INVALID_ARGUMENT, "the disparity needs valid_w floats a row");
  if (!matcher_) matcher_ = make_matcher();

  // ClassicStereoInferenceBase.submit: cv2.cvtColor(BGR2GRAY) of each eye, then compute
  // (CV_16S, 16 x the disparity). cv::Mat headers over the caller's bytes, not copied; the
  // gray pictures and the output are this object's, reused while the canvas stays.
  const cv::Mat l(h_, w_, CV_8UC3, const_cast<uint8_t *>(left.data), static_cast<size_t>(left.stride));
  const cv::Mat r(h_, w_, CV_8UC3, const_cast<uint8_t *>(right.data), static_cast<size_t>(right.stride));
  try {
    cv::cvtColor(l, gray_l_, cv::COLOR_BGR2GRAY);
    cv::cvtColor(r, gray_r_, cv::COLOR_BGR2GRAY);
    matcher_->compute(gray_l_, gray_r_, raw_);
  } catch (const cv::Exception &e) {
    throw DepzError(DEPZ_E_INVALID_ARGUMENT, "OpenCV refuses the matcher's parameters for this picture",
                    "{\"model\": " + json_string(slug(kind_)) + ", \"opencv\": " + json_string(e.err) + "}");
  }
  if (raw_.type() != CV_16SC1 || raw_.rows != h_ || raw_.cols != w_)
    throw DepzError(DEPZ_E_INTERNAL, "the matcher's output is not the canvas's int16 map");

  // postprocess: below the search range (raw < min_disparity * 16: the matcher's no-match
  // marker (min_disparity - 1) * 16, positive from min_disparity 2) is invalid, 0; else
  // raw.astype(float32) / 16.0 (a float32 division: NumPy's rule for a Python float), the
  // valid region [pad_y : pad_y + valid_h, pad_x : pad_x + valid_w].
  const int32_t floor = params().min_disparity * 16;
  for (int32_t y = 0; y < region.valid_h; y++) {
    const int16_t *src = raw_.ptr<int16_t>(region.pad_y + y) + region.pad_x;
    float *dst = reinterpret_cast<float *>(reinterpret_cast<uint8_t *>(out) + y * out_stride_bytes);
    for (int32_t x = 0; x < region.valid_w; x++)
      dst[x] = src[x] < floor ? 0.0f : static_cast<float>(src[x]) / 16.0f;
  }
}

}  // namespace depz::classical
