// SPDX-License-Identifier: Apache-2.0
//
// The C++ wrappers of depz.hpp (contracts/sdk/include/depz/depz.hpp) over the C ABI: the
// cameras, the calibration, the catalog's models and the engines, a pipeline's source
// info, last error, calibration, controls and recalibration, on a program's own source and
// on the contract's recording. What the open tree lacks (the closed part) throws UNAVAILABLE.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <depz/depz.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "test_camera.hpp"

#ifndef DEPZ_TEST_WITH_PRIVATE
#define DEPZ_TEST_WITH_PRIVATE 0
#endif

namespace {
// The build's closed part, as a call: MSVC's C4127 (a constant condition, /WX) refuses
// the macro inside a compound condition.
bool with_private() { return DEPZ_TEST_WITH_PRIVATE != 0; }
}  // namespace

namespace {

// A synthetic stereo camera: `count` frames of 2 x 32 x 24 BGR8.
class Synthetic : public depz::FrameSource {
 public:
  explicit Synthetic(int count) : count_(count), pixels_(static_cast<size_t>(kH) * 2 * kW * 3, 0) {}
  void open(depz::SourceInfo &info) override {
    next_ = 0;
    std::snprintf(info.name, sizeof info.name, "synthetic");
    info.width = 2 * kW;
    info.height = kH;
    info.fps = 30.0;
    info.is_live = 1;
    info.is_stereo = 1;
  }
  bool grab(int32_t, depz_image_t &image, int64_t &pts_us) override {
    if (next_ >= count_) throw depz::DepzError(depz::ErrorCode::END_OF_STREAM, "no more frames");
    std::memset(pixels_.data(), next_ * 10, pixels_.size());
    image.data = pixels_.data();
    image.width = 2 * kW;
    image.height = kH;
    image.stride_bytes = 2 * kW * 3;
    image.format = DEPZ_PIX_BGR8;
    pts_us = static_cast<int64_t>(next_++) * 33333;
    return true;
  }

 private:
  static constexpr int kW = 32, kH = 24;
  int count_, next_ = 0;
  std::vector<unsigned char> pixels_;
};

// Synthetic with camera controls (Python: list_camera_controls and a camera_controls
// handle): "gain" a float, "mode" an enum of two members.
class WithControls : public Synthetic {
 public:
  WithControls() : Synthetic(3) {}
  double gain = 1.0;
  bool lists_camera_controls() const override { return true; }
  std::vector<depz::Control> camera_controls() override {
    depz::Control g{};
    std::snprintf(g.name, sizeof g.name, "gain");
    g.type = DEPZ_CONTROL_FLOAT;
    g.writable = g.has_value = 1;
    g.value = gain;
    depz::Control m{};
    std::snprintf(m.name, sizeof m.name, "mode");
    m.type = DEPZ_CONTROL_ENUM;
    m.enum_count = 2;
    m.writable = m.has_value = 1;
    return {g, m};
  }
  std::vector<depz_enum_member_t> camera_control_members(const std::string &name) override {
    if (name != "mode") return {};
    depz_enum_member_t a{}, b{};
    a.value = 0;
    std::snprintf(a.label, sizeof a.label, "manual");
    b.value = 1;
    std::snprintf(b.label, sizeof b.label, "auto");
    return {a, b};
  }
  bool has_camera_control_handle() const override { return true; }
  std::optional<double> camera_control_get(const std::string &name) override {
    if (name == "gain") return gain;
    return std::nullopt;
  }
  bool camera_control_set(const std::string &name, double value) override {
    if (name != "gain") return false;
    gain = value;
    return true;
  }
};

// The contract's recording; empty without it (the open tree alone: contracts/ is not published).
std::string recording() {
  const char *dir = std::getenv("DEPZ_CONTRACTS_DIR");
  if (dir == nullptr) return std::string();
  const std::string path = std::string(dir) + "/recording/tiny_stereo.mkv";
  return std::ifstream(path).good() ? path : std::string();
}

// The code a call failed with (OK when it did not).
template <class F>
depz::ErrorCode code_of(F &&f) {
  try {
    f();
    return depz::ErrorCode::OK;
  } catch (const depz::DepzError &e) {
    return e.code();
  }
}

}  // namespace

TEST_CASE("errors and calibrations: a source without a calibration hands out an empty one") {
  depz::Context ctx = depz::Context::create();
  depz::Source src = depz::make_source(ctx, std::make_unique<Synthetic>(1));
  // depz_source_base_calibration / _active_calibration say DEPZ_E_UNAVAILABLE: an empty handle
  CHECK_FALSE(src.base_calibration());
  CHECK_FALSE(src.active_calibration());
  // a replay call on a source that is not a recording fails with the C call's code
  CHECK(code_of([&] { src.pause(); }) == depz::ErrorCode::INVALID_ARGUMENT);
  CHECK(std::string(depz::code_name(depz::ErrorCode::CAMERA_NOT_FOUND)) == "camera_not_found");
}

// The scan and the find resolve attached cameras: with the closed part that reads each
// camera's flash (requests to the camera), so only with the leave of DEPZ_TEST_CAMERA_SERIAL
// there (tests/hardware_gate.cmake); the open build reads sysfs alone.
TEST_CASE("cameras: scan_cameras, find_camera, CameraInfo, its modes and calibration") {
  depz::Context ctx = depz::Context::create();
  const char *serial = std::getenv("DEPZ_TEST_CAMERA_SERIAL");
  REQUIRE_FALSE(no_test_may_touch(serial));
  // (resolves no camera: none has this serial)
  CHECK(code_of([&] { (void)depz::find_camera(ctx, "NOSUCHSERIAL"); }) == depz::ErrorCode::CAMERA_NOT_FOUND);
  if (DEPZ_TEST_WITH_PRIVATE) {
    if (serial == nullptr || *serial == '\0') {
      MESSAGE("skipped: the closed build reads the camera's flash; DEPZ_TEST_CAMERA_SERIAL names the one it may read");
      return;
    }
    depz::CameraInfo cam = depz::find_camera(ctx, serial);
    CHECK(cam.serial().size() > 0);
    CHECK(cam.modes().size() > 0);
    CHECK(cam.mode().is_default == 1);
    depz::Calibration cal = cam.base_calibration();
    CHECK(cal.is_stereo() == cam.is_stereo());
    CHECK(cal.to_json().front() == '{');
    return;
  }
  const std::vector<depz::CameraStatus> all = depz::scan_cameras(ctx);
  for (const depz::CameraStatus &st : all) {
    CAPTURE(st.serial);
    CHECK(st.usable() == st.camera.has_value());
    if (!st.usable()) {
      CHECK(st.code != depz::ErrorCode::OK);
      CHECK(st.message == depz::code_name(st.code));
      continue;
    }
    CHECK(st.camera->serial() == st.serial);
    CHECK(st.camera->modes().size() > 0);
  }
}

TEST_CASE("models and engines: list_models, describe_engines") {
  depz::Context ctx = depz::Context::create();
  std::vector<depz::ModelInfo> models;
  const depz::ErrorCode got = code_of([&] { models = depz::list_models(ctx); });
  if (!with_private() && got != depz::ErrorCode::OK) {
    CHECK(got == depz::ErrorCode::UNAVAILABLE);  // the catalog is in the closed part
  } else {
    REQUIRE(got == depz::ErrorCode::OK);
    bool sgbm = false, recommended_stereo = false, recommended_mono = false;
    for (const depz::ModelInfo &m : models) {
      CHECK(!m.slug.empty());
      CAPTURE(m.slug);
      // default_for: "stereo" / "mono" / "" (Python: None), with its variant (contracts/models.json)
      CHECK((m.default_for.empty() || m.default_for == "stereo" || m.default_for == "mono"));
      CHECK(m.default_for.empty() == m.default_variant.empty());
      // depth_output: a stereo model's depth is metres; a monocular one says which it gives
      CHECK((m.depth_output == "metric" || m.depth_output == "relative_inverse"));
      if (!m.mono) CHECK(m.depth_output == "metric");
      if (m.slug == "depth-anything-v2-small") CHECK(m.depth_output == "relative_inverse");
      if (m.slug == "lite-any-stereo") {
        recommended_stereo = true;
        CHECK(m.default_for == "stereo");
        CHECK(m.default_variant == "v2-s-640x384");
        CHECK(!m.mono);
      }
      if (m.slug == "metric3d-v2-vit-small") {
        recommended_mono = true;
        CHECK(m.default_for == "mono");
        CHECK(m.default_variant == "vit-small-504x504");
        CHECK(m.mono);
        CHECK(m.outputs_depth);
        CHECK(m.depth_output == "metric");
      }
      // a licence URL only with a licence
      if (m.licence.empty()) CHECK(m.licence_url.empty());
      if (m.slug != "sgbm") continue;
      sgbm = true;
      CHECK(!m.neural);
      bool v360 = false;
      for (const depz::ModelVariantInfo &v : m.variants) v360 = v360 || std::string(v.slug) == "360x640";
      CHECK(v360);
    }
    CHECK(sgbm);
    CHECK(recommended_stereo);
    CHECK(recommended_mono);
  }
  // open: every build lists the engines, those whose plugin is not here as not available
  const std::vector<depz::EngineInfo> engines = depz::describe_engines(ctx);
  CHECK(!engines.empty());
  for (const depz::EngineInfo &e : engines) {
    CHECK(std::strlen(e.slug) > 0);
    CHECK((e.available == 0 || e.available == 1));
  }
}

TEST_CASE("models: is_model_cached and download_model are the C calls, their failures DepzError") {
  depz::Context ctx = depz::Context::create();
  // the model base is in the closed part: the open build says UNAVAILABLE; with it, a model
  // the catalog does not have is NOT_FOUND, and nothing is downloaded
  const depz::ErrorCode want = DEPZ_TEST_WITH_PRIVATE ? depz::ErrorCode::NOT_FOUND : depz::ErrorCode::UNAVAILABLE;
  CHECK(code_of([&] { (void)depz::is_model_cached(ctx, "no-such-model", "360x640"); }) == want);
  int calls = 0;
  const depz_progress_fn count = [](void *u, const char *, int64_t, int64_t) -> int32_t {
    ++*static_cast<int *>(u);
    return 0;
  };
  CHECK(code_of([&] { depz::download_model(ctx, "no-such-model", "360x640", nullptr, 0, 0, count, &calls); }) == want);
  CHECK(calls == 0);
#if DEPZ_TEST_WITH_PRIVATE
  // the files it fetched, as depz_model_files gives them: none for a classical matcher
  CHECK(depz::download_model(ctx, "sgbm", "360x640").empty());
#endif
}

TEST_CASE("models: the model queries and an engine slug's parts are the C calls, escapes read") {
  depz::Context ctx = depz::Context::create();
  const depz::EngineSlug e = depz::parse_engine_slug("openvino-GPU.0");
  CHECK(e.kind == "openvino");
  CHECK(e.device_or_ep == "GPU.0");
  CHECK(depz::parse_engine_slug("MNN").device_or_ep.empty());
  CHECK_THROWS_AS(depz::parse_engine_slug("-x"), depz::DepzError);
  // built outside the CHECK: MSVC's preprocessor misreads a raw string with \" in a macro argument
  const std::string object = R"({"kind": "a\"b", "device_or_ep": "c\\d"})";
  const auto pairs = depz::detail::string_object(object);
  REQUIRE(pairs.size() == 2);
  CHECK(pairs[0].second == "a\"b");
  CHECK(pairs[1].second == "c\\d");
  CHECK_THROWS_AS(depz::detail::string_object("[]"), depz::DepzError);
  CHECK_THROWS_AS(depz::model_input_sizes(ctx, "no_such_model"), depz::DepzError);
  // the catalog is in the closed part: the open build says UNAVAILABLE; with it, a classical
  // matcher has no file
  if (with_private())
    CHECK(depz::model_files(ctx, "sgbm", "360x640").empty());
  else
    CHECK(code_of([&] { (void)depz::model_files(ctx, "sgbm", "360x640"); }) == depz::ErrorCode::UNAVAILABLE);
}

