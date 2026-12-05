// SPDX-License-Identifier: Apache-2.0
//
// Recordings through the C ABI (c_api.md section 9a): a replay of the
// contract's tiny recordings, a pipeline on it (the worker, the output queue,
// the metrics, the streams) and a recording of the replay written again by the
// pipeline. The format itself is the parity family `recording`.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <depz/depth.h>
#include <depz/depz.h>
#include <depz/inference.h>
#include <nlohmann/json.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <set>
#include <utility>
#include <atomic>
#include <cstring>
#include <map>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>
#if defined(_WIN32)
#include <process.h>
#define getpid _getpid
#else
#include <unistd.h>
#endif

// the source's stand_in seam (a live camera without a device): internal
#include "base/objects.hpp"
#include "cameras/camera_specs.hpp"
#include "platform/camera_controls.hpp"
#include "platform/capture_stream.hpp"
#include "recording/recorder.hpp"
#include "sources/camera_capture.hpp"

namespace fs = std::filesystem;
using json = nlohmann::ordered_json;

namespace {

fs::path contracts() {
  const char *env = std::getenv("DEPZ_CONTRACTS_DIR");
  REQUIRE(env != nullptr);
  return fs::path(env);
}

std::string recording(const char *name) { return (contracts() / "recording" / name).string(); }

struct Context {
  depz_context *ctx = nullptr;
  Context() { REQUIRE(depz_context_create(nullptr, &ctx) == DEPZ_OK); }
  ~Context() { depz_context_release(ctx); }
};

depz_source *replay(depz_context *ctx, const std::string &path, depz_replay_mode mode = DEPZ_REPLAY_EVERY_FRAME,
                    depz_switch pace = DEPZ_SWITCH_OFF) {
  depz_replay_options_t o;
  depz_replay_options_init(&o);
  o.replay_mode = mode;
  o.pace_playback = pace;
  depz_source *s = nullptr;
  REQUIRE(depz_source_create_recording(ctx, path.c_str(), &o, &s) == DEPZ_OK);
  return s;
}

std::string text(depz_status (*fn)(const depz_source *, char *, size_t, size_t *), const depz_source *s) {
  size_t needed = 0;
  REQUIRE(fn(s, nullptr, 0, &needed) == DEPZ_E_INVALID_ARGUMENT);
  std::string buf(needed, '\0');
  REQUIRE(fn(s, buf.data(), buf.size(), &needed) == DEPZ_OK);
  return buf.c_str();
}

std::string details() {
  size_t needed = 0;
  depz_last_error_details(nullptr, 0, &needed);
  std::string buf(needed, '\0');
  REQUIRE(depz_last_error_details(buf.data(), buf.size(), &needed) == DEPZ_OK);
  return buf.c_str();
}

std::string last_message() {
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  return e.message;
}

fs::path temp(const std::string &name) {
  return fs::temp_directory_path() / ("depz-abi-" + std::to_string(::getpid()) + "-" + name);
}

}  // namespace

TEST_CASE("a recording replays: frames, eyes, payload, timing, the end") {
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"));
  REQUIRE(depz_source_open(s) == DEPZ_OK);
  depz_source_info_t info{};
  info.struct_size = sizeof info;
  REQUIRE(depz_source_info(s, &info) == DEPZ_OK);
  CHECK(info.is_live == 0);
  CHECK(info.is_stereo == 1);
  const json vec = json::parse(std::ifstream(contracts() / "recording" / "vectors.json"));
  const json *want = nullptr;
  for (const json &f : vec["files"])
    if (f["file"] == "tiny_stereo.mkv") want = &f["reader"];
  REQUIRE(want != nullptr);
  CHECK(std::string(info.serial) == (*want)["source_info"]["serial"].get<std::string>());
  CHECK(info.width == (*want)["source_info"]["width"].get<int>());
  CHECK(info.height == (*want)["source_info"]["height"].get<int>());

  size_t n = 0;
  while (true) {
    depz_frame *f = nullptr;
    const depz_status st = depz_source_grab(s, 1000, &f);
    if (st == DEPZ_E_END_OF_STREAM) break;  // the end of a finite source
    REQUIRE(st == DEPZ_OK);
    const json &wf = (*want)["frames"][n];
    depz_frame_info_t fi{};
    fi.struct_size = sizeof fi;
    REQUIRE(depz_frame_info(f, &fi) == DEPZ_OK);
    CHECK(fi.pts_us == wf["pts_us"].get<int64_t>());
    CHECK(fi.source_frame_index == wf["source_frame_idx"].get<int64_t>());
    CHECK(fi.sequence == static_cast<int64_t>(n) + 1);  // the grab counter: 1 first, as the reference's
    const void *data = nullptr;
    size_t size = 0;
    REQUIRE(depz_frame_payload(f, &data, &size) == DEPZ_OK);
    CHECK(size == wf["payload_bytes"].get<size_t>());
    depz_image_t raw{}, left{};
    raw.struct_size = left.struct_size = sizeof raw;
    REQUIRE(depz_frame_image(f, DEPZ_IMAGE_RAW, &raw) == DEPZ_OK);
    REQUIRE(depz_frame_image(f, DEPZ_IMAGE_LEFT, &left) == DEPZ_OK);
    CHECK(raw.height == wf["decoded_hw"][0].get<int>());
    CHECK(raw.width == wf["decoded_hw"][1].get<int>());
    CHECK(left.width * 2 == raw.width);
    depz_frame_timing_t t{};
    t.struct_size = sizeof t;
    if (wf["timing"].is_null()) {
      CHECK(depz_frame_timing(f, &t) == DEPZ_E_UNAVAILABLE);
    } else {
      REQUIRE(depz_frame_timing(f, &t) == DEPZ_OK);
      CHECK(t.exposure_start_ns == wf["timing"]["exposure_start_ns"].get<int64_t>());
      CHECK(t.exposure_ns == wf["timing"]["exposure_ns"].get<int64_t>());
    }
    depz_frame_release(f);
    n++;
  }
  CHECK(n == (*want)["frames"].size());

  const json tracks = json::parse(text(depz_source_recording_tracks_json, s));
  {  // before open: {} (the reference's recording_tracks())
    depz_source *closed = replay(c.ctx, recording("tiny_stereo.mkv"));
    CHECK(text(depz_source_recording_tracks_json, closed) == "{}");
    depz_source_release(closed);
  }
  CHECK(tracks.size() == 7);
  CHECK(tracks.contains("frame_timing"));
  const json cam = json::parse(text(depz_source_embedded_camera_json, s));
  CHECK(cam["serial"] == (*want)["source_info"]["serial"]);
  depz_source_release(s);
}

TEST_CASE("a replay's frames carry the camera's frame records the reference reader gives (RawFrame.frame_record)") {
  for (const char *name : {"tiny_mono.mkv", "tiny_stereo.mkv"}) {
    CAPTURE(name);
    Context c;
    depz_source *s = replay(c.ctx, recording(name));
    REQUIRE(depz_source_open(s) == DEPZ_OK);
    depz_source_info_t info{};
    info.struct_size = sizeof info;
    REQUIRE(depz_source_info(s, &info) == DEPZ_OK);
    CHECK(info.is_frame_records_active == 0);  // a replay reads no camera's records
    const json vec = json::parse(std::ifstream(contracts() / "recording" / "vectors.json"));
    const json *want = nullptr;
    for (const json &f : vec["files"])
      if (f["file"] == name) want = &f["reader"]["frames"];
    REQUIRE(want != nullptr);
    size_t n = 0;
    while (true) {
      depz_frame *f = nullptr;
      const depz_status st = depz_source_grab(s, 1000, &f);
      if (st == DEPZ_E_END_OF_STREAM) break;
      REQUIRE(st == DEPZ_OK);
      REQUIRE(n < want->size());
      const json &wr = (*want)[n]["frame_record"];
      depz_frame_info_t fi{};
      fi.struct_size = sizeof fi;
      REQUIRE(depz_frame_info(f, &fi) == DEPZ_OK);
      CHECK(fi.has_frame_record == (wr.is_null() ? 0 : 1));
      if (!wr.is_null() && fi.has_frame_record) {
        CHECK(fi.frame_record_frame == wr["frame"].get<int64_t>());
        CHECK(fi.frame_record_counter == wr["counter"].get<int64_t>());
        CHECK(fi.frame_record_exposure_lines == wr["exposure_lines"].get<int64_t>());
        CHECK(fi.frame_record_frame_length_lines == wr["frame_length_lines"].get<int64_t>());
      } else {
        CHECK(fi.frame_record_frame == 0);  // no record: the fields are 0
      }
      depz_frame_release(f);
      n++;
    }
    CHECK(n == want->size());
    depz_source_release(s);
  }
}

TEST_CASE("schemas other than 6 are refused with path and schema") {
  Context c;
  depz_source *s = nullptr;
  const std::string three = recording("tiny_schema3.mkv");
  CHECK(depz_source_create_recording(c.ctx, three.c_str(), nullptr, &s) == DEPZ_E_RECORDING_NEEDS_MIGRATION);
  CHECK(s == nullptr);
  json d = json::parse(details());
  CHECK(d["schema"] == 3);
  CHECK(d["path"] == three);
  const std::string four = recording("tiny_schema4.mkv");
  CHECK(depz_source_create_recording(c.ctx, four.c_str(), nullptr, &s) == DEPZ_E_RECORDING_UNSUPPORTED);
  CHECK(json::parse(details())["schema"] == 4);
  // No such file: made (the reference's constructor leaves it to open()), open says not_found,
  // and so does a pipeline on it (not no_calibration).
  REQUIRE(depz_source_create_recording(c.ctx, "/nonexistent/x.mkv", nullptr, &s) == DEPZ_OK);
  CHECK(depz_source_open(s) == DEPZ_E_NOT_FOUND);
  depz_pipeline *p = nullptr;
  CHECK(depz_pipeline_create(s, nullptr, 0, nullptr, &p) == DEPZ_E_NOT_FOUND);
  depz_source_release(s);
}

namespace {

std::string cal_json(const depz_calibration *cal) {
  size_t needed = 0;
  REQUIRE(depz_calibration_to_json(cal, nullptr, 0, &needed) == DEPZ_E_INVALID_ARGUMENT);
  std::string buf(needed, '\0');
  REQUIRE(depz_calibration_to_json(cal, buf.data(), buf.size(), &needed) == DEPZ_OK);
  return buf.c_str();
}

std::string pipeline_cal_json(depz_pipeline *p) {
  depz_calibration *cal = nullptr;
  REQUIRE(depz_pipeline_calibration(p, &cal) == DEPZ_OK);
  std::string j = cal_json(cal);
  depz_calibration_release(cal);
  return j;
}

depz_control_t cal_control(depz_pipeline *p, const char *name) {
  depz_control_t k{};
  k.struct_size = sizeof k;
  REQUIRE(depz_control_get(p, DEPZ_SCOPE_CALIBRATION, nullptr, name, &k) == DEPZ_OK);
  return k;
}

}  // namespace

