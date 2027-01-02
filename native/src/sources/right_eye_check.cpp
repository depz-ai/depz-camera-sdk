// SPDX-License-Identifier: Apache-2.0
#include "sources/right_eye_check.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>

namespace depz::sources {

namespace {

constexpr int kEdgeRows = 16;
constexpr double kAlong = 3, kAlongOverApart = 10, kStill = 0.1;
constexpr int kBlack = 16, kWhite = 239;  // beyond them a good eye has no noise either
constexpr size_t kPartNeeded = 50;        // 1/50 of the eye must lie between them

// How much the eye changed between two pictures where it is neither black nor white; below 0: too little of it is.
double change_of(const std::vector<unsigned char> &before, const std::vector<unsigned char> &now) {
  size_t n = 0;
  int64_t sum = 0;
  for (size_t i = 0; i < now.size(); i++)
    if (before[i] >= kBlack && before[i] <= kWhite) {
      n++;
      sum += std::abs(now[i] - before[i]);
    }
  return n * kPartNeeded < now.size() ? -1 : static_cast<double>(sum) / static_cast<double>(n);
}

// The right half without its edge rows, packed.
std::vector<unsigned char> right_half(const Gray &pair, int &width, int &rows) {
  width = pair.width / 2;
  rows = pair.height - 2 * kEdgeRows;
  std::vector<unsigned char> out;
  if (width < 1 || rows < 2) return out;
  out.reserve(static_cast<size_t>(width) * static_cast<size_t>(rows));
  for (int y = kEdgeRows; y < kEdgeRows + rows; y++) {
    const unsigned char *row = pair.data.data() + static_cast<size_t>(y) * static_cast<size_t>(pair.width) + pair.width - width;
    out.insert(out.end(), row, row + width);
  }
  return out;
}

RowsOfEye rows_of(const std::vector<unsigned char> &eye, int width, int rows) {
  const size_t w = static_cast<size_t>(width), n = static_cast<size_t>(rows);
  std::vector<double> mean(w, 0);
  for (size_t y = 0; y < n; y++)
    for (size_t x = 0; x < w; x++) mean[x] += eye[y * w + x];
  double all = 0;
  for (double &m : mean) all += m /= rows;
  all /= width;
  RowsOfEye out;
  for (const double m : mean) out.along += (m - all) * (m - all);
  out.along = std::sqrt(out.along / width);
  std::vector<double> apart(n, 0);
  for (size_t y = 0; y < n; y++) {
    for (size_t x = 0; x < w; x++) apart[y] += std::abs(eye[y * w + x] - mean[x]);
    apart[y] /= width;
  }
  std::nth_element(apart.begin(), apart.begin() + rows / 2, apart.end());
  out.apart = apart[n / 2];
  return out;
}

}  // namespace

RowsOfEye rows_of_right_eye(const Gray &pair) {
  int width = 0, rows = 0;
  const std::vector<unsigned char> eye = right_half(pair, width, rows);
  return eye.empty() ? RowsOfEye{} : rows_of(eye, width, rows);
}

RightEyeCheck::Verdict RightEyeCheck::look(std::string_view payload, std::string_view fourcc, int32_t width,
                                           int32_t height) {
  if (verdict_ != Verdict::open) return verdict_;
  return look(decode_to_gray(payload, fourcc, width, height, EyeLayout{}, true, 1));
}

RightEyeCheck::Verdict RightEyeCheck::look(const Gray &pair) {
  if (verdict_ != Verdict::open) return verdict_;
  pictures_++;
  int width = 0, rows = 0;
  std::vector<unsigned char> eye = right_half(pair, width, rows);
  if (!eye.empty()) {
    const RowsOfEye r = rows_of(eye, width, rows);
    const bool shows = r.along >= kAlong, one_row = r.along >= kAlongOverApart * r.apart;
    if (shows && !one_row) return verdict_ = Verdict::good;
    if (shows) {
      if (before_.size() == eye.size()) {
        const double change = change_of(before_, eye);
        if (change >= kStill) return verdict_ = Verdict::good;
        if (change >= 0 && ++still_ >= kRightEyeStill) return verdict_ = Verdict::dead;
      }
      before_ = std::move(eye);
    } else {
      before_.clear();
      still_ = 0;
    }
  }
  if (pictures_ >= kRightEyePictures) verdict_ = Verdict::unknown;
  return verdict_;
}

}  // namespace depz::sources
