/* SPDX-License-Identifier: Apache-2.0 */
/* GENERATED: a copy of contracts/sdk/include/depz/depth.h written by scripts/export_contracts.py. Change the contract, not this copy. */
/* DEPZ Camera SDK - C API, the depth module (libdepz_depth).
 *
 * The depth stage: a model of inference.h run on every frame of a pipeline
 * (Python: DepthStage), its region of interest, and depth from disparity.
 * Contract rules: contracts/sdk/c_api.md.
 */
#ifndef DEPZ_DEPTH_H
#define DEPZ_DEPTH_H

#include <depz/inference.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef DEPZ_DEPTH_API
#ifdef DEPZ_BUILDING_DEPTH
#define DEPZ_DEPTH_API DEPZ_EXPORT_SYMBOL
#else
#define DEPZ_DEPTH_API DEPZ_IMPORT_SYMBOL
#endif
#endif

/* The depth stage, named "depth": runs inf on the canvas pair of every frame
 * and adds DEPZ_IMAGE_DISPARITY (DEPZ_IMAGE_DEPTH for a model that gives
 * depth), and depth and the point cloud where the calibration gives them. Its
 * region, disparity offset and the eye of a mono model are those of the
 * pipeline's config. Takes a reference to inf. A stereo model on a one-eye
 * source: DEPZ_E_MODEL_NEEDS_STEREO at depz_pipeline_start. Python:
 * DepthStage(model). */
DEPZ_DEPTH_API depz_status depz_depth_stage_create(depz_inference *inf, depz_stage **out);

/* A point of known distance for the depth-scale fit: x, y pixel coordinates of the last
 * result's depth map (DEPZ_IMAGE_DEPTH: the canvas's valid region; a point is in the pixel
 * floor(x + 0.5), floor(y + 0.5)) and the true distance there along the model's depth,
 * metres (> 0). Python: one (x, y, distance_m) of DepthStage.fit_depth_scale's points.
 * An input struct in an array: the caller sets every element's struct_size to the sizeof
 * of its own struct (the array's stride); elements of different struct_size, one too
 * small for distance_m or above 4096: DEPZ_E_UNSUPPORTED_VERSION. */
typedef struct {
  uint32_t struct_size;
  double x, y, distance_m;
} depz_scale_point_t;

/* The controls of a monocular model's depth scale (the inference's depth_scale and
 * depth_offset: DEPZ_SCOPE_INFERENCE) as a fit or a reset set them. */
typedef struct {
  uint32_t struct_size;
  double depth_scale, depth_offset;
} depz_depth_scale_t;

/* Makes a monocular model's depth metres from n known distances, on the depth map of the
 * stage's last result (Python: DepthStage.fit_depth_scale): a relative model
 * (DEPZ_DEPTH_OUTPUT_RELATIVE_INVERSE) gets depth_scale and depth_offset by least squares in
 * inverse depth (2 points or more at different depths), a metric one a trim of depth_scale
 * (1 point or more; the offset back to 0). Set as the model's controls, under its lock:
 * between two of its runs (the frames in flight keep the values they were submitted with).
 * Not recorded: a replay starts at the defaults. A pipeline running the stage reports
 * depz_pipeline_info_t.depth_scale_kind DEPZ_DEPTH_SCALE_USER_SCALED. *out (may be NULL;
 * struct_size set by the caller): the values set. Refused, nothing changed:
 * DEPZ_E_INVALID_ARGUMENT with details.reason (contracts/errors.json) stereo_model (a stereo
 * model: its depth is metres from the calibration), too_few_points, invalid_point (a
 * coordinate not finite, a distance not > 0), point_outside, no_depth_at_point (the last
 * three with details.point: the point's index), fit_out_of_range (details depth_scale,
 * depth_offset); DEPZ_E_INVALID_STATE before the stage's first result; DEPZ_E_UNAVAILABLE
 * for a model without the two controls (an own model that declares none, or whose two are not
 * numbers with a default); DEPZ_E_INTERNAL when the model
 * refuses a value (both put back; details.controls: the ones refused). stage not a depth stage, pts NULL with
 * n > 0: DEPZ_E_INVALID_ARGUMENT. */
DEPZ_DEPTH_API depz_status depz_depth_stage_fit_scale(depz_stage *stage, const depz_scale_point_t *pts, size_t n,
                                                      depz_depth_scale_t *out);
/* The model's depth_scale / depth_offset back to their defaults (depth_scale_kind back to
 * metric / relative); *out (may be NULL) the values set. A stereo model:
 * DEPZ_E_INVALID_ARGUMENT (details.reason stereo_model); a model without the two controls
 * (an own model): DEPZ_E_UNAVAILABLE; a value the model refuses: DEPZ_E_INTERNAL (both put
 * back). Python: DepthStage.reset_depth_scale. */
DEPZ_DEPTH_API depz_status depz_depth_stage_reset_scale(depz_stage *stage, depz_depth_scale_t *out);

