/* SPDX-License-Identifier: Apache-2.0 */
/* GENERATED: a copy of contracts/sdk/include/depz/base/replay.h written by scripts/export_contracts.py. Change the contract, not this copy. */
/* DEPZ Camera SDK - C API, the base module (libdepz): Replay.
 * A part of depz/depz.h, which includes the parts in order: include
 * <depz/depz.h>, not this file. */
#ifndef DEPZ_DEPZ_H
#error "include <depz/depz.h>, not its parts"
#endif /* a part of depz/depz.h */
/* ==== Replay ================================================================ */

/* A recording source: what the file says and where its replay is, asked
 * without a grab, from any thread. Python: MkvSource.frame_count,
 * duration_us, fps_measured, fps_target, at_eof, is_paused, loop,
 * replay_mode. Before depz_source_open: the file's index is not read yet
 * (frame_count 0, fps_measured NaN, duration_us 0). Not a recording:
 * DEPZ_E_INVALID_ARGUMENT. */
typedef struct {
  uint32_t struct_size;
  depz_replay_mode replay_mode;
  int32_t loop;                  /* rewinds at its end (depz_source_replay_set_loop) */
  int64_t frame_count;           /* the frames of the file's frame index */
  int64_t duration_us;           /* the container's duration; 0 when it says none */
  double fps_measured;           /* the rate of the frame index; NaN with fewer than 2 frames */
  double fps_target;             /* the rate the recorded capture mode declares (30 without one) */
  int64_t current_frame;         /* the frame index of the position (the frame handed out
                                    last, or a seek's target); -1 before the first */
  int32_t is_paused;             /* paused, also when its end paused it */
  int32_t at_eof;                /* played to its end without loop; 0 again after a seek or step */
  /* Appended (struct_size), known at depz_source_open (before: "" and 0):
     Python: MkvSource.mode_slug (its CAPTURE_MODE tag; "": None) and
     eye_rotations_deg / eyes_swapped (the eye layout of the camera, by the recorded
     serial and firmware). stream_width / stream_height: always filled once open, the frames as
     stored, before the eyes are turned; a binding gives them as Python's capture_size
     only when an eye is turned (None otherwise: the delivered size). */
  char mode_slug[64];
  int32_t eye_rotations_deg[2];
  int32_t eyes_swapped;
  int32_t stream_width, stream_height;
  /* Appended (struct_size): one eye per frame, also before depz_source_open (the
     record is read with the source): the recorded capture mode's (its CAPTURE_MODE
     slug without "/stereo": a mono camera, or a one-eye mode of a stereo camera,
     whose calibration has two eyes), else the calibration's (one camera). Once
     open, depz_source_info's is_stereo says the same. Python: MkvSource.is_mono. */
  int32_t is_mono;
} depz_replay_info_t;
DEPZ_API depz_status depz_source_replay_info(const depz_source *s, depz_replay_info_t *out);

/* The camera controls and the pipeline settings a recording source holds at its
 * position (the frame handed out last, or a seek's or a step's target), as JSON
 * objects: its camera_controls track's packet in force ({name: value}) and its
 * pipeline track's ({"mono_eye": ...}); "{}" before the first packet and before
 * depz_source_open. Python: MkvSource.recorded_camera_controls /
 * recorded_pipeline. Callable while a pipeline runs on the source: the packet in
 * force at the source's position at the call (it moves with the worker). Not a
 * recording: DEPZ_E_INVALID_ARGUMENT. Text: section 4 (buf, cap, needed). */
DEPZ_API depz_status depz_source_recorded_camera_controls_json(const depz_source *s, char *buf, size_t cap,
                                                               size_t *needed);
DEPZ_API depz_status depz_source_recorded_pipeline_json(const depz_source *s, char *buf, size_t cap,
                                                        size_t *needed);

/* The calibration of a recording source: its base (the camera.json record's,
 * known before open) or the one in force at its position (the track's packet
 * at the frame handed out last or a seek's target; the base before). A live
 * camera: its base calibration for both. A snapshot (a reference the caller
 * releases). DEPZ_E_UNAVAILABLE: the source has none (a recording without a
 * calibration, a program's own source that gives none) or the build has no closed part.
 * Python: MkvSource.base_calibration / active_calibration (None). */
