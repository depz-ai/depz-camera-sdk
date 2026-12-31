// SPDX-License-Identifier: Apache-2.0
//
// A source's camera controls (src/sources/camera_scope: the one implementation behind
// a pipeline's DEPZ_SCOPE_CAMERA and depz_source_controls_*) over a stand-in control
// handle: the list, get, set and its refusals (a storage control's among them), writes
// from two threads at once, and CameraSource(initial_controls=...)'s rules (the
// reference's camera_source.py open: float(), the handle's int(), warned and skipped).
// No device is opened; runs on every system.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "common/abi.hpp"
#include "sources/camera_scope.hpp"

using depz::detail::DepzError;
using depz::recording::ojson;
using depz::sources::CameraScope;
using depz::sources::CameraScopeSource;

namespace {

// A control handle: values by name; refuses (false) the names in refuse, throws for
// the names in throws (a value the control cannot carry). Safe from several threads.
class FakeControls final : public depz::platform::CameraControls {
 public:
  std::optional<int64_t> get(const std::string &name) override {
    std::lock_guard<std::mutex> lock(mu);
    reads++;
    const auto it = values.find(name);
    if (it == values.end()) return std::nullopt;
    return it->second;
  }
  bool set(const std::string &name, int64_t value) override {
    std::lock_guard<std::mutex> lock(mu);
    if (throws.count(name)) throw std::out_of_range("value out of the control's range");
    if (refuse.count(name)) return false;
    values[name] = value;
    writes.emplace_back(name, value);
    return true;
  }
  void close() override {}

  std::mutex mu;
  std::map<std::string, int64_t> values{{"gain", 16}, {"brightness", 0}, {"exposure", 156}, {"pan_absolute", 7}};
  std::set<std::string> refuse, throws;
  std::vector<std::pair<std::string, int64_t>> writes;
  int reads = 0;  // device reads (a UVC GET_CUR each on a camera)
};

CameraScopeSource camera(std::shared_ptr<FakeControls> h) {
  CameraScopeSource s;
  s.kind = CameraScopeSource::Kind::camera;
  s.family = "varius";
  s.handle = std::move(h);
  return s;
}

}  // namespace

TEST_CASE("camera scope: the family's controls with the device's values; none without a handle") {
  auto h = std::make_shared<FakeControls>();
  CameraScope cam(camera(h));
  const std::vector<depz_control_t> all = cam.list();
  REQUIRE(all.size() == depz::sources::family_table("varius").n);
  bool saw_gain = false;
  for (const depz_control_t &c : all) {
    if (std::string(c.name) == "gain") {
      saw_gain = true;
      CHECK(c.has_value == 1);
      CHECK(c.value == 16.0);
    }
  }
  CHECK(saw_gain);
  CHECK(cam.get("no_such_control").has_value == 0);
  CameraScope none(camera(nullptr));
  CHECK(none.list().empty());  // not open, or the system gave no handle: []
  CHECK(none.get("gain").has_value == 0);
  try {
    none.set("gain", 3);
    FAIL("no refusal");
  } catch (const DepzError &e) {
    CHECK(e.code() == DEPZ_E_UNAVAILABLE);
  }
  CameraScope program{CameraScopeSource{}};
  CHECK(program.list().empty());
}

TEST_CASE("camera scope: a C caller's walk (count, then at(i)) reads each control once, as one list") {
  // depz_source_controls_count / _at and depz_controls_count / _at on DEPZ_SCOPE_CAMERA: a
  // walk read the whole list per entry before (n + 1 lists, about n * n device reads: 156 for
  // a Varius' 12 where the reference's list reads 12).
  auto h = std::make_shared<FakeControls>();
  CameraScope cam(camera(h));
  const std::vector<depz_control_t> all = cam.list();
  const size_t n = depz::sources::family_table("varius").n;
  REQUIRE(all.size() == n);
  CHECK(h->reads == static_cast<int>(n));  // one list: one read per control
  h->reads = 0;
  REQUIRE(cam.count() == n);
  CHECK(h->reads == 0);  // the count reads nothing
  for (size_t i = 0; i < n; i++) {
    const std::optional<depz_control_t> c = cam.at(i);
    REQUIRE(c);
    CHECK(std::string(c->name) == all[i].name);
    CHECK(c->has_value == all[i].has_value);
    if (c->has_value) CHECK(c->value == all[i].value);
  }
  CHECK(h->reads == static_cast<int>(n));  // the walk: one read per control
  CHECK_FALSE(cam.at(n));
  CameraScope none(camera(nullptr));
  CHECK(none.count() == 0);
  CHECK_FALSE(none.at(0));
}

