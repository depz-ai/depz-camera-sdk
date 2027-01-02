/* SPDX-License-Identifier: Apache-2.0 */
/* DEPZ Camera SDK - C API, the SLAM module (libdepz_slam). It may change in the next versions.
 *
 * The header is open; the library is closed. It comes compiled and apart from the SDK's three, in the archive
 * depz-slam-native-<version>-<platform> of the same release (slam/README.md of the open sources).
 *
 * Where a stereo camera is and the map of the place it walked through, from rectified grey pairs:
 *
 *     depz_slam_create(&lens, &slam);
 *     for every pair: depz_slam_feed(slam, &frame, &result);
 *     depz_slam_release(slam);
 *
 * Metres, seconds, pixels. A pose is a 4 x 4 matrix, 16 doubles row by row, that takes a point of
 * the world into the camera's axes: x right, y down, z forward. The world is the camera's axes at
 * the first frame. The rules of the interface: contracts/sdk/c_api.md section 3 (a status and the
 * thread's last error, struct_size first).
 *
 * One thread uses a depz_slam at a time; any number of them may live beside each other. A program with a
 * camera or a recording takes the session at the end of this file instead: it needs no pictures.
 */
#ifndef DEPZ_SLAM_H
#define DEPZ_SLAM_H

#include <depz/depz.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef DEPZ_SLAM_API
#ifdef DEPZ_BUILDING_SLAM
#define DEPZ_SLAM_API DEPZ_EXPORT_SYMBOL
#else
#define DEPZ_SLAM_API DEPZ_IMPORT_SYMBOL
#endif
#endif

/* The path and the map of one camera. */
typedef struct depz_slam depz_slam;

/* The rectified pair: both eyes look the same way and their rows match. An input struct:
 * depz_slam_lens_init first, then every field but readout_s and exposure_s is required. */
typedef struct {
  uint32_t struct_size;
  int32_t width, height;     /* one eye, px: 160 x 90 or more; 640 x 360 is the size it is made for */
  double fx, fy, cx, cy;     /* of the rectified pair, px */
  double baseline_m;         /* it alone sets the scale of the whole path */
  double readout_s;          /* from the first row's exposure to the last row's; 0: all rows at once. It
                                depends on the frame rate, and a wrong one is not seen in the path */
  double exposure_s;         /* 0: motion blur is not reckoned with */
  char serial[32];           /* the camera's bare serial, "" (default): none. A map of one camera is not opened with
                                another */
  /* Appended (struct_size): when each pixel was exposed, in seconds from the middle of the frame's exposure,
     width * height a table, row by row; copied by the call. For a pair whose rows are not the sensor's (a
     sensor mounted turned, a wide-angle lens). Both or neither; NULL (default): by the rows, from readout_s,
     which is not used with them. depz_slam_session_lens leaves them NULL. */
  const float *left_delay_s;
  const float *right_delay_s;
} depz_slam_lens_t;
static inline void depz_slam_lens_init(depz_slam_lens_t *lens) {
  memset(lens, 0, sizeof *lens);
  lens->struct_size = (uint32_t)sizeof *lens;
}

/* One pair. An input struct: depz_slam_frame_init first. */
typedef struct {
  uint32_t struct_size;
  double time_s;             /* when it was taken; it only grows (a repeated time counts as one more frame
                                at the last interval) */
  const uint8_t *left;       /* grey, width * height bytes, rows without gaps; copied by the call */
  const uint8_t *right;
} depz_slam_frame_t;
static inline void depz_slam_frame_init(depz_slam_frame_t *frame) {
  memset(frame, 0, sizeof *frame);
  frame->struct_size = (uint32_t)sizeof *frame;
}

/* What is known after a pair. */
typedef struct {
  uint32_t struct_size;
  int32_t agreed_points;     /* the points that agree with the pose; 0: too few were seen, the pose is a guess */
  int32_t is_keyframe;
  int32_t is_corrected;      /* 1: a place was recognised and the earlier poses moved: take them again with
                                depz_slam_path */
  double camera_from_world[16];
} depz_slam_result_t;

/* A point the camera followed into the last frame. */
typedef struct {
  uint32_t struct_size;
  int32_t eyes;              /* how many eyes see it; 0: rejected */
  float x, y;                /* in the left eye, px */
  float depth_m;             /* 0: rejected */
} depz_slam_point_t;

