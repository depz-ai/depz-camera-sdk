// SPDX-License-Identifier: Apache-2.0
#include "models/catalog.hpp"

#include <algorithm>
#include <cstring>
#include <nlohmann/json.hpp>
#include <string_view>

#include "common/abi.hpp"
#include "common/u8path.hpp"

namespace depz::models {

namespace {

const char kCatalog[] =
#include "models/catalog.inc"
    ;

std::string text_or_empty(const nlohmann::json &j, const char *key) {
  auto it = j.find(key);
  return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}

double number_or_zero(const nlohmann::json &j, const char *key) {
  auto it = j.find(key);
  return it != j.end() && it->is_number() ? it->get<double>() : 0.0;
}

int32_t flag(const nlohmann::json &j, const char *key) {
  auto it = j.find(key);
  return it != j.end() && it->is_boolean() && it->get<bool>() ? 1 : 0;
}

CatalogModel from_json(const nlohmann::json &f) {
  CatalogModel m;
  depz_model_info_t &i = m.info;
  i.struct_size = sizeof i;
  detail::copy_text_or_throw(i.slug, text_or_empty(f, "slug"), "slug");
  detail::copy_text_or_throw(i.label, text_or_empty(f, "label"), "label");
  i.neural = flag(f, "neural");
  i.mono = flag(f, "mono");
  i.outputs_depth = flag(f, "outputs_depth");
  i.max_disparity_px = number_or_zero(f, "max_disparity_px");
  i.disparity_offset_verified = flag(f, "disparity_offset_verified");
  i.consistency_check = flag(f, "consistency_check");
  detail::copy_text_or_throw(i.licence, text_or_empty(f, "licence"), "licence");
  detail::copy_text_or_throw(i.licence_url, text_or_empty(f, "licence_url"), "licence_url");
  const std::string default_for = text_or_empty(f, "default_for");
  if (default_for.empty()) i.default_for = DEPZ_DEFAULT_FOR_NONE;
  else if (default_for == "stereo") i.default_for = DEPZ_DEFAULT_FOR_STEREO;
  else if (default_for == "mono") i.default_for = DEPZ_DEFAULT_FOR_MONO;
  else
    throw detail::DepzError(DEPZ_E_INVALID_DATA, "the catalog's default_for is not stereo or mono",
                            "{\"default_for\": " + detail::json_string(default_for) + "}");
  detail::copy_text_or_throw(i.default_variant, text_or_empty(f, "default_variant"), "default_variant");
  const std::string depth_output = text_or_empty(f, "depth_output");
  if (depth_output == "metric") i.depth_output = DEPZ_DEPTH_OUTPUT_METRIC;
  else if (depth_output == "relative_inverse") i.depth_output = DEPZ_DEPTH_OUTPUT_RELATIVE_INVERSE;
  else
    throw detail::DepzError(DEPZ_E_INVALID_DATA, "the catalog's depth_output is not metric or relative_inverse",
                            "{\"depth_output\": " + detail::json_string(depth_output) + "}");
  for (const auto &v : f.at("variants")) {
    depz_model_variant_t x{};
    x.struct_size = sizeof x;
    detail::copy_text_or_throw(x.slug, text_or_empty(v, "slug"), "slug");
    detail::copy_text_or_throw(x.label, text_or_empty(v, "label"), "label");
    auto size = v.find("input_size");
    if (size != v.end() && size->is_array() && size->size() == 2) {
      x.input_height = size->at(0).get<int32_t>();  // (h, w), as the reference's
      x.input_width = size->at(1).get<int32_t>();
    }
    x.disparity_error_px = number_or_zero(v, "disparity_error_px");
    m.variants.push_back(x);
  }
  i.variant_count = static_cast<int32_t>(m.variants.size());
  return m;
}

bool by_slug(const CatalogModel &a, const CatalogModel &b) {
  return std::string(a.info.slug) < std::string(b.info.slug);
}

// TESTS ONLY (contracts/sdk/c_api.md § 7): DEPZ_TEST_CATALOG_NO_MONO_DEFAULT set (not empty, not "0")
// is a catalog whose families name no mono default (default_for "mono" read as none), so that a
// program's path for a catalog without one runs (tools/live_scenario/run_standin.sh). Never set
// in a program: not part of the SDK's interface.
bool no_mono_default() {
  const char *v = depz::u8::getenv("DEPZ_TEST_CATALOG_NO_MONO_DEFAULT");
  return v != nullptr && *v != '\0' && std::string_view(v) != "0";
}

}  // namespace

Catalog &Catalog::instance() {
  static Catalog catalog;
  return catalog;
}

Catalog::Catalog() {
  const auto doc = nlohmann::json::parse(kCatalog);
  for (const auto &f : doc.at("families")) builtin_.push_back(from_json(f));
  for (const auto &w : doc.at("window_limits"))
    window_limits_.push_back({text_or_empty(w, "family"), text_or_empty(w, "projection"),
                              number_or_zero(w, "max_h_fov_deg"), text_or_empty(w, "reason")});
  if (no_mono_default())
    for (auto &m : builtin_)
      if (m.info.default_for == DEPZ_DEFAULT_FOR_MONO) {
        m.info.default_for = DEPZ_DEFAULT_FOR_NONE;
        std::memset(m.info.default_variant, 0, sizeof m.info.default_variant);
      }
}

std::vector<CatalogModel> Catalog::list() const {
  std::lock_guard<std::mutex> lock(mutex_);
  std::vector<CatalogModel> all = builtin_;
  all.insert(all.end(), own_.begin(), own_.end());
  std::stable_sort(all.begin(), all.end(), by_slug);
  return all;
}

const CatalogModel *Catalog::find(const std::string &slug) const {
  std::lock_guard<std::mutex> lock(mutex_);
  for (const auto *set : {&own_, &builtin_})
    for (const auto &m : *set)
      if (slug == m.info.slug) return &m;
  return nullptr;
}

bool Catalog::builtin(const std::string &slug, depz_model_info_t *out) const {
  std::lock_guard<std::mutex> lock(mutex_);
  for (const auto &m : builtin_)
    if (slug == m.info.slug) {
      *out = m.info;
      return true;
    }
  return false;
}

const WindowLimit *Catalog::window_limit(const std::string &family) const {
  for (const auto &l : window_limits_)  // read-only after construction
    if (l.family == family) return &l;
  return nullptr;
}

void Catalog::add_own(CatalogModel m) {
  std::lock_guard<std::mutex> lock(mutex_);
  const std::string slug = m.info.slug;
  for (const auto &b : builtin_)
    if (slug == b.info.slug)
      throw detail::DepzError(DEPZ_E_INVALID_ARGUMENT, "a model of the catalog has this slug",
                              "{\"model\": " + detail::json_string(slug) + "}");
  m.info.struct_size = sizeof m.info;
  m.info.variant_count = static_cast<int32_t>(m.variants.size());
  auto it = std::find_if(own_.begin(), own_.end(), [&](const CatalogModel &o) { return slug == o.info.slug; });
  if (it != own_.end())
    *it = std::move(m);
  else
    own_.push_back(std::move(m));
}

bool Catalog::remove_own(const std::string &slug) {
  std::lock_guard<std::mutex> lock(mutex_);
  auto it = std::find_if(own_.begin(), own_.end(), [&](const CatalogModel &o) { return slug == o.info.slug; });
  if (it == own_.end()) return false;
  own_.erase(it);
  return true;
}

}  // namespace depz::models
