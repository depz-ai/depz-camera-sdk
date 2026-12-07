// SPDX-License-Identifier: Apache-2.0
//
// The view window's formulas (view.hpp). Python: depz_camera_sdk.calibration.view,
// in its order of operations (math.radians / degrees as CPython computes them).
#include "geometry/view.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace depz::view {

namespace {

constexpr double kPi = 3.141592653589793;
constexpr int kBisections = 80;
const double kNaN = std::numeric_limits<double>::quiet_NaN();

double radians(double deg) { return deg * (kPi / 180.0); }

const double kAutoSwitchRad = radians(kAutoSwitchDeg);
const double kMinDiagonalRad = radians(kMinDiagonalDeg);
const double kMaxTanRad = radians(kMaxTanAngleDeg);
const double kMaxStereographicRad = radians(kMaxStereographicDeg);
const double kMaxAzimuthStereoRad = radians(kMaxAzimuthStereoDeg);

Vec3 ray_of(double th, double ph) {
  const double c = std::cos(th);
  return {std::sin(th), -std::sin(ph) * c, std::cos(ph) * c};
}

bool within_limits(Projection p, double theta0, double h, double v, int32_t height, double pitch) {
  switch (p) {
    case Projection::sphere:
      return h <= kPi + 1e-12 && height * pitch / std::max(std::cos(theta0), 1e-9) <= 2 * kPi + 1e-12;
    case Projection::cylinder:
      return h <= kMaxTanRad && height * pitch / std::max(std::cos(theta0), 1e-9) <= 2 * kPi + 1e-12;
    case Projection::plane:
      return h <= kMaxTanRad && v <= kMaxTanRad;
    case Projection::stereographic:
      break;
  }
  return h <= kMaxStereographicRad && v <= kMaxStereographicRad;
}

double solve_pitch(Projection p, bool stereo, int32_t width, int32_t height, double theta0, double diagonal) {
  auto diag = [&](double pitch) {
    const auto a = window_angles(p, stereo, width, height, theta0, pitch);
    return std::hypot(a[0], a[1]);
  };
  auto ok = [&](double pitch) {
    const auto a = window_angles(p, stereo, width, height, theta0, pitch);
    return within_limits(p, theta0, a[0], a[1], height, pitch);
  };
  double lo = 0.0, hi = 4.0 * kPi / std::min(width, height), p_max;
  if (ok(hi)) {
    p_max = hi;
  } else {
    for (int i = 0; i < kBisections; i++) {
      const double mid = 0.5 * (lo + hi);
      if (ok(mid))
        lo = mid;
      else
        hi = mid;
    }
    p_max = lo;
  }
  if (diag(p_max) <= diagonal) return p_max;
  lo = 0.0;
  hi = p_max;
  for (int i = 0; i < kBisections; i++) {
    const double mid = 0.5 * (lo + hi);
    if (diag(mid) < diagonal)
      lo = mid;
    else
      hi = mid;
  }
  return 0.5 * (lo + hi);
}

}  // namespace

const char *projection_name(Projection p) noexcept {
  switch (p) {
    case Projection::plane: return "plane";
    case Projection::cylinder: return "cylinder";
    case Projection::sphere: return "sphere";
    case Projection::stereographic: return "stereographic";
  }
  return "plane";
}

std::optional<Projection> projection_of(std::string_view name) noexcept {
  if (name == "plane") return Projection::plane;
  if (name == "cylinder") return Projection::cylinder;
  if (name == "sphere") return Projection::sphere;
  if (name == "stereographic") return Projection::stereographic;
  return std::nullopt;
}

const std::vector<Projection> &projections(bool stereo) {
  static const std::vector<Projection> s{Projection::plane, Projection::cylinder, Projection::sphere};
  static const std::vector<Projection> m{Projection::plane, Projection::stereographic};
  return stereo ? s : m;
}

const std::vector<std::string> &projection_choices() {
  static const std::vector<std::string> c{"auto", "plane", "cylinder", "sphere", "stereographic"};
  return c;
}

void Request::check_and_clamp() {
  for (const auto &[name, v] : {std::pair<const char *, double>{"coverage", coverage},
                                {"azimuth_deg", azimuth_deg},
                                {"elevation_deg", elevation_deg}})
    if (!std::isfinite(v)) throw geometry::Error(DEPZ_E_INVALID_ARGUMENT, std::string("view ") + name + " must be a number");
  const auto &c = projection_choices();
  if (std::find(c.begin(), c.end(), projection) == c.end())
    throw geometry::Error(DEPZ_E_INVALID_ARGUMENT,
                          "view projection must be one of auto, plane, cylinder, sphere, stereographic, got '" +
                              projection + "'");
  coverage = std::min(1.0, std::max(0.0, coverage));
}

