// SPDX-License-Identifier: Apache-2.0
//
// Unit tests of the shared controls (common/controls) where the coercion vectors
// (contracts/controls.json "coercion", family controls) do not reach: an Owner's
// resolve / set / reset, read-only controls, an invariant applied by the store,
// and the C structs fill() writes (struct_size respected, texts cut).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cmath>
#include <cstddef>
#include <clocale>
#include <cstdio>
#include <cstring>
#include <string>
#include <map>
#include <vector>

#include "common/abi.hpp"
#include "common/c_number.hpp"
#include "common/controls.hpp"
#include "common/py_repr.hpp"
#include "common/pynum.hpp"

using namespace depz::controls;
using depz::detail::DepzError;

namespace {

std::vector<ControlDef> declarations() {
  std::vector<ControlDef> d(4);
  d[0].name = "lo";
  d[0].type = Type::float_;
  d[0].min = 0;
  d[0].max = 10;
  d[0].default_value = Value::of(1.0);
  d[1].name = "hi";
  d[1].type = Type::int_;
  d[1].min = 0;
  d[1].max = 100;
  d[1].step = 2;
  d[1].default_value = Value::of(50.0);
  d[2].name = "policy";
  d[2].type = Type::enum_;
  d[2].members.push_back({Value::of(std::string("drop_oldest")), "Drop oldest"});
  d[2].members.push_back({Value::of(std::string("block")), "Block"});
  d[2].default_value = Value::of(std::string("drop_oldest"));
  d[3].name = "fixed";
  d[3].writable = false;
  d[3].default_value = Value::of(7.0);
  return d;
}

// An owner whose store keeps hi > lo (as ZClip's max > min) and can refuse one name.
class Fake : public Owner {
 public:
  Fake() : defs_(declarations()) {
    for (const ControlDef &c : defs_) values_[c.name] = *c.default_value;
  }
  std::span<const ControlDef> definitions() const override { return defs_; }
  std::optional<Value> get(const ControlDef &c) const override { return values_.at(c.name); }
  void store(const ControlDef &c, const Value &v) override {
    if (c.name == refuse) throw DepzError(DEPZ_E_UNAVAILABLE, "refused", "{}");
    values_[c.name] = v;
    if (c.name == "lo" && values_["hi"].number <= v.number) values_["hi"] = Value::of(std::floor(v.number) + 2);
    stores++;
  }
  std::string owner_name() const override { return "fake"; }
  std::string refuse;
  int stores = 0;
  std::map<std::string, Value> values_;

 private:
  std::vector<ControlDef> defs_;
};

depz_status code_of(auto &&f) {
  try {
    f();
  } catch (const DepzError &e) {
    return e.code();
  }
  return DEPZ_OK;
}

}  // namespace

