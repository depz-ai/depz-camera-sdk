/* SPDX-License-Identifier: Apache-2.0 */
/* The image work libdepz does for the other module libraries (internal, never installed).
 *
 * OpenCV is linked into libdepz alone (porting.md, question 8): libdepz_inference reaches
 * the pieces it needs - cv::resize, the left-right check, the classical matchers - through
 * this one table instead of a second static OpenCV. Nothing here is reimplemented: the
 * table's functions call OpenCV and the open classical / disparity-rule code.
 *
 * depz_internal_* is NOT part of the public ABI and may change in any release: only the
 * SDK's own libraries of the same build call it. A caller passes the ABI version it was
 * built with; another version gets NULL (the caller fails with DEPZ_E_INTERNAL). The table
 * starts with struct_size; entries are only appended. A function fails as a public one
 * does: a status, and the thread's last error (libdepz's) set. */
#ifndef DEPZ_INTERNAL_IMAGE_OPS_H
#define DEPZ_INTERNAL_IMAGE_OPS_H

#include <depz/depz.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef DEPZ_INTERNAL_API
#ifdef DEPZ_BUILDING_DEPZ
#define DEPZ_INTERNAL_API DEPZ_EXPORT_SYMBOL
#else
#define DEPZ_INTERNAL_API DEPZ_IMPORT_SYMBOL
#endif
#endif

#define DEPZ_INTERNAL_IMAGE_OPS_ABI 1

typedef struct depz_internal_classical depz_internal_classical; /* a classical matcher */
typedef struct depz_internal_lr_check depz_internal_lr_check;   /* the left-right check's work maps */

