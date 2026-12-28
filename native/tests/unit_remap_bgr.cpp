// SPDX-License-Identifier: Apache-2.0
//
// The rectification's own kernel gives cv::remap's bytes (sources/remap_bgr.hpp): every fraction, pixels at
// and past every edge, coordinates far outside, pictures of a few pixels, an eye inside a wider picture.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#include "sources/remap_bgr.hpp"

namespace {

void check_same(const cv::Mat &src, const cv::Mat &xy, const cv::Mat &index) {
  for (const int border : {cv::BORDER_REPLICATE, cv::BORDER_CONSTANT}) {
    cv::Mat want;
    cv::remap(src, want, xy, index, cv::INTER_LINEAR, border, cv::Scalar(0, 0, 0));
    // one byte more a row: what the kernel must not touch
    cv::Mat whole(xy.rows, xy.cols * 3 + 1, CV_8UC1, cv::Scalar(77));
    cv::Mat got(xy.rows, xy.cols, CV_8UC3, whole.data, whole.step[0]);
    const unsigned char *const place = got.data;
    depz::sources::remap_bgr(src, got, xy, index, border);
    CHECK(got.data == place);
    CHECK(cv::norm(want, got, cv::NORM_INF) == 0);
    CHECK(cv::countNonZero(whole.col(whole.cols - 1) != 77) == 0);
  }
}

cv::Mat noise(int w, int h) {
  cv::Mat m(h, w, CV_8UC3);
  cv::theRNG().fill(m, cv::RNG::UNIFORM, 0, 256);
  return m;
}

}  // namespace

TEST_CASE("random maps over the whole picture and its edges") {
  cv::theRNG().state = 7;
  for (const cv::Size s : {cv::Size(640, 360), cv::Size(97, 41), cv::Size(3, 3), cv::Size(2, 2), cv::Size(1, 1)}) {
    const cv::Mat src = noise(s.width, s.height);
    cv::Mat x(200, 333, CV_32F), y(200, 333, CV_32F), xy, index;
    cv::randu(x, -3, s.width + 3);
    cv::randu(y, -3, s.height + 3);
    cv::convertMaps(x, y, xy, index, CV_16SC2);
    check_same(src, xy, index);
  }
}

TEST_CASE("coordinates far outside") {
  const cv::Mat src = noise(64, 48);
  cv::Mat x(50, 70, CV_32F), y(50, 70, CV_32F), xy, index;
  cv::randu(x, -32000, 32000);
  cv::randu(y, -32000, 32000);
  cv::convertMaps(x, y, xy, index, CV_16SC2);
  check_same(src, xy, index);
}

TEST_CASE("every fraction, on full black and white steps") {
  cv::Mat src(4, 4, CV_8UC3);
  for (int y = 0; y < 4; y++)
    for (int x = 0; x < 4; x++)
      src.at<cv::Vec3b>(y, x) = {uchar((x + y) % 2 * 255), uchar(x % 2 * 255), uchar(y % 2 * 254 + 1)};
  cv::Mat xy(32, 33, CV_16SC2), index(32, 33, CV_16UC1);
  for (int fy = 0; fy < 32; fy++)
    for (int fx = 0; fx < 33; fx++) {
      xy.at<cv::Vec2s>(fy, fx) = {1, 1};
      index.at<ushort>(fy, fx) = static_cast<ushort>(fy * 32 + fx % 32);
    }
  check_same(src, xy, index);
}

TEST_CASE("the right eye inside a side by side picture") {
  const cv::Mat both = noise(400, 120);
  const cv::Mat right = both(cv::Rect(200, 0, 200, 120));
  cv::Mat x(120, 200, CV_32F), y(120, 200, CV_32F), xy, index;
  for (int r = 0; r < 120; r++)
    for (int c = 0; c < 200; c++) {
      x.at<float>(r, c) = 1.02f * static_cast<float>(c) - 1.7f;
      y.at<float>(r, c) = 1.01f * static_cast<float>(r) + 0.02f * static_cast<float>(c) - 1.3f;
    }
  cv::convertMaps(x, y, xy, index, CV_16SC2);
  check_same(right, xy, index);
}
