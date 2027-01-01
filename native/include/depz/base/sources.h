/* SPDX-License-Identifier: Apache-2.0 */
/* GENERATED: a copy of contracts/sdk/include/depz/base/sources.h written by scripts/export_contracts.py. Change the contract, not this copy. */
/* DEPZ Camera SDK - C API, the base module (libdepz): Sources.
 * A part of depz/depz.h, which includes the parts in order: include
 * <depz/depz.h>, not this file. */
#ifndef DEPZ_DEPZ_H
#error "include <depz/depz.h>, not its parts"
#endif /* a part of depz/depz.h */
/* ==== Sources ============================================================== */

typedef struct depz_source depz_source;

/* A live camera. mode_slug: a depz_mode_t slug; NULL: the camera's default.
 * out_eye_w / out_eye_h: the eye size delivered; 0, 0: the camera's rule.
 * Opens nothing. */
DEPZ_API depz_status depz_source_create_camera(depz_camera *c, const char *mode_slug,
                                               int32_t out_eye_w, int32_t out_eye_h,
                                               depz_source **out);
/* A live camera's base calibration given by the program in place of the one the
 * camera was resolved with (Python: CameraSource over a CameraInfo whose
 * base_calibration is not the camera's, e.g. one built by hand). It is the source's
 * base calibration (depz_source_base_calibration) and, for every pipeline built on the
 * source afterwards, the calibration before any recalibration: the canvas, the depth
 * and recalibration's base. Kept across a close and reopen of the source.
 * cal is borrowed for the call: the caller keeps its reference and may release it at
 * once; the library keeps what it needs. A calibration of another eye size than the
 * capture's is scaled to it, as every calibration is, never refused. cal NULL: the
 * camera's own again, with its correction store (has_correction_store is then ignored).
 * has_correction_store (0 or 1): 1 keeps the camera's correction store (recalibration
 * reads and writes the camera's stored correction), as the reference does while
 * CameraInfo._base_record is set; 0: none, as the reference's for a CameraInfo built
 * by hand (_base_record None). Give 1 only when cal is the camera's own calibration (an
 * equal copy): with another, the corrections stored to the camera would be relative to
 * the wrong base.
 * As the reference's CameraSource.is_mono: a mono calibration makes the source of a
 * stereo camera mono (depz_source_info_t.is_stereo 0: the picture as it comes is the one
 * eye; its size stays the mode's); a stereo calibration on a mono camera leaves it mono
 * (its left eye is the one used). A source that is not a live camera, or has_correction_store not 0 or 1:
 * DEPZ_E_INVALID_ARGUMENT; an open source, or one a pipeline runs on:
 * DEPZ_E_INVALID_STATE. */
DEPZ_API depz_status depz_source_set_base_calibration(depz_source *s, const depz_calibration *cal,
                                                      int32_t has_correction_store);

typedef int32_t depz_replay_mode;
enum {
  DEPZ_REPLAY_REALTIME = 0,      /* as the camera delivered: late frames are dropped */
  DEPZ_REPLAY_EVERY_FRAME = 1    /* every frame, none dropped */
};
typedef struct {
  uint32_t struct_size;
  depz_replay_mode replay_mode;  /* default DEPZ_REPLAY_REALTIME */
  depz_switch loop;              /* default off */
  depz_switch pace_playback;     /* never faster than recorded; default on */
} depz_replay_options_t;
static inline void depz_replay_options_init(depz_replay_options_t *o) {
  memset(o, 0, sizeof *o);
  o->struct_size = (uint32_t)sizeof *o;
  o->replay_mode = DEPZ_REPLAY_REALTIME;
  o->loop = DEPZ_SWITCH_DEFAULT;           /* off */
  o->pace_playback = DEPZ_SWITCH_DEFAULT;  /* on */
}

/* A recording (contracts/recording/FORMAT.md, schema 6). opt NULL: the
 * defaults. Schema 3: DEPZ_E_RECORDING_NEEDS_MIGRATION (migration is in the
 * tools package); any other schema, or none: DEPZ_E_RECORDING_UNSUPPORTED. */
DEPZ_API depz_status depz_source_create_recording(depz_context *ctx, const char *path,
                                                  const depz_replay_options_t *opt,
                                                  depz_source **out);