TEST_CASE("pipeline: a stream that is on brings what it needs (Python: set_stream_enabled)") {
  depz::Context ctx = depz::Context::create();
  depz::Source src = depz::make_source(ctx, std::make_unique<Synthetic>(3));
  depz::PipelineConfig pc = depz::pipeline_config();
  pc.streams = DEPZ_STREAM_DEPTH;
  depz::Pipeline p = depz::Pipeline::create(src, {}, &pc);
  REQUIRE(p.info().streams == uint32_t(DEPZ_STREAM_DEPTH));
  // depth needs it, though it is off
  CHECK(code_of([&] { p.set_stream_enabled(DEPZ_STREAM_DISPARITY, false); }) == depz::ErrorCode::INVALID_ARGUMENT);
  p.set_stream_enabled(DEPZ_STREAM_DEPTH, true);
  CHECK(p.info().streams == uint32_t(DEPZ_STREAM_DEPTH | DEPZ_STREAM_DISPARITY));
  p.set_stream_enabled(DEPZ_STREAM_DISPARITY, false, true);
  CHECK(p.info().streams == 0u);
}

TEST_CASE("pipeline: source_info, last_error, controls, recalibration on a program's own source") {
  depz::Context ctx = depz::Context::create();
  depz::Source src = depz::make_source(ctx, std::make_unique<Synthetic>(3));
  depz::Pipeline p = depz::Pipeline::create(src, {});
  p.start();
  depz::Frame f = p.next(2000);
  CHECK(f);
  const depz::SourceInfo si = p.source_info();
  CHECK(std::string(si.name) == "synthetic");
  CHECK(si.is_stereo == 1);
  CHECK(!p.last_error().has_value());
  // a program's own source has no calibration
  CHECK(code_of([&] { (void)p.active_calibration(); }) == depz::ErrorCode::UNAVAILABLE);
  // the pipeline's controls: listed, each one read back by name
  depz::ControlSet pc = p.controls(DEPZ_SCOPE_PIPELINE);
  CHECK(pc.scope() == DEPZ_SCOPE_PIPELINE);
  const std::vector<depz::Control> list = pc.list();
  CHECK(!list.empty());
  for (const depz::Control &c : list) {
    CAPTURE(c.name);
    CHECK(std::string(pc.get(c.name).name) == c.name);
    if (c.type == DEPZ_CONTROL_ENUM) CHECK(pc.enum_values(c.name).size() == static_cast<size_t>(c.enum_count));
  }
  CHECK(code_of([&] { (void)pc.get("no_such_control"); }) != depz::ErrorCode::OK);
  // recalibration of a source without a calibration: unavailable, said by status or by code
  depz::RecalibrationStatus rs{};
  const depz::ErrorCode rc = code_of([&] { rs = p.recalibration().status(); });
  if (rc == depz::ErrorCode::OK) {
    CHECK(rs.available == 0);
  } else {
    CHECK(rc == depz::ErrorCode::UNAVAILABLE);
  }
  p.stop();
}

TEST_CASE("a program's source's camera controls: FrameSource's hooks are the camera scope") {
  depz::Context ctx = depz::Context::create();
  auto impl = std::make_unique<WithControls>();
  WithControls *w = impl.get();
  depz::Source src = depz::make_source(ctx, std::move(impl));
  depz::Pipeline p = depz::Pipeline::create(src, {});
  depz::ControlSet cam = p.controls(DEPZ_SCOPE_CAMERA);
  CHECK(cam.list().size() == 2);
  cam.set("gain", 2.5);  // as given: not truncated
  CHECK(w->gain == 2.5);
  CHECK(cam.get("gain").value == 2.5);
  const std::vector<depz_enum_member_t> members = cam.enum_values("mode");
  REQUIRE(members.size() == 2);
  CHECK(std::string(members[1].label) == "auto");
  CHECK(code_of([&] { cam.set("mode", 1); }) == depz::ErrorCode::UNAVAILABLE);  // the camera refused it
  CHECK(code_of([&] { cam.set("pan_absolute", 1); }) == depz::ErrorCode::INVALID_ARGUMENT);
}

// A source whose 40 camera controls (41-byte names) refuse every write and count them: a
// reset's refused list is far past the 256 bytes a getter's first try gives.
class Counting : public Synthetic {
 public:
  Counting() : Synthetic(1) {
    for (int i = 0; i < 40; i++) {
      char n[48];
      std::snprintf(n, sizeof n, "control_%02d_%s", i, std::string(30, 'x').c_str());
      names.emplace_back(n);
    }
  }
  std::vector<std::string> names;
  std::map<std::string, int> writes;
  bool lists_camera_controls() const override { return true; }
  std::vector<depz::Control> camera_controls() override {
    std::vector<depz::Control> v;
    for (const std::string &n : names) {
      depz::Control c{};
      std::snprintf(c.name, sizeof c.name, "%s", n.c_str());
      c.type = DEPZ_CONTROL_FLOAT;
      c.writable = c.has_value = c.has_default = 1;
      c.min = 0;
      c.max = 8;
      c.value = 5;
      c.default_value = 1;
      v.push_back(c);
    }
    return v;
  }
  bool has_camera_control_handle() const override { return true; }
  std::optional<double> camera_control_get(const std::string &) override { return 5.0; }
  bool camera_control_set(const std::string &name, double) override {
    writes[name]++;
    return false;
  }
};

TEST_CASE("ControlSet::set_many is one call: every control written once, a refused list past 256 bytes") {
  depz::Context ctx = depz::Context::create();
  auto impl = std::make_unique<Counting>();
  Counting *w = impl.get();
  depz::Source src = depz::make_source(ctx, std::move(impl));
  depz::Pipeline p = depz::Pipeline::create(src, {});
  depz::ControlSet cam = p.controls(DEPZ_SCOPE_CAMERA);
  std::vector<std::pair<std::string, depz::ControlValue>> values;
  std::vector<std::string> all;
  for (const std::string &n : w->names) values.emplace_back(n, 2.0);
  for (int i = 0; i < 20; i++) values.emplace_back("no_such_control_" + std::to_string(i) + std::string(48, 'y'), 1);
  for (const auto &v : values) all.push_back(v.first);
  std::vector<std::string> refused = cam.set_many(values);
  size_t bytes = 0;
  for (const std::string &n : refused) bytes += n.size() + 3;
  CHECK(bytes > 256);
  std::sort(refused.begin(), refused.end());
  std::sort(all.begin(), all.end());
  CHECK(refused == all);
  // a program's source is asked for every name (the unknown ones too): each once
  REQUIRE(w->writes.size() == all.size());
  for (const auto &[name, n] : w->writes) CHECK_MESSAGE(n == 1, name << " written " << n << " times by one set_many");
}

TEST_CASE("ControlSet::set_many: the values in force, the names not applied") {
  depz::Context ctx = depz::Context::create();
  auto impl = std::make_unique<WithControls>();
  WithControls *w = impl.get();
  depz::Source src = depz::make_source(ctx, std::move(impl));
  depz::Pipeline p = depz::Pipeline::create(src, {});
  depz::ControlSet cam = p.controls(DEPZ_SCOPE_CAMERA);
  const std::vector<std::string> refused = cam.set_many({{"gain", 3.5}, {"mode", 1}, {"no \"such\"", "x"}});
  CHECK(w->gain == 3.5);
  CHECK(refused == std::vector<std::string>{"mode", "no \"such\""});
  CHECK(cam.set_many({}).empty());
}

TEST_CASE("A refused list past its room: internal, details cap and needed, no second call") {
  int calls = 0;
  try {
    depz::detail::once({"abc"}, 0, [&](char *, size_t, size_t *needed) {
      ++calls;
      *needed = 1000;
      return DEPZ_E_INVALID_ARGUMENT;
    });
    FAIL("a lost list taken");
  } catch (const depz::DepzError &e) {
    CHECK(e.code() == depz::ErrorCode::INTERNAL);
    CHECK(std::string(e.what()).find("refused list lost") != std::string::npos);
    CHECK(e.details() == "{\"cap\": " + std::to_string(3 + 6 * 3 + 3) + ", \"needed\": 1000}");
  }
  CHECK(calls == 1);
}

TEST_CASE("ControlValue: every integer type is one overload; NaN and the infinities refused") {
  CHECK(depz::ControlValue(3).json() == "3");
  CHECK(depz::ControlValue(3L).json() == "3");
  CHECK(depz::ControlValue(-3LL).json() == "-3");
  CHECK(depz::ControlValue(7u).json() == "7");
  CHECK(depz::ControlValue(int64_t{1} << 40).json() == "1099511627776");
  CHECK(depz::ControlValue(true).json() == "true");
  CHECK(depz::ControlValue(0.5).json() == "0.5");
  CHECK(depz::ControlValue(0.25f).json() == "0.25");
  for (const double bad : {std::nan(""), HUGE_VAL, -HUGE_VAL}) {
    try {
      depz::ControlValue v(bad);
      FAIL("a non-finite value taken: " << v.json());
    } catch (const depz::DepzError &e) {
      CHECK(e.code() == depz::ErrorCode::INVALID_ARGUMENT);
    }
  }
}

TEST_CASE("ControlSet::reset is one call: every control written once, a refused list past 256 bytes") {
  depz::Context ctx = depz::Context::create();
  auto impl = std::make_unique<Counting>();
  Counting *w = impl.get();
  depz::Source src = depz::make_source(ctx, std::move(impl));
  depz::Pipeline p = depz::Pipeline::create(src, {});
  depz::ControlSet cam = p.controls(DEPZ_SCOPE_CAMERA);
  std::vector<std::string> refused = cam.reset();
  std::sort(refused.begin(), refused.end());
  CHECK(refused == w->names);  // the names are made in order
  REQUIRE(w->writes.size() == w->names.size());
  for (const auto &[name, n] : w->writes) CHECK_MESSAGE(n == 1, name << " written " << n << " times by one reset");
}

TEST_CASE("pipeline on the contract's recording: the calibration in force and the replay options") {
  const std::string path = recording();
  if (path.empty()) {
    MESSAGE("skipped: no contracts/recording/tiny_stereo.mkv (DEPZ_CONTRACTS_DIR)");
    return;
  }
  depz::Context ctx = depz::Context::create();
  depz::ReplayOptions ro = depz::replay_options();
  ro.replay_mode = DEPZ_REPLAY_EVERY_FRAME;
  ro.pace_playback = DEPZ_SWITCH_OFF;
  depz::Source src = depz::mkv_source(ctx, path, &ro);
  depz::PipelineConfig pc = depz::pipeline_config();
  pc.output_drop_policy = DEPZ_DROP_BLOCK;
  depz::Pipeline p = depz::Pipeline::create(src, {}, &pc);
  p.start();
  int frames = 0;
  for (;;) {
    try {
      (void)p.next(5000);
      frames++;
    } catch (const depz::DepzError &e) {
      CHECK(e.code() == depz::ErrorCode::END_OF_STREAM);
      break;
    }
  }
  CHECK(frames > 0);
  CHECK(p.source_info().is_stereo == 1);
  // reset: the names not applied, as strings; none for the pipeline's own controls
  const std::vector<std::string> refused = p.controls(DEPZ_SCOPE_PIPELINE).reset();
  CHECK(refused.empty());
  // built outside the CHECK: MSVC's preprocessor misreads a raw string with \" in a macro argument
  const std::string escaped = R"(["a", "b\"c", "\u0041"])";
  const std::vector<std::string> parsed = depz::detail::string_array(escaped);
  const std::vector<std::string> expected{"a", "b\"c", "A"};
  CHECK(parsed == expected);
  CHECK_THROWS_AS(depz::detail::string_array("{}"), depz::DepzError);
  if (DEPZ_TEST_WITH_PRIVATE) {
    depz::Calibration cal = p.active_calibration();
    CHECK(cal.is_stereo());
    CHECK(std::isfinite(cal.baseline_m()));
    CHECK(cal.baseline_m() > 0);
    CHECK(!cal.lens_model().empty());
    CHECK(cal.image_width() > 0);
    CHECK(cal.focal_native_px() > 0);
    const std::string json = cal.to_json();
    CHECK(json.front() == '{');
    // the same calibration from its JSON: the same focal length, and no canvas (NaN)
    const depz::Calibration again = depz::Calibration::from_json(json);
    CHECK(again.focal_native_px() == doctest::Approx(cal.focal_native_px()));
    CHECK(std::isnan(again.focal_canvas_px()));
    CHECK(p.recalibration().history().size() < 1000);  // records: abi_recalibration.cpp
  } else {
    CHECK(code_of([&] { (void)p.active_calibration(); }) == depz::ErrorCode::UNAVAILABLE);
  }
  p.stop();
}

