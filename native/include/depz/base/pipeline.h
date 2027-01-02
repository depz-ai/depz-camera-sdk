/* SPDX-License-Identifier: Apache-2.0 */
/* GENERATED: a copy of contracts/sdk/include/depz/base/pipeline.h written by scripts/export_contracts.py. Change the contract, not this copy. */
/* DEPZ Camera SDK - C API, the base module (libdepz): Pipeline.
 * A part of depz/depz.h, which includes the parts in order: include
 * <depz/depz.h>, not this file. */
#ifndef DEPZ_DEPZ_H
#error "include <depz/depz.h>, not its parts"
#endif /* a part of depz/depz.h */
/* ==== Pipeline ============================================================== */

/* Streams of a pipeline (bits). Enabling one enables what it needs. */
enum {
  DEPZ_STREAM_RAW = 1,
  DEPZ_STREAM_RECTIFIED = 2,
  DEPZ_STREAM_DISPARITY = 4,
  DEPZ_STREAM_DEPTH = 8,
  DEPZ_STREAM_CLOUD = 16
};

typedef int32_t depz_drop_policy;
enum {
  DEPZ_DROP_OLDEST = 0,          /* a full output queue drops its oldest frame */
  DEPZ_DROP_BLOCK = 1,           /* the pipeline waits for the consumer */
  DEPZ_DROP_SOURCE_DEFAULT = 2   /* the source's: BLOCK for an every-frame replay (a slow
                                    consumer loses no frame), OLDEST otherwise */
};

/* Region of the rectified frame the model runs on (the depth stage; set while
 * it runs: depth.h). Python: InferenceRoi. */
typedef struct {
  uint32_t struct_size;
  double x, y, w, h;             /* fractions of the rectified frame */
  int32_t frame_width;           /* width of the whole frame at the model's scale, px */
} depz_roi_t;

/* Recalibration settings. Defaults: DEPZ_RECAL_AUTO (continuous for a live
 * camera), persist on (the correction is written to the camera, with a copy
 * on the web), no term held. */
/* DEPZ_PROFILE_DEFAULT: this computer's (depz_board_info: light on a Raspberry Pi 4, else normal). */
enum { DEPZ_PROFILE_DEFAULT = 0, DEPZ_PROFILE_NORMAL = 1, DEPZ_PROFILE_LIGHT = 2 };
typedef struct {
  uint32_t struct_size;
  depz_recal_mode mode;
  depz_recal_profile profile;
  depz_switch persist;           /* default on */
  depz_switch web_copy;          /* with persist: a copy of the correction on the web; default on */
  uint32_t held_terms;           /* DEPZ_TERM_* bits auto-recalibration may not change */
} depz_recal_config_t;
static inline void depz_recal_config_init(depz_recal_config_t *c) {
  memset(c, 0, sizeof *c);
  c->struct_size = (uint32_t)sizeof *c;
  c->mode = DEPZ_RECAL_AUTO;
  c->profile = DEPZ_PROFILE_DEFAULT;
  c->persist = DEPZ_SWITCH_DEFAULT;        /* on */
  c->web_copy = DEPZ_SWITCH_DEFAULT;       /* on */
  c->held_terms = 0;
}

