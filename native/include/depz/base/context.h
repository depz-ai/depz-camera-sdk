/* SPDX-License-Identifier: Apache-2.0 */
/* GENERATED: a copy of contracts/sdk/include/depz/base/context.h written by scripts/export_contracts.py. Change the contract, not this copy. */
/* DEPZ Camera SDK - C API, the base module (libdepz): Context and configuration.
 * A part of depz/depz.h, which includes the parts in order: include
 * <depz/depz.h>, not this file. */
#ifndef DEPZ_DEPZ_H
#error "include <depz/depz.h>, not its parts"
#endif /* a part of depz/depz.h */
/* ==== Context and configuration =========================================== */

/* A switch: zero is never "off" by accident. */
typedef int32_t depz_switch;
enum { DEPZ_SWITCH_DEFAULT = 0, DEPZ_SWITCH_ON = 1, DEPZ_SWITCH_OFF = 2 };

/* Recalibration modes. */
typedef int32_t depz_recal_mode;
enum {
  DEPZ_RECAL_AUTO = 0,        /* continuous for a live camera, off for a recording */
  DEPZ_RECAL_OFF = 1,         /* keep the stored correction in force; change or store nothing;
                                 only watch (status misalignment, every few seconds) */
  DEPZ_RECAL_MANUAL = 2,      /* measure; correct only on depz_recal_trigger */
  DEPZ_RECAL_CONTINUOUS = 3   /* measure and correct */
};

/* How the SDK reaches cameras on Linux (other systems ignore it). Python:
 * Settings.linux_backend. */
typedef int32_t depz_linux_backend;
enum {
  DEPZ_LINUX_BACKEND_V4L2 = 0,  /* the uvcvideo driver's video nodes (the default) */
  DEPZ_LINUX_BACKEND_USBFS = 1  /* the USB device itself (/dev/bus/usb/BBB/DDD) with the SDK's
                                   own UVC code; read only: nothing is written into a camera,
                                   no stored correction is read or written */
};

/* The terms of a correction (bits). */
enum {
  DEPZ_TERM_PITCH = 1, DEPZ_TERM_ROLL = 2, DEPZ_TERM_YAW = 4, DEPZ_TERM_TY = 8
};

/* What depz_progress_print shows (callbacks.h). */
typedef int32_t depz_progress_mode;
enum {
  DEPZ_PROGRESS_MODE_AUTO = 0,        /* on a terminal: one line, written over */
  DEPZ_PROGRESS_MODE_OFF = 1,         /* nothing */
  DEPZ_PROGRESS_MODE_PLAIN = 2,       /* whole lines, one every 10 s, terminal or not */
  DEPZ_PROGRESS_MODE_JSON = 3         /* every event as a line of JSON ("schema": "depz.start/1"), terminal
                                    or not; a step's going once a second */
};

/* Everything the base would otherwise take from the environment. The library
 * reads no DEPZ_* variable by itself: depz_config_from_env does, when asked.
 * The engines' settings are depz_inference_config_t (depz/inference.h). */
typedef struct {
  uint32_t struct_size;
  uint32_t api_version;          /* = DEPZ_API_VERSION the caller was built with */
  const char *cache_dir;         /* models, engine caches; NULL: the platform default */
  const char *data_dir;          /* what this computer keeps of the cameras: base calibrations
                                    (calibrations/) and corrections (corrections/), which may
                                    exist nowhere else; emptying the cache does not delete it;
                                    made absolute as cache_dir; NULL: $XDG_DATA_HOME/depz (absolute
                                    only), else .local/share/depz in the home folder;
                                    Library/Application Support/depz in it (macOS, iOS);
                                    %LOCALAPPDATA%\depz (Windows). An Android app gives its files
                                    folder: a process there has no home folder */
  depz_switch calibration_web;   /* use the calibration website; DEPZ_SWITCH_OFF: nothing is read
                                    from it or sent to it, neither a base calibration nor a
                                    correction; default on (DEPZ_CALIBRATION_WEB) */
  const char *calibration_web_url; /* its address (http or https); NULL: https://depz.ai; empty or
                                    not such an address: DEPZ_E_INVALID_ARGUMENT, also while the
                                    switch is off (DEPZ_CALIBRATION_WEB_URL) */
  double calibration_web_timeout_s; /* the longest one request to it takes, all of it (the name
                                    lookup, the connection, the answer), and the longest one
                                    depz_scan_cameras or depz_find_camera waits for it; above 0;
                                    default 2 (DEPZ_CALIBRATION_WEB_TIMEOUT_S) */
  depz_switch calibration_cache; /* keep a base calibration that came from the camera's first
                                    pictures or the website on this computer (data folder, calibrations/)
                                    and read it there; default on (DEPZ_CALIBRATION_CACHE) */
  depz_switch correction_local_copy; /* keep the camera's correction on this computer too (data
                                    folder, corrections/), read when the camera holds none; default on
                                    (DEPZ_CORRECTION_LOCAL_COPY) */
  depz_switch correction_store;  /* read and write the correction in the camera; default on
                                    (DEPZ_CORRECTION_STORE) */
  depz_recal_mode recalibration; /* what DEPZ_RECAL_AUTO of a pipeline means; default
                                    DEPZ_RECAL_AUTO (DEPZ_RECALIBRATION) */
  uint32_t recalibration_held_terms; /* DEPZ_TERM_* bits auto-recalibration may not change
                                        by default; 0: none held (DEPZ_RECALIBRATION_TERMS) */
  depz_log_level log_level;      /* the least level handed to log; default DEPZ_LOG_WARNING */
  depz_log_fn log;               /* NULL: no log handler (silent) */
  void *log_user;
  /* Appended (struct_size). How the SDK reaches cameras on Linux; default
   * DEPZ_LINUX_BACKEND_V4L2 (DEPZ_LINUX_BACKEND: v4l2 / usbfs, any letter case;
   * empty: v4l2; another value: depz_config_from_env DEPZ_E_INVALID_ARGUMENT). */
  depz_linux_backend linux_backend;
  /* Time a live camera's frames by the camera's own clock (depz_frame_timing's time_source
   * "device_clock"); DEPZ_SWITCH_OFF: every frame by its arrival, with a larger uncertainty.
   * Default: on on Linux; on Windows and macOS, where the clock is read by command beside the
   * stream, on for some camera families only: on macOS for the Clarity, about 80 % of whose frames
   * have the camera's time, the others say "arrival" (docs/guide.md). DEPZ_CAMERA_CLOCK: off / none / 0:
   * off; empty: the default; anything else: on. */
  depz_switch camera_clock;
  /* How depz_progress_print shows the progress of this context's calls; default DEPZ_PROGRESS_MODE_AUTO
   * (DEPZ_PROGRESS: auto / off / plain / json, any letter case; none / 0: off; empty: auto; another
   * value: depz_config_from_env DEPZ_E_INVALID_ARGUMENT). */
  depz_progress_mode progress;
} depz_config_t;