DEPZ_API depz_status depz_source_open(depz_source *s);
/* One raw frame, waiting up to timeout_ms (-1: no limit): the camera's bytes,
 * the frame's number and times; its picture is decoded when first asked for
 * (depz_frame_image, which also says that a damaged frame has none). Nothing within
 * the time: DEPZ_E_TIMEOUT. The end of a finite source (a recording that
 * does not loop): DEPZ_E_END_OF_STREAM (Python: None with at_eof set). Not
 * open: DEPZ_E_INVALID_STATE; a camera closed after it was opened:
 * DEPZ_E_TIMEOUT at once (Python: None, the gap of a reopen). While a pipeline runs on the source:
 * DEPZ_E_BUSY. A source that can give no more frames (a camera gone): its
 * failure's code. One consumer only. */
DEPZ_API depz_status depz_source_grab(depz_source *s, int32_t timeout_ms, depz_frame **out);
/* Closes it; closed already: DEPZ_OK. A program's own source may call it from
 * its own callbacks (open, grab, close): it does not wait for the call it is in.
 * Inside a fan-out callback of the source (depz_source_add_fanout):
 * DEPZ_E_INVALID_STATE. */
DEPZ_API depz_status depz_source_close(depz_source *s);
DEPZ_API void depz_source_release(depz_source *s);

/* Python: SourceInfo, without os_id (never shown outside). */
typedef struct {
  uint32_t struct_size;
  char serial[64];
  char name[384];
  char camera_family[16];        /* "" when unknown */
  int32_t width, height;         /* the frame as delivered */
  double fps;                    /* the rate asked for */
  int32_t is_live;
  int32_t is_stereo;
  /* Appended (struct_size): the clock the source's times are on, known at open
     (Python: SourceInfo.clock_domain): the host clock's name ("linux_monotonic",
     "windows_qpc", "macos_mach"), a recording's CLOCK_DOMAIN tag as written;
     "unknown" when not known (a program's own source that says none). */
  char clock_domain[32];
  /* Appended (struct_size): the payload's format, known at open (Python:
     FrameSource.fourcc): "MJPG" / "YUYV" (a program's own source may give any
     case; the library upper-cases it, as the reference's source.fourcc.upper());
     "" = no payload. NUL-terminated, at most 7 characters: an unterminated
     array or characters other than letters and digits fail the open with
     DEPZ_E_INVALID_DATA {"fourcc"}; a well-formed format a recording does not
     keep (H264) is refused only by depz_recording_start. Constant from open to
     close; a source that changes its mode closes and opens again (a recording
     ends at close). A camera and a recording report theirs. */
  char fourcc[8];
  /* Appended (struct_size): 1 while this stream's exposures come from the
     camera's own record of each frame (a DEPZ Odin with the firmware feature
     frame-info, on Linux) - read when asked: 0 once the thread that reads them
     gave up; for a Varius that writes them into its MJPG pictures
     (contracts/frame-block) 1 when the last picture had one; 0 for every
     other source (a recording, a program's own).
     Python: CameraSource.frame_records_active. */
  int32_t is_frame_records_active;
} depz_source_info_t;
/* Before open: DEPZ_E_INVALID_STATE. */
DEPZ_API depz_status depz_source_info(const depz_source *s, depz_source_info_t *out);

/* The anchors of pts_us = 0 (Python: FrameSource.t0_monotonic_ns, t0_utc_ns).
 * Filled by a program's own source (its vtable's t0 callback): the library
 * sets struct_size and has_* = 0 before the call; the source sets has_* = 1
 * for what it knows and writes only fields within out->struct_size. The
 * values are constant while the source is open (its pts_us = 0 does not move;
 * the reference keeps t0_monotonic_ns across a reopen). */
typedef struct {
  uint32_t struct_size;
  int32_t has_t0_monotonic;   /* 0: none (the field is 0) */
  int64_t t0_monotonic_ns;    /* on depz_source_info_t.clock_domain's clock */
  int32_t has_t0_utc;         /* 0: none (the field is 0) */
  int64_t t0_utc_ns;          /* UTC (Unix epoch) of pts_us = 0 */
} depz_source_anchors_t;