TEST_CASE("camera scope: the camera's own automatic is woken when it is switched on, by a program or at the open") {
  using Writes = std::vector<std::pair<std::string, int64_t>>;
  auto h = std::make_shared<FakeControls>();
  h->values["power_line_frequency"] = 2;
  CameraScopeSource source = camera(h);
  source.after_automatic = "power_line_frequency";
  CameraScope cam(source);
  cam.set("auto_exposure", 3);
  cam.set("auto_exposure", 3);  // on already: it may be stuck from before
  cam.set("auto_exposure", 1);
  CHECK(h->writes == Writes{{"auto_exposure", 3}, {"power_line_frequency", 2}, {"auto_exposure", 3},
                            {"power_line_frequency", 2}, {"auto_exposure", 1}});
  h->writes.clear();
  depz::sources::apply_initial_controls(*h, nullptr, ojson{{"auto_exposure", 3}}, {}, {{}, "power_line_frequency", {}});
  CHECK(h->writes == Writes{{"auto_exposure", 3}, {"power_line_frequency", 2}});
  h->writes.clear();
  CameraScope other(camera(h));  // a family without the rule
  other.set("auto_exposure", 3);
  CHECK(h->writes == Writes{{"auto_exposure", 3}});
}

TEST_CASE("camera scope: a write goes to the device as a whole number; refusals") {
  auto h = std::make_shared<FakeControls>();
  CameraScope cam(camera(h));
  cam.set("gain", 20.9);  // Python: int(value)
  CHECK(h->values["gain"] == 20);
  CHECK(cam.get("gain").value == 20.0);
  h->refuse.insert("brightness");
  try {
    cam.set("brightness", 5);
    FAIL("no refusal");
  } catch (const DepzError &e) {
    CHECK(e.code() == DEPZ_E_UNAVAILABLE);
  }
  CHECK_THROWS_AS(cam.set("gain", std::nan("")), DepzError);
  h->throws.insert("exposure");
  try {
    cam.set("exposure", 1e9);
    FAIL("no refusal");
  } catch (const DepzError &e) {
    CHECK(e.code() == DEPZ_E_INVALID_ARGUMENT);
  }
}

TEST_CASE("camera scope: the storage controls are read-only (the correction store writes them itself)") {
  auto h = std::make_shared<FakeControls>();
  CameraScope cam(camera(h));
  for (const char *name : {"pan_absolute", "tilt_absolute", "focus_absolute", "zoom_absolute"}) {
    CAPTURE(name);
    CHECK(depz::sources::is_storage_control(name));
    try {
      cam.set(name, 1);
      FAIL("no refusal");
    } catch (const DepzError &e) {
      CHECK(e.code() == DEPZ_E_INVALID_ARGUMENT);
      const ojson d = ojson::parse(e.details());
      CHECK(d["name"] == name);
      CHECK(d["reason"] == "storage_control");
      CHECK(std::string(e.what()) ==
            std::string(name) + " holds the stored calibration correction; it is read-only here (the correction API writes it)");
    }
  }
  CHECK(h->writes.empty());  // nothing reached the device
  CHECK(cam.get("pan_absolute").value == 7.0);  // read as before
  // refused before anything else: also without a handle
  CameraScope none(camera(nullptr));
  try {
    none.set("pan_absolute", 1);
    FAIL("no refusal");
  } catch (const DepzError &e) {
    CHECK(e.code() == DEPZ_E_INVALID_ARGUMENT);
  }
  for (const char *name : {"gain", "exposure", "focus_auto", "brightness"}) CHECK_FALSE(depz::sources::is_storage_control(name));
  // the correction store's path: the source's handle itself, not the scope
  CHECK(h->set("pan_absolute", 9));
  CHECK(cam.get("pan_absolute").value == 9.0);
}