// The calibration's controls on a pipeline (the reference's pipeline.control_set on the
// calibration scope = the active calibration's control_set): the same declarations, the
// same coercion and the same rectification as depz_calibration_with_control_* (whose
// numbers the parity family calibration-api checks against the reference), kept on top of
// the calibration in force, back to the defaults with reset.
TEST_CASE("a pipeline's calibration controls (scope calibration)") {
  Context c;
  depz_pipeline *p = nullptr;
  {
    depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"));
    REQUIRE(depz_pipeline_create(s, nullptr, 0, nullptr, &p) == DEPZ_OK);
    depz_source_release(s);
  }
  size_t n = 0;
  if (!DEPZ_TEST_WITH_PRIVATE) {
    CHECK(depz_controls_count(p, DEPZ_SCOPE_CALIBRATION, nullptr, &n) == DEPZ_E_UNAVAILABLE);
    depz_pipeline_release(p);
    return;
  }
  depz_calibration *base = nullptr;
  REQUIRE(depz_pipeline_calibration(p, &base) == DEPZ_OK);
  const std::string base_json = cal_json(base);

  // the declarations: the calibration's, in its order
  REQUIRE(depz_controls_count(p, DEPZ_SCOPE_CALIBRATION, nullptr, &n) == DEPZ_OK);
  size_t m = 0;
  REQUIRE(depz_calibration_control_count(base, &m) == DEPZ_OK);
  REQUIRE(n == m);
  REQUIRE(n >= 2);
  std::vector<depz_control_t> decl(n);
  for (size_t i = 0; i < n; i++) {
    depz_control_t a{}, b{};
    a.struct_size = b.struct_size = sizeof a;
    REQUIRE(depz_controls_at(p, DEPZ_SCOPE_CALIBRATION, nullptr, i, &a) == DEPZ_OK);
    REQUIRE(depz_calibration_control_at(base, i, &b) == DEPZ_OK);
    CAPTURE(b.name);
    CHECK(std::string(a.name) == b.name);
    CHECK(a.type == b.type);
    CHECK(a.is_text == b.is_text);
    CHECK(a.enum_count == b.enum_count);
    if (!a.is_text) {
      CHECK(a.min == b.min);
      CHECK(a.max == b.max);
      CHECK(a.step == b.step);
      CHECK(a.value == b.value);
      CHECK(a.default_value == b.default_value);
    } else {
      CHECK(std::string(a.value_text) == b.value_text);
      CHECK(std::string(a.default_text) == b.default_text);
    }
    decl[i] = b;
  }
  CHECK(std::string(decl[0].name) == "canvas_fit_mode");

  // A number past its maximum: clamped, as depz_calibration_with_control_number does, and the
  // pipeline's calibration is that one (its rectification, its focal length).
  const depz_control_t *num = nullptr;
  for (const auto &k : decl)
    if (!k.is_text) {
      num = &k;
      break;
    }
  REQUIRE(num != nullptr);
  const std::string name = num->name;
  REQUIRE(depz_control_set_number(p, DEPZ_SCOPE_CALIBRATION, nullptr, name.c_str(), num->max + 0.7) == DEPZ_OK);
  CHECK(cal_control(p, name.c_str()).value == num->max);
  {
    depz_calibration *want = nullptr;
    REQUIRE(depz_calibration_with_control_number(base, name.c_str(), num->max + 0.7, &want) == DEPZ_OK);
    CHECK(pipeline_cal_json(p) == cal_json(want));
    depz_calibration *got = nullptr;
    REQUIRE(depz_pipeline_calibration(p, &got) == DEPZ_OK);
    depz_calibration_info_t gi{}, wi{};
    gi.struct_size = wi.struct_size = sizeof gi;
    REQUIRE(depz_calibration_info(got, &gi) == DEPZ_OK);
    REQUIRE(depz_calibration_info(want, &wi) == DEPZ_OK);
    CHECK(gi.focal_native_px == wi.focal_native_px);
    depz_calibration_release(got);
    depz_calibration_release(want);
  }
  CHECK(cal_json(base) == base_json);  // the handle taken before: a value, not changed
  CHECK(pipeline_cal_json(p) != base_json);

  // rectify_alpha's -1 ("auto", cv2.stereoRectify) kept past the [0, 1] clamp, as a number or text
  const bool alpha = std::any_of(decl.begin(), decl.end(),
                                 [](const depz_control_t &k) { return std::string(k.name) == "rectify_alpha"; });
  if (alpha) {
    REQUIRE(depz_control_set_number(p, DEPZ_SCOPE_CALIBRATION, nullptr, "rectify_alpha", 0.3) == DEPZ_OK);
    REQUIRE(depz_control_set_number(p, DEPZ_SCOPE_CALIBRATION, nullptr, "rectify_alpha", -1.0) == DEPZ_OK);
    CHECK(cal_control(p, "rectify_alpha").value == -1.0);
    REQUIRE(depz_control_set_number(p, DEPZ_SCOPE_CALIBRATION, nullptr, "rectify_alpha", 0.3) == DEPZ_OK);
    REQUIRE(depz_control_set_text(p, DEPZ_SCOPE_CALIBRATION, nullptr, "rectify_alpha", "-1") == DEPZ_OK);
    CHECK(cal_control(p, "rectify_alpha").value == -1.0);
    depz_calibration *want = nullptr;
    REQUIRE(depz_calibration_with_control_number(base, "rectify_alpha", -1.0, &want) == DEPZ_OK);
    depz_calibration *got = nullptr;
    REQUIRE(depz_pipeline_calibration(p, &got) == DEPZ_OK);
    depz_calibration_info_t gi{}, wi{};
    gi.struct_size = wi.struct_size = sizeof gi;
    REQUIRE(depz_calibration_info(got, &gi) == DEPZ_OK);
    REQUIRE(depz_calibration_info(want, &wi) == DEPZ_OK);
    CHECK(gi.focal_native_px == wi.focal_native_px);
    depz_calibration_release(got);
    depz_calibration_release(want);
    CHECK(depz_control_set_number(p, DEPZ_SCOPE_CALIBRATION, nullptr, "rectify_alpha", -0.4) == DEPZ_OK);
    CHECK(cal_control(p, "rectify_alpha").value == 0.0);  // any other value below: clamped
  }

  // a word of the fit-mode menu; refusals change nothing
  REQUIRE(depz_control_set_text(p, DEPZ_SCOPE_CALIBRATION, nullptr, "canvas_fit_mode", "fill-with-cropping") ==
          DEPZ_OK);
  CHECK(std::string(cal_control(p, "canvas_fit_mode").value_text) == "fill-with-cropping");
  const std::string before = pipeline_cal_json(p);
  CHECK(depz_control_set_text(p, DEPZ_SCOPE_CALIBRATION, nullptr, "canvas_fit_mode", "stretch") ==
        DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_control_set_number(p, DEPZ_SCOPE_CALIBRATION, nullptr, "canvas_fit_mode", 1.0) ==
        DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_control_set_text(p, DEPZ_SCOPE_CALIBRATION, nullptr, name.c_str(), "x") == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_control_set_number(p, DEPZ_SCOPE_CALIBRATION, nullptr, "no_such_control", 1.0) == DEPZ_E_NOT_FOUND);
  CHECK(pipeline_cal_json(p) == before);

  // reset: the defaults, and the calibration as it was
  {
    char refused[256];
    size_t needed = 0;
    REQUIRE(depz_controls_reset(p, DEPZ_SCOPE_CALIBRATION, nullptr, refused, sizeof refused, &needed) == DEPZ_OK);
    CHECK(std::string(refused) == "[]");
  }
  for (const auto &k : decl) {
    const depz_control_t now = cal_control(p, k.name);
    CAPTURE(k.name);
    if (k.is_text)
      CHECK(std::string(now.value_text) == k.default_text);
    else
      CHECK(now.value == k.default_value);
  }
  CHECK(pipeline_cal_json(p) == base_json);

  // kept while the pipeline runs under replay_calibration_mode "exclude_controls", on
  // whichever calibration is in force (the recording's packets change its extrinsics as it
  // plays; under "all" their control values replace the pipeline's: the parity family
  // pipeline-corrections)
  REQUIRE(depz_control_set_text(p, DEPZ_SCOPE_PIPELINE, nullptr, "replay_calibration_mode", "exclude_controls") ==
          DEPZ_OK);
  REQUIRE(depz_control_set_text(p, DEPZ_SCOPE_CALIBRATION, nullptr, "canvas_fit_mode", "fill-with-cropping") ==
          DEPZ_OK);
  REQUIRE(depz_control_set_number(p, DEPZ_SCOPE_CALIBRATION, nullptr, name.c_str(), num->max + 0.7) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  depz_frame *f = nullptr;
  while (depz_pipeline_get(p, 2000, &f) == DEPZ_OK) depz_frame_release(f);
  CHECK(std::string(cal_control(p, "canvas_fit_mode").value_text) == "fill-with-cropping");
  CHECK(cal_control(p, name.c_str()).value == num->max);
  const json now = json::parse(pipeline_cal_json(p));
  CHECK(now["canvas_fit_mode"] == "fill-with-cropping");
  CHECK(now[name].get<double>() == num->max);
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_calibration_release(base);
  depz_pipeline_release(p);
}

// The user's calibration and correction (Python: Pipeline.set_calibration / apply_correction;
// their numbers against the reference: the parity family pipeline-corrections): applied at
// once on a pipeline not running, between two frames on a running one; absolute against the
// source's calibration; refusals change nothing; recalibration starts over from them.
TEST_CASE("a pipeline's calibration and correction set by the user") {
  Context c;
  depz_pipeline *p = nullptr;
  {
    depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"));
    depz_recal_config_t rc;
    depz_recal_config_init(&rc);
    rc.mode = DEPZ_RECAL_MANUAL;
    depz_pipeline_config_t cfg;
    depz_pipeline_config_init(&cfg);
    cfg.recalibration = &rc;
    REQUIRE(depz_pipeline_create(s, nullptr, 0, &cfg, &p) == DEPZ_OK);
    depz_source_release(s);
  }
  if (!DEPZ_TEST_WITH_PRIVATE) {
    CHECK(depz_pipeline_apply_correction(p, 0.001, 0.0, 0.0, 0.0) == DEPZ_E_UNAVAILABLE);
    CHECK(depz_pipeline_set_calibration(p, nullptr) == DEPZ_E_UNAVAILABLE);
    depz_pipeline_release(p);
    return;
  }
  CHECK(depz_pipeline_apply_correction(nullptr, 0.0, 0.0, 0.0, 0.0) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_pipeline_set_calibration(p, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  // the user's calibration alone: the recording's calibration track would replace its control
  // values at its next packet ("all"; the parity family pipeline-corrections has those cases)
  REQUIRE(depz_control_set_text(p, DEPZ_SCOPE_PIPELINE, nullptr, "replay_calibration_mode", "none") == DEPZ_OK);
  const std::string base_json = pipeline_cal_json(p);

  // not finite: refused, nothing changes
  CHECK(depz_pipeline_apply_correction(p, 0.001, std::nan(""), 0.0, 0.0) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(last_message() == "the correction's terms must be finite numbers");
  CHECK(pipeline_cal_json(p) == base_json);

  // absolute against the source's calibration: twice is once; zero is the base's extrinsics
  REQUIRE(depz_pipeline_apply_correction(p, 0.002, -0.001, 0.0005, 0.001) == DEPZ_OK);
  const std::string corrected = pipeline_cal_json(p);
  CHECK(corrected != base_json);
  REQUIRE(depz_pipeline_apply_correction(p, 0.002, -0.001, 0.0005, 0.001) == DEPZ_OK);
  CHECK(pipeline_cal_json(p) == corrected);
  {
    // extrinsics only: the left eye and the right eye's intrinsics are the base's
    const json a = json::parse(corrected), b = json::parse(base_json);
    CHECK(a["cameras"][0] == b["cameras"][0]);
    CHECK(a["cameras"][1]["model"] == b["cameras"][1]["model"]);
    CHECK(a["cameras"][1]["transform"] != b["cameras"][1]["transform"]);
  }
  // recalibration starts over from it: no correction of its own, no store, no event
  depz_recal_status_t st{};
  st.struct_size = sizeof st;
  REQUIRE(depz_recal_status(p, &st) == DEPZ_OK);
  CHECK(st.correction_pitch == 0.0);
  CHECK(st.correction_yaw == 0.0);
  CHECK(st.corrections_applied == 0);
  CHECK(std::string(st.storage) == "none");

  // a mono calibration on a stereo source: refused, nothing changes
  {
    json mono = json::parse(base_json);
    mono["cameras"] = json::array({mono["cameras"][0]});
    mono["cameras"][0].erase("role");
    depz_calibration *m = nullptr;
    REQUIRE(depz_calibration_from_json(mono.dump().c_str(), &m) == DEPZ_OK);
    CHECK(depz_pipeline_set_calibration(p, m) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(last_message() == "a stereo source needs a stereo calibration");
    depz_calibration_release(m);
    CHECK(pipeline_cal_json(p) == corrected);
  }

  // a calibration given whole, on a running pipeline: in force when the call returns, its
  // control values too
  json user = json::parse(base_json);
  user["rectify_alpha"] = 0.25;
  depz_calibration *u = nullptr;
  REQUIRE(depz_calibration_from_json(user.dump().c_str(), &u) == DEPZ_OK);
  REQUIRE(depz_control_set_number(p, DEPZ_SCOPE_CALIBRATION, nullptr, "rectify_alpha", 0.5) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  depz_frame *f = nullptr;
  REQUIRE(depz_pipeline_get(p, 30000, &f) == DEPZ_OK);
  depz_frame_release(f);
  REQUIRE(depz_pipeline_set_calibration(p, u) == DEPZ_OK);
  CHECK(json::parse(pipeline_cal_json(p))["rectify_alpha"].get<double>() == 0.25);
  CHECK(cal_control(p, "rectify_alpha").value == 0.25);
  REQUIRE(depz_pipeline_get(p, 30000, &f) == DEPZ_OK);  // frames go on
  depz_frame_release(f);
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_calibration_release(u);

  // after stop: applied to the stopped pipeline (the reference runs the command on the
  // caller's thread); the pipeline keeps its own reference, the caller may release at once
  {
    user["rectify_alpha"] = 0.75;
    depz_calibration *v = nullptr;
    REQUIRE(depz_calibration_from_json(user.dump().c_str(), &v) == DEPZ_OK);
    REQUIRE(depz_pipeline_set_calibration(p, v) == DEPZ_OK);
    depz_calibration_release(v);
    CHECK(json::parse(pipeline_cal_json(p))["rectify_alpha"].get<double>() == 0.75);
    REQUIRE(depz_pipeline_apply_correction(p, 0.002, -0.001, 0.0005, 0.001) == DEPZ_OK);
    CHECK(json::parse(pipeline_cal_json(p))["cameras"][1]["transform"] ==
          json::parse(corrected)["cameras"][1]["transform"]);
  }
  depz_pipeline_release(p);

  // a mono source: no correction
  {
    depz_source *s = replay(c.ctx, recording("tiny_mono.mkv"));
    depz_pipeline *m = nullptr;
    REQUIRE(depz_pipeline_create(s, nullptr, 0, nullptr, &m) == DEPZ_OK);
    depz_source_release(s);
    CHECK(depz_pipeline_apply_correction(m, 0.001, 0.0, 0.0, 0.0) == DEPZ_E_UNAVAILABLE);
    CHECK(last_message() == "a correction needs a stereo calibration");
    depz_pipeline_release(m);
  }
}

TEST_CASE("a pipeline on a replay: the worker, every frame, the end, metrics and streams") {
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_mono.mkv"));
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.output_drop_policy = DEPZ_DROP_BLOCK;
  cfg.streams = DEPZ_STREAM_RAW;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, nullptr, 0, &cfg, &p) == DEPZ_OK);
  depz_source_release(s);
  depz_calibration *cal = nullptr;
  // before start: the source's base calibration (the reference's active_calibration)
  CHECK(depz_pipeline_calibration(p, &cal) == (DEPZ_TEST_WITH_PRIVATE ? DEPZ_OK : DEPZ_E_UNAVAILABLE));
  depz_calibration_release(cal);
  cal = nullptr;
  depz_frame *none = nullptr;
  CHECK(depz_pipeline_get(p, 0, &none) == DEPZ_E_INVALID_STATE);  // not started
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  int64_t frames = 0;
  depz_frame *f = nullptr;
  depz_status st;
  while ((st = depz_pipeline_get(p, 2000, &f)) == DEPZ_OK) {
    depz_frame_info_t fi{};
    fi.struct_size = sizeof fi;
    depz_frame_info(f, &fi);
    CHECK(fi.frame_number == frames++);  // from 0
    depz_frame_release(f);
  }
  CHECK(st == DEPZ_E_END_OF_STREAM);  // drained, then the end
  // the pipeline runs on at the end (the reference's is_running): the end again, at once
  CHECK(depz_pipeline_get(p, 2000, &f) == DEPZ_E_END_OF_STREAM);
  depz_pipeline_info_t run{};
  run.struct_size = sizeof run;
  REQUIRE(depz_pipeline_info(p, &run) == DEPZ_OK);
  CHECK(run.is_running == 1);
  // the calibration in force: the geometry's object (closed), a value
  if (DEPZ_TEST_WITH_PRIVATE) {
    REQUIRE(depz_pipeline_calibration(p, &cal) == DEPZ_OK);
    depz_calibration_info_t ci{};
    ci.struct_size = sizeof ci;
    REQUIRE(depz_calibration_info(cal, &ci) == DEPZ_OK);
    CHECK(ci.is_stereo == 0);  // tiny_mono.mkv
    CHECK(ci.baseline_m == 0.0);  // the reference's Calibration.baseline_m of a mono calibration
    CHECK(ci.image_width > 0);
    const std::string lens = ci.lens_model;  // the reference's LensModel value
    CHECK((lens == "opencv5" || lens == "opencv8" || lens == "kb4" || lens == "eucm" || lens == "splined"));
    size_t needed = 0;
    REQUIRE(depz_calibration_to_json(cal, nullptr, 0, &needed) == DEPZ_E_INVALID_ARGUMENT);
    std::string buf(needed, '\0');
    REQUIRE(depz_calibration_to_json(cal, buf.data(), buf.size(), &needed) == DEPZ_OK);
    CHECK(json::parse(buf.c_str()).is_object());
    depz_calibration_release(cal);
  } else {
    CHECK(depz_pipeline_calibration(p, &cal) == DEPZ_E_UNAVAILABLE);  // no geometry without the closed part
  }
  CHECK(frames > 0);
  depz_error_t e{};
  e.struct_size = sizeof e;
  REQUIRE(depz_pipeline_last_error(p, &e) == DEPZ_OK);
  CHECK(e.code == DEPZ_OK);  // the end of a replay is no problem
  depz_pipeline_metrics_t m{};
  m.struct_size = sizeof m;
  REQUIRE(depz_pipeline_metrics(p, &m) == DEPZ_OK);
  CHECK(m.output_drops == 0);
  CHECK(m.inference_in_flight == 0);  // no stages: no engine runs (R10-5)
  CHECK(m.decode_p50_us > 0);  // the source's JPEG decode, not the wait for a frame

  // depth needs disparity; disparity off while depth is on: refused without cascade
  REQUIRE(depz_pipeline_set_streams(p, DEPZ_STREAM_RAW | DEPZ_STREAM_DEPTH, 0) == DEPZ_OK);
  depz_pipeline_info_t pi{};
  pi.struct_size = sizeof pi;
  REQUIRE(depz_pipeline_info(p, &pi) == DEPZ_OK);
  CHECK(pi.streams == (DEPZ_STREAM_RAW | DEPZ_STREAM_DISPARITY | DEPZ_STREAM_DEPTH));
  CHECK(depz_pipeline_set_streams(p, DEPZ_STREAM_RAW | DEPZ_STREAM_DEPTH, 0) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_pipeline_set_streams(p, DEPZ_STREAM_RAW, 1) == DEPZ_OK);  // cascade: depth off with disparity
  REQUIRE(depz_pipeline_info(p, &pi) == DEPZ_OK);
  CHECK(pi.streams == DEPZ_STREAM_RAW);
  // recording: pause and resume with nothing recorded do nothing (the reference)
  CHECK(depz_recording_pause(p) == DEPZ_OK);
  CHECK(depz_recording_resume(p) == DEPZ_OK);
  depz_recording_status_t idle{};
  idle.struct_size = sizeof idle;
  REQUIRE(depz_recording_status(p, &idle) == DEPZ_OK);
  CHECK((idle.is_recording == 0 && idle.path[0] == '\0' && idle.frames_written == 0));
  depz_recording_options_t bad{};  // struct_size not set
  CHECK(depz_recording_start(p, temp("bad.mkv").string().c_str(), &bad) == DEPZ_E_UNSUPPORTED_VERSION);
  // capture_still at the end: no frame can come, so no wait without limit
  depz_recording_result_t still{};
  still.struct_size = sizeof still;
  CHECK(depz_recording_capture_still(p, temp("x.mkv").string().c_str(), -2, &still) == DEPZ_E_INVALID_ARGUMENT);
  REQUIRE(depz_recording_capture_still(p, temp("eof.mkv").string().c_str(), -1, &still) == DEPZ_OK);
  CHECK(still.frames == 0);
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  CHECK(depz_pipeline_calibration(p, &cal) == (DEPZ_TEST_WITH_PRIVATE ? DEPZ_OK : DEPZ_E_UNAVAILABLE));  // after stop too
  depz_calibration_release(cal);
  depz_pipeline_release(p);
  // the still written at the end (no frames, a file all the same): not left in the temp folder
  std::error_code ec;
  CHECK(fs::exists(temp("eof.mkv")));
  for (const char *name : {"eof.mkv", "x.mkv", "bad.mkv"}) fs::remove(temp(name), ec);
}

TEST_CASE("a pipeline records its replay again: the same frames, timing and calibration") {
  for (const char *name : {"tiny_stereo.mkv", "tiny_mono.mkv"}) {
    CAPTURE(std::string(name));
    for (depz_replay_mode mode : {DEPZ_REPLAY_EVERY_FRAME, DEPZ_REPLAY_REALTIME}) {
      CAPTURE(mode);
      const bool realtime = mode == DEPZ_REPLAY_REALTIME;
      Context c;
      // realtime: paced and looping, the pump fans every frame out to the recorder
      depz_replay_options_t o;
      depz_replay_options_init(&o);
      o.replay_mode = mode;
      o.pace_playback = realtime ? DEPZ_SWITCH_ON : DEPZ_SWITCH_OFF;
      o.loop = realtime ? DEPZ_SWITCH_ON : DEPZ_SWITCH_OFF;
      depz_source *s = nullptr;
      REQUIRE(depz_source_create_recording(c.ctx, recording(name).c_str(), &o, &s) == DEPZ_OK);
      depz_pipeline_config_t cfg;
      depz_pipeline_config_init(&cfg);
      cfg.output_drop_policy = DEPZ_DROP_BLOCK;
      // every frame: one frame queued, the worker waits on the next, so the last
      // frames reach the recorder that starts after the pipeline
      cfg.max_output_queue = 1;
      depz_pipeline *p = nullptr;
      REQUIRE(depz_pipeline_create(s, nullptr, 0, &cfg, &p) == DEPZ_OK);
      CHECK(depz_recording_start(p, "x.mkv", nullptr) == DEPZ_E_INVALID_STATE);  // not started
      REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
      const fs::path out = temp(std::string(realtime ? "rt-" : "ef-") + name);
      REQUIRE(depz_recording_start(p, out.string().c_str(), nullptr) == DEPZ_OK);
      CHECK(depz_recording_start(p, out.string().c_str(), nullptr) == DEPZ_E_INVALID_STATE);
      depz_frame *f = nullptr;
      int got = 0;
      while ((!realtime || got < 8) && depz_pipeline_get(p, 3000, &f) == DEPZ_OK) {
        depz_frame_release(f);
        got++;
      }
      depz_recording_status_t rs{};
      rs.struct_size = sizeof rs;
      REQUIRE(depz_recording_status(p, &rs) == DEPZ_OK);
      CHECK(rs.is_recording == 1);
      depz_recording_result_t r{};
      r.struct_size = sizeof r;
      REQUIRE(depz_recording_stop(p, &r) == DEPZ_OK);
      CHECK(r.has_error == 0);
      REQUIRE(r.frames > 0);
      CHECK(depz_recording_stop(p, &r) == DEPZ_E_INVALID_STATE);
      REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);

      // the copy: every frame_timing packet is one of the original's (the sequence
      // is the replay's own count, as the reference's MkvSource gives it), its first
      // calibration one of the original's calibrations, camera.json the same bytes
      depz_source *a = replay(c.ctx, recording(name));
      depz_source *b = replay(c.ctx, out.string());
      REQUIRE(depz_source_open(a) == DEPZ_OK);
      REQUIRE(depz_source_open(b) == DEPZ_OK);
      const json ta = json::parse(text(depz_source_recording_tracks_json, a));
      const json tb = json::parse(text(depz_source_recording_tracks_json, b));
      auto unsequenced = [](json v) {
        v.erase("sequence");
        return v;
      };
      std::vector<json> originals;
      for (const json &pk : ta["frame_timing"]) originals.push_back(unsequenced(pk[1]));
      REQUIRE(tb["frame_timing"].size() == static_cast<size_t>(r.frames));
      for (const json &pk : tb["frame_timing"])
        CHECK(std::find(originals.begin(), originals.end(), unsequenced(pk[1])) != originals.end());
      if (!realtime) {  // every frame from where the worker was: the original's tail, in order
        const size_t skip = originals.size() - tb["frame_timing"].size();
        for (size_t k = 0; k < tb["frame_timing"].size(); k++)
          CHECK(unsequenced(tb["frame_timing"][k][1]) == originals[skip + k]);
      }
      // the calibration in force when it started: one of the original's packets, or
      // the camera's base calibration before the first
      const json &first = tb["calibration"][0][1]["calibration"];
      bool known = first == json::parse(text(depz_source_embedded_camera_json, a)).value("base_calibration", json());
      for (const json &pk : ta["calibration"]) known = known || pk[1]["calibration"] == first;
      if (!known) MESSAGE("the copy's first calibration: " << first.dump().substr(0, 400));
      CHECK(known);
      CHECK(tb["calibration"][0][1]["cause"] == "start");
      CHECK(text(depz_source_embedded_camera_json, a) == text(depz_source_embedded_camera_json, b));
      depz_source_release(a);
      depz_source_release(b);
      depz_pipeline_release(p);
      depz_source_release(s);
      std::error_code ec;
      fs::remove(out, ec);
    }
  }
}

namespace {

// A pipeline on a looping, unpaced every-frame replay: frames as fast as they decode.
depz_pipeline *looping_pipeline(depz_context *ctx) {
  depz_replay_options_t o;
  depz_replay_options_init(&o);
  o.replay_mode = DEPZ_REPLAY_EVERY_FRAME;
  o.pace_playback = DEPZ_SWITCH_OFF;
  o.loop = DEPZ_SWITCH_ON;
  depz_source *s = nullptr;
  const std::string path = recording("tiny_stereo.mkv");
  REQUIRE(depz_source_create_recording(ctx, path.c_str(), &o, &s) == DEPZ_OK);
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.streams = DEPZ_STREAM_RAW;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, nullptr, 0, &cfg, &p) == DEPZ_OK);
  depz_source_release(s);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  return p;
}

depz_recording_status_t recording_status(depz_pipeline *p) {
  depz_recording_status_t st{};
  st.struct_size = sizeof st;
  REQUIRE(depz_recording_status(p, &st) == DEPZ_OK);
  return st;
}

}  // namespace

// Mid-stream calibration packets (Python: DepthPipeline._patch_calibration and
// _handle_set_calibration_control): a calibration control set and a recalibration
// applied while recording each write a calibration packet of the calibration in force
// then (cause user / recalibration, the recalibration's event), in force from the frame
// after the last one the worker took (its pts + 1 ms). Recalibration: the closed part.
TEST_CASE("a recording keeps the calibration changes made while it runs: user and recalibration packets") {
  if (!DEPZ_TEST_WITH_PRIVATE) return;
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"));
  depz_recal_config_t rc;
  depz_recal_config_init(&rc);
  rc.mode = DEPZ_RECAL_MANUAL;
  rc.persist = DEPZ_SWITCH_OFF;  // nothing written to a camera or the web
  rc.web_copy = DEPZ_SWITCH_OFF;
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.output_drop_policy = DEPZ_DROP_BLOCK;
  cfg.max_output_queue = 1;  // the worker waits on the consumer: the changes land mid-stream
  cfg.recalibration = &rc;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, nullptr, 0, &cfg, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  const fs::path out = temp("mid-stream-calibration.mkv");
  REQUIRE(depz_recording_start(p, out.string().c_str(), nullptr) == DEPZ_OK);
  // A frame taken out; then time for the worker to take the next one (recorded: the
  // recording runs) and wait with it on the full queue: the change comes after that frame.
  auto next = [p] {
    depz_frame *g = nullptr;
    REQUIRE(depz_pipeline_get(p, 3000, &g) == DEPZ_OK);
    depz_frame_release(g);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
  };
  next();
  REQUIRE(depz_control_set_number(p, DEPZ_SCOPE_CALIBRATION, nullptr, "rectify_alpha", 0.5) == DEPZ_OK);
  const json user_cal = json::parse(pipeline_cal_json(p));
  next();
  REQUIRE(depz_recal_reset(p, 5000) == DEPZ_OK);
  depz_frame *f = nullptr;
  const json recal_cal = json::parse(pipeline_cal_json(p));
  while (depz_pipeline_get(p, 3000, &f) == DEPZ_OK) depz_frame_release(f);
  depz_recording_result_t r{};
  r.struct_size = sizeof r;
  REQUIRE(depz_recording_stop(p, &r) == DEPZ_OK);
  CHECK(r.has_error == 0);
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_pipeline_release(p);
  depz_source_release(s);

  depz_source *b = replay(c.ctx, out.string());
  REQUIRE(depz_source_open(b) == DEPZ_OK);
  const json tracks = json::parse(text(depz_source_recording_tracks_json, b));
  depz_source_release(b);
  std::set<int64_t> frames;
  for (const json &pk : tracks["frame_timing"]) frames.insert(pk[0].get<int64_t>());
  std::vector<json> user, recal;
  int64_t last = -1;
  for (const json &pk : tracks["calibration"]) {
    const int64_t pts = pk[0].get<int64_t>();
    CHECK(pts >= last);  // written in the order they came, at the times they are in force
    last = pts;
    const std::string cause = pk[1]["cause"];
    if (cause == "start") continue;
    // from the frame after one the worker took: that frame's time + 1 ms
    CAPTURE(pk.dump().substr(0, 300));
    CHECK(frames.count(pts - 1000) == 1);
    (cause == "user" ? user : recal).push_back(pk);
  }
  REQUIRE(user.size() == 1);
  REQUIRE(recal.size() == 1);
  CHECK(user[0][0].get<int64_t>() <= recal[0][0].get<int64_t>());
  const json &u = user[0][1];
  CHECK(u["calibration"] == user_cal);
  CHECK(u["calibration"]["rectify_alpha"].get<double>() == 0.5);
  CHECK(!u.contains("event"));
  CHECK(u.contains("correction"));  // the replay's own in force (none: null)
  const json &k = recal[0][1];
  CHECK(k["calibration"] == recal_cal);
  CHECK(k["calibration"]["rectify_alpha"].get<double>() == 0.5);  // the controls stay on top
  const json zero = json{{"pitch", 0.0}, {"roll", 0.0}, {"yaw", 0.0}, {"ty", 0.0}};
  CHECK(k["correction"] == zero);
  CHECK(k["event"] == json{{"kind", "reset"}, {"before_px", nullptr}, {"after_px", nullptr}, {"correction", zero}});
  std::error_code ec;
  fs::remove(out, ec);
}

TEST_CASE("recording durability: start creates the file, a folder that cannot be written is refused there") {
  Context c;
  depz_pipeline *p = looping_pipeline(c.ctx);
  // a "folder" that is a file: no recording can be created under it (also as root)
  const fs::path blocker = temp("blocker");
  std::ofstream(blocker.string()) << "x";
  const fs::path refused = blocker / "x.mkv";
  CHECK(depz_recording_start(p, refused.string().c_str(), nullptr) == DEPZ_E_IO_ERROR);
  const json d = json::parse(details());
  CHECK(d["path"] == refused.string());
  CHECK(recording_status(p).is_recording == 0);
  std::error_code ec;
  CHECK_FALSE(fs::exists(refused, ec));
  // the file is there when start() returns (the header waits for the first frame)
  const fs::path made = temp("made") / "sub" / "x.mkv";
  REQUIRE(depz_recording_start(p, made.string().c_str(), nullptr) == DEPZ_OK);
  CHECK(fs::is_regular_file(made));
  depz_recording_result_t res{};
  res.struct_size = sizeof res;
  REQUIRE(depz_recording_stop(p, &res) == DEPZ_OK);
  depz_pipeline_release(p);
  fs::remove(blocker, ec);
  fs::remove_all(temp("made"), ec);
}

TEST_CASE("capture_still: one frame") {
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"), DEPZ_REPLAY_REALTIME, DEPZ_SWITCH_ON);
  depz_replay_options_t o;
  depz_replay_options_init(&o);
  o.loop = DEPZ_SWITCH_ON;
  depz_source_release(s);
  REQUIRE(depz_source_create_recording(c.ctx, recording("tiny_stereo.mkv").c_str(), &o, &s) == DEPZ_OK);
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, nullptr, 0, nullptr, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  const fs::path out = temp("still.mkv");
  depz_recording_result_t r{};
  r.struct_size = sizeof r;
  REQUIRE(depz_recording_capture_still(p, out.string().c_str(), 3000, &r) == DEPZ_OK);
  CHECK(r.frames == 1);
  depz_pipeline_release(p);
  depz_source *b = replay(c.ctx, out.string());
  REQUIRE(depz_source_open(b) == DEPZ_OK);
  depz_frame *f = nullptr;
  CHECK(depz_source_grab(b, 1000, &f) == DEPZ_OK);
  depz_frame_release(f);
  CHECK(depz_source_grab(b, 1000, &f) == DEPZ_E_END_OF_STREAM);
  depz_source_release(b);
  depz_source_release(s);
  std::error_code ec;
  fs::remove(out, ec);
}

namespace {

// The index of the frame a grab hands out; -1: none in time (paused), -2: the end.
int64_t grab_index(depz_source *s, int32_t timeout_ms = 300) {
  depz_frame *f = nullptr;
  const depz_status st = depz_source_grab(s, timeout_ms, &f);
  if (st == DEPZ_E_TIMEOUT) return -1;
  if (st == DEPZ_E_END_OF_STREAM) return -2;
  REQUIRE(st == DEPZ_OK);
  depz_frame_info_t fi{};
  fi.struct_size = sizeof fi;
  REQUIRE(depz_frame_info(f, &fi) == DEPZ_OK);
  depz_frame_release(f);
  return fi.source_frame_index;
}

depz_replay_info_t replay_info(const depz_source *s) {
  depz_replay_info_t r{};
  r.struct_size = sizeof r;
  REQUIRE(depz_source_replay_info(s, &r) == DEPZ_OK);
  return r;
}

}  // namespace

TEST_CASE("a replay's metadata without a grab, and clock_domain in the source info") {
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"));
  depz_replay_info_t r = replay_info(s);  // before open: the index is not read yet
  CHECK(r.frame_count == 0);
  CHECK(std::isnan(r.fps_measured));
  CHECK(r.replay_mode == DEPZ_REPLAY_EVERY_FRAME);
  CHECK(r.at_eof == 0);
  CHECK(depz_source_replay_pause(s) == DEPZ_E_INVALID_STATE);  // not open
  REQUIRE(depz_source_open(s) == DEPZ_OK);
  r = replay_info(s);
  CHECK(r.frame_count == 6);
  CHECK(r.fps_target == doctest::Approx(30.0));
  CHECK(r.fps_measured > 0);
  CHECK(r.duration_us >= 0);
  CHECK(r.current_frame == -1);
  depz_source_info_t info{};
  info.struct_size = sizeof info;
  REQUIRE(depz_source_info(s, &info) == DEPZ_OK);
  CHECK(std::string(info.clock_domain) == "linux_monotonic");  // the file's CLOCK_DOMAIN tag
  CHECK(std::string(info.fourcc) == "MJPG");                   // the recorded payload's format
  depz_calibration *base = nullptr, *active = nullptr;
  const depz_status want = DEPZ_TEST_WITH_PRIVATE ? DEPZ_OK : DEPZ_E_UNAVAILABLE;
  CHECK(depz_source_base_calibration(s, &base) == want);
  CHECK(depz_source_active_calibration(s, &active) == want);
  depz_calibration_release(base);
  depz_calibration_release(active);
  depz_source_release(s);

  // a program's own source is no recording
  depz_source_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.open = [](void *, depz_source_info_t *i) {
    i->width = i->height = 2;
    return static_cast<depz_status>(DEPZ_OK);
  };
  vt.grab = [](void *, int32_t, depz_image_t *, int64_t *) { return static_cast<depz_status>(DEPZ_E_TIMEOUT); };
  depz_source *own = nullptr;
  REQUIRE(depz_source_create_custom(c.ctx, &vt, &own) == DEPZ_OK);
  depz_replay_info_t no{};
  no.struct_size = sizeof no;
  CHECK(depz_source_replay_info(own, &no) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_source_replay_step(own, 1) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_source_base_calibration(own, &base) == DEPZ_E_UNAVAILABLE);
  REQUIRE(depz_source_open(own) == DEPZ_OK);
  REQUIRE(depz_source_info(own, &info) == DEPZ_OK);
  CHECK(std::string(info.clock_domain) == "unknown");
  CHECK(std::string(info.fourcc).empty());  // a source that gives no format: no payload
  depz_source_release(own);
}

TEST_CASE("a replay's capture mode, stream size and recorded controls and pipeline at its position") {
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"));
  // before open: nothing read yet (the reference: mode_slug None, capture_size None, {} and {})
  depz_replay_info_t r = replay_info(s);
  CHECK(std::string(r.mode_slug).empty());
  CHECK((r.eye_rotation_deg == 0 && r.stream_width == 0 && r.stream_height == 0));
  CHECK(text(depz_source_recorded_camera_controls_json, s) == "{}");
  CHECK(text(depz_source_recorded_pipeline_json, s) == "{}");
  REQUIRE(depz_source_open(s) == DEPZ_OK);
  // the reference on this file (MkvSource): mode_slug "64x36@30/MJPG/stereo", _stream_size
  // (128, 36), eye_rotation_deg 0; the tracks' packets at 0 in force from open
  r = replay_info(s);
  CHECK(std::string(r.mode_slug) == "64x36@30/MJPG/stereo");
  CHECK((r.eye_rotation_deg == 0 && r.stream_width == 128 && r.stream_height == 36));
  const json first = {{"exposure_time_absolute", 156}, {"gain", 16}, {"white_balance_automatic", true}};
  const json later = {{"exposure_time_absolute", 312}, {"gain", 16}, {"white_balance_automatic", true}};
  CHECK(json::parse(text(depz_source_recorded_camera_controls_json, s)).dump() == first.dump());
  CHECK(json::parse(text(depz_source_recorded_pipeline_json, s)).dump() == json({{"mono_eye", "left"}}).dump());
  // frames 0-2 (pts 0, 33000, 67000) keep the first packets; frame 3 (pts 100000) the second
  for (int i = 0; i < 4; i++) {
    depz_frame *f = nullptr;
    REQUIRE(depz_source_grab(s, 5000, &f) == DEPZ_OK);
    depz_frame_release(f);
    CAPTURE(i);
    const json want = i < 3 ? first : later;
    CHECK(json::parse(text(depz_source_recorded_camera_controls_json, s)).dump() == want.dump());
    CHECK(json::parse(text(depz_source_recorded_pipeline_json, s)).dump() ==
          json({{"mono_eye", i < 3 ? "left" : "right"}}).dump());
  }
  // a seek moves them back with the position
  REQUIRE(depz_source_replay_seek_us(s, 0) == DEPZ_OK);
  CHECK(json::parse(text(depz_source_recorded_camera_controls_json, s)).dump() == first.dump());
  CHECK(json::parse(text(depz_source_recorded_pipeline_json, s)).dump() == json({{"mono_eye", "left"}}).dump());
  depz_source_release(s);

  // a recording without those tracks (tiny_mono.mkv): {} and {}; its mode is one-eyed
  depz_source *mono = replay(c.ctx, recording("tiny_mono.mkv"));
  REQUIRE(depz_source_open(mono) == DEPZ_OK);
  r = replay_info(mono);
  CHECK(std::string(r.mode_slug) == "64x36@30/MJPG");
  CHECK((r.stream_width == 64 && r.stream_height == 36));
  CHECK(text(depz_source_recorded_camera_controls_json, mono) == "{}");
  CHECK(text(depz_source_recorded_pipeline_json, mono) == "{}");
  depz_source_release(mono);

  // a program's own source is no recording
  depz_source_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.open = [](void *, depz_source_info_t *i) {
    i->width = i->height = 2;
    return static_cast<depz_status>(DEPZ_OK);
  };
  vt.grab = [](void *, int32_t, depz_image_t *, int64_t *) { return static_cast<depz_status>(DEPZ_E_TIMEOUT); };
  depz_source *own = nullptr;
  REQUIRE(depz_source_create_custom(c.ctx, &vt, &own) == DEPZ_OK);
  size_t need = 0;
  CHECK(depz_source_recorded_camera_controls_json(own, nullptr, 0, &need) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_source_recorded_pipeline_json(own, nullptr, 0, &need) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_source_recorded_pipeline_json(nullptr, nullptr, 0, &need) == DEPZ_E_INVALID_ARGUMENT);
  depz_source_release(own);
}

namespace {

// Polls `done` (no fixed sleep decides anything: a generous deadline, the condition returns early).
template <typename F>
bool reached(F done, int deadline_ms = 60000) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(deadline_ms);
  while (!done()) {
    if (std::chrono::steady_clock::now() > end) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  return true;
}

// Takes every frame up to the end; the frame numbers taken.
std::vector<int64_t> drain(depz_pipeline *p) {
  std::vector<int64_t> numbers;
  depz_frame *f = nullptr;
  depz_status st;
  while ((st = depz_pipeline_get(p, 20000, &f)) == DEPZ_OK) {
    depz_frame_info_t fi{};
    fi.struct_size = sizeof fi;
    depz_frame_info(f, &fi);
    numbers.push_back(fi.frame_number);
    depz_frame_release(f);
  }
  CHECK(st == DEPZ_E_END_OF_STREAM);
  return numbers;
}

}  // namespace

TEST_CASE("an every-frame replay blocks by default: a late consumer gets every frame; a named policy is kept") {
  Context c;
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  CHECK(cfg.output_drop_policy == DEPZ_DROP_SOURCE_DEFAULT);  // what init sets: the source's
  cfg.streams = DEPZ_STREAM_RAW;
  cfg.max_output_queue = 2;

  // No policy named: the worker fills the queue (frames 0 and 1), holds the third and waits.
  // The consumer starts only then, and still gets every frame of the file, in order.
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"));
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, nullptr, 0, &cfg, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  REQUIRE(reached([&] { return replay_info(s).current_frame >= 2; }));  // (0-based: the third is out)
  const int64_t count = replay_info(s).frame_count;
  REQUIRE(count > 3);
  CHECK(replay_info(s).at_eof == 0);  // it waits; it did not play on
  std::vector<int64_t> numbers = drain(p);
  REQUIRE(static_cast<int64_t>(numbers.size()) == count);
  for (int64_t i = 0; i < count; i++) CHECK(numbers[static_cast<size_t>(i)] == i);  // from 0, as the reference's _frame_number
  depz_pipeline_metrics_t m{};
  m.struct_size = sizeof m;
  REQUIRE(depz_pipeline_metrics(p, &m) == DEPZ_OK);
  CHECK(m.output_drops == 0);
  depz_pipeline_stop(p);
  depz_pipeline_release(p);
  depz_source_release(s);

  // DEPZ_DROP_OLDEST named: kept. The file plays to its end without a consumer, frames are dropped.
  cfg.output_drop_policy = DEPZ_DROP_OLDEST;
  s = replay(c.ctx, recording("tiny_stereo.mkv"));
  REQUIRE(depz_pipeline_create(s, nullptr, 0, &cfg, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  REQUIRE(reached([&] { return replay_info(s).at_eof == 1; }));
  numbers = drain(p);
  CHECK(static_cast<int64_t>(numbers.size()) < count);
  REQUIRE(!numbers.empty());
  CHECK(numbers.front() > 0);
  CHECK(numbers.back() == count - 1);  // the last frame is never the one dropped
  REQUIRE(depz_pipeline_metrics(p, &m) == DEPZ_OK);
  CHECK(m.output_drops > 0);
  depz_pipeline_stop(p);
  depz_pipeline_release(p);
  depz_source_release(s);

  // A zero-filled config (a caller that sets no policy by hand) is DEPZ_DROP_OLDEST, as before.
  CHECK(DEPZ_DROP_OLDEST == 0);
  CHECK(DEPZ_DROP_BLOCK == 1);
  cfg.output_drop_policy = 3;  // no policy
  s = replay(c.ctx, recording("tiny_stereo.mkv"));
  CHECK(depz_pipeline_create(s, nullptr, 0, &cfg, &p) == DEPZ_E_INVALID_ARGUMENT);
  depz_source_release(s);
}

TEST_CASE("replay control of an every-frame replay: pause, step, seek, the end, loop") {
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"));
  REQUIRE(depz_source_open(s) == DEPZ_OK);
  CHECK(grab_index(s) == 0);
  CHECK(replay_info(s).current_frame == 0);
  REQUIRE(depz_source_replay_pause(s) == DEPZ_OK);
  CHECK(replay_info(s).is_paused == 1);
  CHECK(grab_index(s) == -1);  // paused: nothing
  REQUIRE(depz_source_replay_step(s, 1) == DEPZ_OK);
  CHECK(grab_index(s) == 1);  // a step lets exactly one through
  CHECK(grab_index(s) == -1);
  REQUIRE(depz_source_replay_step(s, -1) == DEPZ_OK);
  CHECK(grab_index(s) == 0);
  REQUIRE(depz_source_replay_step(s, -1) == DEPZ_OK);  // at the first frame: nothing
  CHECK(grab_index(s) == -1);
  CHECK(depz_source_replay_step(s, 2) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_source_replay_seek_frame(s, 6) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_source_replay_seek_frame(s, -1) == DEPZ_E_INVALID_ARGUMENT);
  REQUIRE(depz_source_replay_seek_frame(s, 4) == DEPZ_OK);
  CHECK(grab_index(s) == 4);
  REQUIRE(depz_source_replay_resume(s) == DEPZ_OK);
  CHECK(grab_index(s) == 5);
  CHECK(grab_index(s) < 0);  // the end: it pauses itself
  depz_replay_info_t r = replay_info(s);
  CHECK(r.at_eof == 1);
  CHECK(r.is_paused == 1);
  REQUIRE(depz_source_replay_resume(s) == DEPZ_OK);  // resume at the end: nothing more
  CHECK(grab_index(s) < 0);
  REQUIRE(depz_source_replay_seek_us(s, 0) == DEPZ_OK);  // a seek clears the end
  CHECK(replay_info(s).at_eof == 0);
  CHECK(grab_index(s) == 0);
  CHECK(grab_index(s) == -1);  // still paused (the end paused it): the seek showed one frame
  REQUIRE(depz_source_replay_set_loop(s, 1) == DEPZ_OK);
  CHECK(replay_info(s).loop == 1);
  REQUIRE(depz_source_replay_resume(s) == DEPZ_OK);
  std::vector<int64_t> seen;
  for (int i = 0; i < 8; i++) seen.push_back(grab_index(s));
  CHECK(seen == std::vector<int64_t>{1, 2, 3, 4, 5, 0, 1, 2});  // the wrap
  REQUIRE(depz_source_replay_pause(s) == DEPZ_OK);
  CHECK(grab_index(s) == -1);
  depz_source_release(s);
}

TEST_CASE("replay control of a realtime replay: pause empties the slot, the end keeps its last frame") {
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_mono.mkv"), DEPZ_REPLAY_REALTIME, DEPZ_SWITCH_OFF);
  REQUIRE(depz_source_open(s) == DEPZ_OK);
  REQUIRE(depz_source_replay_pause(s) == DEPZ_OK);
  CHECK(grab_index(s) == -1);
  REQUIRE(depz_source_replay_seek_frame(s, 1) == DEPZ_OK);
  CHECK(grab_index(s, 2000) == 1);
  CHECK(grab_index(s) == -1);
  REQUIRE(depz_source_replay_resume(s) == DEPZ_OK);
  int64_t last = -1;
  for (int i = 0; i < 20 && last != 2; i++) last = grab_index(s, 500);
  CHECK(last == 2);
  for (int i = 0; i < 50 && replay_info(s).at_eof == 0; i++) grab_index(s, 50);
  const depz_replay_info_t r = replay_info(s);
  CHECK(r.at_eof == 1);
  CHECK(r.is_paused == 1);
  depz_source_release(s);
}

TEST_CASE("a replay opened again: the same frame index, rate and seek; no index entry twice") {
  // The reference's test_reopening_a_source_does_not_duplicate_its_frame_index (it reads the
  // private _frame_pts): close and open build the index again from the file, not onto the last.
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"));
  auto frames = [&] {  // (source frame index, pts) of every frame, from the start to the end
    std::vector<std::pair<int64_t, int64_t>> out;
    REQUIRE(depz_source_replay_seek_frame(s, 0) == DEPZ_OK);
    REQUIRE(depz_source_replay_resume(s) == DEPZ_OK);  // (the end paused it: play from the first frame)
    for (;;) {
      depz_frame *f = nullptr;
      const depz_status st = depz_source_grab(s, 2000, &f);
      if (st != DEPZ_OK) break;
      depz_frame_info_t fi{};
      fi.struct_size = sizeof fi;
      REQUIRE(depz_frame_info(f, &fi) == DEPZ_OK);
      out.emplace_back(fi.source_frame_index, fi.pts_us);
      depz_frame_release(f);
    }
    return out;
  };
  REQUIRE(depz_source_open(s) == DEPZ_OK);
  const depz_replay_info_t first = replay_info(s);
  const auto first_frames = frames();
  REQUIRE(first.frame_count > 2);
  REQUIRE(static_cast<int64_t>(first_frames.size()) == first.frame_count);
  REQUIRE(depz_source_close(s) == DEPZ_OK);
  REQUIRE(depz_source_open(s) == DEPZ_OK);
  const depz_replay_info_t second = replay_info(s);
  CHECK(second.frame_count == first.frame_count);  // not twice the frames
  CHECK(second.fps_measured == doctest::Approx(first.fps_measured));
  CHECK(second.duration_us == first.duration_us);
  CHECK(frames() == first_frames);  // every frame once, in order, at the same times
  // the last frame is reachable by its time and is the real last frame
  const auto [last_index, last_pts] = first_frames.back();
  REQUIRE(depz_source_replay_seek_us(s, last_pts) == DEPZ_OK);
  depz_frame *f = nullptr;
  REQUIRE(depz_source_grab(s, 2000, &f) == DEPZ_OK);
  depz_frame_info_t fi{};
  fi.struct_size = sizeof fi;
  REQUIRE(depz_frame_info(f, &fi) == DEPZ_OK);
  CHECK(fi.pts_us == last_pts);
  CHECK(fi.source_frame_index == last_index);
  CHECK(last_index == first.frame_count - 1);
  depz_frame_release(f);
  depz_source_release(s);
}

TEST_CASE("a pipeline's replay: seek and step on the worker, at_eof, stages told on a seek") {
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"));
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.output_drop_policy = DEPZ_DROP_BLOCK;
  cfg.streams = DEPZ_STREAM_RAW;
  static int resets = 0;
  resets = 0;
  depz_stage_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.name = "counts_resets";
  vt.streams = DEPZ_STREAM_DISPARITY;  // off: it never runs, but hears of a seek
  vt.process = [](void *, depz_frame *) { return static_cast<depz_status>(DEPZ_OK); };
  vt.reset = [](void *) { resets++; };
  depz_stage *stage = nullptr;
  REQUIRE(depz_stage_create(&vt, &stage) == DEPZ_OK);
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, &stage, 1, &cfg, &p) == DEPZ_OK);
  depz_stage_release(stage);
  CHECK(depz_replay_seek_us(p, 0) == DEPZ_E_INVALID_STATE);  // not running
  CHECK(depz_replay_seek_frame(p, 0) == DEPZ_E_INVALID_ARGUMENT);  // no index before open (the reference's ValueError)
  REQUIRE(depz_source_replay_pause(s) == DEPZ_E_INVALID_STATE);  // not open yet
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  REQUIRE(depz_replay_pause(p) == DEPZ_OK);
  auto get = [&](int32_t timeout_ms) -> std::pair<int64_t, int64_t> {  // (source index, frame number)
    depz_frame *f = nullptr;
    const depz_status st = depz_pipeline_get(p, timeout_ms, &f);
    if (st != DEPZ_OK) return {st == DEPZ_E_END_OF_STREAM ? -2 : -1, 0};
    depz_frame_info_t fi{};
    fi.struct_size = sizeof fi;
    REQUIRE(depz_frame_info(f, &fi) == DEPZ_OK);
    depz_frame_release(f);
    return {fi.source_frame_index, fi.frame_number};
  };
  while (get(300).first >= 0) {
  }  // what came before the pause
  CHECK(depz_replay_seek_frame(p, 6) == DEPZ_E_INVALID_ARGUMENT);
  REQUIRE(depz_replay_seek_frame(p, 3) == DEPZ_OK);
  auto g = get(2000);
  CHECK(g.first == 3);
  CHECK(g.second == 0);  // numbered from 0 again after a seek (the reference's _frame_number = 0)
  REQUIRE(depz_replay_step(p, 1) == DEPZ_OK);
  g = get(2000);
  CHECK(g.first == 4);
  CHECK(g.second == 1);  // a step keeps the numbering
  CHECK(resets == 1);    // the seek told the stage, the step did not
  depz_replay_status_t st{};
  st.struct_size = sizeof st;
  REQUIRE(depz_replay_status(p, &st) == DEPZ_OK);
  CHECK(st.is_paused == 1);
  CHECK(st.at_eof == 0);
  REQUIRE(depz_replay_resume(p) == DEPZ_OK);
  while (get(2000).first >= 0) {
  }
  REQUIRE(depz_replay_status(p, &st) == DEPZ_OK);
  CHECK(st.at_eof == 1);
  REQUIRE(depz_replay_seek_us(p, -5) == DEPZ_OK);  // below 0 is 0
  REQUIRE(depz_replay_status(p, &st) == DEPZ_OK);
  CHECK(st.at_eof == 0);
  CHECK(get(2000).first == 0);
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  CHECK(depz_replay_step(p, 1) == DEPZ_E_INVALID_STATE);
  depz_pipeline_release(p);
  depz_source_release(s);
}

namespace {

// A stage held at a gate (in process or in reset) until the test opens it: the worker is
// busy and takes no command meanwhile.
struct Gate {
  static inline std::mutex mu;
  static inline std::condition_variable cv;
  static inline bool open = true;
  static inline bool in_process = true;  // false: reset is held (a seek's own run)
  static inline int waiting = 0;
  static void hold() {
    std::unique_lock<std::mutex> lock(mu);
    waiting++;
    cv.notify_all();
    cv.wait(lock, [] { return open; });
    waiting--;
  }
  static void close(bool process) {
    std::lock_guard<std::mutex> lock(mu);
    open = false;
    in_process = process;
  }
  static void release() {
    {
      std::lock_guard<std::mutex> lock(mu);
      open = true;
    }
    cv.notify_all();
  }
  static bool held_within(int ms) {
    std::unique_lock<std::mutex> lock(mu);
    return cv.wait_for(lock, std::chrono::milliseconds(ms), [] { return waiting > 0; });
  }
};

struct GatedRun {
  depz_source *s = nullptr;
  depz_pipeline *p = nullptr;
  explicit GatedRun(depz_context *ctx) {
    s = replay(ctx, recording("tiny_stereo.mkv"));
    depz_pipeline_config_t cfg;
    depz_pipeline_config_init(&cfg);
    cfg.output_drop_policy = DEPZ_DROP_BLOCK;
    cfg.streams = DEPZ_STREAM_DEPTH;
    depz_stage_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.name = "gated";
    vt.streams = DEPZ_STREAM_DEPTH;
    vt.process = [](void *, depz_frame *) {
      if (Gate::in_process) Gate::hold();
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.reset = [](void *) {
      if (!Gate::in_process) Gate::hold();
    };
    depz_stage *stage = nullptr;
    REQUIRE(depz_stage_create(&vt, &stage) == DEPZ_OK);
    REQUIRE(depz_pipeline_create(s, &stage, 1, &cfg, &p) == DEPZ_OK);
    depz_stage_release(stage);
  }
  // The source frame indexes handed out until none comes within wait_ms.
  std::vector<int64_t> drain(int32_t wait_ms) {
    std::vector<int64_t> got;
    while (true) {
      depz_frame *f = nullptr;
      if (depz_pipeline_get(p, wait_ms, &f) != DEPZ_OK) return got;
      depz_frame_info_t fi{};
      fi.struct_size = sizeof fi;
      REQUIRE(depz_frame_info(f, &fi) == DEPZ_OK);
      depz_frame_release(f);
      got.push_back(fi.source_frame_index);
    }
  }
  ~GatedRun() {
    Gate::release();
    depz_pipeline_stop(p);
    depz_pipeline_release(p);
    depz_source_release(s);
  }
};

double seconds_since(std::chrono::steady_clock::time_point t0) {
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

}  // namespace

// Pipeline._submit: a command the worker does not take within its timeout (a seek: the
// reference's _CMD_TIMEOUT_SLOW_S, 10 s) is withdrawn - DEPZ_E_TIMEOUT, never applied
// later; one it took keeps its outcome, "still executing" only after another timeout; a
// worker that ends first: invalid_state, withdrawn. The reference's messages and details.
TEST_CASE("a pipeline's commands: not taken in time withdrawn, still executing, the worker gone") {
  Context c;
  SUBCASE("not taken within 10 s: timeout, withdrawn, never applied") {
    GatedRun run(c.ctx);
    Gate::close(true);
    REQUIRE(depz_pipeline_start(run.p, nullptr, nullptr) == DEPZ_OK);
    REQUIRE(Gate::held_within(5000));  // the worker is in the stage's process
    const auto t0 = std::chrono::steady_clock::now();
    CHECK(depz_replay_seek_frame(run.p, 0) == DEPZ_E_TIMEOUT);
    const double waited = seconds_since(t0);
    CHECK(waited >= 9.9);
    CHECK(waited < 12.0);
    depz_error_t e{};
    e.struct_size = sizeof e;
    REQUIRE(depz_last_error(&e) == DEPZ_OK);
    CHECK(std::string(e.message) == "pipeline worker did not pick up SeekCommand within 10.0s; the command was withdrawn");
    CHECK(nlohmann::json::parse(details()) == nlohmann::json::parse(R"({"command": "SeekCommand", "timeout_s": 10.0})"));
    Gate::release();
    const std::vector<int64_t> got = run.drain(1500);
    CHECK(got == std::vector<int64_t>{0, 1, 2, 3, 4, 5});  // the seek to 0 never came
  }
  SUBCASE("taken, then longer than another 10 s: still executing, and its outcome stays") {
    GatedRun run(c.ctx);
    REQUIRE(depz_pipeline_start(run.p, nullptr, nullptr) == DEPZ_OK);
    REQUIRE(depz_replay_pause(run.p) == DEPZ_OK);
    run.drain(300);
    Gate::close(false);  // the seek's own run (the stages' reset) is held
    const auto t0 = std::chrono::steady_clock::now();
    CHECK(depz_replay_seek_frame(run.p, 2) == DEPZ_E_TIMEOUT);
    const double waited = seconds_since(t0);
    CHECK(waited >= 19.9);  // the timeout, then (taken: not withdrawn) another for its outcome
    CHECK(waited < 22.0);
    depz_error_t e{};
    e.struct_size = sizeof e;
    REQUIRE(depz_last_error(&e) == DEPZ_OK);
    CHECK(std::string(e.message) == "SeekCommand is still executing after 10.0s");
    CHECK(nlohmann::json::parse(details()) == nlohmann::json::parse(R"({"command": "SeekCommand", "timeout_s": 10.0})"));
    Gate::release();
    const std::vector<int64_t> got = run.drain(1500);
    REQUIRE(!got.empty());
    CHECK(got.front() == 2);  // not withdrawn: the seek was applied
  }
  SUBCASE("the worker ends before it takes the command: invalid_state, withdrawn") {
    GatedRun run(c.ctx);
    Gate::close(true);
    REQUIRE(depz_pipeline_start(run.p, nullptr, nullptr) == DEPZ_OK);
    REQUIRE(Gate::held_within(5000));
    depz_status seek = DEPZ_OK;
    std::string message, seek_details;
    std::thread seeker([&] {
      seek = depz_replay_seek_frame(run.p, 0);
      depz_error_t e{};
      e.struct_size = sizeof e;
      depz_last_error(&e);
      message = e.message;
      seek_details = details();
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(300));  // queued
    std::thread stopper([&] { depz_pipeline_stop(run.p); });       // the worker told to stop
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    Gate::release();  // the frame in hand ends; the worker stops without taking the seek
    stopper.join();
    seeker.join();
    CHECK(seek == DEPZ_E_INVALID_STATE);
    CHECK(message == "pipeline worker stopped before the command was applied; the command was withdrawn");
    CHECK(nlohmann::json::parse(seek_details) == nlohmann::json::parse(R"({"command": "SeekCommand"})"));
    CHECK(depz_replay_step(run.p, 1) == DEPZ_E_INVALID_STATE);  // stopped: the reference's message
    depz_error_t e{};
    e.struct_size = sizeof e;
    REQUIRE(depz_last_error(&e) == DEPZ_OK);
    CHECK(std::string(e.message) == "pipeline is not running");
  }
}

namespace {

// A program's source whose grab can be wedged (it ignores its timeout until released).
struct WedgedSource {
  static inline std::mutex mu;
  static inline std::condition_variable cv;
  static inline bool wedge = false, in_grab = false;
  static inline unsigned char pixels[4][16][3]{};
  static inline int64_t n = 0;
  static depz_source *make(depz_context *ctx) {
    depz_source_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.open = [](void *, depz_source_info_t *info) {
      info->width = 16;
      info->height = 4;
      info->is_stereo = 1;
      std::strcpy(info->name, "wedged");
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.grab = [](void *, int32_t, depz_image_t *img, int64_t *pts) {
      {
        std::unique_lock<std::mutex> lock(mu);
        in_grab = true;
        cv.notify_all();
        cv.wait(lock, [] { return !wedge; });
        in_grab = false;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
      img->data = pixels;
      img->width = 16;
      img->height = 4;
      img->stride_bytes = 16 * 3;
      img->format = DEPZ_PIX_BGR8;
      *pts = n++ * 1000;
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.close = [](void *) { return static_cast<depz_status>(DEPZ_OK); };
    depz_source *s = nullptr;
    REQUIRE(depz_source_create_custom(ctx, &vt, &s) == DEPZ_OK);
    return s;
  }
  static void set(bool w) {
    {
      std::lock_guard<std::mutex> lock(mu);
      wedge = w;
    }
    cv.notify_all();
  }
  static bool wedged_within(int ms) {
    std::unique_lock<std::mutex> lock(mu);
    return cv.wait_for(lock, std::chrono::milliseconds(ms), [] { return wedge && in_grab; });
  }
};

std::string text_control(depz_pipeline *p, const char *name) {
  depz_control_t c{};
  c.struct_size = sizeof c;
  REQUIRE(depz_control_get(p, DEPZ_SCOPE_PIPELINE, nullptr, name, &c) == DEPZ_OK);
  return c.value_text;
}

}  // namespace

// Python's setters go through _submit (test_a_setter_on_a_wedged_worker_fails_and_is_not_
// applied_later): a worker wedged in its source's grab cannot take them - a pipeline
// control (_SetPipelineControlCommand) and a stream's switch (_SetStreamEnabledCommand)
// fail after the fast timeout (2 s), withdrawn, never applied later; a bad value is
// refused at once (checked before it is queued); a fresh command goes through once the
// worker is back.
TEST_CASE("a pipeline's setters on a wedged worker: timeout after 2 s, not applied later") {
  Context c;
  depz_source *s = WedgedSource::make(c.ctx);
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, nullptr, 0, nullptr, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  depz_frame *f = nullptr;
  REQUIRE(depz_pipeline_get(p, 3000, &f) == DEPZ_OK);
  depz_frame_release(f);
  const std::string before = text_control(p, "output_drop_policy");
  REQUIRE(before == "drop_oldest");
  WedgedSource::set(true);
  REQUIRE(WedgedSource::wedged_within(3000));
  auto t0 = std::chrono::steady_clock::now();
  CHECK(depz_control_set_text(p, DEPZ_SCOPE_PIPELINE, nullptr, "output_drop_policy", "block") == DEPZ_E_TIMEOUT);
  double waited = seconds_since(t0);
  CHECK(waited >= 1.9);
  CHECK(waited < 4.0);
  depz_error_t e{};
  e.struct_size = sizeof e;
  REQUIRE(depz_last_error(&e) == DEPZ_OK);
  CHECK(std::string(e.message) ==
        "pipeline worker did not pick up SetPipelineControlCommand within 2.0s; the command was withdrawn");
  CHECK(nlohmann::json::parse(details()) ==
        nlohmann::json::parse(R"({"command": "SetPipelineControlCommand", "timeout_s": 2.0})"));
  t0 = std::chrono::steady_clock::now();
  CHECK(depz_control_set_text(p, DEPZ_SCOPE_PIPELINE, nullptr, "output_drop_policy", "sideways") ==
        DEPZ_E_INVALID_ARGUMENT);  // checked here, before it would be queued
  CHECK(seconds_since(t0) < 1.0);
  CHECK(depz_pipeline_set_streams(p, DEPZ_STREAM_RAW | DEPZ_STREAM_RECTIFIED, 0) == DEPZ_E_TIMEOUT);
  REQUIRE(depz_last_error(&e) == DEPZ_OK);
  CHECK(std::string(e.message) ==
        "pipeline worker did not pick up SetStreamEnabledCommand within 2.0s; the command was withdrawn");
  depz_pipeline_info_t info{};
  info.struct_size = sizeof info;
  WedgedSource::set(false);
  std::this_thread::sleep_for(std::chrono::milliseconds(200));  // the worker is back
  CHECK(text_control(p, "output_drop_policy") == before);       // the failed one never landed
  REQUIRE(depz_pipeline_info(p, &info) == DEPZ_OK);
  CHECK((info.streams & DEPZ_STREAM_RAW) == 0);
  CHECK(depz_control_set_number(p, DEPZ_SCOPE_PIPELINE, nullptr, "photo_mode", 0.0) == DEPZ_OK);  // a fresh one
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  // stopped: applied on the caller's thread
  CHECK(depz_control_set_text(p, DEPZ_SCOPE_PIPELINE, nullptr, "output_drop_policy", "block") == DEPZ_OK);
  CHECK(text_control(p, "output_drop_policy") == "block");
  depz_pipeline_release(p);
  depz_source_release(s);
}

// Python: Pipeline.stop gives up on a wedged worker after _WORKER_STOP_GRACE_S (5 s) and
// leaves it detached; start() refuses a second worker next to it ("still shutting down");
// once it ends, a stopped pipeline cannot be started again. The detached worker holds the
// pipeline: released by its program meanwhile, nothing is freed under it.
TEST_CASE("stop gives up on a wedged worker after 5 s; start refuses while it is still alive") {
  Context c;
  depz_source *s = WedgedSource::make(c.ctx);
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, nullptr, 0, nullptr, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  depz_frame *f = nullptr;
  REQUIRE(depz_pipeline_get(p, 3000, &f) == DEPZ_OK);
  depz_frame_release(f);
  WedgedSource::set(true);
  REQUIRE(WedgedSource::wedged_within(3000));
  const auto t0 = std::chrono::steady_clock::now();
  CHECK(depz_pipeline_stop(p) == DEPZ_OK);  // gives up, does not hang
  const double waited = seconds_since(t0);
  CHECK(waited >= 4.9);
  CHECK(waited < 7.0);
  depz_pipeline_info_t info{};
  info.struct_size = sizeof info;
  REQUIRE(depz_pipeline_info(p, &info) == DEPZ_OK);
  CHECK(info.is_running == 1);  // the worker is still alive (Python: is_running, is_alive)
  CHECK(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_E_INVALID_STATE);
  depz_error_t e{};
  e.struct_size = sizeof e;
  REQUIRE(depz_last_error(&e) == DEPZ_OK);
  CHECK(std::string(e.message) ==
        "the previous worker thread is still shutting down (stop() timed out on it); a second worker cannot be "
        "started next to it");
  SUBCASE("it ends: not running, and a stopped pipeline cannot be started again") {
    WedgedSource::set(false);
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < until) {
      REQUIRE(depz_pipeline_info(p, &info) == DEPZ_OK);
      if (info.is_running == 0) break;
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    CHECK(info.is_running == 0);
    CHECK(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_E_INVALID_STATE);
    REQUIRE(depz_last_error(&e) == DEPZ_OK);
    CHECK(std::string(e.message) == "a stopped pipeline cannot be started again");
    CHECK(nlohmann::json::parse(details()) == nlohmann::json::parse(R"({"resources_held": false})"));
    depz_pipeline_release(p);
  }
  SUBCASE("released by its program while wedged: the worker ends later on its own reference") {
    depz_pipeline_release(p);  // the program's last reference
    WedgedSource::set(false);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));  // it ends, closes, releases
  }
  depz_source_release(s);
}

TEST_CASE("a pipeline without stages hands out rectified eyes by default") {
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"));
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, nullptr, 0, nullptr, &p) == DEPZ_OK);
  depz_source_release(s);
  s = nullptr;
  depz_pipeline_info_t pi{};
  pi.struct_size = sizeof pi;
  REQUIRE(depz_pipeline_info(p, &pi) == DEPZ_OK);
  CHECK(pi.streams == DEPZ_STREAM_RECTIFIED);  // the default without stages (R10-5)
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  depz_frame *f = nullptr;
  REQUIRE(depz_pipeline_get(p, 5000, &f) == DEPZ_OK);
  depz_image_t left{}, right{};
  left.struct_size = right.struct_size = sizeof left;
  const depz_status want = DEPZ_TEST_WITH_PRIVATE ? DEPZ_OK : DEPZ_E_UNAVAILABLE;
  CHECK(depz_frame_image(f, DEPZ_IMAGE_RECTIFIED_LEFT, &left) == want);
  CHECK(depz_frame_image(f, DEPZ_IMAGE_RECTIFIED_RIGHT, &right) == want);
  // the reference's (vectors' pipeline_defaults): the rectified eyes' size, no engine run
  const json defaults = json::parse(std::ifstream(contracts() / "recording" / "vectors.json"))["pipeline_defaults"];
  CHECK(defaults["without_stages"]["streams"] == json::array({"rectified"}));
  if (DEPZ_TEST_WITH_PRIVATE) {
    CHECK(left.height == defaults["without_stages"]["rectified_left_hw"][0].get<int>());
    CHECK(left.width == defaults["without_stages"]["rectified_left_hw"][1].get<int>());
    CHECK(right.height == defaults["without_stages"]["rectified_right_hw"][0].get<int>());
    CHECK(right.width == defaults["without_stages"]["rectified_right_hw"][1].get<int>());
    CHECK(left.format == DEPZ_PIX_BGR8);
  }
  depz_frame_release(f);
  depz_pipeline_metrics_t m{};
  m.struct_size = sizeof m;
  REQUIRE(depz_pipeline_metrics(p, &m) == DEPZ_OK);
  CHECK(m.inference_in_flight == defaults["without_stages"]["inference_in_flight"].get<int64_t>());
  depz_pipeline_release(p);

  // with a stage: depth (a stage of a program that adds nothing)
  CHECK(defaults["with_stages"]["streams"] == json::array({"depth"}));
  depz_stage_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.name = "nothing";
  vt.process = [](void *, depz_frame *) { return static_cast<depz_status>(DEPZ_OK); };
  depz_stage *st = nullptr;
  REQUIRE(depz_stage_create(&vt, &st) == DEPZ_OK);
  s = replay(c.ctx, recording("tiny_stereo.mkv"));
  REQUIRE(depz_pipeline_create(s, &st, 1, nullptr, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_info(p, &pi) == DEPZ_OK);
  CHECK(pi.streams == DEPZ_STREAM_DEPTH);
  depz_pipeline_release(p);
  depz_stage_release(st);
  depz_source_release(s);
}

TEST_CASE("depz_board_info: this computer's board and recalibration profile") {
  depz_board_info_t b{};
  b.struct_size = sizeof b;
  REQUIRE(depz_board_info(&b) == DEPZ_OK);
  CHECK((b.recalibration_profile == DEPZ_PROFILE_NORMAL || b.recalibration_profile == DEPZ_PROFILE_LIGHT));
  CHECK(depz_board_info(nullptr) == DEPZ_E_INVALID_ARGUMENT);
}

TEST_CASE("a program's own source has no camera bytes to record") {
  Context c;
  depz_source_vtable_t vt{};
  vt.struct_size = sizeof vt;
  static unsigned char px[2 * 2 * 3] = {};
  vt.open = [](void *, depz_source_info_t *info) {
    info->width = 2;
    info->height = 2;
    info->is_live = 1;
    return static_cast<depz_status>(DEPZ_OK);
  };
  vt.grab = [](void *, int32_t, depz_image_t *img, int64_t *pts) {
    img->data = px;
    img->width = img->height = 2;
    img->stride_bytes = 6;
    img->format = DEPZ_PIX_BGR8;
    *pts = 0;
    return static_cast<depz_status>(DEPZ_OK);
  };
  depz_source *s = nullptr;
  REQUIRE(depz_source_create_custom(c.ctx, &vt, &s) == DEPZ_OK);
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, nullptr, 0, nullptr, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  CHECK(depz_recording_start(p, temp("own.mkv").string().c_str(), nullptr) == DEPZ_E_UNAVAILABLE);
  char buf[8];
  size_t needed = 0;
  CHECK(depz_source_recording_tracks_json(s, buf, sizeof buf, &needed) == DEPZ_E_INVALID_ARGUMENT);
  depz_pipeline_release(p);
  depz_source_release(s);
}

namespace {

// A program's source of a recording's JPEG frames (Python: a FrameSource): its pictures
// decoded by depz_decode_bgr, its bytes, anchors and calibration given through the
// vtable's payload, t0 and calibration. A frame is given only when allowed.
struct OwnJpegs {
  std::vector<std::string> payloads;
  int32_t w = 0, h = 0;
  char fourcc[8] = {'m', 'j', 'p', 'g'};  // the info's, given at open (lower case: upper-cased)
  std::mutex mu;
  int64_t allowed = 0, given = 0;
  depz_frame *pic = nullptr;  // the last picture: its pixels stay valid until the next grab
  std::atomic<int> payload_calls{0}, t0_calls{0};
  std::atomic<bool> payload_fails{false}, t0_unknown{false};
  std::atomic<int> closes{0};
  // The calibration the C callback gives: a new one made of held's at the next call after
  // give() (then none: unchanged), as a source gives one only when it changed; its status.
  // made: every one handed over, with the test's own reference to count the library's.
  depz_calibration *held = nullptr;
  bool fresh = false;
  std::vector<depz_calibration *> made;
  std::atomic<int> calibration_calls{0};
  std::atomic<depz_status> calibration_status{DEPZ_OK};
  static depz_status close(void *user) {
    static_cast<OwnJpegs *>(user)->closes++;
    return DEPZ_OK;
  }
  static depz_status calibration(void *user, depz_calibration **out) {
    auto *u = static_cast<OwnJpegs *>(user);
    u->calibration_calls++;
    const depz_status s = u->calibration_status.load();
    if (s != DEPZ_OK) return s;
    std::lock_guard<std::mutex> lock(u->mu);
    *out = nullptr;
    if (u->held && u->fresh) {
      auto *made_one = new depz_calibration();  // a new one made for this call (as depz_calibration_from_json)
      made_one->cal = u->held->cal;
      u->made.push_back(depz::detail::retain(made_one));
      *out = made_one;
      u->fresh = false;
    }
    return DEPZ_OK;
  }
  void give(depz_calibration *c) {
    std::lock_guard<std::mutex> lock(mu);
    held = c;
    fresh = c != nullptr;
  }
  // every one handed over released by the library (only the test's reference left)
  void check_released() {
    std::lock_guard<std::mutex> lock(mu);
    for (depz_calibration *one : made) {
      CHECK(one->refs.load() == 1);
      depz_calibration_release(one);
    }
    made.clear();
  }
  ~OwnJpegs() {
    depz_frame_release(pic);
    for (depz_calibration *one : made) depz_calibration_release(one);
  }

  const std::string &last() { return payloads[static_cast<size_t>((given - 1) % 3)]; }
  static depz_status open(void *user, depz_source_info_t *i) {
    auto *u = static_cast<OwnJpegs *>(user);
    std::snprintf(i->name, sizeof i->name, "%s", "own jpegs");
    std::snprintf(i->serial, sizeof i->serial, "%s", "OWN0001");
    i->width = u->w;
    i->height = u->h;
    i->fps = 30;
    i->is_stereo = 1;
    std::snprintf(i->clock_domain, sizeof i->clock_domain, "%s", "linux_monotonic");
    std::memcpy(i->fourcc, u->fourcc, sizeof i->fourcc);  // as given: the library checks it
    return DEPZ_OK;
  }
  // the vtable's payload: the bytes of the frame the last grab gave
  static depz_status payload(void *user, const void **data, size_t *size) {
    auto *u = static_cast<OwnJpegs *>(user);
    u->payload_calls++;
    if (u->payload_fails) {
      depz_error_set(DEPZ_E_IO_ERROR, "the bytes are gone", nullptr);
      return DEPZ_E_IO_ERROR;
    }
    const std::string &b = u->last();
    *data = b.data();
    *size = b.size();
    return DEPZ_OK;
  }
  // the vtable's t0: the anchors of pts_us = 0
  static depz_status t0(void *user, depz_source_anchors_t *out) {
    auto *u = static_cast<OwnJpegs *>(user);
    u->t0_calls++;
    if (u->t0_unknown) return DEPZ_OK;  // has_* left 0
    out->has_t0_monotonic = 1;
    out->t0_monotonic_ns = 5'000'000'000;
    out->has_t0_utc = 1;
    out->t0_utc_ns = 1'700'000'000'000'000'000;
    return DEPZ_OK;
  }
  static depz_status grab(void *user, int32_t, depz_image_t *img, int64_t *pts) {
    auto *u = static_cast<OwnJpegs *>(user);
    {
      std::lock_guard<std::mutex> lock(u->mu);
      if (u->given >= u->allowed) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        return DEPZ_E_TIMEOUT;
      }
      u->given++;
    }
    const std::string &b = u->last();
    depz_frame_release(u->pic);
    u->pic = nullptr;
    depz_decode_options_t o;
    depz_decode_options_init(&o);
    o.is_stereo = 1;
    if (depz_status s = depz_decode_bgr(b.data(), b.size(), "MJPG", 0, 0, &o, &u->pic)) return s;
    img->struct_size = sizeof *img;
    if (depz_status s = depz_frame_image(u->pic, DEPZ_IMAGE_RAW, img)) return s;
    *pts = (u->given - 1) * 33'000;
    return DEPZ_OK;
  }
  void allow(int64_t n) {
    std::lock_guard<std::mutex> lock(mu);
    allowed += n;
  }
};

}  // namespace

TEST_CASE("a program's own source with its calibration: the source's base, rectified, recalibration and correction on it") {
  Context c;
  OwnJpegs u;
  depz_calibration *given = nullptr;
  {
    depz_source *r = replay(c.ctx, recording("tiny_stereo.mkv"));  // MJPG, 128 x 36, its calibration
    REQUIRE(depz_source_open(r) == DEPZ_OK);
    depz_source_info_t ri{};
    ri.struct_size = sizeof ri;
    REQUIRE(depz_source_info(r, &ri) == DEPZ_OK);
    u.w = ri.width;
    u.h = ri.height;
    for (int k = 0; k < 3; k++) {
      depz_frame *f = nullptr;
      REQUIRE(depz_source_grab(r, 1000, &f) == DEPZ_OK);
      const void *d = nullptr;
      size_t n = 0;
      REQUIRE(depz_frame_payload(f, &d, &n) == DEPZ_OK);
      u.payloads.emplace_back(static_cast<const char *>(d), n);
      depz_frame_release(f);
    }
    if (DEPZ_TEST_WITH_PRIVATE) REQUIRE(depz_source_base_calibration(r, &given) == DEPZ_OK);
    depz_source_release(r);
  }
  depz_source_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.user = &u;
  vt.open = OwnJpegs::open;
  vt.grab = OwnJpegs::grab;
  vt.close = OwnJpegs::close;
  vt.calibration = OwnJpegs::calibration;
  depz_calibration *got = nullptr;

  // none (*out NULL): opened, no calibration
  depz_source *none = nullptr;
  REQUIRE(depz_source_create_custom(c.ctx, &vt, &none) == DEPZ_OK);
  REQUIRE(depz_source_open(none) == DEPZ_OK);
  CHECK(depz_source_base_calibration(none, &got) == DEPZ_E_UNAVAILABLE);
  REQUIRE(depz_source_close(none) == DEPZ_OK);
  // NOT_FOUND: none too
  u.calibration_status = DEPZ_E_NOT_FOUND;
  REQUIRE(depz_source_open(none) == DEPZ_OK);
  CHECK(depz_source_base_calibration(none, &got) == DEPZ_E_UNAVAILABLE);
  REQUIRE(depz_source_close(none) == DEPZ_OK);
  // another failure: the open fails with it, the source closed again
  u.closes = 0;
  u.calibration_status = DEPZ_E_IO_ERROR;
  CHECK(depz_source_open(none) == DEPZ_E_IO_ERROR);
  CHECK(u.closes == 1);
  // a status that is no depz_status: invalid_argument (c_api.md section 12)
  u.calibration_status = static_cast<depz_status>(9999);
  CHECK(depz_source_open(none) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(u.closes == 2);
  u.calibration_status = DEPZ_OK;
  depz_source_release(none);
  if (given == nullptr) return;  // (the calibration is read by the closed part)

  // the calibration given is the library's: released by it (check_released)
  u.give(given);
  depz_source *s = nullptr;
  REQUIRE(depz_source_create_custom(c.ctx, &vt, &s) == DEPZ_OK);
  depz_pipeline_config_t pc;
  depz_pipeline_config_init(&pc);
  pc.streams = DEPZ_STREAM_RECTIFIED;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, nullptr, 0, &pc, &p) == DEPZ_OK);
  const std::string want = cal_json(given);
  // asked when the pipeline is made (the reference's Pipeline reads active_calibration at
  // its making): before start the source's base, the pipeline's calibration and
  // recalibration (stereo: available) have it
  CHECK(u.made.size() == 1);
  REQUIRE(depz_source_base_calibration(s, &got) == DEPZ_OK);
  CHECK(cal_json(got) == want);
  depz_calibration_release(got);
  {
    depz_recal_status_t before{};
    before.struct_size = sizeof before;
    REQUIRE(depz_recal_status(p, &before) == DEPZ_OK);
    CHECK(before.available == 1);
  }
  // a failure of the callback at the making fails depz_pipeline_create with it
  {
    depz_source *bad = nullptr;
    REQUIRE(depz_source_create_custom(c.ctx, &vt, &bad) == DEPZ_OK);
    u.calibration_status = DEPZ_E_IO_ERROR;
    depz_pipeline *q = nullptr;
    CHECK(depz_pipeline_create(bad, nullptr, 0, &pc, &q) == DEPZ_E_IO_ERROR);
    CHECK(q == nullptr);
    u.calibration_status = DEPZ_OK;
    depz_source_release(bad);
  }
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  CHECK(u.made.size() == 1);  // the open asks again: unchanged, none made
  u.check_released();  // taken and released by the library: none left over
  REQUIRE(depz_source_base_calibration(s, &got) == DEPZ_OK);
  CHECK(cal_json(got) == want);
  depz_calibration_release(got);
  // the pipeline's copy (Calibration._from_dict(_to_dict()), as the reference's): the
  // given one through its JSON
  depz_calibration *copy = nullptr;
  REQUIRE(depz_calibration_from_json(want.c_str(), &copy) == DEPZ_OK);
  CHECK(pipeline_cal_json(p) == cal_json(copy));  // the source's base, no override
  depz_calibration_release(copy);
  depz_recal_status_t rs{};
  rs.struct_size = sizeof rs;
  REQUIRE(depz_recal_status(p, &rs) == DEPZ_OK);
  CHECK(rs.available == 1);  // a stereo calibration
  u.allow(1);
  depz_frame *f = nullptr;
  REQUIRE(depz_pipeline_get(p, 20000, &f) == DEPZ_OK);
  depz_image_t rect{};
  rect.struct_size = sizeof rect;
  CHECK(depz_frame_image(f, DEPZ_IMAGE_RECTIFIED_LEFT, &rect) == DEPZ_OK);
  CHECK(rect.width > 0);
  depz_frame_release(f);
  // another calibration given at a frame: in force from that frame (the reference's
  // _sync_calibration_to_source, per frame), its rectification with it; the base stays
  // the first
  json changed = json::parse(want);
  changed["rectify_alpha"] = 0.5;
  depz_calibration *next = nullptr;
  REQUIRE(depz_calibration_from_json(changed.dump().c_str(), &next) == DEPZ_OK);
  u.give(next);
  u.allow(1);
  REQUIRE(depz_pipeline_get(p, 20000, &f) == DEPZ_OK);
  CHECK(depz_frame_image(f, DEPZ_IMAGE_RECTIFIED_LEFT, &rect) == DEPZ_OK);
  depz_frame_release(f);
  CHECK(json::parse(pipeline_cal_json(p))["rectify_alpha"] == 0.5);
  REQUIRE(depz_source_active_calibration(s, &got) == DEPZ_OK);
  CHECK(cal_json(got) == cal_json(next));
  depz_calibration_release(got);
  REQUIRE(depz_source_base_calibration(s, &got) == DEPZ_OK);
  CHECK(cal_json(got) == want);
  depz_calibration_release(got);
  // none at the next frames: unchanged
  const int calls = u.calibration_calls.load();
  u.allow(2);
  for (int k = 0; k < 2; k++) {
    REQUIRE(depz_pipeline_get(p, 20000, &f) == DEPZ_OK);
    depz_frame_release(f);
  }
  CHECK(u.calibration_calls.load() >= calls + 2);  // asked after every grab that gave a frame
  CHECK(json::parse(pipeline_cal_json(p))["rectify_alpha"] == 0.5);
  CHECK(u.made.size() == 1);
  u.check_released();  // an open and N grabs: every one given released
  const std::string before = pipeline_cal_json(p);
  CHECK(depz_pipeline_apply_correction(p, 0.001, 0.0, 0.0, 0.0) == DEPZ_OK);  // on the source's base
  CHECK(pipeline_cal_json(p) != before);
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_pipeline_release(p);
  depz_source_release(s);
  u.give(nullptr);

  // a grab whose callback fails: that frame fails with its status, the next ones go on
  depz_source *g = nullptr;
  REQUIRE(depz_source_create_custom(c.ctx, &vt, &g) == DEPZ_OK);
  REQUIRE(depz_source_open(g) == DEPZ_OK);  // none: no calibration yet
  CHECK(depz_source_base_calibration(g, &got) == DEPZ_E_UNAVAILABLE);
  CHECK(depz_source_active_calibration(g, &got) == DEPZ_E_UNAVAILABLE);
  u.allow(4);
  u.calibration_status = DEPZ_E_IO_ERROR;
  CHECK(depz_source_grab(g, 1000, &f) == DEPZ_E_IO_ERROR);
  u.calibration_status = DEPZ_OK;
  REQUIRE(depz_source_grab(g, 1000, &f) == DEPZ_OK);
  depz_frame_release(f);
  // the first calibration at a grab: the base and the one in force from then on
  u.give(given);
  REQUIRE(depz_source_grab(g, 1000, &f) == DEPZ_OK);
  depz_frame_release(f);
  REQUIRE(depz_source_base_calibration(g, &got) == DEPZ_OK);
  CHECK(cal_json(got) == want);
  depz_calibration_release(got);
  REQUIRE(depz_source_active_calibration(g, &got) == DEPZ_OK);
  CHECK(cal_json(got) == want);
  depz_calibration_release(got);

  // a mono calibration makes the source mono (FrameSource.is_mono), whatever its info says
  depz_calibration *mono = nullptr;
  {
    depz_source *r = replay(c.ctx, recording("tiny_mono.mkv"));
    REQUIRE(depz_source_open(r) == DEPZ_OK);
    REQUIRE(depz_source_base_calibration(r, &mono) == DEPZ_OK);
    depz_source_release(r);
  }
  // the eye layout is the open's: a mono one at a grab of a stereo source fails that
  // frame, invalid_data, nothing adopted (the reference takes is_mono at the pipeline's making)
  u.give(mono);
  CHECK(depz_source_grab(g, 1000, &f) == DEPZ_E_INVALID_DATA);
  CHECK(json::parse(details()) == json::parse(R"({"calibration": "is_stereo"})"));
  REQUIRE(depz_source_active_calibration(g, &got) == DEPZ_OK);
  CHECK(cal_json(got) == want);
  depz_calibration_release(got);
  depz_source_release(g);
  u.check_released();
  u.give(mono);
  depz_source *m = nullptr;
  REQUIRE(depz_source_create_custom(c.ctx, &vt, &m) == DEPZ_OK);
  REQUIRE(depz_source_open(m) == DEPZ_OK);
  depz_source_info_t mi{};
  mi.struct_size = sizeof mi;
  REQUIRE(depz_source_info(m, &mi) == DEPZ_OK);
  CHECK(mi.is_stereo == 0);
  // and a stereo one at a grab of the mono source the same
  u.give(given);
  u.allow(1);
  CHECK(depz_source_grab(m, 1000, &f) == DEPZ_E_INVALID_DATA);
  // a reopen that gives none keeps the last one
  REQUIRE(depz_source_close(m) == DEPZ_OK);
  u.give(nullptr);
  REQUIRE(depz_source_open(m) == DEPZ_OK);
  REQUIRE(depz_source_base_calibration(m, &got) == DEPZ_OK);
  CHECK(cal_json(got) == cal_json(mono));
  depz_calibration_release(got);
  depz_source_release(m);
  u.check_released();
  depz_calibration_release(next);
  depz_calibration_release(mono);
  depz_calibration_release(given);
}

TEST_CASE("a program's own source is recorded: its bytes as they are, its anchors, the camera record of its identity") {
  Context c;
  OwnJpegs u;
  {
    depz_source *r = replay(c.ctx, recording("tiny_stereo.mkv"));  // MJPG, 128 x 36
    REQUIRE(depz_source_open(r) == DEPZ_OK);
    depz_source_info_t ri{};
    ri.struct_size = sizeof ri;
    REQUIRE(depz_source_info(r, &ri) == DEPZ_OK);
    u.w = ri.width;
    u.h = ri.height;
    for (int k = 0; k < 3; k++) {
      depz_frame *f = nullptr;
      REQUIRE(depz_source_grab(r, 1000, &f) == DEPZ_OK);
      const void *d = nullptr;
      size_t n = 0;
      REQUIRE(depz_frame_payload(f, &d, &n) == DEPZ_OK);
      u.payloads.emplace_back(static_cast<const char *>(d), n);
      depz_frame_release(f);
    }
    depz_source_release(r);
  }
  depz_source_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.user = &u;
  vt.open = OwnJpegs::open;
  vt.grab = OwnJpegs::grab;
  vt.close = OwnJpegs::close;
  vt.payload = OwnJpegs::payload;
  vt.t0 = OwnJpegs::t0;
  depz_source *s = nullptr;
  REQUIRE(depz_source_create_custom(c.ctx, &vt, &s) == DEPZ_OK);

  // the info's fourcc: upper-cased; unterminated or not letters and digits: the open fails
  // invalid_data {"fourcc"}, the source closed again
  std::memcpy(u.fourcc, "MJPGMJPG", 8);  // no NUL within the 8 bytes
  CHECK(depz_source_open(s) == DEPZ_E_INVALID_DATA);
  CHECK(json::parse(details()).contains("fourcc"));
  CHECK(u.closes == 1);
  std::memset(u.fourcc, 0, sizeof u.fourcc);
  std::memcpy(u.fourcc, "MJ-G", 4);
  CHECK(depz_source_open(s) == DEPZ_E_INVALID_DATA);
  CHECK(json::parse(details()) == json::parse(R"({"fourcc": "MJ-G"})"));
  CHECK(u.closes == 2);
  std::memset(u.fourcc, 0, sizeof u.fourcc);
  std::memcpy(u.fourcc, "mjpg", 4);
  REQUIRE(depz_source_open(s) == DEPZ_OK);
  depz_source_info_t si{};
  si.struct_size = sizeof si;
  REQUIRE(depz_source_info(s, &si) == DEPZ_OK);
  CHECK(std::string(si.fourcc) == "MJPG");
  REQUIRE(depz_source_close(s) == DEPZ_OK);

  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, nullptr, 0, nullptr, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  u.allow(2);  // frames before the recording: their bytes are not asked
  for (int k = 0; k < 2; k++) {  // taken by the worker (a grab given is not yet a frame taken)
    depz_frame *f = nullptr;
    REQUIRE(depz_pipeline_get(p, 10000, &f) == DEPZ_OK);
    depz_frame_release(f);
  }
  REQUIRE(u.given == 2);
  CHECK(u.payload_calls == 0);

  auto status = [&] {
    depz_recording_status_t st{};
    st.struct_size = sizeof st;
    REQUIRE(depz_recording_status(p, &st) == DEPZ_OK);
    return st;
  };
  const fs::path out = temp("own-jpegs.mkv");
  REQUIRE(depz_recording_start(p, out.string().c_str(), nullptr) == DEPZ_OK);
  u.allow(3);
  for (int i = 0; i < 5000 && status().frames_written < 3; i++) std::this_thread::sleep_for(std::chrono::milliseconds(2));
  depz_recording_result_t res{};
  res.struct_size = sizeof res;
  REQUIRE(depz_recording_stop(p, &res) == DEPZ_OK);
  CHECK(res.has_error == 0);
  CHECK(res.frames == 3);
  CHECK(res.width == u.w);
  CHECK(res.height == u.h);
  CHECK(u.payload_calls == 3);
  CHECK(u.t0_calls == 1);  // once, after the recording's first frame's grab

  // a payload format a recording does not keep: refused, the format in the details
  s->own_fourcc = "H264";
  CHECK(depz_recording_start(p, temp("own-h264.mkv").string().c_str(), nullptr) == DEPZ_E_UNAVAILABLE);
  s->own_fourcc = "MJPG";
  // no anchors given: refused at the start
  {
    auto t0 = std::exchange(s->own_t0, {});
    CHECK(depz_recording_start(p, temp("own-no-t0.mkv").string().c_str(), nullptr) == DEPZ_E_UNAVAILABLE);
    s->own_t0 = std::move(t0);
  }
  // the monotonic anchor not known at the first frame: the recording fails, unavailable
  auto fails_with = [&](const fs::path &path, depz_status code, const char *text) {
    REQUIRE(depz_recording_start(p, path.string().c_str(), nullptr) == DEPZ_OK);
    u.allow(1);
    for (int i = 0; i < 5000 && !status().has_error; i++) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    depz_error_t last{};
    last.struct_size = sizeof last;
    REQUIRE(depz_pipeline_last_error(p, &last) == DEPZ_OK);
    CHECK(last.code == code);
    depz_recording_result_t bad{};
    bad.struct_size = sizeof bad;
    REQUIRE(depz_recording_stop(p, &bad) == DEPZ_OK);
    CHECK(bad.has_error == 1);
    CHECK(std::string(bad.error).find(text) != std::string::npos);
    CHECK(bad.frames == 0);
  };
  u.t0_unknown = true;
  const fs::path unanchored = temp("own-unanchored.mkv");
  fails_with(unanchored, DEPZ_E_UNAVAILABLE, "t0_monotonic_ns");
  u.t0_unknown = false;

  // a payload that fails: that frame is not recorded, the recording stops with it
  u.payload_fails = true;
  const fs::path failed = temp("own-failed.mkv");
  fails_with(failed, DEPZ_E_IO_ERROR, "the bytes are gone");
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_pipeline_release(p);

  // the replay: the bytes as they were given, pts_us, the camera record of the identity
  depz_source *r = replay(c.ctx, out.string());
  REQUIRE(depz_source_open(r) == DEPZ_OK);
  std::vector<int64_t> pts;
  for (size_t k = 0;; k++) {
    depz_frame *f = nullptr;
    const depz_status st = depz_source_grab(r, 1000, &f);
    if (st == DEPZ_E_END_OF_STREAM) break;
    REQUIRE(st == DEPZ_OK);
    const void *d = nullptr;
    size_t n = 0;
    REQUIRE(depz_frame_payload(f, &d, &n) == DEPZ_OK);
    REQUIRE(k < 3);
    CHECK(std::string(static_cast<const char *>(d), n) == u.payloads[(k + 2) % 3]);  // the 3rd, 4th, 5th given
    depz_frame_info_t fi{};
    fi.struct_size = sizeof fi;
    REQUIRE(depz_frame_info(f, &fi) == DEPZ_OK);
    pts.push_back(fi.pts_us);
    depz_frame_release(f);
  }
  CHECK(pts == std::vector<int64_t>{0, 33'000, 66'000});
  const json cam = json::parse(text(depz_source_embedded_camera_json, r));
  CHECK(cam["serial"] == "OWN0001");
  CHECK(cam["name"] == "own jpegs");
  for (auto k : {"firmware", "calibration_number", "calibration_scheme", "calibration_crc", "calibration_source",
                 "base_calibration", "stored_correction"})
    CHECK(cam[k].is_null());  // (no base calibration: the source has none)
  depz_source_release(r);
  depz_source_release(s);
  std::error_code ec;
  fs::remove(out, ec);
  fs::remove(failed, ec);
  fs::remove(unanchored, ec);
}

namespace {

// A stage asking for a canvas; it notes what the pipeline told it and gave it.
struct CanvasProbe {
  int32_t w = 0, h = 0;
  // tiny_stereo.mkv's recorded calibration is not the one the source opens with: the worker builds
  // the canvas again and prepares again (the reference does too), before or between frames.
  // `geometry` is start's prepare; `first_frame` the latest prepare when the first frame reached
  // process (the canvas that frame is made with); `last` the latest, read once the worker stopped.
  depz_stage_geometry_t geometry{}, first_frame{}, last{};
  int prepares = 0;
  int processed = 0;
  int canvases = 0;
  int32_t seen_w = 0, seen_h = 0, seen_right_w = 0;
  bool canvas_not_black = false;

  depz_stage *make() {
    depz_stage_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.name = "probe";
    vt.streams = DEPZ_STREAM_DEPTH;
    vt.user = this;
    vt.requested_canvas = [](void *u, depz_canvas_request_t *r, int32_t *wanted) {
      auto *s = static_cast<CanvasProbe *>(u);
      r->width = s->w;
      r->height = s->h;
      r->eyes = DEPZ_CANVAS_EYE_LEFT | DEPZ_CANVAS_EYE_RIGHT;
      *wanted = 1;
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.prepare = [](void *u, const depz_stage_geometry_t *g) {
      auto *s = static_cast<CanvasProbe *>(u);
      if (s->prepares++ == 0) s->geometry = *g;
      s->last = *g;
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.process = [](void *u, depz_frame *f) {
      auto *s = static_cast<CanvasProbe *>(u);
      if (s->processed++ == 0) s->first_frame = s->last;
      depz_image_t l{}, r{};
      l.struct_size = r.struct_size = sizeof l;
      if (depz_frame_image(f, DEPZ_IMAGE_CANVAS_LEFT, &l) == DEPZ_OK) {
        s->canvases++;
        s->seen_w = l.width;
        s->seen_h = l.height;
        const auto *px = static_cast<const unsigned char *>(l.data);
        for (int32_t i = 0; i < l.height * l.stride_bytes && !s->canvas_not_black; i++) s->canvas_not_black = px[i] != 0;
      }
      if (depz_frame_image(f, DEPZ_IMAGE_CANVAS_RIGHT, &r) == DEPZ_OK) s->seen_right_w = r.width;
      return static_cast<depz_status>(DEPZ_OK);
    };
    depz_stage *st = nullptr;
    REQUIRE(depz_stage_create(&vt, &st) == DEPZ_OK);
    return st;
  }
};

}  // namespace

TEST_CASE("the canvas: a stage's request rectified onto; the rectified stream its valid region") {
  if (!DEPZ_TEST_WITH_PRIVATE) return;  // rectification is the closed part's
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"));
  CanvasProbe probe;
  probe.w = 128;
  probe.h = 96;
  depz_stage *st = probe.make();
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.output_drop_policy = DEPZ_DROP_BLOCK;
  cfg.streams = DEPZ_STREAM_RECTIFIED | DEPZ_STREAM_DEPTH;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, &st, 1, &cfg, &p) == DEPZ_OK);
  depz_stage_release(st);
  depz_source_release(s);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  const depz_stage_geometry_t &g = probe.geometry;
  CHECK(g.is_rectified == 1);
  CHECK(g.has_layout == 1);
  CHECK(g.canvas_width == 128);
  CHECK(g.canvas_height == 96);
  CHECK(g.is_stereo == 1);
  CHECK(g.eye == DEPZ_EYE_LEFT);
  CHECK(std::isfinite(g.fx));
  CHECK(g.fx > 0);
  CHECK(g.baseline_m > 0);
  CHECK(g.layout_valid_w > 0);
  CHECK(g.layout_valid_h > 0);
  CHECK(g.layout_pad_x + g.layout_valid_w <= 128);
  CHECK(g.layout_pad_y + g.layout_valid_h <= 96);
  depz_frame *f = nullptr;
  REQUIRE(depz_pipeline_get(p, 5000, &f) == DEPZ_OK);
  CHECK(probe.canvases >= 1);
  CHECK(probe.seen_w == 128);
  CHECK(probe.seen_h == 96);
  CHECK(probe.seen_right_w == 128);
  CHECK(probe.canvas_not_black);  // remapped pixels, not an empty buffer
  const depz_stage_geometry_t &g0 = probe.first_frame;  // the first frame's canvas (set before it was delivered)
  CHECK(g0.layout_valid_w > 0);
  depz_image_t rl{}, rr{};
  rl.struct_size = rr.struct_size = sizeof rl;
  REQUIRE(depz_frame_image(f, DEPZ_IMAGE_RECTIFIED_LEFT, &rl) == DEPZ_OK);
  REQUIRE(depz_frame_image(f, DEPZ_IMAGE_RECTIFIED_RIGHT, &rr) == DEPZ_OK);
  CHECK(rl.width == g0.layout_valid_w);  // the packet's copy: the valid region (_valid_copy)
  CHECK(rl.height == g0.layout_valid_h);
  CHECK(rr.width == g0.layout_valid_w);
  // the delivered images' intrinsics: the canvas's, the principal point moved by the padding
  depz_frame_info_t fi{};
  fi.struct_size = sizeof fi;
  REQUIRE(depz_frame_info(f, &fi) == DEPZ_OK);
  CHECK(fi.has_intrinsics == 1);
  CHECK(fi.intrinsics_fx == g0.fx);
  CHECK(fi.intrinsics_fy == g0.fy);
  CHECK(fi.intrinsics_cx == g0.cx - g0.layout_pad_x);
  CHECK(fi.intrinsics_cy == g0.cy - g0.layout_pad_y);
  depz_frame_release(f);
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  // the pipeline's canvas intrinsics: the canvas as last built (and prepared), the padding taken off
  const depz_stage_geometry_t &last = probe.last;
  depz_pipeline_info_t pi{};
  pi.struct_size = sizeof pi;
  REQUIRE(depz_pipeline_info(p, &pi) == DEPZ_OK);
  CHECK(pi.has_canvas_intrinsics == 1);
  CHECK(pi.canvas_intrinsics_fx == last.fx);
  CHECK(pi.canvas_intrinsics_cx == last.cx - last.layout_pad_x);
  CHECK(pi.canvas_intrinsics_cy == last.cy - last.layout_pad_y);
  depz_pipeline_release(p);
}

namespace {

// A stage that keeps every frame it gets (a reference of it) and the canvas pointers it
// read inside process, with the build (prepare count) each frame was made on.
struct CanvasKeeper {
  struct Seen {
    depz_frame *frame;
    const unsigned char *left, *right;
    size_t bytes;
    int build;
  };
  std::mutex mu;
  std::vector<Seen> seen;
  std::atomic<int> prepares{0};

  depz_stage *make() {
    depz_stage_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.name = "keeper";
    vt.streams = DEPZ_STREAM_DEPTH;
    vt.user = this;
    vt.prepare = [](void *u, const depz_stage_geometry_t *) {
      static_cast<CanvasKeeper *>(u)->prepares++;
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.process = [](void *u, depz_frame *f) {
      auto *s = static_cast<CanvasKeeper *>(u);
      depz_image_t l{}, r{};
      l.struct_size = r.struct_size = sizeof l;
      depz_status got = depz_frame_image(f, DEPZ_IMAGE_CANVAS_LEFT, &l);
      if (got == DEPZ_OK) got = depz_frame_image(f, DEPZ_IMAGE_CANVAS_RIGHT, &r);
      if (got != DEPZ_OK) return got;  // the frame is dropped: the test then misses frames
      std::lock_guard<std::mutex> lock(s->mu);
      s->seen.push_back({depz_frame_retain(f), static_cast<const unsigned char *>(l.data),
                         static_cast<const unsigned char *>(r.data),
                         static_cast<size_t>(l.stride_bytes) * static_cast<size_t>(l.height), s->prepares.load()});
      return static_cast<depz_status>(DEPZ_OK);
    };
    depz_stage *st = nullptr;
    REQUIRE(depz_stage_create(&vt, &st) == DEPZ_OK);
    return st;
  }
};

}  // namespace

TEST_CASE("the canvas: one buffer pair frame after frame; a kept frame keeps its canvas allocated") {
  if (!DEPZ_TEST_WITH_PRIVATE) return;  // rectification is the closed part's
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"));
  CanvasKeeper keeper;
  depz_stage *st = keeper.make();
  depz_recal_config_t rc;  // no corrections: each would build the canvas (a new buffer pair) again
  depz_recal_config_init(&rc);
  rc.mode = DEPZ_RECAL_OFF;
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.recalibration = &rc;
  cfg.output_drop_policy = DEPZ_DROP_BLOCK;
  cfg.streams = DEPZ_STREAM_DEPTH;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, &st, 1, &cfg, &p) == DEPZ_OK);
  depz_stage_release(st);
  depz_source_release(s);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  for (int i = 0; i < 6; i++) {
    depz_frame *f = nullptr;
    REQUIRE(depz_pipeline_get(p, 5000, &f) == DEPZ_OK);
    depz_frame_release(f);
  }
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  // the pipeline and its canvas are gone: only the stage's frame references hold the buffers
  depz_pipeline_release(p);
  std::lock_guard<std::mutex> lock(keeper.mu);
  REQUIRE(keeper.seen.size() >= 6);
  // tiny_stereo.mkv carries calibration changes at its own times: each builds the canvas
  // again (a new buffer pair, as the reference's _compute_canvas_remap). Within a build, one pair.
  std::map<int, std::vector<const CanvasKeeper::Seen *>> by_build;
  std::string builds;
  for (const CanvasKeeper::Seen &k : keeper.seen) {
    CHECK(k.left != k.right);
    by_build[k.build].push_back(&k);
    builds += std::to_string(k.build) + " ";
  }
  INFO("the build of each frame: " << builds);
  size_t largest = 0;
  for (const auto &[build, frames] : by_build) {
    largest = std::max(largest, frames.size());
    for (const CanvasKeeper::Seen *k : frames) {
      CHECK(k->left == frames.front()->left);  // rule 3: the pipeline's buffers, no copy per frame
      CHECK(k->right == frames.front()->right);
    }
  }
  CHECK(largest >= 2);
  // every pointer read inside process is still allocated (ASan: no use after free), the
  // pixels those of a later frame rectified into the same buffer
  size_t nonzero = 0;
  for (const CanvasKeeper::Seen &k : keeper.seen)
    for (size_t i = 0; i < k.bytes; i++) nonzero += static_cast<size_t>(k.left[i] != 0) + (k.right[i] != 0);
  CHECK(nonzero > 0);
  for (const CanvasKeeper::Seen &k : keeper.seen) depz_frame_release(k.frame);
}

namespace {

// An asynchronous stage (submit / wait / complete / cancel) noting the canvases it read in submit.
struct AsyncCanvasNoter {
  std::mutex mu;
  std::vector<std::pair<const void *, const void *>> seen;  // (left, right) per submit
  std::atomic<int> completed{0};

  depz_stage *make() {
    depz_stage_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.name = "async_first";
    vt.streams = DEPZ_STREAM_DISPARITY;
    vt.user = this;
    vt.parallel_runs = 1;
    vt.process = [](void *, depz_frame *) { return static_cast<depz_status>(DEPZ_OK); };
    vt.submit = [](void *u, depz_frame *f, void **run) {
      auto *s = static_cast<AsyncCanvasNoter *>(u);
      depz_image_t l{}, r{};
      l.struct_size = r.struct_size = sizeof l;
      depz_status got = depz_frame_image(f, DEPZ_IMAGE_CANVAS_LEFT, &l);
      if (got == DEPZ_OK) got = depz_frame_image(f, DEPZ_IMAGE_CANVAS_RIGHT, &r);
      if (got != DEPZ_OK) return got;
      std::lock_guard<std::mutex> lock(s->mu);
      s->seen.emplace_back(l.data, r.data);
      *run = s;  // in flight: complete later
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.wait = [](void *, void *, int32_t) { return static_cast<depz_status>(DEPZ_OK); };
    vt.complete = [](void *u, void *, depz_frame *) {
      static_cast<AsyncCanvasNoter *>(u)->completed++;
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.cancel = [](void *, void *) {};
    depz_stage *st = nullptr;
    REQUIRE(depz_stage_create(&vt, &st) == DEPZ_OK);
    return st;
  }
};

}  // namespace

TEST_CASE("the canvas: a stage after an asynchronous one gets the frame's canvases too") {
  if (!DEPZ_TEST_WITH_PRIVATE) return;  // rectification is the closed part's
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"));
  AsyncCanvasNoter first;
  CanvasKeeper second;  // fails the frame when a canvas is absent
  depz_stage *st[] = {first.make(), second.make()};
  depz_recal_config_t rc;
  depz_recal_config_init(&rc);
  rc.mode = DEPZ_RECAL_OFF;
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.recalibration = &rc;
  cfg.output_drop_policy = DEPZ_DROP_BLOCK;
  cfg.streams = DEPZ_STREAM_DISPARITY | DEPZ_STREAM_DEPTH;  // no rectified, no raw stream
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, st, 2, &cfg, &p) == DEPZ_OK);
  depz_stage_release(st[0]);
  depz_stage_release(st[1]);
  depz_source_release(s);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  for (int i = 0; i < 6; i++) {
    depz_frame *f = nullptr;
    REQUIRE(depz_pipeline_get(p, 5000, &f) == DEPZ_OK);
    depz_image_t none{};
    none.struct_size = sizeof none;
    CHECK(depz_frame_image(f, DEPZ_IMAGE_CANVAS_LEFT, &none) == DEPZ_E_UNAVAILABLE);  // handed out: none
    depz_frame_release(f);
  }
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_pipeline_release(p);
  std::lock_guard<std::mutex> l1(first.mu);
  std::lock_guard<std::mutex> l2(second.mu);
  CHECK(first.completed >= 6);
  REQUIRE(second.seen.size() >= 6);  // every frame reached the second stage with its canvases
  REQUIRE(first.seen.size() >= second.seen.size());
  for (size_t i = 0; i < second.seen.size(); i++) {
    CHECK(second.seen[i].left == first.seen[i].first);  // the same buffers the first stage read
    CHECK(second.seen[i].right == first.seen[i].second);
    CHECK(second.seen[i].bytes > 0);
  }
  for (const CanvasKeeper::Seen &k : second.seen) depz_frame_release(k.frame);
}

TEST_CASE("the canvas without stages: the configured size, else the eye's; rectified eyes go out") {
  if (!DEPZ_TEST_WITH_PRIVATE) return;
  Context c;
  for (int32_t configured : {0, 1}) {
    depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"));
    depz_pipeline_config_t cfg;
    depz_pipeline_config_init(&cfg);
    cfg.output_drop_policy = DEPZ_DROP_BLOCK;
    cfg.streams = DEPZ_STREAM_RECTIFIED;
    if (configured) {
      cfg.canvas_width = 96;
      cfg.canvas_height = 64;
    }
    depz_pipeline *p = nullptr;
    REQUIRE(depz_pipeline_create(s, nullptr, 0, &cfg, &p) == DEPZ_OK);
    depz_source_release(s);
    REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
    depz_source_info_t si{};
    si.struct_size = sizeof si;
    REQUIRE(depz_pipeline_source_info(p, &si) == DEPZ_OK);
    depz_frame *f = nullptr;
    REQUIRE(depz_pipeline_get(p, 5000, &f) == DEPZ_OK);
    depz_image_t rl{}, rr{};
    rl.struct_size = rr.struct_size = sizeof rl;
    REQUIRE(depz_frame_image(f, DEPZ_IMAGE_RECTIFIED_LEFT, &rl) == DEPZ_OK);
    REQUIRE(depz_frame_image(f, DEPZ_IMAGE_RECTIFIED_RIGHT, &rr) == DEPZ_OK);
    if (configured) {
      CHECK(rl.width <= 96);
      CHECK(rl.height <= 64);
      CHECK((rl.width == 96 || rl.height == 64));  // fitted: one side fills the canvas
    } else {
      CHECK(rl.width == si.width / 2);
      CHECK(rl.height == si.height);
    }
    CHECK(rr.width == rl.width);
    depz_frame_release(f);
    REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
    depz_pipeline_release(p);
  }
}

// A photo carries the calibration it was computed with: a change of the calibration in force
// (here the calibration scope's rectify_alpha, which goes the way a recalibration's correction
// goes: a new calibration in force, taken up between two frames) made while the photo is
// pending lands wholly before or wholly after the photo's frame - its images, its intrinsics
// and the geometry the stage was prepared with are one canvas's.
TEST_CASE("photo mode on a replay: a calibration change while the photo is pending, no mix within its frame") {
  if (!DEPZ_TEST_WITH_PRIVATE) return;  // the rectification is the closed part's
  struct Seen {
    double prepared_fx = 0, prepared_cx = 0;  // the latest prepare's canvas, padding taken off
    double frame_fx = 0, frame_cx = 0;        // the frame's own intrinsics, inside process
    int32_t is_snapshot = 0;
  };
  struct PhotoProbe {
    std::mutex mu;
    depz_stage_geometry_t last{};
    std::vector<std::pair<int64_t, Seen>> seen;  // by frame number
  } probe;
  Context c;
  depz_replay_options_t o;
  depz_replay_options_init(&o);
  o.replay_mode = DEPZ_REPLAY_EVERY_FRAME;
  o.pace_playback = DEPZ_SWITCH_OFF;
  o.loop = DEPZ_SWITCH_ON;  // frames enough for previews between the photos
  depz_source *s = nullptr;
  REQUIRE(depz_source_create_recording(c.ctx, recording("tiny_stereo.mkv").c_str(), &o, &s) == DEPZ_OK);
  depz_stage_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.name = "probe";
  vt.streams = DEPZ_STREAM_DEPTH;
  vt.user = &probe;
  vt.prepare = [](void *u, const depz_stage_geometry_t *g) {
    auto *pr = static_cast<PhotoProbe *>(u);
    std::lock_guard<std::mutex> lock(pr->mu);
    pr->last = *g;
    return static_cast<depz_status>(DEPZ_OK);
  };
  vt.process = [](void *u, depz_frame *f) {
    auto *pr = static_cast<PhotoProbe *>(u);
    depz_frame_info_t fi{};
    fi.struct_size = sizeof fi;
    if (depz_frame_info(f, &fi) != DEPZ_OK) return static_cast<depz_status>(DEPZ_E_INTERNAL);
    std::lock_guard<std::mutex> lock(pr->mu);
    Seen v;
    v.prepared_fx = pr->last.fx;
    v.prepared_cx = pr->last.cx - (pr->last.has_layout ? pr->last.layout_pad_x : 0);
    v.frame_fx = fi.intrinsics_fx;
    v.frame_cx = fi.intrinsics_cx;
    v.is_snapshot = fi.is_snapshot;
    pr->seen.emplace_back(fi.frame_number, v);
    return static_cast<depz_status>(DEPZ_OK);
  };
  depz_stage *st = nullptr;
  REQUIRE(depz_stage_create(&vt, &st) == DEPZ_OK);
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.output_drop_policy = DEPZ_DROP_BLOCK;
  cfg.max_output_queue = 1;
  cfg.streams = DEPZ_STREAM_RECTIFIED | DEPZ_STREAM_DEPTH;
  cfg.photo_mode = DEPZ_SWITCH_ON;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, &st, 1, &cfg, &p) == DEPZ_OK);
  depz_stage_release(st);
  depz_source_release(s);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);

  // A photo's frame: the stage ran on it (once), with the canvas its intrinsics are of.
  auto check_photo = [&](depz_frame *f) {
    depz_frame_info_t fi{};
    fi.struct_size = sizeof fi;
    REQUIRE(depz_frame_info(f, &fi) == DEPZ_OK);
    CHECK(fi.is_snapshot == 1);
    REQUIRE(fi.has_intrinsics == 1);
    std::lock_guard<std::mutex> lock(probe.mu);
    int runs = 0;
    for (const auto &[n, v] : probe.seen) {
      if (n != fi.frame_number) continue;
      runs++;
      CHECK(v.is_snapshot == 1);
      CHECK(v.frame_fx == fi.intrinsics_fx);  // what the stage saw is what was delivered
      CHECK(v.frame_cx == fi.intrinsics_cx);
      CHECK(v.prepared_fx == fi.intrinsics_fx);  // and the geometry it was prepared with
      CHECK(v.prepared_cx == fi.intrinsics_cx);
    }
    CHECK(runs == 1);
  };
  depz_frame *f = nullptr;
  REQUIRE(depz_pipeline_get(p, 5000, &f) == DEPZ_OK);  // a preview
  depz_frame_release(f);
  // the change between the request and the photo
  REQUIRE(depz_pipeline_request_photo(p) == DEPZ_OK);
  REQUIRE(depz_control_set_number(p, DEPZ_SCOPE_CALIBRATION, nullptr, "rectify_alpha", 1.0) == DEPZ_OK);
  REQUIRE(depz_pipeline_wait_photo(p, 10000, &f) == DEPZ_OK);
  check_photo(f);
  depz_frame_release(f);
  // and back, with previews in between; a photo after them is of the calibration now in force
  REQUIRE(depz_control_set_number(p, DEPZ_SCOPE_CALIBRATION, nullptr, "rectify_alpha", 0.0) == DEPZ_OK);
  REQUIRE(depz_pipeline_request_photo(p) == DEPZ_OK);
  REQUIRE(depz_pipeline_wait_photo(p, 10000, &f) == DEPZ_OK);
  check_photo(f);
  depz_frame_release(f);
  for (int i = 0; i < 3; i++) {  // previews: the stage did not run on them
    REQUIRE(depz_pipeline_get(p, 5000, &f) == DEPZ_OK);
    depz_frame_info_t fi{};
    fi.struct_size = sizeof fi;
    REQUIRE(depz_frame_info(f, &fi) == DEPZ_OK);
    CHECK(fi.is_snapshot == 0);
    depz_frame_release(f);
  }
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  {
    std::lock_guard<std::mutex> lock(probe.mu);
    CHECK(probe.seen.size() == 2);  // the two photos only
  }
  depz_pipeline_release(p);
}

