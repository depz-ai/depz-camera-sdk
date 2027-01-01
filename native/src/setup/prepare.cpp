// SPDX-License-Identifier: Apache-2.0
//
// depz_prepare_model: what a first start with a model does, ahead of it. Made of the calls a program has
// (depz_model_files, depz_engines_install, depz_inference_create); its own are the choice of what is
// recommended here and of the pack that is missing.
#include <depz/inference.h>

#include <string>
#include <utility>

#include "common/abi.hpp"
#include "common/context.hpp"
#include "engines/errors.hpp"
#include "engines/loader.hpp"
#include "models/catalog.hpp"

namespace {

using depz::detail::fail;
using depz::engines::Loader;
using depz::models::Catalog;
using depz::models::CatalogModel;
using nlohmann::json;

struct Request {
  std::string model, variant, engine;  // engine "": depz_inference_create's rule
  int32_t in_w = 0, in_h = 0;
  const char *engine_or_null() const { return engine.empty() ? nullptr : engine.c_str(); }
};

std::string last_details() {
  size_t needed = 0;
  depz_last_error_details(nullptr, 0, &needed);
  std::string text(needed, '\0');
  if (needed == 0 || depz_last_error_details(text.data(), text.size(), &needed) != DEPZ_OK) return "{}";
  text.resize(needed - 1);
  return text;
}

// The pack of an install command the engines code gives ("depz engines install cpu"); "" for any other text.
std::string pack_of(const json &details) {
  static const std::string kCommand = "depz engines install ";
  if (!details.is_object()) return "";
  const auto it = details.find("install");
  if (it == details.end() || !it->is_string()) return "";
  const std::string command = it->get<std::string>();
  return command.rfind(kCommand, 0) == 0 ? command.substr(kCommand.size()) : std::string();
}

bool runs(depz_context *ctx, const Request &r) {
  depz_model_support_t s{};
  s.struct_size = sizeof s;
  return depz_model_support(ctx, r.model.c_str(), r.variant.c_str(), r.engine.c_str(), 0, 0, &s) == DEPZ_OK &&
         s.ok != 0 && s.verified != 0;
}

// The model recommended for an engine on this computer; false: none.
bool recommended_on(depz_context *ctx, const std::string &engine, Request &r) {
  depz_model_default_t d{};
  d.struct_size = sizeof d;
  if (depz_model_default(ctx, engine.c_str(), &d) != DEPZ_OK || d.has_default == 0) return false;
  r.model = d.family;
  r.variant = d.variant;
  return true;
}

void recommended_by_catalog(Request &r) {
  for (const CatalogModel &m : Catalog::instance().list())
    if (m.info.default_for == DEPZ_DEFAULT_FOR_STEREO) {
      r.model = m.info.slug;
      r.variant = m.info.default_variant;
    }
}

// Nothing named: the first engine of this computer that has a recommended model of its own, with that
// model (a board); else the catalog's model on whatever engine the rule takes.
void recommend(depz_context *ctx, Request &r) {
  depz_engine_list *list = nullptr;
  size_t n = 0;
  if (depz_describe_engines(ctx, &list) == DEPZ_OK) depz_engine_list_count(list, &n);
  bool found = false;
  for (size_t i = 0; i < n && !found; i++) {
    depz_engine_info_t e{};
    e.struct_size = sizeof e;
    if (depz_engine_list_at(list, i, &e) != DEPZ_OK || !e.available || e.explicit_only || e.hidden) continue;
    Request on = r;
    on.engine = e.slug;
    if (recommended_on(ctx, on.engine, on) && runs(ctx, on)) {
      r = on;
      found = true;
    }
  }
  depz_engine_list_release(list);
  if (!found) recommended_by_catalog(r);
}

depz_status choose(depz_context *ctx, const depz_prepare_options_t &o, Request &r) {
  r = {};
  r.in_w = o.in_w;
  r.in_h = o.in_h;
  if (o.engine) r.engine = o.engine;
  if (o.variant && !o.model)
    return fail(DEPZ_E_INVALID_ARGUMENT, "a variant is a model's: name the model too",
                json{{"variant", o.variant}}.dump());
  if (!o.model) {
    if (r.engine.empty()) recommend(ctx, r);
    else if (!recommended_on(ctx, r.engine, r)) recommended_by_catalog(r);
    return DEPZ_OK;
  }
  r.model = o.model;
  if (o.variant) {
    r.variant = o.variant;
    return DEPZ_OK;
  }
  const CatalogModel *m = Catalog::instance().find(r.model);
  if (m == nullptr) {
    std::string models;
    for (const CatalogModel &c : Catalog::instance().list()) models += (models.empty() ? "" : ", ") + std::string(c.info.slug);
    return fail(DEPZ_E_NOT_FOUND, ("unknown model '" + r.model + "' (one of: " + models + ")").c_str(),
                json{{"model", r.model}}.dump());
  }
  Request on = r;  // the engine's own recommendation when it is of this model
  if (!r.engine.empty() && recommended_on(ctx, r.engine, on) && on.model == r.model) r.variant = on.variant;
  else if (m->info.default_variant[0] != '\0') r.variant = m->info.default_variant;
  else if (m->variants.size() == 1) r.variant = m->variants[0].slug;
  if (!r.variant.empty()) return DEPZ_OK;
  std::string variants;
  for (const auto &v : m->variants) variants += (variants.empty() ? "" : ", ") + std::string(v.slug);
  return fail(DEPZ_E_INVALID_ARGUMENT, ("the model " + r.model + " needs a variant (one of: " + variants + ")").c_str(),
              json{{"model", r.model}, {"argument", "variant"}}.dump());
}

// Whether the request can run here at all, before a byte is fetched, and the pack it lacks ("" none).
depz_status missing_pack(depz_context *ctx, const Request &r, std::string &pack) {
  pack.clear();
  if (!r.engine.empty() && Loader::process().is_sdk_engine(r.engine) && !Loader::process().describe(r.engine).available()) {
    const std::string reason = Loader::process().missing_device(r.engine);  // no pack helps, and no licence is asked for it
    if (!reason.empty())
      return fail(DEPZ_E_UNAVAILABLE, (r.engine + " cannot run here: " + reason).c_str(),
                  json{{"engine", r.engine}, {"device_missing", true}}.dump());
  }
  size_t needed = 0;
  const depz_status s = depz_model_files(ctx, r.model.c_str(), r.variant.c_str(), r.engine_or_null(), r.in_w, r.in_h,
                                         nullptr, 0, &needed);
  // the buffer is too small: the request itself is sound
  if (s != DEPZ_OK && !(s == DEPZ_E_INVALID_ARGUMENT && needed > 0)) {
    if (s == DEPZ_E_UNAVAILABLE) pack = pack_of(json::parse(last_details(), nullptr, false));
    return pack.empty() ? s : DEPZ_OK;
  }
  const CatalogModel *m = Catalog::instance().find(r.model);
  const bool classical = m != nullptr && m->info.neural == 0;
  if (r.engine.empty() || classical || !Loader::process().is_sdk_engine(r.engine)) return DEPZ_OK;
  const depz::engines::EngineState e = Loader::process().describe(r.engine);
  if (e.available()) return DEPZ_OK;
  pack = pack_of(e.details);
  // no pack helps (no such GPU, a driver too old): said now, not after the model's download
  return pack.empty() ? fail(DEPZ_E_UNAVAILABLE, (r.engine + " cannot run here: " + e.reason).c_str(), e.details.dump())
                      : DEPZ_OK;
}

}  // namespace

