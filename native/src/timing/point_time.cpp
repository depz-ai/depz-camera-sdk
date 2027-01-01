// SPDX-License-Identifier: Apache-2.0
#include "timing/point_time.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <utility>

#include "common/abi.hpp"

namespace depz::timing {

namespace {

using detail::DepzError;

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr int64_t kNoTime = INT64_MIN;
constexpr double kDisparityValidPx = 0.1;  // DISPARITY_VALID_PX: a disparity above it is one

// Inside a picture of w x h, whose pixel centres are at whole numbers (NaN: not).
bool inside(double x, double y, int32_t w, int32_t h) noexcept {
  return x >= -0.5 && x <= w - 0.5 && y >= -0.5 && y <= h - 0.5;
}

// a NaN of weight 0 does not count
double mix(double a, double b, double f) noexcept { return f == 0.0 ? a : a * (1.0 - f) + b * f; }

}  // namespace

PictureRows::PictureRows(int32_t eye_width, int32_t eye_height, bool stereo, bool right_alone,
                         const sources::EyeLayout &eyes, int32_t captured_rows, std::shared_ptr<const geometry::Calibration> cal)
    : eye_w_(eye_width), eye_h_(eye_height), stereo_(stereo), right_alone_(right_alone), rotations_(eyes.rotations),
      cal_(std::move(cal)) {
  // a one-eye frame is turned as the sensor of the left half (rotate_eyes)
  if (!stereo) rotations_.fill(eyes.swapped ? eyes.rotations[1] : eyes.rotations[0]);
  captured_rows_ = captured_rows > 0 ? captured_rows : rotations_[0] != 0 ? eye_w_ : eye_h_;
}

// The fraction of the captured frame's height at a point of the delivered raw eye.
template <typename T>
T PictureRows::raw(int eye, T x, T y) const noexcept {
  const int32_t turn = rotations_[static_cast<size_t>(eye)];
  if (turn == 90) return (x + T(0.5)) / static_cast<T>(eye_w_);  // counter-clockwise: row = delivered column
  if (turn == -90) return T(1) - (x + T(0.5)) / static_cast<T>(eye_w_);  // clockwise: right to left
  return (y + T(0.5)) / static_cast<T>(eye_h_);
}

const std::vector<float> &PictureRows::canvas(int eye) const {
  std::lock_guard<std::mutex> lock(mu_);
  std::vector<float> &got = fractions_[eye];
  if (!got.empty()) return got;
  const geometry::FixedMap *map = cal_->map(eye == 1 ? geometry::Eye::right : geometry::Eye::left);
  if (map == nullptr) throw DepzError(DEPZ_E_INTERNAL, "the frame's calibration has no canvas map of this eye");
  const size_t n = static_cast<size_t>(map->width) * static_cast<size_t>(map->height);
  std::vector<float> made(n);
  const float right = static_cast<float>(eye_w_) - 0.5f, bottom = static_cast<float>(eye_h_) - 0.5f;
  for (size_t k = 0; k < n; k++) {
    // cv::convertMaps' point (float32, exact)
    const float x = static_cast<float>(map->xy[2 * k]) + static_cast<float>(map->index[k] & 31) / 32.0f;
    const float y = static_cast<float>(map->xy[2 * k + 1]) + static_cast<float>((map->index[k] >> 5) & 31) / 32.0f;
    const bool seen = x >= -0.5f && x <= right && y >= -0.5f && y <= bottom;
    made[k] = seen ? raw<float>(eye, x, y) : std::numeric_limits<float>::quiet_NaN();
  }
  got = std::move(made);
  return got;
}

std::shared_ptr<const std::vector<uint8_t>> PictureRows::filled(int eye, int32_t picture_rows) const {
  std::lock_guard<std::mutex> lock(mu_);
  Filled &kept = filled_[eye];
  if (kept.pixels && kept.rows == picture_rows) return kept.pixels;
  const geometry::FixedMap *map =
      cal_ ? cal_->map(eye == 1 ? geometry::Eye::right : geometry::Eye::left) : nullptr;
  if (cal_ && map == nullptr) throw DepzError(DEPZ_E_INTERNAL, "the frame's calibration has no canvas map of this eye");
  const int32_t w = map != nullptr ? map->width : eye_w_, h = map != nullptr ? map->height : eye_h_;
  // The remap mixes a point with the next row, a frame scaled down mixes the rows of a pixel (map: 1/32 px).
  const int32_t delivered = rotations_[static_cast<size_t>(eye)] != 0 ? eye_w_ : eye_h_;
  const double scale = static_cast<double>(captured_rows_) / delivered;
  const double last = picture_rows - 1 - std::max(0.0, (scale - 1) / 2) + 0.02;
  auto made = std::make_shared<std::vector<uint8_t>>(static_cast<size_t>(w) * static_cast<size_t>(h));
  for (size_t k = 0; k < made->size(); k++) {
    double x = static_cast<double>(k % static_cast<size_t>(w)), y = static_cast<double>(k / static_cast<size_t>(w));
    if (map != nullptr) {
      x = map->xy[2 * k] + (map->index[k] & 31) / 32.0;
      y = map->xy[2 * k + 1] + ((map->index[k] >> 5) & 31) / 32.0;
    }
    // outside the eye: what a border repeats is its edge
    x = std::clamp(x, 0.0, static_cast<double>(eye_w_ - 1));
    y = std::clamp(y, 0.0, static_cast<double>(eye_h_ - 1));
    (*made)[k] = raw<double>(eye, x, y) * captured_rows_ - 0.5 > last ? 1 : 0;
  }
  kept = {picture_rows, std::move(made)};
  return kept.pixels;
}

void PictureRows::hidden(int32_t picture_rows, bool in_right_eye, const float *disparity, int32_t right_shift_px,
                         int32_t w, int32_t h, uint8_t *hidden) const {
  const int eye = in_right_eye && stereo_ ? 1 : 0;
  const auto own = filled(eye, picture_rows);
  const auto other = disparity != nullptr && stereo_ ? filled(1 - eye, picture_rows) : nullptr;
  const geometry::CanvasLayout *l = cal_ ? cal_->layout() : nullptr;
  const int32_t pad_x = l != nullptr ? l->pad_x : 0, pad_y = l != nullptr ? l->pad_y : 0;
  const geometry::FixedMap *map = cal_ ? cal_->map(geometry::Eye::left) : nullptr;  // both eyes' are one size
  const int32_t cw = map != nullptr ? map->width : eye_w_, ch = map != nullptr ? map->height : eye_h_;
  if (pad_x < 0 || pad_y < 0 || pad_x + w > cw || pad_y + h > ch)
    throw DepzError(DEPZ_E_INTERNAL, "a depth picture that is not a part of its canvas");
  for (int32_t y = 0; y < h; y++) {
    const size_t row = static_cast<size_t>(y + pad_y) * static_cast<size_t>(cw);
    for (int32_t x = 0; x < w; x++) {
      const size_t k = static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x);
      uint8_t v = (*own)[row + static_cast<size_t>(x + pad_x)];
      if (v == 0 && other && disparity[k] > kDisparityValidPx) {
        const double there = x + pad_x - static_cast<double>(disparity[k]) + right_shift_px;
        const auto col = static_cast<int32_t>(std::clamp(there + 0.5, 0.0, static_cast<double>(cw - 1)));
        v = (*other)[row + static_cast<size_t>(col)];
      }
      hidden[k] = v;
    }
  }
}

