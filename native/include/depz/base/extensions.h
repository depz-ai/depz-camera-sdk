/* SPDX-License-Identifier: Apache-2.0 */
/* GENERATED: a copy of contracts/sdk/include/depz/base/extensions.h written by scripts/export_contracts.py. Change the contract, not this copy. */
/* DEPZ Camera SDK - C API, the base module (libdepz): Extensions.
 * A part of depz/depz.h, which includes the parts in order: include
 * <depz/depz.h>, not this file. */
#ifndef DEPZ_DEPZ_H
#error "include <depz/depz.h>, not its parts"
#endif /* a part of depz/depz.h */
/* ==== Extensions ============================================================ */

/* A program extends the SDK with its own frame source and its own pipeline
 * stage here, its own engine and model in inference.h (c_api.md section 12).
 * Each is a vtable: a struct of callbacks with struct_size first, the
 * program's user pointer and a release callback. The library copies the
 * vtable (the fields struct_size covers; a field beyond it is NULL) and calls
 * release(user) once, when the last reference to the object goes (a create
 * that fails does not call it: user stays the program's). A callback
 * returns DEPZ_OK or a status; depz_error_set gives that failure its message
 * and details. Callbacks of a running pipeline come from the pipeline's
 * thread (section 5): one at a time per object, never two at once. */

/* For an extension's callback: the failure it is about to return, with a
 * short English message and its details (a JSON object; NULL: none). The call
 * that ran the callback fails with this code, and depz_last_error gives the
 * message and details. Python: raise DepzError(code, message, details) - as
 * there, no message (NULL or "") is the code's meaning of errors.json; details
 * that are not a JSON object are kept as their text under "details".
 * DEPZ_OK clears the thread's last error. */
DEPZ_API void depz_error_set(depz_status code, const char *message, const char *details_json);

/* Puts an image into a frame that is still being made: inside a stage's
 * process (or submit, or complete) callback, for the frame it got. A frame already handed out is
 * refused (DEPZ_E_INVALID_STATE): the library never changes a frame a program
 * holds. The pixels are copied; img->data stays the caller's. An image of this
 * kind already in the frame is replaced; the pixels depz_frame_image gave for
 * the one replaced stay valid while the frame lives. */
DEPZ_API depz_status depz_frame_put_image(depz_frame *f, depz_image_kind kind, const depz_image_t *img);

/* -- An own frame source. Python: FrameSource (open, grab, close). -------- */