std::array<double, 4> LensField::turn_range_deg(bool stereo) const {
  const double deg = 180.0 / kPi;
  double lo = theta_min * deg, hi = theta_max * deg;
  if (stereo) {
    lo = std::max(lo, -kMaxAzimuthStereoDeg);
    hi = std::min(hi, kMaxAzimuthStereoDeg);
  }
  return {lo, hi, phi_min * deg, phi_max * deg};
}

double LensField::full_diagonal(int32_t width, int32_t height, bool stereo) const {
  double h = 2.0 * std::max(std::abs(theta_min), std::abs(theta_max));
  if (stereo) {
    const double pitch = std::min(h, kPi) / width;
    return pitch * std::hypot(static_cast<double>(width), static_cast<double>(height));
  }
  h = std::min(h, kMaxStereographicRad);
  const double pitch = 2.0 * std::tan(h / 4.0) / (width / 2.0);
  const auto a = window_angles(Projection::stereographic, false, width, height, 0.0, pitch);
  return std::hypot(a[0], a[1]);
}

std::array<double, 2> window_angles(Projection p, bool stereo, int32_t width, int32_t height, double theta0,
                                    double pitch) {
  const double w2 = width / 2.0, h2 = height / 2.0;
  if (p == Projection::sphere) return {width * pitch, height * pitch};
  if ((p == Projection::cylinder || p == Projection::plane) && stereo) {
    const double c = std::cos(theta0);
    const double f = c * c / pitch;
    const double t0 = std::tan(theta0);
    const double h = std::atan(t0 + w2 / f) - std::atan(t0 - w2 / f);
    if (p == Projection::cylinder) return {h, height * pitch};
    return {h, 2.0 * std::atan(h2 * pitch)};
  }
  if (p == Projection::plane) return {2.0 * std::atan(w2 * pitch), 2.0 * std::atan(h2 * pitch)};
  if (p == Projection::stereographic) return {4.0 * std::atan(w2 * pitch / 2.0), 4.0 * std::atan(h2 * pitch / 2.0)};
  throw geometry::Error(DEPZ_E_INVALID_ARGUMENT, std::string("unknown projection '") + projection_name(p) + "'");
}

Window solve_window(const Request &request, const LensField &field, int32_t width, int32_t height, bool stereo) {
  if (width <= 0 || height <= 0) throw geometry::Error(DEPZ_E_INVALID_ARGUMENT, "the canvas must be at least one pixel");
  const auto &allowed = projections(stereo);
  std::optional<Projection> forced;
  if (request.projection != "auto") {
    forced = projection_of(request.projection);
    if (!forced || std::find(allowed.begin(), allowed.end(), *forced) == allowed.end()) {
      std::string names;
      for (auto p : allowed) names += std::string(", ") + projection_name(p);
      throw geometry::Error(DEPZ_E_INVALID_ARGUMENT, std::string("the ") + (stereo ? "stereo" : "mono") +
                                                         " view takes the projections auto" + names + "; got '" +
                                                         request.projection + "'");
    }
  }
  double theta0 = radians(request.azimuth_deg);
  if (stereo)
    theta0 = std::max(-kMaxAzimuthStereoRad, std::min(kMaxAzimuthStereoRad, theta0));
  else
    theta0 = std::remainder(theta0, 2 * kPi);
  double phi0 = std::remainder(radians(request.elevation_deg), 2 * kPi);
  if (phi0 <= -kPi) phi0 += 2 * kPi;
  const double d_max = field.full_diagonal(width, height, stereo);
  const double d_min = std::min(kMinDiagonalRad, d_max);
  const double diagonal = d_min + request.coverage * (d_max - d_min);
  Projection chosen;
  if (!forced) {
    chosen = allowed.back();
    for (size_t i = 0; i + 1 < allowed.size(); i++) {
      const Projection proj = allowed[i];
      const double p = solve_pitch(proj, stereo, width, height, theta0, diagonal);
      const auto a = window_angles(proj, stereo, width, height, theta0, p);
      if (std::abs(std::hypot(a[0], a[1]) - diagonal) > 1e-9 * std::max(1.0, diagonal)) continue;
      if (a[0] <= kAutoSwitchRad + 1e-12 && (proj == Projection::cylinder || a[1] <= kAutoSwitchRad + 1e-12)) {
        chosen = proj;
        break;
      }
    }
  } else {
    chosen = *forced;
  }
  Window w;
  w.projection = chosen;
  w.stereo = stereo;
  w.width = width;
  w.height = height;
  w.theta0 = theta0;
  w.phi0 = phi0;
  w.pitch = solve_pitch(chosen, stereo, width, height, theta0, diagonal);
  w.coverage = request.coverage;
  const auto a = window_angles(chosen, stereo, width, height, theta0, w.pitch);
  w.h_rad = a[0];
  w.v_rad = a[1];
  w.frame_width = width;
  w.frame_height = height;
  return w;
}

