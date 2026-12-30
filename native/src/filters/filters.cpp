// SPDX-License-Identifier: Apache-2.0
//
// The standard filters (filters.hpp): the reference's depz_camera_sdk_depth.filters
// (disparity_filters.py, depth_filters.py, cloud_filters.py), value for value.
#include "filters/filters.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>

#include "common/abi.hpp"
#include "common/image_ops.h"
#include "common/pynum.hpp"

namespace depz::filters {

namespace {

using detail::DepzError;
using detail::json_string;

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

ControlDef bool_def(const char *name, const char *label, bool on) {
  return {name, "bool", label, "", kNaN, kNaN, kNaN, on ? 1.0 : 0.0};
}

// A map copied out of the caller's rows (c floats per value).
struct Map {
  std::vector<float> v;
  int32_t w = 0, h = 0, c = 1;
  float &at(int32_t y, int32_t x, int32_t k = 0) { return v[(size_t(y) * w + x) * c + k]; }
  float at(int32_t y, int32_t x, int32_t k = 0) const { return v[(size_t(y) * w + x) * c + k]; }
};

Map read(const float *data, int32_t w, int32_t h, int32_t c, int64_t stride) {
  Map m{std::vector<float>(size_t(w) * h * c), w, h, c};
  for (int32_t y = 0; y < h; y++)
    std::memcpy(&m.v[size_t(y) * w * c], reinterpret_cast<const char *>(data) + stride * y, sizeof(float) * w * c);
  return m;
}

// float(x) of a Python float as NumPy 2 casts it against a float32 array (round to nearest).
float f32(double x) noexcept { return static_cast<float>(x); }

// np.maximum: NaN propagates (the first operand's when both are).
float np_max(float a, float b) noexcept { return (a >= b || std::isnan(a)) ? a : b; }

// ---- disparity ----------------------------------------------------------------------

const ControlDef kReliability[] = {
    bool_def("enabled", "Enable", false),
    bool_def("no_match", "Drop pixels with no match in view", true),
    {"range_margin", "float", "Range margin", "px", 0.0, 64.0, 1.0, 8.0},
};

class Reliability final : public Filter {
 public:
  Reliability() : Filter(kReliability) {}
  const char *slug() const noexcept override { return "reliability"; }
  const char *label() const noexcept override { return "Unreliable pixels (no match / out of range)"; }
  Domain domain() const noexcept override { return Domain::disparity; }
  void set_context(const Context &c) override {
    ctx_ = c;
    limit_.clear();
  }
  void reset() override { limit_.clear(); }
  void apply(float *data, int32_t w, int32_t h, int64_t stride) override {
    if (!enabled()) return;
    const bool no_match = value("no_match") != 0.0;
    const double margin = value("range_margin");
    const bool high = margin > 0 && ctx_.disparity_ceiling_px.has_value();
    const bool low = margin > 0 && ctx_.disparity_floor_px > 0;
    if (!no_match && !high && !low) return;
    if (no_match && limit_.size() != size_t(w)) {
      // np.arange(w, dtype=float32) + float32(left_room_px)
      limit_.resize(size_t(w));
      for (int32_t x = 0; x < w; x++) limit_[size_t(x)] = static_cast<float>(x) + static_cast<float>(ctx_.left_room_px);
    }
    const float hi = high ? f32(*ctx_.disparity_ceiling_px - margin) : 0.0f;
    const float lo = low ? f32(ctx_.disparity_floor_px + margin) : 0.0f;
    for (int32_t y = 0; y < h; y++) {
      float *row = reinterpret_cast<float *>(reinterpret_cast<char *>(data) + stride * y);
      for (int32_t x = 0; x < w; x++) {
        const float d = row[x];
        if ((no_match && d > limit_[size_t(x)]) || (high && d >= hi) || (low && d <= lo)) row[x] = 0.0f;
      }
    }
  }

