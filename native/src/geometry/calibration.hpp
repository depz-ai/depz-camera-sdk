// SPDX-License-Identifier: Apache-2.0
//
// A calibration as the open part of the SDK uses it: the interface between
// the pipeline (open) and calibration / rectification (closed),
// docs/architecture/boundary.md ("calibration and rectification"). The
// closed part implements it for every lens model (OpenCV-5/8 on a pinhole
// canvas; Kannala-Brandt, EUCM and mrcal's splined model on a view window,
// view.hpp) and makes one from the SDK's calibration JSON
// (contracts/calibration/sdk_json.md) through the geometry hooks
// (geometry/hooks.hpp). The rectification and its vectors:
// contracts/rectification/README.md.
//
// Python: depz_camera_sdk.calibration.Calibration (from_json, to_json,
// rescaled, _apply_update, _prepare_canvas, _canvas_remap, disparity_to_depth,
// depth_to_point_cloud).
//
// Internal: never installed.
#pragma once

#include <depz/depz.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "common/visibility.hpp"

namespace depz::view {
struct Request;
struct Geometry;
}  // namespace depz::view

namespace depz::geometry {

// A failure of the geometry code: the C API's status and a message (the
// reference's DepzError; calibration_malformed for a JSON it does not read,
// invalid_argument for a refused size or update, invalid_state, unavailable).
class DEPZ_EXCEPTION_VISIBLE Error : public std::runtime_error {
 public:
  Error(depz_status code, const std::string &message) : std::runtime_error(message), code_(code) {}
  depz_status code() const noexcept { return code_; }

 private:
  depz_status code_;
};

using Mat3 = std::array<double, 9>;   // row major
using Mat34 = std::array<double, 12>;  // row major
using Vec3 = std::array<double, 3>;

enum class Eye { left = 0, right = 1 };

// A region of the rectified frame the depth model runs on (Python: InferenceRoi).
struct InferenceRoi {
  double x = 0, y = 0, w = 1, h = 1;  // fractions of the rectified frame
  int64_t frame_width = 0;            // the width of the whole frame at the region's scale, px
};

// Where the rectified eye sits in the model's canvas (Python: CanvasLayout).
struct CanvasLayout {
  double scale = 1.0;
  int32_t valid_w = 0, valid_h = 0;
  int32_t pad_x = 0, pad_y = 0;
  int32_t eye_h = 0, eye_w = 0;
  int32_t frame_x = 0, frame_y = 0, frame_w = 0, frame_h = 0;
  int32_t right_shift_px = 0;
  Eye eye = Eye::left;
};

// One eye's remap from the raw eye onto the canvas, in OpenCV's fixed point
// (CV_16SC2 + CV_16UC1): canvas pixel i reads the raw eye at
// (xy[2i] + (index[i] & 31) / 32, xy[2i+1] + (index[i] >> 5) / 32);
// (-1, -1, 0) where the lens model does not cover the pixel.
struct FixedMap {
  int32_t width = 0, height = 0;
  std::vector<int16_t> xy;
  std::vector<uint16_t> index;
};

// What remap puts where a canvas pixel has no source pixel.
enum class Border { constant_black, replicate };

// One runtime control of a calibration with its value (Python: the Control
// descriptors of Calibration.controls(), control_get). A number (float) or an
// enum of words (is_text: the members are their own labels).
struct ControlInfo {
  std::string name, label, unit;
  bool is_text = false;
  double min = 0, max = 0, step = 0;  // a number's bounds and step (none for an enum of words)
  double value = 0, default_value = 0;
  std::string value_text, default_text;
  std::vector<std::string> members;
};

class Calibration {
 public:
  virtual ~Calibration() = default;
  virtual std::unique_ptr<Calibration> clone() const = 0;

  // ---- what it is
  virtual std::string polymorphic_name() const = 0;  // "LENSMODEL_OPENCV8", ...
  virtual std::string lens_model() const = 0;        // contracts/calibration/lens_models.json: "opencv8", ...
  virtual bool is_stereo() const = 0;
  virtual std::array<int32_t, 2> image_size() const = 0;  // width, height of one eye
  virtual double baseline_m() const = 0;                  // 0 for a mono calibration
  virtual double focal_native_px() const = 0;
  // The share of the way to the image's border every eye's lens model keeps mapping outward: 1
  // when none turns back inside the image (Python: Calibration.distortion_reach).
  virtual double distortion_reach() const noexcept = 0;

  // ---- the JSON form (contracts/calibration/sdk_json.md, section 4)
  virtual std::string to_json() const = 0;