typedef struct {
  uint32_t struct_size;
  void *user;
  /* Opens the source and describes it: *info has its struct_size set and is
   * otherwise zero. Required. */
  depz_status (*open)(void *user, depz_source_info_t *info);
  /* One frame: the picture (BGR8; both eyes side by side for a stereo source)
   * and its time (pts_us, source-local). image->data stays the source's: the
   * library copies it before the next call. Waits up to timeout_ms (-1: no
   * limit); nothing within the time: DEPZ_E_TIMEOUT; the end of a finite
   * source: DEPZ_E_END_OF_STREAM. Required. */
  depz_status (*grab)(void *user, int32_t timeout_ms, depz_image_t *image, int64_t *pts_us);
  /* Closes it; it may be opened again. NULL: nothing to do. */
  depz_status (*close)(void *user);
  /* The last reference went: free user. NULL: nothing to free. */
  void (*release)(void *user);
  /* Appended (struct_size): a source that gives a camera's own bytes as well
   * as the pictures (Python: a FrameSource's RawFrame.payload), so that a
   * pipeline on it can record it; their format is the info's fourcc. The bytes
   * of the frame the last grab gave, as the camera sent them: called only while
   * a recording runs on the source, on the grab's thread, right after a grab
   * that gave DEPZ_OK. *data / *size stay valid until the next grab or close;
   * the library copies them before either. A recording stores them verbatim,
   * a replay decodes them by the fourcc. A non-OK status, or data NULL / size
   * 0: that frame is not recorded; the recording stops with that status (its
   * result's error) and depz_pipeline_last_error tells it; the picture goes
   * on. NULL: the source gives pictures only, and depz_recording_start refuses
   * (DEPZ_E_UNAVAILABLE); so it does for a fourcc "" or other than MJPG / YUYV
   * (details {"fourcc": ...}). */
  depz_status (*payload)(void *user, const void **data, size_t *size);
  /* The anchors of pts_us = 0: called once per recording, after its first
   * frame's grab, on the grab's thread. The recording needs the monotonic one
   * (the file's T0_HOST_NS tag): NULL here, depz_recording_start refuses
   * (DEPZ_E_UNAVAILABLE, details {"missing": "t0"}); has_t0_monotonic 0 at the
   * first frame, the recording fails (DEPZ_E_UNAVAILABLE, details
   * {"missing": "t0_monotonic_ns"}; its result's error and
   * depz_pipeline_last_error); a non-OK status, the recording fails with that
   * status. Without the UTC one, T0_UTC_NS is the wall clock when the library
   * writes the first frame (later than its capture by the queues). */
  depz_status (*t0)(void *user, depz_source_anchors_t *out);
  /* The source's calibration in force (Python: FrameSource.active_calibration):
   * called when a pipeline is made on the source (depz_pipeline_create, the
   * caller's thread, the source maybe not open yet: the reference's Pipeline
   * reads active_calibration at its making, pipeline.py:303; not while
   * another pipeline runs on it), after every open that succeeded (reopens
   * included, the opening thread) and after every grab that gave a frame
   * (the pipeline's worker), as the reference's pipeline reads it per frame
   * (pipeline.py _sync_calibration_to_source).
   * Never at the same time as the source's grab or close (the same thread,
   * after the grab returned): a source needs no lock for it. A failure at
   * the pipeline's making fails depz_pipeline_create with that status.
   * DEPZ_OK with *out set: another calibration, in force from this frame on:
   * a new calibration the source made for this call (depz_calibration_from_json,
   * ...); the library owns it from then on and releases it; the source neither
   * uses nor releases it after the call. Give one only when it changed: each
   * one given is adopted anew (the geometry rebuilt). DEPZ_OK with *out NULL
   * or DEPZ_E_NOT_FOUND: unchanged (none until a first one came). Another
   * status: *out is ignored (the source must not set it) and the call that
   * ran it fails with that status: an open closes the source again (close);
   * at a grab that frame fails, the next grabs go on.
   * The first one given, at an open or at a grab, is the source's base
   * calibration, as a camera's or a recording's (depz_source_base_calibration);
   * the latest is its active one (depz_source_active_calibration); before the
   * first both give DEPZ_E_UNAVAILABLE. The pipeline takes it as the reference
   * takes a replay's: depz_pipeline_calibration gives it, frames are
   * rectified with it, recalibration (available for a stereo one; its default
   * mode by the info's is_live) and depz_pipeline_apply_correction work
   * against it; the pipeline's replay_calibration_mode "none" keeps the
   * first; there is no correction store (nothing stored, no web copy).
   * - A mono calibration makes the source mono at its open, whatever the
   *   info's is_stereo (Python: FrameSource.is_mono, sources/base.py:201-213:
   *   a mono active calibration is a mono source).
   * - The eye layout is the open's while the source is open (the reference's
   *   pipeline takes is_mono once, at its making: pipeline.py:476): a
   *   calibration given at a grab whose is_stereo is not the open source's
   *   (a first one included) fails the grab with DEPZ_E_CALIBRATION_MALFORMED,
   *   details {"calibration": "is_stereo", "was": ..., "now": ...}, and is not
   *   adopted; a pipeline's worker stops on it (depz_pipeline_get gives it).
   * - A calibration of another eye size than the frames is scaled to them
   *   (the reference's _rebuild_calibration_geometry, pipeline.py: "built for
   *   a different SBS resolution ... adapt"), never refused.
   * - A reopen that gives none keeps the one in force (the reference adopts a
   *   source's calibration only when there is one: "target_cal is None:
   *   return").
   * NULL: no calibration. */
  depz_status (*calibration)(void *user, depz_calibration **out);
  /* Appended (struct_size): the source's camera controls, its DEPZ_SCOPE_CAMERA
   * and depz_source_control_* (Python: a FrameSource's list_camera_controls and
   * its camera_controls handle's get / set). From any thread the program calls
   * those functions on; the library does not serialize them with grab.
   * - camera_controls_count / camera_control_at: the controls listed, each
   *   with its current value (has_value 0: unknown); both or neither. NULL:
   *   none listed. The count has no status: one that fails sets its error with
   *   depz_error_set, and the listing fails with it (an error it dealt with itself, left by a
   *   call of the SDK: depz_error_set(DEPZ_OK, NULL, NULL)). A control's enum members (enum_count of them):
   *   camera_control_enum_member; NULL: an enum lists none.
   * - camera_control_set: the control handle (Python: camera_controls not
   *   None). The value as given (no rounding, no clamping): *taken 1 when the
   *   camera took it, 0 when it refused (DEPZ_E_UNAVAILABLE "the camera
   *   refused ..."); a status other than DEPZ_OK fails the write with it. A
   *   storage control (pan_absolute, tilt_absolute, focus_absolute,
   *   zoom_absolute) is refused before it is called, as for a camera. NULL: no
   *   handle; a write is DEPZ_E_UNAVAILABLE ("a program's frames").
   * - camera_control_get: the handle's read of one control (*has_value 0:
   *   none), with the handle only; NULL: the value the list gives. */
  size_t (*camera_controls_count)(void *user);
  depz_status (*camera_control_at)(void *user, size_t i, depz_control_t *out);
  depz_status (*camera_control_enum_member)(void *user, const char *name, size_t i, depz_enum_member_t *out);
  depz_status (*camera_control_get)(void *user, const char *name, int32_t *has_value, double *value);
  depz_status (*camera_control_set)(void *user, const char *name, double value, int32_t *taken);
} depz_source_vtable_t;

