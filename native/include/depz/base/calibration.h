/* SPDX-License-Identifier: Apache-2.0 */
/* GENERATED: a copy of contracts/sdk/include/depz/base/calibration.h written by scripts/export_contracts.py. Change the contract, not this copy. */
/* DEPZ Camera SDK - C API, the base module (libdepz): Calibration.
 * A part of depz/depz.h, which includes the parts in order: include
 * <depz/depz.h>, not this file. */
#ifndef DEPZ_DEPZ_H
#error "include <depz/depz.h>, not its parts"
#endif /* a part of depz/depz.h */
/* ==== Calibration =========================================================== */

/* A calibration: a value, never changed once made. The camera's base
 * calibration, the one a pipeline has in force (with its correction) at the
 * time of the call, or one read from its JSON. A change (another size, a
 * control, a canvas) makes a new calibration. Python: Calibration. */
typedef struct depz_calibration depz_calibration;

DEPZ_API depz_status depz_camera_calibration(const depz_camera *c, depz_calibration **out);

typedef struct {
  uint32_t struct_size;
  int32_t is_stereo;
  double baseline_m;             /* 0 for a mono calibration */
  int32_t image_width, image_height;  /* the eye size the calibration is for */
  char lens_model[32];           /* Calibration.lens_model: "opencv5", "opencv8", "kb4", "eucm",
                                  * "splined" (contracts/calibration/lens_models.json) */
  /* Appended (struct_size): */
  double focal_native_px;        /* the rectified focal length at the image size, px (a
                                    wide-angle model: the lens's own pixels per radian on
                                    the left eye's axis) */
  double focal_canvas_px;        /* the canvas's (depz_calibration_with_canvas); NaN without one */
  /* Appended (struct_size): focal_native_px * baseline_m / image_width, metres: the number
   * that turns a stereo model's disparity limits into distances at any frame size
   * (depth = range_factor_m * frame width / disparity). NaN for a mono calibration or one
   * without a usable geometry (not above 0). The factor of a pipeline rectifying with
   * another rectify_alpha: this field of depz_calibration_with_control_number(cal,
   * "rectify_alpha", alpha). Python: Calibration.range_factor_m() (None for NaN). */
  double range_factor_m;
} depz_calibration_info_t;
DEPZ_API depz_status depz_calibration_info(const depz_calibration *cal, depz_calibration_info_t *out);

/* The SDK calibration JSON (contracts/calibration/sdk_json.md). Buffer rule
 * as depz_last_error_details. */
DEPZ_API depz_status depz_calibration_to_json(const depz_calibration *cal, char *buf, size_t cap,
                                              size_t *needed);
DEPZ_API void depz_calibration_release(depz_calibration *cal);

/* A calibration read from the SDK calibration JSON: one camera (mono) or two
 * (stereo: left, then right), the lens model named by polymorphic_name. Text
 * that is not such a calibration: DEPZ_E_CALIBRATION_MALFORMED. Python:
 * Calibration.from_json. */
DEPZ_API depz_status depz_calibration_from_json(const char *json, depz_calibration **out);

/* A new calibration for eyes of width x height, the same aspect ratio as the
 * image size: fx, fy times s = width / image width, cx' = (cx + 0.5) * s - 0.5
 * (cy alike); distortion, rotation and translation unchanged; no canvas. A
 * size not > 0 or another aspect ratio: DEPZ_E_INVALID_ARGUMENT. Python:
 * Calibration.rescaled. */
DEPZ_API depz_status depz_calibration_rescaled(const depz_calibration *cal, int32_t width, int32_t height,
                                               depz_calibration **out);

