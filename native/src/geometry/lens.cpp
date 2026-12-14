// SPDX-License-Identifier: Apache-2.0
#include "geometry/lens.hpp"

#include <algorithm>
#include <cfloat>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <numbers>
#include <regex>
#include <utility>

#include "common/c_number.hpp"
#include "common/pynum.hpp"

namespace depz::lens {

using geometry::Error;

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
inline double at(const Mat3 &m, int r, int c) { return m[static_cast<size_t>(r * 3 + c)]; }

// cvRound / saturate_cast<int> of a double or float: nearest, halves to even.
inline int32_t cv_round(double v) {
  const double r = std::nearbyint(v);
  if (r > 2147483647.0) return 2147483647;
  if (r < -2147483648.0) return -2147483647 - 1;
  return static_cast<int32_t>(r);
}

}  // namespace

// ---- small matrices -----------------------------------------------------------------

Mat3 identity() { return {1, 0, 0, 0, 1, 0, 0, 0, 1}; }

Mat3 matmul(const Mat3 &a, const Mat3 &b) {
  Mat3 d{};
  for (int i = 0; i < 3; i++)
    for (int j = 0; j < 3; j++)
      d[static_cast<size_t>(i * 3 + j)] = at(a, i, 0) * at(b, 0, j) + at(a, i, 1) * at(b, 1, j) + at(a, i, 2) * at(b, 2, j);
  return d;
}

Mat3 matmul_bt(const Mat3 &a, const Mat3 &b) {
  Mat3 d{};
  for (int i = 0; i < 3; i++)
    for (int j = 0; j < 3; j++)
      d[static_cast<size_t>(i * 3 + j)] = at(a, i, 0) * at(b, j, 0) + at(a, i, 1) * at(b, j, 1) + at(a, i, 2) * at(b, j, 2);
  return d;
}

Mat3 transpose(const Mat3 &a) {
  return {a[0], a[3], a[6], a[1], a[4], a[7], a[2], a[5], a[8]};
}

Vec3 matvec(const Mat3 &a, const Vec3 &v) {
  return {at(a, 0, 0) * v[0] + at(a, 0, 1) * v[1] + at(a, 0, 2) * v[2],
          at(a, 1, 0) * v[0] + at(a, 1, 1) * v[1] + at(a, 1, 2) * v[2],
          at(a, 2, 0) * v[0] + at(a, 2, 1) * v[1] + at(a, 2, 2) * v[2]};
}

