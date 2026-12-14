// SPDX-License-Identifier: Apache-2.0
//
// The view window of a wide-angle camera, the C API (depz/base/view.h): a
// frame's and a calibration's window (the closed calibration computes it:
// geometry::Calibration::view_geometry) and the window's formulas on a
// depz_view_geometry_t (geometry/view.hpp, open). Python: ViewGeometry,
// FramePacket.view.
#include <depz/depz.h>

#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <memory>
#include <string>

#include "base/objects.hpp"
#include "common/abi.hpp"
#include "geometry/calibration.hpp"
#include "geometry/view.hpp"

using depz::detail::fail;
using depz::detail::guarded;
using depz::detail::null_argument;

namespace depz::detail {

// The C struct of a window (Python: ViewGeometry.to_dict, without the mask and the outline).
depz_view_geometry_t view_geometry_c(const depz::view::Geometry &g) {
  const double kNaN = std::numeric_limits<double>::quiet_NaN();
  depz_view_geometry_t v{};
  v.struct_size = sizeof v;
  const depz::view::Window &w = g.window;
  v.projection = static_cast<int32_t>(w.projection);
  v.azimuth_deg = g.azimuth_deg;
  v.elevation_deg = g.elevation_deg;
  v.coverage = w.coverage;
  v.width = w.width;
  v.height = w.height;
  v.h_fov_deg = g.h_fov_deg;
  v.v_fov_deg = g.v_fov_deg;
  v.d_fov_deg = g.d_fov_deg;
  v.px_per_deg = g.px_per_deg;
  v.lens_px_per_deg = g.lens_px_per_deg;
  v.valid_fraction = g.valid_fraction;
  v.edge_accuracy = w.stereo ? g.edge_accuracy : kNaN;
  v.edge_warning = g.edge_warning() ? 1 : 0;
  v.depth_kind = w.depth_is_range() ? DEPZ_VIEW_DEPTH_RANGE : DEPZ_VIEW_DEPTH_Z;
  v.is_stereo = w.stereo ? 1 : 0;
  v.baseline_m = w.stereo ? g.baseline_m : kNaN;
  v.right_shift_px = g.right_shift_px;
  v.theta0 = w.theta0;
  v.phi0 = w.phi0;
  v.pitch = w.pitch;
  v.h_rad = w.h_rad;
  v.v_rad = w.v_rad;
  v.eye_w = g.eye_w;
  v.eye_h = g.eye_h;
  v.outline_points = g.outline_left_px.size();
  v.frame_width = w.frame_width;
  v.frame_height = w.frame_height;
  v.x0 = w.x0;
  v.y0 = w.y0;
  v.azimuth_min_deg = g.azimuth_min_deg;
  v.azimuth_max_deg = g.azimuth_max_deg;
  v.elevation_min_deg = g.elevation_min_deg;
  v.elevation_max_deg = g.elevation_max_deg;
  v.model_reach_deg = g.model_reach_deg;
  v.past_model_reach = g.past_model_reach ? 1 : 0;
  return v;
}

}  // namespace depz::detail

