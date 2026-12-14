// SPDX-License-Identifier: Apache-2.0
//
// The view window of a wide-angle camera (fisheye, EUCM, splined; stereo or
// mono): the virtual camera the pipeline rectifies onto, turned to an azimuth
// and an elevation, of a size between a 40 degree diagonal and the lens's whole
// field, in one of a few projections. The formulas (open, as the lens maths):
// contracts/view/README.md, docs/fisheye-view-requirements.md; Python:
// depz_camera_sdk.calibration.view (Window, solve_window, LensField,
// outline_pixels). The direction tables and the per-packet geometry are the
// closed part's (native-private calibration).
//
// The camera's frame: a stereo pair's rectified frame (X along the baseline
// towards the right camera, Y down, Z forward), a mono camera's own.
// ray(theta, phi) = (sin theta, -sin phi cos theta, cos phi cos theta).
// Pixel centres at whole numbers; the window centre at ((W - 1) / 2, (H - 1) / 2).
//
// Internal C++ (not the C ABI; that is depz/base/view.h over this).
#pragma once

#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "geometry/calibration.hpp"

namespace depz::view {

using geometry::Vec3;

// contracts/view/view.json (checked by the parity family "view").
inline constexpr double kAutoSwitchDeg = 110.0;
inline constexpr double kMinDiagonalDeg = 40.0;
inline constexpr double kMaxTanAngleDeg = 170.0;
inline constexpr double kMaxStereographicDeg = 340.0;
inline constexpr double kMaxAzimuthStereoDeg = 89.0;
inline constexpr double kEdgeAccuracyWarn = 0.5;
inline constexpr double kLutStepDeg = 0.25;
inline constexpr double kMapTolerancePx = 0.01;

// The numbers are the C ABI's DEPZ_VIEW_* (depz/base/view.h).
enum class Projection : int32_t { plane = 1, cylinder = 2, sphere = 3, stereographic = 4 };

const char *projection_name(Projection p) noexcept;
// "plane", "cylinder", "sphere", "stereographic"; none for another word (also "auto").
std::optional<Projection> projection_of(std::string_view name) noexcept;
// The projections of a stereo pair / of a mono camera, in view.json's order.
const std::vector<Projection> &projections(bool stereo);
// The control's words: "auto" and every projection (view.json controls.projection.values).
const std::vector<std::string> &projection_choices();

// What a program asks for (the pipeline's "view" scope; Python: ViewRequest):
// coverage clamped into [0, 1]; projection "auto" or a projection's name.
struct Request {
  double coverage = 1.0;
  double azimuth_deg = 0.0;
  double elevation_deg = 0.0;
  std::string projection = "auto";
  // Error DEPZ_E_INVALID_ARGUMENT: a number not finite, a projection not a choice.
  void check_and_clamp();
  bool operator==(const Request &) const = default;
};

// The common field of the eyes through the centre of the camera frame,
// radians: the azimuths seen at elevation 0, the elevations seen at azimuth 0.
struct LensField {
  double theta_min = 0, theta_max = 0, phi_min = 0, phi_max = 0;
  // The diagonal of coverage 1 (LensField.full_diagonal).
  double full_diagonal(int32_t width, int32_t height, bool stereo) const;
  // Where a window's centre can be turned to, degrees: {azimuth lo, hi, elevation lo, hi}
  // (a stereo pair's azimuths within +-kMaxAzimuthStereoDeg; LensField.turn_range_deg).
  std::array<double, 4> turn_range_deg(bool stereo) const;
};

// A solved window (Python: Window).
struct Window {
  Projection projection = Projection::sphere;
  bool stereo = true;
  int32_t width = 0, height = 0;
  double theta0 = 0, phi0 = 0;  // the centre's azimuth and elevation, radians
  double pitch = 0;             // radians per pixel at the centre
  double coverage = 1;
  double h_rad = 0, v_rad = 0;
  // The whole window's size (the canvas's, or a region's whole frame) and the canvas's
  // top-left pixel in it (a region's; 0, 0 otherwise).
  int32_t frame_width = 0, frame_height = 0;
  int32_t x0 = 0, y0 = 0;

