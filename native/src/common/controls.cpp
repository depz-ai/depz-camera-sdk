// SPDX-License-Identifier: Apache-2.0
//
// The coercion of a control's value: the reference's ControlOwner._coerce
// (_controls.py) step by step. Parity: contracts/controls.json "coercion".
#include "common/controls.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <string>

#include "common/abi.hpp"
#include "common/c_number.hpp"
#include "common/pynum.hpp"

namespace depz::controls {

using detail::DepzError;
using detail::json_string;

namespace {

bool is_space(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }

std::string_view strip(std::string_view s) {
  while (!s.empty() && is_space(s.front())) s.remove_prefix(1);
  while (!s.empty() && is_space(s.back())) s.remove_suffix(1);
  return s;
}

std::string lower(std::string_view s) {
  std::string out(s);
  for (char &c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

[[noreturn]] void refuse(const ControlDef &c, const std::string &message) {
  throw DepzError(DEPZ_E_INVALID_ARGUMENT, message, "{\"control\": " + json_string(c.name) + "}");
}

// Python's round(x) to an integer: ValueError for NaN, OverflowError for an infinity.
double py_round(const ControlDef &c, double x) {
  if (std::isnan(x)) refuse(c, "control " + c.name + ": cannot convert float NaN to integer");
  if (std::isinf(x))
    throw DepzError(DEPZ_E_INTERNAL, "control " + c.name + ": cannot convert float infinity to integer",
                    "{\"control\": " + json_string(c.name) + "}");
  return py::round_half_even(x);
}

// _clamp: Python's max(lo, v) keeps lo unless v > lo (NaN: lo); min(hi, v) keeps hi unless v < hi.
double clamp(double v, double lo, double hi) {
  if (!std::isnan(lo)) v = v > lo ? v : lo;
  if (!std::isnan(hi)) v = v < hi ? v : hi;
  return v;
}

Value coerce_number(const ControlDef &c, double raw) {
  double v = clamp(raw, c.min, c.max);
  if (!std::isnan(c.step) && c.step > 0) {
    // _snap_to_grid: lo (0 when open) + round((v - lo) / step) * step, then min(hi, v).
    const double base = std::isnan(c.min) ? 0.0 : c.min;
    v = base + py_round(c, (v - base) / c.step) * c.step;
    if (!std::isnan(c.max)) v = c.max < v ? c.max : v;
  }
  if (c.type == Type::int_) return Value::of(py_round(c, v));
  return Value::of(v);
}

[[noreturn]] void not_a_member(const ControlDef &c) { refuse(c, "value not in the enum of " + c.name); }

// strtod in the "C" locale whatever the process's (a "," decimal point never applies):
// the correctly rounded value, an overflow +inf, an underflow 0 or the subnormal (Python's
// float()).
double c_strtod(const std::string &s, size_t *used) {
  char *end = nullptr;
  const double v = depz::cnum::strtod(s.c_str(), &end);
  *used = static_cast<size_t>(end - s.c_str());
  return v;
}

}  // namespace

std::optional<double> py_float(std::string_view text) {
  std::string_view s = strip(text);
  if (s.empty()) return std::nullopt;
  std::string_view body = s;
  bool negative = false;
  if (body.front() == '+' || body.front() == '-') {
    negative = body.front() == '-';
    body.remove_prefix(1);
  }
  const std::string word = lower(body);
  if (word == "nan") return std::numeric_limits<double>::quiet_NaN();
  if (word == "inf" || word == "infinity")
    return negative ? -std::numeric_limits<double>::infinity() : std::numeric_limits<double>::infinity();
  // digits [_digits]* [. [digits [_digits]*]] [e [+-] digits [_digits]*]; at least one digit before the exponent
  std::string plain;
  size_t i = 0;
  auto digits = [&](bool required) {
    size_t start = plain.size();
    bool last_digit = false;
    while (i < body.size()) {
      const char ch = body[i];
      if (std::isdigit(static_cast<unsigned char>(ch))) {
        plain += ch;
        last_digit = true;
      } else if (ch == '_' && last_digit && i + 1 < body.size() &&
                 std::isdigit(static_cast<unsigned char>(body[i + 1]))) {
        last_digit = false;
      } else {
        break;
      }
      i++;
    }
    return !required || plain.size() > start;
  };
  const size_t before = plain.size();
  digits(false);
  bool mantissa = plain.size() > before;
  if (i < body.size() && body[i] == '.') {
    plain += '.';
    i++;
    const size_t frac = plain.size();
    digits(false);
    mantissa = mantissa || plain.size() > frac;
  }
  if (!mantissa) return std::nullopt;
  if (i < body.size() && (body[i] == 'e' || body[i] == 'E')) {
    plain += 'e';
    i++;
    if (i < body.size() && (body[i] == '+' || body[i] == '-')) plain += body[i++];
    if (!digits(true)) return std::nullopt;
  }
  if (i != body.size()) return std::nullopt;
  // plain is digits, '.', 'e' and a sign only: strtod reads it all, ERANGE or not (its
  // overflow is +inf and its underflow 0 or the subnormal, as Python's)
  size_t used = 0;
  const double v = c_strtod(plain, &used);
  if (used != plain.size()) return std::nullopt;
  return negative ? -v : v;
}

Value coerce(const ControlDef &c, double value) {
  switch (c.type) {
    case Type::bool_:
      return Value::of(value != 0.0 ? 1.0 : 0.0);  // bool(value): NaN is true
    case Type::enum_:
      if (c.is_text()) not_a_member(c);  // a number is no member of a menu of words
      for (const Member &m : c.members)
        if (m.value.number == value) return m.value;
      not_a_member(c);
    case Type::int_:
    case Type::float_:
      return coerce_number(c, value);
  }
  refuse(c, "unknown control type");
}

Value coerce(const ControlDef &c, std::string_view value) {
  switch (c.type) {
    case Type::bool_: {
      const std::string t = lower(strip(value));
      if (t == "true" || t == "1" || t == "yes" || t == "on") return Value::of(1.0);
      if (t == "false" || t == "0" || t == "no" || t == "off" || t.empty()) return Value::of(0.0);
      refuse(c, "control " + c.name + " is boolean; cannot interpret the text (use true/false, 1/0, yes/no, on/off)");
    }
    case Type::enum_: {
      if (c.is_text()) {
        for (const Member &m : c.members)
          if (m.value.text == value) return m.value;
        not_a_member(c);
      }
      const std::optional<double> v = py_float(value);
      if (!v) not_a_member(c);
      return coerce(c, *v);
    }
    case Type::int_:
    case Type::float_: {
      const std::optional<double> v = py_float(value);
      if (!v) refuse(c, "control " + c.name + ": the text is not a number");
      return coerce_number(c, *v);
    }
  }
  refuse(c, "unknown control type");
}

namespace {

template <size_t N>
void put(char (&field)[N], const std::string &text) {
  const size_t n = std::min(text.size(), N - 1);
  std::memcpy(field, text.data(), n);
  field[n] = '\0';
}

depz_control_type c_type(Type t) {
  switch (t) {
    case Type::int_: return DEPZ_CONTROL_INT;
    case Type::float_: return DEPZ_CONTROL_FLOAT;
    case Type::bool_: return DEPZ_CONTROL_BOOL;
    case Type::enum_: return DEPZ_CONTROL_ENUM;
  }
  return DEPZ_CONTROL_FLOAT;
}

}  // namespace

void fill(const ControlDef &c, const std::optional<Value> &value, depz_control_t *out) {
  const uint32_t size = out->struct_size;
  depz_control_t f{};
  f.struct_size = size;
  put(f.name, c.name);
  put(f.label, c.label);
  put(f.unit, c.unit);
  f.type = c_type(c.type);
  f.is_text = c.is_text() ? 1 : 0;
  f.min = c.min;
  f.max = c.max;
  f.step = c.step;
  f.value = kOpen;
  f.has_value = value ? 1 : 0;
  if (value) {
    if (value->is_text) put(f.value_text, value->text);
    else f.value = value->number;
  }
  f.default_value = kOpen;
  f.has_default = c.default_value ? 1 : 0;
  if (c.default_value) {
    if (c.default_value->is_text) put(f.default_text, c.default_value->text);
    else f.default_value = c.default_value->number;
  }
  f.enum_count = static_cast<int32_t>(c.members.size());
  f.writable = c.writable ? 1 : 0;
  put(f.auto_companion, c.auto_companion);
  f.updatable_by_auto = c.updatable_by_auto ? 1 : 0;
  std::memcpy(out, &f, std::min<size_t>(size, sizeof f));
}

bool fill_member(const ControlDef &c, size_t i, depz_enum_member_t *out) {
  if (i >= c.members.size()) return false;
  const uint32_t size = out->struct_size;
  depz_enum_member_t f{};
  f.struct_size = size;
  const Member &m = c.members[i];
  f.value = m.value.is_text ? kOpen : m.value.number;
  if (m.value.is_text) put(f.value_text, m.value.text);
  put(f.label, m.label);
  std::memcpy(out, &f, std::min<size_t>(size, sizeof f));
  return true;
}

const ControlDef *find(std::span<const ControlDef> defs, std::string_view name) {
  for (const ControlDef &d : defs)
    if (d.name == name) return &d;
  return nullptr;
}

const ControlDef &Owner::resolve(std::string_view name) const {
  if (const ControlDef *d = find(definitions(), name)) return *d;
  std::string valid;
  for (const ControlDef &d : definitions()) valid += (valid.empty() ? "" : ", ") + json_string(d.name);
  throw DepzError(DEPZ_E_NOT_FOUND, "unknown control " + std::string(name) + " for " + owner_name(),
                  "{\"control\": " + json_string(std::string(name)) + ", \"owner\": " + json_string(owner_name()) +
                      ", \"valid\": [" + valid + "]}");
}

namespace {

const ControlDef &writable(const Owner &o, std::string_view name) {
  const ControlDef &c = o.resolve(name);
  if (!c.writable)
    throw DepzError(DEPZ_E_INVALID_ARGUMENT, "control " + c.name + " of " + o.owner_name() + " is read-only",
                    "{\"control\": " + json_string(c.name) + "}");
  return c;
}

}  // namespace

std::optional<Value> Owner::set(std::string_view name, double value) {
  const ControlDef &c = writable(*this, name);
  store(c, coerce(c, value));
  return get(c);
}

std::optional<Value> Owner::set(std::string_view name, std::string_view value) {
  const ControlDef &c = writable(*this, name);
  store(c, coerce(c, value));
  return get(c);
}

std::vector<std::string> Owner::reset() {
  std::vector<std::string> refused;
  for (const ControlDef &c : definitions()) {
    if (!c.writable || !c.default_value) continue;
    try {
      store(c, *c.default_value);
    } catch (const DepzError &) {
      refused.push_back(c.name);
    }
  }
  return refused;
}

}  // namespace depz::controls