/* A source made of the program's callbacks. It is used like any source:
 * depz_source_open / grab / close, or under a pipeline. */
DEPZ_API depz_status depz_source_create_custom(depz_context *ctx, const depz_source_vtable_t *vt,
                                               depz_source **out);

/* How depz_decode_bgr puts the eyes upright. Python: FrameSource.eye_rotations_deg,
 * eyes_swapped, is_mono (rotate_eyes). */
typedef struct {
  uint32_t struct_size;
  int32_t eye_rotations_deg[2];  /* the left and the right eye's turn: 0, 90, -90 (+ =
                                    counter-clockwise), both 0 or both turned; default 0, 0 */
  int32_t eyes_swapped;          /* 1: the left eye is the frame's right half; default 0 */
  int32_t is_stereo;             /* both eyes side by side, each turned; default 0: one picture
                                    (the left half's sensor: turned by the turn of the eye it holds) */
} depz_decode_options_t;
static inline void depz_decode_options_init(depz_decode_options_t *o) {
  memset(o, 0, sizeof *o);
  o->struct_size = (uint32_t)sizeof *o;
}

/* A camera's bytes decoded as the SDK decodes a grabbed frame, for a program's
 * own source: YUYV and NV12 (in any case, width x height their size), else MJPEG (it
 * reads its own size; as the reference, every other fourcc is read as MJPEG), each
 * eye then turned (opt; NULL: the defaults). *out: a new frame with the picture as
 * its DEPZ_IMAGE_RAW (BGR8), nothing else; the caller releases it
 * (depz_frame_release, c_api.md section 4). Bytes that do not decode (a corrupt
 * JPEG, empty bytes, a short YUYV or NV12 payload; an ordinary dropped frame, Python's
 * None): DEPZ_E_UNAVAILABLE. A rotation not 0, 90 or -90, or one eye turned and the
 * other not: DEPZ_E_INVALID_ARGUMENT
 * (the reference's message); fourcc or out NULL: DEPZ_E_INVALID_ARGUMENT. Python:
 * FrameSource.decode_to_bgr's default. */
DEPZ_API depz_status depz_decode_bgr(const void *data, size_t size, const char *fourcc, int32_t width,
                                     int32_t height, const depz_decode_options_t *opt, depz_frame **out);

/* -- An own pipeline stage. Python: Stage (name, streams, prepare(geometry),
 *    process(frame), controls(), info()). -------------------------------- */

/* What the pipeline tells its stages before the first frame and after each
 * change. Python: StageGeometry. */