TEST_CASE("the depth stage on a replay: sgbm at the model's size gives every frame's depth and cloud") {
  if (!DEPZ_TEST_WITH_PRIVATE) return;  // the matchers and the rectification are the closed part's
  Context c;
  for (auto [w, h] : {std::pair<int32_t, int32_t>{640, 360}, {512, 256}}) {
    CAPTURE(w);
    depz_inference *inf = nullptr;
    REQUIRE(depz_inference_create(c.ctx, "sgbm", "360x640", nullptr, w, h, nullptr, nullptr, &inf) == DEPZ_OK);
    depz_stage *depth = nullptr;
    REQUIRE(depz_depth_stage_create(inf, &depth) == DEPZ_OK);
    depz_inference_release(inf);
    depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"));
    depz_pipeline_config_t cfg;
    depz_pipeline_config_init(&cfg);
    cfg.output_drop_policy = DEPZ_DROP_BLOCK;
    cfg.streams = DEPZ_STREAM_DISPARITY | DEPZ_STREAM_DEPTH | DEPZ_STREAM_CLOUD;
    depz_pipeline *p = nullptr;
    REQUIRE(depz_pipeline_create(s, &depth, 1, &cfg, &p) == DEPZ_OK);
    depz_stage_release(depth);
    depz_source_release(s);
    REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
    int frames = 0;
    depz_frame *f = nullptr;
    depz_status st;
    while ((st = depz_pipeline_get(p, 20000, &f)) == DEPZ_OK) {
      frames++;
      depz_image_t d{}, z{}, cloud{};
      d.struct_size = z.struct_size = cloud.struct_size = sizeof d;
      REQUIRE(depz_frame_image(f, DEPZ_IMAGE_DISPARITY, &d) == DEPZ_OK);
      REQUIRE(depz_frame_image(f, DEPZ_IMAGE_DEPTH, &z) == DEPZ_OK);
      REQUIRE(depz_frame_image(f, DEPZ_IMAGE_POINT_CLOUD, &cloud) == DEPZ_OK);
      CHECK(d.width <= w);  // the canvas's valid region
      CHECK(d.height <= h);
      CHECK((d.width == w || d.height == h));
      CHECK((z.width == d.width && z.height == d.height && cloud.width == d.width));
      depz_frame_info_t fi{};
      fi.struct_size = sizeof fi;
      REQUIRE(depz_frame_info(f, &fi) == DEPZ_OK);
      REQUIRE(fi.has_intrinsics == 1);
      // depth where the disparity is valid, none elsewhere; each point projects back onto
      // its own pixel with the frame's intrinsics (float32 points: 1e-3 px)
      const auto *dp = static_cast<const float *>(d.data);
      const auto *zp = static_cast<const float *>(z.data);
      const auto *xyz = static_cast<const float *>(cloud.data);
      // (counted, one assertion each after the loop: a doctest assertion per pixel made
      // this case take most of abi.recording's time under load)
      int valid = 0, valid_without_depth = 0, depth_without_disparity = 0;
      std::string first_bad;  // the first pixel that fails either rule: where, and its values
      double worst = 0;
      for (int32_t y = 0; y < d.height; y++)
        for (int32_t x = 0; x < d.width; x++) {
          const size_t i = size_t(y) * size_t(d.width) + size_t(x);
          const auto note = [&] {
            if (first_bad.empty())
              first_bad = "(" + std::to_string(x) + ", " + std::to_string(y) + "): disparity " +
                          std::to_string(dp[i]) + ", depth " + std::to_string(zp[i]);
          };
          if (dp[i] > 0.1f) {
            valid++;
            if (!(zp[i] > 0)) {
              valid_without_depth++;
              note();
              continue;
            }
            const double u = fi.intrinsics_fx * xyz[3 * i] / xyz[3 * i + 2] + fi.intrinsics_cx;
            const double v = fi.intrinsics_fy * xyz[3 * i + 1] / xyz[3 * i + 2] + fi.intrinsics_cy;
            worst = std::max({worst, std::abs(u - x), std::abs(v - y)});
          } else if (zp[i] != 0.0f) {
            depth_without_disparity++;
            note();
          }
        }
      CAPTURE(first_bad);
      REQUIRE(valid_without_depth == 0);  // depth where the disparity is valid
      CHECK(depth_without_disparity == 0);  // none elsewhere
      CHECK(valid > d.width * d.height / 20);  // a textured scene: sgbm matches much of it
      CHECK(worst < 1e-3);
      depz_frame_release(f);
    }
    CHECK(st == DEPZ_E_END_OF_STREAM);
    CHECK(frames == 6);  // every frame of tiny_stereo.mkv
    depz_error_t e{};
    e.struct_size = sizeof e;
    REQUIRE(depz_pipeline_last_error(p, &e) == DEPZ_OK);
    CHECK(e.code == DEPZ_OK);
    REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
    depz_pipeline_release(p);
  }
}

