/* SPDX-License-Identifier: Apache-2.0 */
/* GENERATED: a copy of contracts/sdk/include/depz/base/canvas.h written by scripts/export_contracts.py. Change the contract, not this copy. */
/* DEPZ Camera SDK - C API, the base module (libdepz): Calibration: controls and the canvas.
 * A part of depz/depz.h, which includes the parts in order: include
 * <depz/depz.h>, not this file. */
#ifndef DEPZ_DEPZ_H
#error "include <depz/depz.h>, not its parts"
#endif /* a part of depz/depz.h */
/* ==== Calibration: controls and the canvas ================================= */

/* After the records they use (controls, eyes, images, regions: above). */

/* The calibration's controls with their values in it: canvas_fit_mode, and
 * rectify_alpha (OpenCV). A wide-angle calibration's view window is the
 * pipeline's (DEPZ_SCOPE_VIEW), not the calibration's. Python: controls(),
 * control_get, controls_to_dict. has_value and has_default as Python's None:
 * 1 for a control with its value / default (a calibration's controls have
 * both: each is declared with a default and seeded with it), else 0. */
DEPZ_API depz_status depz_calibration_control_count(const depz_calibration *cal, size_t *n);
DEPZ_API depz_status depz_calibration_control_at(const depz_calibration *cal, size_t i, depz_control_t *out);
/* Member i of an enum control. A name it has not: DEPZ_E_NOT_FOUND. */
DEPZ_API depz_status depz_calibration_control_enum_member(const depz_calibration *cal, const char *name,
                                                          size_t i, depz_enum_member_t *out);
/* A new calibration with one control set, coerced as the reference's
 * control_set (clamped to [min, max], snapped to the step; rectify_alpha -1:
 * OpenCV's automatic alpha) and the rectification made again; no canvas. A
 * name it has not: DEPZ_E_NOT_FOUND (details {"control"}); a value an enum
 * does not have, or a text that is no number for a number:
 * DEPZ_E_INVALID_ARGUMENT. _text for an enum of words (a number given as text
 * is read as a number). Python: control_set (the binding's Calibration takes
 * the new one). */
DEPZ_API depz_status depz_calibration_with_control_number(const depz_calibration *cal, const char *name,
                                                          double value, depz_calibration **out);
DEPZ_API depz_status depz_calibration_with_control_text(const depz_calibration *cal, const char *name,
                                                        const char *value, depz_calibration **out);

/* -- The canvas: the rectified eyes as a model sees them ---------------------
 * (contracts/rectification/README.md) */

typedef struct {
  uint32_t struct_size;
  int32_t canvas_width, canvas_height;  /* > 0 */
  int32_t eye_width, eye_height;  /* one eye as the camera delivers it (the calibration is
                                     rescaled to it); 0, 0: the calibration's image size */
  const depz_roi_t *roi;         /* a region of the rectified frame instead of all of it; NULL:
                                    the whole frame (a pinhole canvas only) */
  int32_t right_shift_px;        /* the right eye's window this far to the left (stereo) */
  depz_eye eye;                  /* the eye depth and points are in; default: left */
  /* Appended (struct_size): the view window of a wide-angle calibration
   * (base/view.h); ignored by a pinhole one. view_set 0 (or a struct_size that
   * ends before it) is the default window, whatever the fields below hold: the
   * whole field (coverage 1) straight ahead, projection auto. */
  int32_t view_set;              /* 1: the fields below are the window asked for */
  int32_t view_projection;       /* DEPZ_VIEW_AUTO (0) or a projection the camera takes */
  double view_coverage;          /* 0 ... 1 (clamped): 0 a 40 degree diagonal, 1 the whole field */
  double view_azimuth_deg, view_elevation_deg;
} depz_canvas_options_t;
static inline void depz_canvas_options_init(depz_canvas_options_t *o) {
  memset(o, 0, sizeof *o);
  o->struct_size = (uint32_t)sizeof *o;
  o->roi = NULL;
  o->right_shift_px = 0;
  o->eye = DEPZ_EYE_DEFAULT;
  o->view_set = 0;
  o->view_projection = DEPZ_VIEW_AUTO;
  o->view_coverage = 1.0;
  o->view_azimuth_deg = 0.0;
  o->view_elevation_deg = 0.0;
}

/* A new calibration ready to rectify onto a canvas: its maps, layout and
 * canvas projection. A roi outside depz_roi_t's rule (Python InferenceRoi's
 * message: contracts/sdk/pipeline_config_vectors.json), a canvas not > 0, a region larger than the canvas, a
 * region on a view window, a view number not finite or a projection the
 * camera does not take (a sphere on a mono one, stereographic on a stereo
 * one), the right eye of a mono
 * calibration or with a shift, eye sizes of another aspect ratio:
 * DEPZ_E_INVALID_ARGUMENT. opt NULL: DEPZ_E_INVALID_ARGUMENT (the canvas size
 * is required). Python: the canvas of a pipeline (Calibration._prepare_canvas). */
DEPZ_API depz_status depz_calibration_with_canvas(const depz_calibration *cal, const depz_canvas_options_t *opt,
                                                  depz_calibration **out);

