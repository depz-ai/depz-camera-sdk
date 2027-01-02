// SPDX-License-Identifier: Apache-2.0
//
// Made pictures of both eyes of a Clarity at 60 (tests): a room with the camera's noise, and the right eye as it
// is when its sensor sends no row: one row all the way down, the same in every picture.
#pragma once

#include <cmath>
#include <functional>
#include <random>
#include <string>
#include <vector>

#include <opencv2/imgcodecs.hpp>

namespace depz::testing {

using Scene = std::function<double(int x, int y)>;  // the grey level of an eye's pixel, before noise

inline double room(int x, int y) {
  return 110 + 40 * std::sin(x * 0.05) + 30 * std::sin(y * 0.09 + x * 0.01) + ((x / 40 + y / 30) % 2 ? 20 : 0);
}
// The row the right eye repeats: with things along it, the levels of the one kept.
inline double dead_row(int x, int) { return 120 + 35 * std::sin(x * 0.03) + 12 * std::sin(x * 0.4); }

// Both eyes side by side as a JPEG; noise: the standard deviation, other in every picture (`number`).
inline std::string pair_jpeg(int number, const Scene &left, double left_noise, const Scene &right, double right_noise,
                             int eye_w = 640, int eye_h = 360) {
  std::mt19937 rng(static_cast<unsigned>(number) + 1);
  std::normal_distribution<double> gauss;
  cv::Mat m(eye_h, 2 * eye_w, CV_8UC3);
  for (int y = 0; y < eye_h; y++)
    for (int x = 0; x < 2 * eye_w; x++) {
      const bool r = x >= eye_w;
      const double v = (r ? right : left)(r ? x - eye_w : x, y) + gauss(rng) * (r ? right_noise : left_noise);
      const auto g = cv::saturate_cast<unsigned char>(v);
      m.at<cv::Vec3b>(y, x) = {g, g, g};
    }
  std::vector<unsigned char> out;
  cv::imencode(".jpg", m, out, {cv::IMWRITE_JPEG_QUALITY, 85});
  return {out.begin(), out.end()};
}
inline std::string good_pair(int number, int w = 640, int h = 360) { return pair_jpeg(number, room, 1, room, 1, w, h); }
inline std::string dead_pair(int number, int w = 640, int h = 360) { return pair_jpeg(number, room, 1, dead_row, 0, w, h); }

}  // namespace depz::testing
