// SPDX-License-Identifier: Apache-2.0
#include "depth/disparity_rules.hpp"

#include <cmath>

#include <opencv2/imgproc.hpp>

#include "common/abi.hpp"

namespace depz::depth {

namespace {
float *row(float *base, int64_t stride_bytes, int32_t y) {
  return reinterpret_cast<float *>(reinterpret_cast<uint8_t *>(base) + y * stride_bytes);
}
}  // namespace

void add_disparity_offset(float *disparity, int32_t w, int32_t h, int64_t stride_bytes, int32_t right_shift_px) {
  // np.where(isfinite(out) & (out > 0), out, 0): a model's map, finite and positive or 0
  // (porting.md N6a); then, with a shift,
  // np.where(out > DISPARITY_VALID_PX, out + np.float32(shift), np.float32(0.0))
  const float shift = static_cast<float>(right_shift_px);
  for (int32_t y = 0; y < h; y++) {
    float *d = row(disparity, stride_bytes, y);
    for (int32_t x = 0; x < w; x++) {
      const float v = std::isfinite(d[x]) && d[x] > 0.0f ? d[x] : 0.0f;
      d[x] = right_shift_px == 0 ? v : (v > kDisparityValidPx ? v + shift : 0.0f);
    }
  }
}

void LeftRightCheck::consistent(const cv::Mat &left, const cv::Mat &right, double tolerance_px, cv::Mat &keep) {
  const int h = left.rows, w = left.cols;
  // xs = arange(w, float32)[None, :] - left; ys = arange(h, float32)[:, None] (float32)
  xs_.create(h, w, CV_32FC1);
  ys_.create(h, w, CV_32FC1);
  for (int y = 0; y < h; y++) {
    const float *l = left.ptr<float>(y);
    float *xr = xs_.ptr<float>(y), *yr = ys_.ptr<float>(y);
    for (int x = 0; x < w; x++) {
      xr[x] = static_cast<float>(x) - l[x];
      yr[x] = static_cast<float>(y);
    }
  }
  cv::remap(right, seen_, xs_, ys_, cv::INTER_LINEAR, cv::BORDER_CONSTANT, cv::Scalar(-1e6));
  // np.abs(seen - left) <= np.float32(tolerance_px)
  const float tol = static_cast<float>(tolerance_px);
  keep.create(h, w, CV_8UC1);
  for (int y = 0; y < h; y++) {
    const float *s = seen_.ptr<float>(y), *l = left.ptr<float>(y);
    uint8_t *k = keep.ptr<uint8_t>(y);
    for (int x = 0; x < w; x++) k[x] = std::fabs(s[x] - l[x]) <= tol ? 1 : 0;
  }
}

void LeftRightCheck::run(const float *left, const float *mirrored, int32_t w, int32_t h, double tolerance_px,
                         int32_t pad_x, int32_t pad_y, int32_t valid_w, int32_t valid_h, float *out,
                         int64_t out_stride_bytes) {
  if (left == nullptr || mirrored == nullptr || out == nullptr || w <= 0 || h <= 0)
    throw detail::DepzError(DEPZ_E_INVALID_ARGUMENT, "the left-right check needs two maps and an output");
  if (pad_x < 0 || pad_y < 0 || valid_w <= 0 || valid_h <= 0 || pad_x > w - valid_w || pad_y > h - valid_h ||
      out_stride_bytes < static_cast<int64_t>(valid_w) * 4)
    throw detail::DepzError(DEPZ_E_INVALID_ARGUMENT, "the valid region is not inside the canvas");
  // Headers over the caller's maps (read only, not copied).
  const cv::Mat l(h, w, CV_32FC1, const_cast<float *>(left));
  const cv::Mat m(h, w, CV_32FC1, const_cast<float *>(mirrored));
  cv::flip(m, right_, 1);  // right = mirrored[:, ::-1]
  consistent(l, right_, tolerance_px, keep_);
  // np.where(keep, left, 0), then the valid region
  for (int32_t y = 0; y < valid_h; y++) {
    const float *src = l.ptr<float>(pad_y + y) + pad_x;
    const uint8_t *k = keep_.ptr<uint8_t>(pad_y + y) + pad_x;
    float *dst = row(out, out_stride_bytes, y);
    for (int32_t x = 0; x < valid_w; x++) dst[x] = k[x] ? src[x] : 0.0f;
  }
}

}  // namespace depz::depth