double PictureRows::canvas_at(const std::vector<float> &table, double x, double y) const noexcept {
  const geometry::FixedMap &size = *cal_->map(geometry::Eye::left);  // both eyes' maps are the canvas's size
  const int32_t w = size.width, h = size.height;
  if (!inside(x, y, w, h)) return kNaN;
  x = std::clamp(x, 0.0, static_cast<double>(w - 1));
  y = std::clamp(y, 0.0, static_cast<double>(h - 1));
  const auto x0 = static_cast<int32_t>(x), y0 = static_cast<int32_t>(y);
  const int32_t x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
  const double fx = x - x0, fy = y - y0;
  const auto at = [&](int32_t col, int32_t row) {
    return static_cast<double>(table[static_cast<size_t>(row) * static_cast<size_t>(w) + static_cast<size_t>(col)]);
  };
  return mix(mix(at(x0, y0), at(x1, y0), fx), mix(at(x0, y1), at(x1, y1), fx), fy);
}

PictureRows::Question PictureRows::checked(const PointTimeFrame &f, depz_picture picture, depz_eye eye) const {
  if (picture != DEPZ_PICTURE_RAW && picture != DEPZ_PICTURE_RECTIFIED && picture != DEPZ_PICTURE_DEPTH)
    throw DepzError(DEPZ_E_INVALID_ARGUMENT,
                    "picture must be DEPZ_PICTURE_RAW, _RECTIFIED or _DEPTH, got " + std::to_string(picture),
                    "{\"picture\": " + std::to_string(picture) + "}");
  if (eye != DEPZ_EYE_DEFAULT && eye != DEPZ_EYE_LEFT && eye != DEPZ_EYE_RIGHT)
    throw DepzError(DEPZ_E_INVALID_ARGUMENT, "eye is not a depz_eye: " + std::to_string(eye),
                    "{\"eye\": " + std::to_string(eye) + "}");
  if (eye == DEPZ_EYE_RIGHT && !stereo_ && !right_alone_)
    throw DepzError(DEPZ_E_INVALID_ARGUMENT, "this frame has one eye: there is no right one");
  if (eye == DEPZ_EYE_LEFT && right_alone_)
    throw DepzError(DEPZ_E_INVALID_ARGUMENT, "this frame has one eye, the right one: there is no left one");
  Question q{};
  q.picture = picture;
  q.eye = eye == DEPZ_EYE_RIGHT || right_alone_ ? 1 : 0;
  q.by_disparity = picture == DEPZ_PICTURE_DEPTH && (q.eye == 1) != f.maps_in_right_eye;
  return q;
}

