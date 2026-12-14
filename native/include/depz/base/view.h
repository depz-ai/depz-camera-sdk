/* SPDX-License-Identifier: Apache-2.0 */
/* GENERATED: a copy of contracts/sdk/include/depz/base/view.h written by scripts/export_contracts.py. Change the contract, not this copy. */
/* DEPZ Camera SDK - C API, the base module (libdepz): the view window.
 * A part of depz/depz.h, which includes the parts in order: include
 * <depz/depz.h>, not this file. */
#ifndef DEPZ_DEPZ_H
#error "include <depz/depz.h>, not its parts"
#endif /* a part of depz/depz.h */
/* ==== The view window of a wide-angle camera ================================ */

/* A wide-angle calibration (fisheye, EUCM, splined; stereo or mono) is
 * rectified onto a view window: the part of the lens's field a canvas shows,
 * turned to an azimuth and an elevation, of a size between a 40 degree
 * diagonal and the lens's whole field (coverage 0 ... 1), in one of a few
 * projections (contracts/view/README.md, view.json). A pinhole calibration
 * shows a region of the rectified frame instead (depz_roi_t). The pipeline's
 * controls of scope DEPZ_SCOPE_VIEW set it: coverage, azimuth_deg,
 * elevation_deg, projection ("auto", "plane", "cylinder", "sphere",
 * "stereographic"); a change rebuilds the rectification maps only.
 *
 * Directions are rays of the camera frame, which the window does not move: a
 * stereo pair's rectified frame (the left camera's centre, X along the
 * baseline towards the right camera, Y down, Z forward), a mono camera's own
 * frame. ray(theta, phi) = (sin theta, -sin phi cos theta, cos phi cos theta):
 * theta the azimuth (towards +X), phi the elevation (up). Canvas pixel
 * centres at whole numbers. Python: depz_camera_sdk.ViewGeometry. */

/* The projections (depz_view_geometry_t.projection); DEPZ_VIEW_AUTO only in a
 * request (depz_canvas_options_t.view_projection; 0, so a zeroed request asks
 * for it). */
enum {
  DEPZ_VIEW_AUTO = 0,
  DEPZ_VIEW_PLANE = 1,
  DEPZ_VIEW_CYLINDER = 2,
  DEPZ_VIEW_SPHERE = 3,      /* stereo only */
  DEPZ_VIEW_STEREOGRAPHIC = 4  /* mono only */
};
/* What the depth of a view window is (depz_view_geometry_t.depth_kind). */
enum {
  DEPZ_VIEW_DEPTH_RANGE = 0,  /* the distance from the eye's centre along the pixel's ray */
  DEPZ_VIEW_DEPTH_Z = 1       /* the distance along the window's axis (a plane) */
};

typedef struct {
  uint32_t struct_size;
  int32_t projection;            /* DEPZ_VIEW_PLANE ... DEPZ_VIEW_STEREOGRAPHIC */
  double azimuth_deg;            /* the window centre's azimuth (a stereo one within +-89) */
  double elevation_deg;          /* the window centre's elevation, (-180, 180] */
  double coverage;               /* the size asked for, 0 ... 1 */
  int32_t width, height;         /* the canvas, pixels */
  double h_fov_deg, v_fov_deg;   /* the window's angles through its centre */
  double d_fov_deg;              /* sqrt(H^2 + V^2): the size the coverage is linear in */
  double px_per_deg;             /* canvas pixels per degree at the centre (both axes) */
  double lens_px_per_deg;        /* the left eye's raw pixels per degree there (NaN: not seen) */
  double valid_fraction;         /* the share of pixels every eye sees (the mask) */
  double edge_accuracy;          /* stereo: depth accuracy at the worst seen pixel as a share of
                                    straight ahead's; NaN for a mono camera */
  int32_t edge_warning;          /* 1: edge_accuracy below view.json edge_accuracy_warn */
  int32_t depth_kind;            /* DEPZ_VIEW_DEPTH_RANGE or DEPZ_VIEW_DEPTH_Z */
  int32_t is_stereo;             /* 1: a stereo pair's window (rows are epipolar planes) */
  double baseline_m;             /* NaN for a mono camera */
  int32_t right_shift_px;        /* the disparity offset the right eye's window moved by */
  /* the solved window: its centre's angles (radians), the angular pitch at
   * the centre (radians per pixel, both axes), its angles through the centre */
  double theta0, phi0, pitch, h_rad, v_rad;
  int32_t eye_w, eye_h;          /* the raw eye the outline is in */
  size_t outline_points;         /* how many points depz_view_outline gives */
  /* Appended (struct_size). A region of the window (depz_canvas_options_t's roi, a
   * pipeline's region of interest): the whole window's size (frame_width x frame_height,
   * the region's density) and the canvas's top-left pixel in it (x0, y0); the canvas
   * pixel (u, v) is the window's (u + x0, v + y0). Without a region: the canvas's size
   * and 0, 0. The window centre is canvas pixel ((frame_width - 1) / 2 - x0,
   * (frame_height - 1) / 2 - y0); the outline is the whole window's. */
  int32_t frame_width, frame_height;
  int32_t x0, y0;
  /* Appended (struct_size). Where the window's centre can be turned to, degrees: the
   * lens's common field at elevation 0 (azimuths; a stereo pair's within +-89) and at
   * azimuth 0 (elevations). What an Azimuth / Elevation slider spans. Python:
   * ViewGeometry.azimuth_range_deg, elevation_range_deg. */
  double azimuth_min_deg, azimuth_max_deg;
  double elevation_min_deg, elevation_max_deg;
  /* Appended (struct_size). The smallest off-axis angle (degrees, over the eyes) at which a lens
   * model of the calibration turns back (maps further directions to pixels nearer the centre: a
   * fit extrapolated past the corners its calibration saw); NaN when none does within 179.5
   * degrees. past_model_reach 1: the window shows directions past it in that eye (its picture
   * there is not mapped by the lens model; a viewer warns). Python: ViewGeometry.model_reach_deg
   * (None: NaN), past_model_reach. */
  double model_reach_deg;
  int32_t past_model_reach;
} depz_view_geometry_t;

