// SPDX-License-Identifier: Apache-2.0
#include "inference/classical_controls.hpp"

#include <array>
#include <cstring>
#include <limits>
#include <string>

#include "common/controls.hpp"

namespace depz::classical {

namespace {

constexpr double kNone = std::numeric_limits<double>::quiet_NaN();

// cv2.STEREO_SGBM_MODE_* and cv2.STEREO_BM_PREFILTER_* (OpenCV's values: classical_stereo.cpp checks them).
constexpr int32_t kSgbm3Way = 2, kBmXSobel = 1;
constexpr std::array<EnumMember, 4> kSgbmModes{{{0, "SGBM"},
                                                {1, "HH"},
                                                {2, "SGBM_3WAY"},
                                                {3, "HH4"}}};
constexpr std::array<EnumMember, 2> kBmPreFilterTypes{
    {{0, "NORMALIZED_RESPONSE"}, {1, "XSOBEL"}}};

// sgbm.py: SgbmInference's controls, in its class body's order.
const std::array<ControlSpec, 11> kSgbm{{
    {"min_disparity", "int", "Min disparity", "px", -128, 128, 1, 0, {}},
    {"num_disparities", "int", "Num disparities", "px", 16, 512, 16, 128, {}},
    {"block_size", "int", "Block size", "px", 3, 21, 2, 5, {}},
    {"P1", "int", "P1 (smoothness, 0 = auto)", "", 0, 4096, 1, 0, {}},
    {"P2", "int", "P2 (smoothness, 0 = auto)", "", 0, 16384, 1, 0, {}},
    {"disp12_max_diff", "int", "Disp12 max diff (-1 = off)", "", -1, 32, 1, 1, {}},
    {"uniqueness_ratio", "int", "Uniqueness ratio", "%", 0, 50, 1, 10, {}},
    {"speckle_window_size", "int", "Speckle window size", "", 0, 400, 1, 100, {}},
    {"speckle_range", "int", "Speckle range", "", 0, 32, 1, 2, {}},
    {"pre_filter_cap", "int", "Pre-filter cap", "", 0, 63, 1, 63, {}},
    {"mode", "enum", "Algorithm mode", "", kNone, kNone, kNone, kSgbm3Way, kSgbmModes},
}};

// stereo_bm.py: StereoBMInference's controls, in its class body's order.
const std::array<ControlSpec, 11> kBm{{
    {"min_disparity", "int", "Min disparity", "px", -128, 128, 1, 0, {}},
    {"num_disparities", "int", "Num disparities", "px", 16, 512, 16, 96, {}},
    {"block_size", "int", "Block size", "px", 5, 51, 2, 9, {}},
    {"pre_filter_type", "enum", "Pre-filter type", "", kNone, kNone, kNone, kBmXSobel,
     kBmPreFilterTypes},
    {"pre_filter_size", "int", "Pre-filter size", "px", 5, 51, 2, 9, {}},
    {"pre_filter_cap", "int", "Pre-filter cap", "", 1, 63, 1, 31, {}},
    {"texture_threshold", "int", "Texture threshold", "", 0, 2000, 1, 10, {}},
    {"uniqueness_ratio", "int", "Uniqueness ratio", "%", 0, 50, 1, 15, {}},
    {"speckle_window_size", "int", "Speckle window size", "", 0, 400, 1, 100, {}},
    {"speckle_range", "int", "Speckle range", "", 0, 32, 1, 2, {}},
    {"disp12_max_diff", "int", "Disp12 max diff (-1 = off)", "", -1, 32, 1, -1, {}},
}};

}  // namespace

const char *slug(Kind kind) noexcept { return kind == Kind::sgbm ? "sgbm" : "stereo-bm"; }

const char *label(Kind kind) noexcept {
  return kind == Kind::sgbm ? "SGBM (classical, CPU)" : "StereoBM (classical, CPU, fastest)";
}

std::span<const ControlSpec> controls(Kind kind) noexcept {
  if (kind == Kind::sgbm) return kSgbm;
  return kBm;
}

const ControlSpec *find_control(Kind kind, std::string_view name) noexcept {
  for (const ControlSpec &c : controls(kind))
    if (name == c.name) return &c;
  return nullptr;
}

// The shared coercion (common/controls: ControlOwner._coerce) on the matcher's declaration.
controls::ControlDef definition(const ControlSpec &c) {
  controls::ControlDef d;
  d.name = c.name;
  d.label = c.label;
  d.unit = c.unit;
  d.type = std::strcmp(c.type, "enum") == 0 ? controls::Type::enum_ : controls::Type::int_;
  d.min = c.min;
  d.max = c.max;
  d.step = c.step;
  d.default_value = controls::Value::of(static_cast<double>(c.default_value));
  for (const EnumMember &m : c.members) d.members.push_back({controls::Value::of(m.value), m.label});
  return d;
}

int32_t coerce(const ControlSpec &c, double value) {
  return static_cast<int32_t>(controls::coerce(definition(c), value).number);
}

bool kind_of(std::string_view slug, Kind *kind) noexcept {
  if (slug == "sgbm") *kind = Kind::sgbm;
  else if (slug == "stereo-bm") *kind = Kind::stereo_bm;
  else return false;
  return true;
}

}  // namespace depz::classical