 private:
  Context ctx_;
  std::vector<float> limit_;  // per-column max disparity
};

const ControlDef kSpeckle[] = {
    bool_def("enabled", "Enable", false),
    {"max_size", "int", "Max island size", "px", 1.0, 2000.0, 1.0, 50.0},
    {"max_diff", "float", "Max neighbor Δ", "disp", 0.0, 10.0, 0.1, 1.0},
};

class Speckle final : public Filter {
 public:
  Speckle() : Filter(kSpeckle) {}
  const char *slug() const noexcept override { return "speckle"; }
  const char *label() const noexcept override { return "Speckle (disparity)"; }
  Domain domain() const noexcept override { return Domain::disparity; }
  void apply(float *data, int32_t w, int32_t h, int64_t stride) override {
    if (!enabled()) return;
    constexpr float scale = 16.0f;  // _SPECKLE_SCALE
    std::vector<int16_t> s(size_t(w) * h);
    for (int32_t y = 0; y < h; y++) {
      const float *row = reinterpret_cast<const float *>(reinterpret_cast<const char *>(data) + stride * y);
      for (int32_t x = 0; x < w; x++) {
        // np.clip(frame * 16, -32767, 32767).astype(np.int16): float32, NaN stays NaN and
        // casts to 0 (numpy's cast on x86 and ARM), the rest truncated.
        float v = row[x] * scale;
        v = std::isnan(v) ? v : std::min(std::max(v, -32767.0f), 32767.0f);
        s[size_t(y) * w + x] = std::isnan(v) ? int16_t(0) : static_cast<int16_t>(v);
      }
    }
    const auto max_size = static_cast<int32_t>(value("max_size"));
    const auto max_diff = static_cast<int32_t>(py::round_int(value("max_diff") * 16));  // int(round(max_diff * 16))
    const depz_internal_image_ops_t *ops = depz_internal_image_ops(DEPZ_INTERNAL_IMAGE_OPS_ABI);
    if (ops == nullptr || ops->struct_size < sizeof(depz_internal_image_ops_t))
      throw DepzError(DEPZ_E_INTERNAL, "libdepz is not of this build (its internal image functions)");
    if (const depz_status st = ops->filter_speckles_s16(s.data(), w, h, int64_t(w) * 2, 0, max_size, max_diff);
        st != DEPZ_OK)
      throw DepzError(st, "filterSpeckles failed");
    for (int32_t y = 0; y < h; y++) {
      float *row = reinterpret_cast<float *>(reinterpret_cast<char *>(data) + stride * y);
      for (int32_t x = 0; x < w; x++)
        if (s[size_t(y) * w + x] == 0) row[x] = 0.0f;
    }
  }
};

// ---- depth ----------------------------------------------------------------------------

const ControlDef kZClip[] = {
    bool_def("enabled", "Enable", false),
    {"min", "float", "Min", "m", 0.05, 20.0, 0.05, 0.3},
    {"max", "float", "Max", "m", 0.1, 20.0, 0.1, 5.0},
};

class ZClip final : public Filter {
 public:
  ZClip() : Filter(kZClip) {}
  const char *slug() const noexcept override { return "zclip"; }
  const char *label() const noexcept override { return "Z-clip (drop out-of-range depth)"; }
  Domain domain() const noexcept override { return Domain::depth; }
  double set(std::string_view name, double coerced) override {
    const double v = Filter::set(name, coerced);
    if ((name == "min" || name == "max") && value("max") <= value("min")) {
      store_raw("max", value("min") + 0.01);
      if (name == "max") return value("max");
    }
    return v;
  }
  void apply(float *data, int32_t w, int32_t h, int64_t stride) override {
    if (!enabled()) return;
    const float lo = f32(value("min")), hi = f32(value("max"));
    for (int32_t y = 0; y < h; y++) {
      float *row = reinterpret_cast<float *>(reinterpret_cast<char *>(data) + stride * y);
      for (int32_t x = 0; x < w; x++)
        if (!(row[x] >= lo && row[x] <= hi)) row[x] = 0.0f;
    }
  }
};

const ControlDef kEdge[] = {
    bool_def("enabled", "Enable", false),
    {"rel_thresh", "float", "|Δz| / z threshold", "", 0.001, 2.0, 0.005, 0.05},
};

class Edge final : public Filter {
 public:
  Edge() : Filter(kEdge) {}
  const char *slug() const noexcept override { return "edge"; }
  const char *label() const noexcept override { return "Edge / discontinuity (drop boundary skirts)"; }
  Domain domain() const noexcept override { return Domain::depth; }
  void apply(float *data, int32_t w, int32_t h, int64_t stride) override {
    if (!enabled()) return;
    const Map d = read(data, w, h, 1, stride);
    Map grad{std::vector<float>(d.v.size(), 0.0f), w, h, 1};
    const auto valid = [&](int32_t y, int32_t x) { return d.at(y, x) > 0.0f; };
    // a neighbour without depth (0, negative, NaN) makes no step and hides none
    const auto step = [&](int32_t y0, int32_t x0, int32_t y1, int32_t x1) {
      if (!valid(y0, x0) || !valid(y1, x1)) return;
      const float diff = std::fabs(d.at(y1, x1) - d.at(y0, x0));
      grad.at(y0, x0) = np_max(grad.at(y0, x0), diff);
      grad.at(y1, x1) = np_max(grad.at(y1, x1), diff);
    };
    if (w >= 2)
      for (int32_t y = 0; y < h; y++)
        for (int32_t x = 1; x < w; x++) step(y, x - 1, y, x);
    if (h >= 2)
      for (int32_t y = 1; y < h; y++)
        for (int32_t x = 0; x < w; x++) step(y - 1, x, y, x);
    const float rel = f32(value("rel_thresh"));
    const float floor = f32(1e-6);
    for (int32_t y = 0; y < h; y++) {
      float *row = reinterpret_cast<float *>(reinterpret_cast<char *>(data) + stride * y);
      for (int32_t x = 0; x < w; x++) {
        const float thr = np_max(d.at(y, x), floor) * rel;
        if (grad.at(y, x) > thr && valid(y, x)) row[x] = 0.0f;
      }
    }
  }
};

const ControlDef kTemporalEma[] = {
    bool_def("enabled", "Enable", false),
    {"alpha", "float", "α (lower = stronger smoothing, 1=off)", "", 0.05, 1.0, 0.05, 0.3},
    {"motion_gate", "float", "Motion gate (relative change that restarts a pixel, 0=off)", "", 0.0, 1.0, 0.01,
     0.1},
};

class TemporalEma final : public Filter {
 public:
  TemporalEma() : Filter(kTemporalEma) {}
  const char *slug() const noexcept override { return "temporal_ema"; }
  const char *label() const noexcept override { return "Temporal EMA (smooth between frames)"; }
  Domain domain() const noexcept override { return Domain::depth; }
  void reset() override { prev_.reset(); }
  double set(std::string_view name, double coerced) override {
    const double v = Filter::set(name, coerced);
    if (name == "enabled" && !enabled()) prev_.reset();
    return v;
  }
  void apply(float *data, int32_t w, int32_t h, int64_t stride) override {
    if (!enabled()) return;
    if (!prev_ || prev_->w != w || prev_->h != h) {
      prev_ = read(data, w, h, 1, stride);
      return;
    }
    const float alpha = f32(value("alpha"));
    const float rest = 1.0f - alpha;  // (1.0 - alpha): float32 under NumPy 2
    // the motion gate: a pixel that moved by more than gate * prev restarts (float32, as the reference)
    const float gate = f32(value("motion_gate"));
    for (int32_t y = 0; y < h; y++) {
      float *row = reinterpret_cast<float *>(reinterpret_cast<char *>(data) + stride * y);
      for (int32_t x = 0; x < w; x++) {
        float &p = prev_->at(y, x);
        const float cur = row[x];
        if (!(cur > 0.0f)) continue;
        if (p > 0.0f && !(gate > 0.0f && std::fabs(cur - p) > gate * p)) {
          const float a = alpha * cur;
          const float b = rest * p;
          row[x] = a + b;
        }
        p = row[x];
      }
    }
  }