// depz_pipeline_set_roi / _clear_roi (DepthStage.set_region): stored before start, applied
// between frames while it runs, a refused region (not one of the frame, or larger in pixels
// than the model input) is invalid_argument and the region in force stays. The replay is
// paused and stepped, so the frame after each change is the first that has it.
// The reference's values: the parity family region-runtime.
TEST_CASE("the depth region while the pipeline runs: set, refused and kept, cleared") {
  Context c;
  depz_roi_t quarter{};
  quarter.struct_size = sizeof quarter;
  quarter.x = 0.25;
  quarter.y = 0.25;
  quarter.w = 0.5;
  quarter.h = 0.5;
  quarter.frame_width = 640;  // 320 px wide on the 640 x 360 model input
  depz_roi_t too_large = quarter;
  too_large.frame_width = 4096;  // 2048 px wide: more than the model input
  depz_roi_t outside = quarter;
  outside.x = 0.75;  // x + w > 1
  if (!DEPZ_TEST_WITH_PRIVATE) {
    CHECK(depz_pipeline_set_roi(nullptr, &quarter) == DEPZ_E_UNAVAILABLE);  // the closed part's
    return;
  }
  depz_inference *inf = nullptr;
  REQUIRE(depz_inference_create(c.ctx, "sgbm", "360x640", nullptr, 0, 0, nullptr, nullptr, &inf) == DEPZ_OK);
  depz_stage *depth = nullptr;
  REQUIRE(depz_depth_stage_create(inf, &depth) == DEPZ_OK);
  depz_inference_release(inf);
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"));
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.output_drop_policy = DEPZ_DROP_BLOCK;
  cfg.streams = DEPZ_STREAM_DISPARITY;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, &depth, 1, &cfg, &p) == DEPZ_OK);
  depz_stage_release(depth);
  depz_source_release(s);
  auto info = [&] {
    depz_pipeline_info_t i{};
    i.struct_size = sizeof i;
    REQUIRE(depz_pipeline_info(p, &i) == DEPZ_OK);
    return i;
  };
  // the arguments, and a region that is not one of the frame: refused before anything
  CHECK(depz_pipeline_set_roi(nullptr, &quarter) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_pipeline_set_roi(p, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_pipeline_clear_roi(nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_pipeline_set_roi(p, &outside) == DEPZ_E_INVALID_ARGUMENT);
  depz_roi_t old_struct = quarter;
  old_struct.struct_size = 8;
  CHECK(depz_pipeline_set_roi(p, &old_struct) == DEPZ_E_UNSUPPORTED_VERSION);
  CHECK(info().has_roi == 0);
  // not running: stored for start
  REQUIRE(depz_pipeline_set_roi(p, &quarter) == DEPZ_OK);
  CHECK(info().has_roi == 1);
  REQUIRE(depz_pipeline_clear_roi(p) == DEPZ_OK);
  CHECK(info().has_roi == 0);

  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  REQUIRE(depz_replay_pause(p) == DEPZ_OK);
  REQUIRE(depz_replay_seek_frame(p, 0) == DEPZ_OK);
  struct Got {
    int64_t index = -1;
    depz_frame_info_t fi{};
    int32_t width = 0, height = 0;
  };
  auto next = [&](int64_t index) {
    Got g;
    for (int tries = 0; tries < 10 && g.index != index; tries++) {
      depz_frame *f = nullptr;
      if (depz_pipeline_get(p, 5000, &f) != DEPZ_OK) break;
      g.fi.struct_size = sizeof g.fi;
      REQUIRE(depz_frame_info(f, &g.fi) == DEPZ_OK);
      g.index = g.fi.source_frame_index;
      depz_image_t d{};
      d.struct_size = sizeof d;
      REQUIRE(depz_frame_image(f, DEPZ_IMAGE_DISPARITY, &d) == DEPZ_OK);
      g.width = d.width;
      g.height = d.height;
      depz_frame_release(f);
    }
    REQUIRE(g.index == index);
    return g;
  };
  Got g = next(0);
  CHECK(g.fi.has_roi == 0);
  const int32_t whole_w = g.width, whole_h = g.height;

  REQUIRE(depz_pipeline_set_roi(p, &quarter) == DEPZ_OK);
  depz_pipeline_info_t i = info();
  CHECK(i.has_roi == 1);
  CHECK(i.roi_x == 0.25);
  CHECK(i.roi_frame_width == 640);
  REQUIRE(depz_replay_step(p, 1) == DEPZ_OK);
  g = next(1);
  CHECK(g.fi.has_roi == 1);
  CHECK(g.fi.roi_x == doctest::Approx(0.25).epsilon(0.01));
  CHECK(g.fi.roi_w == doctest::Approx(0.5).epsilon(0.01));
  CHECK(g.width == 320);  // the region's pixels, not the model input's
  CHECK(g.height < whole_h);
  const depz_frame_info_t in_force = g.fi;

  // larger than the model input: refused, the region in force stays (and its frames)
  CHECK(depz_pipeline_set_roi(p, &too_large) == DEPZ_E_INVALID_ARGUMENT);
  i = info();
  CHECK(i.has_roi == 1);
  CHECK(i.roi_frame_width == 640);
  REQUIRE(depz_replay_step(p, 1) == DEPZ_OK);
  g = next(2);
  CHECK(g.fi.has_roi == 1);
  CHECK(g.fi.roi_x == in_force.roi_x);
  CHECK(g.fi.roi_w == in_force.roi_w);
  CHECK(g.width == 320);

  REQUIRE(depz_pipeline_clear_roi(p) == DEPZ_OK);
  CHECK(info().has_roi == 0);
  REQUIRE(depz_replay_step(p, 1) == DEPZ_OK);
  g = next(3);
  CHECK(g.fi.has_roi == 0);
  CHECK(g.width == whole_w);
  CHECK(g.height == whole_h);
  depz_error_t e{};
  e.struct_size = sizeof e;
  REQUIRE(depz_pipeline_last_error(p, &e) == DEPZ_OK);
  CHECK(e.code == DEPZ_OK);
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  // stopped: stored again (the next start would build the canvas for it)
  REQUIRE(depz_pipeline_set_roi(p, &quarter) == DEPZ_OK);
  CHECK(info().has_roi == 1);
  depz_pipeline_release(p);
}

// Photo mode with a depth region (the reference's
// test_photo_mode_previews_say_which_region_they_show): a preview carries no depth and
// no disparity (the stages did not run) but says which region it shows; the photo then
// has the depth of that region.
TEST_CASE("photo mode with a depth region: previews say which region they show, without depth") {
  if (!DEPZ_TEST_WITH_PRIVATE) return;  // the depth stage and the region are the closed part's
  Context c;
  depz_roi_t quarter{};
  quarter.struct_size = sizeof quarter;
  quarter.x = 0.25;
  quarter.y = 0.25;
  quarter.w = 0.5;
  quarter.h = 0.5;
  quarter.frame_width = 640;
  depz_inference *inf = nullptr;
  REQUIRE(depz_inference_create(c.ctx, "sgbm", "360x640", nullptr, 0, 0, nullptr, nullptr, &inf) == DEPZ_OK);
  depz_stage *depth = nullptr;
  REQUIRE(depz_depth_stage_create(inf, &depth) == DEPZ_OK);
  depz_inference_release(inf);
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"));
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.output_drop_policy = DEPZ_DROP_BLOCK;
  cfg.streams = DEPZ_STREAM_DISPARITY | DEPZ_STREAM_DEPTH;
  cfg.photo_mode = DEPZ_SWITCH_ON;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, &depth, 1, &cfg, &p) == DEPZ_OK);
  depz_stage_release(depth);
  depz_source_release(s);
  REQUIRE(depz_pipeline_set_roi(p, &quarter) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  const auto check_region = [](const depz_frame_info_t &fi) {
    REQUIRE(fi.has_roi == 1);
    CHECK(std::abs(fi.roi_x - 0.25) < 0.02);
    CHECK(std::abs(fi.roi_y - 0.25) < 0.02);
    CHECK(std::abs(fi.roi_w - 0.5) < 0.02);
    CHECK(std::abs(fi.roi_h - 0.5) < 0.02);
  };
  depz_image_t img{};
  img.struct_size = sizeof img;
  // a preview: no depth, no disparity, the region
  depz_frame *f = nullptr;
  REQUIRE(depz_pipeline_get(p, 5000, &f) == DEPZ_OK);
  depz_frame_info_t fi{};
  fi.struct_size = sizeof fi;
  REQUIRE(depz_frame_info(f, &fi) == DEPZ_OK);
  CHECK(fi.is_snapshot == 0);
  CHECK(depz_frame_image(f, DEPZ_IMAGE_DEPTH, &img) == DEPZ_E_UNAVAILABLE);
  CHECK(depz_frame_image(f, DEPZ_IMAGE_DISPARITY, &img) == DEPZ_E_UNAVAILABLE);
  check_region(fi);
  depz_frame_release(f);
  // the photo: the region's depth
  REQUIRE(depz_pipeline_request_photo(p) == DEPZ_OK);
  f = nullptr;
  REQUIRE(depz_pipeline_wait_photo(p, 5000, &f) == DEPZ_OK);
  fi = depz_frame_info_t{};
  fi.struct_size = sizeof fi;
  REQUIRE(depz_frame_info(f, &fi) == DEPZ_OK);
  CHECK(fi.is_snapshot == 1);
  REQUIRE(depz_frame_image(f, DEPZ_IMAGE_DEPTH, &img) == DEPZ_OK);
  CHECK(img.width > 0);
  check_region(fi);
  depz_frame_release(f);
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_pipeline_release(p);
}