/* The view window of a frame (the canvas it was rectified onto). A pinhole
 * calibration (no window), a frame not rectified:
 * DEPZ_E_UNAVAILABLE. Python: FramePacket.view (None). */
DEPZ_API depz_status depz_frame_view(const depz_frame *f, depz_view_geometry_t *out);
/* The pixels every eye sees: uint8 0/1, width x height, row by row. Buffer
 * rule: *needed = width * height elements; buf NULL (cap 0) asks for it; a
 * cap below it gives DEPZ_E_INVALID_ARGUMENT (and *needed), nothing copied.
 * A frame without a view window: DEPZ_E_UNAVAILABLE. Python: ViewGeometry.mask. */
DEPZ_API depz_status depz_frame_view_mask(const depz_frame *f, uint8_t *buf, size_t cap, size_t *needed);
/* The window's border in the raw left eye: float32 x, y pairs (2 per point,
 * outline_points points), clockwise from the top left; NaN where the eye does
 * not see it. Buffer rule as depz_frame_view_mask, in floats (*needed = 2 *
 * outline_points). Python: ViewGeometry.outline_left_px. */
DEPZ_API depz_status depz_frame_view_outline(const depz_frame *f, float *buf, size_t cap, size_t *needed);

/* The same of a calibration's canvas (depz_calibration_with_canvas). A
 * pinhole calibration: DEPZ_E_UNAVAILABLE; without a canvas:
 * DEPZ_E_INVALID_STATE. */
DEPZ_API depz_status depz_calibration_view(const depz_calibration *cal, depz_view_geometry_t *out);
DEPZ_API depz_status depz_calibration_view_mask(const depz_calibration *cal, uint8_t *buf, size_t cap,
                                                size_t *needed);
DEPZ_API depz_status depz_calibration_view_outline(const depz_calibration *cal, float *buf, size_t cap,
                                                   size_t *needed);

/* The coverage (0 ... 1, depz_view_geometry_t.coverage) of the view window that is h_fov_deg
 * degrees across through its centre (> 0), at azimuth_deg / elevation_deg, on a canvas of
 * width x height: the largest window not wider, in the default projection. *coverage is 1 when
 * even the lens's whole field is not wider. A pinhole calibration: DEPZ_E_UNAVAILABLE; a width
 * not a positive number, a direction not finite, a canvas of no pixels:
 * DEPZ_E_INVALID_ARGUMENT. Needs no canvas. Python: Calibration.view_coverage. */
DEPZ_API depz_status depz_calibration_view_coverage(const depz_calibration *cal, double h_fov_deg, int32_t width,
                                                    int32_t height, double azimuth_deg, double elevation_deg,
                                                    double *coverage);

/* The view window's direction (*azimuth_deg, *elevation_deg: depz_canvas_options_t's view
 * angles) pointed at what the raw pixel (x, y) of `eye` sees (DEPZ_EYE_DEFAULT: the left): the
 * inverse of the lens model, for every wide-angle lens model; both NaN where it sees nothing.
 * Needs no canvas. x or y not finite, not an eye, the right eye of a mono calibration:
 * DEPZ_E_INVALID_ARGUMENT; a pinhole calibration: DEPZ_E_UNAVAILABLE. Python:
 * Calibration.view_direction_of_raw. */
DEPZ_API depz_status depz_calibration_view_direction_of_raw(const depz_calibration *cal, double x, double y,
                                                            depz_eye eye, double *azimuth_deg,
                                                            double *elevation_deg);

/* The window's formulas on a geometry (no handle, nothing allocated).
 * The unit ray (x, y, z) of canvas pixel (u, v), camera frame. Python:
 * ViewGeometry.pixel_to_ray. */
DEPZ_API depz_status depz_view_pixel_to_ray(const depz_view_geometry_t *g, double u, double v, double ray[3]);
/* The canvas pixel of a ray (any length); *reached 0 (u, v NaN) where the
 * window's projection does not reach it (behind a plane, a stereo azimuth of
 * 90 degrees or more, the stereographic antipode). It may lie outside the
 * canvas. Python: ViewGeometry.ray_to_pixel. */
DEPZ_API depz_status depz_view_ray_to_pixel(const depz_view_geometry_t *g, const double ray[3], double *u, double *v,
                                            int32_t *reached);
/* The range in metres from the left eye's centre along the ray of pixel
 * (u, v) of the true disparity d (canvas px); NaN where there is none. A
 * mono window: DEPZ_E_UNAVAILABLE. Python: ViewGeometry.disparity_to_range. */
DEPZ_API depz_status depz_view_disparity_to_range(const depz_view_geometry_t *g, double disparity, double u,
                                                  double v, double *range_m);