namespace {

// A model with asynchronous runs (depz::Model::asynchronous): each run done at once, its map
// the run's number + 1; the calls counted.
class AsyncModel : public depz::Model {
 public:
  struct Counts {
    std::atomic<int> submits{0}, waits{0}, completes{0}, cancels{0}, infers{0}, runs_alive{0};
  };
  explicit AsyncModel(Counts &c) : c_(c) {}
  std::string slug() const override { return "async-cpp"; }
  int32_t max_concurrent_runs() const override { return 2; }
  bool asynchronous() const override { return true; }
  void infer(const depz_image_t &, const depz_image_t *, float *, int32_t) override { c_.infers++; }

  struct NumberedRun : Run {
    NumberedRun(int n, Counts &c) : number(n), counts(c) { counts.runs_alive++; }
    ~NumberedRun() override { counts.runs_alive--; }
    int number;
    Counts &counts;
  };
  std::unique_ptr<Run> submit(const depz_image_t &, const depz_image_t *right) override {
    if (right == nullptr) throw depz::DepzError(depz::ErrorCode::MODEL_NEEDS_STEREO, "a stereo model");
    return std::make_unique<NumberedRun>(c_.submits++, c_);
  }
  bool wait(Run &, int32_t) override {
    c_.waits++;
    return true;
  }
  void complete(Run &run, float *out, int32_t stride) override {
    c_.completes++;
    const auto value = static_cast<float>(static_cast<NumberedRun &>(run).number + 1);
    for (int32_t y = 0; y < 24; y++)
      for (int32_t x = 0; x < 32; x++)
        reinterpret_cast<float *>(reinterpret_cast<char *>(out) + static_cast<ptrdiff_t>(y) * stride)[x] = value;
  }
  void cancel(Run &) noexcept override { c_.cancels++; }

 private:
  Counts &c_;
};

}  // namespace

TEST_CASE("calibration: view_direction_of_raw is the C call (contracts/view/view_vectors.json c_abi)") {
  const char *dir = std::getenv("DEPZ_CONTRACTS_DIR");
  if (!with_private() || dir == nullptr) {
    MESSAGE("skipped: no calibration codec or no DEPZ_CONTRACTS_DIR");
    return;
  }
  std::ifstream wf(std::string(dir) + "/calibration/sdk_json_vectors.json"), vf(std::string(dir) + "/view/view_vectors.json");
  REQUIRE(wf.good());
  REQUIRE(vf.good());
  const nlohmann::json wires = nlohmann::json::parse(wf), v = nlohmann::json::parse(vf);
  auto wire_of = [&](const std::string &name) {
    for (const auto &c : wires.at("cases"))
      if (c.at("case") == name) return c.at("wire").dump();
    FAIL("no wire for " << name);
    return std::string();
  };
  int n = 0;
  for (const auto &c : v.at("c_abi").at("view_direction_of_raw")) {
    const std::string name = c.at("case").get<std::string>();
    INFO(name);
    const depz::Calibration cal =
        depz::Calibration::from_json(c.contains("wire") ? c.at("wire").dump() : wire_of(name));
    for (const auto &e : c.at("points")) {
      INFO(e.dump());
      const auto got = cal.view_direction_of_raw(e.at("x").get<double>(), e.at("y").get<double>(),
                                                 e.at("eye") == "right" ? DEPZ_EYE_RIGHT : DEPZ_EYE_LEFT);
      REQUIRE(got.has_value());
      if (e.at("azimuth_deg").is_null()) {
        CHECK(std::isnan(got->first));
        CHECK(std::isnan(got->second));
      } else {
        CHECK(got->first == doctest::Approx(e.at("azimuth_deg").get<double>()).epsilon(1e-7));
        CHECK(got->second == doctest::Approx(e.at("elevation_deg").get<double>()).epsilon(1e-7));
      }
      n++;
    }
    CHECK(code_of([&] { (void)cal.view_direction_of_raw(std::nan(""), 10.0); }) == depz::ErrorCode::INVALID_ARGUMENT);
  }
  CHECK(n > 0);
  CHECK(!depz::Calibration::from_json(wire_of("opencv8_stereo")).view_direction_of_raw(10.0, 10.0).has_value());
}

TEST_CASE("calibration: eye_rectification is the C call (contracts/calibration/api_vectors.json eyes)") {
  const char *dir = std::getenv("DEPZ_CONTRACTS_DIR");
  if (!with_private() || dir == nullptr) {
    MESSAGE("skipped: no calibration codec or no DEPZ_CONTRACTS_DIR");
    return;
  }
  std::ifstream wf(std::string(dir) + "/calibration/sdk_json_vectors.json"),
      vf(std::string(dir) + "/calibration/api_vectors.json");
  REQUIRE(wf.good());
  REQUIRE(vf.good());
  const nlohmann::json wires = nlohmann::json::parse(wf), v = nlohmann::json::parse(vf);
  auto wire_of = [&](const std::string &name) {
    for (const auto &c : wires.at("cases"))
      if (c.at("case") == name) return c.at("wire").dump();
    FAIL("no wire for " << name);
    return std::string();
  };
  const auto close = [](const double *got, const nlohmann::json &want, const char *what) {
    REQUIRE(want.size() > 0);
    for (size_t i = 0; i < want.size(); i++) {
      INFO(what << "[" << i << "]");
      CHECK(got[i] == doctest::Approx(want[i].get<double>()).epsilon(1e-9));
    }
  };
  int n = 0;
  for (const auto &c : v.at("calibrations")) {
    const std::string name = c.at("case").get<std::string>();
    INFO(name);
    const depz::Calibration cal = depz::Calibration::from_json(wire_of(name));
    for (const auto &[key, eye] : {std::pair<const char *, depz_eye>{"left", DEPZ_EYE_LEFT}, {"right", DEPZ_EYE_RIGHT}}) {
      const nlohmann::json &want = c.at("eyes").at(key);
      INFO(key);
      if (want.contains("refused")) {
        const depz::ErrorCode code = code_of([&] { (void)cal.eye_rectification(eye); });
        CHECK(code == (want.at("refused") == "unavailable" ? depz::ErrorCode::UNAVAILABLE
                                                            : depz::ErrorCode::INVALID_ARGUMENT));
        continue;
      }
      const depz_eye_rectification_t got = cal.eye_rectification(eye);
      CHECK(got.width == want.at("width").get<int>());
      CHECK(got.height == want.at("height").get<int>());
      close(got.K, want.at("K"), "K");
      close(got.D, want.at("D"), "D");
      close(got.R, want.at("R"), "R");
      close(got.P, want.at("P"), "P");
      n++;
    }
  }
  CHECK(n > 0);
  const depz::Calibration stereo = depz::Calibration::from_json(wire_of("opencv8_stereo"));
  const depz_eye_rectification_t def = stereo.eye_rectification(), left = stereo.eye_rectification(DEPZ_EYE_LEFT);
  CHECK(std::memcmp(def.K, left.K, sizeof left.K) == 0);  // the default eye is the left
  CHECK(code_of([&] { (void)stereo.eye_rectification(7); }) == depz::ErrorCode::INVALID_ARGUMENT);
}

// Frame::calibration (depz_frame_calibration; Python: FramePacket.calibration, test_frame_calibration.py): on a
// recording whose calibration changes while it plays, each frame's intrinsics are its own calibration's canvas, and a
// change made after the frame came out does not reach it.
TEST_CASE("pipeline: each frame carries the calibration it was rectified with, a snapshot") {
  const char *dir = std::getenv("DEPZ_CONTRACTS_DIR");
  const std::string clip = dir == nullptr ? std::string() : std::string(dir) + "/recording/live/live_calibration.mkv";
  if (!DEPZ_TEST_WITH_PRIVATE || clip.empty() || !std::ifstream(clip).good()) {
    MESSAGE("skipped: the closed part and contracts/recording/live/live_calibration.mkv (DEPZ_CONTRACTS_DIR)");
    return;
  }
  depz::Context ctx = depz::Context::create();
  depz::ReplayOptions ro = depz::replay_options();
  ro.replay_mode = DEPZ_REPLAY_EVERY_FRAME;
  ro.pace_playback = DEPZ_SWITCH_OFF;
  ro.loop = DEPZ_SWITCH_OFF;
  depz::Source src = depz::mkv_source(ctx, clip, &ro);
  depz::PipelineConfig pc = depz::pipeline_config();
  pc.output_drop_policy = DEPZ_DROP_BLOCK;
  depz::Pipeline p = depz::Pipeline::create(src, {}, &pc);
  p.start();
  std::vector<depz::Frame> frames;
  for (;;) {
    try {
      frames.push_back(p.next(5000));
    } catch (const depz::DepzError &e) {
      CHECK(e.code() == depz::ErrorCode::END_OF_STREAM);
      break;
    }
  }
  REQUIRE(frames.size() >= 5);
  std::set<double> focals;
  for (const depz::Frame &f : frames) {
    const std::optional<depz::Calibration> c = f.calibration();
    REQUIRE(c.has_value());
    CHECK(f.info().intrinsics_fx == c->focal_canvas_px());
    focals.insert(c->focal_canvas_px());
  }
  CHECK(focals.size() >= 2);  // the recording does change it
  const double focal = frames.front().calibration()->focal_canvas_px();
  p.controls(DEPZ_SCOPE_CALIBRATION).set("rectify_alpha", 1.0);
  CHECK(p.active_calibration().focal_canvas_px() != focal);    // the pipeline moved on
  CHECK(frames.front().calibration()->focal_canvas_px() == focal);  // the frame's snapshot did not
  p.stop();
}