typedef struct {
  uint32_t struct_size;
  uint32_t streams;              /* DEPZ_STREAM_* bits; 0 (default): DEPZ_STREAM_DEPTH for a
                                    pipeline with stages, DEPZ_STREAM_RECTIFIED without */
  int32_t max_output_queue;      /* default 4 */
  int32_t pipeline_depth;        /* frames in flight; 0 (default): the SDK's rule, which
                                    also takes a live picture just before the engine is
                                    free. A number fills all places at once: older
                                    pictures, no more of them a second */
  depz_drop_policy output_drop_policy;  /* default DEPZ_DROP_SOURCE_DEFAULT */
  depz_switch photo_mode;        /* default off */
  const depz_recal_config_t *recalibration;  /* NULL: the defaults */
  const depz_roi_t *roi;         /* NULL: the whole frame; else Python InferenceRoi's rule:
                                    x, y, w, h finite, w and h > 0, inside the frame
                                    (x + w, y + h <= 1 + 1e-6), frame_width >= 32 */
  int32_t disparity_offset_px;   /* default 0 */
  depz_eye mono_eye;             /* the eye a mono model sees; default: left (a
                                    recording: the eye it recorded) */
  double no_frames_after_s;      /* a live source with no frame this long: no_frames in
                                    last_error and the source reopened once; still none
                                    this long after: given up on (a get with no limit
                                    gives DEPZ_E_NO_FRAMES); default 10; < 0: never
                                    (Python None); 0 or NaN: refused */
  /* Appended (struct_size): the canvas when no stage asks for one (a pipeline without
     stages: rectified frames); 0, 0 (default): the eye's capture size. */
  int32_t canvas_width, canvas_height;
  /* Appended (struct_size). A stage's run that has not finished this long, or 20 times
     the measured time of a run if longer, ends the worker with DEPZ_E_ENGINE_STALLED
     (details "stage", "engine", "seconds", "limit_s"; a hung GPU driver): the run is
     cancelled without the caller waiting for it, last_error has it, the pipeline is no
     longer running and a get gives it. Default 30; < 0: never (Python None); 0 or NaN:
     refused. */
  double engine_stall_after_s;
} depz_pipeline_config_t;
static inline void depz_pipeline_config_init(depz_pipeline_config_t *c) {
  memset(c, 0, sizeof *c);
  c->struct_size = (uint32_t)sizeof *c;
  c->streams = 0;                          /* depth with stages, rectified without */
  c->max_output_queue = 4;
  c->pipeline_depth = 0;
  c->output_drop_policy = DEPZ_DROP_SOURCE_DEFAULT;
  c->photo_mode = DEPZ_SWITCH_DEFAULT;     /* off */
  c->recalibration = NULL;
  c->roi = NULL;
  c->disparity_offset_px = 0;
  c->mono_eye = DEPZ_EYE_DEFAULT;
  c->no_frames_after_s = 10.0;
  c->engine_stall_after_s = 30.0;
}

typedef struct depz_pipeline depz_pipeline;

/* A stage of a pipeline (section Extensions; the depth stage: depth.h). */
typedef struct depz_stage depz_stage;

/* A pipeline on a source with its stages, run in this order on every frame
 * (the depth stage: depth.h). n_stages 0: capture only - the raw eyes and, with
 * DEPZ_STREAM_RECTIFIED (its default), the eyes rectified by the calibration in
 * force onto canvas_width x canvas_height (else the eye's capture size), the
 * valid region of the canvas (none without a calibration: a program's own
 * source that gives none, an open-only build). Takes references to
 * the source and the stages. No I/O. cfg NULL: the defaults. Two stages of one
 * name: DEPZ_E_INVALID_ARGUMENT. What Python's InferenceRoi, PipelineConfig and DepthStage
 * refuse is DEPZ_E_INVALID_ARGUMENT with their message, details {}, in their order
 * (contracts/sdk/pipeline_config_vectors.json): a roi outside depz_roi_t's rule; streams
 * bits of no stream; max_output_queue < 1; pipeline_depth < 0; output_drop_policy,
 * photo_mode or mono_eye out of its enum; no_frames_after_s 0 or NaN; a canvas side < 1
 * (0 x 0: none); disparity_offset_px < 0; engine_stall_after_s 0 or NaN. Python: Pipeline(source, stages=[...]). */
DEPZ_API depz_status depz_pipeline_create(depz_source *s, depz_stage *const *stages, size_t n_stages,
                                          const depz_pipeline_config_t *cfg, depz_pipeline **out);

/* Opens the source and prepares the stages (the depth stage warms its engine
 * up). Blocks. Once per pipeline: a second start, also after stop, is
 * DEPZ_E_INVALID_STATE. progress (NULL: the context's): DEPZ_PROGRESS_STEP_CAMERA while a camera or a
 * program's own source opens (none for a recording), then DEPZ_PROGRESS_STEP_PREPARE with
 * DEPZ_PROGRESS_DETAIL_WARMUP until the stages' first run is over (none without such a stage). A cancel
 * before the open leaves the source as it was; one during it takes effect when the open returns. */
DEPZ_API depz_status depz_pipeline_start(depz_pipeline *p, depz_progress_event_fn progress, void *user);

