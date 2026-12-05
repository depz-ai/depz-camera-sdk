/* SPDX-License-Identifier: Apache-2.0 */
/* GENERATED: a copy of contracts/sdk/include/depz/base/recordings.h written by scripts/export_contracts.py. Change the contract, not this copy. */
/* DEPZ Camera SDK - C API, the base module (libdepz): Recordings.
 * A part of depz/depz.h, which includes the parts in order: include
 * <depz/depz.h>, not this file. */
#ifndef DEPZ_DEPZ_H
#error "include <depz/depz.h>, not its parts"
#endif /* a part of depz/depz.h */
/* ==== Recordings ============================================================ */

/* A pipeline's recording: the MKV of contracts/recording/FORMAT.md (schema 6),
 * written by the SDK on its own thread (c_api.md section 9a). Python:
 * pipeline.recording.start / stop / pause / resume / status / capture_still
 * (the Recording handle). */
typedef struct {
  uint32_t struct_size;
  const char *camera_controls_json;  /* {name: value} the file starts with; NULL:
                                        as the camera reports them. Copied. */
} depz_recording_options_t;
static inline void depz_recording_options_init(depz_recording_options_t *o) {
  memset(o, 0, sizeof *o);
  o->struct_size = (uint32_t)sizeof *o;
  o->camera_controls_json = NULL;
}

/* Python: RecordingResult. */
typedef struct {
  uint32_t struct_size;
  char path[4096];
  int64_t frames;
  int64_t bytes;                 /* the camera's frames' bytes (not the file's size) */
  double duration_s;             /* recorded time, first to last frame, by their times */
  int64_t dropped;               /* frames the writer could not keep up with */
  int32_t width, height;
  char capture_mode[48];
  int32_t has_error;
  char error[256];               /* the writer's failure, when has_error */
} depz_recording_result_t;

/* Python: RecordingStatus. Idle (nothing recorded; Python's status() is
 * None): all zero, path "". */
typedef struct {
  uint32_t struct_size;
  int32_t is_recording;
  char path[4096];               /* "" when idle */
  int64_t frames_written;
  int64_t bytes_written;         /* the camera's frames' bytes so far */
  int64_t dropped;
  double duration_s;             /* first frame to the latest, by their times */
  int32_t is_paused;
  int32_t width, height;
  char capture_mode[48];
  int32_t has_error;
  char error[256];
} depz_recording_status_t;

/* Starts recording what the pipeline's source delivers, the camera's own
 * bytes, on a running pipeline (else DEPZ_E_INVALID_STATE). A source without
 * them, a program's own, is DEPZ_E_UNAVAILABLE; a live camera
 * DEPZ_E_NOT_IMPLEMENTED until its source is native. One recording per
 * pipeline at a time: DEPZ_E_INVALID_STATE. opt NULL: the defaults; its
 * struct_size below the first version's: DEPZ_E_UNSUPPORTED_VERSION. */
DEPZ_API depz_status depz_recording_start(depz_pipeline *p, const char *path,
                                          const depz_recording_options_t *opt);
/* Finishes the file. out may be NULL. Not recording: DEPZ_E_INVALID_STATE. */
DEPZ_API depz_status depz_recording_stop(depz_pipeline *p, depz_recording_result_t *out);
/* Stop writing frames, keeping the file open, and write them again. Nothing
 * being recorded: DEPZ_OK, nothing done (as the reference). */
DEPZ_API depz_status depz_recording_pause(depz_pipeline *p);
DEPZ_API depz_status depz_recording_resume(depz_pipeline *p);
DEPZ_API depz_status depz_recording_status(depz_pipeline *p, depz_recording_status_t *out);
/* A recording of one frame: the next frame the source delivers, waiting up
 * to timeout_ms (-1: until a frame comes, the pipeline stops or its source
 * ends; below -1: DEPZ_E_INVALID_ARGUMENT). No frame in time: DEPZ_OK with
 * frames 0 (the file holds none). A recording that runs: DEPZ_E_INVALID_STATE.
 * out may be NULL. */
DEPZ_API depz_status depz_recording_capture_still(depz_pipeline *p, const char *path, int32_t timeout_ms,
                                                  depz_recording_result_t *out);

/* A recording source's tracks as JSON {title: [[pts_us, packet], ...]}
 * (Python: MkvSource.recording_tracks(); "{}" before depz_source_open), and
 * the camera.json record it carries (Python: MkvSource.embedded_camera_info;
 * "null" without one). Not a recording: DEPZ_E_INVALID_ARGUMENT. Text:
 * section 4 (buf, cap, needed). */
DEPZ_API depz_status depz_source_recording_tracks_json(const depz_source *s, char *buf, size_t cap,
                                                       size_t *needed);
DEPZ_API depz_status depz_source_embedded_camera_json(const depz_source *s, char *buf, size_t cap,
                                                      size_t *needed);