 private:
  std::optional<Map> prev_;
};

// ---- point cloud ---------------------------------------------------------------------

const ControlDef kBBox[] = {
    bool_def("enabled", "Enable", false),
    {"x_min", "float", "X min", "m", -20.0, 20.0, 0.05, -5.0},
    {"x_max", "float", "X max", "m", -20.0, 20.0, 0.05, 5.0},
    {"y_min", "float", "Y min", "m", -20.0, 20.0, 0.05, -5.0},
    {"y_max", "float", "Y max", "m", -20.0, 20.0, 0.05, 5.0},
    {"z_min", "float", "Z min", "m", 0.05, 20.0, 0.05, 0.1},
    {"z_max", "float", "Z max", "m", 0.1, 20.0, 0.1, 10.0},
};

class BBox final : public Filter {
 public:
  BBox() : Filter(kBBox) {}
  const char *slug() const noexcept override { return "bbox"; }
  const char *label() const noexcept override { return "Bounding box (3D ROI)"; }
  Domain domain() const noexcept override { return Domain::point_cloud; }
  double set(std::string_view name, double coerced) override {
    const double v = Filter::set(name, coerced);
    constexpr double eps = 0.01;
    for (const char *axis : {"x", "y", "z"}) {
      const std::string lo = std::string(axis) + "_min", hi = std::string(axis) + "_max";
      const double mn = value(lo), mx = value(hi);
      if (mx <= mn) {
        if (name == lo) {
          store_raw(hi, mn + eps);
        } else {
          store_raw(lo, mx - eps);
          if (name == lo) return mx - eps;
        }
      }
    }
    return v;
  }
  void apply(float *data, int32_t w, int32_t h, int64_t stride) override {
    if (!enabled()) return;
    const float x0 = f32(value("x_min")), x1 = f32(value("x_max")), y0 = f32(value("y_min")),
                y1 = f32(value("y_max")), z0 = f32(value("z_min")), z1 = f32(value("z_max"));
    for (int32_t y = 0; y < h; y++) {
      float *row = reinterpret_cast<float *>(reinterpret_cast<char *>(data) + stride * y);
      for (int32_t x = 0; x < w; x++) {
        float *p = row + size_t(x) * 3;
        const bool in = p[0] >= x0 && p[0] <= x1 && p[1] >= y0 && p[1] <= y1 && p[2] >= z0 && p[2] <= z1;
        if (!in) p[0] = p[1] = p[2] = 0.0f;
      }
    }
  }
};

const ControlDef kStatOutlier[] = {
    bool_def("enabled", "Enable", false),
    {"std_ratio", "float", "σ ratio", "", 0.1, 5.0, 0.05, 1.0},
    {"min_neighbors", "int", "Min valid neighbours", "", 1.0, 8.0, 1.0, 3.0},
};

// _GRID_OFFSETS, in their order
constexpr std::array<std::array<int32_t, 2>, 8> kGrid = {
    {{-1, -1}, {-1, 0}, {-1, 1}, {0, -1}, {0, 1}, {1, -1}, {1, 0}, {1, 1}}};

class StatOutlier final : public Filter {
 public:
  StatOutlier() : Filter(kStatOutlier) {}
  const char *slug() const noexcept override { return "stat_outlier"; }
  const char *label() const noexcept override { return "Statistical outlier (drop 3D flyers)"; }
  Domain domain() const noexcept override { return Domain::point_cloud; }
  void apply(float *data, int32_t w, int32_t h, int64_t stride) override {
    if (!enabled()) return;
    const Map c = read(data, w, h, 3, stride);
    const size_t n = size_t(w) * h;
    // valid: finite and not (0, 0, 0); a non-finite point is not valid and is written as (0, 0, 0)
    std::vector<uint8_t> valid(n), finite(n);
    for (size_t i = 0; i < n; i++) {
      const float *p = &c.v[i * 3];
      finite[i] = std::isfinite(p[0]) && std::isfinite(p[1]) && std::isfinite(p[2]);
      valid[i] = finite[i] && (p[0] != 0.0f || p[1] != 0.0f || p[2] != 0.0f);
    }
    std::vector<float> sum(n, 0.0f);
    std::vector<int32_t> cnt(n, 0);
    for (const auto &[dy, dx] : kGrid) {
      for (int32_t y = std::max(0, -dy); y < h - std::max(0, dy); y++) {
        for (int32_t x = std::max(0, -dx); x < w - std::max(0, dx); x++) {
          const size_t i = size_t(y) * w + x, j = size_t(y + dy) * w + (x + dx);
          // diff only between two valid points (else 0); einsum("...i,...i->...", diff, diff)
          // in float32, in i's order, then sqrt
          const bool both = valid[i] && valid[j];
          float dot = 0.0f;
          for (int k = 0; k < 3 && both; k++) {
            const float e = c.v[i * 3 + k] - c.v[j * 3 + k];
            const float sq = e * e;
            dot = dot + sq;
          }
          const float d = std::sqrt(dot);
          sum[i] = sum[i] + d;
          cnt[i] += both ? 1 : 0;
        }
      }
    }
    const auto min_neighbors = static_cast<int32_t>(value("min_neighbors"));
    // mean_d = sum_dist / np.maximum(cnt, 1): float64
    std::vector<double> mean(n);
    std::vector<double> sample;
    for (size_t i = 0; i < n; i++) {
      mean[i] = double(sum[i]) / double(std::max(cnt[i], 1));
      if (valid[i] && cnt[i] >= min_neighbors) sample.push_back(mean[i]);
    }
    bool have_thresh = false;
    double thresh = 0.0;
    if (!sample.empty()) {
      // float(sample.mean()) + std_ratio * float(sample.std())
      const double count = double(sample.size());
      const double mu = numpy_sum(sample.data(), sample.size()) / count;
      std::vector<double> sq(sample.size());
      for (size_t k = 0; k < sample.size(); k++) {
        const double e = sample[k] - mu;
        sq[k] = e * e;
      }
      const double sd = std::sqrt(numpy_sum(sq.data(), sq.size()) / count);
      thresh = mu + value("std_ratio") * sd;
      have_thresh = true;
    }
    for (int32_t y = 0; y < h; y++) {
      float *row = reinterpret_cast<float *>(reinterpret_cast<char *>(data) + stride * y);
      for (int32_t x = 0; x < w; x++) {
        const size_t i = size_t(y) * w + x;
        if (!finite[i]) {
          row[size_t(x) * 3] = row[size_t(x) * 3 + 1] = row[size_t(x) * 3 + 2] = 0.0f;
          continue;
        }
        if (!valid[i]) continue;
        const bool enough = cnt[i] >= min_neighbors;
        if (!enough || (have_thresh && mean[i] > thresh)) row[size_t(x) * 3] = row[size_t(x) * 3 + 1] = row[size_t(x) * 3 + 2] = 0.0f;
      }
    }
  }
};

// numpy's pairwise_sum (loops_utils.h.src): fewer than 8 one by one from -0.0, up to 128 in
// eight running sums, more split in two at a multiple of 8.
double pairwise(const double *a, size_t n) noexcept {
  if (n < 8) {
    double res = -0.0;
    for (size_t i = 0; i < n; i++) res += a[i];
    return res;
  }
  if (n <= 128) {
    double r[8];
    for (size_t j = 0; j < 8; j++) r[j] = a[j];
    size_t i = 8;
    for (; i < n - (n % 8); i += 8)
      for (size_t j = 0; j < 8; j++) r[j] += a[i + j];
    double res = ((r[0] + r[1]) + (r[2] + r[3])) + ((r[4] + r[5]) + (r[6] + r[7]));
    for (; i < n; i++) res += a[i];
    return res;
  }
  size_t n2 = n / 2;
  n2 -= n2 % 8;
  return pairwise(a, n2) + pairwise(a + n2, n - n2);
}

}  // namespace

// ---- the base ---------------------------------------------------------------------------

const char *domain_name(Domain d) noexcept {
  switch (d) {
    case Domain::disparity: return "disparity";
    case Domain::depth: return "depth";
    case Domain::point_cloud: return "point_cloud";
  }
  return "";
}

Filter::Filter(std::span<const ControlDef> defs) : defs_(defs) {
  values_.reserve(defs.size());
  for (const ControlDef &d : defs) values_.push_back(d.default_value);
}

const ControlDef *Filter::find(std::string_view name) const noexcept {
  for (const ControlDef &d : defs_)
    if (name == d.name) return &d;
  return nullptr;
}

size_t Filter::index(std::string_view name) const {
  for (size_t i = 0; i < defs_.size(); i++)
    if (name == defs_[i].name) return i;
  std::string valid;
  for (const ControlDef &d : defs_) valid += std::string(valid.empty() ? "" : ", ") + json_string(d.name);
  throw DepzError(DEPZ_E_NOT_FOUND, "unknown control " + std::string(name) + " for " + slug(),
                  "{\"control\": " + json_string(name) + ", \"filter\": " + json_string(slug()) + ", \"valid\": [" +
                      valid + "]}");
}

double Filter::get(std::string_view name) const { return values_[index(name)]; }

double Filter::set(std::string_view name, double coerced) {
  const size_t i = index(name);
  values_[i] = coerced;
  return coerced;
}

void Filter::store_raw(std::string_view name, double v) { values_[index(name)] = v; }

std::span<const char *const> chain_slugs() noexcept {
  static constexpr const char *slugs[] = {"reliability", "speckle", "zclip", "edge", "temporal_ema", "bbox",
                                          "stat_outlier"};
  return slugs;
}

std::unique_ptr<Filter> make(std::string_view slug) {
  if (slug == "reliability") return std::make_unique<Reliability>();
  if (slug == "speckle") return std::make_unique<Speckle>();
  if (slug == "zclip") return std::make_unique<ZClip>();
  if (slug == "edge") return std::make_unique<Edge>();
  if (slug == "temporal_ema") return std::make_unique<TemporalEma>();
  if (slug == "bbox") return std::make_unique<BBox>();
  if (slug == "stat_outlier") return std::make_unique<StatOutlier>();
  return nullptr;
}

std::vector<std::unique_ptr<Filter>> default_chain() {
  std::vector<std::unique_ptr<Filter>> chain;
  for (const char *s : chain_slugs()) chain.push_back(make(s));
  return chain;
}

double numpy_sum(const double *a, size_t n) noexcept {
  // the reduction starts at add's identity 0.0 and takes the iterator's blocks of 8192
  constexpr size_t kBuffer = 8192;
  double res = 0.0;
  for (size_t i = 0; i < n; i += kBuffer) res += pairwise(a + i, std::min(kBuffer, n - i));
  return res;
}

}  // namespace depz::filters