namespace {

using depz::view::Geometry;
using depz::view::Projection;
using depz::view::Window;

// The buffer rule (base/view.h): *needed always; buf NULL with cap 0 asks.
template <class T>
depz_status copy_out(const T *src, size_t n, T *buf, size_t cap, size_t *needed) {
  if (needed == nullptr) return null_argument("needed");
  *needed = n;
  if (buf == nullptr && cap == 0) return DEPZ_OK;
  if (buf == nullptr) return null_argument("buf");
  if (cap < n)
    return fail(DEPZ_E_INVALID_ARGUMENT, "the buffer is too small",
                "{\"cap\": " + std::to_string(cap) + ", \"needed\": " + std::to_string(n) + "}");
  if (n > 0) std::memcpy(buf, src, sizeof(T) * n);
  return DEPZ_OK;
}

depz_status give_geometry(const Geometry &g, depz_view_geometry_t *out) {
  if (depz_status bad = depz::detail::check_out(out)) return bad;
  depz::detail::write_out(out, depz::detail::view_geometry_c(g));
  return DEPZ_OK;
}

depz_status give_mask(const Geometry &g, uint8_t *buf, size_t cap, size_t *needed) {
  return copy_out(g.mask.data(), g.mask.size(), buf, cap, needed);
}

depz_status give_outline(const Geometry &g, float *buf, size_t cap, size_t *needed) {
  return copy_out(g.outline_left_px.empty() ? nullptr : g.outline_left_px.front().data(),
                  2 * g.outline_left_px.size(), buf, cap, needed);
}

// A frame's window: none without a calibration or on a pinhole one.
depz_status frame_geometry(const depz_frame *f, std::shared_ptr<const Geometry> &g) {
  if (f == nullptr) return null_argument("f");
  g = f->view;
  if (!g)
    return fail(DEPZ_E_UNAVAILABLE,
                "the frame has no view window (a pinhole calibration has none, or the "
                "frame was not rectified)");
  return DEPZ_OK;
}

depz_status calibration_geometry(const depz_calibration *cal, std::shared_ptr<const Geometry> &g) {
  if (cal == nullptr) return null_argument("cal");
  if (!cal->cal->supports_view())
    return fail(DEPZ_E_UNAVAILABLE, "a pinhole calibration has no view window");
  if (cal->cal->layout() == nullptr)
    return fail(DEPZ_E_INVALID_STATE, "the calibration has no canvas (depz_calibration_with_canvas)");
  g = cal->cal->view_geometry();
  if (!g) return fail(DEPZ_E_INTERNAL, "a view canvas without its window");
  return DEPZ_OK;
}

// The window of a C struct (the formulas need only these fields).
depz_status window_of(const depz_view_geometry_t *g, Window &w) {
  if (g == nullptr) return null_argument("g");
  if (g->struct_size < offsetof(depz_view_geometry_t, eye_w))
    return fail(DEPZ_E_UNSUPPORTED_VERSION, "the struct_size of depz_view_geometry_t is too small to read");
  if (g->projection < DEPZ_VIEW_PLANE || g->projection > DEPZ_VIEW_STEREOGRAPHIC)
    return fail(DEPZ_E_INVALID_ARGUMENT, "not a projection of a view window",
                "{\"projection\": " + std::to_string(g->projection) + "}");
  const bool stereo = g->is_stereo != 0;
  const auto p = static_cast<Projection>(g->projection);
  if ((stereo && p == Projection::stereographic) || (!stereo && p == Projection::sphere))
    return fail(DEPZ_E_INVALID_ARGUMENT, "the projection is not one of this kind of camera");
  if (g->width < 1 || g->height < 1 || !(std::isfinite(g->pitch) && g->pitch > 0) || !std::isfinite(g->theta0) ||
      !std::isfinite(g->phi0))
    return fail(DEPZ_E_INVALID_ARGUMENT, "not a solved view window (width, height, pitch, theta0, phi0)");
  w.projection = p;
  w.stereo = stereo;
  w.width = g->width;
  w.height = g->height;
  w.theta0 = g->theta0;
  w.phi0 = g->phi0;
  w.pitch = g->pitch;
  w.coverage = g->coverage;
  w.h_rad = g->h_rad;
  w.v_rad = g->v_rad;
  // a struct of before the region fields: the canvas is the whole window
  const bool region = g->struct_size >= offsetof(depz_view_geometry_t, y0) + sizeof g->y0;
  w.frame_width = region ? g->frame_width : g->width;
  w.frame_height = region ? g->frame_height : g->height;
  w.x0 = region ? g->x0 : 0;
  w.y0 = region ? g->y0 : 0;
  if (w.frame_width < 1 || w.frame_height < 1)
    return fail(DEPZ_E_INVALID_ARGUMENT, "not a solved view window (frame_width, frame_height)");
  return DEPZ_OK;
}

}  // namespace

DEPZ_API depz_status depz_frame_view(const depz_frame *f, depz_view_geometry_t *out) {
  return guarded([&]() -> depz_status {
    std::shared_ptr<const Geometry> g;
    if (depz_status s = frame_geometry(f, g)) return s;
    return give_geometry(*g, out);
  });
}

DEPZ_API depz_status depz_frame_view_mask(const depz_frame *f, uint8_t *buf, size_t cap, size_t *needed) {
  return guarded([&]() -> depz_status {
    std::shared_ptr<const Geometry> g;
    if (depz_status s = frame_geometry(f, g)) return s;
    return give_mask(*g, buf, cap, needed);
  });
}