// Frame::point_time_ns / point_time_offsets_ns (depz_frame_point_time, depz_frame_point_time_offsets; Python:
// FramePacket.point_time_ns, test_point_time.py) on replays: 720 captured rows, eyes of 36 delivered ones; a
// Varius V's run along the columns, by its firmware. The rule on every layout and canvas: parity point-time.
TEST_CASE("frames: the time of a point of a picture, by the recording's eye layout") {
  class ConstantDisparity : public depz::Stage {
   public:
    std::string name() const override { return "disparity"; }
    uint32_t streams() const override { return DEPZ_STREAM_DISPARITY; }
    void process(depz::Frame &f) override {
      const depz_image_t like = f.image(DEPZ_IMAGE_RECTIFIED_LEFT);
      const std::vector<float> d(static_cast<size_t>(like.width) * static_cast<size_t>(like.height), 1.5f);
      auto im = depz::detail::record<depz_image_t>();
      im.data = d.data();
      im.width = like.width;
      im.height = like.height;
      im.stride_bytes = like.width * 4;
      im.format = DEPZ_PIX_F32;
      f.put_image(DEPZ_IMAGE_DISPARITY, im);
    }
  };
  const char *dir = std::getenv("DEPZ_CONTRACTS_DIR");
  struct Clip {
    const char *name;
    int turn_left, turn_right;
  };
  int ran = 0;
  for (const Clip &clip : {Clip{"tiny_stereo", 0, 0}, Clip{"tiny_varius_v", 90, -90}, Clip{"tiny_varius_v_f3", -90, -90}}) {
    const std::string path = dir == nullptr ? std::string() : std::string(dir) + "/recording/" + clip.name + ".mkv";
    if (path.empty() || !std::ifstream(path).good()) continue;
    CAPTURE(clip.name);
    depz::Context ctx = depz::Context::create();
    depz::ReplayOptions ro = depz::replay_options();
    ro.replay_mode = DEPZ_REPLAY_EVERY_FRAME;
    ro.pace_playback = DEPZ_SWITCH_OFF;
    ro.loop = DEPZ_SWITCH_OFF;
    {
      depz::Source alone = depz::mkv_source(ctx, path, &ro);
      alone.open();
      const depz::Frame grabbed = alone.grab(2000);
      CHECK(code_of([&] { (void)grabbed.point_time_ns(1, 1, DEPZ_PICTURE_RAW); }) == depz::ErrorCode::UNAVAILABLE);
      alone.close();
    }
    depz::Source src = depz::mkv_source(ctx, path, &ro);
    depz::StageHandle stage = depz::make_stage(std::make_unique<ConstantDisparity>());
    depz::PipelineConfig pc = depz::pipeline_config();
    pc.output_drop_policy = DEPZ_DROP_BLOCK;
    pc.streams = DEPZ_STREAM_RAW | DEPZ_STREAM_RECTIFIED | (DEPZ_TEST_WITH_PRIVATE ? DEPZ_STREAM_DISPARITY : 0);
    depz::Pipeline p = depz::Pipeline::create(src, {&stage}, &pc);
    p.start();
    const depz::Frame f = p.next(5000), g = p.next(5000);
    p.stop();
    ran++;
    const depz::FrameTiming t = f.timing();
    REQUIRE(t.rows == 720);
    for (const depz_eye eye : {DEPZ_EYE_LEFT, DEPZ_EYE_RIGHT}) {
      const int turn = eye == DEPZ_EYE_LEFT ? clip.turn_left : clip.turn_right;
      const depz_image_t im = f.image(eye == DEPZ_EYE_LEFT ? DEPZ_IMAGE_LEFT : DEPZ_IMAGE_RIGHT);
      const double x = 5, y = 9;
      const double place = turn == 0 ? (y + 0.5) / im.height : turn == 90 ? (x + 0.5) / im.width : 1 - (x + 0.5) / im.width;
      const depz::PointTime one = f.point_time_ns(x, y, DEPZ_PICTURE_RAW, eye);
      REQUIRE(one.valid);
      CHECK(std::abs(static_cast<double>(one.start_ns - t.exposure_start_ns) -
                     (place * 720 - 0.5) * static_cast<double>(t.row_time_ns)) <= 1.0);
      CHECK(one.middle_ns == one.start_ns + t.exposure_ns / 2);
      CHECK(one.end_ns == one.start_ns + t.exposure_ns);
      CHECK(one.uncertainty_ns == t.timestamp_uncertainty_ns + t.exposure_uncertainty_ns / 2);
      const depz_image_t o = f.point_time_offsets_ns(DEPZ_PICTURE_RAW, eye);
      CHECK(o.width == im.width);
      CHECK(o.height == im.height);
      CHECK(o.format == DEPZ_PIX_F32);
      const float at = static_cast<const float *>(o.data)[9 * o.width + 5];
      CHECK(std::abs(static_cast<double>(at) - static_cast<double>(one.start_ns - t.exposure_start_ns)) <= 4.0);
      CHECK(g.point_time_offsets_ns(DEPZ_PICTURE_RAW, eye).data == o.data);  // one map for the frames of a canvas
    }
    CHECK(f.point_time_ns(5, 9, DEPZ_PICTURE_RAW).start_ns == f.point_time_ns(5, 9, DEPZ_PICTURE_RAW, DEPZ_EYE_LEFT).start_ns);
    // a point outside has no time, the others keep theirs
    const depz::PointTimes many = f.point_time_ns({5, -1, std::nan(""), 5}, {9, 5, 5, 1e9}, DEPZ_PICTURE_RAW);
    REQUIRE(many.size() == 4);
    CHECK(many.valid(0));
    CHECK(many.start_ns[0] == f.point_time_ns(5, 9, DEPZ_PICTURE_RAW).start_ns);
    for (size_t i = 1; i < 4; i++) {
      CHECK_FALSE(many.valid(i));
      CHECK(many.middle_ns[i] == INT64_MIN);
      CHECK(many.end_ns[i] == depz::PointTime::NO_TIME_NS);
    }
    CHECK_FALSE(f.point_time_ns(-3, 5, DEPZ_PICTURE_RAW).valid);
    // refusals; what is not wanted may be null; no points is no error
    CHECK(code_of([&] { (void)f.point_time_ns(1, 1, 0); }) == depz::ErrorCode::INVALID_ARGUMENT);
    CHECK(code_of([&] { (void)f.point_time_ns(1, 1, 4); }) == depz::ErrorCode::INVALID_ARGUMENT);
    CHECK(code_of([&] { (void)f.point_time_offsets_ns(0); }) == depz::ErrorCode::INVALID_ARGUMENT);
    CHECK(code_of([&] { (void)f.point_time_ns(1, 1, DEPZ_PICTURE_RAW, 7); }) == depz::ErrorCode::INVALID_ARGUMENT);
    CHECK(code_of([&] { (void)f.point_time_ns({1, 2}, {1}, DEPZ_PICTURE_RAW); }) == depz::ErrorCode::INVALID_ARGUMENT);
    const double x = 5, y = 9;
    int64_t end = 0;
    CHECK(depz_frame_point_time(f.get(), DEPZ_PICTURE_RAW, DEPZ_EYE_LEFT, &x, &y, 1, nullptr, nullptr, &end) == DEPZ_OK);
    CHECK(end == many.end_ns[0]);
    CHECK(depz_frame_point_time(f.get(), DEPZ_PICTURE_RAW, DEPZ_EYE_LEFT, nullptr, nullptr, 0, nullptr, nullptr,
                                nullptr) == DEPZ_OK);
    CHECK(depz_frame_point_time(f.get(), DEPZ_PICTURE_RAW, DEPZ_EYE_LEFT, nullptr, &y, 1, nullptr, nullptr, nullptr) ==
          DEPZ_E_INVALID_ARGUMENT);
    CHECK(depz_frame_point_time(nullptr, DEPZ_PICTURE_RAW, DEPZ_EYE_LEFT, &x, &y, 1, &end, nullptr, nullptr) ==
          DEPZ_E_INVALID_ARGUMENT);
    CHECK(depz_frame_point_time_offsets(f.get(), DEPZ_PICTURE_RAW, DEPZ_EYE_LEFT, nullptr) == DEPZ_E_INVALID_ARGUMENT);
    if (!DEPZ_TEST_WITH_PRIVATE) {  // no rectification in the open tree's build
      CHECK(code_of([&] { (void)f.point_time_ns(1, 1, DEPZ_PICTURE_RECTIFIED); }) == depz::ErrorCode::UNAVAILABLE);
      continue;
    }
    const depz_image_t rectified = f.image(DEPZ_IMAGE_RECTIFIED_LEFT);
    const depz_image_t left = f.point_time_offsets_ns(DEPZ_PICTURE_RECTIFIED);
    CHECK(left.width == rectified.width);
    CHECK(left.height == rectified.height);
    CHECK(f.point_time_offsets_ns(DEPZ_PICTURE_DEPTH).data == left.data);  // the maps are the left eye's
    // the right eye saw a depth point at x - disparity: the frame's own offsets, the same memory again
    const depz_image_t other = f.point_time_offsets_ns(DEPZ_PICTURE_DEPTH, DEPZ_EYE_RIGHT);
    CHECK(other.data != left.data);
    CHECK(f.point_time_offsets_ns(DEPZ_PICTURE_DEPTH, DEPZ_EYE_RIGHT).data == other.data);
    CHECK(g.point_time_offsets_ns(DEPZ_PICTURE_DEPTH, DEPZ_EYE_RIGHT).data != other.data);
    const double cx = rectified.width / 2, cy = rectified.height / 2;
    const depz::PointTime there = f.point_time_ns(cx, cy, DEPZ_PICTURE_DEPTH, DEPZ_EYE_RIGHT);
    CHECK(there.valid);
    CHECK(there.start_ns == f.point_time_ns(cx - 1.5, cy, DEPZ_PICTURE_RECTIFIED, DEPZ_EYE_RIGHT).start_ns);
  }
  if (ran == 0) MESSAGE("skipped: contracts/recording/tiny_*.mkv (DEPZ_CONTRACTS_DIR)");
}

TEST_CASE("models: a model's asynchronous runs (submit / wait / complete / cancel) in frame order") {
  AsyncModel::Counts counts;
  {
    depz::Context ctx = depz::Context::create();
    depz::Inference model = depz::make_inference(ctx, std::make_unique<AsyncModel>(counts));
    depz::Source src = depz::make_source(ctx, std::make_unique<Synthetic>(6));
    depz::StageHandle depth = depz::make_depth_stage(model);
    depz_pipeline_config_t cfg;
    depz_pipeline_config_init(&cfg);
    cfg.streams = DEPZ_STREAM_DISPARITY;
    cfg.output_drop_policy = DEPZ_DROP_BLOCK;
    depz::Pipeline p = depz::Pipeline::create(src, {&depth}, &cfg);
    p.start();
    for (int i = 0; i < 6; i++) {
      depz::Frame f = p.next(5000);
      CHECK(f.info().frame_number == i);
      const depz_image_t d = f.image(DEPZ_IMAGE_DISPARITY);
      CHECK(*static_cast<const float *>(d.data) == static_cast<float>(i + 1));
    }
    p.stop();
  }
  CHECK(counts.submits == 6);
  CHECK(counts.completes == 6);
  CHECK(counts.cancels == 0);
  CHECK(counts.infers == 0);
  CHECK(counts.runs_alive == 0);  // every run deleted after its complete
}

// The catalog's camera models: CameraModel's record under the C names (mono, not is_mono:
// the contract's name), the lookups' "no such model" a false, not an exception.
TEST_CASE("camera models: camera_model_of_serial / _of_pid / _of_sku, mono from the catalog") {
  depz::CameraModel odin;
  REQUIRE(depz::camera_model_of_serial("PF12345678", odin));
  CHECK(odin.record.mono == 1);
  CHECK(std::string(odin.record.camera_family) == "odin");
  CHECK(std::isnan(odin.record.baseline_m));  // the catalog has no baseline for one eye
  depz::CameraModel clarity;
  REQUIRE(depz::camera_model_of_serial("CF12345678", clarity));
  CHECK(clarity.record.mono == 0);
  CHECK(std::string(clarity.record.camera_family) == "clarity");
  CHECK(clarity.record.baseline_m > 0);
  CHECK(clarity.former_skus.size() == static_cast<size_t>(clarity.record.former_sku_count));
  // the same record through its pid and its sku
  depz::CameraModel by_pid, by_sku;
  REQUIRE(depz::camera_model_of_pid(odin.record.usb_pid, by_pid));
  CHECK(std::string(by_pid.record.id) == odin.record.id);
  CHECK(by_pid.record.mono == 1);
  REQUIRE(depz::camera_model_of_sku(clarity.record.sku, by_sku));
  CHECK(std::string(by_sku.record.id) == clarity.record.id);
  // a serial no catalog prefix names, or of the wrong length: false
  depz::CameraModel none;
  CHECK_FALSE(depz::camera_model_of_serial("ZZ12345678", none));
  CHECK_FALSE(depz::camera_model_of_serial("PF1234567", none));
}

namespace {

// An own model (depz::Model): mono or stereo, its map all zero.
class OwnModel : public depz::Model {
 public:
  explicit OwnModel(bool mono) : mono_(mono) {}
  std::string slug() const override { return mono_ ? "own-mono-cpp" : "own-stereo-cpp"; }
  bool mono() const override { return mono_; }
  bool outputs_depth() const override { return mono_; }
  int32_t input_width() const override { return 32; }
  int32_t input_height() const override { return 24; }
  void infer(const depz_image_t &, const depz_image_t *, float *, int32_t) override {}