/* The next frame, waiting up to timeout_ms (-1: no limit). Nothing within the
 * time: DEPZ_E_TIMEOUT. A finite source at its end with every frame taken:
 * DEPZ_E_END_OF_STREAM (the pipeline keeps running: Python's get() gives None
 * with at_eof set). Not running (before start, after stop):
 * DEPZ_E_INVALID_STATE. The source failed (a camera gone): its failure's code,
 * once the frames before it are taken. A live source that delivers no frames
 * (no_frames_after_s) is reopened once by the worker; a reopen that fails ends
 * the worker with its failure. Still no frame no_frames_after_s after the
 * reopen (or the reopen not finished in that time: a camera that sends
 * nothing can block its open), the pipeline gives up on it: with no limit
 * (-1) DEPZ_E_NO_FRAMES (details "seconds", "camera_resets") instead of
 * waiting for ever, until a frame comes again; with a limit DEPZ_E_TIMEOUT as before. A camera whose
 * USB bus cannot carry it (only damaged pictures come): DEPZ_E_USB_BANDWIDTH at once, without a
 * reopen, until a frame comes again. One consumer only
 * (with depz_pipeline_wait_photo: see there). Python: get(). */
DEPZ_API depz_status depz_pipeline_get(depz_pipeline *p, int32_t timeout_ms, depz_frame **out);

/* Photo mode (depz_pipeline_config_t.photo_mode, the pipeline control
 * "photo_mode"): the stages run only on request. Every other frame goes out
 * with its images only (a preview). Asks for the stages to run on the next
 * frame. That frame is the photo: its is_snapshot is set. Outside photo mode
 * it does nothing (the stages run on every frame). A pipeline without stages
 * never takes a photo. Requests made before the photo is taken ask for one
 * photo. Leaving photo mode withdraws the request. Returns at once; before
 * start, the first frame is the photo. Python: Pipeline.request_photo(). */
DEPZ_API depz_status depz_pipeline_request_photo(depz_pipeline *p);

/* The photo depz_pipeline_request_photo asked for: the next frame with
 * is_snapshot set. The preview frames before it are taken out of the queue and
 * released. timeout_ms covers the whole wait (-1: no limit). Once it has run
 * out (also with 0), DEPZ_E_TIMEOUT comes before another frame is taken.
 * Otherwise the statuses are depz_pipeline_get's: DEPZ_E_END_OF_STREAM,
 * DEPZ_E_INVALID_STATE (not running) or the source's failure. Outside photo
 * mode no frame is a photo: use depz_pipeline_get. Python:
 * Pipeline.wait_photo(timeout), which gives None where this gives
 * DEPZ_E_TIMEOUT, DEPZ_E_END_OF_STREAM or DEPZ_E_INVALID_STATE.
 * depz_pipeline_get and depz_pipeline_wait_photo take from one queue:
 * together they are the pipeline's one consumer; called at once from two
 * threads, each frame goes to exactly one of them. */
DEPZ_API depz_status depz_pipeline_wait_photo(depz_pipeline *p, int32_t timeout_ms, depz_frame **out);

/* Closes the source and stops the SDK's threads of this pipeline. After it
 * returns no SDK thread touches the pipeline, its source or its stages: the
 * stages' runs in flight end first. A model's run on its engine's threads is
 * waited for; a run not started yet and a program's stage's run are cancelled;
 * an own model's run is cancelled and not waited for (its callbacks may need
 * the thread that calls stop; the model's own run thread cancels it when its
 * wait returns). A web copy of a correction not sent yet stays in memory
 * (depth 1) and is caught up from the camera at the next start. Frames still
 * held stay valid. The SDK's threads are joined, not left to end later; the
 * exceptions: a worker wedged in its source's grab (a
 * camera that never returns a frame) or waiting for an engine's run is given
 * up after 5 s - stop returns (a warning), the worker keeps the library loaded
 * and ends on its own (the source closed when the grab comes back, the run
 * waited for up to 60 s in all). A stop does not wait for a reopen whose open
 * hangs (depz_pipeline_reset_camera_source, also the worker's automatic one:
 * no_frames_after_s): it stops everything (the worker, a recording, the
 * recalibration) save the source's close, which the reopen does when its open
 * returns (a close under the open would race it); the last release still
 * waits for that open. From a callback on the pipeline's own worker (a
 * stage's, a source's) it asks for the stop and returns at once: the worker
 * ends after the callback, and the rest is done on another thread. A later
 * stop from another thread, and the last release, wait for that end, each at
 * most those 5 s: a worker still in its callback then is given up as above,
 * and keeps the pipeline until the callback returns. From a callback inside
 * depz_pipeline_start (progress, a stage's warmup or prepare, a source's open)
 * it returns at once too, and that start ends with DEPZ_E_ABORTED. Inside a
 * fan-out callback of its source (depz_source_add_fanout): DEPZ_E_INVALID_STATE,
 * nothing stopped. */