DEPZ_API depz_status depz_frame_view_outline(const depz_frame *f, float *buf, size_t cap, size_t *needed) {
  return guarded([&]() -> depz_status {
    std::shared_ptr<const Geometry> g;
    if (depz_status s = frame_geometry(f, g)) return s;
    return give_outline(*g, buf, cap, needed);
  });
}

DEPZ_API depz_status depz_calibration_view(const depz_calibration *cal, depz_view_geometry_t *out) {
  return guarded([&]() -> depz_status {
    std::shared_ptr<const Geometry> g;
    if (depz_status s = calibration_geometry(cal, g)) return s;
    return give_geometry(*g, out);
  });
}

DEPZ_API depz_status depz_calibration_view_coverage(const depz_calibration *cal, double h_fov_deg, int32_t width,
                                                    int32_t height, double azimuth_deg, double elevation_deg,
                                                    double *coverage) {
  return guarded([&]() -> depz_status {
    if (cal == nullptr) return null_argument("cal");
    if (coverage == nullptr) return null_argument("coverage");
    if (!cal->cal->supports_view()) return fail(DEPZ_E_UNAVAILABLE, "a pinhole calibration has no view window");
    if (width < 1 || height < 1) return fail(DEPZ_E_INVALID_ARGUMENT, "the canvas must be at least one pixel");
    try {
      *coverage = cal->cal->view_coverage(h_fov_deg, width, height, azimuth_deg, elevation_deg);
    } catch (const depz::geometry::Error &e) {
      return fail(e.code(), e.what());
    }
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_calibration_view_mask(const depz_calibration *cal, uint8_t *buf, size_t cap,
                                                size_t *needed) {
  return guarded([&]() -> depz_status {
    std::shared_ptr<const Geometry> g;
    if (depz_status s = calibration_geometry(cal, g)) return s;
    return give_mask(*g, buf, cap, needed);
  });
}

DEPZ_API depz_status depz_calibration_view_outline(const depz_calibration *cal, float *buf, size_t cap,
                                                   size_t *needed) {
  return guarded([&]() -> depz_status {
    std::shared_ptr<const Geometry> g;
    if (depz_status s = calibration_geometry(cal, g)) return s;
    return give_outline(*g, buf, cap, needed);
  });
}

DEPZ_API depz_status depz_view_pixel_to_ray(const depz_view_geometry_t *g, double u, double v, double ray[3]) {
  return guarded([&]() -> depz_status {
    if (ray == nullptr) return null_argument("ray");
    Window w;
    if (depz_status s = window_of(g, w)) return s;
    const auto r = w.pixel_ray(u, v, true);
    ray[0] = r[0];
    ray[1] = r[1];
    ray[2] = r[2];
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_view_ray_to_pixel(const depz_view_geometry_t *g, const double ray[3], double *u, double *v,
                                            int32_t *reached) {
  return guarded([&]() -> depz_status {
    if (ray == nullptr) return null_argument("ray");
    if (u == nullptr) return null_argument("u");
    if (v == nullptr) return null_argument("v");
    if (reached == nullptr) return null_argument("reached");
    Window w;
    if (depz_status s = window_of(g, w)) return s;
    const auto px = w.ray_pixel({ray[0], ray[1], ray[2]});
    const double kNaN = std::numeric_limits<double>::quiet_NaN();
    *u = px ? (*px)[0] : kNaN;
    *v = px ? (*px)[1] : kNaN;
    *reached = px ? 1 : 0;
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_view_disparity_to_range(const depz_view_geometry_t *g, double disparity, double u,
                                                  double v, double *range_m) {
  return guarded([&]() -> depz_status {
    if (range_m == nullptr) return null_argument("range_m");
    Window w;
    if (depz_status s = window_of(g, w)) return s;
    if (!w.stereo) return fail(DEPZ_E_UNAVAILABLE, "a mono view window has no disparity");
    const double d = w.disparity_depth(disparity, u, g->baseline_m);
    *range_m = w.range_of_depth(d, u, v);
    return DEPZ_OK;
  });
}
