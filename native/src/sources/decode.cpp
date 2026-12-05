// SPDX-License-Identifier: Apache-2.0
//
// Decoding through OpenCV, as the reference: see decode.hpp.
#include "sources/decode.hpp"

#include <cstring>
#include <opencv2/core.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <string>
#include <vector>

#include "common/abi.hpp"

namespace depz::sources {

namespace {

Bgr from_mat(const cv::Mat &m) {
  Bgr out;
  if (m.empty() || m.type() != CV_8UC3) return out;
  out.width = m.cols;
  out.height = m.rows;
  out.data.resize(static_cast<size_t>(m.cols) * static_cast<size_t>(m.rows) * 3);
  const size_t row = static_cast<size_t>(m.cols) * 3;
  for (int y = 0; y < m.rows; y++) std::memcpy(out.data.data() + row * static_cast<size_t>(y), m.ptr(y), row);
  return out;
}

cv::Mat view(const Bgr &b) {
  return cv::Mat(b.height, b.width, CV_8UC3, const_cast<unsigned char *>(b.data.data()));
}

cv::Mat turned(const cv::Mat &m, int32_t rotation, bool stereo) {
  const int code = rotation == 90 ? cv::ROTATE_90_COUNTERCLOCKWISE : cv::ROTATE_90_CLOCKWISE;
  cv::Mat out;
  if (!stereo) {
    cv::rotate(m, out, code);
    return out;
  }
  const int half = m.cols / 2;
  cv::Mat l, r;
  cv::rotate(m(cv::Rect(0, 0, half, m.rows)), l, code);
  cv::rotate(m(cv::Rect(half, 0, half, m.rows)), r, code);
  cv::hconcat(l, r, out);
  return out;
}

}  // namespace

bool nv12_fits(std::string_view payload, int32_t width, int32_t height) {
  if (width <= 0 || height <= 0 || width % 2 != 0 || height % 2 != 0) return false;
  return static_cast<int64_t>(payload.size()) >= static_cast<int64_t>(width) * height * 3 / 2;
}

std::string nv12_to_jpeg(std::string_view payload, int32_t width, int32_t height, int quality) {
  if (!nv12_fits(payload, width, height)) return std::string();
  cv::Mat bgr;
  cv::Mat yuv(height * 3 / 2, width, CV_8UC1, const_cast<char *>(payload.data()));
  cv::cvtColor(yuv, bgr, cv::COLOR_YUV2BGR_NV12);
  std::vector<unsigned char> buf;
  if (!cv::imencode(".jpg", bgr, buf, {cv::IMWRITE_JPEG_QUALITY, quality})) return std::string();
  return std::string(buf.begin(), buf.end());
}

std::pair<int32_t, int32_t> rotated_size(int32_t width, int32_t height, int32_t rotation, bool stereo) {
  if (rotation == 0) return {width, height};
  return stereo ? std::make_pair(2 * height, width / 2) : std::make_pair(height, width);
}

Bgr rotate_eyes(const Bgr &image, int32_t rotation, bool stereo) {
  if (rotation == 0 || image.empty()) return image;
  return from_mat(turned(view(image), rotation, stereo));
}

Bgr decode_to_bgr(std::string_view payload, std::string_view fourcc, int32_t width, int32_t height,
                  int32_t rotation, bool stereo, int32_t out_width, int32_t out_height) {
  cv::Mat bgr;
  if (fourcc == "YUYV") {
    const int64_t expected = static_cast<int64_t>(width) * height * 2;
    if (expected <= 0 || static_cast<int64_t>(payload.size()) < expected) return {};
    cv::Mat yuyv(height, width, CV_8UC2, const_cast<char *>(payload.data()));
    cv::cvtColor(yuyv, bgr, cv::COLOR_YUV2BGR_YUYV);
  } else if (fourcc == "NV12") {  // macOS: the MJPEG the system decoded (Y plane, then CbCr)
    if (!nv12_fits(payload, width, height)) return {};
    cv::Mat nv12(height * 3 / 2, width, CV_8UC1, const_cast<char *>(payload.data()));
    cv::cvtColor(nv12, bgr, cv::COLOR_YUV2BGR_NV12);
  } else {
    if (payload.empty()) return {};
    cv::Mat buf(1, static_cast<int>(payload.size()), CV_8UC1, const_cast<char *>(payload.data()));
    try {
      bgr = cv::imdecode(buf, cv::IMREAD_COLOR);
    } catch (const cv::Exception &) {
      return {};
    }
  }
  if (bgr.empty()) return {};
  if (out_width > 0 && out_height > 0 && (out_width != bgr.cols || out_height != bgr.rows)) {
    cv::Mat scaled;  // INTER_AREA: the kernel for a downscale (no aliasing)
    cv::resize(bgr, scaled, cv::Size(out_width, out_height), 0, 0, cv::INTER_AREA);
    bgr = scaled;
  }
  if (rotation != 0) bgr = turned(bgr, rotation, stereo);
  return from_mat(bgr);
}

Gray decode_to_gray(std::string_view payload, std::string_view fourcc, int32_t width, int32_t height,
                    int32_t rotation, bool stereo, int reduce) {
  if (reduce != 1 && reduce != 2 && reduce != 4 && reduce != 8)
    throw detail::DepzError(DEPZ_E_INVALID_ARGUMENT, "reduce must be 1, 2, 4 or 8, got " + std::to_string(reduce),
                            "{\"reduce\": " + std::to_string(reduce) + "}");
  cv::Mat gray;
  if (fourcc == "YUYV") {
    const int64_t expected = static_cast<int64_t>(width) * height * 2;
    if (expected <= 0 || static_cast<int64_t>(payload.size()) < expected) return {};
    cv::Mat yuyv(height, width, CV_8UC2, const_cast<char *>(payload.data()));
    cv::extractChannel(yuyv, gray, 0);
    if (reduce > 1) {
      cv::Mat small;
      cv::resize(gray, small, cv::Size(width / reduce, height / reduce), 0, 0, cv::INTER_AREA);
      gray = small;
    }
  } else if (fourcc == "NV12") {  // the Y plane is the gray picture
    if (!nv12_fits(payload, width, height)) return {};
    cv::Mat y(height, width, CV_8UC1, const_cast<char *>(payload.data()));
    if (reduce > 1)
      cv::resize(y, gray, cv::Size(width / reduce, height / reduce), 0, 0, cv::INTER_AREA);
    else
      gray = y.clone();
  } else {
    if (payload.empty()) return {};
    const int flag = reduce == 2   ? cv::IMREAD_REDUCED_GRAYSCALE_2
                     : reduce == 4 ? cv::IMREAD_REDUCED_GRAYSCALE_4
                     : reduce == 8 ? cv::IMREAD_REDUCED_GRAYSCALE_8
                                   : cv::IMREAD_GRAYSCALE;
    cv::Mat buf(1, static_cast<int>(payload.size()), CV_8UC1, const_cast<char *>(payload.data()));
    try {
      gray = cv::imdecode(buf, flag);
    } catch (const cv::Exception &) {
      return {};
    }
  }
  if (gray.empty() || gray.type() != CV_8UC1) return {};
  if (rotation != 0) gray = turned(gray, rotation, stereo);
  Gray out;
  out.width = gray.cols;
  out.height = gray.rows;
  out.data.resize(static_cast<size_t>(gray.cols) * static_cast<size_t>(gray.rows));
  for (int y = 0; y < gray.rows; y++)
    std::memcpy(out.data.data() + static_cast<size_t>(gray.cols) * static_cast<size_t>(y), gray.ptr(y),
                static_cast<size_t>(gray.cols));
  return out;
}

}  // namespace depz::sources