/* ---- The source's pump: counters, anchors, fan-out (Python: FrameSource.stats,
 * get_pump_stats, t0_monotonic_ns / t0_utc_ns, add_fanout / remove_fanout) ----
 * For all of them: s NULL (and out NULL where there is one, fn NULL for the
 * fan-out) is DEPZ_E_INVALID_ARGUMENT. */

/* Python: SourceStats, what FrameSource.stats() gives. */
typedef struct {
  uint32_t struct_size;
  int64_t frames_captured;       /* a camera: frames read from the device since the source
                                    was made (across a reopen) */
  int64_t frames_lost;           /* a camera: frames lost in the current stream: gaps in the
                                    driver's frame sequence (Linux only), and JPEGs that came
                                    with a part of the picture missing (dropped) */
  int64_t packets_without_time;  /* a camera: packets without a timestamp (skipped) */
  int64_t frames_skipped_at_start; /* a camera: pictures of the current stream that carried the
                                    camera's calibration as a strip over the first lines (a Varius from firmware 8
                                    on, a Varius V from 7 on, a Clarity from 2 on, a Minima from 5 on; else 0). Nobody gets them;
                                    they count in frames_captured, not in frames_lost, and take
                                    no sequence */
} depz_source_stats_t;
/* The source's counters now. All zero for a recording and a program's own
 * source (the reference counts nothing there), and for a camera never opened. */
DEPZ_API depz_status depz_source_stats(const depz_source *s, depz_source_stats_t *out);

/* Frames the source's own capture thread (its pump) read and dropped
 * (drop-to-latest) since the last call; both reset on read, also when both
 * pointers are NULL. A source with a pump (a camera, a realtime recording)
 * counts whether open or not (none read: 0 and 0); one without (an every-frame
 * recording, a program's own source) gives 1 and 0 per call, so that a
 * consumer's per-frame metrics still tick. A pipeline running on the source is
 * its reader (it reads it every frame for its metrics, as the reference's): a
 * program's call then takes counts from the pipeline's metrics. */
DEPZ_API depz_status depz_source_pump_stats(depz_source *s, int64_t *grabbed, int64_t *dropped);

/* The anchors of pts_us = 0 now (depz_source_anchors_t, above). A camera:
 * none of either until its first frame (the UTC one is taken again at the
 * first frame after each open). A recording: has_* 1 always, with 0
 * before open and when the tag is missing (a malformed file: FORMAT.md
 * requires T0_HOST_NS), as the reference's MkvSource gives ints. A program's
 * own source: what its vtable's t0 callback gave once a recording asked it
 * (each has_* as it said), none before and without the callback. */
DEPZ_API depz_status depz_source_anchors(const depz_source *s, depz_source_anchors_t *out);

/* A frame as the source's capture thread read it, before drop-to-latest,
 * borrowed for the call (depz_frame_retain to keep it): depz_frame_payload,
 * depz_frame_info and depz_frame_timing work on it; it has no pictures
 * (depz_frame_image: DEPZ_E_UNAVAILABLE). Return DEPZ_OK; another status is
 * logged, nothing else follows (the frame goes on). */
typedef depz_status (*depz_source_fanout_fn)(void *user, depz_frame *frame);
/* Calls fn(user, frame) for every frame the source reads, on its capture
 * thread, at the full rate (Python: FrameSource.add_fanout; the recorder's
 * feed). It must be cheap (hand the frame to a queue). The registrations are
 * called one after another in the order they were added, never at the same
 * time as each other. *fans_out (may be NULL): 1 when the source will really
 * call it (it has a pump: a camera, a realtime recording; open or not), 0 when
 * not (an every-frame recording, a program's own source): registered either
 * way. Kept across a reopen. The same (fn, user) twice: called twice. From
 * inside a callback: allowed, it takes effect from the next frame. fn may
 * release the source, also its last reference: the release returns at once,
 * and the source ends on another thread when the callback has returned. None
 * is called once the source's release began. What waits for fn to return is
 * refused inside it, DEPZ_E_INVALID_STATE: closing the source, stopping a
 * pipeline on it. A release of that pipeline returns at once, and the pipeline
 * ends on another thread; fn may be called until then. fn must not make any
 * other call on the source or on that pipeline that waits (a replay's pause or
 * seek, the source's counters). */
