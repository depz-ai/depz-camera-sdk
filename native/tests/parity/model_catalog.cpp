// SPDX-License-Identifier: Apache-2.0
//
// The model-catalog family (contracts/model-catalog/vectors.json, tools/native/
// make_model_catalog_vectors.py): the reference's list_models() against depz_model_count /
// depz_model_at / depz_model_variant_at (the public C API; models/catalog.cpp): the order and
// every field of every model and variant. C has "" for a text's None, 0 for a number's,
// input_width = input_height = 0 for an input_size of None.
#include <depz/inference.h>

#include <string>

#include "parity.hpp"

namespace depz::parity {

namespace {

std::string text(const json &j, const char *k) { return j.at(k).is_null() ? std::string() : j.at(k).get<std::string>(); }
double number(const json &j, const char *k) { return j.at(k).is_null() ? 0.0 : j.at(k).get<double>(); }

}  // namespace

Result run_model_catalog(const std::filesystem::path &contracts) {
  Result r;
  const json want = load(contracts / "model-catalog" / "vectors.json").at("list_models");
  depz_config_t cfg;
  depz_config_init(&cfg);
  depz_context *ctx = nullptr;
  if (depz_context_create(&cfg, &ctx) != DEPZ_OK) {
    r.failed = want.size();
    r.failures.push_back("depz_context_create failed");
    return r;
  }
  size_t n = 0;
  {
    Check c(r, "depz_model_count");
    c.truth("depz_model_count failed", depz_model_count(ctx, &n) == DEPZ_OK);
    c.equal("the number of models", n, want.size());
  }
  for (size_t i = 0; i < want.size() && i < n; i++) {
    const json &m = want[i];
    Check c(r, "model " + m.at("slug").get<std::string>());
    depz_model_info_t got{};
    got.struct_size = sizeof got;
    if (!c.truth("depz_model_at failed", depz_model_at(ctx, i, &got) == DEPZ_OK)) continue;
    c.equal("slug", std::string(got.slug), text(m, "slug"));
    c.equal("label", std::string(got.label), text(m, "label"));
    c.equal("neural", got.neural, m.at("neural").get<bool>() ? 1 : 0);
    c.equal("mono", got.mono, m.at("mono").get<bool>() ? 1 : 0);
    c.equal("outputs_depth", got.outputs_depth, m.at("outputs_depth").get<bool>() ? 1 : 0);
    c.equal("licence", std::string(got.licence), text(m, "licence"));
    c.equal("licence_url", std::string(got.licence_url), text(m, "licence_url"));
    const std::string want_for = text(m, "default_for");
    c.equal("default_for", got.default_for,
            want_for == "stereo" ? DEPZ_DEFAULT_FOR_STEREO : want_for == "mono" ? DEPZ_DEFAULT_FOR_MONO
                                                                              : DEPZ_DEFAULT_FOR_NONE);
    c.equal("default_variant", std::string(got.default_variant), text(m, "default_variant"));
    c.close("max_disparity_px", got.max_disparity_px, number(m, "max_disparity_px"), 0.0);
    c.equal("disparity_offset_verified", got.disparity_offset_verified,
            m.at("disparity_offset_verified").get<bool>() ? 1 : 0);
    c.equal("consistency_check", got.consistency_check, m.at("consistency_check").get<bool>() ? 1 : 0);
    const std::string want_output = text(m, "depth_output");
    c.truth("depth_output is metric or relative_inverse in the vectors",
            want_output == "metric" || want_output == "relative_inverse");
    c.equal("depth_output", got.depth_output,
            want_output == "relative_inverse" ? DEPZ_DEPTH_OUTPUT_RELATIVE_INVERSE : DEPZ_DEPTH_OUTPUT_METRIC);
    const json &vars = m.at("variants");
    c.equal("variant_count", static_cast<size_t>(got.variant_count), vars.size());
    for (size_t k = 0; k < vars.size(); k++) {
      const json &v = vars[k];
      depz_model_variant_t gv{};
      gv.struct_size = sizeof gv;
      const std::string where = "variant " + text(v, "slug") + ": ";
      if (!c.truth(where + "depz_model_variant_at failed", depz_model_variant_at(ctx, got.slug, k, &gv) == DEPZ_OK))
        continue;
      c.equal(where + "slug", std::string(gv.slug), text(v, "slug"));
      c.equal(where + "label", std::string(gv.label), text(v, "label"));
      const bool any = v.at("input_size").is_null();
      c.equal(where + "input_height", gv.input_height, any ? 0 : v.at("input_size").at(0).get<int32_t>());
      c.equal(where + "input_width", gv.input_width, any ? 0 : v.at("input_size").at(1).get<int32_t>());
      c.close(where + "disparity_error_px", gv.disparity_error_px, number(v, "disparity_error_px"), 0.0);  // a double: the catalog's decimal exactly
    }
    depz_model_variant_t past{};
    past.struct_size = sizeof past;
    c.truth("a variant past the last is invalid_argument",
            depz_model_variant_at(ctx, got.slug, vars.size(), &past) == DEPZ_E_INVALID_ARGUMENT);
  }
  {
    Check c(r, "refusals");
    depz_model_info_t past{};
    past.struct_size = sizeof past;
    c.truth("a model past the last is invalid_argument", depz_model_at(ctx, n, &past) == DEPZ_E_INVALID_ARGUMENT);
    depz_model_variant_t v{};
    v.struct_size = sizeof v;
    c.truth("an unknown model is not_found", depz_model_variant_at(ctx, "no-such-model", 0, &v) == DEPZ_E_NOT_FOUND);
  }
  depz_context_release(ctx);
  return r;
}

}  // namespace depz::parity