DEPZ_API depz_status depz_pipeline_stop(depz_pipeline *p);
/* The last reference's release stops a running pipeline (depz_pipeline_stop)
 * and waits for a reset under way (depz_pipeline_reset_camera_source past its
 * limit): when it returns, no thread of the pipeline runs (save a worker given
 * up as above). From a callback on the pipeline's own worker (a stage's, a
 * source's) or a fan-out callback of its source it returns at once, and the pipeline ends on another thread. */
DEPZ_API void depz_pipeline_release(depz_pipeline *p);

/* Closes the running pipeline's live source and opens it again in place (a
 * wedged camera: the UVC auto-exposure fault that only a replug ends). The
 * worker runs on: it gets no frames during the reopen. A reopen that fails
 * is tried once more after 0.5 s; then its failure is returned:
 * DEPZ_E_CAMERA_NOT_FOUND, DEPZ_E_CAMERA_BUSY,
 * DEPZ_E_CAMERA_PERMISSION_DENIED, DEPZ_E_USB_BANDWIDTH (the source stays
 * closed, the worker runs without frames: no_frames). Before start, after
 * stop or on a source that is not live (a replay): DEPZ_OK with reopened 0,
 * nothing touched. Blocks up to timeout_ms (-1: no
 * limit); then DEPZ_E_TIMEOUT, the reopen going on (its end is the source's
 * state: frames again, or none). A call while a reset is under way (also one
 * past its limit) starts no second close and reopen: it waits, within its
 * own timeout_ms, for that one's end and gives its result. depz_pipeline_stop
 * does not wait for a reset under way (the reset closes the source when its
 * open returns: see there; the open runs without the pipeline's lock, so the
 * pipeline's other calls answer meanwhile); the last reference's depz_pipeline_release does
 * (bounded by the open's own time: no thread of the reset outlives the
 * release). *reopened (may be NULL):
 * 1 when the source was opened again. Python: Pipeline.reset_camera_source()
 * (no limit). */
DEPZ_API depz_status depz_pipeline_reset_camera_source(depz_pipeline *p, int32_t timeout_ms, int32_t *reopened);

/* The last problem of a running pipeline (no_frames, usb_bandwidth, capture_stopped, ...):
 * out->code DEPZ_OK when none. Python: last_error. */
DEPZ_API depz_status depz_pipeline_last_error(depz_pipeline *p, depz_error_t *out);

/* What the depth a pipeline delivers is now. Python: PipelineInfo.depth_scale_kind,
 * "metric" / "relative" / "user_scaled". */
typedef int32_t depz_depth_scale_kind;
enum {
  DEPZ_DEPTH_SCALE_METRIC = 0,       /* metres: a stereo model, a metric monocular model (Metric3D
                                        with the canvas's focal length), or no depth stage */
  DEPZ_DEPTH_SCALE_RELATIVE = 1,     /* the right order, no metres: Depth Anything at its defaults,
                                        Metric3D on a canvas without a focal length */
  DEPZ_DEPTH_SCALE_USER_SCALED = 2   /* a monocular model whose depth_scale / depth_offset are not
                                        their defaults (depz_depth_stage_fit_scale, or set) */
};

/* Whether a stereo pipeline's two eyes see anything in common. UNKNOWN: no stereo depth
 * stage, too few looks yet (four, a second apart), no fresh frame, or a scene that does not let it
 * be judged - a bare wall, a pattern that repeats along the row: depth may well be right there.
 * NO_COMMON_POINTS: a lens is covered, it is dark, or everything is nearer than nearest_m; the depth
 * shown now is a guess. Python: PipelineInfo.eyes_view, the word in lower case. */
typedef int32_t depz_eyes_view;
enum {
  DEPZ_EYES_VIEW_UNKNOWN = 0,
  DEPZ_EYES_VIEW_COMMON = 1,
  DEPZ_EYES_VIEW_NO_COMMON_POINTS = 2
};