// mono_eye applies to a mono model on a stereo source only (the reference's
// test_a_stereo_model_ignores_mono_eye): a stereo model's frames are of the left eye,
// whatever mono_eye says, and carry its disparity.
TEST_CASE("a stereo model ignores mono_eye: its frames are the left eye's") {
  if (!DEPZ_TEST_WITH_PRIVATE) return;  // the depth stage is the closed part's
  Context c;
  depz_inference *inf = nullptr;
  REQUIRE(depz_inference_create(c.ctx, "sgbm", "360x640", nullptr, 0, 0, nullptr, nullptr, &inf) == DEPZ_OK);
  depz_stage *depth = nullptr;
  REQUIRE(depz_depth_stage_create(inf, &depth) == DEPZ_OK);
  depz_inference_release(inf);
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"));
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.output_drop_policy = DEPZ_DROP_BLOCK;
  cfg.streams = DEPZ_STREAM_DISPARITY | DEPZ_STREAM_DEPTH;
  cfg.mono_eye = DEPZ_EYE_RIGHT;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, &depth, 1, &cfg, &p) == DEPZ_OK);
  depz_stage_release(depth);
  depz_source_release(s);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  depz_frame *f = nullptr;
  REQUIRE(depz_pipeline_get(p, 5000, &f) == DEPZ_OK);
  depz_frame_info_t fi{};
  fi.struct_size = sizeof fi;
  REQUIRE(depz_frame_info(f, &fi) == DEPZ_OK);
  CHECK(fi.eye == DEPZ_EYE_LEFT);
  depz_image_t d{};
  d.struct_size = sizeof d;
  CHECK(depz_frame_image(f, DEPZ_IMAGE_DISPARITY, &d) == DEPZ_OK);
  depz_frame_release(f);
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_pipeline_release(p);
}

