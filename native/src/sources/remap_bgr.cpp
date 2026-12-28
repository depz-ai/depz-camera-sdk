// SPDX-License-Identifier: Apache-2.0
//
// See remap_bgr.hpp.
#include "sources/remap_bgr.hpp"

#include <opencv2/imgproc.hpp>

#if defined(__aarch64__) || defined(_M_ARM64)
#define DEPZ_REMAP_NEON 1
#include <arm_neon.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#endif

namespace depz::sources {

#ifdef DEPZ_REMAP_NEON
namespace {

// A map's entry: the whole pixel (x, y) and the fraction, fy * 32 + fx in 1/32 pixel. OpenCV's
// weights are the products of (32 - fx, fx) and (32 - fy, fy) in 1/1024, its rounding is to the
// nearest, halves up: (sum + 512) >> 10.

// A pixel whose neighbours may lie outside the picture (or whose bytes end it).
void edge_pixel(const cv::Mat &src, int x, int y, int fx, int fy, bool replicate, unsigned char *out) {
  const auto at = [&](int px, int py, int c) -> int {
    if (px < 0 || px >= src.cols || py < 0 || py >= src.rows) {
      if (!replicate) return 0;
      px = std::clamp(px, 0, src.cols - 1);
      py = std::clamp(py, 0, src.rows - 1);
    }
    return src.ptr(py)[3 * px + c];
  };
  for (int c = 0; c < 3; c++) {
    const int top = at(x, y, c) * (32 - fx) + at(x + 1, y, c) * fx;
    const int bottom = at(x, y + 1, c) * (32 - fx) + at(x + 1, y + 1, c) * fx;
    out[c] = static_cast<unsigned char>((top * (32 - fy) + bottom * fy + 512) >> 10);
  }
}

void remap_row(const cv::Mat &src, const int16_t *xy, const uint16_t *index, int width, bool replicate,
               unsigned char *out) {
  const size_t step = src.step[0];
  for (int i = 0; i < width; i++, out += 3) {
    const int x = xy[2 * i], y = xy[2 * i + 1];
    const int fx = index[i] & 31, fy = (index[i] >> 5) & 31;
    // eight bytes are read from each row (two pixels and two bytes more), four are written
    if (x < 0 || x >= src.cols - 2 || y < 0 || y >= src.rows - 1 || i == width - 1) {
      edge_pixel(src, x, y, fx, fy, replicate, out);
      continue;
    }
    const unsigned char *top = src.data + step * static_cast<size_t>(y) + 3 * static_cast<size_t>(x);
    const uint16x8_t v = vmlal_u8(vmull_u8(vld1_u8(top), vdup_n_u8(static_cast<uint8_t>(32 - fy))),
                                  vld1_u8(top + step), vdup_n_u8(static_cast<uint8_t>(fy)));
    const uint32x4_t sum =
        vmlal_n_u16(vmull_n_u16(vget_low_u16(v), static_cast<uint16_t>(32 - fx)),
                    vget_low_u16(vextq_u16(v, v, 3)), static_cast<uint16_t>(fx));
    const uint16x4_t p = vrshrn_n_u32(sum, 10);
    const uint32_t four = vget_lane_u32(vreinterpret_u32_u8(vmovn_u16(vcombine_u16(p, p))), 0);
    std::memcpy(out, &four, sizeof four);
  }
}

}  // namespace
#endif

void remap_bgr(const cv::Mat &src, cv::Mat &dst, const cv::Mat &xy, const cv::Mat &index, int border) {
#ifdef DEPZ_REMAP_NEON
  CV_Assert(src.type() == CV_8UC3 && dst.type() == CV_8UC3 && xy.type() == CV_16SC2 && index.type() == CV_16UC1 &&
            !src.empty() && dst.size() == xy.size() && dst.size() == index.size() && dst.data != src.data &&
            (border == cv::BORDER_REPLICATE || border == cv::BORDER_CONSTANT));
  cv::parallel_for_(
      cv::Range(0, dst.rows),
      [&](const cv::Range &rows) {
        for (int y = rows.start; y < rows.end; y++)
          remap_row(src, xy.ptr<int16_t>(y), index.ptr<uint16_t>(y), dst.cols, border == cv::BORDER_REPLICATE,
                    dst.ptr(y));
      },
      // cv::remap's own stripes, but at most four: a millisecond's work each at 1280x720, and every
      // thread of OpenCV's pool that is woken spins for a while after it
      std::min(static_cast<double>(dst.total()) / (1 << 16), 4.0));
#else
  cv::remap(src, dst, xy, index, cv::INTER_LINEAR, border, cv::Scalar(0, 0, 0));
#endif
}

}  // namespace depz::sources