typedef struct {
  uint32_t struct_size;
  /* cv::resize(src, dst, (dst_w, dst_h), INTER_LINEAR) of an 8-bit 3-channel picture; the
   * strides in bytes. */
  depz_status (*resize_linear_u8c3)(const uint8_t *src, int32_t w, int32_t h, int64_t stride, uint8_t *dst,
                                    int32_t dst_w, int32_t dst_h, int64_t dst_stride);
  /* The left-right check (depth/disparity_rules.hpp LeftRightCheck::run): left and
   * mirrored are w x h floats (row stride w); the valid region of the result into out. */
  depz_status (*lr_check_create)(depz_internal_lr_check **out);
  depz_status (*lr_check_run)(depz_internal_lr_check *lr, const float *left, const float *mirrored, int32_t w,
                              int32_t h, double tolerance_px, int32_t pad_x, int32_t pad_y, int32_t valid_w,
                              int32_t valid_h, float *out, int64_t out_stride_bytes);
  void (*lr_check_release)(depz_internal_lr_check *lr);
  /* The classical matchers (inference/classical_stereo.hpp Matcher): slug "sgbm" or
   * "stereo-bm" on a canvas_w x canvas_h canvas; unknown slug: DEPZ_E_NOT_FOUND. */
  depz_status (*classical_create)(const char *slug, int32_t canvas_w, int32_t canvas_h,
                                  depz_internal_classical **out);
  /* submit + postprocess on the whole canvas: BGR8 pictures (stride bytes), out canvas_h
   * rows of canvas_w floats. */
  depz_status (*classical_compute)(depz_internal_classical *m, const uint8_t *left, int64_t left_stride,
                                   const uint8_t *right, int64_t right_stride, float *out,
                                   int64_t out_stride_bytes);
  /* control_set (the value stored into *applied) and the value in force. */
  depz_status (*classical_control_set)(depz_internal_classical *m, const char *name, double value,
                                       double *applied);
  depz_status (*classical_control_get)(const depz_internal_classical *m, const char *name, double *value);
  void (*classical_release)(depz_internal_classical *m);
  /* cv::filterSpeckles(img, new_val, max_speckle_size, max_diff) in place on a w x h map of
   * int16 (stride in bytes): the speckle filter of libdepz_depth (filters/). */
  depz_status (*filter_speckles_s16)(int16_t *img, int32_t w, int32_t h, int64_t stride, int16_t new_val,
                                     int32_t max_speckle_size, int32_t max_diff);
  /* Appended (struct_size): the canvas of a frame inside the stages (libdepz_depth's depth
   * stage). Disparity (canvas px; the valid region, w x h) to depth in metres with the
   * calibration the frame was rectified with (geometry::Calibration::disparity_to_depth);
   * a frame without a calibration or a mono one: DEPZ_E_UNAVAILABLE. */
  depz_status (*canvas_depth)(const depz_frame *f, const float *disparity, int32_t w, int32_t h, float *depth);
  /* Depth (w x h) to points (w x h x 3) in the rectified frame of the canvas eye. */
  depz_status (*canvas_point_cloud)(const depz_frame *f, const float *depth, int32_t w, int32_t h, float *points);
  /* The DEPZ_STREAM_* bits the frame wants (the pipeline's streams when it was grabbed). */
  uint32_t (*frame_wanted)(const depz_frame *f);
  /* depth/disparity_rules.hpp add_disparity_offset: a layout's right_shift_px added back
   * where d > 0.1, else 0 (in place, w x h floats, the stride in bytes). */
  depz_status (*add_disparity_offset)(float *disparity, int32_t w, int32_t h, int64_t stride_bytes,
                                      int32_t right_shift_px);
  /* Appended: the pipeline's region while it may run (base/canvas.hpp set_region): roi, or
   * NULL for the whole frame; a running pipeline's canvas is built again between frames.
   * A region the canvas refuses: its status (invalid_argument), the region in force kept.
   * libdepz_depth's depz_pipeline_set_roi / depz_pipeline_clear_roi. */
  depz_status (*pipeline_set_region)(depz_pipeline *p, const depz_roi_t *roi);
  /* Appended: disparity (canvas px, w x h, contiguous) to depth in metres with the
   * calibration the pipeline's canvas was last built with (the reference's
   * active_calibration.disparity_to_depth); no canvas yet or a mono calibration:
   * DEPZ_E_UNAVAILABLE. libdepz_depth's depz_pipeline_disparity_to_depth. */
  depz_status (*pipeline_disparity_to_depth)(depz_pipeline *p, const float *disparity, int32_t w, int32_t h,
                                             float *depth);
  /* Appended: a depth-stage control that shapes the canvas (the disparity offset, the eye of
   * a mono model) was put into the configuration, under the pipeline's ctlmu: a canvas
   * already built is planned again on a copy (the reference's _change_stage). DEPZ_OK when
   * it is taken or nothing is built yet; the canvas's refusal otherwise (its status and
   * message: the caller puts the old value back). The canvas in force is not touched. */
  depz_status (*pipeline_check_canvas)(depz_pipeline *p);
  /* Appended: asks the stage that has the filter of this slug (its scopes' reset_filter)
   * to reset it before its next frame; returns at once. None: DEPZ_E_NOT_FOUND
   * {"filter": slug}. libdepz_depth's depz_pipeline_filter_reset. */
  depz_status (*pipeline_filter_reset)(depz_pipeline *p, const char *slug);
  /* Appended (struct_size): the threads of libdepz's OpenCV, 1 or more: one number for the process,
     the last one given counts (a classical matcher's engine option num_threads). */
  depz_status (*opencv_threads_set)(int32_t threads);
  /* Appended: the pixels of the frame's depth picture (w x h) that were made from rows the
   * camera only fills up (sources/picture_mark.hpp): they have no depth. disparity: the true
   * one (the offset added back), NULL for a monocular model. *any 0: there are none, hidden
   * is not written; else hidden (w x h bytes) is 1 at each. */
  depz_status (*hidden_pixels)(const depz_frame *f, const float *disparity, int32_t right_shift_px,
                               int32_t in_right_eye, int32_t w, int32_t h, uint8_t *hidden, int32_t *any);
} depz_internal_image_ops_t;

/* The table, or NULL when abi_version is not DEPZ_INTERNAL_IMAGE_OPS_ABI. */
DEPZ_INTERNAL_API const depz_internal_image_ops_t *depz_internal_image_ops(uint32_t abi_version);

#ifdef __cplusplus
}
#endif

#endif /* DEPZ_INTERNAL_IMAGE_OPS_H */