// A replay follows the recorded mono_eye (the reference's Pipeline._sync_recorded_pipeline,
// DepthStage._adopt_recorded; test_the_recording_carries_the_eye_and_the_replay_follows_it):
// tiny_stereo.mkv's pipeline track says left for frames 0-2 and right from frame 3, so a mono
// model whose eye is left to its default sees the left eye, then the right one from frame 3
// on. An eye the caller chose wins over the recorded one: in the configuration, or set as the
// control (test_an_eye_chosen_for_the_replay_wins_over_the_recorded_one; DepthStage._pin).
TEST_CASE("a replay's mono model follows the recorded mono_eye unless the caller chose one") {
  Context c;
  // eyes[source frame index] = the frame's eye, for frames 0..n-1 of the replay
  auto run = [&](depz_eye configured, const char *set_before_start) {
    depz_model_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.slug = "own-mono";
    vt.mono = 1;
    vt.outputs_depth = 1;
    vt.input_width = 64;
    vt.input_height = 36;
    vt.infer = [](void *, const depz_image_t *, const depz_image_t *right, float *, int32_t) {
      return static_cast<depz_status>(right == nullptr ? DEPZ_OK : DEPZ_E_INTERNAL);
    };
    depz_inference *inf = nullptr;
    REQUIRE(depz_inference_create_custom(c.ctx, &vt, &inf) == DEPZ_OK);
    depz_stage *depth = nullptr;
    REQUIRE(depz_depth_stage_create(inf, &depth) == DEPZ_OK);
    depz_inference_release(inf);
    depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"));
    depz_pipeline_config_t cfg;
    depz_pipeline_config_init(&cfg);
    cfg.output_drop_policy = DEPZ_DROP_BLOCK;
    cfg.mono_eye = configured;
    depz_pipeline *p = nullptr;
    REQUIRE(depz_pipeline_create(s, &depth, 1, &cfg, &p) == DEPZ_OK);
    depz_stage_release(depth);
    depz_source_release(s);
    if (set_before_start != nullptr)
      REQUIRE(depz_control_set_text(p, DEPZ_SCOPE_STAGE, "depth", "mono_eye", set_before_start) == DEPZ_OK);
    REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
    std::map<int64_t, depz_eye> eyes;
    depz_frame *f = nullptr;
    while (depz_pipeline_get(p, 3000, &f) == DEPZ_OK) {
      depz_frame_info_t fi{};
      fi.struct_size = sizeof fi;
      REQUIRE(depz_frame_info(f, &fi) == DEPZ_OK);
      eyes[fi.source_frame_index] = fi.eye;
      depz_frame_release(f);
    }
    REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
    depz_pipeline_release(p);
    return eyes;
  };
  const auto followed = run(DEPZ_EYE_DEFAULT, nullptr);
  REQUIRE(followed.size() > 3);
  for (const auto &[i, eye] : followed) {
    CAPTURE(i);
    CHECK(eye == (i < 3 ? DEPZ_EYE_LEFT : DEPZ_EYE_RIGHT));
  }
  for (const auto &[i, eye] : run(DEPZ_EYE_LEFT, nullptr)) {
    CAPTURE(i);
    CHECK(eye == DEPZ_EYE_LEFT);
  }
  // set to the value it has (left): a choice all the same (_pin after any set)
  for (const auto &[i, eye] : run(DEPZ_EYE_DEFAULT, "left")) {
    CAPTURE(i);
    CHECK(eye == DEPZ_EYE_LEFT);
  }
}

// depz_pipeline_disparity_to_depth (the reference's active_calibration.disparity_to_depth):
// before the canvas is built there is no calibration for it (unavailable); on a frame's
// disparity it gives the frame's depth (the same calibration, the same formula), into the
// caller's buffer with its own row stride.
TEST_CASE("depth from disparity on the pipeline's canvas") {
  Context c;
  if (!DEPZ_TEST_WITH_PRIVATE) {
    float out[4];
    CHECK(depz_pipeline_disparity_to_depth(nullptr, nullptr, out, 16) == DEPZ_E_UNAVAILABLE);
    return;
  }
  depz_inference *inf = nullptr;
  REQUIRE(depz_inference_create(c.ctx, "sgbm", "360x640", nullptr, 0, 0, nullptr, nullptr, &inf) == DEPZ_OK);
  depz_stage *depth = nullptr;
  REQUIRE(depz_depth_stage_create(inf, &depth) == DEPZ_OK);
  depz_inference_release(inf);
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"));
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.output_drop_policy = DEPZ_DROP_BLOCK;
  cfg.streams = DEPZ_STREAM_DISPARITY | DEPZ_STREAM_DEPTH;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, &depth, 1, &cfg, &p) == DEPZ_OK);
  depz_stage_release(depth);
  depz_source_release(s);

  std::vector<float> one(4, 1.0f), out(4, -1.0f);
  depz_image_t small{};
  small.struct_size = sizeof small;
  small.data = one.data();
  small.width = 2;
  small.height = 2;
  small.stride_bytes = 8;
  small.format = DEPZ_PIX_F32;
  // the arguments
  CHECK(depz_pipeline_disparity_to_depth(nullptr, &small, out.data(), 8) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_pipeline_disparity_to_depth(p, nullptr, out.data(), 8) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_pipeline_disparity_to_depth(p, &small, nullptr, 8) == DEPZ_E_INVALID_ARGUMENT);
  depz_image_t wrong = small;
  wrong.format = DEPZ_PIX_BGR8;
  CHECK(depz_pipeline_disparity_to_depth(p, &wrong, out.data(), 8) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_pipeline_disparity_to_depth(p, &small, out.data(), 4) == DEPZ_E_INVALID_ARGUMENT);  // < a row
  // no canvas yet
  CHECK(depz_pipeline_disparity_to_depth(p, &small, out.data(), 8) == DEPZ_E_UNAVAILABLE);

  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  depz_frame *f = nullptr;
  REQUIRE(depz_pipeline_get(p, 10000, &f) == DEPZ_OK);
  depz_image_t d{}, z{};
  d.struct_size = z.struct_size = sizeof d;
  REQUIRE(depz_frame_image(f, DEPZ_IMAGE_DISPARITY, &d) == DEPZ_OK);
  REQUIRE(depz_frame_image(f, DEPZ_IMAGE_DEPTH, &z) == DEPZ_OK);
  REQUIRE(d.width == z.width);
  REQUIRE(d.height == z.height);
  const int32_t w = d.width, h = d.height;
  const int32_t stride = (w + 3) * 4;  // the caller's own row stride, longer than a row
  std::vector<float> mine(size_t(h) * size_t(w + 3), -1.0f);
  REQUIRE(depz_pipeline_disparity_to_depth(p, &d, mine.data(), stride) == DEPZ_OK);
  int64_t compared = 0, valid = 0;
  for (int32_t y = 0; y < h; y++) {
    const auto *zr = reinterpret_cast<const float *>(static_cast<const unsigned char *>(z.data) + y * z.stride_bytes);
    const auto *dr = reinterpret_cast<const float *>(static_cast<const unsigned char *>(d.data) + y * d.stride_bytes);
    for (int32_t x = 0; x < w; x++) {
      const float got = mine[size_t(y) * size_t(w + 3) + size_t(x)];
      if (dr[x] > 0.1f) valid++;
      else if (got != 0.0f) CHECK(got == 0.0f);  // no disparity: no depth
      if (zr[x] <= 0.0f) continue;  // the frame's filters dropped it
      compared++;
      if (std::abs(got - zr[x]) > 1e-5f * zr[x]) CHECK(got == doctest::Approx(zr[x]).epsilon(1e-5));
    }
    CHECK(mine[size_t(y) * size_t(w + 3) + size_t(w)] == -1.0f);  // past the row: untouched
  }
  CHECK(valid > 0);
  CHECK(compared > 0);
  depz_frame_release(f);
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_pipeline_release(p);
}

namespace {

// A depth pipeline on the reference's sample recording (a real scene: its frames differ),
// every frame, one frame in flight.
depz_pipeline *depth_replay(Context &c) {
  depz_inference *inf = nullptr;
  REQUIRE(depz_inference_create(c.ctx, "sgbm", "360x640", nullptr, 0, 0, nullptr, nullptr, &inf) == DEPZ_OK);
  depz_stage *depth = nullptr;
  REQUIRE(depz_depth_stage_create(inf, &depth) == DEPZ_OK);
  depz_inference_release(inf);
  depz_replay_options_t o;
  depz_replay_options_init(&o);
  o.replay_mode = DEPZ_REPLAY_EVERY_FRAME;
  o.pace_playback = DEPZ_SWITCH_OFF;
  depz_source *s = nullptr;
  const auto sample = contracts() / ".." / "packages" / "depz-camera-sdk-pure-python" / "tests" / "fixtures" /
                      "sample_stereo.mkv";
  REQUIRE(depz_source_create_recording(c.ctx, sample.string().c_str(), &o, &s) == DEPZ_OK);
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.output_drop_policy = DEPZ_DROP_BLOCK;
  cfg.streams = DEPZ_STREAM_DEPTH;
  cfg.max_output_queue = 1;
  cfg.pipeline_depth = 1;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, &depth, 1, &cfg, &p) == DEPZ_OK);
  depz_stage_release(depth);
  depz_source_release(s);
  return p;
}

// The frame's number and its depth map (rows packed).
std::pair<int64_t, std::vector<float>> depth_of(depz_frame *f) {
  depz_frame_info_t info{};
  info.struct_size = sizeof info;
  REQUIRE(depz_frame_info(f, &info) == DEPZ_OK);
  depz_image_t z{};
  z.struct_size = sizeof z;
  REQUIRE(depz_frame_image(f, DEPZ_IMAGE_DEPTH, &z) == DEPZ_OK);
  std::vector<float> v(size_t(z.width) * size_t(z.height));
  for (int32_t y = 0; y < z.height; y++)
    std::memcpy(&v[size_t(y) * size_t(z.width)], static_cast<const unsigned char *>(z.data) + y * z.stride_bytes,
                size_t(z.width) * sizeof(float));
  return {info.frame_number, std::move(v)};
}

}  // namespace

TEST_CASE("a depth stage's filter reset: asked, done between two frames") {
  Context c;
  CHECK(depz_pipeline_filter_reset(nullptr, "temporal_ema") == DEPZ_E_INVALID_ARGUMENT);
  if (!DEPZ_TEST_WITH_PRIVATE) return;
  // the first frames without the temporal filter, by number
  depz_pipeline *plain = depth_replay(c);
  REQUIRE(depz_pipeline_start(plain, nullptr, nullptr) == DEPZ_OK);
  std::map<int64_t, std::vector<float>> unfiltered;
  for (int i = 0; i < 12; i++) {
    depz_frame *f = nullptr;
    if (depz_pipeline_get(plain, 10000, &f) != DEPZ_OK) break;
    unfiltered.insert(depth_of(f));
    depz_frame_release(f);
  }
  REQUIRE(depz_pipeline_stop(plain) == DEPZ_OK);
  depz_pipeline_release(plain);
  REQUIRE(unfiltered.size() == 12);
  const auto same_as_unfiltered = [&](int64_t n, const std::vector<float> &d) {
    REQUIRE(unfiltered.count(n) == 1);
    return d == unfiltered[n];
  };

  depz_pipeline *p = depth_replay(c);
  CHECK(depz_pipeline_filter_reset(p, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_pipeline_filter_reset(p, "median") == DEPZ_E_NOT_FOUND);
  CHECK(details() == "{\"filter\": \"median\"}");
  CHECK(depz_pipeline_filter_reset(p, "temporal_ema") == DEPZ_OK);  // not running: nothing kept yet
  REQUIRE(depz_control_set_number(p, DEPZ_SCOPE_FILTER, "temporal_ema", "enabled", 1) == DEPZ_OK);
  REQUIRE(depz_control_set_number(p, DEPZ_SCOPE_FILTER, "temporal_ema", "alpha", 0.3) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  // the first frame is its own; the next ones (within the recording) are blended with the ones before
  int64_t blended = 0;
  for (int64_t i = 0; i < 4; i++) {
    depz_frame *f = nullptr;
    REQUIRE(depz_pipeline_get(p, 10000, &f) == DEPZ_OK);
    const auto [n, d] = depth_of(f);
    depz_frame_release(f);
    REQUIRE(n == i);
    if (i == 0) CHECK(same_as_unfiltered(n, d));
    else if (!same_as_unfiltered(n, d)) blended++;
  }
  CHECK(blended == 3);
  // reset: a frame the worker takes after the call is its own again (one in the queue and
  // one waiting to go in may have been made before it), then blending resumes
  REQUIRE(depz_pipeline_filter_reset(p, "temporal_ema") == DEPZ_OK);
  int64_t own = -1, after_own_blended = 0;
  for (int i = 0; i < 6; i++) {
    depz_frame *f = nullptr;
    REQUIRE(depz_pipeline_get(p, 10000, &f) == DEPZ_OK);
    const auto [n, d] = depth_of(f);
    depz_frame_release(f);
    if (own < 0 && same_as_unfiltered(n, d)) own = n;
    else if (own >= 0 && !same_as_unfiltered(n, d)) after_own_blended++;
  }
  CHECK(own >= 0);
  CHECK(own <= 4 + 2);  // at most the two frames made before the call came first
  CHECK(after_own_blended >= 1);
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_pipeline_release(p);
}

namespace {

// The camera family's control table this system uses (CameraSpec.platform_controls).
json family_table(const std::string &family) {
  std::ifstream in(contracts() / "cameras.json");
  const json doc = json::parse(in);
  for (const json &f : doc["families"]) {
    if (f["camera_family"].get<std::string>() != family) continue;
    std::string name = f["controls"];
#ifdef _WIN32
    if (f.contains("windows_controls") && f["windows_controls"].is_string()) name = f["windows_controls"];
#endif
    return doc["control_tables"][name];
  }
  return json::array();
}

double none_or(const json &v) { return v.is_null() ? std::nan("") : v.get<double>(); }

bool same(double a, double b) { return (std::isnan(a) && std::isnan(b)) || a == b; }

std::string refused(depz_status (*fn)(char *, size_t, size_t *)) {
  size_t needed = 0;
  REQUIRE(fn(nullptr, 0, &needed) == DEPZ_E_INVALID_ARGUMENT);
  std::string buf(needed, '\0');
  REQUIRE(fn(buf.data(), buf.size(), &needed) == DEPZ_OK);
  return buf.c_str();
}

}  // namespace

TEST_CASE("a camera family's controls: the contract's table, field by field") {
  for (const char *family : {"varius", "minima", "clarity", "odin", "odin_mini"}) {
    CAPTURE(family);
    const json table = family_table(family);
    REQUIRE(table.size() > 0);
    size_t n = 0;
    REQUIRE(depz_camera_family_controls_count(family, &n) == DEPZ_OK);
    REQUIRE(n == table.size());
    for (size_t i = 0; i < n; i++) {
      const json &want = table[i];
      CAPTURE(want["name"]);
      depz_control_t c{};
      c.struct_size = sizeof c;
      REQUIRE(depz_camera_family_control_at(family, i, &c) == DEPZ_OK);
      CHECK(std::string(c.name) == want["name"].get<std::string>());
      CHECK(std::string(c.label) == want["label"].get<std::string>());
      CHECK(std::string(c.unit) == want["unit"].get<std::string>());
      const std::string type = want["type"];
      CHECK(c.type == (type == "int"     ? DEPZ_CONTROL_INT
                       : type == "float" ? DEPZ_CONTROL_FLOAT
                       : type == "bool"  ? DEPZ_CONTROL_BOOL
                                         : DEPZ_CONTROL_ENUM));
      CHECK(c.is_text == 0);
      CHECK(same(c.min, none_or(want["min"])));
      CHECK(same(c.max, none_or(want["max"])));
      CHECK(same(c.step, none_or(want["step"])));
      CHECK(c.has_default == (want["default"].is_null() ? 0 : 1));
      CHECK(same(c.default_value, none_or(want["default"])));
      CHECK(c.has_value == 0);  // a description: no camera
      CHECK(std::string(c.auto_companion) == (want["auto_companion"].is_null() ? "" : want["auto_companion"].get<std::string>()));
      CHECK(c.updatable_by_auto == (want["updatable_by_auto"].get<bool>() ? 1 : 0));
      CHECK(c.writable == (want["writable"].get<bool>() ? 1 : 0));
      REQUIRE(c.enum_count == static_cast<int32_t>(want["enum_values"].size()));
      for (size_t k = 0; k < want["enum_values"].size(); k++) {
        depz_enum_member_t m{};
        m.struct_size = sizeof m;
        REQUIRE(depz_camera_family_control_enum_member(family, c.name, k, &m) == DEPZ_OK);
        CHECK(m.value == want["enum_values"][k][0].get<double>());
        CHECK(std::string(m.label) == want["enum_values"][k][1].get<std::string>());
      }
      depz_enum_member_t past{};
      past.struct_size = sizeof past;
      CHECK(depz_camera_family_control_enum_member(family, c.name, want["enum_values"].size(), &past) ==
            DEPZ_E_INVALID_ARGUMENT);
    }
    depz_control_t past{};
    past.struct_size = sizeof past;
    CHECK(depz_camera_family_control_at(family, n, &past) == DEPZ_E_INVALID_ARGUMENT);
  }
  size_t n = 7;
  CHECK(depz_camera_family_controls_count("no_such_family", &n) == DEPZ_OK);
  CHECK(n == 0);
  depz_enum_member_t m{};
  m.struct_size = sizeof m;
  CHECK(depz_camera_family_control_enum_member("varius", "no_such_control", 0, &m) == DEPZ_E_NOT_FOUND);
  CHECK(depz_camera_family_controls_count(nullptr, &n) == DEPZ_E_INVALID_ARGUMENT);
}

TEST_CASE("a source's own camera controls: the pipeline's camera scope on it, from both at once") {
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"));
  size_t n = 99;
  REQUIRE(depz_source_controls_count(s, &n) == DEPZ_OK);
  CHECK(n == 0);  // not open: none (MkvSource.list_camera_controls)
  CHECK(depz_source_controls_count(nullptr, &n) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_source_control_set_number(s, nullptr, 1) == DEPZ_E_INVALID_ARGUMENT);
  // initial controls are a live camera's
  CHECK(depz_source_set_initial_controls_json(s, "{\"gain\": 3}") == DEPZ_E_INVALID_ARGUMENT);
  // and so is the exposure poll
  CHECK(depz_source_set_exposure_poll_ns(s, 0) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_source_set_exposure_poll_ns(nullptr, 0) == DEPZ_E_INVALID_ARGUMENT);
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.output_drop_policy = DEPZ_DROP_BLOCK;
  cfg.streams = DEPZ_STREAM_RAW;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, nullptr, 0, &cfg, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  depz_frame *f = nullptr;
  REQUIRE(depz_pipeline_get(p, 2000, &f) == DEPZ_OK);
  depz_frame_release(f);

  // the same list and values through the source as through the pipeline
  size_t np = 0;
  REQUIRE(depz_controls_count(p, DEPZ_SCOPE_CAMERA, nullptr, &np) == DEPZ_OK);
  REQUIRE(depz_source_controls_count(s, &n) == DEPZ_OK);
  REQUIRE(n == np);
  REQUIRE(n > 0);
  for (size_t i = 0; i < n; i++) {
    depz_control_t a{}, b{};
    a.struct_size = sizeof a;
    b.struct_size = sizeof b;
    REQUIRE(depz_controls_at(p, DEPZ_SCOPE_CAMERA, nullptr, i, &a) == DEPZ_OK);
    REQUIRE(depz_source_controls_at(s, i, &b) == DEPZ_OK);
    CHECK(std::string(a.name) == b.name);
    CHECK(a.has_value == b.has_value);
    if (a.has_value) CHECK(a.value == b.value);
  }
  depz_control_t g{};
  g.struct_size = sizeof g;
  REQUIRE(depz_source_control_get(s, "gain", &g) == DEPZ_OK);
  CHECK((g.has_value == 1 && g.value == 16.0));
  CHECK(depz_source_controls_at(s, n, &g) == DEPZ_E_INVALID_ARGUMENT);

  // a storage control: refused on both paths, before anything else
  for (const char *name : {"pan_absolute", "tilt_absolute", "focus_absolute", "zoom_absolute"}) {
    CAPTURE(name);
    CHECK(depz_source_control_set_number(s, name, 1) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(json::parse(details())["reason"] == "storage_control");
    CHECK(json::parse(details())["name"] == name);
    CHECK(depz_control_set_number(p, DEPZ_SCOPE_CAMERA, nullptr, name, 1) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(json::parse(details())["reason"] == "storage_control");
  }
  // a replay writes nothing, on either path
  CHECK(depz_source_control_set_number(s, "gain", 20) == DEPZ_E_UNAVAILABLE);
  CHECK(last_message() == "this source has no camera controls to write (a recording)");

  // both paths at once, while the pipeline runs: the same answers, nothing torn
  std::atomic<int> wrong{0};
  auto through_source = [&] {
    for (int i = 0; i < 300; i++) {
      size_t k = 0;
      depz_control_t x{};
      x.struct_size = sizeof x;
      if (depz_source_controls_count(s, &k) != DEPZ_OK || k != n) wrong++;
      if (depz_source_control_get(s, "gain", &x) != DEPZ_OK || x.value != 16.0) wrong++;
      if (depz_source_control_set_number(s, "gain", i) != DEPZ_E_UNAVAILABLE) wrong++;
      if (depz_source_control_set_number(s, "pan_absolute", i) != DEPZ_E_INVALID_ARGUMENT) wrong++;
    }
  };
  auto through_pipeline = [&] {
    for (int i = 0; i < 300; i++) {
      size_t k = 0;
      depz_control_t x{};
      x.struct_size = sizeof x;
      if (depz_controls_count(p, DEPZ_SCOPE_CAMERA, nullptr, &k) != DEPZ_OK || k != n) wrong++;
      if (depz_control_get(p, DEPZ_SCOPE_CAMERA, nullptr, "gain", &x) != DEPZ_OK || x.value != 16.0) wrong++;
      if (depz_control_set_number(p, DEPZ_SCOPE_CAMERA, nullptr, "gain", i) != DEPZ_E_UNAVAILABLE) wrong++;
      if (depz_control_set_number(p, DEPZ_SCOPE_CAMERA, nullptr, "zoom_absolute", i) != DEPZ_E_INVALID_ARGUMENT) wrong++;
    }
  };
  std::thread t1(through_source), t2(through_pipeline);
  t1.join();
  t2.join();
  CHECK(wrong == 0);
  depz_pipeline_release(p);
  depz_source_release(s);
}

TEST_CASE("the camera scope of a replay: the recorded values, no writes") {
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"));
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.output_drop_policy = DEPZ_DROP_BLOCK;
  cfg.streams = DEPZ_STREAM_RAW;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, nullptr, 0, &cfg, &p) == DEPZ_OK);
  depz_source_release(s);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  depz_frame *f = nullptr;
  while (depz_pipeline_get(p, 2000, &f) == DEPZ_OK) depz_frame_release(f);

  // the reference (MkvSource.list_camera_controls) on this file: the Varius' table,
  // gain recorded as 16, nothing else recorded
  const json table = family_table("varius");
  size_t n = 0;
  REQUIRE(depz_controls_count(p, DEPZ_SCOPE_CAMERA, nullptr, &n) == DEPZ_OK);
  REQUIRE(n == table.size());
  std::vector<std::string> names;
  for (size_t i = 0; i < n; i++) {
    depz_control_t ctl{};
    ctl.struct_size = sizeof ctl;
    REQUIRE(depz_controls_at(p, DEPZ_SCOPE_CAMERA, nullptr, i, &ctl) == DEPZ_OK);
    CHECK(std::string(ctl.name) == table[i]["name"].get<std::string>());
    names.emplace_back(ctl.name);
    CAPTURE(ctl.name);
    if (names.back() == "gain") {
      CHECK(ctl.has_value == 1);
      CHECK(ctl.value == 16.0);
    } else {
      CHECK(ctl.has_value == 0);
    }
  }
  depz_control_t g{};
  g.struct_size = sizeof g;
  REQUIRE(depz_control_get(p, DEPZ_SCOPE_CAMERA, nullptr, "gain", &g) == DEPZ_OK);
  CHECK((g.has_value == 1 && g.value == 16.0 && std::string(g.auto_companion) == "auto_exposure"));
  REQUIRE(depz_control_get(p, DEPZ_SCOPE_CAMERA, nullptr, "no_such_control", &g) == DEPZ_OK);
  CHECK(g.has_value == 0);  // the reference's None
  depz_enum_member_t m{};
  m.struct_size = sizeof m;
  REQUIRE(depz_control_enum_member(p, DEPZ_SCOPE_CAMERA, nullptr, "auto_exposure", 1, &m) == DEPZ_OK);
  CHECK((m.value == table[0]["enum_values"][1][0].get<double>() && std::string(m.label) == table[0]["enum_values"][1][1].get<std::string>()));

  // a replay writes nothing: refused, and every name of a reset / set_many comes back
  CHECK(depz_control_set_number(p, DEPZ_SCOPE_CAMERA, nullptr, "gain", 20) == DEPZ_E_UNAVAILABLE);
  CHECK(details().find("\"gain\"") != std::string::npos);
  CHECK(last_message() == "this source has no camera controls to write (a recording)");
  CHECK(depz_control_set_text(p, DEPZ_SCOPE_CAMERA, nullptr, "gain", "20") == DEPZ_E_INVALID_ARGUMENT);
  static depz_pipeline *gp = nullptr;
  gp = p;
  // gain already reads 16: not written again; exposure refused; an unknown name refused last
  const std::string many = refused([](char *b, size_t cap, size_t *need) {
    return depz_controls_set_many_json(gp, DEPZ_SCOPE_CAMERA, nullptr, "{\"zzz\": 1, \"exposure\": 5, \"gain\": 16}", b,
                                       cap, need);
  });
  CHECK(json::parse(many).dump() == json::array({"exposure", "zzz"}).dump());
  CHECK(depz_controls_set_many_json(p, DEPZ_SCOPE_CAMERA, nullptr, "[1]", nullptr, 0, nullptr) ==
        DEPZ_E_INVALID_ARGUMENT);
  // reset: the switches off first, then the rest, then the switches (each name once)
  const json reset = json::parse(refused([](char *b, size_t cap, size_t *need) {
    return depz_controls_reset(gp, DEPZ_SCOPE_CAMERA, nullptr, b, cap, need);
  }));
  std::vector<std::string> want = {"auto_exposure", "white_balance_auto"};
  for (const std::string &nm : names)
    if (nm != "auto_exposure" && nm != "white_balance_auto") want.push_back(nm);
  CHECK(reset.dump() == json(want).dump());

  // the other scopes are base::scope_of's (the pipeline's own here); an unknown scope is refused
  CHECK(depz_controls_count(p, DEPZ_SCOPE_PIPELINE, nullptr, &n) == DEPZ_OK);
  CHECK(n > 0);
  CHECK(depz_controls_count(p, 99, nullptr, &n) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_controls_count(nullptr, DEPZ_SCOPE_CAMERA, nullptr, &n) == DEPZ_E_INVALID_ARGUMENT);
  depz_pipeline_stop(p);
  depz_pipeline_release(p);

  // a recording of a camera the SDK does not know (tiny_mono.mkv): none
  depz_source *mono = replay(c.ctx, recording("tiny_mono.mkv"));
  REQUIRE(depz_pipeline_create(mono, nullptr, 0, &cfg, &p) == DEPZ_OK);
  depz_source_release(mono);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  while (depz_pipeline_get(p, 2000, &f) == DEPZ_OK) depz_frame_release(f);
  REQUIRE(depz_controls_count(p, DEPZ_SCOPE_CAMERA, nullptr, &n) == DEPZ_OK);
  CHECK(n == 0);
  depz_pipeline_stop(p);
  depz_pipeline_release(p);
}

TEST_CASE("the camera scope of a program's own source: none, nothing to write") {
  Context c;
  depz_source_vtable_t vt{};
  vt.struct_size = sizeof vt;
  static unsigned char px[2 * 2 * 3] = {};
  vt.open = [](void *, depz_source_info_t *info) {
    info->width = 2;
    info->height = 2;
    info->is_live = 1;
    return static_cast<depz_status>(DEPZ_OK);
  };
  vt.grab = [](void *, int32_t, depz_image_t *img, int64_t *pts) {
    img->data = px;
    img->width = img->height = 2;
    img->stride_bytes = 6;
    img->format = DEPZ_PIX_BGR8;
    *pts = 0;
    return static_cast<depz_status>(DEPZ_OK);
  };
  depz_source *s = nullptr;
  REQUIRE(depz_source_create_custom(c.ctx, &vt, &s) == DEPZ_OK);
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, nullptr, 0, nullptr, &p) == DEPZ_OK);
  depz_source_release(s);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  size_t n = 7;
  REQUIRE(depz_controls_count(p, DEPZ_SCOPE_CAMERA, nullptr, &n) == DEPZ_OK);
  CHECK(n == 0);
  CHECK(depz_control_set_number(p, DEPZ_SCOPE_CAMERA, nullptr, "gain", 20) == DEPZ_E_UNAVAILABLE);
  CHECK(last_message() == "this source has no camera controls to write (a program's frames)");
  depz_control_t g{};
  g.struct_size = sizeof g;
  REQUIRE(depz_control_get(p, DEPZ_SCOPE_CAMERA, nullptr, "gain", &g) == DEPZ_OK);
  CHECK(g.has_value == 0);
  char buf[8];
  size_t needed = 0;
  REQUIRE(depz_controls_reset(p, DEPZ_SCOPE_CAMERA, nullptr, buf, sizeof buf, &needed) == DEPZ_OK);
  CHECK(std::string(buf) == "[]");  // nothing to reset
  depz_pipeline_stop(p);
  depz_pipeline_release(p);
}