Window Window::region(int32_t w, int32_t h, int32_t dx, int32_t dy) const noexcept {
  Window r = *this;
  r.width = w;
  r.height = h;
  r.x0 = x0 + dx;
  r.y0 = y0 + dy;
  return r;
}

double Window::d_rad() const noexcept { return std::hypot(h_rad, v_rad); }

std::array<double, 2> Window::focal() const noexcept {
  const double c = std::cos(theta0);
  if (stereo && projection == Projection::plane) return {c * c / pitch, c / pitch};
  if (stereo && projection == Projection::cylinder) return {c * c / pitch, c * c / pitch};
  return {1.0 / pitch, 1.0 / pitch};
}

std::array<Vec3, 3> Window::axes() const noexcept {
  const double st = std::sin(theta0), ct = std::cos(theta0), sp = std::sin(phi0), cp = std::cos(phi0);
  if (stereo) return {Vec3{1.0, 0.0, 0.0}, Vec3{0.0, cp, sp}, Vec3{0.0, -sp, cp}};
  const Vec3 z{st, -sp * ct, cp * ct};
  const Vec3 x{ct, sp * st, -cp * st};
  const Vec3 y{z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0]};
  return {x, y, z};
}

Vec3 Window::pixel_ray(double u, double v, bool unit) const noexcept {
  const double p = pitch, du = u - cx(), dv = v - cy();
  if (stereo && (projection == Projection::sphere || projection == Projection::cylinder)) {
    double th;
    if (projection == Projection::sphere) {
      th = theta0 + du * p;
    } else {
      const double f = std::pow(std::cos(theta0), 2) / pitch;
      th = std::atan(std::tan(theta0) + du / f);
    }
    const double ph = phi0 - dv * (p / std::cos(theta0));
    return ray_of(th, ph);
  }
  const auto A = axes();
  Vec3 r;
  if (projection == Projection::plane) {
    const auto f = focal();
    const double x = du / f[0] + (stereo ? std::tan(theta0) : 0.0);
    const double y = dv / f[1];
    for (int i = 0; i < 3; i++) r[i] = x * A[0][i] + y * A[1][i] + A[2][i];
  } else {
    const double x = du * p, y = dv * p;
    const double rho = std::hypot(x, y);
    const double alpha = 2.0 * std::atan(rho / 2.0);
    const double s = rho > 0 ? std::sin(alpha) / rho : 1.0;
    const double ca = std::cos(alpha);
    for (int i = 0; i < 3; i++) r[i] = (x * s) * A[0][i] + (y * s) * A[1][i] + ca * A[2][i];
    return r;
  }
  if (unit) {
    const double n = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
    for (auto &c : r) c /= n;
  }
  return r;
}

std::optional<std::array<double, 2>> Window::ray_pixel(const Vec3 &ray) const noexcept {
  const double n = std::sqrt(ray[0] * ray[0] + ray[1] * ray[1] + ray[2] * ray[2]);
  if (!(n > 0)) return std::nullopt;
  const Vec3 r{ray[0] / n, ray[1] / n, ray[2] / n};
  if (stereo && (projection == Projection::sphere || projection == Projection::cylinder)) {
    const double th = std::asin(std::clamp(r[0], -1.0, 1.0));
    if (std::abs(th) >= kPi / 2 - 1e-12) return std::nullopt;
    const double ph = std::atan2(-r[1], r[2]);
    double dph = std::fmod(ph - phi0 + kPi, 2 * kPi);  // np.mod: the sign of the divisor
    if (dph < 0) dph += 2 * kPi;
    dph -= kPi;
    const double v = cy() - dph * std::cos(theta0) / pitch;
    double u;
    if (projection == Projection::sphere) {
      u = cx() + (th - theta0) / pitch;
    } else {
      const double f = std::pow(std::cos(theta0), 2) / pitch;
      u = cx() + f * (std::tan(th) - std::tan(theta0));
    }
    return std::array<double, 2>{u, v};
  }
  const auto A = axes();
  auto dot = [&](const Vec3 &a) { return r[0] * a[0] + r[1] * a[1] + r[2] * a[2]; };
  const double x = dot(A[0]), y = dot(A[1]), z = dot(A[2]);
  if (projection == Projection::plane) {
    if (!(z > 1e-12)) return std::nullopt;
    const auto f = focal();
    const double t0 = stereo ? std::tan(theta0) : 0.0;
    return std::array<double, 2>{cx() + f[0] * (x / z - t0), cy() + f[1] * (y / z)};
  }
  const double alpha = std::acos(std::clamp(z, -1.0, 1.0));
  if (!(alpha < kPi - 1e-9)) return std::nullopt;
  const double s = std::hypot(x, y);
  const double rho = 2.0 * std::tan(alpha / 2.0);
  const double k = (s > 0 ? rho / s : 0.0) / pitch;
  return std::array<double, 2>{cx() + x * k, cy() + y * k};
}