TEST_CASE("camera scope: writes from two scopes on one handle at once (the pipeline's and the source's)") {
  auto h = std::make_shared<FakeControls>();
  const CameraScopeSource view = camera(h);
  std::atomic<int> refused{0};
  auto writer = [&](const char *name, int n) {
    for (int i = 0; i < n; i++) {
      CameraScope cam(view);  // each call makes its scope, as each C entry does
      cam.set(name, i);
      (void)cam.list();
      try {
        cam.set("pan_absolute", i);
      } catch (const DepzError &) {
        refused++;
      }
    }
  };
  std::thread a(writer, "gain", 500), b(writer, "brightness", 500);
  a.join();
  b.join();
  CHECK(h->writes.size() == 1000);
  CHECK(refused == 1000);
  CHECK(h->values["gain"] == 499);
  CHECK(h->values["brightness"] == 499);
  CHECK(h->values["pan_absolute"] == 7);
}

TEST_CASE("py_float: Python's float() of a JSON value") {
  using depz::sources::py_float;
  CHECK(py_float(ojson(3)) == 3.0);
  CHECK(py_float(ojson(2.5)) == 2.5);
  CHECK(py_float(ojson(true)) == 1.0);
  CHECK(py_float(ojson(false)) == 0.0);
  CHECK(py_float(ojson("  42 ")) == 42.0);
  CHECK(py_float(ojson("1e3")) == 1000.0);
  CHECK(py_float(ojson("1_000")) == 1000.0);
  CHECK(py_float(ojson(".5")) == 0.5);
  CHECK(py_float(ojson("-Infinity")) == -INFINITY);
  CHECK(std::isnan(*py_float(ojson("nan"))));
  CHECK(py_float(ojson("1e999")) == INFINITY);
  CHECK_FALSE(py_float(ojson("abc")));
  CHECK_FALSE(py_float(ojson("1__0")));
  CHECK_FALSE(py_float(ojson("0x10")));
  CHECK_FALSE(py_float(ojson("")));
  CHECK_FALSE(py_float(ojson(nullptr)));
  CHECK_FALSE(py_float(ojson::array({1})));
}

TEST_CASE("many values in one call: the switch first, and what it gates is written though it reads the same now") {
  const auto row = [](const char *name, double value, const char *gate) {
    depz_control_t c{};
    c.struct_size = sizeof c;
    std::snprintf(c.name, sizeof c.name, "%s", name);
    std::snprintf(c.auto_companion, sizeof c.auto_companion, "%s", gate);
    c.has_value = 1;
    c.value = value;
    return c;
  };
  std::vector<depz_control_t> now{row("brightness", 0, ""), row("exposure", 284, "auto_exposure"), row("auto_exposure", 3, ""),
                                        row("gain", 20, "auto_exposure"), row("exposure_ms", 9.97, "auto_exposure")};
  const auto text = [&](const char *values) {
    std::string out;
    for (const auto &[n, v] : depz::sources::writes_of(now, ojson::parse(values))) out += n + "=" + v.dump() + " ";
    return out;
  };
  // the automatic's values of this moment, asked for as manual ones, beside an old exposure
  CHECK(text(R"({"exposure": 78, "exposure_ms": 9.97, "gain": 20, "brightness": 0, "auto_exposure": 1})") ==
        "auto_exposure=1 gain=20 exposure_ms=9.97 ");
  // the switch stays: what reads the same is left out
  CHECK(text(R"({"exposure_ms": 9.97, "gain": 21, "auto_exposure": 3, "zzz": 1})") == "gain=21 zzz=1 ");
  CHECK(text(R"({"exposure": 78, "auto_exposure": 1})") == "auto_exposure=1 exposure=78 ");
  // in manual exposure already: written though it reads the same, for that may be the system's copy
  now[2].value = 1;
  CHECK(text(R"({"exposure": 284, "gain": 20, "brightness": 0, "auto_exposure": 1})") == "exposure=284 gain=20 ");
  CHECK(text(R"({"gain": 20})") == "gain=20 ");
  CHECK(text(R"({"gain": 20, "auto_exposure": 3})") == "auto_exposure=3 gain=20 ");  // (refused then, and said so)
}