/* Where the rectified eye sits in the canvas. Python: CanvasLayout. */
typedef struct {
  uint32_t struct_size;
  double scale;                  /* raw eye -> canvas pixel ratio */
  int32_t valid_w, valid_h;      /* the unpadded rectified region, canvas px */
  int32_t pad_x, pad_y;          /* its top-left corner in the canvas */
  int32_t eye_w, eye_h;          /* the raw eye */
  int32_t frame_x, frame_y, frame_w, frame_h;  /* a region's place in the whole frame; 0: none */
  int32_t right_shift_px;
  depz_eye eye;                  /* DEPZ_EYE_LEFT or DEPZ_EYE_RIGHT */
  int32_t canvas_width, canvas_height;
  int32_t is_view;               /* a wide-angle calibration's view window (base/view.h; else pinhole) */
  int32_t is_border_replicate;   /* remap's border repeats the edge (else black) */
} depz_canvas_layout_t;
/* Without a canvas: DEPZ_E_INVALID_STATE. */
DEPZ_API depz_status depz_calibration_canvas_layout(const depz_calibration *cal, depz_canvas_layout_t *out);

/* The 3 x 4 projection (row major) of an eye on a pinhole canvas; DEPZ_EYE_DEFAULT:
 * the canvas's eye (the one depth and points are in). A view window has
 * none: DEPZ_E_UNAVAILABLE; without a canvas: DEPZ_E_INVALID_STATE;
 * the right eye of a mono calibration: DEPZ_E_INVALID_ARGUMENT. */
DEPZ_API depz_status depz_calibration_canvas_projection(const depz_calibration *cal, depz_eye eye,
                                                        double out[12]);

/* An eye of a pinhole calibration (lens model opencv5 / opencv8) as OpenCV names
 * its calibration, row major, at the calibration's image size (no canvas
 * needed): K the raw eye's camera matrix, D its k1 k2 p1 p2 k3 k4 k5 k6, R the
 * rotation that rectifies it, P its rectified projection
 * (cv2.stereoRectify's R1 / P1, R2 / P2; mono: identity and K | 0). OpenCV's
 * initUndistortRectifyMap(K, D, R, P) rectifies the raw eye at its own size;
 * with the canvas's projection (depz_calibration_canvas_projection) in place of
 * P it gives the canvas, with the canvas's border (depz_canvas_layout_t's
 * is_border_replicate: BORDER_REPLICATE, else black) to match its pixels
 * exactly. DEPZ_EYE_DEFAULT: left. A wide-angle lens:
 * DEPZ_E_UNAVAILABLE, whichever eye is named (the lens is checked first); the
 * right eye of a mono calibration, an eye that is none of the three:
 * DEPZ_E_INVALID_ARGUMENT. Python: Calibration.eye_rectification. */
typedef struct {
  uint32_t struct_size;
  int32_t width, height;         /* the raw eye these hold for (the image size) */
  double K[9];
  double D[8];
  double R[9];
  double P[12];
} depz_eye_rectification_t;
DEPZ_API depz_status depz_calibration_eye_rectification(const depz_calibration *cal, depz_eye eye,
                                                        depz_eye_rectification_t *out);

/* The canvas's remap of an eye (DEPZ_EYE_DEFAULT: left) in OpenCV's fixed point
 * (CV_16SC2 + CV_16UC1): canvas pixel k (row by row) reads the raw eye at
 * (xy[2k] + (index[k] & 31) / 32, xy[2k+1] + (index[k] >> 5) / 32);
 * (-1, -1, 0) where the lens model does not cover it. Into the caller's
 * buffers; pixels = canvas_width * canvas_height (else DEPZ_E_INVALID_ARGUMENT).
 * Without a canvas: DEPZ_E_INVALID_STATE. */
DEPZ_API depz_status depz_calibration_canvas_map(const depz_calibration *cal, depz_eye eye, int16_t *xy,
                                                 uint16_t *index, size_t pixels);

/* A raw eye (BGR8, any size) rectified onto the canvas: OpenCV's remap,
 * bilinear, with the canvas's border; into the caller's canvas_width x
 * canvas_height BGR8 buffer (out_stride_bytes >= 3 * canvas_width). Python:
 * the canvas remap of a calibration. */
DEPZ_API depz_status depz_calibration_rectify(const depz_calibration *cal, depz_eye eye, const depz_image_t *raw,
                                              void *out, int32_t out_stride_bytes);

/* Disparity on the canvas (canvas px; float32, width x height, row by row)
 * to depth in metres: z = f * B / d on a pinhole canvas; on a view window its
 * depth kind (base/view.h: z on a plane, else the range; the true disparity,
 * 0 outside its mask); 0 where d <= 0.1 px. Float32 arithmetic as the
 * reference. Into the caller's buffer. A mono calibration: DEPZ_E_UNAVAILABLE;
 * a wide-angle calibration without a canvas: DEPZ_E_INVALID_STATE.
 * Python: Calibration.disparity_to_depth. */
DEPZ_API depz_status depz_calibration_disparity_to_depth(const depz_calibration *cal, const float *disparity,
                                                         int32_t width, int32_t height, float *depth);
/* Depth (m) to points (x, y, z float32 per pixel, row by row) in the
 * rectified frame of the canvas eye. A map of the canvas's valid size is the
 * valid region (its pixel 0, 0 is canvas pixel pad_x, pad_y). A pinhole
 * canvas not made yet: DEPZ_E_INVALID_STATE. Python:
 * Calibration.depth_to_point_cloud. */
DEPZ_API depz_status depz_calibration_depth_to_point_cloud(const depz_calibration *cal, const float *depth,
                                                           int32_t width, int32_t height, float *points);

