/* SPDX-License-Identifier: Apache-2.0 */
/* GENERATED: a copy of contracts/sdk/include/depz/base/callbacks.h written by scripts/export_contracts.py. Change the contract, not this copy. */
/* DEPZ Camera SDK - C API, the base module (libdepz): Callbacks.
 * A part of depz/depz.h, which includes the parts in order: include
 * <depz/depz.h>, not this file. */
#ifndef DEPZ_DEPZ_H
#error "include <depz/depz.h>, not its parts"
#endif /* a part of depz/depz.h */
/* ==== Callbacks =========================================================== */

/* Progress of a blocking call. Called on the CALLER's thread, inside the
 * call. stage: a short code ("download", "build", "warmup"). done / total:
 * units of the stage (bytes for a download); total < 0 when unknown.
 * Return 0 to go on; any other value cancels the call (status
 * DEPZ_E_ABORTED). */
typedef int32_t (*depz_progress_fn)(void *user, const char *stage, int64_t done, int64_t total);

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

