// SPDX-License-Identifier: Apache-2.0
//
// The lens models of the calibrations and the camera geometry OpenCV computes
// for the reference SDK, without OpenCV: each routine follows OpenCV 4.x's own
// arithmetic (the order of its operations, its float32 intermediates) so that
// the fixed-point maps come out the same (contracts/rectification). Python:
// depz_camera_metadata_codec.lensmath.{eucm, splined} and the cv2 calls of
// calibration/{base, opencv_basic, opencv_fisheye, wide_angle}.py.
//
// Pixel centres are at whole coordinates (OpenCV's convention) everywhere.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "geometry/calibration.hpp"

namespace depz::lens {

using geometry::Mat3;
using geometry::Mat34;
using geometry::Vec3;
using Vec2 = std::array<double, 2>;

// ---- small matrices (OpenCV's operation order) -------------------------------------
Mat3 matmul(const Mat3 &a, const Mat3 &b);     // a * b
Mat3 matmul_bt(const Mat3 &a, const Mat3 &b);  // a * b^T
Mat3 transpose(const Mat3 &a);
Vec3 matvec(const Mat3 &a, const Vec3 &v);
Mat3 identity();
// cv::invert(DECOMP_LU) of a 3 x 3 (OpenCV's closed form); throws Error when singular
Mat3 invert3(const Mat3 &m);
double norm3(const Vec3 &v);

// ---- Rodrigues (cv2.Rodrigues) ------------------------------------------------------
Mat3 rodrigues(const Vec3 &rvec);
// The rotation vector of a rotation matrix, as cv::Rodrigues: the matrix made
// orthonormal by OpenCV's SVD first (R = U V^T, its Jacobi SVD in its order of
// operations), which moves the last bits even of a matrix made from a vector.
Vec3 rodrigues_vec(const Mat3 &R);

// ---- OpenCV's pinhole model: k1 k2 p1 p2 k3 k4 k5 k6 --------------------------------
using Dist8 = std::array<double, 8>;
// cv2.projectPoints of points of the camera frame (rvec = tvec = 0).
Vec2 opencv_project(const Vec3 &p, const Mat3 &K, const Dist8 &D);
// cv2.undistortPoints / undistortPointsIter: normalised coordinates of a pixel, then
// through R and P (3 x 3 of P; none: identity). max_count iterations, and with
// epsilon the reprojection error criterion as well.
Vec2 opencv_undistort_point(const Vec2 &px, const Mat3 &K, const Dist8 &D, const Mat3 *R, const Mat3 *P,
                            int max_count = 5, std::optional<double> epsilon = std::nullopt);

struct StereoRectification {
  Mat3 R1, R2;
  Mat34 P1, P2;
  std::array<double, 16> Q;
};
// cv2.stereoRectify(K1, D1, K2, D2, size, R, T, flags=CALIB_ZERO_DISPARITY, alpha);
// alpha < 0: OpenCV's automatic (no rescaling).
StereoRectification stereo_rectify(const Mat3 &K1, const Dist8 &D1, const Mat3 &K2, const Dist8 &D2, int32_t width,
                                   int32_t height, const Mat3 &R, const Vec3 &T, double alpha);

// cv2.initUndistortRectifyMap's source point of every canvas pixel (u, v) of a
// w x h canvas, row by row, as doubles; to_fixed / float32 by the caller.
std::vector<Vec2> init_undistort_rectify_map(const Mat3 &K, const Dist8 &D, const Mat3 &R, const Mat3 &P, int32_t w,
                                             int32_t h);

// ---- Kannala-Brandt (cv2.fisheye.projectPoints, k1..k4) ----------------------------
Vec2 fisheye_project(const Vec3 &p, const Mat3 &K, const std::array<double, 4> &k);

// ---- Kannala-Brandt over the whole sphere (depz_camera_metadata_codec/lensmath/kb4.py, R9-12) ---------
// theta = atan2(r, z): up to 180 degrees from the axis, where OpenCV's atan(r / z) ends at 90.
using K4 = std::array<double, 4>;
double kb4_theta_d(double theta, const K4 &k);
// The largest angle from the axis up to which theta_d still grows, at most pi (sampled at 2001
// angles, np.linspace); cached per thread for the last lens.
double kb4_theta_max(const K4 &k);
// kb4_model.project: the pixel (finite also where not covered) and whether the model covers the
// ray (theta <= theta_max, not straight behind the camera). No skew.
std::pair<Vec2, bool> kb4_project(const Vec3 &p, const Mat3 &K, const K4 &k);
// kb4_model.unproject(with_valid): the unit ray of a pixel, Newton on theta_d(theta) = |m|.
std::pair<Vec3, bool> kb4_unproject(const Vec2 &q, const Mat3 &K, const K4 &k);
// opencv_fisheye's runtime projection: OpenCV's numbers in front of the camera
// (fisheye_project), kb4_project's behind it; kb4_project's coverage.
std::pair<Vec2, bool> fisheye_project_covered(const Vec3 &p, const Mat3 &K, const K4 &k);

// ---- EUCM: [fx, fy, cx, cy, alpha, beta] -------------------------------------------
using EucmParams = std::array<double, 6>;
// fx, fy > 0, alpha in [0, 1], beta > 0, all finite; throws Error otherwise.
void eucm_check(const EucmParams &p);
double eucm_valid_weight(double alpha);
// The pixel, or none where the model does not project the point.
std::optional<Vec2> eucm_project(const Vec3 &p, const EucmParams &params);
std::optional<Vec3> eucm_unproject(const Vec2 &q, const EucmParams &params);
struct EucmJacobians {
  Vec2 pixel;
  std::array<std::array<double, 3>, 2> d_point;
  std::array<std::array<double, 6>, 2> d_params;
};
std::optional<EucmJacobians> eucm_jacobians(const Vec3 &p, const EucmParams &params);

// ---- mrcal's splined stereographic model ------------------------------------------
struct SplinedLens {
  int32_t order = 3, nx = 0, ny = 0;
  double fov_x_deg = 0;
  int32_t n_control_values() const { return 2 * nx * ny; }
  int32_t margin() const { return order == 3 ? 2 : 1; }
  double segments_per_u() const;
  std::array<double, 2> domain_u() const;
  std::string name() const;
};
// Checks the configuration (order 2 or 3, enough control points, 0 < fov < 360); throws Error.
SplinedLens splined_lens(int32_t order, int32_t nx, int32_t ny, double fov_x_deg);
// From mrcal's name "LENSMODEL_SPLINED_STEREOGRAPHIC_order=3_Nx=..._Ny=..._fov_x_deg=...".
SplinedLens splined_lens_from_name(const std::string &name);
// intrinsics: [fx, fy, cx, cy, control points (2 Nx Ny, mrcal's order)]
struct SplinedProjection {
  Vec2 pixel;
  bool valid;  // in front of the pole and inside the spline's domain
};
SplinedProjection splined_project(const Vec3 &p, const double *intrinsics, const SplinedLens &lens);
std::optional<Vec3> splined_unproject(const Vec2 &q, const double *intrinsics, const SplinedLens &lens,
                                      int iterations = 40, double tolerance = 1e-14);

// ---- how far a projection maps outward before it turns back (a fold) ------------------
// Python: depz_camera_metadata_codec.lensmath.reach (REACH_DIRECTIONS, REACH_STEPS, projection_reach);
// contracts/rectification/rectification_vectors.json opencv_reach, contracts/view/view_vectors.json
// projection_reach.
constexpr int kReachDirections = 64;
constexpr int kReachSteps = 2000;
struct ProjectionReach {
  double reach = 1.0;  // the smallest share of the way to the border a direction maps outward (1: no fold)
  bool folded = false;
  std::optional<Vec2> toward_px;  // the border point of the worst direction (rounded to 0.1 px)
  std::optional<double> angle_deg;  // where it turns there
  std::optional<Vec2> turn_px;      // the pixel where it turns there (rounded to 0.1 px)
  std::vector<Vec2> turns_px;       // the pixel where it turns, of every direction that does
  std::optional<double> first_turn_deg;  // the smallest off-axis angle at which any direction turns
};
// rays (camera frame) -> pixels, NaN where the model does not reach; pixels sized as rays.
using ProjectRays = std::function<void(const std::vector<Vec3> &rays, std::vector<Vec2> &pixels)>;
// Along rays from the axis towards kReachDirections points spread along the image's border (and
// its 4 corners), up to max_angle_deg off the axis: how far the projected pixel moves outward.
ProjectionReach projection_reach(const ProjectRays &project, const Mat3 &K, int32_t width, int32_t height,
                                 double max_angle_deg = 89.9);
// projection_reach of an OpenCV eye (opencv_project) up to 89.9 degrees: its reach
// (Python: calibration/opencv_basic.py opencv_reach).
double opencv_reach(const Mat3 &K, const Dist8 &D, int32_t width, int32_t height);

// ---- the canvas -------------------------------------------------------------------
// The rectified basis of a wide-angle stereo pair (contracts/view/README.md section 1;
// Python: calibration/wide_angle.py rectified_basis): X along the baseline, Z the mean
// optical axis made perpendicular to it, Y = Z x X.
struct RectifiedBasis {
  Mat3 R_rect_left, R_rect_right;
  double baseline_m;
};
RectifiedBasis rectified_basis(const Mat3 &R, const Vec3 &T);

// cv2.convertMaps of float maps to CV_16SC2 + CV_16UC1: the source points
// rounded to float32 first (as the reference's maps are), then to 1/32 px;
// a point marked not covered is (-1, -1).
void to_fixed(const std::vector<Vec2> &points, const std::vector<uint8_t> &covered, int32_t w, int32_t h,
              geometry::FixedMap &out);
// cv2.initUndistortRectifyMap(..., CV_16SC2) straight from the doubles (no float32 step).
void to_fixed_direct(const std::vector<Vec2> &points, int32_t w, int32_t h, geometry::FixedMap &out);

}  // namespace depz::lens
