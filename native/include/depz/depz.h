/* SPDX-License-Identifier: Apache-2.0 */
/* GENERATED: a copy of contracts/sdk/include/depz/depz.h written by scripts/export_contracts.py. Change the contract, not this copy. */
/* DEPZ Camera SDK - C API, the base module (libdepz).
 *
 * This header is a contract: declarations only. The native SDK
 * (depz-camera-sdk-native, include/depz/depz.h: a copy written by
 * scripts/export_contracts.py) implements it; the reference SDK (Python,
 * depz_camera_sdk) defines the behaviour. contracts/sdk/c_api.md states the
 * rules this header follows: naming, ABI and versions, ownership, threads,
 * errors, configuration, defaults, extensions.
 *
 * The C API has three headers, one per library (c_api.md section 1):
 *   depz/depz.h       libdepz            errors, context, cameras, calibration,
 *                                        frames, sources, the pipeline and its
 *                                        stages, controls, recalibration
 *   depz/inference.h  libdepz_inference  models, engines, inference
 *   depz/depth.h      libdepz_depth      the depth stage, region, depth
 * depz/depz.hpp is the header-only C++ wrapper over all three.
 *
 * ABI rules, in short:
 *  - Every object is an opaque handle. A handle keeps what it was made from
 *    alive (reference counts), so handles may be released in any order.
 *  - Every public struct starts with uint32_t struct_size. The caller sets it
 *    (sizeof of its own struct). The library reads and writes only the fields
 *    that struct_size covers. New fields are only ever appended.
 *  - Input structs are filled by their depz_*_init function first (it sets
 *    struct_size and the defaults). The *_init functions are static inline:
 *    they run with the program's sizeof, and no function of the library ever
 *    writes the library's sizeof into a program's struct. A field beyond the
 *    caller's struct_size takes its default. A struct_size too small to read,
 *    or an api_version above the library's: DEPZ_E_UNSUPPORTED_VERSION.
 *  - Enums are int32_t. Their values are append-only and never change.
 *  - Every function that can fail returns depz_status. Release functions
 *    return nothing and accept NULL.
 *  - Strings are UTF-8 and NUL-terminated. Strings inside structs are fixed
 *    arrays (nothing to free); a value longer than the array is truncated at
 *    a character boundary.
 *  - A double that is "not known" is NaN.
 *  - No C++ exception crosses this interface.
 *
 * Not in this API (see c_api.md, "Scope"): board calibration, firmware
 * update, calibration writers, recording migration and .cameramodel
 * converters (the Python-only package depz-camera-tools).
 */
#ifndef DEPZ_DEPZ_H
#define DEPZ_DEPZ_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Export of the functions: DEPZ_API (libdepz), DEPZ_INFERENCE_API
 * (libdepz_inference), DEPZ_DEPTH_API (libdepz_depth). A program defines none
 * of these. The build of a library defines DEPZ_BUILDING_DEPZ,
 * DEPZ_BUILDING_INFERENCE or DEPZ_BUILDING_DEPTH; DEPZ_STATIC: linked
 * statically (Windows: no import). */
#if defined(_WIN32) && !defined(DEPZ_STATIC)
#define DEPZ_EXPORT_SYMBOL __declspec(dllexport)
#define DEPZ_IMPORT_SYMBOL __declspec(dllimport)
#elif defined(__GNUC__) || defined(__clang__)
#define DEPZ_EXPORT_SYMBOL __attribute__((visibility("default")))
#define DEPZ_IMPORT_SYMBOL
#else
#define DEPZ_EXPORT_SYMBOL
#define DEPZ_IMPORT_SYMBOL
#endif
#ifndef DEPZ_API
#ifdef DEPZ_BUILDING_DEPZ
#define DEPZ_API DEPZ_EXPORT_SYMBOL
#else
#define DEPZ_API DEPZ_IMPORT_SYMBOL
#endif
#endif

/* Bumped only on an incompatible change of this interface (c_api.md). */
#define DEPZ_API_VERSION 1

#include "base/status.h"
#include "base/callbacks.h"
#include "base/context.h"
#include "base/cameras.h"
#include "base/camera_models.h"
#include "base/calibration.h"
#include "base/frames.h"
#include "base/sources.h"
#include "base/pipeline.h"
#include "base/recordings.h"
#include "base/replay.h"
#include "base/controls.h"
#include "base/view.h"
#include "base/canvas.h"
#include "base/recalibration.h"
#include "base/extensions.h"
#ifdef __cplusplus
}
#endif

#endif /* DEPZ_DEPZ_H */