DEPZ_API depz_status depz_source_add_fanout(depz_source *s, depz_source_fanout_fn fn, void *user,
                                            int32_t *fans_out);
/* Removes one registration of (fn, user); none: nothing. When it returns, fn
 * is not running for it on the capture thread and will not be called again;
 * from inside a callback (on the capture thread): allowed, it returns without
 * waiting for the call it is in. */
DEPZ_API depz_status depz_source_remove_fanout(depz_source *s, depz_source_fanout_fn fn, void *user);

/* ---- The source's decode of its own bytes (open: Python FrameSource.decode_to_bgr,
 * decode_to_gray; CameraSource's and MkvSource's) ----
 * data/size: a frame's bytes as this source gave them (depz_frame_payload of a
 * grabbed or fanned-out frame), decoded with the source's own geometry: its
 * fourcc, its capture size, its eye rotation; a camera's BGR scaled to its
 * output eye size (INTER_AREA) first, then turned.
 * Layout: the whole frame, a stereo one both eyes side by side, each eye turned
 * in place (a Varius V: 90 degrees, so each eye's width and height swap; the
 * eyes stay side by side).
 * Before open: a recording (its size comes from the file at open):
 * DEPZ_E_INVALID_STATE for a raw fourcc (the reference's FrameSource raises
 * invalid_state, sources/base.py decode_to_bgr); MJPEG needs no size and
 * decodes. A camera never opened, or closed: no capture size and no output
 * size (the reference's _release_device clears them, camera_source.py:771):
 * raw bytes give DEPZ_E_UNAVAILABLE (the reference's None: decode_raw at 0 x 0,
 * camera_source.py:889), MJPEG decodes at its own size, not scaled, turned once
 * the camera was opened (its eye rotation is taken at the first open).
 * Bytes that do not decode (a short raw payload, a damaged JPEG):
 * DEPZ_E_UNAVAILABLE, the reference's None (a dropped frame). A program's own
 * source has no bytes: DEPZ_E_UNAVAILABLE. s NULL, out NULL, data NULL with
 * size > 0: DEPZ_E_INVALID_ARGUMENT.
 * Threads: any thread, at the same time as the source's grab and fan-out (a
 * recorder decoding fanned-out frames); the geometry is read as one snapshot.
 * A source's mode and file are fixed, so bytes from an earlier open decode as
 * they did then. Not at the same time as depz_source_open / _close of the
 * same source. */
/* *out: a new frame (depz_frame_release) holding only DEPZ_IMAGE_RAW, BGR8:
 * width = the output eye width x 2 for a stereo camera with an output eye
 * size, else the capture width (each eye's height for width after a turn).
 * Not a pipeline frame: depz_frame_info gives zeros (pts_us 0, sequence 0,
 * source_frame_index 0), depz_frame_timing and depz_frame_payload
 * DEPZ_E_UNAVAILABLE. */
DEPZ_API depz_status depz_source_decode_bgr(const depz_source *s, const void *data, size_t size,
                                            depz_frame **out);
/* Grayscale of the whole frame at the CAPTURE size divided by reduce (1, 2, 4
 * or 8; another: DEPZ_E_INVALID_ARGUMENT), never the output eye size, then
 * turned as above. The rounding differs by fourcc, as the reference's: a JPEG
 * is reduced while decoded and rounds up (IMREAD_REDUCED_GRAYSCALE_n: ceil(w /
 * reduce)); raw bytes give their luma box-averaged (INTER_AREA) to floor(w /
 * reduce) x floor(h / reduce). Rows packed (*width bytes each) into buf.
 * The size query: buf NULL and cap 0 gives DEPZ_E_INVALID_ARGUMENT with *width
 * and *height set (the bytes decoded); call again with cap >= width * height.
 * *width and *height are set whenever the bytes decode; cap below width *
 * height: DEPZ_E_INVALID_ARGUMENT, nothing written to buf. */
DEPZ_API depz_status depz_source_decode_gray(const depz_source *s, const void *data, size_t size,
                                             int32_t reduce, uint8_t *buf, size_t cap,
                                             int32_t *width, int32_t *height);

