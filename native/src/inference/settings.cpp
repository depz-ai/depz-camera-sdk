// SPDX-License-Identifier: Apache-2.0
//
// The inference settings (contracts/settings.json "inference_settings";
// c_api.md section 7): depz_inference_config_from_env and the context's copy
// (depz_inference_configure). Python: InferenceSettings, configure_inference.
#include <depz/inference.h>

#include <cstddef>
#include <cstdlib>
#include <mutex>
#include <string>

#include "base/settings.hpp"
#include "common/abi.hpp"
#include "common/context.hpp"
#include "common/u8path.hpp"

using depz::detail::fail;
using depz::detail::guarded;

namespace {

constexpr size_t kMinSize = offsetof(depz_inference_config_t, api_version) + sizeof(uint32_t);

}  // namespace

extern "C" {

DEPZ_INFERENCE_API depz_status depz_inference_config_from_env(depz_inference_config_t *inout) {
  return guarded([&]() -> depz_status {
    if (inout == nullptr) return depz::detail::null_argument("inout");
    if (inout->struct_size < kMinSize)
      return fail(DEPZ_E_UNSUPPORTED_VERSION, "inout->struct_size is too small (depz_inference_config_init)");
    // Read whole, changed, written back: only the bytes the caller's struct_size covers.
    depz_inference_config_t c = depz::detail::read_in(inout, depz_inference_config_init);
    const depz_status s =
        depz::settings::inference_from_env(c, [](const char *name) -> const char * { return depz::u8::getenv(name); });
    if (s != DEPZ_OK) return s;
    depz::detail::write_out(inout, c);
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API depz_status depz_inference_configure(depz_context *ctx, const depz_inference_config_t *cfg) {
  return guarded([&]() -> depz_status {
    if (ctx == nullptr) return depz::detail::null_argument("ctx");
    if (cfg != nullptr && cfg->struct_size < kMinSize)
      return fail(DEPZ_E_UNSUPPORTED_VERSION, "cfg->struct_size is too small (depz_inference_config_init)");
    const depz_inference_config_t c = depz::detail::read_in(cfg, depz_inference_config_init);
    if (c.api_version > DEPZ_API_VERSION) {
      return fail(DEPZ_E_UNSUPPORTED_VERSION, "the program was built for a newer API than this library's",
                  "{\"api_version\": " + std::to_string(c.api_version) +
                      ", \"library_api_version\": " + std::to_string(DEPZ_API_VERSION) + "}");
    }
    if (c.tensorrt_opt_level < 0 || c.tensorrt_opt_level > 5)
      return fail(DEPZ_E_INVALID_ARGUMENT, "tensorrt_opt_level is not 0..5");
    std::lock_guard<std::mutex> lock(ctx->inference_mutex);
    ctx->inference = c;
    ctx->model_index = c.model_index ? std::string(depz::settings::strip(c.model_index)) : std::string();
    ctx->inference.model_index = ctx->model_index.empty() ? nullptr : ctx->model_index.c_str();
    return DEPZ_OK;
  });
}

}  // extern "C"