typedef struct {
  uint32_t struct_size;
  int32_t canvas_width, canvas_height;  /* the eye images a stage gets, px */
  double fx, fy, cx, cy;                /* the canvas intrinsics, px; NaN when not known */
  double baseline_m;                    /* NaN for one eye or when not known */
  int32_t eye_rotations_deg[2];         /* the left and the right eye's turn (a Varius V); 0, 0 */
  int32_t eyes_swapped;                 /* 1: the eyes came in swapped halves (Ultra Short Varius V) */
  int32_t is_stereo;
  int32_t is_rectified;                 /* 0: the eyes as captured */
  /* Appended (struct_size). The eye the intrinsics, depth and point cloud are
   * in: left, or right when a stage asked for that eye alone. */
  depz_eye eye;
  /* Where the rectified eye sits in the canvas: depz_canvas_layout_t's fields
   * (as depz_calibration_canvas_layout gives them), when the pipeline rectifies
   * (has_layout; is_rectified is then 1 too: a source with a calibration;
   * without one both stay 0). */
  int32_t has_layout;
  double layout_scale;
  int32_t layout_valid_w, layout_valid_h;
  int32_t layout_pad_x, layout_pad_y;
  int32_t layout_eye_w, layout_eye_h;
  int32_t layout_frame_x, layout_frame_y, layout_frame_w, layout_frame_h;
  int32_t layout_right_shift_px;
  depz_eye layout_eye;
  int32_t layout_canvas_width, layout_canvas_height;
  int32_t layout_is_view;
  int32_t layout_is_border_replicate;
  /* Appended (struct_size). On a view window without a projection matrix (fx
   * NaN: a cylinder, sphere or stereographic window), its pixels per radian at
   * the centre (1 / pitch, both axes): the focal length of a pinhole with the
   * same angular resolution there; NaN otherwise. A plane window has fx, fy,
   * cx, cy in its own frame. Python: StageGeometry.px_per_rad_x / _y. */
  double px_per_rad_x, px_per_rad_y;
} depz_stage_geometry_t;

/* What a stage asks the pipeline to rectify onto. Python: CanvasRequest. The
 * requests of a pipeline's stages must agree on size, region and shift (start
 * fails with DEPZ_E_INVALID_ARGUMENT otherwise); the eyes are their union. */
enum { DEPZ_CANVAS_EYE_LEFT = 1, DEPZ_CANVAS_EYE_RIGHT = 2 };
typedef struct {
  uint32_t struct_size;
  int32_t width, height;         /* the canvas, px (a model's input) */
  uint32_t eyes;                 /* DEPZ_CANVAS_EYE_* bits; 0: DEPZ_E_INVALID_ARGUMENT */
  int32_t has_region;            /* 0: the whole rectified frame */
  double region_x, region_y, region_w, region_h;  /* depz_roi_t's fields, when has_region */
  int32_t region_frame_width;
  int32_t right_shift_px;        /* both eyes only: the right eye's window this many px to the left */
} depz_canvas_request_t;