/* A new path. A lens that is not one (a size below 160 x 90, a number that is not finite, a focal
 * length or baseline not > 0, a negative time, a serial without an end): DEPZ_E_INVALID_ARGUMENT (details: field).
 * On x86-64 the library needs AVX2, FMA and BMI2 (x86-64-v3: Intel since 2013, AMD since 2015); a processor
 * without them: DEPZ_E_UNSUPPORTED_PLATFORM, details.reason "cpu_features". */
DEPZ_SLAM_API depz_status depz_slam_create(const depz_slam_lens_t *lens, depz_slam **out);

/* Ends the path and frees it. NULL: nothing. */
DEPZ_SLAM_API void depz_slam_release(depz_slam *slam);

/* The next pair, and the pose it gives. The map is carried on after the call, on the object's own
 * threads; it may still refine this pose, depz_slam_path has the refined one. */
DEPZ_SLAM_API depz_status depz_slam_feed(depz_slam *slam, const depz_slam_frame_t *frame, depz_slam_result_t *out);

/* Starts to prepare the pair the next depz_slam_feed will get, while this one is still being worked on.
 * Only faster: the answer is the same without it. */
DEPZ_SLAM_API depz_status depz_slam_prepare(depz_slam *slam, const uint8_t *left, const uint8_t *right);

/* The points of the last frame, by index. i >= the count: DEPZ_E_INVALID_ARGUMENT. */
DEPZ_SLAM_API depz_status depz_slam_points_count(const depz_slam *slam, size_t *out);
DEPZ_SLAM_API depz_status depz_slam_points_at(const depz_slam *slam, size_t i, depz_slam_point_t *out);

/* Every pose since the first frame, with the map's corrections. Into the caller's buffer of cap poses
 * (16 doubles each); *count (may be NULL): how many there are. A buffer that is too small:
 * DEPZ_E_INVALID_ARGUMENT, *count set, nothing written. */
DEPZ_SLAM_API depz_status depz_slam_path(depz_slam *slam, double *camera_from_world, size_t cap, size_t *count);

/* The same path as the tracking alone went, without the corrections of recognised places. */
DEPZ_SLAM_API depz_status depz_slam_tracked_path(depz_slam *slam, double *camera_from_world, size_t cap,
                                                 size_t *count);

/* The last few poses, oldest first, smoothed for the eye. For anything computed: the poses of
 * depz_slam_feed and depz_slam_path. */
DEPZ_SLAM_API depz_status depz_slam_smooth_path(depz_slam *slam, double *camera_from_world, size_t cap,
                                                size_t *count);

/* Loads a map, before the first pair (after it: DEPZ_E_INVALID_STATE). *places (may be NULL): how many
 * places it has. Details: reason.
 *   DEPZ_E_IO_ERROR              the file is not there or cannot be read
 *   DEPZ_E_INVALID_DATA          "not_a_map", "damaged"
 *   DEPZ_E_UNSUPPORTED_VERSION   "newer_version": of a later library
 *   DEPZ_E_INVALID_ARGUMENT      "other_camera", "other_lens" */
DEPZ_SLAM_API depz_status depz_slam_load_map(depz_slam *slam, const char *path, int32_t *places);

/* Saves the map. While a loaded map is not recognised only the new walk is saved, and not over the file the
 * map was loaded from: DEPZ_E_INVALID_STATE, reason "not_recognised", the file stays. Save under another
 * name; a program that wants to replace the old map deletes its file first.
 * A failure (DEPZ_E_IO_ERROR) leaves the file that was there as it was. No place yet: DEPZ_E_INVALID_STATE,
 * reason "empty", or "no_depth" when the two eyes found no common points (DEPZ_SLAM_NO_DEPTH). */
DEPZ_SLAM_API depz_status depz_slam_save_map(depz_slam *slam, const char *path);

/* 1 once the camera recognised the loaded map (also with none loaded). Until then the poses are in the
 * first frame's axes, from then on in the map's. */
DEPZ_SLAM_API depz_status depz_slam_is_settled(const depz_slam *slam, int32_t *out);

/* Waits until the map has worked through every pair it was given: for recordings, where the answer must
 * not depend on the machine's speed. A live camera does not wait. */
DEPZ_SLAM_API depz_status depz_slam_wait(depz_slam *slam);

/* ==== The session: SLAM on a camera or a recording ========================= */