double norm3(const Vec3 &v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

Mat3 invert3(const Mat3 &S) {
  auto s = [&](int r, int c) { return at(S, r, c); };
  double d = s(0, 0) * (s(1, 1) * s(2, 2) - s(1, 2) * s(2, 1)) - s(0, 1) * (s(1, 0) * s(2, 2) - s(1, 2) * s(2, 0)) +
             s(0, 2) * (s(1, 0) * s(2, 1) - s(1, 1) * s(2, 0));
  if (d == 0.0) throw Error(DEPZ_E_INVALID_ARGUMENT, "a singular 3 x 3 matrix");
  d = 1. / d;
  return {(s(1, 1) * s(2, 2) - s(1, 2) * s(2, 1)) * d, (s(0, 2) * s(2, 1) - s(0, 1) * s(2, 2)) * d,
          (s(0, 1) * s(1, 2) - s(0, 2) * s(1, 1)) * d, (s(1, 2) * s(2, 0) - s(1, 0) * s(2, 2)) * d,
          (s(0, 0) * s(2, 2) - s(0, 2) * s(2, 0)) * d, (s(0, 2) * s(1, 0) - s(0, 0) * s(1, 2)) * d,
          (s(1, 0) * s(2, 1) - s(1, 1) * s(2, 0)) * d, (s(0, 1) * s(2, 0) - s(0, 0) * s(2, 1)) * d,
          (s(0, 0) * s(1, 1) - s(0, 1) * s(1, 0)) * d};
}

// ---- Rodrigues ------------------------------------------------------------------------

Mat3 rodrigues(const Vec3 &rv) {
  const double theta = std::sqrt(rv[0] * rv[0] + rv[1] * rv[1] + rv[2] * rv[2]);
  if (theta < DBL_EPSILON) return identity();
  const double c = std::cos(theta), s = std::sin(theta), c1 = 1. - c;
  const double itheta = theta != 0.0 ? 1. / theta : 0.;
  const double x = rv[0] * itheta, y = rv[1] * itheta, z = rv[2] * itheta;
  const Mat3 rrt = {x * x, x * y, x * z, x * y, y * y, y * z, x * z, y * z, z * z};
  const Mat3 rx = {0, -z, y, z, 0, -x, -y, x, 0};
  const Mat3 I = identity();
  Mat3 R{};
  for (size_t i = 0; i < 9; i++) R[i] = c * I[i] + c1 * rrt[i] + s * rx[i];
  return R;
}

namespace {

// cv::SVD::compute(R, W, U, Vt) then R = U * Vt, as cv::Rodrigues (matrix ->
// vector) makes its matrix orthonormal: OpenCV 4.x's JacobiSVDImpl_<double>
// (core/src/lapack.cpp) on the transposed matrix, m = n = n1 = 3, eps =
// 10 DBL_EPSILON, minval = DBL_MIN, in its order of operations (its SIMD Givens
// step multiplies and adds as the scalar loop does), then Matx's product.
Mat3 orthonormalised(const Mat3 &R) {
  constexpr int n = 3;
  const double eps = DBL_EPSILON * 10, minval = DBL_MIN;
  double A[3][3], V[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}, W[3];
  for (int i = 0; i < n; i++)
    for (int k = 0; k < n; k++) A[i][k] = R[static_cast<size_t>(k * 3 + i)];  // transpose(src, temp_a)
  for (int i = 0; i < n; i++) {
    double sd = 0;
    for (int k = 0; k < n; k++) {
      const double t = A[i][k];
      sd += t * t;
    }
    W[i] = sd;
  }
  for (int iter = 0; iter < 30; iter++) {  // max(m, 30)
    bool changed = false;
    for (int i = 0; i < n - 1; i++)
      for (int j = i + 1; j < n; j++) {
        double *Ai = A[i], *Aj = A[j];
        double a = W[i], p = 0, b = W[j];
        for (int k = 0; k < n; k++) p += Ai[k] * Aj[k];
        if (std::abs(p) <= eps * std::sqrt(a * b)) continue;
        p *= 2;
        const double beta = a - b, gamma = std::hypot(p, beta);
        double c, s;
        if (beta < 0) {
          const double delta = (gamma - beta) * 0.5;
          s = std::sqrt(delta / gamma);
          c = p / (gamma * s * 2);
        } else {
          c = std::sqrt((gamma + beta) / (gamma * 2));
          s = p / (gamma * c * 2);
        }
        a = b = 0;
        for (int k = 0; k < n; k++) {
          const double t0 = c * Ai[k] + s * Aj[k];
          const double t1 = -s * Ai[k] + c * Aj[k];
          Ai[k] = t0;
          Aj[k] = t1;
          a += t0 * t0;
          b += t1 * t1;
        }
        W[i] = a;
        W[j] = b;
        changed = true;
        double *Vi = V[i], *Vj = V[j];
        for (int k = 0; k < n; k++) {
          const double t0 = c * Vi[k] + s * Vj[k];
          const double t1 = -s * Vi[k] + c * Vj[k];
          Vi[k] = t0;
          Vj[k] = t1;
        }
      }
    if (!changed) break;
  }
  for (int i = 0; i < n; i++) {
    double sd = 0;
    for (int k = 0; k < n; k++) {
      const double t = A[i][k];
      sd += t * t;
    }
    W[i] = std::sqrt(sd);
  }
  for (int i = 0; i < n - 1; i++) {
    int j = i;
    for (int k = i + 1; k < n; k++)
      if (W[j] < W[k]) j = k;
    if (i != j) {
      std::swap(W[i], W[j]);
      for (int k = 0; k < n; k++) std::swap(A[i][k], A[j][k]);
      for (int k = 0; k < n; k++) std::swap(V[i][k], V[j][k]);
    }
  }
  uint64_t rng = 0x12345678;  // cv::RNG(0x12345678): a left vector for a zero singular value
  for (int i = 0; i < n; i++) {
    double sd = W[i];
    for (int ii = 0; ii < 100 && sd <= minval; ii++) {
      const double val0 = 1. / n;
      for (int k = 0; k < n; k++) {
        rng = static_cast<uint64_t>(static_cast<unsigned>(rng)) * 4164903690U + static_cast<unsigned>(rng >> 32);
        A[i][k] = (static_cast<unsigned>(rng) & 256) != 0 ? val0 : -val0;
      }
      for (int iter = 0; iter < 2; iter++)
        for (int j = 0; j < i; j++) {
          sd = 0;
          for (int k = 0; k < n; k++) sd += A[i][k] * A[j][k];
          double asum = 0;
          for (int k = 0; k < n; k++) {
            const double t = A[i][k] - sd * A[j][k];
            A[i][k] = t;
            asum += std::abs(t);
          }
          asum = asum > eps * 100 ? 1 / asum : 0;
          for (int k = 0; k < n; k++) A[i][k] *= asum;
        }
      sd = 0;
      for (int k = 0; k < n; k++) {
        const double t = A[i][k];
        sd += t * t;
      }
      sd = std::sqrt(sd);
    }
    const double s = sd > minval ? 1 / sd : 0.;
    for (int k = 0; k < n; k++) A[i][k] *= s;
  }
  // U = transpose(temp_u): U(i, k) = A[k][i]; R = U * Vt (Matx: s = 0, then += in k order)
  Mat3 out{};
  for (int i = 0; i < 3; i++)
    for (int j = 0; j < 3; j++) {
      double s = 0;
      for (int k = 0; k < 3; k++) s += A[k][i] * V[k][j];
      out[static_cast<size_t>(i * 3 + j)] = s;
    }
  return out;
}

}  // namespace

Vec3 rodrigues_vec(const Mat3 &R0) {
  const Mat3 R = orthonormalised(R0);
  double rx = R[7] - R[5], ry = R[2] - R[6], rz = R[3] - R[1];
  const double s = std::sqrt((rx * rx + ry * ry + rz * rz) * 0.25);
  double c = (R[0] + R[4] + R[8] - 1) * 0.5;
  c = c > 1. ? 1. : c < -1. ? -1. : c;
  double theta = std::acos(c);
  if (s < 1e-5) {
    if (c > 0) return {0.0, 0.0, 0.0};
    double t = (R[0] + 1) * 0.5;
    rx = std::sqrt(std::max(t, 0.));
    t = (R[4] + 1) * 0.5;
    ry = std::sqrt(std::max(t, 0.)) * (R[1] < 0 ? -1. : 1.);
    t = (R[8] + 1) * 0.5;
    rz = std::sqrt(std::max(t, 0.)) * (R[2] < 0 ? -1. : 1.);
    if (std::fabs(rx) < std::fabs(ry) && std::fabs(rx) < std::fabs(rz) && (R[5] > 0) != (ry * rz > 0)) rz = -rz;
    theta /= std::sqrt(rx * rx + ry * ry + rz * rz);
    return {rx * theta, ry * theta, rz * theta};
  }
  double vth = 1 / (2 * s);
  vth *= theta;
  return {rx * vth, ry * vth, rz * vth};
}

// ---- OpenCV's pinhole model -------------------------------------------------------------

Vec2 opencv_project(const Vec3 &p, const Mat3 &K, const Dist8 &k) {
  // cvProjectPoints2Internal with R = I, t = 0, no tilt: the terms as OpenCV adds them
  double x = 1.0 * p[0] + 0.0 * p[1] + 0.0 * p[2] + 0.0;
  double y = 0.0 * p[0] + 1.0 * p[1] + 0.0 * p[2] + 0.0;
  double z = 0.0 * p[0] + 0.0 * p[1] + 1.0 * p[2] + 0.0;
  z = z != 0.0 ? 1. / z : 1;
  x *= z;
  y *= z;
  const double r2 = x * x + y * y, r4 = r2 * r2, r6 = r4 * r2;
  const double a1 = 2 * x * y, a2 = r2 + 2 * x * x, a3 = r2 + 2 * y * y;
  const double cdist = 1 + k[0] * r2 + k[1] * r4 + k[4] * r6;
  const double icdist2 = 1. / (1 + k[5] * r2 + k[6] * r4 + k[7] * r6);
  const double xd0 = x * cdist * icdist2 + k[2] * a1 + k[3] * a2 + 0.0 * r2 + 0.0 * r4;
  const double yd0 = y * cdist * icdist2 + k[2] * a3 + k[3] * a1 + 0.0 * r2 + 0.0 * r4;
  return {xd0 * at(K, 0, 0) + at(K, 0, 2), yd0 * at(K, 1, 1) + at(K, 1, 2)};
}

Vec2 opencv_undistort_point(const Vec2 &px, const Mat3 &A, const Dist8 &kd, const Mat3 *R, const Mat3 *P,
                            int max_count, std::optional<double> epsilon) {
  // OpenCV's k[14]: k1 k2 p1 p2 k3 k4 k5 k6 s1..s4 tx ty
  double k[14] = {kd[0], kd[1], kd[2], kd[3], kd[4], kd[5], kd[6], kd[7], 0, 0, 0, 0, 0, 0};
  Mat3 RR = R ? *R : identity();
  if (P) RR = matmul(*P, RR);
  const double fx = at(A, 0, 0), fy = at(A, 1, 1), ifx = 1. / fx, ify = 1. / fy, cx = at(A, 0, 2), cy = at(A, 1, 2);
  double x = px[0], y = px[1];
  const double u = x, v = y;
  x = (x - cx) * ifx;
  y = (y - cy) * ify;
  {
    const double x0 = x, y0 = y;
    double error = std::numeric_limits<double>::max();
    for (int j = 0;; j++) {
      if (j >= max_count) break;
      if (epsilon && error < *epsilon) break;
      double r2 = x * x + y * y;
      const double icdist = (1 + ((k[7] * r2 + k[6]) * r2 + k[5]) * r2) / (1 + ((k[4] * r2 + k[1]) * r2 + k[0]) * r2);
      if (icdist < 0) {
        x = (u - cx) * ifx;
        y = (v - cy) * ify;
        break;
      }
      const double deltaX = 2 * k[2] * x * y + k[3] * (r2 + 2 * x * x) + k[8] * r2 + k[9] * r2 * r2;
      const double deltaY = k[2] * (r2 + 2 * y * y) + 2 * k[3] * x * y + k[10] * r2 + k[11] * r2 * r2;
      x = (x0 - deltaX) * icdist;
      y = (y0 - deltaY) * icdist;
      if (epsilon) {
        r2 = x * x + y * y;
        const double r4 = r2 * r2, r6 = r4 * r2;
        const double a1 = 2 * x * y, a2 = r2 + 2 * x * x, a3 = r2 + 2 * y * y;
        const double cdist = 1 + k[0] * r2 + k[1] * r4 + k[4] * r6;
        const double icdist2 = 1. / (1 + k[5] * r2 + k[6] * r4 + k[7] * r6);
        const double xd0 = x * cdist * icdist2 + k[2] * a1 + k[3] * a2 + k[8] * r2 + k[9] * r4;
        const double yd0 = y * cdist * icdist2 + k[2] * a3 + k[3] * a1 + k[10] * r2 + k[11] * r4;
        const double x_proj = xd0 * fx + cx, y_proj = yd0 * fy + cy;
        error = std::sqrt(std::pow(x_proj - u, 2) + std::pow(y_proj - v, 2));
      }
    }
  }
  const double xx = at(RR, 0, 0) * x + at(RR, 0, 1) * y + at(RR, 0, 2);
  const double yy = at(RR, 1, 0) * x + at(RR, 1, 1) * y + at(RR, 1, 2);
  const double ww = 1. / (at(RR, 2, 0) * x + at(RR, 2, 1) * y + at(RR, 2, 2));
  return {xx * ww, yy * ww};
}

namespace {

struct Rect {
  double x, y, width, height;
};

// getUndistortRectangles (OpenCV 4.x, double): the inner and outer rectangles of
// the undistorted border of a 9 x 9 grid over pixel centres 0 ... w - 1.
void get_rectangles(const Mat3 &K, const Dist8 &D, const Mat3 &R, const Mat3 &P, int32_t w, int32_t h, Rect &inner,
                    Rect &outer) {
  constexpr int N = 9;
  double iX0 = -FLT_MAX, iX1 = FLT_MAX, iY0 = -FLT_MAX, iY1 = FLT_MAX;
  double oX0 = FLT_MAX, oX1 = -FLT_MAX, oY0 = FLT_MAX, oY1 = -FLT_MAX;
  for (int y = 0; y < N; y++)
    for (int x = 0; x < N; x++) {
      const double px = static_cast<double>(x) * (w - 1) / (N - 1);
      const double py = static_cast<double>(y) * (h - 1) / (N - 1);
      const Vec2 q = opencv_undistort_point({px, py}, K, D, &R, &P);
      oX0 = std::min(oX0, q[0]);
      oX1 = std::max(oX1, q[0]);
      oY0 = std::min(oY0, q[1]);
      oY1 = std::max(oY1, q[1]);
      if (x == 0) iX0 = std::max(iX0, q[0]);
      if (x == N - 1) iX1 = std::min(iX1, q[0]);
      if (y == 0) iY0 = std::max(iY0, q[1]);
      if (y == N - 1) iY1 = std::min(iY1, q[1]);
    }
  inner = {iX0, iY0, iX1 - iX0, iY1 - iY0};
  outer = {oX0, oY0, oX1 - oX0, oY1 - oY0};
}

}  // namespace

StereoRectification stereo_rectify(const Mat3 &K1, const Dist8 &D1, const Mat3 &K2, const Dist8 &D2, int32_t width,
                                   int32_t height, const Mat3 &matR, const Vec3 &matT, double alpha) {
  Vec3 om = rodrigues_vec(matR);
  for (double &v : om) v *= -0.5;  // the average rotation
  const Mat3 r_r = rodrigues(om);
  Vec3 t = matvec(r_r, matT);
  const int idx = std::fabs(t[0]) > std::fabs(t[1]) ? 0 : 1;
  const double c = t[static_cast<size_t>(idx)], nt = norm3(t);
  Vec3 uu = {0, 0, 0};
  uu[static_cast<size_t>(idx)] = c > 0 ? 1 : -1;
  if (!(nt > 0.0)) throw Error(DEPZ_E_INVALID_ARGUMENT, "zero baseline - calibration invalid");
  // the global Z rotation
  Vec3 ww = {t[1] * uu[2] - t[2] * uu[1], t[2] * uu[0] - t[0] * uu[2], t[0] * uu[1] - t[1] * uu[0]};
  const double nw = norm3(ww);
  if (nw > 0.0) {
    const double sc = std::acos(std::fabs(c) / nt) / nw;
    for (double &v : ww) v *= sc;
  }
  const Mat3 wR = rodrigues(ww);
  StereoRectification out{};
  out.R1 = matmul_bt(wR, r_r);
  out.R2 = matmul(wR, r_r);
  t = matvec(out.R2, matT);

  const double nx = width, ny = height;
  const double ratio = 0.5;  // newImgSize = imageSize
  const size_t ii = static_cast<size_t>((idx ^ 1) * 3 + (idx ^ 1));
  double fc_new = (K1[ii] + K2[ii]) * ratio;
  double cc_new[2][2] = {};
  for (int k = 0; k < 2; k++) {
    const Mat3 &A = k == 0 ? K1 : K2;
    const Dist8 &Dk = k == 0 ? D1 : D2;
    const Mat3 &Rk = k == 0 ? out.R1 : out.R2;
    double sx = 0, sy = 0;
    for (int i = 0; i < 4; i++) {
      const int j = i < 2 ? 0 : 1;
      const float px = static_cast<float>((i % 2) * (nx - 1)), py = static_cast<float>(j * (ny - 1));
      const Vec2 un = opencv_undistort_point({px, py}, A, Dk, nullptr, nullptr);
      const Vec3 p3 = {static_cast<float>(un[0]), static_cast<float>(un[1]), 1.0f};
      // cvProjectPoints2 with R = Rk, t = 0, camera (fc_new, fc_new, 0, 0), no distortion
      double x = at(Rk, 0, 0) * p3[0] + at(Rk, 0, 1) * p3[1] + at(Rk, 0, 2) * p3[2] + 0.0;
      double y = at(Rk, 1, 0) * p3[0] + at(Rk, 1, 1) * p3[1] + at(Rk, 1, 2) * p3[2] + 0.0;
      double z = at(Rk, 2, 0) * p3[0] + at(Rk, 2, 1) * p3[1] + at(Rk, 2, 2) * p3[2] + 0.0;
      z = z != 0.0 ? 1. / z : 1;
      x *= z;
      y *= z;
      sx += static_cast<float>(x * fc_new + 0.0);
      sy += static_cast<float>(y * fc_new + 0.0);
    }
    cc_new[k][0] = (nx - 1) / 2 - sx / 4;
    cc_new[k][1] = (ny - 1) / 2 - sy / 4;
  }
  // CALIB_ZERO_DISPARITY: both principal points the average
  cc_new[0][0] = cc_new[1][0] = (cc_new[0][0] + cc_new[1][0]) * 0.5;
  cc_new[0][1] = cc_new[1][1] = (cc_new[0][1] + cc_new[1][1]) * 0.5;

  out.P1 = {fc_new, 0, cc_new[0][0], 0, 0, fc_new, cc_new[0][1], 0, 0, 0, 1, 0};
  out.P2 = {fc_new, 0, cc_new[1][0], 0, 0, fc_new, cc_new[1][1], 0, 0, 0, 1, 0};
  out.P2[static_cast<size_t>(idx * 4 + 3)] = t[static_cast<size_t>(idx)] * fc_new;  // baseline * focal length

  alpha = std::min(alpha, 1.);
  auto p33 = [](const Mat34 &P) { return Mat3{P[0], P[1], P[2], P[4], P[5], P[6], P[8], P[9], P[10]}; };
  Rect inner1, outer1, inner2, outer2;
  get_rectangles(K1, D1, out.R1, p33(out.P1), width, height, inner1, outer1);
  get_rectangles(K2, D2, out.R2, p33(out.P2), width, height, inner2, outer2);

  // newImgSize = imageSize; the right and bottom edges are the last pixel centres (w - 1, h - 1)
  const double cx1_0 = cc_new[0][0], cy1_0 = cc_new[0][1], cx2_0 = cc_new[1][0], cy2_0 = cc_new[1][1];
  const double cx1 = width * cx1_0 / width, cy1 = height * cy1_0 / height;
  const double cx2 = width * cx2_0 / width, cy2 = height * cy2_0 / height;
  double s = 1.;
  if (alpha >= 0) {
    const double W1 = width - 1, H1 = height - 1;
    double s0 = std::max(std::max(std::max(cx1 / (cx1_0 - inner1.x), cy1 / (cy1_0 - inner1.y)),
                                  (W1 - cx1) / (inner1.x + inner1.width - cx1_0)),
                         (H1 - cy1) / (inner1.y + inner1.height - cy1_0));
    s0 = std::max(std::max(std::max(std::max(cx2 / (cx2_0 - inner2.x), cy2 / (cy2_0 - inner2.y)),
                                    (W1 - cx2) / (inner2.x + inner2.width - cx2_0)),
                           (H1 - cy2) / (inner2.y + inner2.height - cy2_0)),
                  s0);
    double s1 = std::min(std::min(std::min(cx1 / (cx1_0 - outer1.x), cy1 / (cy1_0 - outer1.y)),
                                  (W1 - cx1) / (outer1.x + outer1.width - cx1_0)),
                         (H1 - cy1) / (outer1.y + outer1.height - cy1_0));
    s1 = std::min(std::min(std::min(std::min(cx2 / (cx2_0 - outer2.x), cy2 / (cy2_0 - outer2.y)),
                                    (W1 - cx2) / (outer2.x + outer2.width - cx2_0)),
                           (H1 - cy2) / (outer2.y + outer2.height - cy2_0)),
                  s1);
    s = s0 * (1 - alpha) + s1 * alpha;
  }
  fc_new *= s;
  out.P1[0] = out.P1[5] = fc_new;
  out.P1[2] = cx1;
  out.P1[6] = cy1;
  out.P2[0] = out.P2[5] = fc_new;
  out.P2[2] = cx2;
  out.P2[6] = cy2;
  out.P2[static_cast<size_t>(idx * 4 + 3)] = s * out.P2[static_cast<size_t>(idx * 4 + 3)];

  const double ti = t[static_cast<size_t>(idx)];
  out.Q = {1, 0, 0, -cx1, 0, 1, 0, -cy1, 0, 0, 0, fc_new, 0, 0, -1. / ti, (idx == 0 ? cx1 - cx2 : cy1 - cy2) / ti};
  return out;
}

std::vector<Vec2> init_undistort_rectify_map(const Mat3 &A, const Dist8 &D, const Mat3 &R, const Mat3 &Ar, int32_t w,
                                             int32_t h) {
  const Mat3 iR = invert3(matmul(Ar, R));
  const double *ir = iR.data();
  const double u0 = at(A, 0, 2), v0 = at(A, 1, 2), fx = at(A, 0, 0), fy = at(A, 1, 1);
  const double k1 = D[0], k2 = D[1], p1 = D[2], p2 = D[3], k3 = D[4], k4 = D[5], k5 = D[6], k6 = D[7];
  std::vector<Vec2> out(static_cast<size_t>(w) * static_cast<size_t>(h));
  for (int32_t i = 0; i < h; i++) {
    double _x = i * ir[1] + ir[2], _y = i * ir[4] + ir[5], _w = i * ir[7] + ir[8];
    for (int32_t j = 0; j < w; j++, _x += ir[0], _y += ir[3], _w += ir[6]) {
      const double ww = 1. / _w, x = _x * ww, y = _y * ww;
      const double x2 = x * x, y2 = y * y;
      const double r2 = x2 + y2, _2xy = 2 * x * y;
      const double kr = (1 + ((k3 * r2 + k2) * r2 + k1) * r2) / (1 + ((k6 * r2 + k5) * r2 + k4) * r2);
      const double xd = (x * kr + p1 * _2xy + p2 * (r2 + 2 * x2) + 0.0 * r2 + 0.0 * r2 * r2);
      const double yd = (y * kr + p1 * (r2 + 2 * y2) + p2 * _2xy + 0.0 * r2 + 0.0 * r2 * r2);
      // the tilt is the identity: vecTilt = (xd, yd, 1), invProj = 1
      const double tx = 1.0 * xd + 0.0 * yd + 0.0, ty = 0.0 * xd + 1.0 * yd + 0.0;
      const double invProj = 1.;
      out[static_cast<size_t>(i) * static_cast<size_t>(w) + static_cast<size_t>(j)] = {fx * invProj * tx + u0,
                                                                                         fy * invProj * ty + v0};
    }
  }
  return out;
}

// ---- Kannala-Brandt ---------------------------------------------------------------------

Vec2 fisheye_project(const Vec3 &X, const Mat3 &K, const std::array<double, 4> &k) {
  // Y = aff * X with the identity rotation and a zero translation
  double Y[3] = {(1.0 * X[0] + 0.0 * X[1] + 0.0 * X[2]) + 0.0, (0.0 * X[0] + 1.0 * X[1] + 0.0 * X[2]) + 0.0,
                 (0.0 * X[0] + 0.0 * X[1] + 1.0 * X[2]) + 0.0};
  if (std::fabs(Y[2]) < DBL_MIN) Y[2] = 1;
  const double x0 = Y[0] / Y[2], x1 = Y[1] / Y[2];
  const double r2 = x0 * x0 + x1 * x1;
  const double r = std::sqrt(r2);
  const double theta = std::atan(r);
  const double theta2 = theta * theta, theta3 = theta2 * theta, theta4 = theta2 * theta2, theta5 = theta4 * theta,
               theta6 = theta3 * theta3, theta7 = theta6 * theta, theta8 = theta4 * theta4, theta9 = theta8 * theta;
  const double theta_d = theta + k[0] * theta3 + k[1] * theta5 + k[2] * theta7 + k[3] * theta9;
  const double inv_r = r > 1e-8 ? 1.0 / r : 1;
  const double cdist = r > 1e-8 ? theta_d * inv_r : 1;
  const double xd1_0 = x0 * cdist, xd1_1 = x1 * cdist;
  const double alpha = 0.0;  // skew
  const double xd3_0 = xd1_0 + alpha * xd1_1, xd3_1 = xd1_1;
  return {xd3_0 * at(K, 0, 0) + at(K, 0, 2), xd3_1 * at(K, 1, 1) + at(K, 1, 2)};
}

// ---- Kannala-Brandt over the whole sphere (depz_camera_metadata_codec/lensmath/kb4.py) ----------------------------------

double kb4_theta_d(double theta, const K4 &k) {
  const double t2 = theta * theta;
  return theta * (1.0 + t2 * (k[0] + t2 * (k[1] + t2 * (k[2] + t2 * k[3]))));
}

namespace {

double kb4_theta_max_of(const K4 &k) {
  // np.linspace(0, pi, 2001): i * step + start, the last one exactly pi
  constexpr int kNum = 2001;
  constexpr double kPi = 3.141592653589793;
  const double step = (kPi - 0.0) / (kNum - 1);
  auto th = [&](int i) { return i == kNum - 1 ? kPi : static_cast<double>(i) * step + 0.0; };
  double prev = kb4_theta_d(th(0), k);
  for (int i = 1; i < kNum; i++) {
    const double cur = kb4_theta_d(th(i), k);
    if (cur - prev <= 0.0) return th(i - 1);
    prev = cur;
  }
  return kPi;
}

}  // namespace

double kb4_theta_max(const K4 &k) {
  thread_local K4 key{kNaN, kNaN, kNaN, kNaN};
  thread_local double value = 0.0;
  if (k != key) {
    value = kb4_theta_max_of(k);
    key = k;
  }
  return value;
}

std::pair<Vec2, bool> kb4_project(const Vec3 &r, const Mat3 &K, const K4 &k) {
  const double th_max = kb4_theta_max(k);
  const double rxy = std::hypot(r[0], r[1]);
  const double th = std::atan2(rxy, r[2]);
  const double s = rxy > 1e-12 ? kb4_theta_d(th, k) / std::max(rxy, 1e-12) : 1.0 / std::max(r[2], 1e-12);
  const double mx = r[0] * s, my = r[1] * s;
  const bool valid = th <= th_max && (rxy > 1e-12 || r[2] > 0);
  return {{at(K, 0, 0) * mx + at(K, 0, 2), at(K, 1, 1) * my + at(K, 1, 2)}, valid};
}

std::pair<Vec3, bool> kb4_unproject(const Vec2 &p, const Mat3 &K, const K4 &k) {
  const double th_max = kb4_theta_max(k);
  const double my = (p[1] - at(K, 1, 2)) / at(K, 1, 1);
  const double mx = (p[0] - at(K, 0, 2)) / at(K, 0, 0);
  const double td = std::hypot(mx, my);
  bool valid = td <= kb4_theta_d(th_max, k);
  double th = std::min(td, th_max);
  for (int it = 0; it < 20; it++) {
    const double t2 = th * th;
    const double g = kb4_theta_d(th, k) - td;
    const double dg = 1.0 + t2 * (3 * k[0] + t2 * (5 * k[1] + t2 * (7 * k[2] + t2 * 9 * k[3])));
    th = std::clamp(th - g / (std::fabs(dg) > 1e-12 ? dg : 1e-12), 0.0, th_max);
  }
  const double s = td > 1e-12 ? std::sin(th) / std::max(td, 1e-12) : 1.0;
  const Vec3 ray = {mx * s, my * s, std::cos(th)};
  valid = valid && std::fabs(kb4_theta_d(th, k) - td) < 1e-9;
  return {ray, valid};
}

std::pair<Vec2, bool> fisheye_project_covered(const Vec3 &p, const Mat3 &K, const K4 &k) {
  auto [pix, valid] = kb4_project(p, K, k);
  if (p[2] > 0) pix = fisheye_project(p, K, k);
  return {pix, valid};
}

// ---- EUCM ---------------------------------------------------------------------------------

void eucm_check(const EucmParams &p) {
  for (double v : p)
    if (!std::isfinite(v))
      throw Error(DEPZ_E_CALIBRATION_MALFORMED, "EUCM has six finite parameters fx, fy, cx, cy, alpha, beta");
  if (!(p[0] > 0 && p[1] > 0)) throw Error(DEPZ_E_CALIBRATION_MALFORMED, "EUCM: fx and fy must be above 0");
  if (!(0.0 <= p[4] && p[4] <= 1.0)) throw Error(DEPZ_E_CALIBRATION_MALFORMED, "EUCM: alpha is outside [0, 1]");
  if (!(p[5] > 0.0)) throw Error(DEPZ_E_CALIBRATION_MALFORMED, "EUCM: beta must be above 0");
}

double eucm_valid_weight(double a) { return a > 0.5 ? (1.0 - a) / a : a / (1.0 - a); }

std::optional<Vec2> eucm_project(const Vec3 &p, const EucmParams &prm) {
  const double fx = prm[0], fy = prm[1], cx = prm[2], cy = prm[3], a = prm[4], b = prm[5];
  const double x = p[0], y = p[1], z = p[2];
  const double rho = std::sqrt(b * (x * x + y * y) + z * z);
  const double d = a * rho + (1.0 - a) * z;
  if (!((z > -eucm_valid_weight(a) * rho) && (d > 0))) return std::nullopt;
  return Vec2{fx * x / d + cx, fy * y / d + cy};
}

std::optional<Vec3> eucm_unproject(const Vec2 &q, const EucmParams &prm) {
  const double fx = prm[0], fy = prm[1], cx = prm[2], cy = prm[3], a = prm[4], b = prm[5];
  const double mx = (q[0] - cx) / fx, my = (q[1] - cy) / fy;
  const double r2 = mx * mx + my * my;
  const double disc = 1.0 - (2.0 * a - 1.0) * b * r2;
  if (a > 0.5 && !(disc > 0)) return std::nullopt;
  const double k = (1.0 - a * a * b * r2) / (a * std::sqrt(disc) + 1.0 - a);
  const double n = std::sqrt(mx * mx + my * my + k * k);
  return Vec3{mx / n, my / n, k / n};
}

std::optional<EucmJacobians> eucm_jacobians(const Vec3 &p, const EucmParams &prm) {
  const double fx = prm[0], fy = prm[1], cx = prm[2], cy = prm[3], a = prm[4], b = prm[5];
  const double x = p[0], y = p[1], z = p[2];
  const double r2 = x * x + y * y;
  const double rho = std::sqrt(b * r2 + z * z);
  const double d = a * rho + (1.0 - a) * z;
  if (!((z > -eucm_valid_weight(a) * rho) && (d > 0))) return std::nullopt;
  EucmJacobians j{};
  const double mx = x / d, my = y / d;
  j.pixel = {fx * mx + cx, fy * my + cy};
  const double dd[3] = {a * b * x / rho, a * b * y / rho, a * z / rho + (1.0 - a)};
  const double dda = rho - z, ddb = a * r2 / (2.0 * rho);
  j.d_point[0] = {fx / d, 0.0, 0.0};
  j.d_point[1] = {0.0, fy / d, 0.0};
  for (size_t i = 0; i < 3; i++) {
    j.d_point[0][i] -= (fx * mx / d) * dd[i];
    j.d_point[1][i] -= (fy * my / d) * dd[i];
  }
  j.d_params[0] = {mx, 0.0, 1.0, 0.0, -fx * mx * dda / d, -fx * mx * ddb / d};
  j.d_params[1] = {0.0, my, 0.0, 1.0, -fy * my * dda / d, -fy * my * ddb / d};
  return j;
}

// ---- splined ------------------------------------------------------------------------------

double SplinedLens::segments_per_u() const {
  const double u_edge = 2.0 * std::tan((fov_x_deg * (std::numbers::pi / 180.0)) / 4.0);
  return (nx - 1 - margin()) / (2.0 * u_edge);
}

std::array<double, 2> SplinedLens::domain_u() const {
  const double spu = segments_per_u();
  double gx, gy;
  if (order == 3) {
    gx = (nx - 3) / 2.0;
    gy = (ny - 3) / 2.0;
  } else {
    gx = (nx - 2) / 2.0;
    gy = (ny - 2) / 2.0;
  }
  return {gx / spu, gy / spu};
}

std::string SplinedLens::name() const {
  char fov[64];
  if (fov_x_deg == std::floor(fov_x_deg))
    std::snprintf(fov, sizeof fov, "%lld", static_cast<long long>(fov_x_deg));
  else {
    // repr(float): the shortest text that reads back the same number; fixed
    // notation from 1e-4 on (0 < fov < 360 here), else scientific ("1e-05")
    const auto fmt = fov_x_deg >= 1e-4 ? std::chars_format::fixed : std::chars_format::scientific;
    *std::to_chars(fov, fov + sizeof fov - 1, fov_x_deg, fmt).ptr = '\0';
  }
  return "LENSMODEL_SPLINED_STEREOGRAPHIC_order=" + std::to_string(order) + "_Nx=" + std::to_string(nx) +
         "_Ny=" + std::to_string(ny) + "_fov_x_deg=" + fov;
}

SplinedLens splined_lens(int32_t order, int32_t nx, int32_t ny, double fov_x_deg) {
  if (order != 2 && order != 3)
    throw Error(DEPZ_E_CALIBRATION_MALFORMED, "a splined stereographic model has order 2 or 3");
  const int32_t low = order == 3 ? 4 : 3;
  if (nx < low || ny < low)
    throw Error(DEPZ_E_CALIBRATION_MALFORMED, "order " + std::to_string(order) + " needs at least " +
                                                  std::to_string(low) + " control points each way (Nx = " +
                                                  std::to_string(nx) + ", Ny = " + std::to_string(ny) + ")");
  if (!(0.0 < fov_x_deg && fov_x_deg < 360.0))
    throw Error(DEPZ_E_CALIBRATION_MALFORMED, "fov_x_deg must be between 0 and 360");
  return SplinedLens{order, nx, ny, fov_x_deg};
}

SplinedLens splined_lens_from_name(const std::string &name) {
  static const std::regex re(R"(LENSMODEL_SPLINED_STEREOGRAPHIC_order=(\d+)_Nx=(\d+)_Ny=(\d+)_fov_x_deg=([0-9.eE+-]+))");
  std::smatch m;
  if (!std::regex_match(name, m, re))
    throw Error(DEPZ_E_CALIBRATION_MALFORMED, "not a splined stereographic model: " + name);
  return splined_lens(std::stoi(m[1]), std::stoi(m[2]), std::stoi(m[3]),
                      depz::cnum::strtod(m[4].str().c_str(), nullptr));
}

namespace {

void basis(int order, double t, double *w, double *d) {
  if (order == 3) {
    const double t2 = t * t, t3 = t * t * t, s = 1.0 - t;
    w[0] = s * s * s / 6.0;
    w[1] = (3.0 * t3 - 6.0 * t2 + 4.0) / 6.0;
    w[2] = (-3.0 * t3 + 3.0 * t2 + 3.0 * t + 1.0) / 6.0;
    w[3] = t3 / 6.0;
    d[0] = -s * s / 2.0;
    d[1] = (9.0 * t2 - 12.0 * t) / 6.0;
    d[2] = (-9.0 * t2 + 6.0 * t + 3.0) / 6.0;
    d[3] = t2 / 2.0;
    return;
  }
  const double a = 0.5 - t, b = 0.5 + t;
  w[0] = a * a / 2.0;
  w[1] = 0.75 - t * t;
  w[2] = b * b / 2.0;
  d[0] = -a;
  d[1] = -2.0 * t;
  d[2] = b;
}

int64_t clampi(double v, int64_t lo, int64_t hi) {
  // np.clip(np.floor(g), lo, hi).astype(intp)
  double c = std::min(std::max(v, static_cast<double>(lo)), static_cast<double>(hi));
  return static_cast<int64_t>(c);
}

// The spline's correction at u and, with jac, its derivatives (by ux, by uy).
void spline(const double u[2], const double *cp, const SplinedLens &lens, double out[2], double ddx[2], double ddy[2]) {
  const double spu = lens.segments_per_u();
  const double gx = spu * u[0] + (lens.nx - 1) / 2.0;
  const double gy = spu * u[1] + (lens.ny - 1) / 2.0;
  int64_t ix, iy;
  if (lens.order == 3) {
    ix = clampi(std::floor(gx), 1, lens.nx - 3);
    iy = clampi(std::floor(gy), 1, lens.ny - 3);
  } else {
    ix = clampi(std::floor(gx + 0.5), 1, lens.nx - 2);
    iy = clampi(std::floor(gy + 0.5), 1, lens.ny - 2);
  }
  double wx[4], dx[4], wy[4], dy[4];
  basis(lens.order, gx - static_cast<double>(ix), wx, dx);
  basis(lens.order, gy - static_cast<double>(iy), wy, dy);
  const int k = lens.order + 1;
  out[0] = out[1] = 0.0;
  double sx[2] = {0.0, 0.0}, sy[2] = {0.0, 0.0};
  for (int j = 0; j < k; j++) {
    const int64_t row = iy - 1 + j;
    double along[2] = {0.0, 0.0}, along_d[2] = {0.0, 0.0};
    for (int i = 0; i < k; i++) {
      const double *c = cp + (row * lens.nx + (ix - 1 + i)) * 2;
      along[0] += wx[i] * c[0];
      along[1] += wx[i] * c[1];
      along_d[0] += dx[i] * c[0];
      along_d[1] += dx[i] * c[1];
    }
    out[0] += wy[j] * along[0];
    out[1] += wy[j] * along[1];
    sx[0] += wy[j] * along_d[0];
    sx[1] += wy[j] * along_d[1];
    sy[0] += dy[j] * along[0];
    sy[1] += dy[j] * along[1];
  }
  if (ddx != nullptr) {
    ddx[0] = sx[0] * spu;
    ddx[1] = sx[1] * spu;
    ddy[0] = sy[0] * spu;
    ddy[1] = sy[1] * spu;
  }
}

}  // namespace

SplinedProjection splined_project(const Vec3 &p, const double *intr, const SplinedLens &lens) {
  const double norm = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
  const double den = norm + p[2];
  const bool behind = !(den > 1e-12 * norm);
  double u[2] = {behind ? 0.0 : 2.0 * p[0] / den, behind ? 0.0 : 2.0 * p[1] / den};
  double d[2];
  spline(u, intr + 4, lens, d, nullptr, nullptr);
  const double v0 = u[0] + d[0], v1 = u[1] + d[1];
  SplinedProjection out{};
  out.pixel = {v0 * intr[0] + intr[2], v1 * intr[1] + intr[3]};
  const auto h = lens.domain_u();
  out.valid = !behind && std::fabs(u[0]) <= h[0] && std::fabs(u[1]) <= h[1];
  return out;
}

namespace {

// The reference's damped Newton (depz_camera_metadata_codec/lensmath/splined.py unproject, UNPROJECT_MAX_STEP):
// a step moves u by at most kUnprojectMaxStep (max norm), and a step that leaves the residual
// larger than where it started is halved and taken from there again (at most `iterations`
// halvings); a residual under kResidualFloor is rounding and never "larger". A usual lens takes
// the same full steps as before.
constexpr double kUnprojectMaxStep = 0.5;
constexpr double kResidualFloor = 1e-12;
constexpr int kUnprojectStages = 16;

// max(|a|, |b|), NaN when either is (numpy's max; std::max keeps a finite first argument)
inline double max_abs2(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return std::numeric_limits<double>::quiet_NaN();
  return std::max(std::fabs(a), std::fabs(b));
}

// u + Δu(u) = target from u, damped (the reference's _damped_newton); u is updated in place
void damped_newton(double u[2], const double target[2], const double *cp, const SplinedLens &lens, int iterations,
                   double tolerance) {
  double u_from[2] = {u[0], u[1]}, last[2] = {0.0, 0.0}, scale = 1.0;
  double r_from = std::numeric_limits<double>::infinity();
  int steps = 0, halvings = 0;
  for (int it = 0; it < 2 * iterations; it++) {
    double d[2], ddx[2], ddy[2];
    spline(u, cp, lens, d, ddx, ddy);
    const double r0 = u[0] + d[0] - target[0], r1 = u[1] + d[1] - target[1];
    const double rn = max_abs2(r0, r1);
    // NaN compares false: a NaN residual is "worse" (as numpy's ~(rn <= r_from))
    const bool worse = std::isfinite(r_from) && !(rn <= r_from) && !(rn <= kResidualFloor);
    if (worse) {
      halvings++;
      scale *= 0.5;
      u[0] = u_from[0] - scale * last[0];
      u[1] = u_from[1] - scale * last[1];
      if (halvings >= iterations) return;
      continue;
    }
    const double a = 1.0 + ddx[0], b = ddy[0], c = ddx[1], e = 1.0 + ddy[1];
    const double det = a * e - b * c;
    double step[2] = {(e * r0 - b * r1) / det, (a * r1 - c * r0) / det};
    const double size = max_abs2(step[0], step[1]);
    if (size > kUnprojectMaxStep) {
      const double k = kUnprojectMaxStep / size;
      step[0] *= k;
      step[1] *= k;
    }
    u_from[0] = u[0];
    u_from[1] = u[1];
    r_from = rn;
    last[0] = step[0];
    last[1] = step[1];
    scale = 1.0;
    u[0] = u[0] - step[0];
    u[1] = u[1] - step[1];
    steps++;
    if (max_abs2(step[0], step[1]) <= tolerance * std::max(1.0, max_abs2(u[0], u[1]))) return;
    if (steps >= iterations) return;
  }
}

// the reference's _unsolved: u is not finite or misses the target by more than 1e-9
bool unsolved(const double u[2], const double target[2], const double *cp, const SplinedLens &lens) {
  if (!std::isfinite(u[0]) || !std::isfinite(u[1])) return true;
  double d[2];
  spline(u, cp, lens, d, nullptr, nullptr);
  return !(max_abs2(u[0] + d[0] - target[0], u[1] + d[1] - target[1]) <= 1e-9);
}

}  // namespace

std::optional<Vec3> splined_unproject(const Vec2 &q, const double *intr, const SplinedLens &lens, int iterations,
                                      double tolerance) {
  const double fx = intr[0], fy = intr[1], cx = intr[2], cy = intr[3];
  const double *cp = intr + 4;
  const double target[2] = {(q[0] - cx) / fx, (q[1] - cy) / fy};
  double u[2] = {target[0], target[1]};
  damped_newton(u, target, cp, lens, iterations, tolerance);
  if (unsolved(u, target, cp, lens)) {
    // continuation from the image's centre (the reference's UNPROJECT_STAGES): u = 0 solves
    // u + Δu(u) = Δu(0); the target moves from there to the pixel's, each stage from the last
    const double zero[2] = {0.0, 0.0};
    double start[2];
    spline(zero, cp, lens, start, nullptr, nullptr);
    double v[2] = {0.0, 0.0};
    for (int k = 1; k <= kUnprojectStages; k++) {
      const double s = static_cast<double>(k) / kUnprojectStages;
      const double t[2] = {s * target[0] + (1.0 - s) * start[0], s * target[1] + (1.0 - s) * start[1]};
      damped_newton(v, t, cp, lens, iterations, tolerance);
    }
    u[0] = v[0];
    u[1] = v[1];
    if (unsolved(u, target, cp, lens)) return std::nullopt;
  }
  const double z = 1.0 - (u[0] * u[0] + u[1] * u[1]) / 4.0;
  const double n = std::sqrt(u[0] * u[0] + u[1] * u[1] + z * z);
  return Vec3{u[0] / n, u[1] / n, z / n};
}

// ---- the canvas -------------------------------------------------------------------------

RectifiedBasis rectified_basis(const Mat3 &R, const Vec3 &T) {
  const Mat3 Rt = transpose(R);
  Vec3 centre = matvec(Rt, T);
  for (double &v : centre) v = -v;
  const double baseline = norm3(centre);
  if (baseline < 1e-9) throw Error(DEPZ_E_INVALID_ARGUMENT, "zero baseline - calibration invalid");
  const Vec3 e1 = {centre[0] / baseline, centre[1] / baseline, centre[2] / baseline};
  const Vec3 rz = matvec(Rt, {0.0, 0.0, 1.0});
  const Vec3 fwd = {0.0 + rz[0], 0.0 + rz[1], 1.0 + rz[2]};
  const double dot = fwd[0] * e1[0] + fwd[1] * e1[1] + fwd[2] * e1[2];
  Vec3 e3 = {fwd[0] - dot * e1[0], fwd[1] - dot * e1[1], fwd[2] - dot * e1[2]};
  const double n = norm3(e3);
  if (n < 1e-6)
    throw Error(DEPZ_E_INVALID_ARGUMENT, "the baseline lies along the optical axis - no side-by-side stereo pair");
  for (double &v : e3) v /= n;
  const Vec3 e2 = {e3[1] * e1[2] - e3[2] * e1[1], e3[2] * e1[0] - e3[0] * e1[2], e3[0] * e1[1] - e3[1] * e1[0]};
  RectifiedBasis b;
  b.R_rect_left = {e1[0], e1[1], e1[2], e2[0], e2[1], e2[2], e3[0], e3[1], e3[2]};
  b.R_rect_right = matmul(b.R_rect_left, Rt);
  b.baseline_m = baseline;
  return b;
}

void to_fixed(const std::vector<Vec2> &pts, const std::vector<uint8_t> &covered, int32_t w, int32_t h,
              geometry::FixedMap &out) {
  const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
  out.width = w;
  out.height = h;
  out.xy.assign(2 * n, 0);
  out.index.assign(n, 0);
  for (size_t i = 0; i < n; i++) {
    float fx = static_cast<float>(pts[i][0]), fy = static_cast<float>(pts[i][1]);
    if (!covered.empty() && !covered[i]) fx = fy = -1.0f;
    const int32_t ix = cv_round(static_cast<double>(fx * 32.0f)), iy = cv_round(static_cast<double>(fy * 32.0f));
    out.xy[2 * i] = static_cast<int16_t>(std::clamp(ix >> 5, -32768, 32767));
    out.xy[2 * i + 1] = static_cast<int16_t>(std::clamp(iy >> 5, -32768, 32767));
    out.index[i] = static_cast<uint16_t>((iy & 31) * 32 + (ix & 31));
  }
}

void to_fixed_direct(const std::vector<Vec2> &pts, int32_t w, int32_t h, geometry::FixedMap &out) {
  const size_t n = static_cast<size_t>(w) * static_cast<size_t>(h);
  out.width = w;
  out.height = h;
  out.xy.assign(2 * n, 0);
  out.index.assign(n, 0);
  for (size_t i = 0; i < n; i++) {
    const int32_t iu = cv_round(pts[i][0] * 32), iv = cv_round(pts[i][1] * 32);
    out.xy[2 * i] = static_cast<int16_t>(iu >> 5);
    out.xy[2 * i + 1] = static_cast<int16_t>(iv >> 5);
    out.index[i] = static_cast<uint16_t>((iv & 31) * 32 + (iu & 31));
  }
}

// ---- projection_reach (depz_camera_metadata_codec/lensmath/reach.py) ------------------------

ProjectionReach projection_reach(const ProjectRays &project, const Mat3 &K, int32_t width, int32_t height,
                                 double max_angle_deg) {
  const double fx = K[0], fy = K[4], cx = K[2], cy = K[5];
  const double w = width, h = height;
  const double per = 2.0 * (w - 1) + 2.0 * (h - 1);
  std::vector<Vec2> pts;
  for (int i = 0; i < kReachDirections; i++) {  // clockwise from (0, 0)
    const double s = static_cast<double>(i) * per / kReachDirections;
    if (s < w - 1)
      pts.push_back({s, 0.0});
    else if (s < w - 1 + h - 1)
      pts.push_back({w - 1.0, s - (w - 1)});
    else if (s < 2 * (w - 1) + h - 1)
      pts.push_back({w - 1 - (s - (w - 1 + h - 1)), h - 1.0});
    else
      pts.push_back({0.0, h - 1 - (s - (2 * (w - 1) + h - 1))});
  }
  pts.push_back({0.0, 0.0});
  pts.push_back({w - 1.0, 0.0});
  pts.push_back({0.0, h - 1.0});
  pts.push_back({w - 1.0, h - 1.0});
  // np.radians(np.linspace(0.01, max_angle_deg, REACH_STEPS))
  std::vector<double> th(kReachSteps);
  const double start = 0.01, step = (max_angle_deg - start) / (kReachSteps - 1);
  for (int i = 0; i < kReachSteps; i++) {
    const double deg = i == kReachSteps - 1 ? max_angle_deg : static_cast<double>(i) * step + start;
    th[static_cast<size_t>(i)] = deg * (std::numbers::pi / 180.0);
  }
  std::vector<double> sin_th(th.size()), cos_th(th.size());
  for (size_t i = 0; i < th.size(); i++) {
    sin_th[i] = std::sin(th[i]);
    cos_th[i] = std::cos(th[i]);
  }
  auto degrees = [](double rad) { return rad * (180.0 / std::numbers::pi); };
  ProjectionReach out;
  std::vector<Vec3> rays(th.size());
  std::vector<Vec2> q;
  std::vector<double> r;
  for (const Vec2 &t : pts) {
    double d0 = t[0] - cx, d1 = t[1] - cy;
    const double dist = std::hypot(d0, d1);
    if (dist < 1.0) continue;
    d0 /= dist;
    d1 /= dist;
    double n0 = d0 / fx, n1 = d1 / fy;
    const double nn = std::hypot(n0, n1);
    n0 /= nn;
    n1 /= nn;
    for (size_t i = 0; i < th.size(); i++) rays[i] = {sin_th[i] * n0, sin_th[i] * n1, cos_th[i]};
    q.assign(rays.size(), Vec2{kNaN, kNaN});
    project(rays, q);
    r.clear();
    for (size_t i = 0; i < q.size(); i++) {
      const double v = (q[i][0] - cx) * d0 + (q[i][1] - cy) * d1;
      if (!std::isfinite(v)) break;  // past the model's reach (no pixel): it ends there
      r.push_back(v);
    }
    size_t turn = r.size();
    for (size_t i = 0; i + 1 < r.size(); i++)
      if (r[i + 1] - r[i] <= 0.0) {
        turn = i;
        break;
      }
    if (turn == r.size() || !(r[turn] < dist)) continue;
    const double share = std::max(0.0, r[turn] / dist);
    const Vec2 px{cx + r[turn] * d0, cy + r[turn] * d1};
    out.turns_px.push_back(px);
    const double deg = degrees(th[turn]);
    out.first_turn_deg = out.first_turn_deg ? std::min(*out.first_turn_deg, deg) : deg;
    if (share < out.reach) {
      out.reach = share;
      out.toward_px = Vec2{py::round_digits(t[0], 1), py::round_digits(t[1], 1)};
      out.angle_deg = deg;
      out.turn_px = Vec2{py::round_digits(px[0], 1), py::round_digits(px[1], 1)};
    }
  }
  out.folded = out.reach < 1.0;
  return out;
}

double opencv_reach(const Mat3 &K, const Dist8 &D, int32_t width, int32_t height) {
  const ProjectRays project = [&](const std::vector<Vec3> &rays, std::vector<Vec2> &pixels) {
    for (size_t i = 0; i < rays.size(); i++) pixels[i] = opencv_project(rays[i], K, D);
  };
  return projection_reach(project, K, width, height).reach;
}

}  // namespace depz::lens