// ---- the log records (contracts/sdk/log_events.json, c_api.md section 7 "Logs") ----

namespace {

struct Records {
  std::mutex mu;
  std::vector<std::pair<std::string, int>> got;  // (logger, level)
  static void handler(void *user, depz_log_level level, const char *logger, const char *msg) {
    auto *r = static_cast<Records *>(user);
    REQUIRE(logger != nullptr);
    REQUIRE(msg != nullptr);
    std::lock_guard<std::mutex> lock(r->mu);
    r->got.emplace_back(logger, level);
  }
};

// The replay scenario of the contract with a context made from cfg.
void run_replay_scenario(const depz_config_t &cfg) {
  depz_context *ctx = nullptr;
  REQUIRE(depz_context_create(&cfg, &ctx) == DEPZ_OK);
  depz_source *s = replay(ctx, recording("tiny_stereo.mkv"));
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, nullptr, 0, nullptr, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  for (int i = 0; i < 3; i++) {
    depz_frame *f = nullptr;
    REQUIRE(depz_pipeline_get(p, 5000, &f) == DEPZ_OK);
    depz_frame_release(f);
  }
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_pipeline_release(p);
  depz_source_release(s);
  depz_context_release(ctx);
}

}  // namespace

TEST_CASE("log records: the replay scenario gives the contract's (logger, level), as the reference") {
  std::ifstream in(contracts() / "sdk" / "log_events.json");
  const json doc = json::parse(in);
  std::set<std::pair<std::string, int>> want;
  for (const auto &sc : doc["scenarios"])
    if (sc["name"] == "replay")
      for (const auto &r : sc["records"]) want.emplace(r[0].get<std::string>(), r[1].get<int>());
  REQUIRE(!want.empty());

  Records rec;
  depz_config_t cfg;
  depz_config_init(&cfg);
  cfg.log = Records::handler;
  cfg.log_user = &rec;
  cfg.log_level = DEPZ_LOG_DEBUG;
  run_replay_scenario(cfg);
  std::set<std::pair<std::string, int>> got;
  for (const auto &r : rec.got)
    if (r.second >= DEPZ_LOG_INFO) got.insert(r);
  CHECK(got == want);
  // every logger the library uses is one of the contract's
  std::set<std::string> loggers;
  for (const auto &e : doc["events"]) loggers.insert(e["logger"].get<std::string>());
  for (const auto &r : rec.got) CHECK(loggers.count(r.first) == 1);

  SUBCASE("log_level filters: at warning, none of the scenario's info records") {
    Records quiet;
    depz_config_t c2;
    depz_config_init(&c2);  // log_level: DEPZ_LOG_WARNING
    c2.log = Records::handler;
    c2.log_user = &quiet;
    run_replay_scenario(c2);
    CHECK(quiet.got.empty());
  }
  SUBCASE("no handler: silent, nothing breaks") {
    depz_config_t c3;
    depz_config_init(&c3);
    c3.log_level = DEPZ_LOG_DEBUG;
    run_replay_scenario(c3);
  }
}

TEST_CASE("log records: a file that holds no recording is logged once at creation; one that is not there is not") {
  struct Got {
    std::mutex mu;
    std::vector<std::tuple<std::string, int, std::string>> recs;  // (logger, level, message)
    static void handler(void *user, depz_log_level level, const char *logger, const char *msg) {
      auto *g = static_cast<Got *>(user);
      std::lock_guard<std::mutex> lock(g->mu);
      g->recs.emplace_back(logger, level, msg);
    }
  } got;
  depz_config_t cfg;
  depz_config_init(&cfg);
  cfg.log = Got::handler;
  cfg.log_user = &got;
  cfg.log_level = DEPZ_LOG_DEBUG;
  depz_context *ctx = nullptr;
  REQUIRE(depz_context_create(&cfg, &ctx) == DEPZ_OK);
  auto warnings = [&] {
    std::vector<std::tuple<std::string, int, std::string>> out;
    std::lock_guard<std::mutex> lock(got.mu);
    for (const auto &r : got.recs)
      if (std::get<1>(r) >= DEPZ_LOG_WARNING) out.push_back(r);
    got.recs.clear();
    return out;
  };
  // the reference's test_mkv_source_errors: not there - quiet; not Matroska - one error naming it
  const fs::path absent = temp("absent.mkv");
  depz_source *s = nullptr;
  REQUIRE(depz_source_create_recording(ctx, absent.string().c_str(), nullptr, &s) == DEPZ_OK);
  CHECK(warnings().empty());
  depz_source_release(s);
  const fs::path text = temp("text.mkv");
  {
    std::ofstream out(text, std::ios::binary);
    for (int i = 0; i < 50; i++) out << "this is a text file, renamed\n";
  }
  s = nullptr;
  REQUIRE(depz_source_create_recording(ctx, text.string().c_str(), nullptr, &s) == DEPZ_OK);
  const auto w = warnings();
  REQUIRE(w.size() == 1);
  CHECK(std::get<0>(w[0]) == "depz_camera_sdk.sources.mkv_source");
  CHECK(std::get<1>(w[0]) == DEPZ_LOG_ERROR);
  CHECK(std::get<2>(w[0]).find(text.string()) != std::string::npos);
  CHECK(std::get<2>(w[0]).find("metadata pre-load") != std::string::npos);
  CHECK(depz_source_open(s) == DEPZ_E_RECORDING_UNSUPPORTED);  // open() says why
  depz_source_release(s);
  // a recording: none
  s = replay(ctx, recording("tiny_stereo.mkv"));
  CHECK(warnings().empty());
  depz_source_release(s);
  fs::remove(text);
  depz_context_release(ctx);
}

// ---- The pipeline's metrics (the reference's MetricsCollector, through depz_pipeline_metrics) ----

namespace {

depz_pipeline_metrics_t metrics_of(depz_pipeline *p) {
  depz_pipeline_metrics_t m{};
  m.struct_size = sizeof m;
  REQUIRE(depz_pipeline_metrics(p, &m) == DEPZ_OK);
  return m;
}

bool same_metrics(const depz_pipeline_metrics_t &a, const depz_pipeline_metrics_t &b) {
  return a.camera_fps == b.camera_fps && a.inference_fps == b.inference_fps && a.camera_drops == b.camera_drops &&
         a.output_drops == b.output_drops && a.camera_drops_per_s == b.camera_drops_per_s &&
         a.output_drops_per_s == b.output_drops_per_s && a.decode_p50_us == b.decode_p50_us &&
         a.rectify_p50_us == b.rectify_p50_us && a.inference_p50_us == b.inference_p50_us &&
         a.inference_p95_us == b.inference_p95_us && a.postprocess_p50_us == b.postprocess_p50_us &&
         a.worker_loop_p50_us == b.worker_loop_p50_us && a.worker_loop_p95_us == b.worker_loop_p95_us &&
         a.inference_in_flight == b.inference_in_flight;
}

// A program's source that gives a frame every `period_ms` while `on`, else nothing (a stall:
// the grab waits its timeout and says so).
struct PacedSource {
  static inline std::atomic<bool> on{true};
  static inline std::atomic<int32_t> period_ms{10};
  static inline std::atomic<int64_t> pts{0};
  static inline unsigned char px[2 * 2 * 3] = {};

  static depz_source *make(depz_context *ctx) {
    on = true;
    pts = 0;
    depz_source_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.open = [](void *, depz_source_info_t *info) {
      info->width = 2;
      info->height = 2;
      info->is_live = 1;
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.grab = [](void *, int32_t timeout_ms, depz_image_t *img, int64_t *t) {
      if (!on.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(std::max<int32_t>(1, std::min<int32_t>(timeout_ms, 50))));
        return static_cast<depz_status>(DEPZ_E_TIMEOUT);
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(period_ms.load()));
      img->data = px;
      img->width = img->height = 2;
      img->stride_bytes = 6;
      img->format = DEPZ_PIX_BGR8;
      *t = pts.fetch_add(period_ms.load() * 1000);
      return static_cast<depz_status>(DEPZ_OK);
    };
    depz_source *s = nullptr;
    REQUIRE(depz_source_create_custom(ctx, &vt, &s) == DEPZ_OK);
    return s;
  }
};

// A stage that takes `ms` per frame (an engine's time).
depz_stage *slow_stage(int32_t ms) {
  static std::atomic<int32_t> stage_ms{0};
  stage_ms = ms;
  depz_stage_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.name = "slow";
  vt.streams = DEPZ_STREAM_DISPARITY;
  vt.process = [](void *, depz_frame *) {
    std::this_thread::sleep_for(std::chrono::milliseconds(stage_ms.load()));
    return static_cast<depz_status>(DEPZ_OK);
  };
  depz_stage *st = nullptr;
  REQUIRE(depz_stage_create(&vt, &st) == DEPZ_OK);
  return st;
}

// Takes frames as they come until `stop` (a consumer that keeps up).
struct Consumer {
  std::atomic<bool> stop{false};
  std::thread t;
  explicit Consumer(depz_pipeline *p) {
    t = std::thread([this, p] {
      while (!stop.load()) {
        depz_frame *f = nullptr;
        if (depz_pipeline_get(p, 50, &f) == DEPZ_OK) depz_frame_release(f);
      }
    });
  }
  ~Consumer() {
    stop = true;
    t.join();
  }
};

}  // namespace

TEST_CASE("metrics: a source that stalls (not paused) shows its rates falling to zero") {
  Context c;
  depz_source *s = PacedSource::make(c.ctx);
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.streams = DEPZ_STREAM_RAW;
  cfg.output_drop_policy = DEPZ_DROP_OLDEST;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, nullptr, 0, &cfg, &p) == DEPZ_OK);
  depz_source_release(s);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  {
    Consumer take(p);
    REQUIRE(reached([&] { return metrics_of(p).camera_fps > 20; }, 10000));
    const depz_pipeline_metrics_t live = metrics_of(p);
    CHECK(live.inference_fps > 0);  // every frame goes out (no stages)
    PacedSource::on = false;        // the source stops delivering; nobody paused it
    // not the last value for ever: both rates decay read by read (the reference's EWMA:
    // x 0.15 a window of 1/3 s without frames), far below a frame a second within a second
    CHECK(reached([&] {
      const depz_pipeline_metrics_t m = metrics_of(p);
      return m.camera_fps < 0.5 && m.inference_fps < 0.5;
    }, 10000));
    PacedSource::on = true;  // frames again: counted again
    CHECK(reached([&] { return metrics_of(p).camera_fps > 20; }, 10000));
  }
  depz_pipeline_stop(p);
  depz_pipeline_release(p);
}

TEST_CASE("metrics: output drops are counted; their rate follows recent drops and falls once they stop") {
  Context c;
  PacedSource::period_ms = 5;
  depz_source *s = PacedSource::make(c.ctx);
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.streams = DEPZ_STREAM_RAW;
  cfg.output_drop_policy = DEPZ_DROP_OLDEST;
  cfg.max_output_queue = 2;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, nullptr, 0, &cfg, &p) == DEPZ_OK);
  depz_source_release(s);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  // nobody takes the frames: the queue is full, the oldest go
  REQUIRE(reached([&] { return metrics_of(p).output_drops_per_s > 10; }, 10000));
  CHECK(metrics_of(p).output_drops > 0);
  {
    Consumer take(p);  // now every frame is taken: no more drops
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    const int64_t dropped = metrics_of(p).output_drops;
    CHECK(dropped > 0);
    CHECK(reached([&] { return metrics_of(p).output_drops_per_s < 0.5; }, 10000));  // the rate falls (decays)
    // the count stays: the rate's fall does not reset it (a loaded machine's
    // consumer may still lose a few frames before the rate has fallen)
    CHECK(metrics_of(p).output_drops >= dropped);
    CHECK(metrics_of(p).camera_fps > 50);          // frames still come
  }
  PacedSource::period_ms = 10;
  depz_pipeline_stop(p);
  depz_pipeline_release(p);
}

TEST_CASE("metrics: camera and inference rates apart; a paused replay's hold still, playing again starts from zero") {
  if (!DEPZ_TEST_WITH_PRIVATE) return;  // the stage's canvas is the closed part's rectification
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"), DEPZ_REPLAY_REALTIME, DEPZ_SWITCH_ON);
  REQUIRE(depz_source_replay_set_loop(s, 1) == DEPZ_OK);
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.streams = DEPZ_STREAM_RAW | DEPZ_STREAM_DISPARITY;
  cfg.output_drop_policy = DEPZ_DROP_OLDEST;
  cfg.max_output_queue = 1;
  depz_stage *st = slow_stage(300);  // slower than the recording's frames
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, &st, 1, &cfg, &p) == DEPZ_OK);
  depz_stage_release(st);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  // nobody takes the frames: the output queue drops; the source's drop-to-latest drops too
  REQUIRE(reached([&] {
    const depz_pipeline_metrics_t m = metrics_of(p);
    return m.output_drops > 0 && m.camera_drops > 0 && m.inference_p50_us > 0 && m.inference_fps > 0;
  }, 20000));
  // the camera's rate and the inference's are counted apart: the stage keeps up with fewer
  // frames. The rates are windowed: the first reading after the first drops may still be the
  // start's (a sanitizer build under ctest -j read camera_fps = inference_fps = 2.98 and no
  // drops per second there), so the snapshot checked is the one that shows the state, polled
  // for (the deadline is only how long a failure takes).
  depz_pipeline_metrics_t playing{};
  CHECK(reached([&] {
    playing = metrics_of(p);
    return playing.camera_fps > 0 && playing.inference_fps < playing.camera_fps * 0.8 &&
           playing.camera_drops_per_s > 0;
  }, 60000));
  CHECK(playing.camera_fps > 0);
  CHECK(playing.inference_fps < playing.camera_fps * 0.8);
  CHECK(playing.inference_p50_us >= 250000);
  CHECK(playing.camera_drops_per_s > 0);

  REQUIRE(depz_replay_pause(p) == DEPZ_OK);
  const depz_pipeline_metrics_t held = metrics_of(p);
  CHECK(held.camera_fps > 0);
  std::this_thread::sleep_for(std::chrono::milliseconds(2600));  // past the rate window: no decay
  CHECK(same_metrics(metrics_of(p), held));

  const auto resumed = std::chrono::steady_clock::now();
  REQUIRE(depz_replay_resume(p) == DEPZ_OK);
  const depz_pipeline_metrics_t fresh = metrics_of(p);
  const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - resumed);
  // a new play session: no number of the last one (the stage needs 300 ms for a timing or an
  // output drop, the recording two frames for a rate or a source drop)
  if (took.count() < 50) {
    CHECK(fresh.output_drops == 0);
    CHECK(fresh.output_drops_per_s == 0);
    CHECK(fresh.camera_drops == 0);
    CHECK(fresh.camera_drops_per_s == 0);
    CHECK(fresh.camera_fps == 0);
    CHECK(fresh.inference_fps == 0);
    CHECK(fresh.inference_p50_us == 0);
    CHECK(fresh.inference_p95_us == 0);
  }
  // and it counts again, from there
  CHECK(reached([&] {
    const depz_pipeline_metrics_t m = metrics_of(p);
    return m.camera_fps > 0 && m.inference_p50_us > 0;
  }, 20000));
  depz_pipeline_stop(p);
  depz_pipeline_release(p);
  depz_source_release(s);
}

TEST_CASE("metrics: a stage slower than the 2 s of a slow model: the rates never read 0 in between, as the reference's") {
  // The worker notes what a counting source (a replay, a camera) read when it looks: one
  // turn's frames at once. The rates are the reference's _RollingCounter (the numbers on the
  // same timelines: parity family metrics); between a slow stage's frames they decay,
  // they never read 0 (the Jetson's mnn run read camera_fps 0.00 at 20 fps).
  if (!DEPZ_TEST_WITH_PRIVATE) return;  // the stage's canvas is the closed part's rectification
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"), DEPZ_REPLAY_REALTIME, DEPZ_SWITCH_ON);
  REQUIRE(depz_source_replay_set_loop(s, 1) == DEPZ_OK);
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.streams = DEPZ_STREAM_RAW | DEPZ_STREAM_DISPARITY;
  cfg.output_drop_policy = DEPZ_DROP_OLDEST;
  cfg.max_output_queue = 1;
  depz_stage *st = slow_stage(2300);  // a model at 2.3 s a frame
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, &st, 1, &cfg, &p) == DEPZ_OK);
  depz_stage_release(st);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  std::this_thread::sleep_for(std::chrono::milliseconds(5000));  // two turns: past the window
  for (int i = 0; i < 8; i++) {  // across a whole turn of the stage
    const depz_pipeline_metrics_t m = metrics_of(p);
    CHECK(m.camera_fps > 0);
    CHECK(m.inference_fps > 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
  }
  depz_pipeline_stop(p);
  depz_pipeline_release(p);
  depz_source_release(s);
}

TEST_CASE("metrics of a pipeline without stages: no inference timing; the worker's loop includes the wait for a frame") {
  // The reference's definitions (pipeline.py _worker_loop_inner): inference_p50 times the stages,
  // from their submit to done, and nothing without stages; worker_loop runs from before grab()
  // to the frame's end, so a paced replay's loop is about its frame period.
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_mono.mkv"), DEPZ_REPLAY_REALTIME, DEPZ_SWITCH_ON);
  REQUIRE(depz_source_replay_set_loop(s, 1) == DEPZ_OK);
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.streams = DEPZ_STREAM_RAW;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, nullptr, 0, &cfg, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  {
    Consumer take(p);
    REQUIRE(reached([&] { return metrics_of(p).camera_fps > 0 && metrics_of(p).worker_loop_p50_us > 0; }, 20000));
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    const depz_pipeline_metrics_t m = metrics_of(p);
    CHECK(m.inference_p50_us == 0);
    CHECK(m.inference_p95_us == 0);
    CHECK(m.inference_fps > 0);  // every frame is the pipeline's output
    REQUIRE(m.camera_fps > 0);
    // the loop waits for the next frame: about the frame period (1 / camera_fps), far more than
    // the work on a frame of this size
    const double period_us = 1e6 / m.camera_fps;
    CHECK(static_cast<double>(m.worker_loop_p50_us) > 0.5 * period_us);
    CHECK(m.worker_loop_p50_us > 4 * m.decode_p50_us);
  }
  depz_pipeline_stop(p);
  depz_pipeline_release(p);
  depz_source_release(s);
}

TEST_CASE("metrics: camera_fps counts from the start, the rate the frames arrive at") {
  // A pipeline made a while before it starts and read once: camera_fps and inference_fps are
  // the rates the source hands frames over and the pipeline puts them out at since the start,
  // not the frames divided by the time since the pipeline was made (a Pi 4 read 7.5 for 16.6
  // received). The reference's start() resets its MetricsCollector.
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_mono.mkv"), DEPZ_REPLAY_REALTIME, DEPZ_SWITCH_ON);
  REQUIRE(depz_source_replay_set_loop(s, 1) == DEPZ_OK);
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.streams = DEPZ_STREAM_RAW;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, nullptr, 0, &cfg, &p) == DEPZ_OK);
  depz_source_release(s);
  std::this_thread::sleep_for(std::chrono::milliseconds(2000));  // made, not started
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  const auto t0 = std::chrono::steady_clock::now();
  int64_t got = 0;
  while (std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(4000)) {
    depz_frame *f = nullptr;
    if (depz_pipeline_get(p, 200, &f) == DEPZ_OK) {
      got++;
      depz_frame_release(f);
    }
  }
  const depz_pipeline_metrics_t m = metrics_of(p);  // the first read
  const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  for (depz_frame *f = nullptr; depz_pipeline_get(p, 0, &f) == DEPZ_OK; f = nullptr) {
    got++;  // put out before the read, still queued
    depz_frame_release(f);
  }
  depz_pipeline_stop(p);
  depz_pipeline_release(p);
  // Against what the source handed over since the start, whatever the machine's load: the frames
  // received, those dropped for a slow consumer (output_drops) or a slow worker (camera_drops) -
  // not the consumer's own rate, which a loaded machine lowers. The old denominator (2 s more
  // than the run) reads about 4 / 6 of it.
  const double put_out = static_cast<double>(got + m.output_drops) / elapsed;
  const double handed_over = static_cast<double>(got + m.output_drops + m.camera_drops) / elapsed;
  REQUIRE(got > 0);
  CAPTURE(got);
  CAPTURE(m.camera_fps);
  CAPTURE(m.camera_drops);
  CAPTURE(m.output_drops);
  CHECK(std::abs(m.camera_fps - handed_over) <= 0.1 * handed_over);
  CHECK(std::abs(m.inference_fps - put_out) <= 0.1 * put_out);
  // the reference's worker_loop runs from before grab(): at least about the frame interval (the
  // wait for the frame, or the work when the worker falls behind, is in it)
  CHECK(static_cast<double>(m.worker_loop_p50_us) > 0.5 * 1e6 / m.camera_fps);
}

