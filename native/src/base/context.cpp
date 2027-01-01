// SPDX-License-Identifier: Apache-2.0
//
// The configuration and the context (c_api.md section 7), the host clock, the board.
#include <depz/depz.h>

#include <cstddef>
#include <cstdlib>
#include <ctime>

#if defined(_WIN32)
#include <opencv2/core/utility.hpp>
#endif

#include "base/objects.hpp"
#include "base/progress_print.hpp"
#include "base/settings.hpp"
#include "cameras/boards.hpp"
#include "common/abi.hpp"
#include "common/cache_root.hpp"
#include "common/closed.hpp"
#include "timing/host_clock.hpp"
#include "common/u8path.hpp"

using depz::detail::fail;
using depz::detail::guarded;

namespace {

depz_recal_profile profile_code(const std::string &name) {
  return name == "light" ? DEPZ_PROFILE_LIGHT : DEPZ_PROFILE_NORMAL;
}

}  // namespace

depz_recal_profile depz_default_recal_profile() {
  return profile_code(depz::cameras::board_recalibration_profile(depz::cameras::this_board()));
}

extern "C" {

DEPZ_API depz_status depz_config_from_env(depz_config_t *inout) {
  return guarded([&]() -> depz_status {
    if (inout == nullptr) return depz::detail::null_argument("inout");
    if (inout->struct_size < offsetof(depz_config_t, api_version) + sizeof(uint32_t))
      return fail(DEPZ_E_UNSUPPORTED_VERSION, "inout->struct_size is too small (depz_config_init)");
    // Read whole, changed, written back: only the bytes the caller's struct_size covers.
    depz_config_t c = depz::detail::read_in(inout, depz_config_init);
    const depz_status s = depz::settings::from_env(c, [](const char *name) -> const char * { return depz::u8::getenv(name); });
    if (s != DEPZ_OK) return s;
    depz::detail::write_out(inout, c);
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_context_create(const depz_config_t *cfg, depz_context **out) {
  return guarded([&]() -> depz_status {
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
#if defined(_WIN32)
    // The Windows C runtime holds a lock while a program's exit handlers run, and a static object made for the
    // first time needs it (its atexit). A program that stopped its pipeline in such a handler waited for ever, now
    // and then: the recalibration's thread was at OpenCV's first look at its threads. So that is done here. It cures
    // this one object, not every one a thread may first need during the exit.
    (void)cv::getNumThreads();
#endif
    if (cfg != nullptr && cfg->struct_size < offsetof(depz_config_t, api_version) + sizeof(uint32_t))
      return fail(DEPZ_E_UNSUPPORTED_VERSION, "cfg->struct_size is too small (depz_config_init)");
    depz_config_t c = depz::detail::read_in(cfg, depz_config_init);
    if (c.api_version > DEPZ_API_VERSION) {
      return fail(DEPZ_E_UNSUPPORTED_VERSION, "the program was built for a newer API than this library's",
                  "{\"api_version\": " + std::to_string(c.api_version) +
                      ", \"library_api_version\": " + std::to_string(DEPZ_API_VERSION) + "}");
    }
    if (c.correction_store < DEPZ_SWITCH_DEFAULT || c.correction_store > DEPZ_SWITCH_OFF)
      return fail(DEPZ_E_INVALID_ARGUMENT, "correction_store is not a depz_switch");
    if (c.calibration_web < DEPZ_SWITCH_DEFAULT || c.calibration_web > DEPZ_SWITCH_OFF)
      return fail(DEPZ_E_INVALID_ARGUMENT, "calibration_web is not a depz_switch");
    if (c.calibration_cache < DEPZ_SWITCH_DEFAULT || c.calibration_cache > DEPZ_SWITCH_OFF)
      return fail(DEPZ_E_INVALID_ARGUMENT, "calibration_cache is not a depz_switch");
    if (c.correction_local_copy < DEPZ_SWITCH_DEFAULT || c.correction_local_copy > DEPZ_SWITCH_OFF)
      return fail(DEPZ_E_INVALID_ARGUMENT, "correction_local_copy is not a depz_switch");
    const std::string web_url(depz::settings::strip(c.calibration_web_url ? c.calibration_web_url : "https://depz.ai"));
    if (!depz::settings::is_web_address(web_url)) return depz::settings::refuse_web_address(c.calibration_web_url);
    if (!depz::settings::is_web_timeout(c.calibration_web_timeout_s))
      return depz::settings::refuse_web_timeout(std::to_string(c.calibration_web_timeout_s));
    if (c.recalibration < DEPZ_RECAL_AUTO || c.recalibration > DEPZ_RECAL_CONTINUOUS)
      return fail(DEPZ_E_INVALID_ARGUMENT, "recalibration is not a depz_recal_mode");
    if (c.linux_backend < DEPZ_LINUX_BACKEND_V4L2 || c.linux_backend > DEPZ_LINUX_BACKEND_USBFS)
      return fail(DEPZ_E_INVALID_ARGUMENT, "linux_backend is not a depz_linux_backend");
    if (c.camera_clock < DEPZ_SWITCH_DEFAULT || c.camera_clock > DEPZ_SWITCH_OFF)
      return fail(DEPZ_E_INVALID_ARGUMENT, "camera_clock is not a depz_switch");
    if (c.progress < DEPZ_PROGRESS_MODE_AUTO || c.progress > DEPZ_PROGRESS_MODE_JSON)
      return fail(DEPZ_E_INVALID_ARGUMENT, "progress is not a depz_progress_mode");
    (void)depz::closed::base_hooks();  // filled now: the closed part adds its camera link (platform/camera_link.hpp)
    auto *ctx = new depz_context();
    ctx->config = c;  // the context copies the strings
    ctx->cache_dir = depz::detail::text_or(c.cache_dir, "");
    ctx->data_dir = depz::detail::text_or(c.data_dir, "");
    ctx->calibration_web_url = web_url;
    ctx->cache_root = depz::cache::cache_root_now(c.cache_dir);
    ctx->data_root = depz::cache::data_root_now(c.data_dir);
    depz::cache::set_process_root(ctx->cache_root);  // the view tables' disk cache (no context of their own)
    ctx->config.cache_dir = c.cache_dir ? ctx->cache_dir.c_str() : nullptr;
    ctx->config.data_dir = c.data_dir ? ctx->data_dir.c_str() : nullptr;
    ctx->config.calibration_web_url = ctx->calibration_web_url.c_str();
    *out = ctx;
    return DEPZ_OK;
  });
}

DEPZ_API void depz_context_release(depz_context *ctx) {
  depz::detail::guarded_void([&] {
    depz::detail::release(ctx);
  });
}

DEPZ_API depz_status depz_context_set_progress(depz_context *ctx, depz_progress_event_fn fn, void *user) {
  return guarded([&]() -> depz_status {
    if (ctx == nullptr) return depz::detail::null_argument("ctx");
    if (fn == &depz_progress_print && !depz::progress::shows(static_cast<const depz_context *>(user))) fn = nullptr;
    ctx->listen({fn, fn != nullptr ? user : nullptr});
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_context_cache_dir(const depz_context *ctx, char *buf, size_t cap, size_t *needed) {
  return depz::detail::guarded([&]() -> depz_status {
    if (ctx == nullptr) return depz::detail::null_argument("ctx");
    if (ctx->cache_root.empty())  // Python: get_cache_dir raises (Path.home() finds no home)
      return depz::detail::fail(DEPZ_E_UNAVAILABLE, "no home folder to put the cache in (set cache_dir)");
    return depz::detail::write_text(ctx->cache_root, buf, cap, needed);
  });
}

DEPZ_API int64_t depz_host_clock_ns(void) {
  return depz::detail::guarded_or<int64_t>(int64_t{0}, [&]() -> int64_t {
    // The reference's host_clock_ns() (timing/host_clock.cpp).
    return depz::timing::host_clock_ns();
  });
}

DEPZ_API depz_status depz_board_info(depz_board_info_t *out) {
  return guarded([&]() -> depz_status {
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    const depz::cameras::BoardData *b = depz::cameras::this_board();
    depz_board_info_t v{};
    v.struct_size = sizeof v;
    if (b != nullptr)
      if (depz_status bad = depz::detail::copy_text(v.board, b->id, "board")) return bad;
    v.recalibration_profile = profile_code(depz::cameras::board_recalibration_profile(b));
    depz::detail::write_out(out, v);
    return DEPZ_OK;
  });
}

}  // extern "C"