 private:
  bool mono_;
};

// PipelineInfo.mono_eye_applies of a pipeline with one depth stage on an own model.
int32_t mono_eye_applies(const depz::Context &ctx, const depz::Source &src, bool mono_model) {
  depz::Inference model = depz::make_inference(ctx, std::make_unique<OwnModel>(mono_model));
  depz::StageHandle depth = depz::make_depth_stage(model);
  depz::PipelineConfig cfg = depz::pipeline_config();
  cfg.mono_eye = DEPZ_EYE_RIGHT;
  depz::Pipeline p = depz::Pipeline::create(src, {&depth}, &cfg);
  depz::PipelineInfo info = p.info();
  return info.mono_eye_applies;
}

}  // namespace

// PipelineInfo.mono_eye_applies (the C field; Python: PipelineInfo.mono_eye_applies): 1 only
// for a mono model on a source with two eyes; a stereo model, or a source of one eye (where
// mono_eye is ignored), 0.
TEST_CASE("pipeline: mono_eye_applies, a mono model on a source with two eyes only") {
  depz::Context ctx = depz::Context::create();
  {
    depz::Source stereo = depz::make_source(ctx, std::make_unique<Synthetic>(1));
    CHECK(mono_eye_applies(ctx, stereo, true) == 1);
  }
  {
    depz::Source stereo = depz::make_source(ctx, std::make_unique<Synthetic>(1));
    CHECK(mono_eye_applies(ctx, stereo, false) == 0);
  }
  const char *dir = std::getenv("DEPZ_CONTRACTS_DIR");
  const std::string clip = dir == nullptr ? std::string() : std::string(dir) + "/recording/tiny_mono.mkv";
  if (clip.empty() || !std::ifstream(clip).good()) {
    MESSAGE("skipped the one-eye source: no contracts/recording/tiny_mono.mkv (DEPZ_CONTRACTS_DIR)");
    return;
  }
  depz::Source one_eye = depz::mkv_source(ctx, clip);
  CHECK(mono_eye_applies(ctx, one_eye, true) == 0);
}

// model_default(..., mono = true): the catalog's default_for "mono", whatever the engine
// (depz_model_default_mono, open: the catalog's data); the same family list_models marks.
TEST_CASE("models: model_default for a depth source of one eye") {
  depz::Context ctx = depz::Context::create();
  const depz::ModelDefault d = depz::model_default(ctx, nullptr, true);
  REQUIRE(d.has_default == 1);
  CHECK(std::string(d.family) == "metric3d-v2-vit-small");
  CHECK(std::string(d.variant) == "vit-small-504x504");
  CHECK(std::string(depz::model_default(ctx, "onnx-cpu", true).family) == d.family);  // the engine does not matter
}

namespace {

// The reason in a refusal's details (contracts/errors.json), found as text.
template <class F>
bool refused_with(F &&f, depz::ErrorCode code, const char *reason) {
  try {
    f();
  } catch (const depz::DepzError &e) {
    CAPTURE(e.what());
    CAPTURE(e.details());
    return e.code() == code && (reason == nullptr || e.details().find(std::string("\"") + reason + "\"") != std::string::npos);
  }
  return false;
}

}  // namespace

// DepthStage::fit_depth_scale / reset_depth_scale (the C depz_depth_stage_fit_scale /
// _reset_scale) and PipelineInfo::depth_scale_kind: the refusals that need no model files (a
// stereo model, an own monocular model without the scale controls, a stage that is not a depth
// stage). The fit itself: below on Depth Anything when its files are cached, and the native
// parity family scale-fit over contracts/neural-depth/scale_fit_vectors.json.
TEST_CASE("depth stage: fit_depth_scale / reset_depth_scale refusals, depth_scale_kind") {
  depz::Context ctx = depz::Context::create();
  depz::Inference stereo_model = depz::make_inference(ctx, std::make_unique<OwnModel>(false));
  depz::Inference mono_model = depz::make_inference(ctx, std::make_unique<OwnModel>(true));
  depz::DepthStage stereo = depz::make_depth_stage(stereo_model);
  depz::DepthStage mono = depz::make_depth_stage(mono_model);
  const std::vector<depz::ScalePoint> pts{{1, 1, 2.0}, {3, 2, 4.0}};
  CHECK(refused_with([&] { stereo.fit_depth_scale(pts); }, depz::ErrorCode::INVALID_ARGUMENT, "stereo_model"));
  CHECK(refused_with([&] { stereo.reset_depth_scale(); }, depz::ErrorCode::INVALID_ARGUMENT, "stereo_model"));
  CHECK(refused_with([&] { mono.fit_depth_scale(pts); }, depz::ErrorCode::UNAVAILABLE, nullptr));
  CHECK(refused_with([&] { mono.reset_depth_scale(); }, depz::ErrorCode::UNAVAILABLE, nullptr));
  // a program's own stage handed to the call as a depth stage: not one
  class Own : public depz::Stage {
   public:
    std::string name() const override { return "own"; }
    void process(depz::Frame &) override {}
  };
  depz::DepthStage not_depth(depz::make_stage(std::make_unique<Own>()).release_ownership());
  CHECK(refused_with([&] { not_depth.fit_depth_scale(pts); }, depz::ErrorCode::INVALID_ARGUMENT, nullptr));
  // a DepthStage is a StageHandle for Pipeline::create; an own monocular model is metric, and so
  // is a stereo one
  for (depz::DepthStage *st : {&mono, &stereo}) {
    depz::Source src = depz::make_source(ctx, std::make_unique<Synthetic>(1));
    depz::Pipeline p = depz::Pipeline::create(src, {st});
    CHECK(p.info().depth_scale_kind == DEPZ_DEPTH_SCALE_METRIC);
  }
}

// depz::Stage and depz::Model reach what their C tables have: a stage's canvas, warmup and text
// controls; a model's depth_output, engine_info and controls.
TEST_CASE("extensions: a stage's canvas request, warmup and text control; a relative model with its scale controls") {
  struct Seen {
    std::atomic<int> warmups{0};
    int canvas_w = 0, canvas_h = 0;
    std::string word;
  } seen;
  class Wishes : public depz::Stage {
   public:
    explicit Wishes(Seen &s) : seen_(s) {}
    std::string name() const override { return "wishes"; }
    bool requested_canvas(depz_canvas_request_t &r) override {
      r.width = 320;
      r.height = 192;
      r.eyes = DEPZ_CANVAS_EYE_LEFT | DEPZ_CANVAS_EYE_RIGHT;
      return true;
    }
    void warmup() override { seen_.warmups++; }
    void prepare(const depz::StageGeometry &g) override {
      seen_.canvas_w = g.canvas_width;
      seen_.canvas_h = g.canvas_height;
    }
    void process(depz::Frame &) override {}
    void set_control_text(const std::string &name, const std::string &value) override { seen_.word = name + "=" + value; }

   private:
    Seen &seen_;
  };
  class Scaled : public OwnModel {
   public:
    Scaled() : OwnModel(true) {}
    std::string slug() const override { return "own-scaled-cpp"; }
    depz_depth_output depth_output() const override { return DEPZ_DEPTH_OUTPUT_RELATIVE_INVERSE; }
    void engine_info(depz_running_engine_info_t &out) override {
      out.has_engine = 1;
      std::snprintf(out.slug, sizeof out.slug, "own-engine");
    }
    std::vector<depz_control_t> controls() override {
      std::vector<depz_control_t> all;
      for (const auto &[name, value] : values_) {
        depz_control_t c{};
        c.struct_size = sizeof c;
        std::snprintf(c.name, sizeof c.name, "%s", name.c_str());
        c.type = DEPZ_CONTROL_FLOAT;
        c.min = -100;
        c.max = 100;
        c.writable = c.has_value = c.has_default = 1;
        c.value = value;
        c.default_value = name == "depth_scale" ? 1.0 : 0.0;
        all.push_back(c);
      }
      return all;
    }
    void set_control(const std::string &name, double value) override { values_.at(name) = value; }

   private:
    std::map<std::string, double> values_{{"depth_offset", 0.5}, {"depth_scale", 3.0}};
  };
  depz::Context ctx = depz::Context::create();
  const std::string path = recording();
  if (!path.empty() && with_private()) {
    depz::Source src = depz::mkv_source(ctx, path);
    depz::StageHandle stage = depz::make_stage(std::make_unique<Wishes>(seen));
    depz::Pipeline p = depz::Pipeline::create(src, {&stage});
    p.start();
    p.controls(DEPZ_SCOPE_STAGE, "wishes").set("mode", "fast");
    p.stop();
    CHECK(seen.warmups == 1);
    CHECK(seen.canvas_w == 320);
    CHECK(seen.canvas_h == 192);
    CHECK(seen.word == "mode=fast");
  }
  depz::Inference model = depz::make_inference(ctx, std::make_unique<Scaled>());
  auto running = depz::detail::record<depz_running_engine_info_t>();
  REQUIRE(depz_inference_engine_info(model.get(), &running) == DEPZ_OK);
  CHECK(running.has_engine == 1);
  CHECK(std::string(running.slug) == "own-engine");
  depz::DepthStage depth = depz::make_depth_stage(model);
  depz::Source src = depz::make_source(ctx, std::make_unique<Synthetic>(1));
  depz::Pipeline p = depz::Pipeline::create(src, {&depth});
  CHECK(p.info().depth_scale_kind != DEPZ_DEPTH_SCALE_METRIC);
  const depz::DepthScale back = depth.reset_depth_scale();
  CHECK(back.depth_scale == 1.0);
  CHECK(back.depth_offset == 0.0);
  CHECK(p.controls(DEPZ_SCOPE_INFERENCE).get("depth_scale").value == 1.0);
}

