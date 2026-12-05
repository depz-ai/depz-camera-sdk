// SPDX-License-Identifier: Apache-2.0
//
// A filter's controls as a controls owner (common/controls: ControlOwner._coerce): the
// depth stage's DEPZ_SCOPE_FILTER owners and a standalone filter's controls
// (depz_filter_control_*, filters_api.cpp) are this one owner; the filter keeps its own rules
// (Filter::set: zclip and bbox keep max above min, temporal_ema off forgets its frame).
#pragma once

#include <span>
#include <string>
#include <vector>

#include "common/controls.hpp"
#include "filters/filters.hpp"

namespace depz::filters {

inline controls::ControlDef definition_of(const ControlDef &c) {
  const std::string type = c.type;
  controls::ControlDef d;
  d.name = c.name;
  d.label = c.label;
  d.unit = c.unit;
  d.type = type == "bool" ? controls::Type::bool_ : type == "int" ? controls::Type::int_ : controls::Type::float_;
  d.min = c.min;
  d.max = c.max;
  d.step = c.step;
  d.default_value = controls::Value::of(c.default_value);
  return d;
}

class FilterControls : public controls::Owner {
 public:
  explicit FilterControls(Filter &f) : f_(f) {
    for (const ControlDef &c : f.controls()) defs_.push_back(definition_of(c));
  }
  std::span<const controls::ControlDef> definitions() const override { return defs_; }
  std::optional<controls::Value> get(const controls::ControlDef &c) const override {
    return controls::Value::of(f_.get(c.name));
  }
  void store(const controls::ControlDef &c, const controls::Value &v) override { f_.set(c.name, v.number); }
  std::string owner_name() const override { return f_.slug(); }

 private:
  Filter &f_;
  std::vector<controls::ControlDef> defs_;
};

}  // namespace depz::filters
