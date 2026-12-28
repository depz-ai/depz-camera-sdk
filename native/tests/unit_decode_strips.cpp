// SPDX-License-Identifier: Apache-2.0
//
// decode_to_bgr of a JPEG with restart marks (a camera's): its strips decoded side by side are the
// picture cv::imdecode makes in one piece, byte for byte, whatever the interval; a damaged one ends as it does
// with one thread.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cstring>
#include <opencv2/core.hpp>
#include <opencv2/core/utility.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>
#include <string>
#include <string_view>
#include <vector>

#include "sources/decode.hpp"

namespace {

using depz::sources::Bgr;

std::string jpeg_of(int w, int h, int interval, int sampling) {
  cv::Mat picture(h, w, CV_8UC3), noise(h, w, CV_8UC3);
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++)
      picture.at<cv::Vec3b>(y, x) = {uchar(x * 255 / w), uchar(y * 255 / h), uchar((x / 7 + y / 5) % 2 * 200)};
  cv::theRNG().fill(noise, cv::RNG::UNIFORM, 0, 60);
  picture += noise;
  std::vector<unsigned char> out;
  REQUIRE(cv::imencode(".jpg", picture, out,
                       {cv::IMWRITE_JPEG_QUALITY, 92, cv::IMWRITE_JPEG_RST_INTERVAL, interval,
                        cv::IMWRITE_JPEG_SAMPLING_FACTOR, sampling}));
  return {out.begin(), out.end()};
}

Bgr decode(std::string_view jpeg, int threads) {
  cv::setNumThreads(threads);
  Bgr out = depz::sources::decode_to_bgr(jpeg, "MJPG", 0, 0, {}, true);
  cv::setNumThreads(4);
  return out;
}

bool same(const Bgr &a, const cv::Mat &b) {
  return a.width == b.cols && a.height == b.rows && b.isContinuous() &&
         std::memcmp(a.data.data(), b.data, a.data.size()) == 0;
}

cv::Mat in_one_piece(const std::string &jpeg) {
  return cv::imdecode(std::vector<unsigned char>(jpeg.begin(), jpeg.end()), cv::IMREAD_COLOR);
}

}  // namespace

TEST_CASE("the strips are the picture of one piece") {
  struct Case {
    int w, h, interval;
  };
  // 2560x720: 160 blocks a row. A camera's interval is 80; a whole row, three rows, one that
  // begins a row only now and then, one block; heights that end inside a block.
  for (const Case &c : {Case{2560, 720, 80}, Case{2560, 720, 160}, Case{2560, 720, 480}, Case{2560, 720, 7},
                        Case{1280, 720, 1}, Case{1280, 722, 40}, Case{1286, 361, 27}, Case{2560, 90, 80},
                        Case{3840, 1080, 120}, Case{1280, 720, 65535}}) {
    for (const int sampling : {cv::IMWRITE_JPEG_SAMPLING_FACTOR_422, cv::IMWRITE_JPEG_SAMPLING_FACTOR_420,
                               cv::IMWRITE_JPEG_SAMPLING_FACTOR_444}) {
      CAPTURE(c.w);
      CAPTURE(c.h);
      CAPTURE(c.interval);
      CAPTURE(sampling);
      const std::string jpeg = jpeg_of(c.w, c.h, c.interval, sampling);
      const cv::Mat want = in_one_piece(jpeg);
      for (const int threads : {1, 2, 3, 4, 8}) CHECK(same(decode(jpeg, threads), want));
    }
  }
}

TEST_CASE("a camera's header lets it go in strips, a photo's orientation does not") {
  const std::string plain = jpeg_of(2560, 720, 80, cv::IMWRITE_JPEG_SAMPLING_FACTOR_422);
  // every DEPZ camera's: an application segment of 6 zero bytes
  const std::string camera = plain.substr(0, 2) + std::string("\xff\xe1\x00\x08\0\0\0\0\0\0", 10) + plain.substr(2);
  // Exif, one entry: orientation 6 (a quarter turn)
  const std::string exif("\xff\xe1\x00\x22" "Exif\0\0" "II*\0\x08\0\0\0" "\x01\0" "\x12\x01\x03\0\x01\0\0\0\x06\0\0\0" "\0\0\0\0", 36);
  const std::string photo = plain.substr(0, 2) + exif + plain.substr(2);
  cv::setNumThreads(4);
  CHECK(depz::sources::jpeg_strips(plain) == 4);
  CHECK(depz::sources::jpeg_strips(camera) == 4);
  CHECK(depz::sources::jpeg_strips(photo) == 0);
  CHECK(depz::sources::jpeg_strips(jpeg_of(2560, 720, 80, cv::IMWRITE_JPEG_SAMPLING_FACTOR_420)) == 0);
  CHECK(same(decode(camera, 4), in_one_piece(camera)));
  CHECK(in_one_piece(photo).cols == 720);  // (turned)
  CHECK(same(decode(photo, 4), in_one_piece(photo)));
  cv::setNumThreads(0);  // no parallel work at all (macOS' pool does not know 1)
  CHECK(depz::sources::jpeg_strips(camera) == 0);
  cv::setNumThreads(4);
}

TEST_CASE("a damaged picture ends as with one thread") {
  const std::string good = jpeg_of(2560, 720, 80, cv::IMWRITE_JPEG_SAMPLING_FACTOR_422);
  cv::theRNG().state = 11;
  int pictures = 0, none = 0;
  for (int k = 0; k < 60; k++) {
    std::string bad = good;
    const int at = cv::theRNG().uniform(700, static_cast<int>(good.size()) - 3000);
    if (k % 3 == 0) bad.erase(static_cast<size_t>(at), static_cast<size_t>(cv::theRNG().uniform(1, 2500)));
    if (k % 3 == 1) bad[static_cast<size_t>(at)] = static_cast<char>(cv::theRNG().uniform(0, 255));
    if (k % 3 == 2) std::memset(&bad[static_cast<size_t>(at)], 0, 100);
    const Bgr one = decode(bad, 1), many = decode(bad, 4);
    CHECK(one.width == many.width);
    CHECK(one.data == many.data);
    (one.empty() ? none : pictures)++;
  }
  CHECK(pictures > 0);
  CHECK(none > 0);
}

TEST_CASE("the eyes swapped and the picture made smaller, from strips") {
  const std::string jpeg = jpeg_of(2560, 720, 80, cv::IMWRITE_JPEG_SAMPLING_FACTOR_422);
  depz::sources::EyeLayout eyes;
  eyes.swapped = true;
  const Bgr got = depz::sources::decode_to_bgr(jpeg, "MJPG", 0, 0, eyes, true, 1280, 360);
  cv::Mat small, want;
  cv::resize(in_one_piece(jpeg), small, cv::Size(1280, 360), 0, 0, cv::INTER_AREA);
  cv::hconcat(small.colRange(640, 1280), small.colRange(0, 640), want);
  CHECK(same(got, want));
}