// The fit on a catalog model: Depth Anything (relative_inverse) on the golden mono clip. Only
// with the closed part and the model's files in the cache (the platform's default folder; nothing is
// downloaded here).
TEST_CASE("depth stage: fit_depth_scale on Depth Anything sets the controls, reset puts the defaults back") {
  const char *dir = std::getenv("DEPZ_CONTRACTS_DIR");
  const std::string clip = dir == nullptr ? std::string() : std::string(dir) + "/golden/mono_left_eye.mkv";
  if (!with_private() || clip.empty() || !std::ifstream(clip).good()) {
    MESSAGE("skipped: needs the closed part and contracts/golden/mono_left_eye.mkv");
    return;
  }
  depz_config_t cfg;
  depz_config_init(&cfg);
  REQUIRE(depz_config_from_env(&cfg) == DEPZ_OK);
  depz::Context ctx = depz::Context::create(&cfg);
  const char *slug = "depth-anything-v2-small", *variant = "518x518", *engine = "onnx-cpu";
  if (!depz::is_model_cached(ctx, slug, variant, engine)) {
    MESSAGE("skipped: depth-anything-v2-small 518x518 is not in the cache (onnx-cpu)");
    return;
  }
  // Two preconditions, both of the host: the model's files in the cache AND the engine's pack
  // installed. They come separately (a host can hold the model from another run before any
  // pack is installed: pod 71, M6b), so the model alone is not enough. Only "not installed"
  // (the structured field) skips; any other unavailable state, and anything after both hold, fails.
  bool listed = false;
  for (const depz::EngineInfo &e : depz::describe_engines(ctx)) {
    if (std::string(e.slug) != engine) continue;
    listed = true;
    if (!e.installed) {
      MESSAGE("skipped: onnx-cpu is not installed here (" << e.unavailable_reason << ")");
      return;
    }
    REQUIRE_MESSAGE(e.available, "onnx-cpu installed but unavailable: " << e.unavailable_reason);
  }
  REQUIRE_MESSAGE(listed, "describe_engines does not list onnx-cpu");
  depz::Inference model = depz::Inference::create(ctx, slug, variant, engine);
  depz::DepthStage depth = depz::make_depth_stage(model);
  depz::ReplayOptions ro = depz::replay_options();
  ro.replay_mode = DEPZ_REPLAY_EVERY_FRAME;
  ro.pace_playback = DEPZ_SWITCH_OFF;
  depz::Source src = depz::mkv_source(ctx, clip, &ro);
  depz::PipelineConfig pc = depz::pipeline_config();
  pc.output_drop_policy = DEPZ_DROP_BLOCK;
  pc.streams = DEPZ_STREAM_DEPTH;
  pc.photo_mode = DEPZ_SWITCH_ON;  // the stages run on the photo alone: the stage's last result is the frame read
  depz::Pipeline p = depz::Pipeline::create(src, {&depth}, &pc);
  // before the first result: nothing to fit on
  CHECK(refused_with([&] { depth.fit_depth_scale({{0, 0, 1.0}, {1, 1, 2.0}}); }, depz::ErrorCode::INVALID_STATE, nullptr));
  p.request_photo();  // before the start: the first frame
  p.start();
  CHECK(p.info().depth_scale_kind == DEPZ_DEPTH_SCALE_RELATIVE);  // Depth Anything at its defaults
  const depz::Frame f = p.wait_photo(60000);
  const depz_image_t d = f.image(DEPZ_IMAGE_DEPTH);
  REQUIRE(d.width > 4);
  REQUIRE(d.height > 4);
  auto at = [&](int x, int y) {
    return reinterpret_cast<const float *>(static_cast<const char *>(d.data) + static_cast<ptrdiff_t>(y) * d.stride_bytes)[x];
  };
  // two points with a valid depth at different depths; their distances twice the depth there
  std::vector<depz::ScalePoint> pts;
  for (int y = d.height / 4; y < d.height && pts.size() < 2; y += d.height / 2)
    for (int x = d.width / 4; x < d.width && pts.size() < 2; x += d.width / 2) {
      const float z = at(x, y);
      if (std::isfinite(z) && z > 0 && (pts.empty() || std::abs(z - pts[0].distance_m / 2) > 1e-3 * z))
        pts.push_back({static_cast<double>(x), static_cast<double>(y), 2.0 * z});
    }
  REQUIRE(pts.size() == 2);
  // refusals change nothing: one point is too few for a relative model; a point off the map
  CHECK(refused_with([&] { depth.fit_depth_scale({pts[0]}); }, depz::ErrorCode::INVALID_ARGUMENT, "too_few_points"));
  CHECK(refused_with([&] { depth.fit_depth_scale({pts[0], {1e6, 0, 1.0}}); }, depz::ErrorCode::INVALID_ARGUMENT,
                     "point_outside"));
  CHECK(refused_with([&] { depth.fit_depth_scale({pts[0], {1, 1, -1.0}}); }, depz::ErrorCode::INVALID_ARGUMENT,
                     "invalid_point"));
  depz::ControlSet controls = p.controls(DEPZ_SCOPE_INFERENCE);
  const depz::Control scale0 = controls.get("depth_scale"), offset0 = controls.get("depth_offset");
  CHECK(scale0.value == scale0.default_value);
  CHECK(offset0.value == offset0.default_value);
  const depz::DepthScale fitted = depth.fit_depth_scale(pts);
  CHECK(std::isfinite(fitted.depth_scale));
  CHECK(std::isfinite(fitted.depth_offset));
  // depth = 1 / (s raw + o) at s = 1, o = 0 (the defaults): twice the depth at both points is
  // s = 1/2, o = 0 (the map is float32)
  REQUIRE(scale0.default_value == 1.0);
  REQUIRE(offset0.default_value == 0.0);
  CHECK(fitted.depth_scale == doctest::Approx(0.5).epsilon(1e-5));
  CHECK(std::abs(fitted.depth_offset) < 1e-5);
  CHECK(controls.get("depth_scale").value == doctest::Approx(fitted.depth_scale).epsilon(1e-9));
  CHECK(controls.get("depth_offset").value == doctest::Approx(fitted.depth_offset).epsilon(1e-9));
  CHECK(p.info().depth_scale_kind == DEPZ_DEPTH_SCALE_USER_SCALED);
  const depz::DepthScale reset = depth.reset_depth_scale();
  CHECK(reset.depth_scale == scale0.default_value);
  CHECK(reset.depth_offset == offset0.default_value);
  CHECK(controls.get("depth_scale").value == scale0.default_value);
  CHECK(p.info().depth_scale_kind == DEPZ_DEPTH_SCALE_RELATIVE);
  p.stop();
}

// ---- the wrappers of the C calls depz.hpp did not reach before ---------------------------

namespace {

// A variable set for the test, the old value back after it ("": unset).
class ScopedEnv {
 public:
  ScopedEnv(const char *name, const char *value) : name_(name) {
    const char *was = std::getenv(name);
    had_ = was != nullptr;
    if (had_) was_ = was;
    set(value);
  }
  ~ScopedEnv() { set(had_ ? was_.c_str() : ""); }
  ScopedEnv(const ScopedEnv &) = delete;
  ScopedEnv &operator=(const ScopedEnv &) = delete;