/* The region of the depth stage while the pipeline runs (the config's roi;
 * clear_roi: the whole frame again). Python: DepthStage.set_region. A
 * running pipeline applies it on its worker between frames: the canvas and
 * its rectification maps are built again for it (not the model) and the
 * stages prepared again; every later frame's info (has_roi, roi_*) gives the
 * part of the frame its maps cover. A region that is not one of the frame
 * (depz_roi_t's rule, Python InferenceRoi's, with its messages:
 * contracts/sdk/pipeline_config_vectors.json) or whose pixels (w * frame_width
 * wide, h * the frame's height at that density high) do not fit the model
 * input: DEPZ_E_INVALID_ARGUMENT, and the region in force stays. A pipeline that does not run keeps the region for
 * depz_pipeline_start, which checks it. roi NULL: DEPZ_E_INVALID_ARGUMENT. */
DEPZ_DEPTH_API depz_status depz_pipeline_set_roi(depz_pipeline *p, const depz_roi_t *roi);
DEPZ_DEPTH_API depz_status depz_pipeline_clear_roi(depz_pipeline *p);

/* ==== The region plan ===================================================== */

/* What a region plan made of the rectangle (Python: RegionStatus). FROZEN ids,
 * written between the markers from contracts/region/region_status.json. Every
 * status but DEPZ_REGION_SUPPORTED means the whole frame. 1 is retired
 * (refused_wide_angle, last produced by 0.3.4: a wide-angle calibration's
 * region is a part of its view window since 0.4.0) and never reused. */
typedef int32_t depz_region_status;
enum depz_region_status_code {
  /* BEGIN region_status.json */
  DEPZ_REGION_SUPPORTED = 0,
  DEPZ_REGION_NO_SMALLER_SIZE = 2,
  DEPZ_REGION_NO_INPUT_SIZE = 3
  /* END region_status.json */
};

/* What depz_plan_region plans (Python: plan_region's arguments). Start from
 * depz_region_query_init; a field beyond struct_size keeps its default. */
typedef struct {
  uint32_t struct_size;
  const char *model;               /* models.json slug */
  const char *variant;
  const char *engine;              /* NULL: the engine depz_inference_create would take */
  int32_t eye_width, eye_height;   /* one eye, px: only its aspect ratio matters */
  int32_t has_rect;                /* 0 (default): the whole frame */
  double x, y, w, h;               /* the rectangle, fractions of the rectified frame */
  int32_t full_width, full_height; /* the whole frame's model input (the region's density);
                                      0, 0 (default): the whole frame's own. Every calibration
                                      shows a region (a wide-angle one: a part of its view
                                      window); the lens_model that followed until 0.3.4 is gone */
} depz_region_query_t;
static inline void depz_region_query_init(depz_region_query_t *q) {
  memset(q, 0, sizeof *q);
  q->struct_size = (uint32_t)sizeof *q;
}

/* The plan (Python: RegionPlan). Build the model at the input (depz_inference_create
 * in_w, in_h; has_input 0: the variant's own size) and, when has_region, pass the region
 * (a depz_roi_t of region_x/y/w/h, region_frame_width) as depz_pipeline_config_t.roi. */
typedef struct {
  uint32_t struct_size;
  depz_region_status status;
  int32_t has_region;              /* 0: the whole frame */
  double region_x, region_y, region_w, region_h;  /* depz_roi_t's fields, when has_region */
  int32_t region_frame_width;
  int32_t has_input;               /* 0: the variant's own size */
  int32_t input_width, input_height;
} depz_region_plan_t;

/* The model input and the region that run model on a rectangle of the frame,
 * or on the whole frame (has_rect 0: a portrait eye's portrait input). Pure: no
 * download, no pipeline. An unknown model or variant: DEPZ_E_NOT_FOUND; a bad
 * eye size, rectangle or full size: DEPZ_E_INVALID_ARGUMENT. A refusal is a
 * status, never an error. Python: plan_region. */
DEPZ_DEPTH_API depz_status depz_plan_region(depz_context *ctx, const depz_region_query_t *q,
                                            depz_region_plan_t *out);

/* Depth (metres, 0 where none) from a disparity image of this pipeline's
 * canvas, as the pipeline computes it. out: F32, the size of disparity,
 * caller-owned; out_stride_bytes its row stride. A mono pipeline:
 * DEPZ_E_UNAVAILABLE. */
DEPZ_DEPTH_API depz_status depz_pipeline_disparity_to_depth(depz_pipeline *p, const depz_image_t *disparity,
                                                            float *out, int32_t out_stride_bytes);

/* ==== The standard filters ================================================ */

/* One of the standard filters, by slug (the chain a depth stage runs; its
 * filters' controls: DEPZ_SCOPE_FILTER, Python "filter:<slug>"). It works on the map of
 * its domain, in place; a dropped value becomes 0 (a point: 0, 0, 0). Not
 * thread-safe: one thread at a time per filter. */
