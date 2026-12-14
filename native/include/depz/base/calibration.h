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

/* A camera's stored correction, without a pipeline (Python: stored_correction(serial)):
 * the correction (four angles, radians: terms = pitch, roll, yaw, ty, the order of
 * depz_pipeline_apply_correction) that a pipeline started on the camera puts in force
 * before its first measurement; *stored 1 with terms set, or 0 with terms all 0 when
 * there is none. Read as a pipeline reads it: the camera's storage controls through a
 * control handle of its own (no stream), the web copy only when they hold no valid
 * correction for this base calibration. None ("no correction"): controls never written
 * (the state after a flash), a stored zero correction (what depz_camera_clear_correction
 * and depz_recal_reset store), controls that hold no valid correction for this base
 * (unreadable, a check that fails, another calibration's, an unknown layout) and no web
 * copy of one either, a correction too large to be real (a pipeline does not restore it);
 * also a camera that has none: a mono camera, a lens model without recalibration, a
 * camera read through usbfs (depz_camera_from_usb_fd), no calibration,
 * depz_config_t.correction_store off. Only reads. DEPZ_E_CAMERA_NOT_FOUND when the
 * control handle finds the camera gone; any other failure of the read is no correction
 * (as for the pipeline). DEPZ_E_INVALID_ARGUMENT for a NULL argument. */
DEPZ_API depz_status depz_camera_stored_correction(const depz_camera *c, int32_t *stored, double terms[4]);

/* The camera's calibration with its stored correction in force, without a pipeline
 * (Python: camera_calibration(serial, corrected=True), the default): the calibration a
 * pipeline started on the camera rectifies with before its first measurement - the base
 * calibration with depz_camera_stored_correction's correction applied as the pipeline
 * applies it. No stored correction is no error: the base calibration (as
 * depz_camera_calibration). Only reads. Errors: depz_camera_stored_correction's,
 * depz_camera_calibration's. */
DEPZ_API depz_status depz_camera_corrected_calibration(const depz_camera *c, depz_calibration **out);

/* Erases the camera's stored correction, without a pipeline (Python:
 * clear_correction(serial)): stores "no correction" exactly as depz_recal_reset stores
 * it - the zero correction written into the camera's storage controls during a short
 * stream of its own (the camera saves them when a stream closes) and its web copy
 * (waited for a few seconds; a web failure does not fail the call, the next pipeline
 * start makes it up). Afterwards depz_camera_stored_correction gives none and
 * depz_camera_corrected_calibration the base calibration. A camera that holds none is
 * cleared all the same. Errors: what opening the camera's source gives
 * (DEPZ_E_CAMERA_NOT_FOUND, DEPZ_E_CAMERA_BUSY while another program streams it, ...);
 * DEPZ_E_CAMERA_BUSY when another program holds its write lock; DEPZ_E_UNAVAILABLE where
 * nothing can be stored (details {"reason": "mono" | "lens_model" | "no_store" (a camera
 * read through usbfs, depz_config_t.correction_store off) | "no_place", "serial"});
 * DEPZ_E_IO_ERROR when the camera did not take the write (reason "camera_refused",
 * "camera_write_failed"); DEPZ_E_INVALID_ARGUMENT for a NULL c. */
DEPZ_API depz_status depz_camera_clear_correction(depz_camera *c);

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