 private:
  void set(const char *value) {
#ifdef _WIN32
    (void)_putenv_s(name_.c_str(), value);  // "" removes it
#else
    if (*value == '\0')
      unsetenv(name_.c_str());
    else
      setenv(name_.c_str(), value, 1);
#endif
  }
  std::string name_, was_;
  bool had_ = false;
};

// The contract's recording replayed every frame (no pump) or realtime (a pump).
depz::Source replay(const depz::Context &ctx, const std::string &path, depz_replay_mode mode) {
  depz::ReplayOptions ro = depz::replay_options();
  ro.replay_mode = mode;
  ro.pace_playback = DEPZ_SWITCH_OFF;
  return depz::mkv_source(ctx, path, &ro);
}

// Waits up to 10 s for cond.
template <class F>
bool reached(F &&cond) {
  for (int i = 0; i < 1000; i++) {
    if (cond()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return cond();
}

}  // namespace

TEST_CASE("settings: config_from_env takes the DEPZ_* variables over the defaults") {
  {
    const ScopedEnv web("DEPZ_CALIBRATION_WEB", "off");
    const ScopedEnv url("DEPZ_CALIBRATION_WEB_URL", "https://calibration.invalid");
    const ScopedEnv timeout("DEPZ_CALIBRATION_WEB_TIMEOUT_S", "0.5");
    const depz_config_t cfg = depz::config_from_env();
    CHECK(cfg.struct_size == sizeof cfg);
    CHECK(cfg.calibration_web == DEPZ_SWITCH_OFF);
    REQUIRE(cfg.calibration_web_url != nullptr);
    CHECK(std::string(cfg.calibration_web_url) == "https://calibration.invalid");
    CHECK(cfg.calibration_web_timeout_s == 0.5);
    depz::Context ctx = depz::Context::create(&cfg);  // the strings are read here
    CHECK(ctx);
  }
  const depz_config_t cfg = depz::config_from_env();
  CHECK(cfg.calibration_web_url == nullptr);  // the default
  CHECK(cfg.calibration_web_timeout_s == 2.0);
  CHECK(cfg.recalibration == DEPZ_RECAL_AUTO);
}

TEST_CASE("settings: Settings, its linux_backend from DEPZ_LINUX_BACKEND (contracts/settings.json from_env)") {
  const depz::Settings d = depz::settings();
  CHECK(d.struct_size == sizeof d);
  CHECK(d.linux_backend == DEPZ_LINUX_BACKEND_V4L2);
  {
    const ScopedEnv b("DEPZ_LINUX_BACKEND", "usbfs");
    const depz::Settings s = depz::config_from_env();
    CHECK(s.linux_backend == DEPZ_LINUX_BACKEND_USBFS);
    CHECK(depz::Context::create(&s));
  }
  {
    const ScopedEnv b("DEPZ_LINUX_BACKEND", " V4L2 ");  // letter case, whitespace
    CHECK(depz::config_from_env().linux_backend == DEPZ_LINUX_BACKEND_V4L2);
  }
  {
    const ScopedEnv b("DEPZ_LINUX_BACKEND", "");  // removed (ScopedEnv): v4l2
    CHECK(depz::config_from_env().linux_backend == DEPZ_LINUX_BACKEND_V4L2);
  }
  const ScopedEnv b("DEPZ_LINUX_BACKEND", "libusb");  // of no name: refused
  CHECK(code_of([] { (void)depz::config_from_env(); }) == depz::ErrorCode::INVALID_ARGUMENT);
  depz::Settings bad = depz::settings();
  bad.linux_backend = static_cast<depz_linux_backend>(7);  // a value of no backend: the context refuses it
  CHECK(code_of([&] { (void)depz::Context::create(&bad); }) == depz::ErrorCode::INVALID_ARGUMENT);
}

TEST_CASE("cameras: list_cameras, scan / find without the web, a camera family's controls and modes") {
  depz::Context ctx = depz::Context::create();
  const char *serial = std::getenv("DEPZ_TEST_CAMERA_SERIAL");
  REQUIRE_FALSE(no_test_may_touch(serial));
  // the system's list: nothing opened or read
  for (const depz::AttachedCamera &a : depz::list_cameras(ctx)) {
    CAPTURE(a.device);
    CHECK(a.struct_size == sizeof a);
    CHECK((a.accessible == -1 || a.accessible == 0 || a.accessible == 1));
  }
  // (resolves no camera: none has this serial)
  CHECK(code_of([&] { (void)depz::find_camera(ctx, "NOSUCHSERIAL", false); }) == depz::ErrorCode::CAMERA_NOT_FOUND);
  if (!with_private()) {
    for (const depz::CameraStatus &st : depz::scan_cameras(ctx, false)) CHECK(st.usable() == st.camera.has_value());
  } else if (serial != nullptr && *serial != '\0') {
    CHECK(depz::find_camera(ctx, serial, false).serial().size() > 0);
  }

  // a family's controls: each enum's members, as many as it says
  const std::vector<depz::Control> controls = depz::camera_family_controls("varius");
  REQUIRE(!controls.empty());
  bool an_enum = false;
  for (const depz::Control &c : controls) {
    CAPTURE(c.name);
    CHECK(c.has_value == 0);  // a description: no camera
    const std::vector<depz_enum_member_t> m = depz::camera_family_control_enum_values("varius", c.name);
    CHECK(m.size() == static_cast<size_t>(c.enum_count));
    an_enum = an_enum || !m.empty();
  }
  CHECK(an_enum);
  CHECK(depz::camera_family_controls("no_such_family").empty());
  CHECK(code_of([&] { (void)depz::camera_family_control_enum_values("varius", "no_such_control"); }) ==
        depz::ErrorCode::NOT_FOUND);

  // a family's modes: one default, each one found again by its slug
  const std::vector<depz::CaptureMode> modes = depz::camera_family_modes("varius");
  REQUIRE(!modes.empty());
  int defaults = 0;
  for (const depz::CaptureMode &m : modes) {
    CAPTURE(m.slug);
    defaults += m.is_default;
    const depz::CaptureMode again = depz::camera_family_mode("varius", m.slug);
    CHECK(std::string(again.slug) == m.slug);
    CHECK(again.width == m.width);
    CHECK(again.eye_height == m.eye_height);
  }
  CHECK(defaults == 1);
  CHECK(depz::camera_family_modes("no_such_family").empty());
  CHECK(code_of([&] { (void)depz::camera_family_mode("varius", "1x1@1/MJPG/stereo"); }) == depz::ErrorCode::NOT_FOUND);
  CHECK(code_of([&] { (void)depz::camera_family_mode("no_such_family", "x"); }) == depz::ErrorCode::NOT_FOUND);
}

TEST_CASE("sources: stats, get_pump_stats, t0_*, fan-out, payload, decode_to_bgr / _gray, decode_bgr") {
  depz::Context ctx = depz::Context::create();
  // a program's own source: no counters, no anchors, no pump, no bytes
  {
    depz::Source own = depz::make_source(ctx, std::make_unique<Synthetic>(1));
    own.open();
    CHECK(own.stats().frames_captured == 0);
    CHECK(!own.t0_monotonic_ns().has_value());
    CHECK(!own.t0_utc_ns().has_value());
    CHECK(own.get_pump_stats() == std::pair<int64_t, int64_t>{1, 0});
    const char bytes[] = "x";
    CHECK(!own.decode_to_bgr(bytes, sizeof bytes));
    CHECK(!own.decode_to_gray(bytes, sizeof bytes).has_value());
    own.close();
  }
  const std::string path = recording();
  if (path.empty()) {
    MESSAGE("skipped the recording: no contracts/recording/tiny_stereo.mkv (DEPZ_CONTRACTS_DIR)");
    return;
  }
  static const depz_source_fanout_fn count = [](void *u, depz_frame *f) -> depz_status {
    const void *data = nullptr;
    size_t size = 0;
    if (depz_frame_payload(f, &data, &size) == DEPZ_OK && size > 0) ++*static_cast<std::atomic<int> *>(u);
    return DEPZ_OK;
  };
  // every frame: no pump (1, 0 per call), never fanned out; the anchors of its tags
  {
    depz::Source s = replay(ctx, path, DEPZ_REPLAY_EVERY_FRAME);
    CHECK(s.t0_monotonic_ns() == std::optional<int64_t>(0));  // before open: 0, as MkvSource's ints
    std::atomic<int> seen{0};
    CHECK_FALSE(s.add_fanout(count, &seen));
    s.open();
    CHECK(s.t0_monotonic_ns() == std::optional<int64_t>(1'500'000'000));      // T0_HOST_NS
    CHECK(s.t0_utc_ns() == std::optional<int64_t>(1'796'256'000'450'000'000));  // T0_UTC_NS
    const depz::SourceInfo si = s.info();
    depz::Frame f = s.grab(2000);
    const void *data = nullptr;
    size_t size = 0;
    f.payload(data, size);
    REQUIRE(data != nullptr);
    REQUIRE(size > 0);
    const depz_image_t grabbed = f.image(DEPZ_IMAGE_RAW);
    // the source's decode of its own bytes: the picture the grab gave
    const depz::Frame d = s.decode_to_bgr(data, size);
    REQUIRE(d);
    const depz_image_t decoded = d.image(DEPZ_IMAGE_RAW);
    REQUIRE(decoded.width == grabbed.width);
    REQUIRE(decoded.height == grabbed.height);
    bool same = true;
    for (int32_t y = 0; y < decoded.height; y++)
      same = same && std::memcmp(static_cast<const uint8_t *>(decoded.data) + static_cast<ptrdiff_t>(y) * decoded.stride_bytes,
                                 static_cast<const uint8_t *>(grabbed.data) + static_cast<ptrdiff_t>(y) * grabbed.stride_bytes,
                                 static_cast<size_t>(decoded.width) * 3) == 0;
    CHECK(same);
    // a decoded frame has no bytes of its own
    const void *none = nullptr;
    size_t none_size = 0;
    CHECK(code_of([&] { d.payload(none, none_size); }) == depz::ErrorCode::UNAVAILABLE);
    // gray at the capture size divided by reduce (a JPEG's reduced decode rounds up)
    for (int32_t reduce : {1, 2, 4, 8}) {
      CAPTURE(reduce);
      const std::optional<depz::GrayImage> g = s.decode_to_gray(data, size, reduce);
      REQUIRE(g.has_value());
      CHECK(g->width == (grabbed.width + reduce - 1) / reduce);
      CHECK(g->height == (grabbed.height + reduce - 1) / reduce);
      CHECK(g->pixels.size() == static_cast<size_t>(g->width) * static_cast<size_t>(g->height));
    }
    CHECK(code_of([&] { (void)s.decode_to_gray(data, size, 3); }) == depz::ErrorCode::INVALID_ARGUMENT);
    const char junk[] = "not a picture";
    CHECK(!s.decode_to_bgr(junk, sizeof junk));             // the reference's None
    CHECK(!s.decode_to_gray(junk, sizeof junk).has_value());
    // the free decode of a program's source: the same picture from the same bytes, fourcc and size
    const depz::Frame own_decode = depz::decode_bgr(data, size, si.fourcc, si.width, si.height, {0, 0}, false,
                                                    si.is_stereo != 0);
    REQUIRE(own_decode);
    const depz_image_t fi = own_decode.image(DEPZ_IMAGE_RAW);
    CHECK(fi.width == grabbed.width);
    CHECK(fi.height == grabbed.height);
    CHECK(fi.format == DEPZ_PIX_BGR8);
    CHECK(!depz::decode_bgr(junk, sizeof junk, "MJPG", 0, 0));
    CHECK(code_of([&] { (void)depz::decode_bgr(data, size, "MJPG", 0, 0, {45, 45}); }) ==
          depz::ErrorCode::INVALID_ARGUMENT);
    CHECK(code_of([&] { (void)depz::decode_bgr(data, size, "MJPG", 0, 0, {90, 0}); }) ==
          depz::ErrorCode::INVALID_ARGUMENT);  // one eye turned, the other not
    // the Ultra Short Varius V's layout: both eyes turned, each its own way, in swapped halves
    const depz::Frame upright = depz::decode_bgr(data, size, si.fourcc, si.width, si.height, {90, -90}, true, true);
    REQUIRE(upright);
    CHECK(upright.image(DEPZ_IMAGE_RAW).width == 2 * grabbed.height);
    while (true) {
      try {
        (void)s.grab(2000);
      } catch (const depz::DepzError &e) {
        CHECK(e.code() == depz::ErrorCode::END_OF_STREAM);
        break;
      }
    }
    CHECK(seen.load() == 0);
    CHECK(s.get_pump_stats() == std::pair<int64_t, int64_t>{1, 0});  // per call, not per frame
    const depz::SourceStats st = s.stats();
    CHECK(st.frames_captured == 0);
    CHECK(st.frames_lost == 0);
    s.remove_fanout(count, &seen);
    s.close();
  }
  // realtime: its pump fans out every frame with its bytes, before drop-to-latest
  {
    depz::Source s = replay(ctx, path, DEPZ_REPLAY_REALTIME);
    std::atomic<int> seen{0};
    CHECK(s.add_fanout(count, &seen));
    CHECK(s.get_pump_stats() == std::pair<int64_t, int64_t>{0, 0});  // a pump, none read yet
    s.open();
    CHECK(reached([&] { return s.replay_info().at_eof == 1 && seen.load() == 6; }));
    s.remove_fanout(count, &seen);
    s.remove_fanout(count, &seen);  // not registered any more: nothing
    const std::pair<int64_t, int64_t> pumped = s.get_pump_stats();
    CHECK(pumped.first == 6);
    CHECK(pumped.second == 5);  // nobody grabbed: all but the last one dropped
    s.close();
  }
}

// Frame::device_time / frame_record of every frame of every recording of the vectors, as the
// reference reader gives them (Python: RawFrame.device_time, frame_record; contracts/recording/
// vectors.json reader.frames): tiny_stereo's device times (a PTS past 2^31 among them),
// tiny_mono's camera records (one frame without); Source::frame_records_active false for each.
TEST_CASE("sources: a grabbed frame's device_time and frame_record, frame_records_active (recording vectors)") {
  const char *dir = std::getenv("DEPZ_CONTRACTS_DIR");
  const std::string vectors = dir == nullptr ? std::string() : std::string(dir) + "/recording/vectors.json";
  if (vectors.empty() || !std::ifstream(vectors).good()) {
    MESSAGE("skipped: no contracts/recording/vectors.json (DEPZ_CONTRACTS_DIR)");
    return;
  }
  using json = nlohmann::json;
  const json vec = json::parse(std::ifstream(vectors));
  auto opt = [](const json &o, const char *k) {
    return o.at(k).is_null() ? std::optional<int64_t>() : std::optional<int64_t>(o.at(k).get<int64_t>());
  };
  depz::Context ctx = depz::Context::create();
  int frames = 0, times = 0, records = 0;
  for (const json &file : vec.at("files")) {
    const std::string name = file.at("file").get<std::string>();
    depz::Source s = replay(ctx, std::string(dir) + "/recording/" + name, DEPZ_REPLAY_EVERY_FRAME);
    s.open();
    CHECK_FALSE(s.frame_records_active());
    for (const json &want : file.at("reader").at("frames")) {
      const int64_t idx = want.at("source_frame_idx").get<int64_t>();
      INFO(name << " frame " << idx);
      depz::Frame f = s.grab(10000);
      REQUIRE(f);
      frames++;
      CHECK(f.info().source_frame_index == idx);
      const json &dt = want.at("device_time");
      const std::optional<depz::UvcFrameTime> got_dt = f.device_time();
      if (dt.is_null()) {
        CHECK_FALSE(got_dt.has_value());
      } else {
        times++;
        depz::UvcFrameTime w;
        w.sequence = dt.at("sequence").get<int64_t>();
        w.buffer_ns = dt.at("buffer_ns").get<int64_t>();
        w.headers = dt.at("headers").get<int64_t>();
        w.complete = dt.at("complete").get<bool>();
        w.pts = opt(dt, "pts");
        w.first_data_stc = opt(dt, "first_data_stc");
        w.eof_stc = opt(dt, "eof_stc");
        w.sync_stc = opt(dt, "sync_stc");
        w.sync_host_ns = opt(dt, "sync_host_ns");
        REQUIRE(got_dt.has_value());
        CHECK(*got_dt == w);
      }
      const json &fr = want.at("frame_record");
      const std::optional<depz::CameraFrameRecord> got_fr = f.frame_record();
      if (fr.is_null()) {
        CHECK_FALSE(got_fr.has_value());
      } else {
        records++;
        depz::CameraFrameRecord w;
        w.frame = fr.at("frame").get<int64_t>();
        w.counter = fr.at("counter").get<int64_t>();
        w.exposure_lines = fr.at("exposure_lines").get<int64_t>();
        w.frame_length_lines = fr.at("frame_length_lines").get<int64_t>();
        REQUIRE(got_fr.has_value());
        CHECK(*got_fr == w);
      }
    }
    s.close();
  }
  CHECK(frames == 15);
  CHECK(times == 6);
  CHECK(records == 2);
}

TEST_CASE("pipeline: Recalibration::samples and set_region on the contract's recording") {
  const std::string path = recording();
  if (path.empty()) {
    MESSAGE("skipped: no contracts/recording/tiny_stereo.mkv (DEPZ_CONTRACTS_DIR)");
    return;
  }
  depz::Context ctx = depz::Context::create();
  depz::InferenceRoi quarter{};
  quarter.x = quarter.y = 0.25;
  quarter.w = quarter.h = 0.5;
  quarter.frame_width = 640;  // 320 px wide on the 640 x 360 model input
  if (!with_private()) {
    depz::Source src = replay(ctx, path, DEPZ_REPLAY_EVERY_FRAME);
    depz::Pipeline p = depz::Pipeline::create(src, {});
    CHECK(code_of([&] { p.set_region(quarter); }) == depz::ErrorCode::UNAVAILABLE);  // the closed part's
    CHECK(code_of([&] { p.set_region(std::nullopt); }) == depz::ErrorCode::UNAVAILABLE);
    const depz::ErrorCode sc = code_of([&] { (void)p.recalibration().samples(); });
    CHECK((sc == depz::ErrorCode::OK || sc == depz::ErrorCode::UNAVAILABLE));
    return;
  }
  depz::Inference sgbm = depz::Inference::create(ctx, "sgbm", "360x640");
  CHECK(!sgbm.engine_info().has_value());  // a classical matcher has no engine
  depz::DepthStage depth = depz::make_depth_stage(sgbm);
  depz::Source src = replay(ctx, path, DEPZ_REPLAY_EVERY_FRAME);
  depz::PipelineConfig cfg = depz::pipeline_config();
  cfg.output_drop_policy = DEPZ_DROP_BLOCK;
  cfg.streams = DEPZ_STREAM_DISPARITY;
  depz::Pipeline p = depz::Pipeline::create(src, {&depth}, &cfg);
  // not running: stored for start; a region that is not one of the frame refused, the one in force kept
  p.set_region(quarter);
  CHECK(p.info().has_roi == 1);
  CHECK(p.info().roi_x == 0.25);
  depz::InferenceRoi outside = quarter;
  outside.x = 0.75;  // x + w > 1
  CHECK(code_of([&] { p.set_region(outside); }) == depz::ErrorCode::INVALID_ARGUMENT);
  CHECK(p.info().roi_x == 0.25);
  p.set_region(std::nullopt);
  CHECK(p.info().has_roi == 0);
  p.start();
  for (;;) {
    try {
      (void)p.next(10000);
    } catch (const depz::DepzError &e) {
      CHECK(e.code() == depz::ErrorCode::END_OF_STREAM);
      break;
    }
  }
  // the measurements: each one with an estimate, oldest first (a list with records: abi_recalibration.cpp)
  const std::vector<depz::RecalibrationSample> all = p.recalibration().samples();
  CHECK(all.size() <= 1200);
  for (size_t i = 0; i < all.size(); i++) {
    CHECK(all[i].shape_grade != DEPZ_GRADE_UNKNOWN);
    if (i > 0) CHECK(all[i].time >= all[i - 1].time);
  }
  CHECK(p.recalibration().samples(1e12).empty());  // none after the far future
  p.stop();
}

namespace {

// An own engine (depz::Engine) whose model adds 1 to its one F32 input of 4 values.
class PlusOne : public depz::EngineModel {
 public:
  static depz_tensor_t shape() {
    depz_tensor_t t{};
    t.struct_size = sizeof t;
    t.type = DEPZ_TENSOR_F32;
    t.rank = 1;
    t.shape[0] = 4;
    return t;
  }
  std::vector<depz_tensor_t> inputs() const override { return {shape()}; }
  std::vector<depz_tensor_t> outputs() const override { return {shape()}; }
  void run(const depz_tensor_t *in, size_t n_in, depz_tensor_t *out, size_t n_out) override {
    if (n_in != 1 || n_out != 1) throw depz::DepzError(depz::ErrorCode::INVALID_ARGUMENT, "one input, one output");
    const float *x = static_cast<const float *>(in[0].data);
    float *y = static_cast<float *>(out[0].data);
    for (int i = 0; i < 4; i++) y[i] = x[i] + 1.0f;
  }
};

class PlusOneEngine : public depz::Engine {
 public:
  std::string slug() const override { return "cpp-wrappers-plus-one"; }
  std::unique_ptr<depz::EngineModel> open(const std::string &) override { return std::make_unique<PlusOne>(); }
};

}  // namespace

namespace {
struct Listless : PlusOne {
  std::vector<depz_tensor_t> inputs() const override { throw std::runtime_error("no inputs today"); }
  std::vector<depz_tensor_t> outputs() const override { throw std::runtime_error("no outputs today"); }
};
class ListlessEngine : public depz::Engine {
 public:
  std::string slug() const override { return "cpp-wrappers-listless"; }
  std::unique_ptr<depz::EngineModel> open(const std::string &) override { return std::make_unique<Listless>(); }
};
// A call of the SDK that fails inside a listing, dealt with there.
struct Settled : PlusOne {
  static std::vector<depz_tensor_t> none() {
    try {
      (void)depz::EngineSession::open("no-such-engine", "model", "{}");
    } catch (const depz::DepzError &) {
    }
    return {};
  }
  std::vector<depz_tensor_t> inputs() const override { return none(); }
  std::vector<depz_tensor_t> outputs() const override { return none(); }
};
class SettledEngine : public depz::Engine {
 public:
  std::string slug() const override { return "cpp-wrappers-settled"; }
  std::unique_ptr<depz::EngineModel> open(const std::string &) override { return std::make_unique<Settled>(); }
};
}  // namespace

TEST_CASE("engines: an own session whose listing throws fails with its text") {
  depz::register_engine(std::make_unique<ListlessEngine>());
  {
    const depz::EngineSession s = depz::EngineSession::open("cpp-wrappers-listless", "model", "{}");
    CHECK_THROWS_WITH_AS((void)s.inputs(), doctest::Contains("no inputs today"), depz::DepzError);
    CHECK_THROWS_WITH_AS((void)s.outputs(), doctest::Contains("no outputs today"), depz::DepzError);
  }
  depz::unregister_engine("cpp-wrappers-listless");
}

TEST_CASE("engines: an own session's empty list stays one after a failed call it dealt with itself") {
  depz::register_engine(std::make_unique<SettledEngine>());
  {
    const depz::EngineSession s = depz::EngineSession::open("cpp-wrappers-settled", "model", "{}");
    CHECK(s.inputs().empty());
    CHECK(s.outputs().empty());
  }
  depz::unregister_engine("cpp-wrappers-settled");
}

TEST_CASE("engines: probe_engine, a session's options, engine_info, parallel_runs, bind / run_bound") {
  depz::register_engine(std::make_unique<PlusOneEngine>());
  const char *slug = "cpp-wrappers-plus-one";
  {
    const depz::EngineInfo probed = depz::probe_engine(slug);
    CHECK(std::string(probed.slug) == slug);
    CHECK(probed.available == 1);
    CHECK(code_of([&] { (void)depz::probe_engine("no-such-engine"); }) == depz::ErrorCode::NOT_FOUND);
    depz::add_engine_search_path("/nonexistent/depz-engines");  // the process's list: nothing loaded now

    // options: a JSON object; an engine without open_with_options takes none
    CHECK(code_of([&] { (void)depz::EngineSession::open(slug, "model", "[]"); }) == depz::ErrorCode::INVALID_ARGUMENT);
    CHECK(code_of([&] { (void)depz::EngineSession::open(slug, "model", "{\"num_threads\": 2}"); }) ==
          depz::ErrorCode::INVALID_ARGUMENT);
    depz::EngineSession s = depz::EngineSession::open(slug, "model", "{}");
    const depz::RunningEngineInfo ri = s.engine_info();
    CHECK(ri.has_engine == 1);
    CHECK(std::string(ri.slug) == slug);
    CHECK(s.parallel_runs() == 1);
    // a slot without buffers, a slot that is not there
    CHECK(code_of([&] { s.run_bound(0); }) == depz::ErrorCode::INVALID_STATE);
    CHECK(code_of([&] { s.run_bound(1); }) == depz::ErrorCode::INVALID_ARGUMENT);
    float x[4] = {1, 2, 3, 4}, y[4] = {0, 0, 0, 0};
    std::vector<depz_tensor_t> in{PlusOne::shape()}, out{PlusOne::shape()};
    in[0].data = x;
    in[0].size_bytes = sizeof x;
    out[0].data = y;
    out[0].size_bytes = sizeof y;
    s.bind(0, in, out);
    s.run_bound(0);
    CHECK(y[0] == 2.0f);
    CHECK(y[3] == 5.0f);
    x[0] = 10;  // the bound buffers are the caller's: the next run reads them
    s.run_bound(0);
    CHECK(y[0] == 11.0f);
    CHECK(code_of([&] { s.bind(1, in, out); }) == depz::ErrorCode::INVALID_ARGUMENT);
  }
  depz::unregister_engine(slug);
}

TEST_CASE("inference: configure_inference, create with engine options, engine_info, the engine caches") {
  namespace fs = std::filesystem;
  // the engine caches of a cache root of the test's own (clear_engine_caches deletes)
  const fs::path root = fs::temp_directory_path() / ("depz-cpp-wrappers-" + std::to_string(depz::host_clock_ns()));
  fs::create_directories(root);
  const std::string root_text = root.string();
  depz_config_t cfg;
  depz_config_init(&cfg);
  cfg.cache_dir = root_text.c_str();
  {
    depz::Context ctx = depz::Context::create(&cfg);
    depz::InferenceSettings settings = depz::inference_settings();
    CHECK(settings.tensorrt_opt_level == 1);
    settings.tensorrt_opt_level = 3;
    depz::configure_inference(ctx, &settings);
    depz::configure_inference(ctx);  // the defaults again
    // an own model has no engine
    depz::Inference own = depz::make_inference(ctx, std::make_unique<OwnModel>(false));
    CHECK(!own.engine_info().has_value());
    const depz::EngineOptions none = depz::engine_options();
    CHECK(none.struct_size == sizeof none);
    CHECK(none.num_threads == 0);
    const depz::ErrorCode want = with_private() ? depz::ErrorCode::NOT_FOUND : depz::ErrorCode::UNAVAILABLE;
    CHECK(code_of([&] { (void)depz::Inference::create(ctx, "no-such-model", "v", "onnx-cpu", 0, 0, none); }) == want);
    CHECK(code_of([&] { (void)depz::engine_cache_status(ctx, "no-such-model", "360x640"); }) == want);
    if (with_private()) {
      depz::Inference sgbm = depz::Inference::create(ctx, "sgbm", "360x640", nullptr, 0, 0, none);
      CHECK(std::string(sgbm.info().model) == "sgbm");
      CHECK(!sgbm.engine_info().has_value());
      // an empty cache root: nothing to delete; an unknown kind refused, nothing deleted
      CHECK(depz::clear_engine_caches(ctx).empty());
      CHECK(code_of([&] { (void)depz::clear_engine_caches(ctx, "no_such_kind"); }) == depz::ErrorCode::INVALID_ARGUMENT);
      // a list longer than the wrapper's room (1 byte: even "[]" does not fit): the caches cleared, never a
      // silently empty list but DepzError with cleared / needed in its details
      try {
        (void)depz::detail::clear_engine_caches(ctx, nullptr, nullptr, nullptr, 1);
        FAIL("a list longer than the room gave no error");
      } catch (const depz::DepzError &e) {
        CHECK(e.code() == depz::ErrorCode::INVALID_ARGUMENT);
        CHECK(std::string(e.what()).find("caches were cleared") != std::string::npos);
        CHECK(e.details().find("\"cleared\": true") != std::string::npos);
        CHECK(e.details().find("\"needed\": ") != std::string::npos);
      }
    } else {
      CHECK(code_of([&] { (void)depz::clear_engine_caches(ctx); }) == depz::ErrorCode::UNAVAILABLE);
    }
  }
  std::error_code ec;
  fs::remove_all(root, ec);
}

TEST_CASE("depth: plan_region, the standard filters (filter_slugs, Filter)") {
  depz::Context ctx = depz::Context::create();
  depz::RegionQuery q = depz::region_query();
  q.model = "sgbm";
  q.variant = "360x640";
  q.eye_width = 640;
  q.eye_height = 360;
  if (with_private()) {
    const depz::RegionPlan whole = depz::plan_region(ctx, q);
    CHECK(whole.struct_size == sizeof whole);
    CHECK(whole.has_region == 0);  // no rectangle: the whole frame
    q.model = "no-such-model";
    CHECK(code_of([&] { (void)depz::plan_region(ctx, q); }) == depz::ErrorCode::NOT_FOUND);
  } else {
    CHECK(code_of([&] { (void)depz::plan_region(ctx, q); }) == depz::ErrorCode::UNAVAILABLE);
  }

  const std::vector<std::string> slugs = depz::filter_slugs();
  REQUIRE(!slugs.empty());
  CHECK(std::find(slugs.begin(), slugs.end(), "zclip") != slugs.end());
  for (const std::string &slug : slugs) {
    CAPTURE(slug);
    depz::Filter f = depz::Filter::create(ctx, slug);
    const std::string info = f.info();
    CHECK(info.front() == '{');
    CHECK(info.find("\"" + slug + "\"") != std::string::npos);
    CHECK(!f.controls().empty());
  }
  CHECK(code_of([&] { (void)depz::Filter::create(ctx, "no_such_filter"); }) == depz::ErrorCode::NOT_FOUND);

  // zclip on a depth map: enabled, everything beyond max dropped (0)
  depz::Filter zclip = depz::Filter::create(ctx, "zclip");
  CHECK(zclip.domain() == DEPZ_FILTER_DEPTH);
  CHECK(zclip.control_get("enabled").value == 0);  // off by default
  zclip.control_set("enabled", 1);
  CHECK(zclip.control_get("enabled").value == 1);
  CHECK(code_of([&] { (void)zclip.control_get("no_such_control"); }) == depz::ErrorCode::NOT_FOUND);
  depz::FilterContext fc{};
  fc.disparity_ceiling_px = std::nan("");
  zclip.set_context(fc);
  const double max = zclip.control_get("max").value;
  float depth[4] = {0.5f, 1.0f, static_cast<float>(max) * 2, 1.5f};
  zclip.apply(depth, 4, 1, static_cast<int64_t>(sizeof depth));
  CHECK(depth[2] == 0.0f);
  CHECK(depth[1] == 1.0f);
  zclip.reset();
}
