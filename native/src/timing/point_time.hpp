// SPDX-License-Identifier: Apache-2.0
//
// The time of a point of the picture: from a pixel of a frame's picture back to the row of the
// captured frame that saw it (contracts/point-time/README.md; Python:
// depz_camera_sdk.timing.point_time). A rolling shutter exposes the captured rows one after the
// other, top to bottom, in both eyes; a pixel's row is found through the scaling and the turn of the
// eyes after decoding and, for a rectified picture, the very maps cv::remap made it with.
//
// Internal: never installed.
#pragma once

#include <depz/depz.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

#include "geometry/calibration.hpp"
#include "sources/decode.hpp"

namespace depz::timing {

// What a picture depends on beside the rectification: the frame's own part of a question.
struct PointTimeFrame {
  int32_t rows = 0;            // the timing's rows of the captured frame (0: not known)
  int64_t row_time_ns = 0;
  int64_t exposure_start_ns = 0, exposure_ns = 0;
  int32_t right_shift_px = 0;  // the frame's disparity offset
  bool maps_in_right_eye = false;  // depth and disparity are the right eye's (a monocular model)
  // The frame's disparity (null: none), rows of disparity_stride_bytes.
  const float *disparity = nullptr;
  int32_t disparity_width = 0, disparity_height = 0, disparity_stride_bytes = 0;
};

// Offsets of a picture's pixels (F32, ns), shared by the frames that asked for them.
struct PointTimeOffsets {
  int32_t width = 0, height = 0;
  std::vector<float> ns;
};

// Where the pixels of a frame's pictures lie in the captured frame. One is made with every canvas and
// shared by its frames; it computes nothing until it is asked, and keeps what it computed. Any thread.
class PictureRows {
 public:
  // eye_width, eye_height: a delivered (turned) eye. captured_rows: the height of the source's
  // payload, for a timing that does not say its rows (0: not known, the delivered eye's). cal: the
  // calibration with its canvas; null without one (the raw picture only). right_alone: the one eye
  // of a source that is not stereo is the right one.
  PictureRows(int32_t eye_width, int32_t eye_height, bool stereo, bool right_alone, const sources::EyeLayout &eyes,
              int32_t captured_rows, std::shared_ptr<const geometry::Calibration> cal);

  // depz_frame_point_time / _offsets: detail::DepzError as the header says.
  void point_time(const PointTimeFrame &f, depz_picture picture, depz_eye eye, const double *x, const double *y,
                  size_t n, int64_t *start_ns, int64_t *middle_ns, int64_t *end_ns) const;
  std::shared_ptr<const PointTimeOffsets> offsets(const PointTimeFrame &f, depz_picture picture, depz_eye eye) const;
  // Whether the offsets of this question are of the one frame alone (the other eye of the depth
  // picture: by its disparity). Checks the picture and the eye.
  bool by_disparity(const PointTimeFrame &f, depz_picture picture, depz_eye eye) const;

  // The pixels of a depth picture (w x h) that have no depth because the captured rows from
  // `picture_rows` on are the camera's filling (sources/picture_mark.hpp): 1 in `hidden` where the
  // pixel's own eye or, with a disparity (true px; null: a monocular model), the other eye at the
  // point it names was made from such a row. in_right_eye: the picture is the right eye's.
  void hidden(int32_t picture_rows, bool in_right_eye, const float *disparity, int32_t right_shift_px, int32_t w,
              int32_t h, uint8_t *hidden) const;

 private:
  struct Question {
    depz_picture picture;
    int eye;                 // 0 left, 1 right
    bool by_disparity;
    int32_t width, height;   // the picture's
    int32_t pad_x = 0, pad_y = 0;
    const std::vector<float> *canvas = nullptr;  // the eye's fractions on the canvas; null: raw
  };
  struct Kept {
    int32_t rows = 0;
    int64_t row_time_ns = 0;
    std::shared_ptr<const PointTimeOffsets> offsets;
  };
  Question checked(const PointTimeFrame &f, depz_picture picture, depz_eye eye) const;
  Question ask(const PointTimeFrame &f, depz_picture picture, depz_eye eye) const;
  template <typename T>
  T raw(int eye, T x, T y) const noexcept;
  const std::vector<float> &canvas(int eye) const;  // made at the first question
  // Per pixel of the canvas (without one: of the raw eye) 1 when it is made from a row of the filling.
  std::shared_ptr<const std::vector<uint8_t>> filled(int eye, int32_t picture_rows) const;
  double canvas_at(const std::vector<float> &table, double x, double y) const noexcept;
  double picture_at(const PointTimeFrame &f, const Question &q, double x, double y) const noexcept;
  int32_t rows_of(const PointTimeFrame &f) const noexcept { return f.rows != 0 ? f.rows : captured_rows_; }

  int32_t eye_w_, eye_h_;
  bool stereo_, right_alone_;
  std::array<int32_t, 2> rotations_;
  int32_t captured_rows_;
  std::shared_ptr<const geometry::Calibration> cal_;
  mutable std::mutex mu_;                       // the kept ones
  mutable std::vector<float> fractions_[2];     // per eye, the canvas's (NaN: no row); once made, never changed
  mutable Kept kept_[2][2];                     // [raw][eye]
  struct Filled {
    int32_t rows = 0;
    std::shared_ptr<const std::vector<uint8_t>> pixels;
  };
  mutable Filled filled_[2];                    // per eye, of the last picture_rows asked
};

}  // namespace depz::timing
