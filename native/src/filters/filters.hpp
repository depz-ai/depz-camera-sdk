// SPDX-License-Identifier: Apache-2.0
//
// The standard filters (the reference's depz_camera_sdk_depth.filters): one class per
// filter, the chain default_filter_chain() gives, in its order. Each works on the map of
// its domain in place (a dropped value becomes 0; a point 0, 0, 0) and computes what the
// reference's numpy code computes, value for value (float32 where numpy is float32, the
// comparisons against a control in float32 as NumPy 2 casts a Python float, the statistics
// of stat_outlier in float64 with numpy's pairwise sums). Built with -ffp-contract=off.
//
// The controls: a filter is given values already coerced (ControlOwner._coerce) and keeps
// its own rules in set (zclip's and bbox's max above min, temporal_ema forgetting its frame
// when turned off), as the reference's control_set overrides.
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace depz::filters {

// Filter.OPERATES_ON
enum class Domain { disparity, depth, point_cloud };
const char *domain_name(Domain d) noexcept;  // "disparity", "depth", "point_cloud"

// One control (the reference's BoolControl / IntControl / FloatControl): min, max and
// step NaN for a bool.
struct ControlDef {
  const char *name;
  const char *type;  // "bool", "int", "float"
  const char *label;
  const char *unit;  // "" when unitless
  double min, max, step;
  double default_value;
};

// FilterContext
struct Context {
  int32_t left_room_px = 0;
  double disparity_floor_px = 0.0;
  std::optional<double> disparity_ceiling_px;
};

class Filter {
 public:
  virtual ~Filter() = default;
  Filter(const Filter &) = delete;
  Filter &operator=(const Filter &) = delete;

  virtual const char *slug() const noexcept = 0;   // SLUG
  virtual const char *label() const noexcept = 0;  // LABEL
  virtual Domain domain() const noexcept = 0;      // OPERATES_ON
  // controls(), in the reference's order; the first is "enabled".
  std::span<const ControlDef> controls() const noexcept { return defs_; }
  const ControlDef *find(std::string_view name) const noexcept;
  // control_get; an unknown name: DepzError not_found.
  double get(std::string_view name) const;
  // control_set of a coerced value: stores it, applies the filter's rules and returns the
  // value the reference's control_set returns. An unknown name: DepzError not_found.
  virtual double set(std::string_view name, double coerced);
  virtual void set_context(const Context &) {}
  virtual void reset() {}
  // apply on h rows of w values (the point cloud: w points of 3 floats), stride_bytes
  // apart, in place. Does nothing when not enabled.
  virtual void apply(float *data, int32_t w, int32_t h, int64_t stride_bytes) = 0;

 protected:
  explicit Filter(std::span<const ControlDef> defs);
  bool enabled() const noexcept { return values_[0] != 0.0; }
  double value(std::string_view name) const { return get(name); }
  // _store_control_raw: no coercion, no rules.
  void store_raw(std::string_view name, double v);

 private:
  size_t index(std::string_view name) const;
  std::span<const ControlDef> defs_;
  std::vector<double> values_;
};

// The slugs of default_filter_chain(), in its order.
std::span<const char *const> chain_slugs() noexcept;
// The filter of this slug at its defaults, or nullptr.
std::unique_ptr<Filter> make(std::string_view slug);
// default_filter_chain()
std::vector<std::unique_ptr<Filter>> default_chain();

// numpy's add.reduce of a contiguous float64 array (its pairwise sum, in blocks of the
// iterator's buffer size 8192): what sample.mean() / sample.std() sum.
double numpy_sum(const double *a, size_t n) noexcept;

}  // namespace depz::filters
