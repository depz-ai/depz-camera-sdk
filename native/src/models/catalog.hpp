// SPDX-License-Identifier: Apache-2.0
//
// The model catalog (open data: contracts/models.json, generated into catalog.inc by
// scripts/export_contracts.py): what the reference's list_models() gives (ModelInfo,
// ModelVariantInfo), sorted by slug, and a program's own models (depz_model_register adds
// them: the reference's register_inference). Process-wide. Internal.
#pragma once

#include <depz/inference.h>

#include <mutex>
#include <string>
#include <vector>

namespace depz::models {

struct CatalogModel {
  depz_model_info_t info{};
  std::vector<depz_model_variant_t> variants;
};

class Catalog {
 public:
  static Catalog &instance();
  // Every model, built-in and own, sorted by slug (the reference's _registered()).
  std::vector<CatalogModel> list() const;
  // nullptr when no model has the slug. The pointer stays valid until the model is removed.
  const CatalogModel *find(const std::string &slug) const;
  // The record of a model of the catalog itself (not a program's own: the reference's
  // catalog.family), copied into *out; false when the catalog has no model of the slug.
  bool builtin(const std::string &slug, depz_model_info_t *out) const;
  // A program's own model; replaces an own model of the same slug. A built-in slug:
  // DepzError DEPZ_E_INVALID_ARGUMENT.
  void add_own(CatalogModel m);
  // false when no own model has the slug.
  bool remove_own(const std::string &slug);

 private:
  Catalog();
  mutable std::mutex mutex_;
  std::vector<CatalogModel> builtin_;  // catalog order
  std::vector<CatalogModel> own_;
};

}  // namespace depz::models