bool PictureRows::by_disparity(const PointTimeFrame &f, depz_picture picture, depz_eye eye) const {
  return checked(f, picture, eye).by_disparity;
}

PictureRows::Question PictureRows::ask(const PointTimeFrame &f, depz_picture picture, depz_eye eye) const {
  Question q = checked(f, picture, eye);
  if (picture == DEPZ_PICTURE_RAW) {
    q.width = eye_w_;
    q.height = eye_h_;
    return q;
  }
  const geometry::CanvasLayout *l = cal_ ? cal_->layout() : nullptr;
  if (l == nullptr)
    throw DepzError(DEPZ_E_UNAVAILABLE, "the frame was not rectified: it has the raw picture only");
  q.width = l->valid_w;
  q.height = l->valid_h;
  q.pad_x = l->pad_x;
  q.pad_y = l->pad_y;
  if (q.by_disparity) {
    if (f.disparity == nullptr || f.maps_in_right_eye)
      throw DepzError(DEPZ_E_INVALID_STATE,
                      std::string("the other eye of a depth point (the maps are in the ") +
                          (f.maps_in_right_eye ? "right" : "left") +
                          " eye) is found by its disparity, which this frame does not hold: a stereo model with the "
                          "stream 'disparity' on gives it");
    if (f.disparity_width != q.width || f.disparity_height != q.height)
      throw DepzError(DEPZ_E_INVALID_STATE,
                      "the frame's disparity is " + std::to_string(f.disparity_width) + "x" +
                          std::to_string(f.disparity_height) + ", its picture " + std::to_string(q.width) + "x" +
                          std::to_string(q.height));
  }
  q.canvas = &canvas(q.eye);
  return q;
}

