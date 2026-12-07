// SPDX-License-Identifier: Apache-2.0
//
// A control's declaration and the coercion of a value to it: the reference's
// Control (_controls.py) and ControlOwner._coerce, the one copy every native
// owner of controls uses (the pipeline's own, a stage's, a model's, a filter's).
// Parity: contracts/controls.json "coercion" (family controls), exact.
//
// Internal: never installed.
//
// Linked into each module library that holds controls (libdepz, libdepz_inference,
// libdepz_depth: depz_controls, cmake/DepzLibrary.cmake INTERNAL), so each has its own copy.
// That is safe only as long as the copies stay hidden and hold nothing of their own: no
// symbol of depz::controls is exported (ctest exports.<lib>.controls-hidden), and no static,
// global or thread_local state may be added here or in controls.cpp (one library's copy
// would not see what another's holds). What crosses the libraries is an Owner reached through
// its virtual functions and the DepzError it throws (visible: common/visibility.hpp).
#pragma once

#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <depz/depz.h>

namespace depz::controls {

constexpr double kOpen = std::numeric_limits<double>::quiet_NaN();  // no bound, no grid

enum class Type { int_, float_, bool_, enum_ };

// A control's value: a number (int, float, bool as 0 / 1, a member of a numeric
// menu) or a text (a member of a menu of words).
struct Value {
  bool is_text = false;
  double number = 0.0;
  std::string text;
  static Value of(double v) { return Value{false, v, {}}; }
  static Value of(std::string v) { return Value{true, 0.0, std::move(v)}; }
  bool operator==(const Value &o) const {
    return is_text == o.is_text && (is_text ? text == o.text : number == o.number);
  }
};

// One member of a menu: its value (a number, or a text in a menu of words) and its label.
struct Member {
  Value value;
  std::string label;
};

// The reference's Control: what the value is, its range and grid (NaN when
// open), its members (a menu), its default.
struct ControlDef {
  std::string name;
  std::string label;
  std::string unit;
  Type type = Type::float_;
  double min = kOpen, max = kOpen, step = kOpen;
  std::optional<Value> default_value;  // none: Python None
  std::vector<Member> members;         // a menu's, in order
  bool writable = true;
  std::string auto_companion;    // the automatic switch that overrides it; "" none
  bool updatable_by_auto = true;  // with auto_companion: the automatic mode may change the value
  // A menu of words: its members (and so its values) are texts.
  bool is_text() const { return type == Type::enum_ && !members.empty() && members.front().value.is_text; }
};

// ControlOwner._coerce of a number (depz_control_set_number) and of a text
// (depz_control_set_text): the value stored. Throws detail::DepzError with the
// code the reference's exception maps to (errors.error_code): invalid_argument
// (ValueError: a text that is no number, not a member, NaN to an int) or internal
// (OverflowError: an infinity to an int).
Value coerce(const ControlDef &c, double value);
Value coerce(const ControlDef &c, std::string_view value);

// Python's float(text): surrounding whitespace, a sign, digits with single
// underscores between them, a fraction, an exponent, "nan" / "inf" / "infinity"
// in any case. None for anything else (ValueError).
std::optional<double> py_float(std::string_view text);

// The control and its current value as the C struct (fields up to out->struct_size;
// texts cut to their fields with a terminating NUL).
void fill(const ControlDef &c, const std::optional<Value> &value, depz_control_t *out);
// Member i of a menu as the C struct; false when there is no such member.
bool fill_member(const ControlDef &c, size_t i, depz_enum_member_t *out);

// The control of that name, or nullptr.
const ControlDef *find(std::span<const ControlDef> defs, std::string_view name);

// The reference's ControlOwner: an object with controls (the pipeline's own, a stage, an
// inference, a filter, the calibration). The dispatch of depz_controls_* (base/controls.cpp)
// reaches every scope through this; an owner gives its declarations and stores a coerced
// value, side effects included (control_set overrides in the reference: a matcher
// rebuilt, an invariant such as ZClip's max > min applied).
class Owner {
 public:
  virtual ~Owner() = default;
  // The declarations, in the reference's order (the span outlives the owner's next call).
  virtual std::span<const ControlDef> definitions() const = 0;
  // control_get: the current value (none: Python None).
  virtual std::optional<Value> get(const ControlDef &c) const = 0;
  // The store of control_set after the coercion: keeps `coerced` (or what an invariant
  // makes of it) and acts on it. Throws DepzError to refuse.
  virtual void store(const ControlDef &c, const Value &coerced) = 0;
  // The owner's name in messages ("pipeline", a stage's or a filter's slug).
  virtual std::string owner_name() const = 0;

  // _resolve_control: the declaration of that name; DEPZ_E_NOT_FOUND (KeyError) otherwise.
  const ControlDef &resolve(std::string_view name) const;
  // control_set of a number / a text: resolve, coerce, store; returns the value stored
  // (get() after the store: an invariant's correction shows). A read-only control is
  // DEPZ_E_INVALID_ARGUMENT. Virtual as the reference's control_set overrides: an owner
  // that takes a value before the coercion (OpenCVBasicCalibration's rectify_alpha -1,
  // "auto") overrides it, keeps that value with store(), and calls Owner::set otherwise.
  virtual std::optional<Value> set(std::string_view name, double value);
  virtual std::optional<Value> set(std::string_view name, std::string_view value);
  // Every control back to its default (writable ones with a default); the names that
  // could not be reset (the store refused) are returned, the others are reset.
  std::vector<std::string> reset();
};

}  // namespace depz::controls
