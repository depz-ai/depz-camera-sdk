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

cv::Mat turn_one(const cv::Mat &m, int32_t rotation) {
  if (rotation == 0) return m;
  cv::Mat out;
  cv::rotate(m, out, rotation == 90 ? cv::ROTATE_90_COUNTERCLOCKWISE : cv::ROTATE_90_CLOCKWISE);
  return out;
}

// rotate_eyes on a picture (any type): each eye from its half, turned
cv::Mat upright(const cv::Mat &m, const EyeLayout &eyes, bool stereo) {
  if (eyes.identity()) return m;
  check_eye_layout(eyes);
  if (!stereo) return turn_one(m, eyes.swapped ? eyes.rotations[1] : eyes.rotations[0]);
  const int half = m.cols / 2;
  const cv::Mat first = m(cv::Rect(0, 0, half, m.rows)), second = m(cv::Rect(half, 0, half, m.rows));
  const cv::Mat &left = eyes.swapped ? second : first, &right = eyes.swapped ? first : second;
  cv::Mat out;
  cv::hconcat(turn_one(left, eyes.rotations[0]), turn_one(right, eyes.rotations[1]), out);
  return out;
}

bool sensor_rotation(int32_t r) { return r == 0 || r == 90 || r == -90; }

}  // namespace

bool jpeg_is_whole(std::string_view payload) {
  using namespace std::string_view_literals;
  constexpr std::string_view kStart = "\xff\xd8"sv, kEnd = "\xff\xd9"sv;
  if (payload.substr(0, 2) != kStart) return false;
  return payload.substr(payload.size() - 2) == kEnd || payload.rfind(kEnd) != std::string_view::npos;
}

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

void check_eye_layout(const EyeLayout &eyes) {
  const int32_t l = eyes.rotations[0], r = eyes.rotations[1];
  if (sensor_rotation(l) && sensor_rotation(r) && (l != 0) == (r != 0)) return;
  const std::string got = "(" + std::to_string(l) + ", " + std::to_string(r) + ")";
  throw detail::DepzError(DEPZ_E_INVALID_ARGUMENT,
                          "eye rotations must be two of (0, 90, -90), both 0 or both turned, got " + got);
}

std::pair<int32_t, int32_t> rotated_size(int32_t width, int32_t height, const EyeLayout &eyes, bool stereo) {
  if (!eyes.turned()) return {width, height};
  return stereo ? std::make_pair(2 * height, width / 2) : std::make_pair(height, width);
}

Bgr decode_to_bgr(std::string_view payload, std::string_view fourcc, int32_t width, int32_t height,
                  const EyeLayout &eyes, bool stereo, int32_t out_width, int32_t out_height) {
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
    if (!jpeg_is_whole(payload)) return {};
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
  bgr = upright(bgr, eyes, stereo);
  return from_mat(bgr);
}

Gray decode_to_gray(std::string_view payload, std::string_view fourcc, int32_t width, int32_t height,
                    const EyeLayout &eyes, bool stereo, int reduce) {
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
    if (!jpeg_is_whole(payload)) return {};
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
  gray = upright(gray, eyes, stereo);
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