  double cx() const noexcept { return (frame_width - 1) / 2.0 - x0; }
  double cy() const noexcept { return (frame_height - 1) / 2.0 - y0; }
  // The canvas width x height that shows this window's pixels from (x0, y0) on (a region;
  // pixels past its edges continue the projection).
  Window region(int32_t width, int32_t height, int32_t x0, int32_t y0) const noexcept;
  double d_rad() const noexcept;
  // The depth is a range along the ray (else z along the plane's axis).
  bool depth_is_range() const noexcept { return projection != Projection::plane; }
  // (fx, fy): the stereo plane's (anisotropic off the axis), the stereo
  // cylinder's f twice, 1 / pitch otherwise.
  std::array<double, 2> focal() const noexcept;
  // Rows: the window frame's x, y, z axes in the camera frame.
  std::array<Vec3, 3> axes() const noexcept;
  // The ray of canvas pixel (u, v): unit, or (unit false) the projection's own
  // scale (the plane's z = 1 in the window frame).
  Vec3 pixel_ray(double u, double v, bool unit = true) const noexcept;
  // The canvas pixel of a ray (any length); none where the projection does not
  // reach it (behind the plane, stereo |theta| >= 90 degrees, the stereographic
  // antipode). It may lie outside the canvas.
  std::optional<std::array<double, 2>> ray_pixel(const Vec3 &ray) const noexcept;
  // The depth (z on a plane, else the range) of the true disparity d (canvas px)
  // at column u; NaN where there is none (d <= 0, not finite, not positive). Stereo.
  double disparity_depth(double d, double u, double baseline_m) const noexcept;
  // The range along the ray of a depth of this window's kind at (u, v).
  double range_of_depth(double depth, double u, double v) const noexcept;
};

// (H, V): the window's angles through its centre, radians.
std::array<double, 2> window_angles(Projection p, bool stereo, int32_t width, int32_t height, double theta0,
                                    double pitch);
// The window a request asks for on a width x height canvas. Error
// DEPZ_E_INVALID_ARGUMENT: a canvas below one pixel, a projection the camera
// does not take (a sphere on a mono camera, a stereographic on a stereo one).
Window solve_window(const Request &request, const LensField &field, int32_t width, int32_t height, bool stereo);
// The rays of every canvas pixel, height x width x 3, in float64 (Window.grid_rays(dtype=np.float64):
// float32 sin / cos differ between machines): u_offset columns to the left (a right eye's window
// moved by a disparity offset); unit, or the projection's own scale.
std::vector<double> grid_rays(const Window &w, double u_offset = 0.0, bool unit = true);
// The canvas border, per_side points a side, clockwise from the top left: (u, v).
std::vector<std::array<double, 2>> outline_pixels(const Window &w, int32_t per_side = 24);

// The view window of a canvas as a frame carries it (Python: ViewGeometry,
// without the mask, which the closed part keeps beside it).
struct Geometry {
  Window window;
  double azimuth_deg = 0, elevation_deg = 0;
  double h_fov_deg = 0, v_fov_deg = 0, d_fov_deg = 0;
  double px_per_deg = 0, lens_px_per_deg = 0;
  double valid_fraction = 0;
  double edge_accuracy = 0;  // NaN: none (mono)
  double baseline_m = 0;     // NaN: mono
  int32_t right_shift_px = 0;
  int32_t eye_w = 0, eye_h = 0;
  // where the centre can be turned to, degrees (ViewGeometry.azimuth_range_deg / elevation_range_deg)
  double azimuth_min_deg = -180, azimuth_max_deg = 180, elevation_min_deg = -180, elevation_max_deg = 180;
  // the smallest off-axis angle (degrees, over the eyes) where a lens model turns back, NaN: none;
  // whether the window shows directions past it in that eye (ViewGeometry.model_reach_deg,
  // past_model_reach)
  double model_reach_deg = std::numeric_limits<double>::quiet_NaN();
  bool past_model_reach = false;
  std::vector<uint8_t> mask;                         // height x width, 1: every eye sees the pixel
  std::vector<std::array<float, 2>> outline_left_px;  // NaN where the left eye does not see it
  bool edge_warning() const noexcept;
};

}  // namespace depz::view