/* Sets struct_size, api_version and every default. Inline, as every *_init:
 * compiled into the program with the program's sizeof (c_api.md section 3). */
static inline void depz_config_init(depz_config_t *cfg) {
  memset(cfg, 0, sizeof *cfg);
  cfg->struct_size = (uint32_t)sizeof *cfg;
  cfg->api_version = DEPZ_API_VERSION;
  cfg->calibration_web_timeout_s = 2.0;
  cfg->correction_store = DEPZ_SWITCH_DEFAULT;
  cfg->recalibration = DEPZ_RECAL_AUTO;
  cfg->log_level = DEPZ_LOG_WARNING;
}

/* Overwrites the fields of *inout whose DEPZ_* variable is set (contracts/
 * settings.json). DEPZ_E_INVALID_ARGUMENT, *inout as it was: a value the field refuses, or
 * DEPZ_CALIBRATION_API set to anything (removed in 0.8: DEPZ_CALIBRATION_WEB and
 * DEPZ_CALIBRATION_WEB_URL). Strings it sets point into the process environment or into
 * static storage of the library: valid until the context is created. */
DEPZ_API depz_status depz_config_from_env(depz_config_t *inout);

typedef struct depz_context depz_context;

/* cfg->api_version above the library's DEPZ_API_VERSION:
 * DEPZ_E_UNSUPPORTED_VERSION. The context copies cfg. cfg NULL: the defaults of
 * depz_config_init. A NULL config ignores the environment; use depz_config_from_env
 * to honour DEPZ_*. */
DEPZ_API depz_status depz_context_create(const depz_config_t *cfg, depz_context **out);
/* Gives the caller's hold on the context back. What was made from it (cameras, pipelines) and a
 * depz_camera_event_wait under way keep it, and may still call the config's log: log and log_user
 * must live until the last of them is gone, not only until this returns. */
DEPZ_API void depz_context_release(depz_context *ctx);

/* Who is told what this context's blocking calls do (callbacks.h): depz_model_download,
 * depz_inference_create, depz_pipeline_start when the call is given no function of its own, and the
 * first depz_pipeline_get or depz_pipeline_wait_photo of a pipeline (DEPZ_PROGRESS_STEP_PICTURE, until its
 * first frame; a cancel ends that call with DEPZ_E_ABORTED, the pipeline runs on; no event of that
 * pipeline comes after). With depz_progress_print there is none for a pipeline whose start was given a
 * function that heard of its steps and did not call depz_progress_print with this context itself: that
 * program shows them in its own way. fn NULL: nobody. A call under way keeps the function it began with: user must live until those
 * calls have returned. depz_progress_print when nothing would be shown (its mode, no terminal) is the
 * same as NULL and costs nothing. */
DEPZ_API depz_status depz_context_set_progress(depz_context *ctx, depz_progress_event_fn fn, void *user);

/* The context's cache root (models: <root>/models; the engines' caches), resolved
 * when the context was made as the reference's get_cache_dir: cache_dir made
 * absolute (~ expanded, against the working directory then), else the
 * platform's per-user cache folder: $XDG_CACHE_HOME/depz (absolute only), else
 * .cache/depz in the home folder; Library/Caches/depz in it (macOS);
 * %LOCALAPPDATA%\depz\Cache, else AppData\Local\depz\Cache in it (Windows). Text rule (buf, cap, needed). Nothing is
 * created. Python: depz_camera_sdk.cache_dir.get_cache_dir. */
DEPZ_API depz_status depz_context_cache_dir(const depz_context *ctx, char *buf, size_t cap, size_t *needed);

/* The host clock FrameTiming is on (ns). Python: host_clock_ns(). */
DEPZ_API int64_t depz_host_clock_ns(void);

/* The single-board computer this is (contracts/boards.json: the first entry
 * whose match hits - a file that exists, a text in /proc/device-tree/model or
 * in /proc/device-tree/compatible) and the recalibration profile it runs by
 * default (the entry's recalibration_profile; normal without one). Read when
 * asked; never fails but for a bad out. Python: system_info().board,
 * .recalibration_profile; RecalibrationConfig.profile's default. */
typedef int32_t depz_recal_profile;
typedef struct {
  uint32_t struct_size;
  char board[24];                /* the entry's id ("rpi4", "rk3588", "jetson"); "" for none */
  depz_recal_profile recalibration_profile;  /* DEPZ_PROFILE_NORMAL or _LIGHT */
} depz_board_info_t;
DEPZ_API depz_status depz_board_info(depz_board_info_t *out);

