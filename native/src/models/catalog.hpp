// SPDX-License-Identifier: Apache-2.0
//
// The model catalog (open data: contracts/models.json, generated into catalog.inc by
// scripts/export_contracts.py): what the reference's list_models() gives (ModelInfo,
// ModelVariantInfo), sorted by slug. Process-wide, never changed. Internal.
#pragma once

#include <depz/inference.h>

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
  // Every model, sorted by slug (the reference's _registered()).
  std::vector<CatalogModel> list() const;
  // nullptr when no model has the slug.
  const CatalogModel *find(const std::string &slug) const;

 private:
  Catalog();
  std::vector<CatalogModel> models_;  // catalog order
};

}  // namespace depz::models