typedef struct depz_filter depz_filter;

typedef int32_t depz_filter_domain;
enum {
  DEPZ_FILTER_DISPARITY = 0,   /* h x w float32 disparities (px), before depth */
  DEPZ_FILTER_DEPTH = 1,       /* h x w float32 depths (m) */
  DEPZ_FILTER_POINT_CLOUD = 2  /* h x w x 3 float32 points (m), organized */
};

/* The filter of this slug, its controls at their defaults (enabled false):
 * "reliability", "speckle", "zclip", "edge", "temporal_ema", "bbox",
 * "stat_outlier"; another slug: DEPZ_E_NOT_FOUND {"filter": slug}. A
 * standalone filter has its own controls: depz_filter_controls_count / _at, depz_filter_control_get /
 * _set_number below. The filters of a pipeline's depth stage are other
 * objects: their controls are DEPZ_SCOPE_FILTER with the filter's slug
 * (depz_control_*, depz.h), coerced the same way. */
DEPZ_DEPTH_API depz_status depz_filter_create(depz_context *ctx, const char *slug, depz_filter **out);
DEPZ_DEPTH_API void depz_filter_release(depz_filter *f);

/* The slugs of the standard chain in its order, a JSON array (buffer rule of
 * depz_last_error_details). */
DEPZ_DEPTH_API depz_status depz_filter_slugs(char *buf, size_t cap, size_t *needed);

/* {"slug", "label", "operates_on" ("disparity", "depth", "point_cloud"),
 * "controls": [{"name", "type", "label", "unit", "min", "max", "step",
 * "default", "value"}]} (buffer rule of depz_last_error_details). */
DEPZ_DEPTH_API depz_status depz_filter_info(const depz_filter *f, char *buf, size_t cap, size_t *needed);
DEPZ_DEPTH_API depz_status depz_filter_domain_of(const depz_filter *f, depz_filter_domain *out);

/* What the maps are (Python: FilterContext): the columns of scene the model
 * saw left of the map's first column, and the range of disparities it can
 * give (ceiling NaN: none). NULL: FilterContext() - no room, floor 0, no
 * ceiling; a field beyond struct_size: its value there. */
typedef struct {
  uint32_t struct_size;
  int32_t left_room_px;
  double disparity_floor_px;
  double disparity_ceiling_px;
} depz_filter_context_t;
DEPZ_DEPTH_API depz_status depz_filter_set_context(depz_filter *f, const depz_filter_context_t *context);

/* Runs the filter on data in place: height rows of width values (the point
 * cloud: width points of 3 floats), stride_bytes apart. A disabled filter
 * leaves data as it is. */
DEPZ_DEPTH_API depz_status depz_filter_apply(depz_filter *f, float *data, int32_t width, int32_t height,
                                             int64_t stride_bytes);

/* Forgets what the filter keeps between frames (a new scene, a new size). */
DEPZ_DEPTH_API depz_status depz_filter_reset(depz_filter *f);

/* A standalone filter's controls (Python: Filter.controls, control_get,
 * control_set): the same rows and the same coercion as DEPZ_SCOPE_FILTER of a
 * depth stage (one code path: clamped, snapped, an int rounded, then the
 * filter's own rules, such as zclip's max kept above min). out: the struct of
 * depz_controls_at (struct_size set by the caller), its value the one in
 * force. An index outside [0, count): DEPZ_E_INVALID_ARGUMENT. An unknown name:
 * DEPZ_E_NOT_FOUND {"control": name, ...}. A bool is set as a
 * number (nonzero: true); there are no text controls. A value the coercion
 * refuses (NaN to an int): DEPZ_E_INVALID_ARGUMENT, the value in force kept.
 * depz_filter_control_get gives the value stored after a set. */
DEPZ_DEPTH_API depz_status depz_filter_controls_count(const depz_filter *f, int32_t *count);
DEPZ_DEPTH_API depz_status depz_filter_controls_at(const depz_filter *f, int32_t i, depz_control_t *out);
DEPZ_DEPTH_API depz_status depz_filter_control_get(const depz_filter *f, const char *name, depz_control_t *out);
DEPZ_DEPTH_API depz_status depz_filter_control_set_number(depz_filter *f, const char *name, double value);

/* Resets one filter of the pipeline's depth stage (the reference: a stage filter's
 * reset()): asked here, done by the pipeline's worker between two frames, so
 * the next frame after the call sees a reset filter. Returns once asked (no
 * wait). An unknown slug or a pipeline without a depth stage: DEPZ_E_NOT_FOUND
 * {"filter": slug}. */
DEPZ_DEPTH_API depz_status depz_pipeline_filter_reset(depz_pipeline *p, const char *slug);

#ifdef __cplusplus
}
#endif

#endif /* DEPZ_DEPTH_H */
