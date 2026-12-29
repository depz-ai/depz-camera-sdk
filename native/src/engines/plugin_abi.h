/* SPDX-License-Identifier: Apache-2.0 */
/* The interface between libdepz_inference and an engine plugin
 * (libdepz_engine_<kind>: onnx, tensorrt, openvino, rknn, mnn, litert). The plugins
 * are the SDK's own and ship with it (<libdir>/depz-engines/); this header is
 * internal and not installed. A plugin exports exactly the symbols below
 * (its export map: depz_engine_plugin_*), links no vendor runtime (but mnn: the manifest's plugin_links_runtime), and
 * reaches its runtime only through the absolute paths the host gives it.
 *
 * libdepz_inference refuses a plugin whose ABI or SDK version is not its
 * own: the engine is unavailable and the details name both. */
#ifndef DEPZ_ENGINE_PLUGIN_ABI_H
#define DEPZ_ENGINE_PLUGIN_ABI_H

#include <depz/inference.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Changes whenever anything of this header changes incompatibly (2: take_log in place of
 * take_warning, 0.4.0). */
#define DEPZ_ENGINE_PLUGIN_ABI 2

/* What the host found for the plugin: its runtime (a component). */
typedef struct {
  uint32_t struct_size;
  const char *kind;              /* "onnx" */
  const char *runtime_dir;       /* absolute: the component's folder */
  const char *runtime_library;   /* absolute: the library the plugin loads (already preloaded) */
  const char *runtime_version;   /* as read from the library's file: "1.26.0" */
  const char *runtime_min;       /* the manifest's runtime_versions.min: "1.19.0" */
} depz_engine_plugin_host_t;

/* What a plugin exports. */
typedef depz_status (*depz_engine_plugin_init_fn)(const depz_engine_plugin_host_t *host, char *version_out,
                                                  size_t version_cap);
typedef depz_status (*depz_engine_plugin_engine_fn)(const char *slug, depz_engine_vtable_t *vt);
typedef depz_status (*depz_engine_plugin_host_check_fn)(const char *slug, char *reason_out, size_t reason_cap);
typedef size_t (*depz_engine_plugin_take_log_fn)(depz_log_level *level_out, char *out, size_t cap);
/* What the host is told before a long build; nonzero: cancel it. */
typedef int32_t (*depz_engine_plugin_build_fn)(void *user);
typedef void (*depz_engine_plugin_on_build_fn)(depz_engine_plugin_build_fn fn, void *user);

#if defined(DEPZ_BUILDING_ENGINE_PLUGIN)
#define DEPZ_ENGINE_PLUGIN_API DEPZ_EXPORT_SYMBOL
/* DEPZ_ENGINE_PLUGIN_ABI: the interface it was built for. */
DEPZ_ENGINE_PLUGIN_API extern const int32_t depz_engine_plugin_abi;
/* DEPZ_VERSION_STRING: the SDK it was built with. */
DEPZ_ENGINE_PLUGIN_API extern const char depz_engine_plugin_sdk_version[];
/* Loads the runtime (by host->runtime_library), checks its API (the
 * "usable" level of the runtime; a device check is the engine's open). The
 * runtime's own version string into version_out. Unavailable: a status with
 * the thread's last error (depz_error_set) saying why. Called once. */
DEPZ_ENGINE_PLUGIN_API depz_status depz_engine_plugin_init(const depz_engine_plugin_host_t *host, char *version_out,
                                                           size_t version_cap);
/* The vtable of one of the plugin's engines ("onnx-cpu"), after init. */
DEPZ_ENGINE_PLUGIN_API depz_status depz_engine_plugin_engine(const char *slug, depz_engine_vtable_t *vt);
/* Optional (a plugin may leave it out): whether this host can have
 * the engine's device at all, from files only - the "installed" level of
 * depz_describe_engines, before init: no runtime loaded, no device opened (sysfs,
 * a driver's files). DEPZ_E_UNAVAILABLE with the reason for people (naming the
 * missing driver) in reason_out; DEPZ_OK when nothing is known to be missing. */
DEPZ_ENGINE_PLUGIN_API depz_status depz_engine_plugin_host_check(const char *slug, char *reason_out, size_t reason_cap);
/* Optional: the next record the plugin noted on the calling thread since the last call - one
 * English line for the log and its level (DEPZ_LOG_DEBUG ... DEPZ_LOG_ERROR) - copied into out
 * (cap bytes, NUL-terminated, cut short when longer) and *level_out. Returns its length, 0 when
 * none is left. A plugin has no context to log through: the host takes them after an open and
 * logs each at its level on the engine kind's channel when it has a context
 * (depz_build_inference). The tensorrt plugin: WARNING, a timing cache TensorRT refused (as
 * the reference's engine logs it); the openvino plugin: DEBUG, the devices OpenVINO compiled
 * the model for (EXECUTION_DEVICES: the placement's evidence). */
DEPZ_ENGINE_PLUGIN_API size_t depz_engine_plugin_take_log(depz_log_level *level_out, char *out, size_t cap);
/* Optional: fn is called once by an open on the calling thread that has to build the model for
 * minutes (the tensorrt plugin without a cached plan), before it builds; when fn returns nonzero
 * the open fails with DEPZ_E_ABORTED. fn NULL: none. The host sets it before the open and takes
 * it back after. */
DEPZ_ENGINE_PLUGIN_API void depz_engine_plugin_on_build(depz_engine_plugin_build_fn fn, void *user);
#endif

#ifdef __cplusplus
}
#endif

#endif /* DEPZ_ENGINE_PLUGIN_ABI_H */