/* A walk with one source: takes every frame the source reads, rectifies it on a thread of its own and
 * keeps the pose, the path and the map ready to be asked for. It runs beside a pipeline on the same
 * source, with depth or without, and changes nothing there: the source's capture thread hands each frame
 * over and never waits.
 *
 *     depz_slam_session_create(source, NULL, &session);   // the source may be opened before or after
 *     ... depz_slam_session_status(session, &status);     // as often as the program likes
 *     depz_slam_session_stop(session);                    // the path and the map stay readable
 *     depz_slam_session_save_map(session, "home.map");
 *     depz_slam_session_release(session);
 *
 * One session is one walk: a new walk is a new session (with map_path it goes on in a saved map).
 * Threads: every function but release may be called from any thread at any time. None waits for longer
 * than the frame being worked on, but stop, feed and save_map. */
typedef struct depz_slam_session depz_slam_session;

typedef struct {
  uint32_t struct_size;
  const char *map_path;      /* UTF-8, copied; a saved map to go on in. NULL (default): a new one */
  const depz_calibration *calibration;  /* what to rectify with (borrowed for the call); NULL (default): a live
                                camera's own with the correction stored in it (depz_camera_corrected_calibration),
                                any other source's active one. A running pipeline's
                                (depz_pipeline_calibration) has its latest correction. It stays the same for the
                                whole session */
} depz_slam_session_options_t;
static inline void depz_slam_session_options_init(depz_slam_session_options_t *o) {
  memset(o, 0, sizeof *o);
  o->struct_size = (uint32_t)sizeof *o;
  o->map_path = NULL;
  o->calibration = NULL;
}

/* Starts a session on a source and keeps a reference to it. opt NULL: the defaults.
 *   DEPZ_E_UNSUPPORTED_PLATFORM   the processor (depz_slam_create)
 *   what depz_slam_load_map gives   the map cannot be opened
 *   DEPZ_E_MODEL_NEEDS_STEREO     one eye only
 *   DEPZ_E_NO_CALIBRATION         neither the source nor opt has one
 * What is only known once the source is open (its camera, its frame size) is checked at the first frame:
 * the session then ends, and depz_slam_session_check gives the same status. A frame that does not decode is
 * left out (frames_skipped, before the first answer frames_at_start). */
DEPZ_SLAM_API depz_status depz_slam_session_create(depz_source *source, const depz_slam_session_options_t *opt,
                                                   depz_slam_session **out);

/* Takes no more frames and waits until those it has are worked through. Everything can still be read and
 * saved. A second stop: nothing. */
DEPZ_SLAM_API depz_status depz_slam_session_stop(depz_slam_session *session);

/* Stops it and frees it. NULL: nothing. */
DEPZ_SLAM_API void depz_slam_session_release(depz_slam_session *session);

/* DEPZ_OK, or what ended the session by itself (state DEPZ_SLAM_FAILED): its status, with the message and
 * the details as the calling thread's last error. */
DEPZ_SLAM_API depz_status depz_slam_session_check(const depz_slam_session *session);

typedef int32_t depz_slam_state;
enum {
  DEPZ_SLAM_WAITING = 0,     /* no frame yet */
  DEPZ_SLAM_LOOKING = 1,     /* a map is loaded and its place not recognised yet: the poses are in the first
                                frame's axes, the map's points in the map's */
  DEPZ_SLAM_TRACKING = 2,    /* the pose is known */
  DEPZ_SLAM_LOST = 3,        /* too few points agree (dark, a plain wall, a jolt): the pose is a guess; never
                                at the first frame, where the walk's axes begin */
  DEPZ_SLAM_NO_DEPTH = 4,    /* for some seconds the two eyes have found no common points: a lens is covered, it is
                                too dark, the wall is bare, or things are nearer than nearest_m. The pose stands still and nothing
                                goes into the map. It ends by itself; the walk goes on from the same pose, and
                                recognising a place puts it right */
  DEPZ_SLAM_STOPPED = 5,     /* after depz_slam_session_stop */
  DEPZ_SLAM_FAILED = 6       /* ended by itself: depz_slam_session_check */
};

