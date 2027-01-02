/* SPDX-License-Identifier: Apache-2.0 */
/* GENERATED: a copy of contracts/sdk/include/depz/base/callbacks.h written by scripts/export_contracts.py. Change the contract, not this copy. */
/* DEPZ Camera SDK - C API, the base module (libdepz): Callbacks.
 * A part of depz/depz.h, which includes the parts in order: include
 * <depz/depz.h>, not this file. */
#ifndef DEPZ_DEPZ_H
#error "include <depz/depz.h>, not its parts"
#endif /* a part of depz/depz.h */
/* ==== Callbacks =========================================================== */

/* ---- Progress of what takes time (contracts/sdk/progress.json: the words and the rules). ----
 * What a start or an install does now, as events. The steps come in this order; one that is not
 * needed (a cached model's download, a recording's camera) is not told. */
typedef int32_t depz_progress_step;
enum {
  DEPZ_PROGRESS_STEP_CAMERA = 0,      /* depz_pipeline_start opens the source; name: the camera's serial */
  DEPZ_PROGRESS_STEP_DOWNLOAD = 1,    /* a model's files; name: the file */
  DEPZ_PROGRESS_STEP_PREPARE = 2,     /* the model on its engine; name: the engine's slug */
  DEPZ_PROGRESS_STEP_PICTURE = 3,     /* waiting for a pipeline's first frame */
  DEPZ_PROGRESS_STEP_ENGINES = 4      /* an engine pack's files; name: the component */
};
typedef int32_t depz_progress_state;
enum {
  DEPZ_PROGRESS_BEGIN = 0,
  DEPZ_PROGRESS_GOING = 1,       /* at least once a second until the step is over */
  DEPZ_PROGRESS_END = 2,         /* the step did what it is for */
  DEPZ_PROGRESS_STOPPED = 3      /* it did not: it failed, and the call says why (or goes on with
                                    another engine: the next step begins). Not told to the function
                                    that cancelled it */
};
/* What the step is doing, when that is not its plain work. */
typedef int32_t depz_progress_detail;
enum {
  DEPZ_PROGRESS_DETAIL_NONE = 0,
  DEPZ_PROGRESS_DETAIL_WAITING_FOR_OTHER = 1,  /* another program downloads or installs the same */
  DEPZ_PROGRESS_DETAIL_CHECKING = 2,    /* the size and the hash of what is there */
  DEPZ_PROGRESS_DETAIL_UNPACKING = 3,
  DEPZ_PROGRESS_DETAIL_BUILDING = 4,    /* TensorRT makes the model's plan: minutes, once per model, size and GPU */
  DEPZ_PROGRESS_DETAIL_WARMUP = 5,      /* the engine's first run, in depz_pipeline_start */
  DEPZ_PROGRESS_DETAIL_STARTING_AGAIN = 6  /* the camera: one eye sent no picture, its stream is started again */
};
/* A number that is not known is -1. Nothing in it is a guess: seconds_left is what is left of the
 * bytes at the speed of the last seconds; the other steps have what they took before (earlier_s),
 * which is no promise. */
typedef struct {
  uint32_t struct_size;
  depz_progress_step step;
  depz_progress_state state;
  depz_progress_detail detail;
  const char *name;              /* UTF-8, never NULL ("" when there is none); valid during the call */
  int32_t item, items;           /* which of how many files this is about, from 1; 1 and 1 for one thing */
  int64_t done, total;           /* bytes of this file */
  double bytes_per_s;            /* over the last 5 seconds; known after 3 seconds of bytes */
  double seconds_left;           /* only while bytes arrive */
  double quiet_s;                /* how long no byte has come, while some are awaited */
  double elapsed_s;              /* since the step began */
  double earlier_s;              /* PREPARE: how long the same took here before (engine, model, built or not) */
  int32_t earlier_other_model;   /* 1: earlier_s is another model's on this engine, this one was never prepared here */
} depz_progress_event_t;

/* Called on the thread of the blocking call, inside it, never from another one: at every begin,
 * change of the detail or the file, end, and up to 5 times a second between them. Return 0 to go on;
 * any other value cancels the call (DEPZ_E_ABORTED), and that call does not call the function again. It
 * must not throw a C++ exception (as no callback here; depz.hpp's wrappers catch the program's).
 * What it returns at DEPZ_PROGRESS_END and DEPZ_PROGRESS_STOPPED is not looked at: that work is over.
 * Every step asks at least once a second, whatever it waits for (but not while a program's own source
 * opens: that runs on the caller's thread).
 * Who gets the events of a call: the function given to the call, else the context's
 * (depz_context_set_progress). With neither the call works on its own thread alone and asks nobody. */
typedef int32_t (*depz_progress_event_fn)(void *user, const depz_progress_event_t *event);

/* Shows the events to a person on standard error; a depz_progress_event_fn. user: the depz_context
 * whose depz_config_t.progress says how, or NULL (as DEPZ_PROGRESS_MODE_AUTO). Always returns 0. The library
 * calls it only where a program gives it, so a program without it prints nothing:
 *   depz_context_set_progress(ctx, depz_progress_print, ctx);
 * DEPZ_PROGRESS_MODE_AUTO: one line of a terminal, written over at most 5 times a second, for a step that takes
 * more than a second; a terminal that cannot (TERM=dumb): as DEPZ_PROGRESS_MODE_PLAIN; standard error is no
 * terminal: nothing. event NULL: ends the line that stands in the terminal, if one does. For a function that shows
 * the events with it and cancels by itself: no event comes after that, and the next text belongs on a line of its own. */
DEPZ_API int32_t depz_progress_print(void *user, const depz_progress_event_t *event);

/* Log levels: the values of Python's logging. */
typedef int32_t depz_log_level;
enum { DEPZ_LOG_DEBUG = 10, DEPZ_LOG_INFO = 20, DEPZ_LOG_WARNING = 30, DEPZ_LOG_ERROR = 40 };

/* The log handler: the ONLY callback that may come from any thread, also
 * from the SDK's own threads. It must be thread-safe and must not call back
 * into the SDK. It gets the records at or above the context's log_level (a
 * NULL handler: the library is silent; it never writes to stderr or a file).
 * logger: the reference's module path ("depz_camera_sdk.sources.camera_source",
 * "depz_camera_sdk_inference.engines.onnx", ...: contracts/sdk/c_api.md
 * section 7), so a host files them as it files the reference's; msg: one
 * English line for logs, never for people. Both strings are valid only
 * during the call. */
typedef void (*depz_log_fn)(void *user, depz_log_level level, const char *logger, const char *msg);