DEPZ_API depz_status depz_source_base_calibration(const depz_source *s, depz_calibration **out);
DEPZ_API depz_status depz_source_active_calibration(const depz_source *s, depz_calibration **out);

/* Replay control of a recording source (Python: MkvSource.pause, resume,
 * seek_relative_us, step_one_forward / step_one_backward, the loop setter).
 * The rules (the reference's, contracts/sdk/porting.md "N8b"):
 *  - pause: no frame is handed out until resume; a realtime replay drops the
 *    frame waiting in its slot. A paused grab gives DEPZ_E_TIMEOUT (after at
 *    most 50 ms for an every-frame replay). Before open too: the source, or a
 *    pipeline started on it, opens paused. A close ends a pause.
 *  - resume: plays on from the position; pacing starts again from there (no
 *    catching up on the time paused). At the end, without a seek: nothing more.
 *  - seek (to the frame at or before pts_us; seek_frame: exactly that frame of
 *    the index) and step (+1 / -1 from the position: nothing at the last frame
 *    forward or the first backward): at_eof is cleared and a paused replay
 *    hands out exactly the one frame it lands on. Playing, it plays on from
 *    there. Step and seek_frame without a frame index (an empty file):
 *    DEPZ_E_INVALID_STATE; seek_frame outside the index:
 *    DEPZ_E_INVALID_ARGUMENT.
 *  - the end of a file that does not loop pauses the replay (is_paused and
 *    at_eof); a realtime replay keeps its last frame for the next grab.
 *  - loop: at the end it starts again at the first frame. The wrap is no
 *    seek: a pause lets no frame through. A file without frames ends.
 * Not open: DEPZ_E_INVALID_STATE (but pause and resume). Not a recording: DEPZ_E_INVALID_ARGUMENT.
 * Callable while a pipeline runs on the source, but then the pipeline's
 * depz_replay_* calls are the ones to use (they keep its queue in step). */
DEPZ_API depz_status depz_source_replay_pause(depz_source *s);
DEPZ_API depz_status depz_source_replay_resume(depz_source *s);
DEPZ_API depz_status depz_source_replay_seek_us(depz_source *s, int64_t pts_us);
DEPZ_API depz_status depz_source_replay_seek_frame(depz_source *s, int64_t frame);
DEPZ_API depz_status depz_source_replay_step(depz_source *s, int32_t direction);  /* +1 or -1 */
DEPZ_API depz_status depz_source_replay_set_loop(depz_source *s, int32_t loop);

/* A pipeline's replay (Python: pipeline.replay, the Replay handle; None for a
 * live camera, here DEPZ_E_INVALID_ARGUMENT). pause / resume act on the
 * source at once. seek and step need a running pipeline
 * (DEPZ_E_INVALID_STATE) and run on its worker between two frames: a seek
 * drops the frames in the output queue, tells every stage the frames lost
 * their continuity (depz_stage_vtable_t.reset) and numbers the frames from 1
 * again; a step keeps the queue and the stages' state. Both clear at_eof.
 * pts_us below 0 is 0. */
DEPZ_API depz_status depz_replay_pause(depz_pipeline *p);
DEPZ_API depz_status depz_replay_resume(depz_pipeline *p);
DEPZ_API depz_status depz_replay_seek_us(depz_pipeline *p, int64_t pts_us);
DEPZ_API depz_status depz_replay_seek_frame(depz_pipeline *p, int64_t frame);
DEPZ_API depz_status depz_replay_step(depz_pipeline *p, int32_t direction);  /* +1 or -1 */

/* Python: Replay.is_paused, Replay.at_eof (the recording played to its end
 * and every frame of it taken out of the pipeline). */
typedef struct {
  uint32_t struct_size;
  int32_t is_paused;
  int32_t at_eof;
} depz_replay_status_t;
DEPZ_API depz_status depz_replay_status(depz_pipeline *p, depz_replay_status_t *out);

