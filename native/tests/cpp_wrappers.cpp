// SPDX-License-Identifier: Apache-2.0
//
// The C++ wrappers of depz.hpp (contracts/sdk/include/depz/depz.hpp) over the C ABI: the
// cameras, the calibration, the catalog's models and the engines, a pipeline's source
// info, last error, calibration, controls and recalibration, on a program's own source and
// on the contract's recording. What the C API of this build lacks throws NOT_IMPLEMENTED
// naming the call; what the open tree lacks (the closed part) throws UNAVAILABLE.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <depz/depz.hpp>

#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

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
  if (got == depz::ErrorCode::NOT_IMPLEMENTED) {
    MESSAGE("list_models: not in this build's C API yet (the native inference work)");
  } else if (!with_private() && got != depz::ErrorCode::OK) {
    CHECK(got == depz::ErrorCode::UNAVAILABLE);  // the catalog is in the closed part
  } else {
    REQUIRE(got == depz::ErrorCode::OK);
    bool sgbm = false;
    for (const depz::ModelInfo &m : models) {
      CHECK(!m.slug.empty());
      if (m.slug != "sgbm") continue;
      sgbm = true;
      CHECK(!m.neural);
      bool v360 = false;
      for (const depz::ModelVariantInfo &v : m.variants) v360 = v360 || std::string(v.slug) == "360x640";
      CHECK(v360);
    }
    CHECK(sgbm);
  }
  std::vector<depz::EngineInfo> engines;
  const depz::ErrorCode eg = code_of([&] { engines = depz::describe_engines(ctx); });
  CHECK((eg == depz::ErrorCode::OK || eg == depz::ErrorCode::UNAVAILABLE));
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
  std::vector<depz::Control> list;
  const depz::ErrorCode lc = code_of([&] { list = pc.list(); });
  CHECK((lc == depz::ErrorCode::OK || lc == depz::ErrorCode::NOT_IMPLEMENTED || lc == depz::ErrorCode::UNAVAILABLE));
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
    CHECK((rc == depz::ErrorCode::UNAVAILABLE || rc == depz::ErrorCode::NOT_IMPLEMENTED));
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
    const std::string json = cal.to_json();
    CHECK(json.front() == '{');
    const std::vector<depz::RecalibrationEvent> h = p.recalibration().history();
    CHECK(h.size() < 1000);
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