TEST_CASE("an owner coerces, stores and gives back what it stored") {
  Fake o;
  CHECK(o.set("hi", 1000.0) == Value::of(100.0));                   // clamped to max
  CHECK(o.set("hi", std::string_view(" 33 ")) == Value::of(32.0));  // 33 / 2 = 16.5 halves to even: 16 * 2
  CHECK(o.set("hi", INFINITY) == Value::of(100.0));                 // clamped before the rounding
  CHECK(o.set("policy", std::string_view("block")) == Value::of(std::string("block")));
  CHECK(code_of([&] { o.set("policy", std::string_view("Block")); }) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(code_of([&] { o.set("policy", 1.0); }) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(code_of([&] { o.set("nope", 1.0); }) == DEPZ_E_NOT_FOUND);
  CHECK(code_of([&] { o.set("fixed", 1.0); }) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(code_of([&] { o.set("hi", std::string_view("abc")); }) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(o.get(o.resolve("hi")) == Value::of(100.0));  // the refusals stored nothing
  CHECK(o.stores == 4);
}

TEST_CASE("the value given back is the stored one, an invariant's correction included") {
  Fake o;
  o.set("hi", 4.0);
  CHECK(o.set("lo", 7.5) == Value::of(7.5));
  CHECK(o.get(o.resolve("hi")) == Value::of(9.0));
}

TEST_CASE("reset gives every writable control its default and names the refused") {
  Fake o;
  o.set("lo", 3.0);
  o.set("hi", 10.0);
  o.set("policy", std::string_view("block"));
  o.refuse = "policy";
  const std::vector<std::string> refused = o.reset();
  REQUIRE(refused.size() == 1);
  CHECK(refused[0] == "policy");
  CHECK(o.get(o.resolve("lo")) == Value::of(1.0));
  CHECK(o.get(o.resolve("hi")) == Value::of(50.0));
  CHECK(o.get(o.resolve("policy")) == Value::of(std::string("block")));
  CHECK(o.get(o.resolve("fixed")) == Value::of(7.0));
  o.refuse.clear();
  CHECK(o.reset().empty());
  CHECK(o.get(o.resolve("policy")) == Value::of(std::string("drop_oldest")));
}

TEST_CASE("fill writes the fields up to struct_size, texts cut with their NUL") {
  const std::vector<ControlDef> d = declarations();
  depz_control_t c;
  std::memset(&c, 0xAB, sizeof c);
  c.struct_size = sizeof c;
  fill(d[1], Value::of(42.0), &c);
  CHECK(std::string(c.name) == "hi");
  CHECK(c.type == DEPZ_CONTROL_INT);
  CHECK(c.min == 0);
  CHECK(c.max == 100);
  CHECK(c.step == 2);
  CHECK(c.value == 42);
  CHECK(c.default_value == 50);
  CHECK(c.writable == 1);
  CHECK(c.is_text == 0);
  CHECK(std::isnan(d[0].step));

  fill(d[2], Value::of(std::string("block")), &c);
  CHECK(c.is_text == 1);
  CHECK(std::string(c.value_text) == "block");
  CHECK(std::string(c.default_text) == "drop_oldest");
  CHECK(std::isnan(c.value));
  CHECK(c.enum_count == 2);
  depz_enum_member_t m;
  m.struct_size = sizeof m;
  REQUIRE(fill_member(d[2], 1, &m));
  CHECK(std::string(m.value_text) == "block");
  CHECK(std::string(m.label) == "Block");
  CHECK_FALSE(fill_member(d[2], 2, &m));

  ControlDef longname = d[0];
  longname.name = std::string(500, 'x');
  fill(longname, std::nullopt, &c);
  CHECK(std::strlen(c.name) == sizeof c.name - 1);
  CHECK(std::isnan(c.value));

  // An older caller's smaller struct: nothing past its size is written.
  alignas(depz_control_t) unsigned char buf[sizeof(depz_control_t)];
  std::memset(buf, 0xCD, sizeof buf);
  auto *small = reinterpret_cast<depz_control_t *>(buf);
  small->struct_size = offsetof(depz_control_t, label);
  fill(d[1], Value::of(1.0), small);
  CHECK(std::string(small->name) == "hi");
  CHECK(buf[offsetof(depz_control_t, label)] == 0xCD);
  CHECK(buf[sizeof buf - 1] == 0xCD);
}

TEST_CASE("an owner may take a value before the coercion (rectify_alpha's -1, auto)") {
  struct Sentinel : Fake {
    using Owner::set;
    std::optional<Value> set(std::string_view name, double value) override {
      if (name == "lo" && value == -1) {
        store(resolve(name), Value::of(-1.0));
        return get(resolve(name));
      }
      return Owner::set(name, value);
    }
  } o;
  CHECK(o.set("lo", -1.0) == Value::of(-1.0));  // kept as given, past [0, 10]
  CHECK(o.set("lo", -2.0) == Value::of(0.0));   // coerced as any other
  CHECK(o.set("lo", std::string_view("-1")) == Value::of(0.0));  // the text path is the owner's to override too
}

// Python's float() of a text: the C locale's decimal point whatever the process's locale,
// the correctly rounded value, overflow +inf, underflow the subnormal or 0.
TEST_CASE("py_float: Python's float(), in any locale") {
  using depz::controls::py_float;
  auto check_all = [] {
    CHECK(py_float("1.5").value() == 1.5);
    CHECK(py_float(" -2.25e1 ").value() == -22.5);
    CHECK(py_float("1_000.000_5").value() == 1000.0005);
    CHECK(py_float("0.1").value() == 0.1);
    CHECK(py_float(".5").value() == 0.5);
    CHECK(py_float("5.").value() == 5.0);
    CHECK(py_float("2.2250738585072014e-308").value() == 2.2250738585072014e-308);
    CHECK(py_float("1e-310").value() == 1e-310);         // subnormal, as Python
    CHECK(py_float("1e-400").value() == 0.0);            // underflow
    CHECK(std::isinf(py_float("1e400").value()));        // overflow
    CHECK(py_float("-1e400").value() == -INFINITY);
    CHECK(py_float("1.7976931348623157e308").value() == 1.7976931348623157e308);
    CHECK_FALSE(py_float("1,5").has_value());            // never a "," decimal point
    CHECK_FALSE(py_float("1.5.0").has_value());
    CHECK_FALSE(py_float("1__0").has_value());
    CHECK_FALSE(py_float("e5").has_value());
    CHECK_FALSE(py_float("0x10").has_value());
    CHECK(std::isnan(py_float("nan").value()));
    CHECK(py_float("-Infinity").value() == -INFINITY);
  };
  check_all();
  // a process whose numbers use "," (when the system has such a locale)
  const char *comma[] = {"de_DE.UTF-8", "de_DE.utf8", "fr_FR.UTF-8", "fr_FR.utf8", "ru_RU.UTF-8", "ru_RU.utf8"};
  const std::string before = std::setlocale(LC_NUMERIC, nullptr);
  const char *got = nullptr;
  for (const char *l : comma)
    if ((got = std::setlocale(LC_NUMERIC, l)) != nullptr) break;
  // Printed whatever the outcome (doctest shows a MESSAGE only when the case fails):
  // the log says whether the "," half ran.
  if (got == nullptr) {
    std::fprintf(stderr, "py_float: no locale with a \",\" decimal point here: the C locale only\n");
    return;
  }
  std::fprintf(stderr, "py_float: also checked under LC_NUMERIC=%s\n", got);
  REQUIRE(std::string(std::localeconv()->decimal_point) == ",");
  check_all();
  std::setlocale(LC_NUMERIC, before.c_str());
}

// A process in a locale whose decimal point is "," (when the system has one), restored after.
struct CommaLocale {
  std::string before = std::setlocale(LC_NUMERIC, nullptr);
  const char *got = nullptr;
  CommaLocale() {
    for (const char *l : {"de_DE.UTF-8", "de_DE.utf8", "fr_FR.UTF-8", "fr_FR.utf8", "ru_RU.UTF-8", "ru_RU.utf8"})
      if ((got = std::setlocale(LC_NUMERIC, l)) != nullptr) break;
  }
  ~CommaLocale() { std::setlocale(LC_NUMERIC, before.c_str()); }
};

// Numbers as text: the shortest round trip (float_repr, nlohmann's dump) and the C locale's
// "." (c_number.hpp) in any locale; arithmetic as Python's, each operation rounded once.
TEST_CASE("numbers as text are the same in any locale, and a * b + c rounds twice") {
  auto check_all = [] {
    CHECK(depz::py::float_repr(0.3) == "0.3");
    CHECK(depz::py::float_repr(0.1 + 0.2) == "0.30000000000000004");
    CHECK(depz::py::float_repr(1e16) == "1e+16");
    CHECK(depz::py::float_repr(-1.5e-5) == "-1.5e-05");
    CHECK(nlohmann::json(0.3).dump() == "0.3");
    CHECK(nlohmann::json(12.000000000000002).dump() == "12.000000000000002");
    CHECK(nlohmann::json::parse("0.3").get<double>() == 0.3);
    CHECK(depz::cnum::printf_double("%g", 0.5) == "0.5");
    CHECK(depz::cnum::printf_double("%.*f", 2.0 / 3.0, 3) == "0.667");
    CHECK(depz::py::round_digits(0.1234567, 6) == 0.123457);
    CHECK(depz::py::round_digits(2.5, 0) == 2.0);
    double v = 0;
    CHECK(depz::cnum::parse("0.3", &v));
    CHECK(v == 0.3);
    CHECK_FALSE(depz::cnum::parse("0,3", &v));
    CHECK_FALSE(depz::cnum::parse("", &v));
    char *end = nullptr;
    CHECK(depz::cnum::strtod("30.5/1", &end) == 30.5);
    CHECK(*end == '/');
  };
  check_all();
  // _snap_to_grid's lo + n * step: an FMA (-ffp-contract on a target with one) gives
  // 0.30000000000000004; the reference 0.3. Built with this file's flags, as the libraries.
  volatile double lo = 0.05, n = 5, step = 0.05;
  CHECK(lo + n * step == 0.3);
  volatile double lo2 = -20, n2 = 520;
  CHECK(lo2 + n2 * step == 6.0);
  CommaLocale comma;
  if (comma.got == nullptr) {
    std::fprintf(stderr, "numbers as text: no locale with a \",\" decimal point here: the C locale only\n");
    return;
  }
  std::fprintf(stderr, "numbers as text: also checked under LC_NUMERIC=%s\n", comma.got);
  REQUIRE(std::string(std::localeconv()->decimal_point) == ",");
  check_all();
}
