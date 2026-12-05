// SPDX-License-Identifier: Apache-2.0
//
// The classical matchers' controls (open): the declarations of the reference's
// SgbmInference ("sgbm", inference/inferences/sgbm.py) and StereoBMInference
// ("stereo-bm", stereo_bm.py), and ControlOwner._coerce on them. Apart from the
// matchers themselves (classical_stereo.hpp) so that what declares an inference's
// controls (libdepz_inference: depz_inference_controls_*) needs no OpenCV.
//
// Internal C++, never installed.
#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace depz::controls {
struct ControlDef;
}

namespace depz::classical {

enum class Kind { sgbm, stereo_bm };

// A member of an enum control: its value and label (Control.enum_values).
struct EnumMember {
  int32_t value;
  const char *label;
};

// One control of a matcher: the reference's IntControl (type "int" or "enum").
struct ControlSpec {
  const char *name;
  const char *type;   // "int" or "enum"
  const char *label;
  const char *unit;   // "" when unitless
  double min, max, step;  // NaN for an enum
  int32_t default_value;
  std::span<const EnumMember> members;  // an enum's, in order; empty for an int
};

// The reference's slug ("sgbm", "stereo-bm") and LABEL.
const char *slug(Kind kind) noexcept;
const char *label(Kind kind) noexcept;
// Its controls, in the reference's order (ControlOwner.controls()).
std::span<const ControlSpec> controls(Kind kind) noexcept;
// The control named name, or nullptr.
const ControlSpec *find_control(Kind kind, std::string_view name) noexcept;

// ControlOwner._coerce of an int / int-enum control: an int is clamped to
// [min, max] (NaN gives min, as Python's max(min, v)), snapped to the step grid
// from min (Python's round, halves to even; clamped to max again) and rounded
// to an int; an enum's value must equal one of its members. Throws DepzError
// invalid_argument where the reference raises ValueError (not a member).
int32_t coerce(const ControlSpec &control, double value);
// The declaration as the shared controls see it (common/controls.hpp).
controls::ControlDef definition(const ControlSpec &control);

// The matcher of a slug ("sgbm", "stereo-bm"); false for another slug.
bool kind_of(std::string_view slug, Kind *kind) noexcept;

}  // namespace depz::classical