  // ---- changes (each all or nothing: a refused change keeps the calibration as it was)
  // To another eye size of the same aspect ratio (sdk_json.md section 7).
  virtual void adapt_to_resolution(int32_t eye_w, int32_t eye_h) = 0;
  // A full-state or partial update (sdk_json.md section 6), as JSON.
  virtual void apply_update(std::string_view json) = 0;
  // The runtime controls, in the reference's order (canvas_fit_mode first).
  virtual std::vector<ControlInfo> control_list() const = 0;
  // Python control_set: a number coerced (clamped, snapped; rectify_alpha -1 kept), or a
  // member of an enum of words; the rectification is made again (the canvas goes).
  // Error DEPZ_E_NOT_FOUND for a name it has not, DEPZ_E_INVALID_ARGUMENT for a value refused.
  virtual void set_control_number(std::string_view name, double value) = 0;
  virtual void set_control_text(std::string_view name, std::string_view value) = 0;

  // ---- the canvas
  // A wide-angle calibration (fisheye, EUCM, splined): its canvas is a view
  // window (view.hpp); a region of interest is a part of the window (Python: _SUPPORTS_VIEW).
  virtual bool supports_view() const = 0;
  // A wide-angle calibration: its eyes' direction tables at its own image size made now
  // (the canvas at that size then takes them from the table cache); a pinhole one: nothing.
  // Python: WideAngleCalibration._view_tables_warmer. Any thread (the calibration is not
  // changed); the pipeline runs it while the camera opens.
  virtual void warm_view_tables() const {}
  // The coverage (0 to 1) of the view window h_fov_deg degrees across on a canvas_w x canvas_h
  // canvas, at the given direction: the largest window not wider, in the default projection; 1
  // when the whole field is not wider (Python: Calibration.view_coverage). A pinhole calibration:
  // error DEPZ_E_UNAVAILABLE; h_fov_deg not a positive number, a canvas of no pixels:
  // DEPZ_E_INVALID_ARGUMENT.
  virtual double view_coverage(double h_fov_deg, int32_t canvas_w, int32_t canvas_h, double azimuth_deg,
                               double elevation_deg) const = 0;
  // (azimuth_deg, elevation_deg) of the view window pointed at what the raw pixel (x, y) of `eye`
  // sees: the inverse of the lens model; NaN, NaN where it sees nothing (Python:
  // Calibration.view_direction_of_raw). A pinhole calibration: error DEPZ_E_UNAVAILABLE; the
  // right eye of a mono calibration: DEPZ_E_INVALID_ARGUMENT.
  virtual std::array<double, 2> view_direction_of_raw(double x, double y, Eye eye) const = 0;
  // Ready to rectify the camera's frames onto a canvas_w x canvas_h canvas;
  // returns the canvas projection (3 x 4) of `eye`, none for a canvas without
  // one (a view window). eye_size: one eye as the camera delivers it (none:
  // the calibration's own). view: the window a wide-angle calibration shows
  // (null: its default, the whole field); ignored by a pinhole one.
  virtual std::optional<Mat34> prepare_canvas(std::optional<std::array<int32_t, 2>> eye_size, int32_t canvas_w,
                                              int32_t canvas_h, const InferenceRoi *roi, int32_t right_shift_px,
                                              Eye eye, const view::Request *view = nullptr) = 0;
  // The view window of the canvas (null: a pinhole canvas, or none yet).
  virtual std::shared_ptr<const view::Geometry> view_geometry() const = 0;
  virtual const CanvasLayout *layout() const = 0;  // null before prepare_canvas
  // The canvas projection (3 x 4) of an eye / of the canvas's eye; none without a
  // canvas, on a view window, or for the right eye of a mono calibration.
  virtual std::optional<Mat34> P_canvas(Eye eye) const = 0;
  virtual std::optional<Mat34> P_eye_canvas() const = 0;
  // A pinhole eye's K, D (k1 k2 p1 p2 k3 k4 k5 k6), the rotation R that rectifies it and its
  // rectified projection P at the image size (Python: Calibration.eye_rectification); nullopt: a
  // wide-angle lens. The right eye of a mono calibration: Error.
  struct EyeRectification {
    Mat3 K, R;
    std::array<double, 8> D;
    Mat34 P;
  };
  virtual std::optional<EyeRectification> eye_rectification(Eye eye) const = 0;
  virtual double focal_canvas_px() const = 0;
  virtual const FixedMap *map(Eye eye) const = 0;  // null: no such eye or no canvas yet
  virtual Border border() const = 0;
  // Disparity (canvas px) -> depth (pinhole: z; a view window: its depth kind, z on
  // a plane, else the range), metres, float32 arithmetic as the reference's; w x h, row major.
  virtual void disparity_to_depth(const float *disparity, int32_t w, int32_t h, float *depth) const = 0;
  // Depth -> points (w x h x 3) in the rectified frame of the canvas eye.
  virtual void depth_to_point_cloud(const float *depth, int32_t w, int32_t h, float *points) const = 0;
};

}  // namespace depz::geometry
