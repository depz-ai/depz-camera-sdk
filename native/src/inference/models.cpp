// SPDX-License-Identifier: Apache-2.0
//
// The catalog (contracts/models.json: open data); whether an engine may run a
// model, whether its files are cached and their download: the closed model base
// decides the files (src/common/closed.hpp), the open rule (models/policy.hpp)
// and the open download (models/model_file.hpp) do the rest.
#include <depz/inference.h>

#include "common/abi.hpp"
#include "common/closed.hpp"
#include "common/py_repr.hpp"
#include "inference/objects.hpp"
#include "models/catalog.hpp"

namespace depz::closed {
DEPZ_CLOSED_TABLE(InferenceHooks, inference_hooks, depz_private_install_inference)
}  // namespace depz::closed

using depz::closed::inference_hooks;
using depz::models::Catalog;

extern "C" {

DEPZ_INFERENCE_API depz_status depz_model_count(depz_context *ctx, size_t *n) {
  return depz::detail::guarded([&]() -> depz_status {
    if (ctx == nullptr) return depz::detail::null_argument("ctx");
    if (n == nullptr) return depz::detail::null_argument("n");
    *n = Catalog::instance().list().size();
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API depz_status depz_model_at(depz_context *ctx, size_t i, depz_model_info_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (ctx == nullptr) return depz::detail::null_argument("ctx");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    const auto all = Catalog::instance().list();
    if (i >= all.size())
      return depz::detail::fail(DEPZ_E_INVALID_ARGUMENT, "i is past the last model",
                                "{\"count\": " + std::to_string(all.size()) + "}");
    depz::detail::write_out(out, all[i].info);
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API depz_status depz_model_variant_at(depz_context *ctx, const char *model_slug, size_t i,
                                                     depz_model_variant_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (ctx == nullptr) return depz::detail::null_argument("ctx");
    if (model_slug == nullptr) return depz::detail::null_argument("model_slug");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    for (const auto &m : Catalog::instance().list()) {
      if (m.info.slug != std::string(model_slug)) continue;
      if (i >= m.variants.size())
        return depz::detail::fail(DEPZ_E_INVALID_ARGUMENT, "i is past the model's last variant",
                                  "{\"model\": " + depz::detail::json_string(model_slug) +
                                      ", \"count\": " + std::to_string(m.variants.size()) + "}");
      depz::detail::write_out(out, m.variants[i]);
      return DEPZ_OK;
    }
    return depz::detail::fail(DEPZ_E_NOT_FOUND, "no model of this slug",
                              "{\"model\": " + depz::detail::json_string(model_slug) + "}");
  });
}

DEPZ_INFERENCE_API depz_status depz_model_support(depz_context *ctx, const char *slug, const char *variant,
                                                  const char *engine, int32_t in_w, int32_t in_h,
                                                  depz_model_support_t *out) {
  DEPZ_CLOSED_CALL(inference_hooks(), model_support, ctx, slug, variant, engine, in_w, in_h, out);
}

DEPZ_INFERENCE_API depz_status depz_model_is_cached(depz_context *ctx, const char *slug, const char *variant,
                                                    const char *engine, int32_t in_w, int32_t in_h,
                                                    int32_t *is_cached) {
  DEPZ_CLOSED_CALL(inference_hooks(), model_is_cached, ctx, slug, variant, engine, in_w, in_h, is_cached);
}

DEPZ_INFERENCE_API depz_status depz_model_download(depz_context *ctx, const char *slug, const char *variant,
                                                   const char *engine, int32_t in_w, int32_t in_h,
                                                   depz_progress_fn progress, void *user) {
  DEPZ_CLOSED_CALL(inference_hooks(), model_download, ctx, slug, variant, engine, in_w, in_h, progress, user);
}

DEPZ_INFERENCE_API depz_status depz_model_files(depz_context *ctx, const char *slug, const char *variant,
                                                const char *engine, int32_t in_w, int32_t in_h, char *buf,
                                                size_t cap, size_t *needed) {
  DEPZ_CLOSED_CALL(inference_hooks(), model_files, ctx, slug, variant, engine, in_w, in_h, buf, cap, needed);
}

DEPZ_INFERENCE_API depz_status depz_engine_cache_status(depz_context *ctx, const char *family, const char *variant,
                                                        depz_engine_cache_status_t *out) {
  DEPZ_CLOSED_CALL(inference_hooks(), engine_cache_status, ctx, family, variant, out);
}

DEPZ_INFERENCE_API depz_status depz_engine_caches_clear(depz_context *ctx, const char *kinds, const char *family,
                                                        const char *variant, char *buf, size_t cap,
                                                        size_t *needed) {
  DEPZ_CLOSED_CALL(inference_hooks(), engine_caches_clear, ctx, kinds, family, variant, buf, cap, needed);
}

DEPZ_INFERENCE_API depz_status depz_model_default(depz_context *ctx, const char *engine, depz_model_default_t *out) {
  DEPZ_CLOSED_CALL(inference_hooks(), model_default, ctx, engine, out);
}

// model_base.catalog_default("mono"): open, the catalog's data
DEPZ_INFERENCE_API depz_status depz_model_default_mono(depz_context *ctx, depz_model_default_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (ctx == nullptr) return depz::detail::null_argument("ctx");
    if (const depz_status bad = depz::detail::check_out(out)) return bad;
    depz_model_default_t v{};
    v.struct_size = sizeof v;
    for (const auto &m : depz::models::Catalog::instance().list()) {
      depz_model_info_t family{};
      family.struct_size = sizeof family;
      if (!depz::models::Catalog::instance().builtin(m.info.slug, &family)) continue;  // a program's own
      if (family.default_for != DEPZ_DEFAULT_FOR_MONO || family.default_variant[0] == '\0') continue;
      v.has_default = 1;
      if (const depz_status bad = depz::detail::copy_text(v.family, family.slug, "family")) return bad;
      if (const depz_status bad = depz::detail::copy_text(v.variant, family.default_variant, "variant")) return bad;
      break;
    }
    depz::detail::write_out(out, v);
    return DEPZ_OK;
  });
}

DEPZ_INFERENCE_API depz_status depz_model_input_sizes(depz_context *ctx, const char *slug, const char *engine,
                                                      depz_input_sizes_t *out) {
  DEPZ_CLOSED_CALL(inference_hooks(), model_input_sizes, ctx, slug, engine, out);
}

// engines.registry.parse_engine_slug: open (the slugs' shape is the contract's)
DEPZ_INFERENCE_API depz_status depz_engine_parse_slug(const char *slug, char *buf, size_t cap, size_t *needed) {
  return depz::detail::guarded([&]() -> depz_status {
    const std::string_view s = slug ? std::string_view(slug) : std::string_view();
    // '<kind>-<device_or_ep>' (both parts not empty) or a bare '<kind>' of ASCII letters, digits
    // and '_' (device_or_ep "": mnn).
    const size_t dash = s.find('-');
    const bool bare = dash == std::string_view::npos;
    const std::string_view head = bare ? s : s.substr(0, dash);
    bool shaped = slug != nullptr && !head.empty() && (bare || dash + 1 < s.size());
    if (shaped && bare)
      for (char ch : s)
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_'))
          shaped = false;
    if (!shaped) {
      const std::string message = "engine slug must look like '<kind>' or '<kind>-<device_or_ep>', got " +
                                  (slug ? depz::py::str_repr(s) : std::string("None"));
      return depz::detail::fail(DEPZ_E_INVALID_ARGUMENT, message.c_str(),
                                "{\"engine\": " + depz::detail::json_string(slug ? s : "None") + "}");
    }
    for (char ch : s) {
      if (static_cast<unsigned char>(ch) >= 0x80) {
        const std::string message = "engine slug must be ASCII, got " + depz::py::str_repr(s);
        return depz::detail::fail(DEPZ_E_INVALID_ARGUMENT, message.c_str(),
                                  "{\"engine\": " + depz::detail::json_string(s) + "}");
      }
    }
    std::string kind(head);
    for (char &c : kind)
      if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return depz::detail::write_text("{\"kind\": " + depz::detail::json_string(kind) + ", \"device_or_ep\": " +
                                        depz::detail::json_string(bare ? std::string_view() : s.substr(dash + 1)) + "}",
                                    buf, cap, needed);
  });
}

}  // extern "C"