TEST_CASE("metrics of a depth pipeline: the rectify latency of every frame, beside the stage's own") {
  // The reference's rectify_p50 (pipeline.py: add_latency("rectify") around _canvas_remap) is
  // noted for every frame, with stages or without; the depth stage's frames were missing it
  // (0). The remap alone: far less than the stage's matcher on the same canvas.
  if (!DEPZ_TEST_WITH_PRIVATE) return;  // the rectification and the matchers are the closed part's
  Context c;
  depz_inference *inf = nullptr;
  REQUIRE(depz_inference_create(c.ctx, "sgbm", "360x640", nullptr, 640, 360, nullptr, nullptr, &inf) == DEPZ_OK);
  depz_stage *depth = nullptr;
  REQUIRE(depz_depth_stage_create(inf, &depth) == DEPZ_OK);
  depz_inference_release(inf);
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"));
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.output_drop_policy = DEPZ_DROP_BLOCK;
  cfg.streams = DEPZ_STREAM_DISPARITY;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, &depth, 1, &cfg, &p) == DEPZ_OK);
  depz_stage_release(depth);
  depz_source_release(s);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  int frames = 0;
  depz_frame *f = nullptr;
  while (depz_pipeline_get(p, 20000, &f) == DEPZ_OK) {
    frames++;
    depz_frame_release(f);
  }
  REQUIRE(frames > 0);
  const depz_pipeline_metrics_t m = metrics_of(p);
  CHECK(m.rectify_p50_us > 0);
  CHECK(m.decode_p50_us > 0);
  CHECK(m.inference_p50_us > 0);
  CHECK(m.inference_p50_us > m.rectify_p50_us);  // sgbm on the canvas vs. its remap
  // the stage's finish (the valid region, depth, filters): timed apart, as the reference's
  // pre-completed future of a synchronous model is finished by _drain_completed
  CHECK(m.postprocess_p50_us > 0);
  depz_pipeline_stop(p);
  depz_pipeline_release(p);
}

TEST_CASE("a paced replay that loops gives a consumer that keeps up every frame of each pass") {
  // The loop's wrap emptied the slot that held the pass's last frame an instant after it was
  // put there: one frame lost per pass and counted nowhere (a 6-frame clip: a sixth of the
  // packets; camera_fps above the packet rate with no drop). The reference's worker takes it.
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_mono.mkv"), DEPZ_REPLAY_REALTIME, DEPZ_SWITCH_ON);
  REQUIRE(depz_source_replay_set_loop(s, 1) == DEPZ_OK);
  REQUIRE(depz_source_open(s) == DEPZ_OK);
  const int64_t last = replay_info(s).frame_count - 1;  // the clip's last frame
  REQUIRE(last > 0);
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.streams = DEPZ_STREAM_RAW;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, nullptr, 0, &cfg, &p) == DEPZ_OK);
  depz_source_release(s);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  std::vector<int64_t> seen;
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(3000);
  while (std::chrono::steady_clock::now() < end) {
    depz_frame *f = nullptr;
    if (depz_pipeline_get(p, 200, &f) != DEPZ_OK) continue;
    depz_frame_info_t fi{};
    fi.struct_size = sizeof fi;
    REQUIRE(depz_frame_info(f, &fi) == DEPZ_OK);
    seen.push_back(fi.source_frame_index);
    depz_frame_release(f);
  }
  depz_pipeline_stop(p);
  depz_pipeline_release(p);
  REQUIRE(seen.size() > 12);
  int wraps = 0, lost_last = 0;
  for (size_t k = 1; k < seen.size(); k++) {
    if (seen[k] >= seen[k - 1]) continue;
    wraps++;
    if (seen[k - 1] != last) lost_last++;  // the pass ended before its last frame
  }
  CAPTURE(seen.size());
  REQUIRE(wraps >= 3);
  // (a loaded machine may still miss one now and then: the next pass's first frame follows at once)
  CHECK(lost_last * 3 <= wraps);
}

// ---- a live camera recorded across a reopen (Pipeline.reset_camera_source, Windows' retry) ----
// A stand-in camera (the source's stand_in seam: a stream of fixed YUYV frames released one
// by one, fixed clocks) recorded by the pipeline; its capture is closed and opened again
// mid-recording, as the reset does (depz_source_close + depz_source_open: a new
// capture object). The reference's CameraSource keeps its fan-out, pts_us and counters
// across a reopen: every frame of both streams is in the file, pts_us goes on from the
// same origin, and the stats count the frames of both.
namespace {

struct LiveGate {
  std::mutex mu;
  std::condition_variable cv;
  std::vector<std::pair<int64_t, int64_t>> frames;  // (kernel time, arrival), ns
  int released = -1;
  size_t next = 0;
  std::atomic<int64_t> now_ns{0};
  int opens = 0;
  std::string domain = "linux_monotonic";  // the stream's clock_domain()
  void release(int k) {
    std::lock_guard<std::mutex> lock(mu);
    released = k;
    cv.notify_all();
  }
};

class LiveStream final : public depz::platform::CaptureStream {
 public:
  explicit LiveStream(std::shared_ptr<LiveGate> g) : g_(std::move(g)) {}
  std::optional<depz::platform::StreamFrame> next(int32_t timeout_ms) override {
    std::unique_lock<std::mutex> lock(g_->mu);
    if (!g_->cv.wait_for(lock, std::chrono::milliseconds(timeout_ms), [&] {
          return g_->next < g_->frames.size() && static_cast<int>(g_->next) <= g_->released;
        }))
      return std::nullopt;
    const auto [ts, arrival] = g_->frames[g_->next++];
    g_->now_ns = arrival;
    depz::platform::StreamFrame f;
    f.payload = std::string(8 * 2 * 2, '\x80');  // YUYV, both eyes 4 x 2
    f.ts_ns = ts;
    return f;
  }
  void close() override {}
  int32_t width() const noexcept override { return 8; }
  int32_t height() const noexcept override { return 2; }
  std::string fourcc() const override { return "YUYV"; }
  const char *clock_domain() const noexcept override { return g_->domain.c_str(); }

 private:
  std::shared_ptr<LiveGate> g_;
};

}  // namespace

TEST_CASE("a live camera's recording goes on across a reopen of its capture: every frame, pts_us, the counters") {
  auto gate = std::make_shared<LiveGate>();
  const int64_t t0 = 1'000'000'000'000;
  for (int k = 0; k < 3; k++) gate->frames.emplace_back(t0 + k * 33'000'000, t0 + k * 33'000'000 + 5'000'000);
  const int64_t t1 = t0 + 2'000'000'000;  // the second stream: 2 s later
  for (int k = 0; k < 3; k++) gate->frames.emplace_back(t1 + k * 33'000'000, t1 + k * 33'000'000 + 5'000'000);
  gate->now_ns = t0;

  depz_config_t cfg;
  depz_config_init(&cfg);
  cfg.correction_store = DEPZ_SWITCH_OFF;
  cfg.calibration_web = "";
  cfg.recalibration = DEPZ_RECAL_OFF;
  depz_context *ctx = nullptr;
  REQUIRE(depz_context_create(&cfg, &ctx) == DEPZ_OK);
  auto camera = depz::detail::Ref<depz_camera>::adopt(new depz_camera());
  camera->ctx = depz::detail::Ref<depz_context>::share(ctx);
  camera->serial = "CFAB12CD34";
  camera->name = "DEPZ Varius stand-in";
  camera->camera_family = "varius";
  camera->os_id = "/dev/video-depz-stand-in";
  camera->spec = depz::cameras::spec_by_camera_family("varius");
  REQUIRE(camera->spec != nullptr);
  depz_source *src = nullptr;
  REQUIRE(depz_source_create_camera(camera.get(), nullptr, 0, 0, &src) == DEPZ_OK);
  src->stand_in = [gate](depz::sources::CaptureOptions &o) {
    o.open_stream = [gate](const depz::platform::StreamRequest &) -> std::unique_ptr<depz::platform::CaptureStream> {
      std::lock_guard<std::mutex> lock(gate->mu);
      gate->opens++;
      return std::make_unique<LiveStream>(gate);
    };
    o.camera_clock = false;
    o.host_clock_ns = [gate] { return gate->now_ns.load(); };
    o.utc_offset_ns = [] { return int64_t{1'700'000'000'000'000'000}; };
  };
  // CameraSource(exposure_poll_s=...): kept by the source for its every open; below 0 refused
  CHECK(src->exposure_poll_ns == 1000000000);  // the reference's default, 1 s
  CHECK(depz_source_set_exposure_poll_ns(src, -1) == DEPZ_E_INVALID_ARGUMENT);
  REQUIRE(depz_source_set_exposure_poll_ns(src, 0) == DEPZ_OK);
  CHECK(src->exposure_poll_ns == 0);
  REQUIRE(depz_source_set_exposure_poll_ns(src, 250000000) == DEPZ_OK);

  depz_pipeline_config_t pc;
  depz_pipeline_config_init(&pc);
  pc.output_drop_policy = DEPZ_DROP_OLDEST;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, nullptr, 0, &pc, &p) == DEPZ_OK);
  p->recorder_options = [](depz::recording::RecorderOptions &o) {
    auto tick = std::make_shared<std::atomic<int64_t>>(0);
    o.monotonic = [tick] { return static_cast<double>(tick->fetch_add(10) + 10); };  // stats at every frame
  };
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  CHECK(depz_source_set_exposure_poll_ns(src, 0) == DEPZ_E_INVALID_STATE);  // open
  {
    std::lock_guard<std::mutex> lock(src->capture_mu);
    REQUIRE(src->capture);
    CHECK(src->capture->options().exposure_poll_ns == 250000000);  // what the open gave its capture
  }
  const fs::path out = fs::temp_directory_path() / ("depz-abi-live-reopen-" + std::to_string(::getpid()) + ".mkv");
  REQUIRE(depz_recording_start(p, out.string().c_str(), nullptr) == DEPZ_OK);

  auto written = [&](int64_t n) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (std::chrono::steady_clock::now() < until) {
      depz_recording_status_t s{};
      s.struct_size = sizeof s;
      if (depz_recording_status(p, &s) == DEPZ_OK && s.frames_written >= n) return s.frames_written;
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return int64_t{-1};
  };
  for (int k = 0; k < 3; k++) {
    gate->release(k);
    REQUIRE(written(k + 1) == k + 1);
  }
  // the reset: the source closed and opened again while the pipeline runs and records
  REQUIRE(depz_source_close(src) == DEPZ_OK);
  REQUIRE(depz_source_open(src) == DEPZ_OK);
  {
    std::lock_guard<std::mutex> lock(gate->mu);
    CHECK(gate->opens == 2);
  }
  for (int k = 3; k < 6; k++) {
    gate->release(k);
    REQUIRE(written(k + 1) == k + 1);
  }
  depz_recording_result_t res{};
  res.struct_size = sizeof res;
  REQUIRE(depz_recording_stop(p, &res) == DEPZ_OK);
  CHECK(res.has_error == 0);
  CHECK(res.frames == 6);
  CHECK(res.width == 8);
  CHECK(res.height == 2);
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_pipeline_release(p);

  depz_source *r = replay(ctx, out.string());
  REQUIRE(depz_source_open(r) == DEPZ_OK);
  std::vector<int64_t> pts;
  while (true) {
    depz_frame *f = nullptr;
    const depz_status st = depz_source_grab(r, 1000, &f);
    if (st == DEPZ_E_END_OF_STREAM) break;
    REQUIRE(st == DEPZ_OK);
    depz_frame_info_t fi{};
    fi.struct_size = sizeof fi;
    REQUIRE(depz_frame_info(f, &fi) == DEPZ_OK);
    pts.push_back(fi.pts_us);
    depz_frame_release(f);
  }
  // pts_us from the first stream's first frame on, the reopen's gap kept (ms: Matroska's)
  const std::vector<int64_t> want = {0, 33'000, 66'000, 2'000'000, 2'033'000, 2'066'000};
  CHECK(pts == want);
  const json tracks = json::parse(text(depz_source_recording_tracks_json, r));
  REQUIRE(tracks.contains("stats"));
  const json &last = tracks["stats"].back()[1];
  // both streams' frames after the first (the base is taken at the first frame, as the
  // reference's): 5, not the 2 a count that started again at the reopen would give
  CHECK(last["frames_captured"] == 5);
  CHECK(last["packets_without_time"] == 0);
  depz_source_release(r);
  depz_source_release(src);
  depz_context_release(ctx);
  std::error_code ec;
  fs::remove(out, ec);
}

// The source info's clock_domain, and so a live recording's CLOCK_DOMAIN tag, is the capture
// backend's (Python: SourceInfo.clock_domain = PlatformBackend.clock_domain: macos_avfoundation,
// windows_dshow), not the timing's host clock (TIMING_CLOCK_DOMAIN: macos_mach, windows_qpc).
// A stand-in stream with another domain than this host's clock, so Linux catches it too.
TEST_CASE("a live camera's source info and recording say the capture backend's clock_domain") {
  auto gate = std::make_shared<LiveGate>();
  gate->domain = "macos_avfoundation";
  const int64_t t0 = 1'000'000'000'000;
  for (int k = 0; k < 2; k++) gate->frames.emplace_back(t0 + k * 33'000'000, t0 + k * 33'000'000 + 5'000'000);
  gate->now_ns = t0;

  depz_config_t cfg;
  depz_config_init(&cfg);
  cfg.correction_store = DEPZ_SWITCH_OFF;
  cfg.calibration_web = "";
  cfg.recalibration = DEPZ_RECAL_OFF;
  depz_context *ctx = nullptr;
  REQUIRE(depz_context_create(&cfg, &ctx) == DEPZ_OK);
  auto camera = depz::detail::Ref<depz_camera>::adopt(new depz_camera());
  camera->ctx = depz::detail::Ref<depz_context>::share(ctx);
  camera->serial = "CFAB12CD34";
  camera->name = "DEPZ Varius stand-in";
  camera->camera_family = "varius";
  camera->os_id = "/dev/video-depz-stand-in";
  camera->spec = depz::cameras::spec_by_camera_family("varius");
  REQUIRE(camera->spec != nullptr);
  depz_source *src = nullptr;
  REQUIRE(depz_source_create_camera(camera.get(), nullptr, 0, 0, &src) == DEPZ_OK);
  src->stand_in = [gate](depz::sources::CaptureOptions &o) {
    o.open_stream = [gate](const depz::platform::StreamRequest &) -> std::unique_ptr<depz::platform::CaptureStream> {
      return std::make_unique<LiveStream>(gate);
    };
    o.camera_clock = false;
    o.host_clock_ns = [gate] { return gate->now_ns.load(); };
    o.utc_offset_ns = [] { return int64_t{1'700'000'000'000'000'000}; };
  };

  depz_pipeline_config_t pc;
  depz_pipeline_config_init(&pc);
  pc.output_drop_policy = DEPZ_DROP_OLDEST;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, nullptr, 0, &pc, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  depz_source_info_t info{};
  info.struct_size = sizeof info;
  REQUIRE(depz_source_info(src, &info) == DEPZ_OK);
  CHECK(std::string(info.clock_domain) == "macos_avfoundation");
  const fs::path out = fs::temp_directory_path() / ("depz-abi-live-domain-" + std::to_string(::getpid()) + ".mkv");
  REQUIRE(depz_recording_start(p, out.string().c_str(), nullptr) == DEPZ_OK);
  for (int k = 0; k < 2; k++) {
    gate->release(k);
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (std::chrono::steady_clock::now() < until) {
      depz_recording_status_t s{};
      s.struct_size = sizeof s;
      if (depz_recording_status(p, &s) == DEPZ_OK && s.frames_written >= k + 1) break;
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
  }
  depz_recording_result_t res{};
  res.struct_size = sizeof res;
  REQUIRE(depz_recording_stop(p, &res) == DEPZ_OK);
  CHECK(res.frames == 2);
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_pipeline_release(p);

  depz_source *r = replay(ctx, out.string());
  REQUIRE(depz_source_open(r) == DEPZ_OK);
  depz_source_info_t rinfo{};
  rinfo.struct_size = sizeof rinfo;
  REQUIRE(depz_source_info(r, &rinfo) == DEPZ_OK);
  CHECK(std::string(rinfo.clock_domain) == "macos_avfoundation");  // the file's CLOCK_DOMAIN tag
  depz_source_release(r);
  depz_source_release(src);
  depz_context_release(ctx);
  std::error_code ec;
  fs::remove(out, ec);
}

// A photo from a live camera, as the viewer's snapshot takes it (trigger_snapshot:
// request_photo; then recording.capture_still): photo mode on a stand-in camera (the source's
// stand_in seam; the live vectors' camera, stream and controls), previews until the request,
// the photo (is_snapshot) from wait_photo, then a still of exactly one frame, a file that
// replays as one frame of the camera's size, with the start calibration packet and the camera
// controls snapshot of any recording. Before
// the live source this was DEPZ_E_NOT_IMPLEMENTED ("recording a live camera comes with its
// source": the Pi 5 lane's snapshot).
namespace {

std::string base64_decode(const std::string &in) {
  static const std::string abc = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  uint32_t acc = 0;
  int bits = 0;
  for (const char ch : in) {
    const size_t v = abc.find(ch);
    if (v == std::string::npos) continue;  // '=' and line breaks
    acc = (acc << 6) | static_cast<uint32_t>(v);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out.push_back(static_cast<char>((acc >> bits) & 0xFF));
    }
  }
  return out;
}

// The live vectors' camera stream (contracts/recording/live/vectors.json: MJPEG stereo frames
// of the stand-in camera), handed out one by one as the gate releases them; frame k is the
// vectors' frame k modulo their count.
class PhotoStream final : public depz::platform::CaptureStream {
 public:
  PhotoStream(std::shared_ptr<LiveGate> g, std::shared_ptr<const std::vector<std::string>> payloads, int32_t w,
              int32_t h)
      : g_(std::move(g)), payloads_(std::move(payloads)), w_(w), h_(h) {}
  std::optional<depz::platform::StreamFrame> next(int32_t timeout_ms) override {
    std::unique_lock<std::mutex> lock(g_->mu);
    if (!g_->cv.wait_for(lock, std::chrono::milliseconds(timeout_ms), [&] {
          return g_->next < g_->frames.size() && static_cast<int>(g_->next) <= g_->released;
        }))
      return std::nullopt;
    const size_t k = g_->next++;
    const auto [ts, arrival] = g_->frames[k];
    g_->now_ns = arrival;
    depz::platform::StreamFrame f;
    f.payload = (*payloads_)[k % payloads_->size()];
    f.ts_ns = ts;
    return f;
  }
  void close() override {}
  int32_t width() const noexcept override { return w_; }
  int32_t height() const noexcept override { return h_; }
  std::string fourcc() const override { return "MJPG"; }
  const char *clock_domain() const noexcept override { return g_->domain.c_str(); }

 private:
  std::shared_ptr<LiveGate> g_;
  std::shared_ptr<const std::vector<std::string>> payloads_;
  int32_t w_, h_;
};

// The stand-in camera's control handle: a fixed table, as a camera's UVC controls read.
class PhotoControls final : public depz::platform::CameraControls {
 public:
  explicit PhotoControls(const json &values) {
    for (auto it = values.begin(); it != values.end(); ++it) values_.emplace_back(it.key(), it.value().get<int64_t>());
  }
  std::optional<int64_t> get(const std::string &name) override {
    std::lock_guard<std::mutex> lock(mu_);
    for (const auto &[n, v] : values_)
      if (n == name) return v;
    return std::nullopt;
  }
  bool set(const std::string &name, int64_t value) override {
    std::lock_guard<std::mutex> lock(mu_);
    for (auto &[n, v] : values_)
      if (n == name) {
        v = value;
        return true;
      }
    return false;
  }
  void close() override {}

 private:
  std::mutex mu_;
  std::vector<std::pair<std::string, int64_t>> values_;
};

}  // namespace

TEST_CASE("a live camera's photo: previews, the requested photo, and its still of one frame") {
  if (!DEPZ_TEST_WITH_PRIVATE) return;  // the calibration and the rectification are the closed part's
  // the live vectors' stand-in camera: its base calibration, its stream, its controls
  std::ifstream vf(contracts() / "recording" / "live" / "vectors.json");
  REQUIRE(vf.good());
  const json v = json::parse(vf);
  const json &vcam = v.at("camera");
  const json &vst = v.at("stream");
  auto payloads = std::make_shared<std::vector<std::string>>();
  for (const json &f : vst.at("frames")) payloads->push_back(base64_decode(f.at("payload_base64").get<std::string>()));
  REQUIRE_FALSE(payloads->empty());
  const int32_t w = vst.at("width").get<int32_t>(), h = vst.at("height").get<int32_t>();
  json controls = json::object();
  for (const json &cs : v.at("cases"))
    if (cs.contains("controls") && cs.at("controls").is_object() && !cs.at("controls").empty()) {
      controls = cs.at("controls");
      break;
    }
  REQUIRE_FALSE(controls.empty());

  auto gate = std::make_shared<LiveGate>();
  const int64_t t0 = 1'000'000'000'000;
  for (int k = 0; k < 12; k++) gate->frames.emplace_back(t0 + k * 33'000'000, t0 + k * 33'000'000 + 5'000'000);
  gate->now_ns = t0;

  depz_config_t cfg;
  depz_config_init(&cfg);
  cfg.correction_store = DEPZ_SWITCH_OFF;
  cfg.calibration_web = "";
  cfg.recalibration = DEPZ_RECAL_OFF;
  depz_context *ctx = nullptr;
  REQUIRE(depz_context_create(&cfg, &ctx) == DEPZ_OK);
  depz_calibration *base = nullptr;
  REQUIRE(depz_calibration_from_json(vcam.at("base_calibration").dump().c_str(), &base) == DEPZ_OK);
  auto camera = depz::detail::Ref<depz_camera>::adopt(new depz_camera());
  camera->ctx = depz::detail::Ref<depz_context>::share(ctx);
  camera->serial = vcam.at("serial").get<std::string>();
  camera->name = vcam.at("name").get<std::string>();
  camera->camera_family = vcam.at("camera_family").get<std::string>();
  camera->os_id = vcam.at("os_id").get<std::string>();
  camera->spec = depz::cameras::spec_by_camera_family(camera->camera_family);
  REQUIRE(camera->spec != nullptr);
  camera->base = depz::detail::Ref<depz_calibration>::share(base);
  depz_calibration_release(base);
  depz_source *src = nullptr;
  REQUIRE(depz_source_create_camera(camera.get(), nullptr, 0, 0, &src) == DEPZ_OK);
  src->stand_in = [gate, payloads, w, h](depz::sources::CaptureOptions &o) {
    o.open_stream = [gate, payloads, w, h](
                        const depz::platform::StreamRequest &) -> std::unique_ptr<depz::platform::CaptureStream> {
      return std::make_unique<PhotoStream>(gate, payloads, w, h);
    };
    o.camera_clock = false;
    o.host_clock_ns = [gate] { return gate->now_ns.load(); };
    o.utc_offset_ns = [] { return int64_t{1'700'000'000'000'000'000}; };
  };
  src->stand_in_controls = std::make_shared<PhotoControls>(controls);

  struct Probe {
    std::atomic<int> processed{0};
  } probe;
  depz_stage_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.name = "probe";
  vt.streams = DEPZ_STREAM_RECTIFIED;
  vt.user = &probe;
  vt.prepare = [](void *, const depz_stage_geometry_t *) { return static_cast<depz_status>(DEPZ_OK); };
  vt.process = [](void *u, depz_frame *) {
    static_cast<Probe *>(u)->processed++;
    return static_cast<depz_status>(DEPZ_OK);
  };
  depz_stage *stage = nullptr;
  REQUIRE(depz_stage_create(&vt, &stage) == DEPZ_OK);

  depz_pipeline_config_t pc;
  depz_pipeline_config_init(&pc);
  pc.streams = DEPZ_STREAM_RECTIFIED;
  pc.output_drop_policy = DEPZ_DROP_OLDEST;
  pc.photo_mode = DEPZ_SWITCH_ON;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, &stage, 1, &pc, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  auto snapshot = [](depz_frame *fr) {
    depz_frame_info_t fi{};
    fi.struct_size = sizeof fi;
    return depz_frame_info(fr, &fi) == DEPZ_OK ? fi.is_snapshot : -1;
  };

  // previews: the stage does not run
  for (int k = 0; k < 2; k++) {
    gate->release(k);
    depz_frame *f = nullptr;
    REQUIRE(depz_pipeline_get(p, 5000, &f) == DEPZ_OK);
    CHECK(snapshot(f) == 0);
    depz_frame_release(f);
  }
  CHECK(probe.processed == 0);
  // the request, then the next frame is the photo
  REQUIRE(depz_pipeline_request_photo(p) == DEPZ_OK);
  gate->release(2);
  depz_frame *photo = nullptr;
  REQUIRE(depz_pipeline_wait_photo(p, 5000, &photo) == DEPZ_OK);
  CHECK(snapshot(photo) == 1);
  depz_frame_release(photo);
  CHECK(probe.processed == 1);

  // the still: the frames keep coming (another thread, as a camera's) while it waits for one
  std::atomic<bool> done{false};
  std::thread feeder([&] {
    for (int k = 3; k < 12 && !done; k++) {
      std::this_thread::sleep_for(std::chrono::milliseconds(30));
      gate->release(k);
    }
  });
  const fs::path out = fs::temp_directory_path() / ("depz-abi-live-photo-" + std::to_string(::getpid()) + ".mkv");
  depz_recording_result_t res{};
  res.struct_size = sizeof res;
  const depz_status st = depz_recording_capture_still(p, out.string().c_str(), 5000, &res);
  done = true;
  feeder.join();
  REQUIRE(st == DEPZ_OK);
  CHECK(res.has_error == 0);
  CHECK(res.frames == 1);
  CHECK(res.width == w);
  CHECK(res.height == h);
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_pipeline_release(p);
  depz_stage_release(stage);

  depz_source *r = replay(ctx, out.string());
  REQUIRE(depz_source_open(r) == DEPZ_OK);
  int frames = 0;
  while (true) {
    depz_frame *f = nullptr;
    const depz_status g = depz_source_grab(r, 1000, &f);
    if (g == DEPZ_E_END_OF_STREAM) break;
    REQUIRE(g == DEPZ_OK);
    frames++;
    depz_frame_release(f);
  }
  CHECK(frames == 1);
  // a still is a recording like any: the calibration packet of its start and the camera's
  // controls snapshot are in the file
  const json tracks = json::parse(text(depz_source_recording_tracks_json, r));
  CAPTURE(tracks.dump().substr(0, 600));
  REQUIRE(tracks.contains("calibration"));
  REQUIRE_FALSE(tracks["calibration"].empty());
  CHECK(tracks["calibration"][0][1]["cause"] == "start");
  REQUIRE(tracks.contains("camera_controls"));
  CHECK_FALSE(tracks["camera_controls"].empty());
  depz_source_release(r);
  depz_source_release(src);
  depz_context_release(ctx);
  std::error_code ec;
  fs::remove(out, ec);
}