double Window::disparity_depth(double d, double u, double baseline_m) const noexcept {
  if (!stereo) return kNaN;
  double out;
  if (projection == Projection::plane) {
    out = focal()[0] * baseline_m / d;
  } else if (projection == Projection::cylinder) {
    const double f = focal()[0];
    const double th = std::atan(std::tan(theta0) + (u - cx()) / f);
    out = (f * baseline_m / d) / std::cos(th);
  } else {
    const double th = theta0 + (u - cx()) * pitch;
    const double dth = d * pitch;
    out = baseline_m * std::cos(th - dth) / std::sin(dth);
  }
  return (d > 0 && std::isfinite(out) && out > 0) ? out : kNaN;
}

double Window::range_of_depth(double depth, double u, double v) const noexcept {
  if (depth_is_range()) return depth;
  const Vec3 r = pixel_ray(u, v, false);
  return depth * std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
}

namespace {

template <typename T>
std::vector<T> grid_rays_of(const Window &w, double u_offset, bool unit) {
  const size_t W = static_cast<size_t>(w.width), H = static_cast<size_t>(w.height);
  std::vector<T> out(W * H * 3);
  if (w.stereo && (w.projection == Projection::sphere || w.projection == Projection::cylinder)) {
    // separable: theta by column, phi by row
    std::vector<T> ct(W), st(W), cp(H), sp(H);
    const double f = std::pow(std::cos(w.theta0), 2) / w.pitch;
    for (size_t u = 0; u < W; u++) {
      const double uu = static_cast<double>(u) - u_offset;
      const double th = w.projection == Projection::sphere ? w.theta0 + (uu - w.cx()) * w.pitch
                                                           : std::atan(std::tan(w.theta0) + (uu - w.cx()) / f);
      ct[u] = static_cast<T>(std::cos(th));
      st[u] = static_cast<T>(std::sin(th));
    }
    for (size_t v = 0; v < H; v++) {
      const double ph = w.phi0 - (static_cast<double>(v) - w.cy()) * (w.pitch / std::cos(w.theta0));
      cp[v] = static_cast<T>(std::cos(ph));
      sp[v] = static_cast<T>(std::sin(ph));
    }
    for (size_t v = 0; v < H; v++)
      for (size_t u = 0; u < W; u++) {
        T *o = &out[(v * W + u) * 3];
        o[0] = st[u];
        o[1] = -sp[v] * ct[u];
        o[2] = cp[v] * ct[u];
      }
    return out;
  }
  for (size_t v = 0; v < H; v++)
    for (size_t u = 0; u < W; u++) {
      const Vec3 r = w.pixel_ray(static_cast<double>(u) - u_offset, static_cast<double>(v), unit);
      T *o = &out[(v * W + u) * 3];
      for (int c = 0; c < 3; c++) o[c] = static_cast<T>(r[c]);
    }
  return out;
}

}  // namespace

std::vector<double> grid_rays(const Window &w, double u_offset, bool unit) {
  return grid_rays_of<double>(w, u_offset, unit);
}

std::vector<std::array<double, 2>> outline_pixels(const Window &w, int32_t per_side) {
  // the whole window's border (a region's: its whole frame), in canvas pixels
  const double W = w.frame_width - 1.0, H = w.frame_height - 1.0;
  const double ox = w.x0, oy = w.y0;
  const double step = 1.0 / per_side;
  std::vector<std::array<double, 2>> out;
  out.reserve(static_cast<size_t>(4 * per_side));
  for (int32_t k = 0; k < per_side; k++) out.push_back({k * step * W - ox, 0.0 - oy});
  for (int32_t k = 0; k < per_side; k++) out.push_back({W - ox, k * step * H - oy});
  for (int32_t k = 0; k < per_side; k++) out.push_back({W - k * step * W - ox, H - oy});
  for (int32_t k = 0; k < per_side; k++) out.push_back({0.0 - ox, H - k * step * H - oy});
  return out;
}

bool Geometry::edge_warning() const noexcept { return std::isfinite(edge_accuracy) && edge_accuracy < kEdgeAccuracyWarn; }

}  // namespace depz::view