typedef struct {
  uint32_t struct_size;
  const char *name;              /* unique within a pipeline: "depth", "my_filter"; copied */
  uint32_t streams;              /* DEPZ_STREAM_* bits this stage adds: it runs on
                                    a frame only while one of them is on (pull);
                                    0: it is never called */
  void *user;
  /* Before the first frame and after each change of geometry. NULL: nothing. */
  depz_status (*prepare)(void *user, const depz_stage_geometry_t *g);
  /* Every frame, in the order of the pipeline's stages: reads the frame
   * (depz_frame_image) and adds to it (depz_frame_put_image). Required.
   * A failure drops this frame only (no later stage runs on it; the
   * pipeline goes on): depz_pipeline_last_error tells it until a later frame
   * gets through every stage. DEPZ_E_ABORTED (the stop path) drops it
   * quietly. Python: an exception in Stage.process / StagePending.finish.
   * last_error's message is "DepzError: <message>"; a binding's stage that
   * fails with its language's exception names it in the details' string
   * "exception_type" (the message then "<exception_type>: <message>"; the key
   * is not kept in last_error's details). */
  depz_status (*process)(void *user, depz_frame *f);
  /* Its controls (scope DEPZ_SCOPE_STAGE with its name). NULL: none. The count fails
   * as a source's camera_controls_count does. */
  size_t (*control_count)(void *user);
  depz_status (*control_at)(void *user, size_t i, depz_control_t *out);
  depz_status (*control_set_number)(void *user, const char *name, double value);
  depz_status (*control_set_text)(void *user, const char *name, const char *value);
  /* What it is, a JSON object (buffer rule of depz_last_error_details).
   * NULL: {"name": ...}. */
  depz_status (*info)(void *user, char *buf, size_t cap, size_t *needed);
  /* The last reference went: free user. NULL: nothing to free. */
  void (*release)(void *user);
  /* Appended (struct_size): the frames lost their continuity (a replay's
   * seek): forget per-frame state (a temporal filter's). From the pipeline's
   * worker, between two frames. NULL: nothing to forget. Python: Stage._reset. */
  void (*reset)(void *user);
  /* Appended (struct_size). The canvas it needs (Python: requested_canvas):
   * fills *req (struct_size set, the rest zero on entry) and sets *wanted to 1;
   * *wanted left 0: no wish. A flag, not a status, so that a failure is a
   * failure: a status other than DEPZ_OK (with depz_error_set's message) fails
   * start. Called on start's thread before prepare and after each change of the
   * stage's controls (another canvas then: built again, prepare called again; one
   * that is refused: the control's value put back), never per frame. NULL: no
   * wish. */
  depz_status (*requested_canvas)(void *user, depz_canvas_request_t *req, int32_t *wanted);
  /* Python: Stage.warmup. Once, in start, on a thread of the pipeline's while
   * the source opens on start's thread (both callbacks may run at the same
   * time); start waits for it and fails with its status. NULL: nothing. */
  depz_status (*warmup)(void *user);
  /* Appended (struct_size). The frames it computes at once (Python: info()'s
   * "parallel_runs"; the stage's depz_stage_info / the pipeline's info report
   * what its info callback says); 0: 1; < 0: depz_stage_create
   * DEPZ_E_INVALID_ARGUMENT, details {"parallel_runs": n}. A pipeline without
   * pipeline_depth keeps one more frame in flight than its stages' largest (no
   * ceiling but pipeline_depth's own), as the reference. Read at start, never
   * per frame. Counted with or without the asynchronous four below; without
   * them no frame overlaps in this stage, whatever it says. */
  int32_t parallel_runs;
  /* Appended (struct_size). An asynchronous stage (Python: Stage.process
   * returning a StagePending): the pipeline keeps frames in flight
   * (pipeline_depth). All four, or none (a partial set: depz_stage_create
   * DEPZ_E_INVALID_ARGUMENT, details {"vtable": "submit,wait,complete,cancel",
   * "missing": [...]}). With them the pipeline calls submit instead of process
   * (process stays required). C and the Python binding; the C++ wrapper's
   * depz::Stage has no asynchronous form yet.
   *
   * The lifecycle is the one of depz_model_vtable_t's runs: every run submit
   * started ends with exactly one complete or exactly one cancel, never both,
   * never neither; a failing submit starts no run. Unlike the model's, every
   * call here is on the pipeline's worker, one at a time: no call overlaps
   * another (no run thread).
   *
   * submit (Python: Stage.process): as process, on the frame's canvases (read
   * inside submit only: they are the next frame's afterwards). *run NULL with
   * DEPZ_OK: the frame is done now (its streams written; Python's None) - so,
   * unlike a model's run, a stage's run is never NULL. Else *run is the frame's
   * work in flight, the program's, opaque. A failure drops the frame, as a
   * failing process.
   *
   * wait (Python: StagePending.done when timeout_ms is 0, else
   * StagePending.wait): DEPZ_OK: done; DEPZ_E_TIMEOUT: not yet; any other
   * status: the work failed - the frame is dropped with it (as a failing
   * process), complete is not called, cancel ends the run. Only the oldest
   * frame in flight is waited for; timeout_ms is bounded (a stop is seen between two
   * waits; once the worker has seen it, the runs left are cancelled, not waited for).
   *
   * complete (Python: StagePending.finish): once, after wait gave DEPZ_OK, in
   * frame order; ends the run whatever it returns. f is the frame submit got
   * (valid from submit until the run's complete or cancel returns): it reads
   * the earlier stages' streams and writes its own (depz_frame_image /
   * depz_frame_put_image), not the canvases. A failure drops that frame only
   * (the rules of process).
   *
   * cancel: ends a run whose frame was dropped (a seek, a rebuild, stop: oldest
   * first) or whose wait failed; no complete follows. Every run has ended
   * before the stage's release. */
  depz_status (*submit)(void *user, depz_frame *f, void **run);
  depz_status (*wait)(void *user, void *run, int32_t timeout_ms);
  depz_status (*complete)(void *user, void *run, depz_frame *f);
  void (*cancel)(void *user, void *run);
  /* Member i of its enum control name (enum_count of them; depz_control_enum_member).
   * NULL: its controls have no enum, or DEPZ_E_UNAVAILABLE. */
  depz_status (*control_enum_member)(void *user, const char *name, size_t i, depz_enum_member_t *out);
} depz_stage_vtable_t;

DEPZ_API depz_status depz_stage_create(const depz_stage_vtable_t *vt, depz_stage **out);
DEPZ_API void depz_stage_release(depz_stage *st);

/* The stage's info() JSON. Buffer rule as depz_last_error_details. */
DEPZ_API depz_status depz_stage_info(const depz_stage *st, char *buf, size_t cap, size_t *needed);