// The fraction at a point inside the picture; NaN: no row.
double PictureRows::picture_at(const PointTimeFrame &f, const Question &q, double x, double y) const noexcept {
  if (q.canvas == nullptr) return raw<double>(q.eye, x, y);
  double cx = x + q.pad_x;
  if (q.by_disparity) {
    // the nearest pixel's disparity, never a mean over an edge
    const int32_t col = std::clamp(static_cast<int32_t>(std::floor(x + 0.5)), 0, q.width - 1);
    const int32_t row = std::clamp(static_cast<int32_t>(std::floor(y + 0.5)), 0, q.height - 1);
    const auto *line = reinterpret_cast<const float *>(reinterpret_cast<const unsigned char *>(f.disparity) +
                                                       static_cast<size_t>(row) *
                                                           static_cast<size_t>(f.disparity_stride_bytes));
    const double d = line[col];
    if (!(d > kDisparityValidPx)) return kNaN;
    cx = cx - d + f.right_shift_px;
  }
  return canvas_at(*q.canvas, cx, y + q.pad_y);
}

void PictureRows::point_time(const PointTimeFrame &f, depz_picture picture, depz_eye eye, const double *x,
                             const double *y, size_t n, int64_t *start_ns, int64_t *middle_ns,
                             int64_t *end_ns) const {
  const Question q = ask(f, picture, eye);
  const int32_t rows = rows_of(f);
  for (size_t i = 0; i < n; i++) {
    const double row = inside(x[i], y[i], q.width, q.height) ? picture_at(f, q, x[i], y[i]) * rows - 0.5 : kNaN;
    const bool valid = std::isfinite(row);
    // to the nearest, halves to even
    const int64_t start =
        valid ? f.exposure_start_ns + static_cast<int64_t>(std::nearbyint(row * static_cast<double>(f.row_time_ns)))
              : kNoTime;
    if (start_ns != nullptr) start_ns[i] = start;
    if (middle_ns != nullptr) middle_ns[i] = valid ? start + f.exposure_ns / 2 : kNoTime;
    if (end_ns != nullptr) end_ns[i] = valid ? start + f.exposure_ns : kNoTime;
  }
}

std::shared_ptr<const PointTimeOffsets> PictureRows::offsets(const PointTimeFrame &f, depz_picture picture,
                                                             depz_eye eye) const {
  const Question q = ask(f, picture, eye);
  const int32_t rows = rows_of(f);
  // the depth picture in the eye of its maps is the rectified one: kept once
  Kept *const kept = q.by_disparity ? nullptr : &kept_[picture == DEPZ_PICTURE_RAW ? 1 : 0][q.eye];
  if (kept != nullptr) {
    std::lock_guard<std::mutex> lock(mu_);
    if (kept->offsets && kept->rows == rows && kept->row_time_ns == f.row_time_ns) return kept->offsets;
  }
  auto made = std::make_shared<PointTimeOffsets>();
  made->width = q.width;
  made->height = q.height;
  made->ns.resize(static_cast<size_t>(q.width) * static_cast<size_t>(q.height));
  float *out = made->ns.data();
  for (int32_t row = 0; row < q.height; row++)
    for (int32_t col = 0; col < q.width; col++)
      *out++ = static_cast<float>((picture_at(f, q, col, row) * rows - 0.5) * static_cast<double>(f.row_time_ns));
  if (kept == nullptr) return made;
  std::lock_guard<std::mutex> lock(mu_);
  // another thread may have made the same meanwhile: the first one's stays the one array
  if (!(kept->offsets && kept->rows == rows && kept->row_time_ns == f.row_time_ns))
    *kept = Kept{rows, f.row_time_ns, std::move(made)};
  return kept->offsets;
}

}  // namespace depz::timing