typedef struct {
  uint32_t struct_size;
  int32_t is_running;
  char model[48];                /* model slug */
  char variant[48];              /* the variant the model was built with */
  char engine[48];               /* the engine it runs on */
  int32_t input_width, input_height;  /* the depth model's input, else the canvas's; before the
                                    first canvas, the size it will have: a stage's request, the
                                    configuration's canvas size, one eye of the open source, else
                                    the active calibration's image size (Python: input_size) */
  uint32_t streams;              /* DEPZ_STREAM_* bits in force */
  int32_t has_roi;
  double roi_x, roi_y, roi_w, roi_h;  /* the region in force, when has_roi */
  int32_t roi_frame_width;
  /* The intrinsics of the images it delivers now (as depz_frame_info_t's); 0 until
   * the pipeline has placed its first frame (started) or for a source without a
   * calibration. Python: PipelineInfo.canvas_intrinsics. */
  int32_t has_canvas_intrinsics;
  double canvas_intrinsics_fx, canvas_intrinsics_fy, canvas_intrinsics_cx, canvas_intrinsics_cy;
  /* Appended (struct_size): the model's display name, as the depth stage's info names it
   * ("SGBM (360x640)", "lite-any-stereo on onnx-cpu"); "" without a model. Python:
   * PipelineInfo.model_label; depz_inference_info_t.label). Cut to fit. */
  char model_label[128];
  /* Appended (struct_size): 1 when the depth stage runs a monocular model on a source with
   * two eyes, so the stage's control mono_eye chooses the eye it sees; 0 otherwise (a stereo
   * model, or a source of one eye, where mono_eye is ignored). Python:
   * PipelineInfo.mono_eye_applies. */
  int32_t mono_eye_applies;
  /* Appended (struct_size): what its depth is now (DEPZ_DEPTH_SCALE_*). Python:
   * PipelineInfo.depth_scale_kind. */
  depz_depth_scale_kind depth_scale_kind;
  /* Appended (struct_size): the depth model's disparity ceiling, in its input's pixels
   * (depz_inference_info_t.max_disparity_px); 0: none - a model without a fixed ceiling (a
   * monocular one, a classical matcher), or no depth stage. Python:
   * PipelineInfo.max_disparity_px (None: 0). */
  double max_disparity_px;
  /* Appended (struct_size): 1 when the depth model was verified with a disparity offset
   * (depz_inference_info_t.disparity_offset_verified); 0 otherwise or without a depth
   * stage. Python: PipelineInfo.disparity_offset_verified. */
  int32_t disparity_offset_verified;
  /* Appended (struct_size): how the rectified frame is fitted into the canvas: the
   * calibration in force's control canvas_fit_mode ("fit-with-padding-middle", ...); "" for
   * a pipeline whose source has no calibration yet. Python: PipelineInfo.canvas_fit_mode. */
  char canvas_fit_mode[48];
  /* Appended (struct_size): the filters of the depth stage's chain, in its order
   * (depz_pipeline_filter_at); 0 without a depth stage. Python: len(PipelineInfo.filters). */
  int32_t filter_count;
  /* Appended (struct_size): where the rectified eye sits in the canvas: depz_canvas_layout_t's
   * fields (as depz_calibration_canvas_layout gives them for depz_pipeline_calibration), when
   * has_canvas_layout; 0 until the pipeline has placed its first frame (started), as
   * has_canvas_intrinsics. Python: PipelineInfo.canvas_layout (None: 0). */
  int32_t has_canvas_layout;
  double canvas_layout_scale;
  int32_t canvas_layout_valid_w, canvas_layout_valid_h;
  int32_t canvas_layout_pad_x, canvas_layout_pad_y;
  int32_t canvas_layout_eye_w, canvas_layout_eye_h;
  int32_t canvas_layout_frame_x, canvas_layout_frame_y, canvas_layout_frame_w, canvas_layout_frame_h;
  int32_t canvas_layout_right_shift_px;
  depz_eye canvas_layout_eye;
  int32_t canvas_layout_canvas_width, canvas_layout_canvas_height;
  int32_t canvas_layout_is_view;
  int32_t canvas_layout_is_border_replicate;
  /* Appended (struct_size): whether the two eyes see anything in common (DEPZ_EYES_VIEW_*),
   * from a look once a second at the pictures a stereo depth model gets: what to tell the
   * user when a lens is covered, it is dark or things are nearer than nearest_m. The depth
   * itself does not change with it. Python: PipelineInfo.eyes_view. */
  depz_eyes_view eyes_view;
  /* Appended (struct_size): nothing nearer than this has a depth, metres: the model's
   * disparity ceiling (max_disparity_px, moved by the disparity offset) at this camera's
   * focal length and baseline; 0: not known (no ceiling, a wide-angle window, not started).
   * Python: PipelineInfo.nearest_m (None: 0). */
  double nearest_m;
} depz_pipeline_info_t;
DEPZ_API depz_status depz_pipeline_info(depz_pipeline *p, depz_pipeline_info_t *out);

/* One filter of a pipeline's depth stage's chain. Python: FilterInfo; its controls are
 * the scope DEPZ_SCOPE_FILTER with the slug. */