// The cameras' own firmware: each step of its automatic overwrites the exposure and the gain set by hand, and
// a write of them while it runs is refused.
TEST_CASE("the exposure and the gain given with manual exposure are in force, whatever the automatic did before") {
  struct Firmware final : depz::platform::CameraControls {
    std::map<std::string, int64_t> v{{"auto_exposure", 3}, {"exposure", 150}, {"gain", 95}};
    std::optional<int64_t> get(const std::string &n) override {
      const auto it = v.find(n);
      return n == "gain" ? std::optional<int64_t>(95) : it == v.end() ? std::nullopt : std::optional(it->second);  // Linux: its own copy
    }
    bool set(const std::string &n, int64_t value) override {
      if (n != "auto_exposure" && v["auto_exposure"] != 1) return false;
      v[n] = value;
      return true;
    }
    void close() override {}
    void step() { v["exposure"] = 9984, v["gain"] = 7; }
  };
  const auto in_force = [](Firmware &f) { return std::pair(f.v["exposure"], f.v["gain"]); };
  for (const char *text : {R"({"exposure": 150, "gain": 95, "auto_exposure": 1})", R"({"auto_exposure": 1, "gain": 95, "exposure": 150})"}) {
    const ojson values = ojson::parse(text);
    Firmware opened;
    opened.step();
    depz::sources::apply_initial_controls(opened, nullptr, values, {}, {});
    CHECK(in_force(opened) == std::pair<int64_t, int64_t>(150, 95));

    for (const int64_t before : {3, 1}) {  // the automatic on, or switched off by itself a moment ago
      auto f = std::make_shared<Firmware>();
      f->step();
      f->v["auto_exposure"] = before;
      CameraScopeSource s;
      s.kind = CameraScopeSource::Kind::camera;
      s.family = "varius";
      s.handle = f;
      CameraScope cam(std::move(s));
      for (const auto &[n, v] : depz::sources::writes_of(cam.list(), values)) cam.set(n, v.get<double>());
      CHECK(in_force(*f) == std::pair<int64_t, int64_t>(150, 95));
    }
  }
}

TEST_CASE("initial controls: the switches first, the rest in the order given; what fails warned of and skipped, a refusal skipped quietly") {
  FakeControls h;
  h.refuse.insert("contrast");
  h.throws.insert("hue");
  std::vector<std::string> warned;
  std::vector<std::pair<std::string, double>> taken;
  const ojson values = ojson::parse(
      R"({"exposure": 300, "auto_exposure": 1, "gain": "24", "brightness": true, "contrast": 5, "hue": 9,
          "saturation": "abc", "sharpness": null, "gamma": "nan", "pan_absolute": 3, "white_balance": 4600.7})");
  depz::sources::apply_initial_controls(
      h, nullptr, values, [&](const std::string &m) { warned.push_back(m); },
      {[&](const std::string &n, double v) {
        CHECK((h.writes.empty() || h.writes.back().first != n));  // told before the write
        taken.emplace_back(n, v);
        return [&taken] { taken.pop_back(); };
      }, nullptr, {}});
  const std::vector<std::pair<std::string, int64_t>> want{
      {"auto_exposure", 1}, {"exposure", 300}, {"gain", 24}, {"brightness", 1}, {"white_balance", 4600}};
  CHECK(h.writes == want);  // each as int(float(value))
  const std::vector<std::pair<std::string, double>> heard{
      {"auto_exposure", 1.0}, {"exposure", 300.0}, {"gain", 24.0}, {"brightness", 1.0}, {"white_balance", 4600.7}};
  CHECK(taken == heard);  // the frame timer hears float(value); a refused or failed write is taken back
  const std::vector<std::string> warnings{
      "initial control 'contrast'=5 failed (non-fatal)",  // (refused by the camera)
      "initial control 'hue'=9 failed (non-fatal)",        "initial control 'saturation'='abc' failed (non-fatal)",
      "initial control 'sharpness'=None failed (non-fatal)", "initial control 'gamma'='nan' failed (non-fatal)",
      "initial control 'pan_absolute'=3 failed (non-fatal)"};
  CHECK(warned == warnings);
  CHECK(h.values["pan_absolute"] == 7);
}
