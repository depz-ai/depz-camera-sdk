// SPDX-License-Identifier: Apache-2.0
//
// The library's log records (c_api.md section 7, "Logs"): handed to the
// context's handler (depz_config_t.log), those at or above its log_level. A
// context without a handler is silent: the library never writes to stderr or a
// file. `logger` is the reference module that logs the same event and `msg` one
// English line for logs; the events, their loggers and levels are
// contracts/sdk/log_events.json.
//
// Rules for a caller: never hold a lock the handler could need (the handler
// must not call into the SDK, but a host's logging may block), never log per
// frame (a state change, a failure that ends something, a milestone). Thread-
// safe: the handler is the program's and may be called from any thread.
//
// Internal: never installed; the closed part includes it too.
#pragma once

#include <depz/depz.h>

#include <string>

#include "common/context.hpp"

namespace depz::detail {

// The logger names (the reference's modules), one place.
namespace loggers {
inline constexpr const char *camera_source = "depz_camera_sdk.sources.camera_source";
inline constexpr const char *camera_info = "depz_camera_sdk.cameras.camera_info";  // the scan (scan_cameras, find_camera)
inline constexpr const char *app_devices = "depz_camera_sdk.cameras.app_devices";  // the cameras a program hands over
inline constexpr const char *flash_read = "depz_camera_sdk.cameras._flash_read";  // DEBUG: a page read again
inline constexpr const char *first_frames = "depz_camera_sdk.sources.first_frames";  // a calibration in the first pictures
inline constexpr const char *mkv_source = "depz_camera_sdk.sources.mkv_source";
inline constexpr const char *darwin = "depz_camera_sdk.platform.darwin";  // macOS: the camera's controls
inline constexpr const char *wide_angle = "depz_camera_sdk.calibration.wide_angle";
inline constexpr const char *opencv_basic = "depz_camera_sdk.calibration.opencv_basic";
inline constexpr const char *pipeline = "depz_camera_sdk.pipeline.pipeline";
inline constexpr const char *recalibration = "depz_camera_sdk.recalibration.controller";
inline constexpr const char *correction_store = "depz_camera_sdk.cameras.correction_store";
inline constexpr const char *model_file = "depz_camera_sdk_inference.model_file";
inline constexpr const char *depth_stage = "depz_camera_sdk_depth.stage";  // the depth stage (depth-no-intrinsics)
// An engine's channel (engines/base.py: one per engine kind, the reference's engine module logs on it).
inline std::string engine(const std::string &kind) { return "depz_camera_sdk_inference.engines." + kind; }
}  // namespace loggers

// Whether a record of `level` reaches the handler (to skip building a message).
inline bool log_enabled(const depz_context *ctx, depz_log_level level) noexcept {
  return ctx != nullptr && ctx->config.log != nullptr && level >= ctx->config.log_level;
}

// One record. Never throws: a handler that throws (a C++ host) is ignored.
inline void log(const depz_context *ctx, depz_log_level level, const char *logger, const std::string &msg) noexcept {
  if (!log_enabled(ctx, level)) return;
  try {
    ctx->config.log(ctx->config.log_user, level, logger, msg.c_str());
  } catch (...) {
  }
}

}  // namespace depz::detail