typedef struct {
  uint32_t struct_size;
  char slug[48];                 /* its id: "reliability", "speckle", ... */
  char label[128];               /* a short English name (data; the slug when it has none) */
  char operates_on[16];          /* "disparity" (before depth), "depth" (after) or "point_cloud" */
} depz_pipeline_filter_t;
/* Filter i of the chain (depz_pipeline_info_t.filter_count), as of the call. i out of
 * range (also without a depth stage): DEPZ_E_INVALID_ARGUMENT. Python: PipelineInfo.filters[i]. */
DEPZ_API depz_status depz_pipeline_filter_at(depz_pipeline *p, int32_t i, depz_pipeline_filter_t *out);
DEPZ_API depz_status depz_pipeline_source_info(depz_pipeline *p, depz_source_info_t *out);

/* Python: PipelineMetrics. */
typedef struct {
  uint32_t struct_size;
  double camera_fps, inference_fps;
  int64_t camera_drops, output_drops;
  double camera_drops_per_s, output_drops_per_s;
  int64_t decode_p50_us, rectify_p50_us, inference_p50_us, inference_p95_us;
  int64_t postprocess_p50_us, worker_loop_p50_us, worker_loop_p95_us;
  int64_t inference_in_flight;   /* engine runs under way (0 without stages) */
} depz_pipeline_metrics_t;
DEPZ_API depz_status depz_pipeline_metrics(depz_pipeline *p, depz_pipeline_metrics_t *out);

/* Streams on or off while it runs. Off is refused while a stream on depends
 * on it (DEPZ_E_INVALID_ARGUMENT) unless cascade is nonzero. */
DEPZ_API depz_status depz_pipeline_set_streams(depz_pipeline *p, uint32_t streams, int32_t cascade);

/* The calibration in force now (with its correction): a snapshot. From the
 * pipeline's creation on, started or not (before the first frame: the
 * source's base calibration; once a frame was placed, with the canvas on it:
 * depz_calibration_canvas_layout gives where the eye sits). DEPZ_E_UNAVAILABLE:
 * the source has none (a program's own source without one) or the build has no closed
 * part. Python: Pipeline.active_calibration. */
DEPZ_API depz_status depz_pipeline_calibration(depz_pipeline *p, depz_calibration **out);

/* Rectifies with cal from now on (the source's own calibration is left as it
 * is). It is the calibration recalibration corrects from then on, starting
 * from no correction, and a camera's stored correction no longer applies to
 * it (nothing is written to the camera or the web). A recording notes the
 * change with its next frame. The pipeline's calibration controls take cal's
 * values. The pipeline keeps its own reference: the caller may release cal at
 * once. A running pipeline applies it between two frames; one not running
 * (not started yet, or stopped) at once, and returns DEPZ_OK. Refused, with
 * nothing changed: DEPZ_E_INVALID_ARGUMENT for a NULL p or cal and for a mono
 * calibration on a stereo source ("a stereo source needs a stereo
 * calibration"); a stereo calibration of another size is taken and scaled to
 * the source. On a running pipeline, as every command between frames:
 * DEPZ_E_TIMEOUT when the worker did not take it in time (withdrawn, never
 * applied later), DEPZ_E_INVALID_STATE when the pipeline stopped before it
 * was applied. Python: Pipeline.set_calibration. */
DEPZ_API depz_status depz_pipeline_set_calibration(depz_pipeline *p, const depz_calibration *cal);

/* Corrects the source's calibration by a correction: the right eye's turns and
 * its move up or down as an angle of the baseline, radians (depz_recal_status_t's
 * correction_* terms). Absolute against the source's calibration, so applying
 * it twice changes nothing. Extrinsics only. Like depz_pipeline_set_calibration,
 * the result is what recalibration corrects from then on, and a pipeline not
 * running takes it at once. Refused, with nothing changed:
 * DEPZ_E_INVALID_ARGUMENT for a NULL p and for a term that is not a finite
 * number ("the correction's terms must be finite numbers");
 * DEPZ_E_UNAVAILABLE without a stereo calibration of the source ("a correction
 * needs a stereo calibration"); on a running pipeline DEPZ_E_TIMEOUT /
 * DEPZ_E_INVALID_STATE as depz_pipeline_set_calibration. Python:
 * Pipeline.apply_correction(Correction). */
DEPZ_API depz_status depz_pipeline_apply_correction(depz_pipeline *p, double pitch, double roll, double yaw,
                                                    double ty);