/* The last frame worked through, all of one moment. */
typedef struct {
  uint32_t struct_size;
  depz_slam_state state;
  int64_t pts_us;            /* the frame's, as in depz_frame_info: a pipeline's packet of the same frame has
                                the same; -1: no frame yet */
  int64_t time_ns;           /* the middle of its exposure (depz_frame_timing), host clock; pts_us * 1000
                                for a frame without timing */
  double camera_from_world[16];  /* before the first frame: the identity */
  int32_t agreed_points;
  int64_t path_count;        /* poses in the path */
  int64_t path_version;      /* grows when earlier poses moved (a place was recognised): read the whole path
                                again. The same: only the poses from the last count on are new */
  int64_t map_points_count;
  int64_t map_version;       /* grows when the map's points changed: read them again */
  int64_t frames_taken;      /* worked through */
  int64_t frames_skipped;    /* left out since the first answer because this computer is not fast enough for
                                all of them */
  double frame_ms;           /* the time one frame takes, smoothed: decoding, rectifying and the pose */
  double nearest_m;          /* nearer than this the two eyes of this camera find no distance; 0: no frame yet */
  int64_t frames_at_start;   /* passed while the session was starting, before its first answer (it makes its
                                tables then, up to some seconds): not in frames_skipped, no sign of a slow
                                computer. 0 for a recording: it waits for that answer, 30 s at most */
} depz_slam_session_status_t;
DEPZ_SLAM_API depz_status depz_slam_session_status(const depz_slam_session *session,
                                                   depz_slam_session_status_t *out);

/* The rectified pair the session works on (its size, focal lengths and centre), to draw a point of the
 * world into the picture of depz_slam_session_view. Before the first frame: DEPZ_E_INVALID_STATE. */
DEPZ_SLAM_API depz_status depz_slam_session_lens(const depz_slam_session *session, depz_slam_lens_t *out);

typedef int32_t depz_slam_path_kind;
enum {
  DEPZ_SLAM_PATH_CORRECTED = 0,  /* with the map's corrections: the one to use */
  DEPZ_SLAM_PATH_TRACKED = 1     /* as the tracking alone went */
};

/* The path from pose number first on: camera_from_world (16 doubles each) and the frames' times (NULL: not
 * wanted), up to cap poses. *count: how many were written; fewer than cap: that was the end. first beyond
 * the end: 0. */
DEPZ_SLAM_API depz_status depz_slam_session_path(const depz_slam_session *session, depz_slam_path_kind kind,
                                                 size_t first, double *camera_from_world, int64_t *times_ns,
                                                 size_t cap, size_t *count);

/* The map's points, x y z in metres (3 floats each), a loaded map's too, up to cap points. *count: how many
 * were written. The world is the map's: the first frame's axes, or the loaded map's. */
DEPZ_SLAM_API depz_status depz_slam_session_map_points(const depz_slam_session *session, float *xyz, size_t cap,
                                                       size_t *count);

/* The last frame's left picture as the session saw it (grey, the lens's width x height, rows without gaps)
 * and the points followed in it: both of one frame, its pts_us in *pts_us (may be NULL). A point is
 * 4 floats: x, y (px), its depth in metres (0: rejected) and how many eyes see it (0: rejected, 1, 2).
 * Either buffer may be NULL with its cap 0: not wanted. A picture buffer that is too small:
 * DEPZ_E_INVALID_ARGUMENT. *points_count: how many points were written, up to points_cap. Before the first
 * frame: DEPZ_E_INVALID_STATE. */
DEPZ_SLAM_API depz_status depz_slam_session_view(const depz_slam_session *session, uint8_t *grey, size_t grey_cap,
                                                 float *points, size_t points_cap, size_t *points_count,
                                                 int64_t *pts_us);

/* Saves the map, during the walk or after stop. See depz_slam_save_map. */
DEPZ_SLAM_API depz_status depz_slam_session_save_map(depz_slam_session *session, const char *path);

/* One raw frame by hand, for a source that hands out none by itself (depz_source_add_fanout's *fans_out 0:
 * a recording read with DEPZ_REPLAY_EVERY_FRAME, a program's own source): what depz_source_grab gave, in
 * order. Works through it on the calling thread and waits for the map, so the answer does not depend on the
 * computer's speed. On a source that does hand out its frames: DEPZ_E_INVALID_STATE. */
DEPZ_SLAM_API depz_status depz_slam_session_feed(depz_slam_session *session, depz_frame *frame);

#ifdef __cplusplus
}
#endif

#endif /* DEPZ_SLAM_H */