extern "C" DEPZ_INFERENCE_API depz_status depz_prepare_model(depz_context *ctx, const depz_prepare_options_t *options,
                                                             depz_progress_event_fn progress, void *user,
                                                             depz_prepared_t *out) {
  return depz::engines::engines_guarded([&]() -> depz_status {
    if (ctx == nullptr) return depz::detail::null_argument("ctx");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    const depz_prepare_options_t o = depz::detail::read_in(options, depz_prepare_options_init);
    if (progress == nullptr) {  // depz_engines_install has no context to ask
      const depz::progress::Listener l = ctx->progress_listener();
      progress = l.fn;
      user = l.user;
    }
    if (o.engines_dir != nullptr)
      if (depz_status bad = depz_engine_add_search_path(o.engines_dir)) return bad;
    Request r;
    std::string pack, installed;
    if (depz_status bad = choose(ctx, o, r)) return bad;
    if (depz_status bad = missing_pack(ctx, r, pack)) return bad;
    if (!pack.empty()) {
      depz_engines_options_t e;
      depz_engines_options_init(&e);
      e.engines_dir = o.engines_dir;
      e.index_mirror = o.index_mirror;
      e.accept_licenses = o.accept_licenses;
      if (depz_status bad = depz_engines_install(&e, pack.c_str(), progress, user)) return bad;
      installed = pack;
      if (depz_status bad = choose(ctx, o, r)) return bad;  // the engine that came may have a model of its own
    }
    depz_inference *inference = nullptr;
    if (depz_status bad = depz_inference_create(ctx, r.model.c_str(), r.variant.c_str(), r.engine_or_null(), r.in_w,
                                                r.in_h, progress, user, &inference))
      return bad;
    depz_inference_info_t info{};
    info.struct_size = sizeof info;
    const depz_status asked = depz_inference_info(inference, &info);
    depz_inference_release(inference);
    if (asked != DEPZ_OK) return asked;
    depz_prepared_t p{};
    p.struct_size = sizeof p;
    if (depz_status bad = depz::detail::copy_text(p.model, info.model, "model")) return bad;
    if (depz_status bad = depz::detail::copy_text(p.variant, info.variant, "variant")) return bad;
    if (depz_status bad = depz::detail::copy_text(p.engine, info.engine, "engine")) return bad;
    if (depz_status bad = depz::detail::copy_text(p.installed_pack, installed, "installed_pack")) return bad;
    if (const CatalogModel *m = Catalog::instance().find(info.model)) {
      if (depz_status bad = depz::detail::copy_text(p.licence, m->info.licence, "licence")) return bad;
      if (depz_status bad = depz::detail::copy_text(p.licence_url, m->info.licence_url, "licence_url")) return bad;
    }
    p.in_w = info.input_width;
    p.in_h = info.input_height;
    depz::detail::write_out(out, p);
    return DEPZ_OK;
  });
}
