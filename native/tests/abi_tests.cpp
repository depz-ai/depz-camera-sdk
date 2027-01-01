// SPDX-License-Identifier: Apache-2.0
//
// The C ABI of the skeleton (contracts/sdk/c_api.md): versions, status codes,
// the last error, struct_size, reference counts and lifetimes, extensions,
// the stubs ("not implemented") and the closed entry points (unavailable in a
// build without the closed part).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <depz/depz.hpp>

#include "test_camera.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <clocale>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <fstream>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <regex>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>


#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// The MSVC runtime has no setenv / unsetenv: _putenv_s (an empty value removes the variable).
static int setenv(const char *name, const char *value, int) { return _putenv_s(name, value); }
static int unsetenv(const char *name) { return _putenv_s(name, ""); }
#endif
#if defined(__linux__)
#include <fcntl.h>
#include <unistd.h>
#endif

namespace {

depz_error_t last_error() {
  depz_error_t e{};
  e.struct_size = sizeof e;
  REQUIRE(depz_last_error(&e) == DEPZ_OK);
  return e;
}

std::string last_details() {
  size_t needed = 0;
  CHECK(depz_last_error_details(nullptr, 0, &needed) == DEPZ_E_INVALID_ARGUMENT);
  std::string buf(needed, '\0');
  REQUIRE(depz_last_error_details(&buf[0], buf.size(), &needed) == DEPZ_OK);
  return buf.c_str();
}

// The tests' context: the calibration web and this computer's copies off, as the reference's tests run
// (the repository's conftest.py sets DEPZ_CALIBRATION_WEB=off unless DEPZ_TESTS_MAY_STORE=1): a
// stand-in camera with a real camera's name must never reach the site. (Behind it, for every
// other context: ctest's DEPZ_TEST_LOOPBACK_ONLY=1, CMakeLists.txt; the guard test below.)
struct Context {
  depz_context *ctx = nullptr;
  Context() {
    depz_config_t cfg;
    depz_config_init(&cfg);
    const char *may = std::getenv("DEPZ_TESTS_MAY_STORE");
    if (may == nullptr || std::string(may) != "1") cfg.calibration_web = cfg.calibration_cache = cfg.correction_local_copy = DEPZ_SWITCH_OFF;
    REQUIRE(depz_context_create(&cfg, &ctx) == DEPZ_OK);
  }
  ~Context() { depz_context_release(ctx); }
};

// The guard of the rule (the reference's conftest.py): every test runs with the site off -
// DEPZ_CALIBRATION_WEB=off in its environment, which depz_config_from_env turns into no web
// (calibration_web off), and DEPZ_TEST_LOOPBACK_ONLY=1 - unless the tree was configured with
// DEPZ_TESTS_MAY_STORE=1 (a run meant to reach the site).
TEST_CASE("tests reach no site: the calibration web is off in every test's environment") {
  const char *may = std::getenv("DEPZ_TESTS_MAY_STORE");
  if (may != nullptr && std::string(may) == "1") {
    MESSAGE("skipped: DEPZ_TESTS_MAY_STORE=1 (a run meant to reach the site)");
    return;
  }
  const char *api = std::getenv("DEPZ_CALIBRATION_WEB");
  const char *loop = std::getenv("DEPZ_TEST_LOOPBACK_ONLY");
  INFO("run the tests through ctest: CMakeLists.txt gives every test these two variables");
  REQUIRE(api != nullptr);
  CHECK(std::string(api) == "off");
  REQUIRE(loop != nullptr);
  CHECK(std::string(loop) == "1");
  depz_config_t cfg;
  depz_config_init(&cfg);
  REQUIRE(depz_config_from_env(&cfg) == DEPZ_OK);
  CHECK(cfg.calibration_web == DEPZ_SWITCH_OFF);        // never ask the web
  CHECK(cfg.calibration_cache == DEPZ_SWITCH_OFF);      // and nothing kept in the user's data folder
  CHECK(cfg.correction_local_copy == DEPZ_SWITCH_OFF);
  depz_context *ctx = nullptr;
  REQUIRE(depz_context_create(&cfg, &ctx) == DEPZ_OK);
  depz_context_release(ctx);
}

// A counting source of n frames of 2 x 8 x 4 BGR8.
struct CountingSource {
  std::atomic<int> frames{0};  // grab runs on the pipeline's worker
  std::atomic<bool> grab_fails{false};  // set while the pipeline runs: a device gone
  int released = 0, opened = 0, closed = 0;
  std::atomic<int> n{3};  // frames to give; a test may raise it while the pipeline runs
  int32_t stereo = 1;      // 0: one eye of 16 x 4 (a mono camera)
  bool numbered = true;    // every frame's pixels its number; false: the test's own pixels
  unsigned char pixels[4][16][3]{};

  depz_source *make(depz_context *ctx) {
    depz_source_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.user = this;
    vt.open = [](void *u, depz_source_info_t *info) {
      auto *s = static_cast<CountingSource *>(u);
      s->opened++;
      s->frames = 0;
      info->width = 16;
      info->height = 4;
      info->is_stereo = s->stereo;
      std::strcpy(info->name, "counting");
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.grab = [](void *u, int32_t, depz_image_t *img, int64_t *pts) {
      auto *s = static_cast<CountingSource *>(u);
      if (s->grab_fails) {
        depz_error_set(DEPZ_E_INTERNAL, "RuntimeError: device gone", nullptr);
        return static_cast<depz_status>(DEPZ_E_INTERNAL);
      }
      if (s->frames >= s->n) return static_cast<depz_status>(DEPZ_E_TIMEOUT);
      if (s->numbered) std::memset(s->pixels, s->frames.load(), sizeof s->pixels);
      img->data = s->pixels;
      img->width = 16;
      img->height = 4;
      img->stride_bytes = 16 * 3;
      img->format = DEPZ_PIX_BGR8;
      *pts = static_cast<int64_t>(s->frames++) * 1000;
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.close = [](void *u) {
      static_cast<CountingSource *>(u)->closed++;
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.release = [](void *u) { static_cast<CountingSource *>(u)->released++; };
    depz_source *s = nullptr;
    REQUIRE(depz_source_create_custom(ctx, &vt, &s) == DEPZ_OK);
    return s;
  }
};

struct CountingStage {
  // process runs on the pipeline's worker thread
  std::atomic<int> prepared{0}, processed{0}, released{0};
  std::atomic<depz_status> fail_with{DEPZ_OK};  // set while the pipeline runs
  uint32_t streams = DEPZ_STREAM_RECTIFIED;
  depz_stage_geometry_t geometry{};

  depz_stage *make(const char *name) {
    depz_stage_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.name = name;
    vt.streams = streams;
    vt.user = this;
    vt.prepare = [](void *u, const depz_stage_geometry_t *g) {
      auto *s = static_cast<CountingStage *>(u);
      s->prepared++;
      s->geometry = *g;
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.process = [](void *u, depz_frame *f) {
      auto *s = static_cast<CountingStage *>(u);
      s->processed++;
      const depz_status fail = s->fail_with.load();
      if (fail != DEPZ_OK) {
        depz_error_set(fail, "the stage refused", "{\"why\": \"test\"}");
        return fail;
      }
      depz_image_t left{};
      left.struct_size = sizeof left;
      depz_status st = depz_frame_image(f, DEPZ_IMAGE_LEFT, &left);
      if (st != DEPZ_OK) return st;
      return depz_frame_put_image(f, DEPZ_IMAGE_RECTIFIED_LEFT, &left);
    };
    vt.release = [](void *u) { static_cast<CountingStage *>(u)->released++; };
    depz_stage *s = nullptr;
    REQUIRE(depz_stage_create(&vt, &s) == DEPZ_OK);
    return s;
  }
};

}  // namespace

TEST_CASE("version and API version") {
  // contracts/sdk/c_api.md section 3, the version pattern (the PEP 440 release version; the same
  // pattern as every binding's test: the reference's test_c_api_contract.py checks this literal)
  CHECK(std::regex_match(std::string(depz_version()),
                         std::regex(R"(^\d+\.\d+\.\d+((a|b|rc)\d+)?(\.dev\d+)?(\+[a-z0-9]+(\.[a-z0-9]+)*)?$)")));
  // and it is the version this build was made with (CMake's DEPZ_VERSION: 0.0.0 for a developer
  // build, the release's for make_dist), which the pattern accepts too
  CHECK(std::string(depz_version()) == DEPZ_SDK_VERSION);
  CHECK(std::regex_match(std::string(DEPZ_SDK_VERSION), std::regex(R"(^\d+\.\d+\.\d+((a|b|rc)\d+)?(\.dev\d+)?(\+[a-z0-9]+(\.[a-z0-9]+)*)?$)")));
  CHECK(DEPZ_API_VERSION == 1);
}

TEST_CASE("status names are those of errors.json") {
  CHECK(std::string(depz_status_name(DEPZ_OK)) == "ok");
  CHECK(std::string(depz_status_name(DEPZ_E_CAMERA_NOT_FOUND)) == "camera_not_found");
  CHECK(std::string(depz_status_name(DEPZ_E_NOT_IMPLEMENTED)) == "not_implemented");
  CHECK(std::string(depz_status_name(DEPZ_E_UNSUPPORTED_VERSION)) == "unsupported_version");
  for (depz_status s = 1; s <= DEPZ_E_ENGINE_OUT_OF_MEMORY; s++) CHECK(std::string(depz_status_name(s)) != "unknown");
  CHECK(std::string(depz_status_name(DEPZ_E_ENGINE_OUT_OF_MEMORY + 1)) == "unknown");
  CHECK(std::string(depz_status_name(-1)) == "unknown");
}

// c_api.md section 3: no C++ exception crosses the interface. Strings are UTF-8; a
// text that is not (here 0xFF 0xFE) used to stop the JSON library inside a call
// and std::terminate the program (depz_camera_family_mode_at, R13). Every exported
// function runs in the guard (tests/check_guarded.py); a text that is not UTF-8 is
// the caller's invalid_argument where the call puts it into JSON, else the call's
// own answer - never internal, never an abort.
TEST_CASE("no C++ exception crosses the interface: texts that are not UTF-8") {
  const char *bad = "\xff\xfe";
  depz_mode_t m{};
  m.struct_size = sizeof m;
  CHECK(depz_camera_family_mode_at(bad, 0, &m) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(last_details() == "{\"reason\": \"not_utf8\"}");
  CHECK(depz_camera_family_mode(bad, "640x360@30/MJPG/stereo", &m) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(last_details() == "{\"reason\": \"not_utf8\"}");
  CHECK(depz_camera_family_mode("varius", bad, &m) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(last_details() == "{\"reason\": \"not_utf8\"}");
  // a valid text the family has not: still its own answer
  CHECK(depz_camera_family_mode_at("no_such_family", 0, &m) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_camera_family_mode("no_such_family", "x", &m) == DEPZ_E_NOT_FOUND);
  // the other calls with a text in: their own answer, never OK, never internal
#define DEPZ_OWN_ANSWER(call)                                 \
  do {                                                        \
    const depz_status own_ = (call);                          \
    CHECK_MESSAGE(own_ != DEPZ_OK, #call);                    \
    CHECK_MESSAGE(own_ != DEPZ_E_INTERNAL, #call);            \
  } while (0)
  size_t n = 99;
  CHECK(depz_camera_family_modes_count(bad, &n) == DEPZ_OK);
  CHECK(n == 0);
  CHECK(depz_camera_family_controls_count(bad, &n) == DEPZ_OK);
  CHECK(n == 0);
  depz_control_t c{};
  c.struct_size = sizeof c;
  DEPZ_OWN_ANSWER(depz_camera_family_control_at(bad, 0, &c));
  depz_enum_member_t em{};
  em.struct_size = sizeof em;
  DEPZ_OWN_ANSWER(depz_camera_family_control_enum_member(bad, "x", 0, &em));
  DEPZ_OWN_ANSWER(depz_camera_family_control_enum_member("varius", bad, 0, &em));
  depz_camera_model_t model{};
  model.struct_size = sizeof model;
  CHECK(depz_camera_model_of_serial(bad, &model) == DEPZ_E_NOT_FOUND);
  CHECK(depz_camera_model_of_pid(bad, &model) == DEPZ_E_NOT_FOUND);
  CHECK(depz_camera_model_of_sku(bad, &model) == DEPZ_E_NOT_FOUND);
  char text[64];
  CHECK(depz_camera_model_former_sku(bad, 0, text, sizeof text, &n) == DEPZ_E_NOT_FOUND);
  depz_calibration *cal = nullptr;
  DEPZ_OWN_ANSWER(depz_calibration_from_json("{\"version\": \"\xff\"}", &cal));
  CHECK(cal == nullptr);
  // a recording's path: a file that is not there is open's to say (the reference's constructor)
  Context ctx;
  depz_source *src = nullptr;
  REQUIRE(depz_source_create_recording(ctx.ctx, bad, nullptr, &src) == DEPZ_OK);
  CHECK(depz_source_open(src) == DEPZ_E_NOT_FOUND);  // no file has that name (Windows: no UTF-16 name either)
  depz_source_release(src);
#undef DEPZ_OWN_ANSWER
}

TEST_CASE("the last error is the thread's") {
  depz_error_set(DEPZ_E_TIMEOUT, "slow", "{\"after_ms\": 5}");
  std::thread([] {
    depz_error_t e = last_error();
    CHECK(e.code == DEPZ_OK);
    CHECK(last_details() == "{}");
  }).join();
  depz_error_t e = last_error();
  CHECK(e.code == DEPZ_E_TIMEOUT);
  CHECK(std::string(e.message) == "slow");
  CHECK(last_details() == "{\"after_ms\": 5}");
  depz_error_set(DEPZ_OK, nullptr, nullptr);
  CHECK(last_error().code == DEPZ_OK);
  // a message left out: the code's meaning (errors.json), as the reference's DepzError(code)
  depz_error_set(DEPZ_E_TIMEOUT, nullptr, nullptr);
  CHECK(std::string(last_error().message) == "an operation did not finish in time");
  CHECK(last_details() == "{}");
  depz_error_set(DEPZ_E_TIMEOUT, "", nullptr);
  CHECK(std::string(last_error().message) == "an operation did not finish in time");
}

TEST_CASE("details are always a JSON object") {
  depz_error_set(DEPZ_E_NOT_FOUND, "x", "{\"path\": \"/a/b\", \"n\": [1, 2.5, null]}");
  CHECK(last_details() == "{\"path\": \"/a/b\", \"n\": [1, 2.5, null]}");
  // not JSON, or JSON that is no object: kept as its text under "details"
  depz_error_set(DEPZ_E_NOT_FOUND, "x", "the file /a/b");
  CHECK(last_details() == "{\"details\": \"the file /a/b\"}");
  depz_error_set(DEPZ_E_NOT_FOUND, "x", "[1, 2]");
  CHECK(last_details() == "{\"details\": \"[1, 2]\"}");
  depz_error_set(DEPZ_E_NOT_FOUND, "x", "{\"a\": 1");
  CHECK(last_details() == "{\"details\": \"{\\\"a\\\": 1\"}");
  // NaN / Infinity are not JSON (the reference's details_json does the same)
  depz_error_set(DEPZ_E_NOT_FOUND, "x", "{\"x\": NaN}");
  CHECK(last_details() == "{\"details\": \"{\\\"x\\\": NaN}\"}");
  // the fallback's string is ASCII (\u escapes, as Python's json.dumps)
  depz_error_set(DEPZ_E_NOT_FOUND, "x", "Z\xc3\xbcrich");
  CHECK(last_details() == "{\"details\": \"Z\\u00fcrich\"}");
  depz_error_set(DEPZ_E_NOT_FOUND, "x", "");
  CHECK(last_details() == "{}");
  depz_error_set(DEPZ_OK, nullptr, nullptr);
}

TEST_CASE("config from the environment: the reference's Settings.from_env") {
  // The vectors are contracts/settings.json (the parity family "settings"); this is the
  // C side: only the fields of a set variable change, a refused mode changes nothing.
  setenv("DEPZ_CORRECTION_STORE", "off", 1);
  setenv("DEPZ_RECALIBRATION", "sometimes", 1);
  depz_config_t cfg;
  depz_config_init(&cfg);
  cfg.cache_dir = "/keep";
  CHECK(depz_config_from_env(&cfg) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(cfg.correction_store == DEPZ_SWITCH_DEFAULT);
  unsetenv("DEPZ_RECALIBRATION");
  CHECK(depz_config_from_env(&cfg) == DEPZ_OK);
  CHECK(cfg.correction_store == DEPZ_SWITCH_OFF);
  CHECK(std::string(cfg.cache_dir) == "/keep");
  unsetenv("DEPZ_CORRECTION_STORE");
  CHECK(cfg.camera_clock == DEPZ_SWITCH_DEFAULT);
  cfg.camera_clock = 3;
  depz_context *refused = nullptr;
  CHECK(depz_context_create(&cfg, &refused) == DEPZ_E_INVALID_ARGUMENT);
  // an older program's smaller struct: nothing beyond its struct_size is written
  struct {
    depz_config_t cfg;
    uint64_t guard;
  } small{};
  depz_config_init(&small.cfg);
  small.cfg.struct_size = offsetof(depz_config_t, recalibration_held_terms);
  small.guard = 0x1122334455667788ULL;
  setenv("DEPZ_RECALIBRATION_TERMS", "ty", 1);
  CHECK(depz_config_from_env(&small.cfg) == DEPZ_OK);
  CHECK(small.cfg.recalibration_held_terms == 0);
  CHECK(small.guard == 0x1122334455667788ULL);
  unsetenv("DEPZ_RECALIBRATION_TERMS");
  CHECK(depz_config_from_env(nullptr) == DEPZ_E_INVALID_ARGUMENT);
}

#if defined(_WIN32)
TEST_CASE("config from the environment on Windows: what the host sets through the OS (SetEnvironmentVariableW)") {
  // Rust's std::env::set_var, .NET and the JVM set the process's environment block, not the C
  // runtime's copy (_wgetenv's): the SDK reads the block, so it sees them, and in UTF-8.
  REQUIRE(SetEnvironmentVariableW(L"DEPZ_RECALIBRATION", L" Manual "));
  depz_config_t cfg;
  depz_config_init(&cfg);
  CHECK(depz_config_from_env(&cfg) == DEPZ_OK);
  CHECK(cfg.recalibration == DEPZ_RECAL_MANUAL);
  // removed through the OS (after the C runtime had it from _putenv_s): gone for the SDK too
  setenv("DEPZ_CORRECTION_STORE", "off", 1);
  REQUIRE(SetEnvironmentVariableW(L"DEPZ_CORRECTION_STORE", nullptr));
  REQUIRE(SetEnvironmentVariableW(L"DEPZ_RECALIBRATION", nullptr));
  depz_config_init(&cfg);
  CHECK(depz_config_from_env(&cfg) == DEPZ_OK);
  CHECK(cfg.correction_store == DEPZ_SWITCH_DEFAULT);
  CHECK(cfg.recalibration == DEPZ_RECAL_AUTO);
  // a value beyond the ANSI code page arrives as UTF-8; one longer than a first guess of a buffer
  const std::wstring long_tail(300, L'x');
  REQUIRE(SetEnvironmentVariableW(L"DEPZ_MODEL_INDEX", (L"file:///srv/Z\u00fcrich/\u65e5\u672c/" + long_tail).c_str()));
  depz_inference_config_t inf;
  depz_inference_config_init(&inf);
  CHECK(depz_inference_config_from_env(&inf) == DEPZ_OK);
  REQUIRE(inf.model_index != nullptr);
  CHECK(std::string(inf.model_index) == "file:///srv/Z\xc3\xbcrich/\xe6\x97\xa5\xe6\x9c\xac/" + std::string(300, 'x'));
  REQUIRE(SetEnvironmentVariableW(L"DEPZ_MODEL_INDEX", nullptr));
}
#endif

// depz_inference_config_t: three 32-bit fields, then a pointer at its own alignment.
static_assert(offsetof(depz_inference_config_t, struct_size) == 0);
static_assert(offsetof(depz_inference_config_t, api_version) == 4);
static_assert(offsetof(depz_inference_config_t, tensorrt_opt_level) == 8);
static_assert(offsetof(depz_inference_config_t, model_index) == (sizeof(void *) == 8 ? 16 : 12));
static_assert(sizeof(depz_inference_config_t) == (sizeof(void *) == 8 ? 24 : 16));

// depz_engine_info_t: hidden appended after untested (N5c, porting.md question 33).
static_assert(offsetof(depz_engine_info_t, hidden) == offsetof(depz_engine_info_t, untested) + sizeof(int32_t));
// engine_class appended after hidden (engines.json engine_classes; 0.3.0).
static_assert(offsetof(depz_engine_info_t, engine_class) == offsetof(depz_engine_info_t, hidden) + sizeof(int32_t));
static_assert(sizeof(depz_engine_class_t) == sizeof(int32_t));
static_assert(sizeof(depz_engine_info_t) == offsetof(depz_engine_info_t, engine_class) + sizeof(depz_engine_class_t));

// depz_model_support_t: reason appended after verified (N5c).
static_assert(offsetof(depz_model_support_t, reason) ==
              offsetof(depz_model_support_t, verified) + sizeof(int32_t));
// region_kind, region_size_count, region_sizes appended after reason (R12).
static_assert(offsetof(depz_model_support_t, region_kind) == offsetof(depz_model_support_t, reason) + 512);
static_assert(offsetof(depz_model_support_t, region_size_count) ==
              offsetof(depz_model_support_t, region_kind) + sizeof(depz_input_size_kind));
static_assert(offsetof(depz_model_support_t, region_sizes) ==
              offsetof(depz_model_support_t, region_size_count) + sizeof(int32_t));
static_assert(DEPZ_MAX_REGION_SIZES == 64);
// region_limits_* appended after region_sizes (engines.json region_limits): seven int32_t, no padding.
static_assert(offsetof(depz_model_support_t, region_limits_min_width) ==
              offsetof(depz_model_support_t, region_sizes) + 2 * DEPZ_MAX_REGION_SIZES * sizeof(int32_t));
static_assert(offsetof(depz_model_support_t, region_limits_left_margin_share) ==
              offsetof(depz_model_support_t, region_limits_min_width) + 6 * sizeof(int32_t));
// min_input_height / _width appended after region_limits_left_margin_share (compat.json min_input).
static_assert(offsetof(depz_model_support_t, min_input_height) ==
              offsetof(depz_model_support_t, region_limits_left_margin_share) + sizeof(int32_t));
static_assert(sizeof(depz_model_support_t) ==
              offsetof(depz_model_support_t, min_input_width) + sizeof(int32_t));

TEST_CASE("inference config: inline init, from the environment (InferenceSettings.from_env)") {
  depz_inference_config_t cfg;
  depz_inference_config_init(&cfg);
  CHECK(cfg.struct_size == sizeof cfg);
  CHECK(cfg.api_version == DEPZ_API_VERSION);
  CHECK(cfg.tensorrt_opt_level == 1);
  CHECK(cfg.model_index == nullptr);
  setenv("DEPZ_MODEL_INDEX", " file:///srv/m ", 1);
  CHECK(depz_inference_config_from_env(&cfg) == DEPZ_OK);
  REQUIRE(cfg.model_index != nullptr);
  CHECK(std::string(cfg.model_index) == "file:///srv/m");
  unsetenv("DEPZ_MODEL_INDEX");
  depz_inference_config_init(&cfg);
  setenv("DEPZ_TENSORRT_OPT_LEVEL", "4", 1);
  CHECK(depz_inference_config_from_env(&cfg) == DEPZ_OK);
  CHECK(cfg.tensorrt_opt_level == 4);
  setenv("DEPZ_TENSORRT_OPT_LEVEL", "fast", 1);  // not a number: the default
  CHECK(depz_inference_config_from_env(&cfg) == DEPZ_OK);
  CHECK(cfg.tensorrt_opt_level == 1);
  setenv("DEPZ_TENSORRT_OPT_LEVEL", "9", 1);  // clamped
  CHECK(depz_inference_config_from_env(&cfg) == DEPZ_OK);
  CHECK(cfg.tensorrt_opt_level == 5);
  // the config of the base does not read it any more
  depz_config_t base;
  depz_config_init(&base);
  CHECK(depz_config_from_env(&base) == DEPZ_OK);
  // an older program's struct that ends before the field: it is not written
  struct {
    depz_inference_config_t cfg;
    uint64_t guard;
  } small{};
  depz_inference_config_init(&small.cfg);
  small.cfg.struct_size = offsetof(depz_inference_config_t, tensorrt_opt_level);
  small.cfg.tensorrt_opt_level = 3;
  small.guard = 0x1122334455667788ULL;
  CHECK(depz_inference_config_from_env(&small.cfg) == DEPZ_OK);
  CHECK(small.cfg.tensorrt_opt_level == 3);
  CHECK(small.guard == 0x1122334455667788ULL);
  unsetenv("DEPZ_TENSORRT_OPT_LEVEL");
  small.cfg.struct_size = 2;
  CHECK(depz_inference_config_from_env(&small.cfg) == DEPZ_E_UNSUPPORTED_VERSION);
  CHECK(depz_inference_config_from_env(nullptr) == DEPZ_E_INVALID_ARGUMENT);
}

TEST_CASE("inference config: the context copies it, versions and values are checked") {
  Context c;
  depz_inference_config_t cfg;
  depz_inference_config_init(&cfg);
  cfg.tensorrt_opt_level = 3;
  CHECK(depz_inference_configure(c.ctx, &cfg) == DEPZ_OK);
  CHECK(depz_inference_configure(c.ctx, nullptr) == DEPZ_OK);  // the defaults
  CHECK(depz_inference_configure(nullptr, &cfg) == DEPZ_E_INVALID_ARGUMENT);
  cfg.tensorrt_opt_level = 9;
  CHECK(depz_inference_configure(c.ctx, &cfg) == DEPZ_E_INVALID_ARGUMENT);
  cfg.tensorrt_opt_level = -1;
  CHECK(depz_inference_configure(c.ctx, &cfg) == DEPZ_E_INVALID_ARGUMENT);
  depz_inference_config_init(&cfg);
  cfg.api_version = DEPZ_API_VERSION + 1;
  CHECK(depz_inference_configure(c.ctx, &cfg) == DEPZ_E_UNSUPPORTED_VERSION);
  CHECK(last_details().find("\"library_api_version\": 1") != std::string::npos);
  depz_inference_config_init(&cfg);
  cfg.struct_size = 2;
  CHECK(depz_inference_configure(c.ctx, &cfg) == DEPZ_E_UNSUPPORTED_VERSION);
  // an older program's struct: the field beyond its struct_size takes its default (not read)
  depz_inference_config_init(&cfg);
  cfg.struct_size = static_cast<uint32_t>(offsetof(depz_inference_config_t, tensorrt_opt_level));
  cfg.tensorrt_opt_level = 99;
  CHECK(depz_inference_configure(c.ctx, &cfg) == DEPZ_OK);
  // a mirror is taken
  depz_inference_config_init(&cfg);
  const std::string mirror = "file:///srv/m";
  cfg.model_index = mirror.c_str();
  CHECK(depz_inference_configure(c.ctx, &cfg) == DEPZ_OK);
}

// The cache root: resolved when the context is made (the rules against the reference:
// the parity family cache-dir).
TEST_CASE("context: the cache root, chosen or the platform's") {
  depz_config_t cfg;
  depz_config_init(&cfg);
  cfg.cache_dir = "chosen/../cache";
  depz_context *ctx = nullptr;
  REQUIRE(depz_context_create(&cfg, &ctx) == DEPZ_OK);
  size_t needed = 0;
  CHECK(depz_context_cache_dir(ctx, nullptr, 0, &needed) == DEPZ_E_INVALID_ARGUMENT);
  std::string root(needed, '\0');
  REQUIRE(depz_context_cache_dir(ctx, root.data(), root.size(), &needed) == DEPZ_OK);
  root = root.c_str();
  const std::string want = (std::filesystem::current_path() / "cache").string();
  CHECK(root == want);  // absolute, normalised, against the working directory when made
  depz_context_release(ctx);
  Context c;  // no folder chosen: the platform's, absolute, ending in depz (or depz\Cache)
  REQUIRE(depz_context_cache_dir(c.ctx, nullptr, 0, &needed) == DEPZ_E_INVALID_ARGUMENT);
  std::string def(needed, '\0');
  REQUIRE(depz_context_cache_dir(c.ctx, def.data(), def.size(), &needed) == DEPZ_OK);
  def = def.c_str();
  CHECK(std::filesystem::path(def).is_absolute());
  CHECK((def.size() > 5 && (def.substr(def.size() - 5) == "/depz" || def.substr(def.size() - 11) == "\\depz\\Cache")));
  CHECK(depz_context_cache_dir(nullptr, def.data(), def.size(), &needed) == DEPZ_E_INVALID_ARGUMENT);
}

TEST_CASE("details: a buffer too small gives the size needed") {
  depz_error_set(DEPZ_E_NOT_FOUND, "x", "{\"path\": \"/a/b\"}");
  size_t needed = 0;
  char small[4];
  CHECK(depz_last_error_details(small, sizeof small, &needed) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(needed == std::strlen("{\"path\": \"/a/b\"}") + 1);
  CHECK(last_error().code == DEPZ_E_NOT_FOUND);  // asking does not replace it
}

TEST_CASE("a long message: depz_error_t cuts it at a character, depz_last_error_message gives it whole") {
  // 254 ASCII bytes, then "×" (2 bytes) across byte 255, then the actionable end
  const std::string head(254, 'a');
  std::string whole = head + "\xc3\x97";
  while (whole.size() < 560) whole += " more text";
  whole += " copy /a/long/cache/path/models from another computer";
  REQUIRE(whole.size() > 590);
  depz_error_set(DEPZ_E_DOWNLOAD_FAILED, whole.c_str(), "{\"slug\": \"s\"}");
  depz_error_t e = last_error();
  CHECK(e.code == DEPZ_E_DOWNLOAD_FAILED);
  CHECK(std::string(e.message) == head);  // no half of the character, NUL-terminated
  size_t needed = 0;
  CHECK(depz_last_error_message(nullptr, 0, &needed) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(needed == whole.size() + 1);
  std::string small(needed - 1, '\0');
  CHECK(depz_last_error_message(small.data(), small.size(), &needed) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(needed == whole.size() + 1);
  std::string buf(needed, '\0');
  REQUIRE(depz_last_error_message(buf.data(), buf.size(), &needed) == DEPZ_OK);  // the exact size
  CHECK(std::string(buf.c_str()) == whole);
  CHECK(last_error().code == DEPZ_E_DOWNLOAD_FAILED);  // asking does not replace it
  CHECK(last_details() == "{\"slug\": \"s\"}");
  // what depz.hpp's DepzError::last gives (every binding's rule): the whole message
  CHECK(depz::DepzError::last(DEPZ_E_DOWNLOAD_FAILED).message() == whole);
  // no failure on this thread: "" (as the details' "{}"), the same buffer rule
  std::thread([] {
    size_t n = 0;
    CHECK(depz_last_error_message(nullptr, 0, &n) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(n == 1);
    char one[1] = {'x'};
    CHECK(depz_last_error_message(one, sizeof one, &n) == DEPZ_OK);
    CHECK(one[0] == '\0');
  }).join();
}

TEST_CASE("config: inline init, the context copies it, versions are checked") {
  depz_config_t cfg;
  depz_config_init(&cfg);
  CHECK(cfg.struct_size == sizeof cfg);
  CHECK(cfg.api_version == DEPZ_API_VERSION);
  CHECK(cfg.log_level == DEPZ_LOG_WARNING);
  depz_context *ctx = nullptr;
  std::string dir = "/tmp/depz-cache";
  cfg.cache_dir = dir.c_str();
  REQUIRE(depz_context_create(&cfg, &ctx) == DEPZ_OK);
  dir.assign(dir.size(), 'x');  // the caller's text, in place
  char kept[256];
  size_t kept_n = 0;
  CHECK(depz_context_cache_dir(ctx, kept, sizeof kept, &kept_n) == DEPZ_OK);
  CHECK(std::filesystem::path(kept) == std::filesystem::path("/tmp/depz-cache"));  // Windows keeps it with its own separator
  depz_context_release(ctx);

  cfg.api_version = DEPZ_API_VERSION + 1;
  CHECK(depz_context_create(&cfg, &ctx) == DEPZ_E_UNSUPPORTED_VERSION);
  CHECK(ctx == nullptr);
  CHECK(last_details().find("\"library_api_version\": 1") != std::string::npos);

  depz_config_init(&cfg);
  cfg.struct_size = 2;
  CHECK(depz_context_create(&cfg, &ctx) == DEPZ_E_UNSUPPORTED_VERSION);

  // an older program's struct: the fields beyond its struct_size take their defaults
  depz_config_init(&cfg);
  cfg.struct_size = static_cast<uint32_t>(offsetof(depz_config_t, api_version) + sizeof(uint32_t));
  cfg.recalibration = 99;  // beyond struct_size: not read
  CHECK(depz_context_create(&cfg, &ctx) == DEPZ_OK);
  depz_context_release(ctx);

  depz_config_init(&cfg);
  cfg.recalibration = 9;
  CHECK(depz_context_create(&cfg, &ctx) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_context_create(nullptr, nullptr) == DEPZ_E_INVALID_ARGUMENT);
}

TEST_CASE("struct_size: the library writes only what the caller's struct covers") {
  Context c;
  CountingSource cs;
  depz_source *src = cs.make(c.ctx);
  REQUIRE(depz_source_open(src) == DEPZ_OK);
  depz_frame *f = nullptr;
  REQUIRE(depz_source_grab(src, 100, &f) == DEPZ_OK);

  depz_frame_info_t fi;
  std::memset(&fi, 0xAB, sizeof fi);
  fi.struct_size = static_cast<uint32_t>(offsetof(depz_frame_info_t, pts_us));  // an "older" struct
  CHECK(depz_frame_info(f, &fi) == DEPZ_OK);
  CHECK(fi.frame_number == 0);
  int64_t untouched;
  std::memset(&untouched, 0xAB, sizeof untouched);
  CHECK(fi.pts_us == untouched);  // beyond struct_size: not written
  CHECK(fi.struct_size == offsetof(depz_frame_info_t, pts_us));

  // the appends' older sizes: a caller of before the frame record (it ends at the
  // intrinsics) and of before fourcc / is_frame_records_active gets its prefix, nothing past it
  const auto untouched_past = [](const void *s, size_t from, size_t size) {
    const auto *b = static_cast<const unsigned char *>(s);
    return std::all_of(b + from, b + size, [](unsigned char x) { return x == 0xAB; });
  };
  {
    depz_frame_info_t old;
    std::memset(&old, 0xAB, sizeof old);
    old.struct_size = static_cast<uint32_t>(offsetof(depz_frame_info_t, has_frame_record));
    CHECK(depz_frame_info(f, &old) == DEPZ_OK);
    CHECK(old.has_intrinsics == 0);  // within the old size: written
    CHECK(untouched_past(&old, offsetof(depz_frame_info_t, has_frame_record), sizeof old));
    depz_frame_info_t now{};
    now.struct_size = sizeof now;
    CHECK(depz_frame_info(f, &now) == DEPZ_OK);
    CHECK(now.has_frame_record == 0);  // a program's own source: no camera record, the fields 0
    CHECK(now.frame_record_frame == 0);
    CHECK(now.frame_record_counter == 0);
    CHECK(now.frame_record_exposure_lines == 0);
    CHECK(now.frame_record_frame_length_lines == 0);
    CHECK(now.has_device_time == 0);  // nor the camera clock's record: the fields 0
    CHECK(now.device_time_sequence == 0);
    CHECK(now.device_time_pts == 0);
    CHECK(now.device_time_sync_host_ns == 0);
  }
  {  // a caller of before the device time: up to the frame record, nothing past it
    depz_frame_info_t old;
    std::memset(&old, 0xAB, sizeof old);
    old.struct_size = static_cast<uint32_t>(offsetof(depz_frame_info_t, has_device_time));
    CHECK(depz_frame_info(f, &old) == DEPZ_OK);
    CHECK(old.frame_record_frame_length_lines == 0);  // within the old size: written
    CHECK(untouched_past(&old, offsetof(depz_frame_info_t, has_device_time), sizeof old));
  }
  for (const size_t end : {offsetof(depz_source_info_t, fourcc), offsetof(depz_source_info_t, is_frame_records_active)}) {
    CAPTURE(end);
    depz_source_info_t old;
    std::memset(&old, 0xAB, sizeof old);
    old.struct_size = static_cast<uint32_t>(end);
    CHECK(depz_source_info(src, &old) == DEPZ_OK);
    CHECK(old.struct_size == end);
    CHECK(old.clock_domain[0] != static_cast<char>(0xAB));  // within the old size: written
    CHECK(untouched_past(&old, end, sizeof old));
  }

  fi.struct_size = 0;
  CHECK(depz_frame_info(f, &fi) == DEPZ_E_UNSUPPORTED_VERSION);
  CHECK(depz_frame_info(f, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  // a grabbed frame was not rectified: no calibration (Python: FramePacket.calibration is None)
  depz_calibration *fc = nullptr;
  CHECK(depz_frame_calibration(f, &fc) == DEPZ_E_UNAVAILABLE);
  CHECK(fc == nullptr);
  CHECK(depz_frame_calibration(f, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_frame_calibration(nullptr, &fc) == DEPZ_E_INVALID_ARGUMENT);
  depz_frame_release(f);
  depz_source_release(src);
}

TEST_CASE("frames: images belong to the frame, which outlives its source") {
  Context c;
  CountingSource cs;
  depz_source *src = cs.make(c.ctx);
  REQUIRE(depz_source_open(src) == DEPZ_OK);
  depz_frame *f = nullptr;
  REQUIRE(depz_source_grab(src, 100, &f) == DEPZ_OK);
  depz_source_release(src);  // closes and releases: the frame stays valid
  CHECK(cs.closed == 1);
  CHECK(cs.released == 1);

  depz_image_t raw{}, left{}, right{};
  raw.struct_size = left.struct_size = right.struct_size = sizeof(depz_image_t);
  REQUIRE(depz_frame_image(f, DEPZ_IMAGE_RAW, &raw) == DEPZ_OK);
  REQUIRE(depz_frame_image(f, DEPZ_IMAGE_LEFT, &left) == DEPZ_OK);
  REQUIRE(depz_frame_image(f, DEPZ_IMAGE_RIGHT, &right) == DEPZ_OK);
  CHECK(raw.width == 16);
  CHECK(left.width == 8);
  CHECK(right.width == 8);
  CHECK(left.format == DEPZ_PIX_BGR8);
  depz_image_t none{};
  none.struct_size = sizeof none;
  CHECK(depz_frame_image(f, DEPZ_IMAGE_DEPTH, &none) == DEPZ_E_UNAVAILABLE);
  depz_frame_timing_t t{};
  t.struct_size = sizeof t;
  CHECK(depz_frame_timing(f, &t) == DEPZ_E_UNAVAILABLE);

  // a frame handed out does not change
  CHECK(depz_frame_put_image(f, DEPZ_IMAGE_DEPTH, &left) == DEPZ_E_INVALID_STATE);

  depz_frame *again = depz_frame_retain(f);
  CHECK(again == f);
  depz_frame_release(f);
  CHECK(depz_frame_image(again, DEPZ_IMAGE_RAW, &raw) == DEPZ_OK);  // one reference left
  depz_frame_release(again);
  depz_frame_release(nullptr);  // release accepts NULL
}

// B8: a mono source's raw stream is its whole picture as the left eye and no right, as the
// reference's packet (pipeline.py: left_raw = bgr, right_raw = None; FramePacket.left).
TEST_CASE("frames: a mono source's raw stream is the whole picture as the left eye, no right") {
  Context c;
  CountingSource cs;
  cs.stereo = 0;
  cs.numbered = false;
  for (int y = 0; y < 4; y++)  // a picture whose columns differ: the left must be all of it
    for (int x = 0; x < 16; x++) cs.pixels[y][x][0] = static_cast<unsigned char>(x * 10 + y);
  depz_source *src = cs.make(c.ctx);
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.streams = DEPZ_STREAM_RAW;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, nullptr, 0, &cfg, &p) == DEPZ_OK);
  depz_source_release(src);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  depz_frame *f = nullptr;
  REQUIRE(depz_pipeline_get(p, 5000, &f) == DEPZ_OK);
  depz_image_t left{}, right{};
  left.struct_size = right.struct_size = sizeof(depz_image_t);
  REQUIRE(depz_frame_image(f, DEPZ_IMAGE_LEFT, &left) == DEPZ_OK);
  CHECK(left.width == 16);
  CHECK(left.height == 4);
  CHECK(left.format == DEPZ_PIX_BGR8);
  const auto *px = static_cast<const unsigned char *>(left.data);
  bool same = true;
  for (int y = 0; y < 4; y++)
    for (int x = 0; x < 16; x++)
      same = same && px[static_cast<size_t>(y) * static_cast<size_t>(left.stride_bytes) + static_cast<size_t>(x) * 3] ==
                         static_cast<unsigned char>(x * 10 + y);
  CHECK(same);
  CHECK(depz_frame_image(f, DEPZ_IMAGE_RIGHT, &right) == DEPZ_E_UNAVAILABLE);
  depz_frame_release(f);
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_pipeline_release(p);
}

TEST_CASE("pipeline: stages in order, one run, the source is busy under it, release in any order") {
  Context c;
  CountingSource cs;
  CountingStage a, b;
  depz_source *src = cs.make(c.ctx);
  depz_stage *sa = a.make("a");
  depz_stage *sb = b.make("b");
  depz_stage *both[] = {sa, sb};
  depz_pipeline *p = nullptr;
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.output_drop_policy = DEPZ_DROP_BLOCK;  // the first frame waits for its consumer
  cfg.streams = DEPZ_STREAM_RECTIFIED;        // the stages' stream: they run
  REQUIRE(depz_pipeline_create(src, both, 2, &cfg, &p) == DEPZ_OK);
  // the pipeline holds its references: the program's go now
  depz_stage_release(sa);
  depz_stage_release(sb);
  depz_source_release(src);
  CHECK(a.released == 0);
  CHECK(cs.released == 0);

  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  CHECK(a.prepared == 1);
  CHECK(a.geometry.canvas_width == 8);
  CHECK(a.geometry.canvas_height == 4);
  CHECK(a.geometry.is_stereo == 1);
  CHECK(std::isnan(a.geometry.fx));
  CHECK(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_E_INVALID_STATE);

  depz_frame *f = nullptr;
  REQUIRE(depz_pipeline_get(p, 100, &f) == DEPZ_OK);
  depz_frame_info_t fi{};
  fi.struct_size = sizeof fi;
  depz_frame_info(f, &fi);
  CHECK(fi.frame_number == 0);  // the reference's packets count from 0
  CHECK(fi.sequence == -1);
  depz_image_t rect{};
  rect.struct_size = sizeof rect;
  CHECK(depz_frame_image(f, DEPZ_IMAGE_RECTIFIED_LEFT, &rect) == DEPZ_OK);
  CHECK(a.processed >= 1);  // the worker runs ahead up to the queue's size
  CHECK(b.processed >= 1);

  depz_pipeline_info_t pi{};
  pi.struct_size = sizeof pi;
  REQUIRE(depz_pipeline_info(p, &pi) == DEPZ_OK);
  CHECK(pi.is_running == 1);
  CHECK(pi.streams == DEPZ_STREAM_RECTIFIED);

  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_frame *none = nullptr;
  CHECK(depz_pipeline_get(p, 10, &none) == DEPZ_E_INVALID_STATE);
  CHECK(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_E_INVALID_STATE);
  depz_pipeline_release(p);
  CHECK(a.released == 1);
  CHECK(b.released == 1);
  CHECK(cs.released == 1);
  CHECK(depz_frame_image(f, DEPZ_IMAGE_RECTIFIED_LEFT, &rect) == DEPZ_OK);  // frames outlive the pipeline
  depz_frame_release(f);
}

TEST_CASE("pipeline: a source whose grab fails ends the run - not running, last_error, stop still closes it") {
  // the reference's worker crash: is_running false (its worker thread is gone), last_error the
  // failure, the source held until stop(), which releases it; a spent pipeline does not start
  Context c;
  CountingSource cs;
  cs.n = 1 << 30;
  depz_source *src = cs.make(c.ctx);
  depz_pipeline *p = nullptr;
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.streams = DEPZ_STREAM_RECTIFIED;
  REQUIRE(depz_pipeline_create(src, nullptr, 0, &cfg, &p) == DEPZ_OK);
  depz_source_release(src);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  depz_frame *f = nullptr;
  REQUIRE(depz_pipeline_get(p, 2000, &f) == DEPZ_OK);
  depz_frame_release(f);
  depz_pipeline_info_t pi{};
  pi.struct_size = sizeof pi;
  REQUIRE(depz_pipeline_info(p, &pi) == DEPZ_OK);
  CHECK(pi.is_running == 1);

  cs.grab_fails = true;
  for (int i = 0; i < 500; i++) {
    REQUIRE(depz_pipeline_info(p, &pi) == DEPZ_OK);
    if (pi.is_running == 0) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  CHECK(pi.is_running == 0);
  depz_error_t e{};
  e.struct_size = sizeof e;
  REQUIRE(depz_pipeline_last_error(p, &e) == DEPZ_OK);
  CHECK(e.code == DEPZ_E_INTERNAL);
  CHECK(std::string(e.message).find("device gone") != std::string::npos);
  CHECK(cs.closed == 0);  // nothing released the device yet

  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  CHECK(cs.closed == 1);
  CHECK(depz_pipeline_stop(p) == DEPZ_OK);  // idempotent
  CHECK(cs.closed == 1);
  CHECK(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_E_INVALID_STATE);
  depz_pipeline_release(p);
}

TEST_CASE("recalibration of a program's own source: no calibration, unavailable (mono)") {
  Context c;
  CountingSource cs;
  cs.n = 3;
  depz_source *src = cs.make(c.ctx);
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, nullptr, 0, nullptr, &p) == DEPZ_OK);
  depz_source_release(src);
  depz_recal_status_t st{};
  st.struct_size = sizeof st;
  if (DEPZ_TEST_WITH_PRIVATE) {
    REQUIRE(depz_recal_status(p, &st) == DEPZ_OK);  // before start too
    CHECK(st.available == 0);
    CHECK(std::string(st.code) == "mono");
    CHECK(st.state == DEPZ_RECAL_STATE_UNAVAILABLE);
    CHECK(st.shape_grade == DEPZ_GRADE_UNKNOWN);  // nothing is said of the shape or of the distance
    CHECK(std::isnan(st.row_misalignment_px));
    CHECK(std::isnan(st.row_uncertainty_px));
    CHECK(st.distance == DEPZ_DISTANCE_UNVERIFIED);
    CHECK(std::isnan(st.distance_shift_px));
    CHECK(std::isnan(st.distance_uncertainty_px));
    CHECK(std::isnan(st.distance_error_per_m));
  } else {
    CHECK(depz_recal_status(p, &st) == DEPZ_E_UNAVAILABLE);
  }
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  int32_t applied = 7;
  CHECK(depz_recal_trigger(p, 100, &applied) == DEPZ_E_UNAVAILABLE);
  if (DEPZ_TEST_WITH_PRIVATE) CHECK(applied == 0);  // the open build's closed call writes nothing
  CHECK(depz_recal_reset(p, 100) == DEPZ_E_UNAVAILABLE);
  CHECK(depz_recal_set_reference_distance(p, 2.0, 2.1, 100) == DEPZ_E_UNAVAILABLE);
  if (DEPZ_TEST_WITH_PRIVATE) {
    CHECK(last_details() == "{\"reason\": \"mono\"}");
    depz_recal_config_t rc;
    depz_recal_config_init(&rc);
    rc.mode = 9;
    CHECK(depz_recal_configure(p, &rc) == DEPZ_E_INVALID_ARGUMENT);
    rc.mode = DEPZ_RECAL_MANUAL;
    CHECK(depz_recal_configure(p, &rc) == DEPZ_OK);
    REQUIRE(depz_recal_status(p, &st) == DEPZ_OK);
    CHECK(st.mode == DEPZ_RECAL_MANUAL);
    depz_recal_history *h = nullptr;
    REQUIRE(depz_recal_history_get(p, 0.0, &h) == DEPZ_OK);
    size_t n = 9;
    REQUIRE(depz_recal_history_count(h, &n) == DEPZ_OK);
    CHECK(n == 0);
    depz_recal_event_t e{};
    e.struct_size = sizeof e;
    CHECK(depz_recal_history_at(h, 0, &e) == DEPZ_E_INVALID_ARGUMENT);
    e.struct_size = 0;
    CHECK(depz_recal_history_at(h, 0, &e) == DEPZ_E_UNSUPPORTED_VERSION);
    depz_recal_history_release(h);
    depz_recal_samples *sm = nullptr;
    REQUIRE(depz_recal_samples_get(p, 0.0, &sm) == DEPZ_OK);
    n = 9;
    REQUIRE(depz_recal_samples_count(sm, &n) == DEPZ_OK);
    CHECK(n == 0);
    depz_recal_sample_t smp{};
    smp.struct_size = sizeof smp;
    CHECK(depz_recal_samples_at(sm, 0, &smp) == DEPZ_E_INVALID_ARGUMENT);
    smp.struct_size = 0;
    CHECK(depz_recal_samples_at(sm, 0, &smp) == DEPZ_E_UNSUPPORTED_VERSION);
    depz_recal_samples_release(sm);
    depz_calibration *cal = nullptr;
    CHECK(depz_pipeline_calibration(p, &cal) == DEPZ_E_UNAVAILABLE);
  }
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_pipeline_release(p);
}

TEST_CASE("pipeline: a busy source, stage names, a stage's own failure") {
  Context c;
  CountingSource cs;
  CountingStage a, dup;
  depz_source *src = cs.make(c.ctx);
  depz_stage *sa = a.make("same");
  depz_stage *sd = dup.make("same");
  depz_stage *two[] = {sa, sd};
  depz_pipeline *p = nullptr;
  CHECK(depz_pipeline_create(src, two, 2, nullptr, &p) == DEPZ_E_INVALID_ARGUMENT);
  depz_stage_release(sd);

  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.streams = DEPZ_STREAM_RECTIFIED;
  REQUIRE(depz_pipeline_create(src, &sa, 1, &cfg, &p) == DEPZ_OK);
  a.fail_with = DEPZ_E_IO_ERROR;  // every frame: dropped, the pipeline goes on
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  depz_frame *f = nullptr;
  CHECK(depz_source_grab(src, 0, &f) == DEPZ_E_BUSY);

  CHECK(depz_pipeline_get(p, 100, &f) == DEPZ_E_TIMEOUT);
  CHECK(a.processed >= 1);
  depz_error_t e{};
  e.struct_size = sizeof e;
  REQUIRE(depz_pipeline_last_error(p, &e) == DEPZ_OK);
  CHECK(e.code == DEPZ_E_IO_ERROR);
  CHECK(std::string(e.message) == "DepzError: the stage refused");  // rule 8: "<Type>: <message>"
  depz_pipeline_release(p);  // a running pipeline stops on its last release
  CHECK(cs.closed == 1);
  CHECK(depz_source_grab(src, 0, &f) == DEPZ_E_INVALID_STATE);  // not busy any more; closed
  depz_stage_release(sa);
  depz_source_release(src);
}

namespace {

// A live source (is_live) of endless frames that counts its opens and closes; the next
// fail_opens opens fail with camera_not_found (Pipeline.reset_camera_source's reopen).
// stall: its grab times out (a camera that delivers nothing); cure_on_reopen ends a stall
// at the next open.
struct LiveSource {
  std::atomic<int> opened{0}, closed{0}, fail_opens{0};
  std::atomic<bool> stall{false}, cure_on_reopen{false};
  std::atomic<bool> block_open{false};  // the next opens wait until it is cleared
  std::atomic<int64_t> frames{0};
  std::atomic<bool> live{true};
  std::mutex mu;
  std::vector<std::chrono::steady_clock::time_point> open_times;  // under mu
  unsigned char pixels[4][16][3]{};

  depz_source *make(depz_context *ctx) {
    depz_source_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.user = this;
    vt.open = [](void *u, depz_source_info_t *info) {
      auto *s = static_cast<LiveSource *>(u);
      s->opened++;
      {
        std::lock_guard<std::mutex> lock(s->mu);
        s->open_times.push_back(std::chrono::steady_clock::now());
      }
      while (s->block_open.load()) std::this_thread::sleep_for(std::chrono::milliseconds(5));
      if (s->cure_on_reopen.load()) s->stall = false;
      if (s->fail_opens.load() > 0) {
        s->fail_opens--;
        depz_error_set(DEPZ_E_CAMERA_NOT_FOUND, "camera LIVE is not attached", "{\"serial\": \"LIVE\"}");
        return static_cast<depz_status>(DEPZ_E_CAMERA_NOT_FOUND);
      }
      info->width = 16;
      info->height = 4;
      info->is_stereo = 1;
      info->is_live = s->live.load() ? 1 : 0;
      std::strcpy(info->name, "live");
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.grab = [](void *u, int32_t, depz_image_t *img, int64_t *pts) {
      auto *s = static_cast<LiveSource *>(u);
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
      if (s->stall.load()) return static_cast<depz_status>(DEPZ_E_TIMEOUT);
      img->data = s->pixels;
      img->width = 16;
      img->height = 4;
      img->stride_bytes = 16 * 3;
      img->format = DEPZ_PIX_BGR8;
      *pts = s->frames++ * 1000;
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.close = [](void *u) {
      static_cast<LiveSource *>(u)->closed++;
      return static_cast<depz_status>(DEPZ_OK);
    };
    depz_source *s = nullptr;
    REQUIRE(depz_source_create_custom(ctx, &vt, &s) == DEPZ_OK);
    return s;
  }
};

// cond() within 5 s
template <class F>
bool eventually(F &&cond) {
  for (int i = 0; i < 500; i++) {
    if (cond()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return cond();
}

void frames_after(depz_pipeline *p, int n = 3) {
  for (int i = 0; i < n; i++) {
    depz_frame *f = nullptr;
    const depz_status got = depz_pipeline_get(p, 5000, &f);
    if (got != DEPZ_OK) {
      const std::string why = last_error().message;
      INFO("depz_pipeline_get: " << why);
      REQUIRE(got == DEPZ_OK);
    }
    depz_frame_release(f);
  }
}

}  // namespace

TEST_CASE("reset_camera_source: a live source closed and opened again while the worker runs") {
  Context c;
  LiveSource ls;
  depz_source *src = ls.make(c.ctx);
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.no_frames_after_s = 0.3;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, nullptr, 0, &cfg, &p) == DEPZ_OK);
  int32_t reopened = 7;
  CHECK(depz_pipeline_reset_camera_source(nullptr, -1, &reopened) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(reopened == 0);
  CHECK(depz_pipeline_reset_camera_source(p, -1, nullptr) == DEPZ_OK);  // reopened may be NULL
  reopened = 7;
  REQUIRE(depz_pipeline_reset_camera_source(p, -1, &reopened) == DEPZ_OK);  // before start: nothing
  CHECK(reopened == 0);
  CHECK(ls.opened == 0);
  CHECK(ls.closed == 0);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  frames_after(p);
  CHECK(ls.opened == 1);

  // in place: closed, opened again, the frames go on
  REQUIRE(depz_pipeline_reset_camera_source(p, -1, &reopened) == DEPZ_OK);
  CHECK(reopened == 1);
  CHECK(ls.opened == 2);
  CHECK(ls.closed == 1);
  frames_after(p);

  // a failed reopen: tried once more after 0.5 s
  ls.fail_opens = 1;
  REQUIRE(depz_pipeline_reset_camera_source(p, -1, &reopened) == DEPZ_OK);
  CHECK(reopened == 1);
  CHECK(ls.opened == 4);
  CHECK(ls.closed == 2);
  {
    std::lock_guard<std::mutex> lock(ls.mu);
    CHECK(std::chrono::duration<double>(ls.open_times[3] - ls.open_times[2]).count() >= 0.45);
  }
  frames_after(p);

  // twice: its failure; the source stays closed, the worker runs on without frames
  ls.fail_opens = 2;
  CHECK(depz_pipeline_reset_camera_source(p, -1, &reopened) == DEPZ_E_CAMERA_NOT_FOUND);
  CHECK(reopened == 0);
  CHECK(last_error().code == DEPZ_E_CAMERA_NOT_FOUND);
  CHECK(std::string(last_error().message) == "camera LIVE is not attached");
  CHECK(ls.opened == 6);
  CHECK(ls.closed == 3);
  // no crash: the frames queued before the reset are handed out, then nothing comes
  depz_status got = DEPZ_OK;
  for (int i = 0; i < 64 && got == DEPZ_OK; i++) {
    depz_frame *queued = nullptr;
    got = depz_pipeline_get(p, 600, &queued);
    if (got == DEPZ_OK) depz_frame_release(queued);
  }
  CHECK((got == DEPZ_E_TIMEOUT || got == DEPZ_OK));
  // past no_frames_after_s the worker reopens it by itself (once): frames again
  CHECK(eventually([&] { return ls.opened == 7; }));
  frames_after(p);
  // a later reset opens it again
  REQUIRE(depz_pipeline_reset_camera_source(p, -1, &reopened) == DEPZ_OK);
  CHECK(reopened == 1);
  frames_after(p);

  // stopped: nothing, the source stays closed
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  const int opened = ls.opened, closed = ls.closed;
  REQUIRE(depz_pipeline_reset_camera_source(p, -1, &reopened) == DEPZ_OK);
  CHECK(reopened == 0);
  CHECK(ls.opened == opened);
  CHECK(ls.closed == closed);
  depz_pipeline_release(p);
  depz_source_release(src);
}

TEST_CASE("no_frames: a stalled live source is reopened once, then a get with no limit gives no_frames") {
  // Python: Pipeline._check_no_frames (live-camera matrix B10: a camera that opened and
  // never delivered a frame; an app calling get with no limit waited for ever)
  Context c;
  LiveSource ls;
  depz_source *src = ls.make(c.ctx);
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.no_frames_after_s = 0.3;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, nullptr, 0, &cfg, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  frames_after(p);
  CHECK(ls.opened == 1);

  // a stall the reopen cures: reported, reopened once, frames again, the report cleared
  ls.cure_on_reopen = true;
  ls.stall = true;
  CHECK(eventually([&] { return ls.opened == 2; }));
  frames_after(p);
  depz_error_t e{};
  e.struct_size = sizeof e;
  CHECK(eventually([&] {
    REQUIRE(depz_pipeline_last_error(p, &e) == DEPZ_OK);
    return e.code == DEPZ_OK;
  }));

  // a stall it does not cure: reopened once more (the count starts again after frames),
  // then given up on: a get with no limit gives no_frames instead of waiting for ever
  ls.cure_on_reopen = false;
  ls.stall = true;
  depz_status got = DEPZ_OK;
  for (int i = 0; i < 64 && got == DEPZ_OK; i++) {  // the frames queued before the stall
    depz_frame *queued = nullptr;
    got = depz_pipeline_get(p, 200, &queued);
    if (got == DEPZ_OK) depz_frame_release(queued);
  }
  depz_frame *f = nullptr;
  const auto t0 = std::chrono::steady_clock::now();
  CHECK(depz_pipeline_get(p, -1, &f) == DEPZ_E_NO_FRAMES);
  CHECK(f == nullptr);
  CHECK(std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < 5.0);
  CHECK(last_details() == "{\"seconds\": 0.300000, \"camera_resets\": 1}");
  CHECK(std::string(last_error().message).find("also after the pipeline reopened it 1 time(s)") != std::string::npos);
  CHECK(ls.opened == 3);
  REQUIRE(depz_pipeline_last_error(p, &e) == DEPZ_OK);
  CHECK(e.code == DEPZ_E_NO_FRAMES);
  CHECK(depz_pipeline_get(p, 100, &f) == DEPZ_E_TIMEOUT);  // a get with a limit: as before
  depz_pipeline_info_t info{};
  info.struct_size = sizeof info;
  REQUIRE(depz_pipeline_info(p, &info) == DEPZ_OK);
  CHECK(info.is_running == 1);
  std::this_thread::sleep_for(std::chrono::milliseconds(700));
  CHECK(ls.opened == 3);  // not reopened again
  // frames again: everything cleared
  ls.stall = false;
  REQUIRE(depz_pipeline_get(p, -1, &f) == DEPZ_OK);  // (it waits 0.5 s for one before no_frames)
  depz_frame_release(f);
  CHECK(eventually([&] {
    REQUIRE(depz_pipeline_last_error(p, &e) == DEPZ_OK);
    return e.code == DEPZ_OK;
  }));

  // a reopen that fails (twice: the reset's retry) ends the worker with its error
  ls.fail_opens = 2;
  ls.stall = true;
  CHECK(eventually([&] {
    REQUIRE(depz_pipeline_info(p, &info) == DEPZ_OK);
    return info.is_running == 0;
  }));
  REQUIRE(depz_pipeline_last_error(p, &e) == DEPZ_OK);
  CHECK(e.code == DEPZ_E_CAMERA_NOT_FOUND);
  got = DEPZ_OK;
  for (int i = 0; i < 64 && got == DEPZ_OK; i++) {
    depz_frame *queued = nullptr;
    got = depz_pipeline_get(p, -1, &queued);
    if (got == DEPZ_OK) depz_frame_release(queued);
  }
  CHECK(got == DEPZ_E_CAMERA_NOT_FOUND);
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_pipeline_release(p);
  depz_source_release(src);
}

TEST_CASE("no_frames: a reopen that hangs gives up at the limit and stays given up after it ends") {
  // Python: Pipeline._auto_reopen (a camera that sends nothing can block its open); the same
  // behaviour, message and timing
  Context c;
  LiveSource ls;
  depz_source *src = ls.make(c.ctx);
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.no_frames_after_s = 0.3;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, nullptr, 0, &cfg, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  frames_after(p);
  ls.block_open = true;  // the reopen hangs
  ls.stall = true;
  depz_status got = DEPZ_OK;
  for (int i = 0; i < 64 && got == DEPZ_OK; i++) {  // the frames queued before the stall
    depz_frame *queued = nullptr;
    got = depz_pipeline_get(p, 200, &queued);
    if (got == DEPZ_OK) depz_frame_release(queued);
  }
  depz_error_t e{};
  e.struct_size = sizeof e;
  CHECK(eventually([&] {  // set by the worker: no get needed
    REQUIRE(depz_pipeline_last_error(p, &e) == DEPZ_OK);
    return e.code == DEPZ_E_NO_FRAMES && std::string(e.message).find("has not finished") != std::string::npos;
  }));
  depz_frame *f = nullptr;
  const auto t0 = std::chrono::steady_clock::now();
  CHECK(depz_pipeline_get(p, -1, &f) == DEPZ_E_NO_FRAMES);
  CHECK(std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < 1.0);
  CHECK(std::string(last_error().message).find("has not finished in 0.3 s") != std::string::npos);
  CHECK(last_details() == "{\"seconds\": 0.300000, \"camera_resets\": 1}");
  CHECK(ls.opened == 2);
  ls.block_open = false;  // the reopen ends, the stall goes on: still given up, not again
  std::this_thread::sleep_for(std::chrono::milliseconds(1000));
  CHECK(depz_pipeline_get(p, -1, &f) == DEPZ_E_NO_FRAMES);
  CHECK(std::string(last_error().message).find("has not finished") != std::string::npos);
  CHECK(ls.opened == 2);
  ls.stall = false;  // frames again: all cleared
  REQUIRE(depz_pipeline_get(p, 5000, &f) == DEPZ_OK);
  depz_frame_release(f);
  CHECK(eventually([&] {
    REQUIRE(depz_pipeline_last_error(p, &e) == DEPZ_OK);
    return e.code == DEPZ_OK;
  }));
  REQUIRE(depz_pipeline_get(p, -1, &f) == DEPZ_OK);
  depz_frame_release(f);
  CHECK(ls.opened == 2);
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_pipeline_release(p);
  depz_source_release(src);
}

TEST_CASE("no_frames: a stop does not wait for a hung automatic reopen") {
  Context c;
  LiveSource ls;
  depz_source *src = ls.make(c.ctx);
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.no_frames_after_s = 0.2;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, nullptr, 0, &cfg, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  frames_after(p);
  ls.block_open = true;  // the reopen hangs, for 3 s after the stop began
  ls.stall = true;
  CHECK(eventually([&] { return ls.opened == 2; }));
  const auto t0 = std::chrono::steady_clock::now();
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  CHECK(took < 1.0);
  CHECK(ls.block_open.load());  // the open still hangs
  // the stop is done (the worker, the recording, the recalibration, the queue: stop_locked)
  // save the source's close, which would race the open
  depz_pipeline_info_t info{};
  info.struct_size = sizeof info;
  REQUIRE(depz_pipeline_info(p, &info) == DEPZ_OK);
  CHECK(info.is_running == 0);
  depz_frame *f = nullptr;
  CHECK(depz_pipeline_get(p, 100, &f) == DEPZ_E_INVALID_STATE);  // stopped
  const int closed_before = ls.closed.load();
  std::this_thread::sleep_for(std::chrono::milliseconds(3000) - std::chrono::duration_cast<std::chrono::milliseconds>(
                                                                    std::chrono::steady_clock::now() - t0));
  CHECK(ls.block_open.load());
  CHECK(ls.closed.load() == closed_before);  // not closed under the open
  ls.block_open = false;  // the open returns: the reset closes the source
  CHECK(eventually([&] { return ls.closed.load() == closed_before + 1; }));
  CHECK(ls.opened == 2);
  depz_pipeline_release(p);
  depz_source_release(src);
}

TEST_CASE("no_frames: a stall after a stage's error is still handled") {
  // the stage's error stays in last_error (only a frame clears it): the stall is found anyway
  struct Failing {
    std::atomic<bool> fail{false};
    depz_stage *make() {
      depz_stage_vtable_t vt{};
      vt.struct_size = sizeof vt;
      vt.name = "failing";
      vt.streams = DEPZ_STREAM_DEPTH;
      vt.user = this;
      vt.process = [](void *u, depz_frame *) {
        if (static_cast<Failing *>(u)->fail.load()) {
          depz_error_set(DEPZ_E_INVALID_ARGUMENT, "the stage refuses this frame", "{}");
          return static_cast<depz_status>(DEPZ_E_INVALID_ARGUMENT);
        }
        return static_cast<depz_status>(DEPZ_OK);
      };
      depz_stage *st = nullptr;
      REQUIRE(depz_stage_create(&vt, &st) == DEPZ_OK);
      return st;
    }
  } stage;
  Context c;
  LiveSource ls;
  depz_source *src = ls.make(c.ctx);
  depz_stage *st = stage.make();
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.no_frames_after_s = 0.3;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, &st, 1, &cfg, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  frames_after(p);
  stage.fail = true;
  depz_error_t e{};
  e.struct_size = sizeof e;
  CHECK(eventually([&] {
    REQUIRE(depz_pipeline_last_error(p, &e) == DEPZ_OK);
    return e.code == DEPZ_E_INVALID_ARGUMENT;
  }));
  ls.stall = true;
  depz_status got = DEPZ_OK;
  for (int i = 0; i < 64 && got == DEPZ_OK; i++) {
    depz_frame *queued = nullptr;
    got = depz_pipeline_get(p, 200, &queued);
    if (got == DEPZ_OK) depz_frame_release(queued);
  }
  depz_frame *f = nullptr;
  CHECK(depz_pipeline_get(p, -1, &f) == DEPZ_E_NO_FRAMES);
  CHECK(std::string(last_error().message).find("also after") != std::string::npos);
  CHECK(ls.opened == 2);
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_pipeline_release(p);
  depz_stage_release(st);
  depz_source_release(src);
}

TEST_CASE("reset_camera_source: an open that hangs past timeout_ms is DEPZ_E_TIMEOUT, the reopen going on") {
  Context c;
  LiveSource ls;
  depz_source *src = ls.make(c.ctx);
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, nullptr, 0, nullptr, &p) == DEPZ_OK);
  depz_source_release(src);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  frames_after(p);
  ls.block_open = true;
  int32_t reopened = 7;
  const auto t0 = std::chrono::steady_clock::now();
  CHECK(depz_pipeline_reset_camera_source(p, 200, &reopened) == DEPZ_E_TIMEOUT);
  const double waited = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  CHECK(waited >= 0.19);
  CHECK(waited < 2.0);
  CHECK(reopened == 0);
  CHECK(last_error().code == DEPZ_E_TIMEOUT);
  CHECK(last_details() == "{\"timeout_ms\": 200}");
  CHECK(eventually([&] { return ls.closed == 1; }));
  ls.block_open = false;  // the open ends: the reset finishes on its own, frames again
  bool again = false;
  for (int i = 0; i < 100 && !again; i++) {
    depz_frame *f = nullptr;
    if (depz_pipeline_get(p, 100, &f) == DEPZ_OK) {
      depz_frame_release(f);
      again = ls.opened == 2;
    }
  }
  CHECK(again);
  // The open counted is not yet the job's end: a call now may still join that reset.
  // One that returns has seen its job end, so the next call starts a new one.
  REQUIRE(depz_pipeline_reset_camera_source(p, -1, &reopened) == DEPZ_OK);
  const int before = ls.opened;
  // within the time: the result as without a limit
  REQUIRE(depz_pipeline_reset_camera_source(p, 5000, &reopened) == DEPZ_OK);
  CHECK(reopened == 1);
  CHECK(ls.opened == before + 1);
  ls.fail_opens = 2;
  CHECK(depz_pipeline_reset_camera_source(p, 5000, &reopened) == DEPZ_E_CAMERA_NOT_FOUND);
  CHECK(std::string(last_error().message) == "camera LIVE is not attached");
  CHECK(last_details() == "{\"serial\": \"LIVE\"}");
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_pipeline_release(p);  // a reset thread still running would hold it: none is
}

TEST_CASE("reset_camera_source: a call during a reset under way waits for it; stop and release during one") {
  Context c;
  LiveSource ls;
  depz_source *src = ls.make(c.ctx);
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, nullptr, 0, nullptr, &p) == DEPZ_OK);
  depz_source_release(src);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  frames_after(p);

  // (1) a second call (also past the first's limit) starts no second close and reopen
  ls.block_open = true;
  int32_t reopened = 7;
  CHECK(depz_pipeline_reset_camera_source(p, 100, &reopened) == DEPZ_E_TIMEOUT);
  CHECK(depz_pipeline_reset_camera_source(p, 100, &reopened) == DEPZ_E_TIMEOUT);  // waits on the same one
  CHECK(eventually([&] { return ls.closed == 1; }));
  std::atomic<int> second{-1}, second_reopened{-1};
  // (begun: a thread that starts late, on a loaded machine, would call after the reset and start its own)
  std::atomic<bool> begun{false};
  std::thread waiter([&] {
    int32_t r = 7;
    begun = true;
    second = depz_pipeline_reset_camera_source(p, -1, &r);
    second_reopened = r;
  });
  while (!begun) std::this_thread::yield();
  std::this_thread::sleep_for(std::chrono::milliseconds(150));
  CHECK(second.load() == -1);  // still waiting
  ls.block_open = false;
  waiter.join();
  CHECK(second.load() == DEPZ_OK);
  CHECK(second_reopened.load() == 1);  // the first one's result
  CHECK(ls.closed == 1);
  CHECK(ls.opened == 2);
  frames_after(p);

  // (2) stop during a reset past its limit: it does not wait for the hung open (B10); the
  // reset stops the pipeline when its open returns; release then
  ls.block_open = true;
  CHECK(depz_pipeline_reset_camera_source(p, 50, &reopened) == DEPZ_E_TIMEOUT);
  // the reset's thread in its reopen (it holds the pipeline's mutex from its start; on a
  // loaded machine it may not have started within the 50 ms)
  REQUIRE(eventually([&] { return ls.opened.load() == 3; }));
  std::atomic<int> closed_at_return{-1};
  second = second_reopened = -1;
  begun = false;
  std::thread caught([&] {  // a call that waits while the stop comes: nothing reopened, the source closed
    int32_t r = 7;
    begun = true;
    second = depz_pipeline_reset_camera_source(p, -1, &r);
    closed_at_return = ls.closed.load();
    second_reopened = r;
  });
  while (!begun) std::this_thread::yield();
  std::this_thread::sleep_for(std::chrono::milliseconds(150));
  const auto t0 = std::chrono::steady_clock::now();
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  CHECK(std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < 1.0);
  CHECK(ls.closed == 2);  // the reopened source is not closed under its open
  ls.block_open = false;
  caught.join();
  CHECK(second.load() == DEPZ_OK);
  CHECK(second_reopened.load() == 0);
  CHECK(closed_at_return.load() == 3);  // the reset's close, then the stop's (by the reset)
  CHECK(ls.opened == 3);
  REQUIRE(depz_pipeline_reset_camera_source(p, -1, &reopened) == DEPZ_OK);  // stopped: nothing
  CHECK(reopened == 0);
  depz_pipeline_release(p);
}

TEST_CASE("reset_camera_source: the pipeline released while a reset past its limit reopens waits for it") {
  Context c;
  LiveSource ls;
  depz_source *src = ls.make(c.ctx);
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, nullptr, 0, nullptr, &p) == DEPZ_OK);
  depz_source_release(src);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  frames_after(p);
  ls.block_open = true;
  int32_t reopened = 7;
  CHECK(depz_pipeline_reset_camera_source(p, 50, &reopened) == DEPZ_E_TIMEOUT);
  REQUIRE(eventually([&] { return ls.opened.load() == 2; }));  // the reset's thread in its reopen
  // The release waits for the reopen (bounded by the open's own time): no thread of the
  // pipeline outlives it (an unload or an exit right after the release is safe).
  std::atomic<bool> released{false};
  std::thread releaser([&] {
    depz_pipeline_release(p);
    released = true;
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(150));
  CHECK_FALSE(released.load());
  ls.block_open = false;
  releaser.join();
  // when the release has returned: the reopen ended, the pipeline stopped and closed its source
  CHECK(ls.opened == 2);
  CHECK(ls.closed == 2);
}

TEST_CASE("reset_camera_source: a source that is not live is not touched") {
  Context c;
  LiveSource ls;
  ls.live = false;
  depz_source *src = ls.make(c.ctx);
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, nullptr, 0, nullptr, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  frames_after(p);
  int32_t reopened = 7;
  REQUIRE(depz_pipeline_reset_camera_source(p, -1, &reopened) == DEPZ_OK);
  CHECK(reopened == 0);
  CHECK(ls.opened == 1);
  CHECK(ls.closed == 0);
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_pipeline_release(p);
  depz_source_release(src);
}

depz_status last_error_of(depz_pipeline *p) {
  depz_error_t e{};
  e.struct_size = sizeof e;
  REQUIRE(depz_pipeline_last_error(p, &e) == DEPZ_OK);
  return e.code;
}

TEST_CASE("pipeline: pull - a stage runs while a stream it adds is on, one that adds none never") {
  Context c;
  CountingSource cs;
  cs.n = 8;
  CountingStage a, b, none;
  b.streams = DEPZ_STREAM_DISPARITY;
  none.streams = 0;
  depz_source *src = cs.make(c.ctx);
  depz_stage *stages[] = {a.make("a"), b.make("b"), none.make("none")};
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.streams = DEPZ_STREAM_RECTIFIED;
  cfg.output_drop_policy = DEPZ_DROP_BLOCK;
  cfg.max_output_queue = 1;  // the worker runs at most 2 frames ahead of the consumer
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, stages, 3, &cfg, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  for (int i = 0; i < 3; i++) {
    depz_frame *f = nullptr;
    REQUIRE(depz_pipeline_get(p, 1000, &f) == DEPZ_OK);
    depz_frame_release(f);
  }
  // frame 4 waits in the queue, frame 5 for room in it: the worker stops there
  CHECK(eventually([&] { return a.processed == 5; }));
  CHECK(b.processed == 0);
  REQUIRE(depz_pipeline_set_streams(p, DEPZ_STREAM_RECTIFIED | DEPZ_STREAM_DISPARITY, 0) == DEPZ_OK);
  for (int i = 3; i < 8; i++) {
    depz_frame *f = nullptr;
    REQUIRE(depz_pipeline_get(p, 1000, &f) == DEPZ_OK);
    depz_frame_release(f);
  }
  CHECK(a.processed == 8);
  CHECK(b.processed == 3);  // every frame grabbed after the switch (6, 7, 8), none before
  CHECK(none.processed == 0);
  CHECK(none.prepared == 1);  // prepared like any stage
  depz_pipeline_release(p);
  for (depz_stage *st : stages) depz_stage_release(st);
  depz_source_release(src);
}

// depz_pipeline_info's model, variant and engine: the depth stage's (the reference's
// PipelineInfo, filled by DepthStage._pipeline_info from its Stage.info). The expected values
// are the reference's, from a run of the reference SDK: a pipeline without a depth stage has
// model "" and engine None; sgbm 360x640 (build_inference("sgbm", "360x640")) has model
// "sgbm", model_label "SGBM (360x640)" and engine None (a classical matcher needs no engine),
// the C ABI's "" for None. The reference's PipelineInfo has no variant (native only: the
// variant the model was built with).
namespace {

std::string stage_info_text(depz_stage *st) {
  size_t needed = 0;
  depz_stage_info(st, nullptr, 0, &needed);
  REQUIRE(needed > 0);
  std::string text(needed, '\0');
  REQUIRE(depz_stage_info(st, &text[0], text.size(), &needed) == DEPZ_OK);
  return text.c_str();
}

depz_pipeline_info_t pipeline_info_of(depz_pipeline *p) {
  depz_pipeline_info_t pi{};
  pi.struct_size = sizeof pi;
  REQUIRE(depz_pipeline_info(p, &pi) == DEPZ_OK);
  return pi;
}

}  // namespace

TEST_CASE("pipeline info: without a depth stage the model, its variant and engine are empty (the reference's)") {
  Context c;
  CountingSource cs;
  CountingStage a;
  depz_source *src = cs.make(c.ctx);
  depz_stage *stages[] = {a.make("a")};
  for (size_t n : {size_t{0}, size_t{1}}) {  // capture only, and a program's own stage
    CAPTURE(n);
    depz_pipeline *p = nullptr;
    REQUIRE(depz_pipeline_create(src, stages, n, nullptr, &p) == DEPZ_OK);
    const depz_pipeline_info_t pi = pipeline_info_of(p);
    CHECK(std::string(pi.model).empty());  // reference: model ""
    CHECK(std::string(pi.variant).empty());
    CHECK(std::string(pi.engine).empty());  // reference: engine None
    CHECK(std::string(pi.model_label).empty());  // reference: model_label ""
    depz_pipeline_release(p);
  }
  depz_stage_release(stages[0]);
  depz_source_release(src);
}

TEST_CASE("pipeline info: a program's own model names its slug, no variant and no engine") {
  Context c;
  depz_model_vtable_t mv{};
  mv.struct_size = sizeof mv;
  mv.slug = "own-stereo";
  mv.infer = [](void *, const depz_image_t *, const depz_image_t *, float *, int32_t) {
    return static_cast<depz_status>(DEPZ_OK);
  };
  depz_inference *inf = nullptr;
  REQUIRE(depz_inference_create_custom(c.ctx, &mv, &inf) == DEPZ_OK);
  depz_stage *depth = nullptr;
  REQUIRE(depz_depth_stage_create(inf, &depth) == DEPZ_OK);
  depz_inference_release(inf);
  CountingSource cs;
  depz_source *src = cs.make(c.ctx);
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, &depth, 1, nullptr, &p) == DEPZ_OK);
  const depz_pipeline_info_t pi = pipeline_info_of(p);
  CHECK(std::string(pi.model) == "own-stereo");  // the reference: the model's SLUG
  CHECK(std::string(pi.variant).empty());
  CHECK(std::string(pi.engine).empty());  // no engine of the SDK's: None
  CHECK(std::string(pi.model_label) == "own-stereo");  // the reference's InferenceBase.label: its SLUG
  const std::string text = stage_info_text(depth);
  CHECK(text.find("\"model\": \"own-stereo\"") != std::string::npos);
  depz_pipeline_release(p);
  depz_stage_release(depth);
  depz_source_release(src);
}

TEST_CASE("pipeline info: a program's own model's engine and its own label (the reference's InferenceBase.label)") {
  Context c;
  // the reference: a NeuralInferenceBase on an engine "fake" is "<SLUG> on fake"; a model whose
  // class overrides label is that label
  struct Case {
    const char *engine, *label, *want;
  };
  for (const Case &k : {Case{"fake", nullptr, "own-stereo on fake"}, Case{"fake", "", "own-stereo on fake"},
                        Case{"fake", "My stereo (v2)", "My stereo (v2)"}, Case{nullptr, "Mine", "Mine"}}) {
    CAPTURE(k.want);
    depz_model_vtable_t mv{};
    mv.struct_size = sizeof mv;
    mv.slug = "own-stereo";
    mv.engine = k.engine;
    mv.label = k.label;
    mv.infer = [](void *, const depz_image_t *, const depz_image_t *, float *, int32_t) {
      return static_cast<depz_status>(DEPZ_OK);
    };
    depz_inference *inf = nullptr;
    REQUIRE(depz_inference_create_custom(c.ctx, &mv, &inf) == DEPZ_OK);
    depz_inference_info_t ii{};
    ii.struct_size = sizeof ii;
    REQUIRE(depz_inference_info(inf, &ii) == DEPZ_OK);
    CHECK(std::string(ii.label) == k.want);
    depz_stage *depth = nullptr;
    REQUIRE(depz_depth_stage_create(inf, &depth) == DEPZ_OK);
    depz_inference_release(inf);
    CountingSource cs;
    depz_source *src = cs.make(c.ctx);
    depz_pipeline *p = nullptr;
    REQUIRE(depz_pipeline_create(src, &depth, 1, nullptr, &p) == DEPZ_OK);
    const depz_pipeline_info_t pi = pipeline_info_of(p);
    CHECK(std::string(pi.model_label) == k.want);
    CHECK(std::string(pi.engine) == (k.engine ? k.engine : ""));
    depz_pipeline_release(p);
    depz_stage_release(depth);
    depz_source_release(src);
  }
  // an older caller's vtable (struct_size before label): the default rule
  depz_model_vtable_t mv{};
  mv.struct_size = offsetof(depz_model_vtable_t, label);
  mv.slug = "own-stereo";
  mv.engine = "fake";
  mv.label = "never read";
  mv.infer = [](void *, const depz_image_t *, const depz_image_t *, float *, int32_t) {
    return static_cast<depz_status>(DEPZ_OK);
  };
  depz_inference *inf = nullptr;
  REQUIRE(depz_inference_create_custom(c.ctx, &mv, &inf) == DEPZ_OK);
  depz_inference_info_t ii{};
  ii.struct_size = sizeof ii;
  REQUIRE(depz_inference_info(inf, &ii) == DEPZ_OK);
  CHECK(std::string(ii.label) == "own-stereo on fake");
  depz_inference_release(inf);
}

TEST_CASE("pipeline info: sgbm 360x640 - the model, its variant and engine are the depth stage's and the reference's") {
  if (!DEPZ_TEST_WITH_PRIVATE) return;  // the matchers are the closed part's
  Context c;
  depz_inference *inf = nullptr;
  REQUIRE(depz_inference_create(c.ctx, "sgbm", "360x640", nullptr, 0, 0, nullptr, nullptr, &inf) == DEPZ_OK);
  depz_stage *depth = nullptr;
  REQUIRE(depz_depth_stage_create(inf, &depth) == DEPZ_OK);
  depz_inference_release(inf);
  CountingSource cs;
  depz_source *src = cs.make(c.ctx);
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, &depth, 1, nullptr, &p) == DEPZ_OK);
  const depz_pipeline_info_t pi = pipeline_info_of(p);
  CHECK(std::string(pi.model) == "sgbm");       // the reference: PipelineInfo.model "sgbm"
  CHECK(std::string(pi.variant) == "360x640");  // the variant it was built with
  CHECK(std::string(pi.engine).empty());        // the reference: engine None
  CHECK(std::string(pi.model_label) == "SGBM (360x640)");  // the reference's model_label
  // the same as the depth stage's own info (Stage.info)
  const std::string text = stage_info_text(depth);
  INFO(text);
  CHECK(text.find("\"model\": \"sgbm\"") != std::string::npos);
  CHECK(text.find("\"variant\": \"360x640\"") != std::string::npos);
  CHECK(text.find("\"engine\": null") != std::string::npos);
  CHECK(text.find("\"model_label\": \"SGBM (360x640)\"") != std::string::npos);
  depz_pipeline_release(p);
  depz_stage_release(depth);
  depz_source_release(src);
}

// Photo mode (the reference's request_photo / wait_photo / photo_mode): the stages run only on
// the frame a request asks for, which is the photo (is_snapshot); the others go out as previews.
TEST_CASE("pipeline: photo mode - previews, one photo per request, wait_photo drops previews") {
  Context c;
  CountingSource cs;
  // 3 frames, then none until the requests below are made; then it never runs out (wait_photo
  // drops previews as fast as they come)
  cs.n = 3;
  CountingStage a;
  depz_source *src = cs.make(c.ctx);
  depz_stage *st = a.make("a");
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.streams = DEPZ_STREAM_RECTIFIED;
  cfg.output_drop_policy = DEPZ_DROP_BLOCK;
  cfg.max_output_queue = 1;
  cfg.photo_mode = DEPZ_SWITCH_ON;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, &st, 1, &cfg, &p) == DEPZ_OK);
  CHECK(depz_pipeline_request_photo(nullptr) == DEPZ_E_INVALID_ARGUMENT);
  depz_frame *f = nullptr;
  CHECK(depz_pipeline_wait_photo(p, 0, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_pipeline_wait_photo(nullptr, 0, &f) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_pipeline_wait_photo(p, 100, &f) == DEPZ_E_INVALID_STATE);  // not started
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  auto info = [](depz_frame *fr) {
    depz_frame_info_t fi{};
    fi.struct_size = sizeof fi;
    REQUIRE(depz_frame_info(fr, &fi) == DEPZ_OK);
    return fi;
  };
  for (int i = 0; i < 3; i++) {  // previews: the stage does not run
    REQUIRE(depz_pipeline_get(p, 1000, &f) == DEPZ_OK);
    CHECK(info(f).is_snapshot == 0);
    depz_frame_release(f);
  }
  CHECK(a.processed == 0);
  // two requests before the photo is taken: one photo. The worker holds no frame now (the 3 are
  // taken, the source gives none), so both requests are made before it decides on another frame;
  // with frames flowing, the worker may take the first request between the two calls, and the
  // second then asks for a second photo, as in the reference (a request after the photo was
  // taken is a new one) - that is what made this case fail on Windows' scheduler.
  REQUIRE(depz_pipeline_request_photo(p) == DEPZ_OK);
  REQUIRE(depz_pipeline_request_photo(p) == DEPZ_OK);
  cs.n = 1 << 30;
  REQUIRE(depz_pipeline_wait_photo(p, 5000, &f) == DEPZ_OK);
  const depz_frame_info_t photo = info(f);
  CHECK(photo.is_snapshot == 1);
  CHECK(photo.frame_number == 3);  // the first frame after the requests
  depz_frame_release(f);
  CHECK(a.processed == 1);
  // no request: previews only, dropped until the time is up; no time left: at once
  CHECK(depz_pipeline_wait_photo(p, 150, &f) == DEPZ_E_TIMEOUT);
  CHECK(f == nullptr);
  CHECK(depz_pipeline_wait_photo(p, 0, &f) == DEPZ_E_TIMEOUT);
  CHECK(a.processed == 1);
  // another request: another photo, later than the first
  REQUIRE(depz_pipeline_request_photo(p) == DEPZ_OK);
  REQUIRE(depz_pipeline_wait_photo(p, 5000, &f) == DEPZ_OK);
  CHECK(info(f).is_snapshot == 1);
  CHECK(info(f).frame_number > photo.frame_number);
  depz_frame_release(f);
  CHECK(a.processed == 2);
  // out of photo mode: the stages on every frame, no frame a photo, a request does nothing
  REQUIRE(depz_control_set_number(p, DEPZ_SCOPE_PIPELINE, nullptr, "photo_mode", 0) == DEPZ_OK);
  REQUIRE(depz_pipeline_request_photo(p) == DEPZ_OK);
  for (int i = 0; i < 4; i++) {  // (one frame may have been grabbed before the switch)
    REQUIRE(depz_pipeline_get(p, 1000, &f) == DEPZ_OK);
    CHECK(info(f).is_snapshot == 0);
    depz_frame_release(f);
  }
  CHECK(a.processed >= 4);  // the 2 photos and at least 2 of these 4 frames
  CHECK(depz_pipeline_wait_photo(p, 150, &f) == DEPZ_E_TIMEOUT);
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  CHECK(depz_pipeline_wait_photo(p, 100, &f) == DEPZ_E_INVALID_STATE);
  CHECK(depz_pipeline_request_photo(p) == DEPZ_OK);  // the reference: no error when stopped
  depz_pipeline_release(p);
  depz_stage_release(st);
  depz_source_release(src);
}

// get and wait_photo take from one queue: together they are the one consumer. Called at once
// from two threads (a misuse) every frame still goes to exactly one of them, as the
// reference's queue.Queue hands it out: the photo may go to get, and wait_photo then waits on.
TEST_CASE("pipeline: get and wait_photo at once - every frame to one of them, the photo once") {
  Context c;
  CountingSource cs;
  cs.n = 1 << 30;
  CountingStage a;
  depz_source *src = cs.make(c.ctx);
  depz_stage *st = a.make("a");
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.streams = DEPZ_STREAM_RECTIFIED;
  cfg.output_drop_policy = DEPZ_DROP_BLOCK;
  cfg.max_output_queue = 1;
  cfg.photo_mode = DEPZ_SWITCH_ON;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, &st, 1, &cfg, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  std::atomic<int> by_wait{0};
  std::thread waiter([&] {
    depz_frame *f = nullptr;
    if (depz_pipeline_wait_photo(p, 2000, &f) == DEPZ_OK) {
      by_wait++;
      depz_frame_release(f);
    }
  });
  int by_get = 0;
  REQUIRE(depz_pipeline_request_photo(p) == DEPZ_OK);
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(2500);
  while (std::chrono::steady_clock::now() < end) {
    depz_frame *f = nullptr;
    if (depz_pipeline_get(p, 50, &f) != DEPZ_OK) continue;
    depz_frame_info_t fi{};
    fi.struct_size = sizeof fi;
    REQUIRE(depz_frame_info(f, &fi) == DEPZ_OK);
    by_get += fi.is_snapshot;
    depz_frame_release(f);
  }
  waiter.join();
  CHECK(a.processed == 1);              // one request, one photo
  CHECK(by_get + by_wait.load() == 1);  // handed out once, to either
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_pipeline_release(p);
  depz_stage_release(st);
  depz_source_release(src);
}

// Before start (the reference applies a stopped pipeline's controls at once): a request makes
// the first frame the photo; leaving photo mode withdraws it, coming back does not renew it; a
// pipeline without stages never takes a photo.
TEST_CASE("pipeline: photo mode before start - the first frame, withdrawn by leaving, none without stages") {
  Context c;
  for (const int variant : {0, 1, 2}) {
    CAPTURE(variant);
    CountingSource cs;
    cs.n = 4;
    CountingStage a;
    depz_source *src = cs.make(c.ctx);
    depz_stage *st = variant == 2 ? nullptr : a.make("a");
    depz_pipeline_config_t cfg;
    depz_pipeline_config_init(&cfg);
    cfg.streams = DEPZ_STREAM_RECTIFIED;
    cfg.output_drop_policy = DEPZ_DROP_BLOCK;
    cfg.photo_mode = DEPZ_SWITCH_ON;
    depz_pipeline *p = nullptr;
    REQUIRE(depz_pipeline_create(src, variant == 2 ? nullptr : &st, variant == 2 ? 0 : 1, &cfg, &p) == DEPZ_OK);
    REQUIRE(depz_pipeline_request_photo(p) == DEPZ_OK);
    if (variant == 1) {
      REQUIRE(depz_control_set_number(p, DEPZ_SCOPE_PIPELINE, nullptr, "photo_mode", 0) == DEPZ_OK);
      REQUIRE(depz_control_set_number(p, DEPZ_SCOPE_PIPELINE, nullptr, "photo_mode", 1) == DEPZ_OK);
    }
    REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
    depz_frame *f = nullptr;
    if (variant == 0) {
      REQUIRE(depz_pipeline_wait_photo(p, 5000, &f) == DEPZ_OK);
      depz_frame_info_t fi{};
      fi.struct_size = sizeof fi;
      REQUIRE(depz_frame_info(f, &fi) == DEPZ_OK);
      CHECK(fi.frame_number == 0);
      CHECK(fi.is_snapshot == 1);
      depz_frame_release(f);
    } else {
      CHECK(depz_pipeline_wait_photo(p, 300, &f) == DEPZ_E_TIMEOUT);  // the 4 frames: previews
    }
    CHECK(a.processed == (variant == 0 ? 1 : 0));
    depz_pipeline_release(p);
    if (st != nullptr) depz_stage_release(st);
    depz_source_release(src);
  }
}

TEST_CASE("pipeline: a failing stage drops that frame only; a frame through clears last_error; aborted is quiet") {
  Context c;
  CountingSource cs;
  cs.n = 1 << 30;
  CountingStage a, b;
  depz_source *src = cs.make(c.ctx);
  depz_stage *stages[] = {a.make("a"), b.make("b")};
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.streams = DEPZ_STREAM_RECTIFIED;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, stages, 2, &cfg, &p) == DEPZ_OK);
  a.fail_with = DEPZ_E_IO_ERROR;
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  CHECK(eventually([&] { return a.processed >= 3; }));
  CHECK(b.processed == 0);  // no later stage runs on a dropped frame
  depz_frame *f = nullptr;
  CHECK(depz_pipeline_get(p, 50, &f) == DEPZ_E_TIMEOUT);
  CHECK(last_error_of(p) == DEPZ_E_IO_ERROR);
  depz_pipeline_info_t pi{};
  pi.struct_size = sizeof pi;
  REQUIRE(depz_pipeline_info(p, &pi) == DEPZ_OK);
  CHECK(pi.is_running == 1);

  a.fail_with = DEPZ_OK;  // frames get through again: the failure is over
  REQUIRE(depz_pipeline_get(p, 1000, &f) == DEPZ_OK);
  depz_frame_release(f);
  CHECK(last_error_of(p) == DEPZ_OK);
  CHECK(b.processed >= 1);

  a.fail_with = DEPZ_E_ABORTED;  // the stop path: dropped, nothing to tell
  const int a_now = a.processed;
  CHECK(eventually([&] { return a.processed >= a_now + 3; }));
  CHECK(last_error_of(p) == DEPZ_OK);
  depz_pipeline_release(p);
  for (depz_stage *st : stages) depz_stage_release(st);
  depz_source_release(src);
}

// A stage that puts a depth image twice and keeps reading the first one.
struct ReplacingStage {
  std::atomic<int> ok{0}, bad{0};
  depz_stage *make() {
    depz_stage_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.name = "replacing";
    vt.streams = DEPZ_STREAM_DEPTH;
    vt.user = this;
    vt.process = [](void *u, depz_frame *f) {
      auto *s = static_cast<ReplacingStage *>(u);
      std::vector<float> one(8 * 4, 1.0f), two(8 * 4, 2.0f);
      depz_image_t im{};
      im.struct_size = sizeof im;
      im.width = 8;
      im.height = 4;
      im.stride_bytes = 8 * 4;
      im.format = DEPZ_PIX_F32;
      im.data = one.data();
      if (depz_status st = depz_frame_put_image(f, DEPZ_IMAGE_DEPTH, &im)) return st;
      depz_image_t first{};
      first.struct_size = sizeof first;
      if (depz_status st = depz_frame_image(f, DEPZ_IMAGE_DEPTH, &first)) return st;
      im.data = two.data();
      if (depz_status st = depz_frame_put_image(f, DEPZ_IMAGE_DEPTH, &im)) return st;
      // the replaced pixels: still the first image's (ASan: no use after free)
      const auto *px = static_cast<const float *>(first.data);
      bool same = true;
      for (int i = 0; i < 8 * 4; i++) same = same && px[i] == 1.0f;
      (same ? s->ok : s->bad)++;
      return static_cast<depz_status>(DEPZ_OK);
    };
    depz_stage *st = nullptr;
    REQUIRE(depz_stage_create(&vt, &st) == DEPZ_OK);
    return st;
  }
};

TEST_CASE("frames: the pixels of an image a stage replaced stay valid while the frame lives") {
  Context c;
  CountingSource cs;
  ReplacingStage r;
  depz_source *src = cs.make(c.ctx);
  depz_stage *st = r.make();
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, &st, 1, nullptr, &p) == DEPZ_OK);  // the default streams: depth
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  depz_frame *f = nullptr;
  REQUIRE(depz_pipeline_get(p, 1000, &f) == DEPZ_OK);
  depz_image_t d{};
  d.struct_size = sizeof d;
  REQUIRE(depz_frame_image(f, DEPZ_IMAGE_DEPTH, &d) == DEPZ_OK);
  CHECK(static_cast<const float *>(d.data)[0] == 2.0f);  // the frame carries the last one put
  CHECK(r.ok >= 1);
  CHECK(r.bad == 0);
  depz_frame_release(f);
  depz_pipeline_release(p);
  depz_stage_release(st);
  depz_source_release(src);
}

TEST_CASE("decode: a program's source's bytes, as a grabbed frame's; what does not decode is unavailable") {
  // YUYV 4 x 2, grey (Y 128, U = V = 128): BT.601 video range, as OpenCV's YUV2BGR_YUYV:
  // (128 - 16) * 255 / 219 = 130.4, B = G = R = 130
  std::vector<unsigned char> yuyv(4 * 2 * 2, 128);
  depz_frame *f = nullptr;
  depz_decode_options_t o;
  depz_decode_options_init(&o);
  CHECK((o.eye_rotations_deg[0] == 0 && o.eye_rotations_deg[1] == 0));
  CHECK(o.eyes_swapped == 0);
  CHECK(o.is_stereo == 0);
  REQUIRE(depz_decode_bgr(yuyv.data(), yuyv.size(), "yuyv", 4, 2, nullptr, &f) == DEPZ_OK);  // NULL: the defaults
  depz_image_t raw{};
  raw.struct_size = sizeof raw;
  REQUIRE(depz_frame_image(f, DEPZ_IMAGE_RAW, &raw) == DEPZ_OK);
  CHECK(raw.width == 4);
  CHECK(raw.height == 2);
  CHECK(raw.format == DEPZ_PIX_BGR8);
  const auto *px = static_cast<const unsigned char *>(raw.data);
  CHECK(px[0] == 130);
  CHECK(px[1] == 130);
  CHECK(px[2] == 130);
  CHECK(depz_frame_put_image(f, DEPZ_IMAGE_DEPTH, &raw) == DEPZ_E_INVALID_STATE);  // handed out
  depz_frame_release(f);
  // turned eyes: two 2 x 2 eyes of a 4 x 2 stereo frame stay 4 x 2; one eye 4 x 2 becomes 2 x 4
  o.eye_rotations_deg[0] = o.eye_rotations_deg[1] = 90;
  o.is_stereo = 1;
  REQUIRE(depz_decode_bgr(yuyv.data(), yuyv.size(), "YUYV", 4, 2, &o, &f) == DEPZ_OK);
  REQUIRE(depz_frame_image(f, DEPZ_IMAGE_RAW, &raw) == DEPZ_OK);
  CHECK(raw.width == 4);
  CHECK(raw.height == 2);
  depz_frame_release(f);
  o.is_stereo = 0;
  REQUIRE(depz_decode_bgr(yuyv.data(), yuyv.size(), "YUYV", 4, 2, &o, &f) == DEPZ_OK);
  REQUIRE(depz_frame_image(f, DEPZ_IMAGE_RAW, &raw) == DEPZ_OK);
  CHECK(raw.width == 2);
  CHECK(raw.height == 4);
  depz_frame_release(f);
  // swapped halves (the Ultra Short Varius V): the left eye is the frame's right half, here
  // the bright one (Y 200; the left half Y 50); each eye turned its own way
  std::vector<unsigned char> halves(4 * 2 * 2, 128);
  for (int y = 0; y < 2; y++)
    for (int x = 0; x < 4; x++) halves[static_cast<size_t>(y * 8 + x * 2)] = x < 2 ? 50 : 200;
  const auto left_px = [&](const depz_decode_options_t &opt) {
    depz_frame *g = nullptr;
    REQUIRE(depz_decode_bgr(halves.data(), halves.size(), "YUYV", 4, 2, &opt, &g) == DEPZ_OK);
    depz_image_t im{};
    im.struct_size = sizeof im;
    REQUIRE(depz_frame_image(g, DEPZ_IMAGE_RAW, &im) == DEPZ_OK);
    const auto *p = static_cast<const unsigned char *>(im.data);
    const int first = p[0], last = p[(im.width - 1) * 3];
    CHECK(im.width == 4);
    CHECK(im.height == 2);
    depz_frame_release(g);
    return std::make_pair(first, last);
  };
  depz_decode_options_t lay;
  depz_decode_options_init(&lay);
  lay.is_stereo = 1;
  lay.eye_rotations_deg[0] = -90;
  lay.eye_rotations_deg[1] = 90;
  auto [a, b] = left_px(lay);
  CHECK((a < 128 && b > 128));  // not swapped: dark left, bright right
  lay.eyes_swapped = 1;
  std::tie(a, b) = left_px(lay);
  CHECK((a > 128 && b < 128));  // swapped: the bright half is the left eye
  lay.eye_rotations_deg[0] = lay.eye_rotations_deg[1] = 0;
  std::tie(a, b) = left_px(lay);
  CHECK((a > 128 && b < 128));  // swapped without a turn
  // one eye turned and the other not: refused (the reference's message)
  lay.eye_rotations_deg[0] = 90;
  CHECK(depz_decode_bgr(halves.data(), halves.size(), "YUYV", 4, 2, &lay, &f) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(std::string(last_error().message) ==
        "eye rotations must be two of (0, 90, -90), both 0 or both turned, got (90, 0)");
  // a short payload, a corrupt JPEG, empty bytes: a dropped frame (the reference's None)
  CHECK(depz_decode_bgr(yuyv.data(), yuyv.size() - 1, "YUYV", 4, 2, nullptr, &f) == DEPZ_E_UNAVAILABLE);
  CHECK(f == nullptr);
  const char junk[] = "not a jpeg";
  CHECK(depz_decode_bgr(junk, sizeof junk, "MJPG", 0, 0, nullptr, &f) == DEPZ_E_UNAVAILABLE);
  CHECK(depz_decode_bgr(nullptr, 0, "MJPG", 0, 0, nullptr, &f) == DEPZ_E_UNAVAILABLE);
  // every fourcc but YUYV is read as MJPEG, as the reference's decode_to_bgr
  CHECK(depz_decode_bgr(junk, sizeof junk, "H264", 0, 0, nullptr, &f) == DEPZ_E_UNAVAILABLE);
  // a rotation it does not know: refused for a picture, a dropped frame stays one
  o.eye_rotations_deg[0] = o.eye_rotations_deg[1] = 45;
  CHECK(depz_decode_bgr(junk, sizeof junk, "MJPG", 0, 0, &o, &f) == DEPZ_E_UNAVAILABLE);
  CHECK(depz_decode_bgr(yuyv.data(), yuyv.size(), "YUYV", 4, 2, &o, &f) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(f == nullptr);
  depz_decode_options_t unset{};
  CHECK(depz_decode_bgr(yuyv.data(), yuyv.size(), "YUYV", 4, 2, &unset, &f) == DEPZ_E_UNSUPPORTED_VERSION);
  CHECK(depz_decode_bgr(junk, sizeof junk, "MJPG", 0, 0, nullptr, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_decode_bgr(junk, sizeof junk, nullptr, 0, 0, nullptr, &f) == DEPZ_E_INVALID_ARGUMENT);
}

TEST_CASE("start: a cancelled progress is aborted before the source opens") {
  Context c;
  CountingSource cs;
  depz_source *src = cs.make(c.ctx);
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, nullptr, 0, nullptr, &p) == DEPZ_OK);
  auto cancel = [](void *, const depz_progress_event_t *) -> int32_t { return 1; };
  CHECK(depz_pipeline_start(p, cancel, nullptr) == DEPZ_E_ABORTED);
  CHECK(last_error().code == DEPZ_E_ABORTED);
  // the camera step begins before the open; a cancel there leaves the source as it was (never opened, so
  // nothing to close)
  CHECK(cs.opened == 0);
  CHECK(cs.closed == 0);
  depz_pipeline_release(p);
  depz_source_release(src);
}

TEST_CASE("vtables: required callbacks and struct_size") {
  depz_stage_vtable_t vt{};
  depz_stage *s = nullptr;
  CHECK(depz_stage_create(&vt, &s) == DEPZ_E_UNSUPPORTED_VERSION);
  vt.struct_size = sizeof vt;
  vt.name = "x";
  CHECK(depz_stage_create(&vt, &s) == DEPZ_E_INVALID_ARGUMENT);  // no process
  CHECK(s == nullptr);
}

TEST_CASE("engines: a registry of slugs") {
  depz_engine_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.slug = "abi-test-engine";
  vt.open = [](void *, const char *, void **session) {
    *session = nullptr;
    return static_cast<depz_status>(DEPZ_OK);
  };
  vt.run = [](void *, const depz_tensor_t *, size_t, depz_tensor_t *, size_t) {
    return static_cast<depz_status>(DEPZ_OK);
  };
  vt.close = [](void *) {};
  static int released = 0;
  vt.release = [](void *) { released++; };
  REQUIRE(depz_engine_register(&vt) == DEPZ_OK);
  CHECK(depz_engine_register(&vt) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(released == 0);  // a refused registration does not release
  depz_engine_session *s = nullptr;
  REQUIRE(depz_engine_open("abi-test-engine", "m", &s) == DEPZ_OK);
  CHECK(depz_engine_unregister("abi-test-engine") == DEPZ_OK);
  CHECK(released == 0);  // a session still uses it
  depz_engine_session_release(s);
  CHECK(released == 1);
  CHECK(depz_engine_unregister("abi-test-engine") == DEPZ_E_NOT_FOUND);
  CHECK(depz_engine_open("abi-test-engine", "m", &s) == DEPZ_E_INVALID_ARGUMENT);  // no such engine now
}

TEST_CASE("an own stereo model run without a right eye decides itself, as the reference's DepthInferenceBase.submit") {
  Context c;
  depz_model_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.slug = "own-pair";
  int without = 0;
  vt.user = &without;
  vt.infer = [](void *user, const depz_image_t *, const depz_image_t *right, float *out, int32_t) {
    if (right == nullptr) ++*static_cast<int *>(user);
    out[0] = 7.0f;
    return static_cast<depz_status>(DEPZ_OK);
  };
  depz_inference *inf = nullptr;
  REQUIRE(depz_inference_create_custom(c.ctx, &vt, &inf) == DEPZ_OK);
  const std::vector<uint8_t> bgr(2 * 2 * 3, 0);
  depz_image_t im{};
  im.struct_size = sizeof im;
  im.width = im.height = 2;
  im.stride_bytes = 6;
  im.format = DEPZ_PIX_BGR8;
  im.data = bgr.data();
  std::vector<float> out(4, 0.0f);
  CHECK(depz_inference_infer(inf, &im, nullptr, out.data(), 8) == DEPZ_OK);
  CHECK(without == 1);
  CHECK(out[0] == 7.0f);
  CHECK(depz_inference_infer(inf, &im, &im, out.data(), 8) == DEPZ_OK);
  CHECK(without == 1);
  depz_inference_release(inf);
}

TEST_CASE("an own model: the depth stage needs two eyes for a stereo model") {
  Context c;
  depz_model_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.slug = "stereo-only";
  vt.infer = [](void *, const depz_image_t *, const depz_image_t *, float *, int32_t) {
    return static_cast<depz_status>(DEPZ_OK);
  };
  depz_inference *inf = nullptr;
  REQUIRE(depz_inference_create_custom(c.ctx, &vt, &inf) == DEPZ_OK);
  depz_stage *depth = nullptr;
  REQUIRE(depz_depth_stage_create(inf, &depth) == DEPZ_OK);
  depz_inference_release(inf);  // the stage holds it

  depz_source_vtable_t sv{};
  sv.struct_size = sizeof sv;
  sv.open = [](void *, depz_source_info_t *info) {
    info->width = 8;
    info->height = 4;
    info->is_stereo = 0;
    return static_cast<depz_status>(DEPZ_OK);
  };
  sv.grab = [](void *, int32_t, depz_image_t *, int64_t *) { return static_cast<depz_status>(DEPZ_E_TIMEOUT); };
  depz_source *mono = nullptr;
  REQUIRE(depz_source_create_custom(c.ctx, &sv, &mono) == DEPZ_OK);
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(mono, &depth, 1, nullptr, &p) == DEPZ_OK);
  CHECK(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_E_MODEL_NEEDS_STEREO);
  depz_pipeline_release(p);
  depz_stage_release(depth);
  depz_source_release(mono);
}

// ---- an own model's asynchronous runs (depz_model_vtable_t submit / wait / complete / cancel) ----

// A model whose runs stay in flight until the test lets them end (the reference's
// _HeldEngine): every run ends with one complete or one cancel (counted per run).
struct HeldModel {
  struct Run {
    int id;
    bool released = false;  // the test let it end
    int completes = 0, cancels = 0;
  };
  std::mutex mu;
  std::condition_variable cv;
  std::vector<std::unique_ptr<Run>> runs;
  int fail_wait_of = -1;     // this run's wait fails
  int infers = 0, model_releases = 0;
  int bad_calls = 0;  // callbacks' checks (they run on the library's threads)
  int ended_before_release = -1;  // runs ended when release came

  int submitted() {
    std::lock_guard<std::mutex> lock(mu);
    return static_cast<int>(runs.size());
  }
  int in_flight() {
    std::lock_guard<std::mutex> lock(mu);
    int n = 0;
    for (const auto &r : runs) n += (r->completes + r->cancels) == 0 ? 1 : 0;
    return n;
  }
  void release_oldest() {
    {
      std::lock_guard<std::mutex> lock(mu);
      for (auto &r : runs)
        if (!r->released) {
          r->released = true;
          break;
        }
    }
    cv.notify_all();
  }
  void release_all() {
    {
      std::lock_guard<std::mutex> lock(mu);
      for (auto &r : runs) r->released = true;
    }
    cv.notify_all();
  }

  depz_model_vtable_t vtable(int32_t runs_at_once) {
    depz_model_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.slug = "held";
    vt.user = this;
    vt.max_concurrent_runs = runs_at_once;
    vt.infer = [](void *u, const depz_image_t *, const depz_image_t *, float *, int32_t) {
      static_cast<HeldModel *>(u)->infers++;
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.submit = [](void *u, const depz_image_t *left, const depz_image_t *right, void **run) {
      auto *m = static_cast<HeldModel *>(u);
      std::lock_guard<std::mutex> lock(m->mu);
      if (left == nullptr || right == nullptr) m->bad_calls++;  // a stereo model gets both canvases
      m->runs.push_back(std::make_unique<Run>(Run{static_cast<int>(m->runs.size())}));
      *run = m->runs.back().get();
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.wait = [](void *u, void *run, int32_t timeout_ms) {
      auto *m = static_cast<HeldModel *>(u);
      auto *r = static_cast<Run *>(run);
      std::unique_lock<std::mutex> lock(m->mu);
      if (timeout_ms < 0) m->bad_calls++;  // always bounded
      if (!m->cv.wait_for(lock, std::chrono::milliseconds(timeout_ms), [&] { return r->released; }))
        return static_cast<depz_status>(DEPZ_E_TIMEOUT);
      if (r->id == m->fail_wait_of) {
        depz_error_set(DEPZ_E_IO_ERROR, "the held run failed", nullptr);
        return static_cast<depz_status>(DEPZ_E_IO_ERROR);
      }
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.complete = [](void *u, void *run, float *out, int32_t stride) {
      auto *m = static_cast<HeldModel *>(u);
      auto *r = static_cast<Run *>(run);
      std::lock_guard<std::mutex> lock(m->mu);
      r->completes++;
      for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 8; ++x)
          reinterpret_cast<float *>(reinterpret_cast<unsigned char *>(out) + y * stride)[x] =
              static_cast<float>(r->id + 1);
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.cancel = [](void *u, void *run) {
      auto *m = static_cast<HeldModel *>(u);
      std::lock_guard<std::mutex> lock(m->mu);
      static_cast<Run *>(run)->cancels++;
    };
    vt.release = [](void *u) {
      auto *m = static_cast<HeldModel *>(u);
      std::lock_guard<std::mutex> lock(m->mu);
      m->model_releases++;
      m->ended_before_release = 0;
      for (const auto &r : m->runs) m->ended_before_release += (r->completes + r->cancels) == 1 ? 1 : 0;
    };
    return vt;
  }
};

// A pipeline on a held model: a counting source of n frames, the disparity stream.
struct HeldPipeline {
  CountingSource cs;
  depz_pipeline *p = nullptr;
  HeldPipeline(depz_context *ctx, const depz_model_vtable_t &vt, int frames, int32_t pipeline_depth) {
    cs.n = frames;
    depz_inference *inf = nullptr;
    REQUIRE(depz_inference_create_custom(ctx, &vt, &inf) == DEPZ_OK);
    depz_stage *depth = nullptr;
    REQUIRE(depz_depth_stage_create(inf, &depth) == DEPZ_OK);
    depz_inference_release(inf);
    depz_source *src = cs.make(ctx);
    depz_pipeline_config_t cfg;
    depz_pipeline_config_init(&cfg);
    cfg.output_drop_policy = DEPZ_DROP_BLOCK;
    cfg.max_output_queue = 64;
    cfg.streams = DEPZ_STREAM_DISPARITY;
    cfg.pipeline_depth = pipeline_depth;
    REQUIRE(depz_pipeline_create(src, &depth, 1, &cfg, &p) == DEPZ_OK);
    depz_stage_release(depth);
    depz_source_release(src);
    REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  }
  ~HeldPipeline() {
    depz_pipeline_stop(p);
    depz_pipeline_release(p);
  }
  // (frame number, the map's first value) of what comes out in wait_ms.
  std::vector<std::pair<int64_t, float>> take(size_t count, int32_t wait_ms) {
    std::vector<std::pair<int64_t, float>> got;
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(wait_ms);
    while (got.size() < count && std::chrono::steady_clock::now() < until) {
      depz_frame *f = nullptr;
      if (depz_pipeline_get(p, 20, &f) != DEPZ_OK) continue;
      depz_frame_info_t info{};
      info.struct_size = sizeof info;
      REQUIRE(depz_frame_info(f, &info) == DEPZ_OK);
      depz_image_t map{};
      map.struct_size = sizeof map;
      REQUIRE(depz_frame_image(f, DEPZ_IMAGE_DISPARITY, &map) == DEPZ_OK);
      got.emplace_back(info.frame_number, *static_cast<const float *>(map.data));
      depz_frame_release(f);
    }
    return got;
  }
};

bool eventually(const std::function<bool()> &ok, int ms = 3000) {
  const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  while (std::chrono::steady_clock::now() < until) {
    if (ok()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return ok();
}

TEST_CASE("an own model's asynchronous runs: all four or none") {
  Context c;
  HeldModel m;
  depz_model_vtable_t vt = m.vtable(1);
  vt.wait = nullptr;
  vt.cancel = nullptr;
  depz_inference *inf = nullptr;
  CHECK(depz_inference_create_custom(c.ctx, &vt, &inf) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(inf == nullptr);
  CHECK(last_details() == "{\"vtable\": \"submit,wait,complete,cancel\", \"missing\": [\"wait\", \"cancel\"]}");
  CHECK(m.model_releases == 0);  // a refused vtable is not released
  vt = m.vtable(1);
  vt.infer = nullptr;  // infer stays required
  CHECK(depz_inference_create_custom(c.ctx, &vt, &inf) == DEPZ_E_INVALID_ARGUMENT);
}

TEST_CASE("an own model's asynchronous runs overlap, frames in order; the default depth is runs + 1") {
  Context c;
  HeldModel m;
  {
    HeldPipeline hp(c.ctx, m.vtable(2), 12, 0);
    REQUIRE(eventually([&] { return m.in_flight() == 3; }));  // max_concurrent_runs 2, + 1
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(m.submitted() == 3);  // nothing more while none ends
    depz_pipeline_metrics_t mt{};
    mt.struct_size = sizeof mt;
    REQUIRE(depz_pipeline_metrics(hp.p, &mt) == DEPZ_OK);
    CHECK(mt.inference_in_flight == 3);
    CHECK(hp.take(1, 50).empty());
    m.release_oldest();  // one ends: its frame comes out, one more is submitted
    const auto first = hp.take(1, 3000);
    REQUIRE(first.size() == 1);
    CHECK(first[0].second == 1.0f);
    REQUIRE(eventually([&] { return m.submitted() == 4; }));
    m.release_all();
    std::vector<std::pair<int64_t, float>> all = first;
    for (int i = 0; i < 40 && all.size() < 12; ++i) {
      m.release_all();
      for (auto &x : hp.take(12 - all.size(), 100)) all.push_back(x);
    }
    REQUIRE(all.size() == 12);
    for (size_t i = 1; i < all.size(); ++i) {
      CHECK(all[i].first > all[i - 1].first);    // frame order
      CHECK(all[i].second == all[i - 1].second + 1.0f);  // completed in submit order
    }
    CHECK(m.infers == 0);  // the pipeline's path is the four
  }
  std::lock_guard<std::mutex> lock(m.mu);
  CHECK(m.bad_calls == 0);
  for (const auto &r : m.runs) CHECK(r->completes + r->cancels == 1);
}

TEST_CASE("an own model's asynchronous runs: pipeline_depth caps them") {
  Context c;
  HeldModel m;
  HeldPipeline hp(c.ctx, m.vtable(2), 12, 1);
  REQUIRE(eventually([&] { return m.submitted() == 1; }));
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  CHECK(m.submitted() == 1);
  m.release_all();
}

TEST_CASE("an own model's asynchronous runs: a failed wait cancels its run and fails one frame") {
  Context c;
  HeldModel m;
  m.fail_wait_of = 1;
  {
    HeldPipeline hp(c.ctx, m.vtable(1), 4, 0);
    std::vector<std::pair<int64_t, float>> all;
    for (int i = 0; i < 100 && all.size() < 3; ++i) {
      m.release_all();
      for (auto &x : hp.take(3 - all.size(), 30)) all.push_back(x);
    }
    REQUIRE(all.size() == 3);
    CHECK(all[0].second == 1.0f);
    CHECK(all[1].second == 3.0f);  // run 1's frame failed, the others came out
    CHECK(all[2].second == 4.0f);
    std::lock_guard<std::mutex> lock(m.mu);
    CHECK(m.runs[1]->cancels == 1);
    CHECK(m.runs[1]->completes == 0);
  }
}

TEST_CASE("an own model's asynchronous runs: stop with runs held cancels each, then release") {
  Context c;
  HeldModel m;
  {
    HeldPipeline hp(c.ctx, m.vtable(2), 12, 0);
    REQUIRE(eventually([&] { return m.in_flight() == 3; }));
    // the waits keep giving DEPZ_E_TIMEOUT: stop must see it and not hang
  }
  std::lock_guard<std::mutex> lock(m.mu);
  CHECK(m.model_releases == 1);
  CHECK(m.ended_before_release == static_cast<int>(m.runs.size()));
  for (const auto &r : m.runs) {
    CHECK(r->completes == 0);
    CHECK(r->cancels == 1);
  }
}

TEST_CASE("an own model of an older struct_size (no asynchronous four) runs infer") {
  Context c;
  HeldModel m;
  depz_model_vtable_t vt = m.vtable(2);
  vt.struct_size = offsetof(depz_model_vtable_t, submit);
  vt.infer = [](void *u, const depz_image_t *, const depz_image_t *, float *out, int32_t stride) {
    static_cast<HeldModel *>(u)->infers++;
    for (int y = 0; y < 4; ++y)
      for (int x = 0; x < 8; ++x) reinterpret_cast<float *>(reinterpret_cast<unsigned char *>(out) + y * stride)[x] = 7.0f;
    return static_cast<depz_status>(DEPZ_OK);
  };
  {
    HeldPipeline hp(c.ctx, vt, 3, 0);
    const auto got = hp.take(3, 3000);
    REQUIRE(got.size() == 3);
    CHECK(got[0].second == 7.0f);
  }
  CHECK(m.submitted() == 0);
  CHECK(m.infers == 3);
}

TEST_CASE("the depth stage writes a model's NaN, infinity and negative values as 0 (R10 M3)") {
  Context c;
  depz_model_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.slug = "odd-values";
  vt.infer = [](void *, const depz_image_t *, const depz_image_t *, float *out, int32_t stride) {
    const float odd[8] = {2.5f, std::nanf(""), INFINITY, -INFINITY, -3.0f, 0.0f, 1e-3f, 7.0f};
    for (int y = 0; y < 4; ++y) {
      auto *row = reinterpret_cast<float *>(reinterpret_cast<unsigned char *>(out) + y * stride);
      for (int x = 0; x < 8; ++x) row[x] = odd[x];
    }
    return static_cast<depz_status>(DEPZ_OK);
  };
  depz_inference *inf = nullptr;
  REQUIRE(depz_inference_create_custom(c.ctx, &vt, &inf) == DEPZ_OK);
  depz_stage *depth = nullptr;
  REQUIRE(depz_depth_stage_create(inf, &depth) == DEPZ_OK);
  depz_inference_release(inf);  // the stage holds it: inf stays valid while the pipeline exists
  CountingSource cs;
  depz_source *src = cs.make(c.ctx);
  depz_pipeline *p = nullptr;
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.output_drop_policy = DEPZ_DROP_BLOCK;
  cfg.streams = DEPZ_STREAM_DISPARITY;  // a stage's default stream is depth (the reference's)
  REQUIRE(depz_pipeline_create(src, &depth, 1, &cfg, &p) == DEPZ_OK);
  depz_stage_release(depth);
  depz_source_release(src);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  depz_frame *f = nullptr;
  REQUIRE(depz_pipeline_get(p, 1000, &f) == DEPZ_OK);
  depz_image_t map{};
  map.struct_size = sizeof map;
  REQUIRE(depz_frame_image(f, DEPZ_IMAGE_DISPARITY, &map) == DEPZ_OK);
  REQUIRE(map.width == 8);
  const float want[8] = {2.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1e-3f, 7.0f};
  for (int y = 0; y < map.height; ++y) {
    const auto *row = reinterpret_cast<const float *>(static_cast<const unsigned char *>(map.data) + y * map.stride_bytes);
    for (int x = 0; x < 8; ++x) CHECK(row[x] == want[x]);
  }
  depz_frame_release(f);
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_pipeline_release(p);
}

TEST_CASE("an inference's disparity facts: the catalog's for its slug, else the own model's, else none") {
  Context c;
  depz_model_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.infer = [](void *, const depz_image_t *, const depz_image_t *, float *, int32_t) {
    return static_cast<depz_status>(DEPZ_OK);
  };
  auto ceiling = [&](const char *slug, double own, uint32_t size = sizeof(depz_model_vtable_t)) {
    depz_model_vtable_t v = vt;
    v.struct_size = size;
    v.slug = slug;
    v.max_disparity_px = own;
    depz_inference *inf = nullptr;
    REQUIRE(depz_inference_create_custom(c.ctx, &v, &inf) == DEPZ_OK);
    depz_inference_info_t info{};
    info.struct_size = sizeof info;
    REQUIRE(depz_inference_info(inf, &info) == DEPZ_OK);
    depz_inference_release(inf);
    return info.max_disparity_px;
  };
  // contracts/models.json: lite-any-stereo 188, c-fast-foundationstereo 320, sgbm none; a slug
  // of the catalog takes the catalog's, whatever the model declares (the reference's _catalog_fact)
  CHECK(ceiling("lite-any-stereo", 0.0) == 188.0);
  CHECK(ceiling("c-fast-foundationstereo", 50.0) == 320.0);
  CHECK(ceiling("sgbm", 50.0) == 0.0);
  CHECK(ceiling("my-own-model", 0.0) == 0.0);
  CHECK(ceiling("my-own-model", 96.5) == 96.5);
  // a vtable of before max_disparity_px: none
  CHECK(ceiling("my-own-model", 96.5, static_cast<uint32_t>(offsetof(depz_model_vtable_t, max_disparity_px))) ==
        0.0);
  for (const double bad : {-1.0, std::nan(""), HUGE_VAL}) {
    depz_model_vtable_t v = vt;
    v.slug = "my-own-model";
    v.max_disparity_px = bad;
    depz_inference *inf = nullptr;
    CHECK(depz_inference_create_custom(c.ctx, &v, &inf) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(inf == nullptr);
  }
  // disparity_offset_verified: the catalog's for its slug (lite-any-stereo: verified;
  // c-fast-foundationstereo, sgbm: not), else 0 (an own model cannot declare it)
  auto verified = [&](const char *slug) {
    depz_model_vtable_t v = vt;
    v.slug = slug;
    depz_inference *inf = nullptr;
    REQUIRE(depz_inference_create_custom(c.ctx, &v, &inf) == DEPZ_OK);
    depz_inference_info_t info{};
    info.struct_size = sizeof info;
    info.disparity_offset_verified = -1;
    REQUIRE(depz_inference_info(inf, &info) == DEPZ_OK);
    depz_inference_release(inf);
    return info.disparity_offset_verified;
  };
  CHECK(verified("lite-any-stereo") == 1);
  CHECK(verified("lite-any-stereo-m") == 1);
  CHECK(verified("c-fast-foundationstereo") == 0);
  CHECK(verified("sgbm") == 0);
  CHECK(verified("my-own-model") == 0);
  // an info struct of before max_disparity_px: the library writes no further
  depz_model_vtable_t v = vt;
  v.slug = "lite-any-stereo";
  depz_inference *inf = nullptr;
  REQUIRE(depz_inference_create_custom(c.ctx, &v, &inf) == DEPZ_OK);
  depz_inference_info_t old{};
  old.max_disparity_px = -7.0;
  old.struct_size = static_cast<uint32_t>(offsetof(depz_inference_info_t, max_disparity_px));
  REQUIRE(depz_inference_info(inf, &old) == DEPZ_OK);
  CHECK(old.max_disparity_px == -7.0);
  depz_inference_info_t before_verified{};
  before_verified.disparity_offset_verified = -7;
  before_verified.struct_size = static_cast<uint32_t>(offsetof(depz_inference_info_t, disparity_offset_verified));
  REQUIRE(depz_inference_info(inf, &before_verified) == DEPZ_OK);
  CHECK(before_verified.max_disparity_px == 188.0);
  CHECK(before_verified.disparity_offset_verified == -7);
  depz_inference_release(inf);
}

TEST_CASE("an inference: warmup and set_intrinsics reach the model's callbacks") {
  Context c;
  struct Seen {
    int warmups = 0;
    double fx = 0, fy = 0, cx = 0, cy = 0;
  };
  static Seen seen;
  seen = Seen{};
  depz_model_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.slug = "callbacks";
  vt.mono = 1;
  vt.infer = [](void *, const depz_image_t *, const depz_image_t *, float *, int32_t) {
    return static_cast<depz_status>(DEPZ_OK);
  };
  depz_inference *bare = nullptr;
  REQUIRE(depz_inference_create_custom(c.ctx, &vt, &bare) == DEPZ_OK);
  CHECK(depz_inference_warmup(bare) == DEPZ_OK);  // none given: nothing
  CHECK(depz_inference_set_intrinsics(bare, 1, 2, 3, 4) == DEPZ_OK);
  depz_inference_release(bare);
  vt.warmup = [](void *) {
    seen.warmups++;
    return static_cast<depz_status>(DEPZ_OK);
  };
  vt.set_intrinsics = [](void *, double fx, double fy, double cx, double cy) {
    seen.fx = fx;
    seen.fy = fy;
    seen.cx = cx;
    seen.cy = cy;
    return fx < 0 ? static_cast<depz_status>(DEPZ_E_INVALID_ARGUMENT) : static_cast<depz_status>(DEPZ_OK);
  };
  depz_inference *inf = nullptr;
  REQUIRE(depz_inference_create_custom(c.ctx, &vt, &inf) == DEPZ_OK);
  CHECK(depz_inference_warmup(inf) == DEPZ_OK);
  CHECK(seen.warmups == 1);
  CHECK(depz_inference_set_intrinsics(inf, 600.5, 601.25, 320, 240) == DEPZ_OK);
  CHECK(seen.fx == 600.5);
  CHECK(seen.fy == 601.25);
  CHECK(seen.cx == 320);
  CHECK(seen.cy == 240);
  CHECK(depz_inference_set_intrinsics(inf, -1, 1, 0, 0) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_inference_warmup(nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_inference_set_intrinsics(nullptr, 1, 1, 0, 0) == DEPZ_E_INVALID_ARGUMENT);
  depz_inference_release(inf);
}

TEST_CASE("depz.hpp: DepzError carries the code, message and details") {
  CHECK(static_cast<depz_status>(depz::ErrorCode::CAMERA_BUSY) == DEPZ_E_CAMERA_BUSY);
  CHECK(std::string(depz::code_name(depz::ErrorCode::UNSUPPORTED_VERSION)) == "unsupported_version");
  // a cache of its own (the host's may hold the model) and a mirror that has no files: create
  // downloads on first use (n/8d), never from the registry here
  const std::filesystem::path cache =
      std::filesystem::temp_directory_path() /
      ("depz-abi-hpp-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  const std::string cache_text = cache.string();
  depz_config_t cfg;
  depz_config_init(&cfg);
  cfg.cache_dir = cache_text.c_str();
  depz::Context ctx = depz::Context::create(&cfg);
  depz_inference_config_t icfg;
  depz_inference_config_init(&icfg);
  icfg.model_index = "file:///nonexistent-depz-mirror/";
  if (DEPZ_TEST_WITH_PRIVATE) REQUIRE(depz_inference_configure(ctx.get(), &icfg) == DEPZ_OK);
  try {
    depz::Inference::create(ctx, "lite-any-stereo", "v2-s-640x384");
    FAIL("no exception");
  } catch (const depz::DepzError &e) {
    if (DEPZ_TEST_WITH_PRIVATE) {
      // the files cannot be fetched (download_failed), no engine for the model (unavailable), or
      // the host's last engine does not offer it (model_not_offered: the Rockchip NPU of an RK3588
      // for a size not built for the board, in a build without MNN - the reference's first_usable
      // raises the last engine's refusal as it is)
      CHECK((e.code() == depz::ErrorCode::DOWNLOAD_FAILED || e.code() == depz::ErrorCode::UNAVAILABLE ||
             e.code() == depz::ErrorCode::MODEL_NOT_OFFERED));
      CHECK(!std::string(e.what()).empty());
      // no engine, and a pack that serves the model: the message says how to install it
      if (e.code() == depz::ErrorCode::UNAVAILABLE && e.details().find("install") != std::string::npos)
        CHECK(std::string(e.what()).find("; install one: depz engines install ") != std::string::npos);
    } else {
      CHECK(e.code() == depz::ErrorCode::UNAVAILABLE);
      CHECK(e.details().find("depz_inference_create") != std::string::npos);
    }
  }
  std::error_code ec;
  std::filesystem::remove_all(cache, ec);
}

TEST_CASE("depz_model_download offline (F-mac-08): the model named, no connection said, what to do; the details kept") {
  if (!DEPZ_TEST_WITH_PRIVATE) return;  // the model download is the closed part's
  const std::filesystem::path cache =
      std::filesystem::temp_directory_path() /
      ("depz-abi-offline-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  const std::string cache_text = cache.string();
  depz_config_t cfg;
  depz_config_init(&cfg);
  cfg.cache_dir = cache_text.c_str();
  depz::Context ctx = depz::Context::create(&cfg);
  depz_inference_config_t icfg;
  depz_inference_config_init(&icfg);
  icfg.model_index = "https://127.0.0.1:1/models/";  // port 1: nothing listens (refused at once)
  REQUIRE(depz_inference_configure(ctx.get(), &icfg) == DEPZ_OK);
  for (const char *v : {"https_proxy", "HTTPS_PROXY", "no_proxy", "NO_PROXY"}) unsetenv(v);
  const depz_status st = depz_model_download(ctx.get(), "lite-any-stereo", "v2-s-320x192", "onnx-cpu", 0, 0, nullptr, nullptr);
  CHECK(st == DEPZ_E_DOWNLOAD_FAILED);
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  const std::string models = (cache / "models").string();
  CHECK(std::string(e.message) ==
        "Lite Any Stereo V2 S / 320\xc3\x97" "192 is not downloaded yet: no connection to 127.0.0.1. Connect to the "
        "internet once, or copy " + models + " from another computer");
  size_t needed = 0;
  depz_last_error_details(nullptr, 0, &needed);
  std::string details(needed, '\0');
  depz_last_error_details(details.data(), details.size(), &needed);
  CHECK(details.find("\"http_status\":0") != std::string::npos);
  CHECK(details.find("\"url\":\"https://127.0.0.1:1/models/") != std::string::npos);
  CHECK(details.find("\"error\"") != std::string::npos);
  std::error_code ec;
  std::filesystem::remove_all(cache, ec);
}

namespace {

// A program's stage with one control of its own (it coerces its values itself).
struct KnobStage {
  std::atomic<int> processed{0};
  double gain = 2.0;  // under the pipeline's ctlmu (set from the caller, read by process)
  int sets = 0;

  depz_stage *make() {
    depz_stage_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.name = "knob";
    // depth: a stream the default config wants, so the stage runs (stages pull: one none of
    // whose streams is on is never called, the reference's _stage_on)
    vt.streams = DEPZ_STREAM_DEPTH;
    vt.user = this;
    vt.process = [](void *u, depz_frame *) {
      static_cast<KnobStage *>(u)->processed++;
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.control_count = [](void *) { return size_t{1}; };
    vt.control_at = [](void *u, size_t i, depz_control_t *out) {
      if (i != 0) return static_cast<depz_status>(DEPZ_E_INVALID_ARGUMENT);
      std::strcpy(out->name, "gain");
      out->type = DEPZ_CONTROL_FLOAT;
      out->min = 0;
      out->max = 8;
      out->step = NAN;
      out->value = static_cast<KnobStage *>(u)->gain;
      out->default_value = 2.0;
      out->writable = 1;
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.control_set_number = [](void *u, const char *name, double v) {
      if (std::strcmp(name, "gain") != 0) {
        depz_error_set(DEPZ_E_NOT_FOUND, "no such control", "{}");
        return static_cast<depz_status>(DEPZ_E_NOT_FOUND);
      }
      auto *k = static_cast<KnobStage *>(u);
      k->gain = std::min(8.0, std::max(0.0, v));
      k->sets++;
      return static_cast<depz_status>(DEPZ_OK);
    };
    depz_stage *st = nullptr;
    REQUIRE(depz_stage_create(&vt, &st) == DEPZ_OK);
    return st;
  }
};

depz_control_t control(depz_pipeline *p, depz_scope sc, const char *slug, const char *name) {
  depz_control_t c{};
  c.struct_size = sizeof c;
  REQUIRE(depz_control_get(p, sc, slug, name, &c) == DEPZ_OK);
  return c;
}

// depz_controls_reset's names not applied (a JSON array).
std::string reset_refused(depz_pipeline *p, depz_scope sc, const char *slug) {
  char buf[512];
  size_t needed = 0;
  REQUIRE(depz_controls_reset(p, sc, slug, buf, sizeof buf, &needed) == DEPZ_OK);
  return buf;
}

}  // namespace

TEST_CASE("controls: the pipeline's own, live and stored") {
  Context c;
  CountingSource cs;
  depz_source *src = cs.make(c.ctx);
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, nullptr, 0, nullptr, &p) == DEPZ_OK);
  depz_source_release(src);
  size_t n = 0;
  REQUIRE(depz_controls_count(p, DEPZ_SCOPE_PIPELINE, nullptr, &n) == DEPZ_OK);
  REQUIRE(n == 3);
  const char *names[] = {"photo_mode", "output_drop_policy", "replay_calibration_mode"};
  for (size_t i = 0; i < n; i++) {
    depz_control_t k{};
    k.struct_size = sizeof k;
    REQUIRE(depz_controls_at(p, DEPZ_SCOPE_PIPELINE, nullptr, i, &k) == DEPZ_OK);
    CHECK(std::string(k.name) == names[i]);
  }
  depz_control_t k{};
  k.struct_size = sizeof k;
  CHECK(depz_controls_at(p, DEPZ_SCOPE_PIPELINE, nullptr, 3, &k) == DEPZ_E_INVALID_ARGUMENT);

  depz_control_t photo = control(p, DEPZ_SCOPE_PIPELINE, nullptr, "photo_mode");
  CHECK(photo.type == DEPZ_CONTROL_BOOL);
  CHECK(photo.value == 0.0);
  CHECK(photo.default_value == 0.0);
  CHECK(photo.has_value == 1);
  CHECK(photo.has_default == 1);
  CHECK(std::string(photo.auto_companion).empty());
  CHECK(photo.updatable_by_auto == 1);  // the reference's Control default
  CHECK(depz_control_set_text(p, DEPZ_SCOPE_PIPELINE, nullptr, "photo_mode", " Yes ") == DEPZ_OK);
  CHECK(control(p, DEPZ_SCOPE_PIPELINE, nullptr, "photo_mode").value == 1.0);
  CHECK(depz_control_set_text(p, DEPZ_SCOPE_PIPELINE, nullptr, "photo_mode", "maybe") == DEPZ_E_INVALID_ARGUMENT);

  depz_control_t policy = control(p, DEPZ_SCOPE_PIPELINE, nullptr, "output_drop_policy");
  CHECK(policy.type == DEPZ_CONTROL_ENUM);
  CHECK(policy.is_text == 1);
  CHECK(policy.enum_count == 2);
  CHECK(std::string(policy.value_text) == "drop_oldest");
  CHECK(std::string(policy.default_text) == "drop_oldest");
  depz_enum_member_t m{};
  m.struct_size = sizeof m;
  REQUIRE(depz_control_enum_member(p, DEPZ_SCOPE_PIPELINE, nullptr, "output_drop_policy", 1, &m) == DEPZ_OK);
  CHECK(std::string(m.value_text) == "block");
  CHECK(depz_control_enum_member(p, DEPZ_SCOPE_PIPELINE, nullptr, "output_drop_policy", 2, &m) ==
        DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_control_set_text(p, DEPZ_SCOPE_PIPELINE, nullptr, "output_drop_policy", "block") == DEPZ_OK);
  CHECK(std::string(control(p, DEPZ_SCOPE_PIPELINE, nullptr, "output_drop_policy").value_text) == "block");
  CHECK(depz_control_set_number(p, DEPZ_SCOPE_PIPELINE, nullptr, "output_drop_policy", 1) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_control_set_text(p, DEPZ_SCOPE_PIPELINE, nullptr, "replay_calibration_mode", "none") == DEPZ_OK);
  CHECK(depz_control_set_text(p, DEPZ_SCOPE_PIPELINE, nullptr, "replay_calibration_mode", "None") ==
        DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_control_set_number(p, DEPZ_SCOPE_PIPELINE, nullptr, "nope", 1) == DEPZ_E_NOT_FOUND);
  CHECK(last_details().find("\"valid\": [\"photo_mode\"") != std::string::npos);

  // set_many: in the order given, the names not applied (unknown, a bad value)
  {
    char buf[256];
    size_t needed = 0;
    REQUIRE(depz_controls_set_many_json(p, DEPZ_SCOPE_PIPELINE, nullptr,
                                        "{\"nope\": 1, \"photo_mode\": true, \"output_drop_policy\": \"drop_oldest\", "
                                        "\"replay_calibration_mode\": \"None\"}",
                                        buf, sizeof buf, &needed) == DEPZ_OK);
    CHECK(std::string(buf) == "[\"nope\",\"replay_calibration_mode\"]");
    CHECK(control(p, DEPZ_SCOPE_PIPELINE, nullptr, "photo_mode").value == 1.0);
    CHECK(std::string(control(p, DEPZ_SCOPE_PIPELINE, nullptr, "output_drop_policy").value_text) == "drop_oldest");
    CHECK(depz_controls_set_many_json(p, DEPZ_SCOPE_PIPELINE, nullptr, "[1]", buf, sizeof buf, &needed) ==
          DEPZ_E_INVALID_ARGUMENT);
    REQUIRE(depz_control_set_text(p, DEPZ_SCOPE_PIPELINE, nullptr, "output_drop_policy", "block") == DEPZ_OK);
  }

  CHECK(reset_refused(p, DEPZ_SCOPE_PIPELINE, nullptr) == "[]");
  CHECK(control(p, DEPZ_SCOPE_PIPELINE, nullptr, "photo_mode").value == 0.0);
  CHECK(std::string(control(p, DEPZ_SCOPE_PIPELINE, nullptr, "output_drop_policy").value_text) == "drop_oldest");
  CHECK(std::string(control(p, DEPZ_SCOPE_PIPELINE, nullptr, "replay_calibration_mode").value_text) == "all");

  // the scopes this pipeline does not have, and the arguments
  CHECK(depz_controls_count(p, DEPZ_SCOPE_INFERENCE, nullptr, &n) == DEPZ_E_NOT_FOUND);
  CHECK(depz_controls_count(p, DEPZ_SCOPE_FILTER, "speckle", &n) == DEPZ_E_NOT_FOUND);
  CHECK(depz_controls_count(p, DEPZ_SCOPE_STAGE, "depth", &n) == DEPZ_E_NOT_FOUND);
  CHECK(depz_controls_count(p, 6, nullptr, &n) == DEPZ_E_INVALID_ARGUMENT);  // no scope has this number
  CHECK(depz_controls_count(p, DEPZ_SCOPE_CALIBRATION, nullptr, &n) ==
        (DEPZ_TEST_WITH_PRIVATE ? DEPZ_E_NOT_FOUND : DEPZ_E_UNAVAILABLE));  // a program's source: no calibration
  CHECK(depz_controls_count(p, 99, nullptr, &n) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_controls_count(nullptr, DEPZ_SCOPE_PIPELINE, nullptr, &n) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_controls_count(p, DEPZ_SCOPE_PIPELINE, nullptr, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_control_get(p, DEPZ_SCOPE_PIPELINE, nullptr, nullptr, &k) == DEPZ_E_INVALID_ARGUMENT);
  depz_pipeline_release(p);
}

TEST_CASE("controls: the output drop policy is live, a blocked worker goes on when it turns to drop_oldest") {
  Context c;
  CountingSource cs;
  cs.n = 20;
  depz_source *src = cs.make(c.ctx);
  depz_pipeline *p = nullptr;
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.max_output_queue = 1;
  cfg.output_drop_policy = DEPZ_DROP_BLOCK;
  REQUIRE(depz_pipeline_create(src, nullptr, 0, &cfg, &p) == DEPZ_OK);
  depz_source_release(src);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  CHECK(std::string(control(p, DEPZ_SCOPE_PIPELINE, nullptr, "output_drop_policy").value_text) == "block");
  // blocked: the queue holds one frame, the worker waits with the second
  const auto grabbed = [&] { return cs.frames.load(); };
  for (int i = 0; i < 200 && grabbed() < 2; i++) std::this_thread::sleep_for(std::chrono::milliseconds(5));
  REQUIRE(grabbed() == 2);
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  CHECK(grabbed() == 2);
  REQUIRE(depz_control_set_text(p, DEPZ_SCOPE_PIPELINE, nullptr, "output_drop_policy", "drop_oldest") == DEPZ_OK);
  for (int i = 0; i < 400 && grabbed() < cs.n; i++) std::this_thread::sleep_for(std::chrono::milliseconds(5));
  CHECK(grabbed() == cs.n);  // every frame read, the older ones dropped
  // A frame counts as grabbed before the worker has queued it: the queue may still hold the one
  // before the newest for a moment. Take frames until the newest arrives (a deadline); it must.
  depz_frame_info_t fi{};
  fi.struct_size = sizeof fi;
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
  do {
    depz_frame *f = nullptr;
    REQUIRE(depz_pipeline_get(p, 1000, &f) == DEPZ_OK);
    depz_frame_info(f, &fi);
    depz_frame_release(f);
  } while (fi.frame_number < cs.n - 1 && std::chrono::steady_clock::now() < deadline);
  CHECK(fi.frame_number == cs.n - 1);  // the newest (numbered from 0, as the reference), the others dropped
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_pipeline_release(p);
}

TEST_CASE("controls: a program's stage through its vtable, the depth stage's own and its inference's") {
  Context c;
  KnobStage knob;
  depz_stage *sk = knob.make();
  depz_model_vtable_t mv{};
  mv.struct_size = sizeof mv;
  mv.slug = "own-stereo";
  mv.infer = [](void *, const depz_image_t *, const depz_image_t *, float *, int32_t) {
    return static_cast<depz_status>(DEPZ_OK);
  };
  depz_inference *inf = nullptr;
  REQUIRE(depz_inference_create_custom(c.ctx, &mv, &inf) == DEPZ_OK);
  depz_stage *depth = nullptr;
  REQUIRE(depz_depth_stage_create(inf, &depth) == DEPZ_OK);
  depz_inference_release(inf);
  CountingSource cs;
  depz_source *src = cs.make(c.ctx);
  depz_stage *stages[] = {sk, depth};
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, stages, 2, nullptr, &p) == DEPZ_OK);
  depz_source_release(src);
  depz_stage_release(sk);
  depz_stage_release(depth);

  // the program's stage: its vtable, its own coercion
  size_t n = 0;
  REQUIRE(depz_controls_count(p, DEPZ_SCOPE_STAGE, "knob", &n) == DEPZ_OK);
  CHECK(n == 1);
  CHECK(control(p, DEPZ_SCOPE_STAGE, "knob", "gain").value == 2.0);
  CHECK(depz_control_set_number(p, DEPZ_SCOPE_STAGE, "knob", "gain", 100) == DEPZ_OK);
  CHECK(control(p, DEPZ_SCOPE_STAGE, "knob", "gain").value == 8.0);
  CHECK(depz_control_set_number(p, DEPZ_SCOPE_STAGE, "knob", "nope", 1) == DEPZ_E_NOT_FOUND);
  CHECK(depz_control_set_text(p, DEPZ_SCOPE_STAGE, "knob", "gain", "1") == DEPZ_E_INVALID_ARGUMENT);  // no set_text
  CHECK(reset_refused(p, DEPZ_SCOPE_STAGE, "knob") == "[]");
  CHECK(control(p, DEPZ_SCOPE_STAGE, "knob", "gain").value == 2.0);
  CHECK(knob.sets == 2);
  CHECK(depz_controls_count(p, DEPZ_SCOPE_STAGE, "other", &n) == DEPZ_E_NOT_FOUND);

  // the depth stage's own: the offset and the eye, which each frame's info carries
  REQUIRE(depz_controls_count(p, DEPZ_SCOPE_STAGE, "depth", &n) == DEPZ_OK);
  CHECK(n == 2);
  depz_control_t off = control(p, DEPZ_SCOPE_STAGE, "depth", "disparity_offset_px");
  CHECK(off.type == DEPZ_CONTROL_INT);
  CHECK(off.value == 0);
  CHECK(off.max == 1024);
  CHECK(depz_control_set_number(p, DEPZ_SCOPE_STAGE, "depth", "disparity_offset_px", 12.5) == DEPZ_OK);
  CHECK(control(p, DEPZ_SCOPE_STAGE, "depth", "disparity_offset_px").value == 12);  // 12.5 halves to even
  CHECK(depz_control_set_number(p, DEPZ_SCOPE_STAGE, "depth", "disparity_offset_px", INFINITY) == DEPZ_OK);
  CHECK(control(p, DEPZ_SCOPE_STAGE, "depth", "disparity_offset_px").value == 1024);
  CHECK(depz_control_set_text(p, DEPZ_SCOPE_STAGE, "depth", "disparity_offset_px", "7") == DEPZ_OK);
  CHECK(std::string(control(p, DEPZ_SCOPE_STAGE, "depth", "mono_eye").value_text) == "left");
  CHECK(depz_control_set_text(p, DEPZ_SCOPE_STAGE, "depth", "mono_eye", "right") == DEPZ_OK);
  // set_many on a stage: what the same sets one by one leave (and, as the reference's
  // _control_submit_many, pins mono_eye: a replay stops following the recorded one; abi_recording
  // "a replay's mono model follows the recorded mono_eye ..."), the names not applied
  {
    char buf[256];
    size_t needed = 0;
    REQUIRE(depz_controls_set_many_json(p, DEPZ_SCOPE_STAGE, "depth",
                                        "{\"mono_eye\": \"left\", \"disparity_offset_px\": 5, \"nope\": 1}", buf,
                                        sizeof buf, &needed) == DEPZ_OK);
    CHECK(std::string(buf) == "[\"nope\"]");
    CHECK(std::string(control(p, DEPZ_SCOPE_STAGE, "depth", "mono_eye").value_text) == "left");
    CHECK(control(p, DEPZ_SCOPE_STAGE, "depth", "disparity_offset_px").value == 5);
    REQUIRE(depz_controls_set_many_json(p, DEPZ_SCOPE_STAGE, "depth",
                                        "{\"mono_eye\": \"right\", \"disparity_offset_px\": \"7\"}", buf, sizeof buf,
                                        &needed) == DEPZ_OK);
    CHECK(std::string(buf) == "[]");
    CHECK(std::string(control(p, DEPZ_SCOPE_STAGE, "depth", "mono_eye").value_text) == "right");
    CHECK(control(p, DEPZ_SCOPE_STAGE, "depth", "disparity_offset_px").value == 7);
  }

  // the inference's: the model's own; an own model declares none (InferenceBase's
  // subclass without controls), so a name is unknown for its slug. The catalog's models:
  // the closed family inference-controls.
  REQUIRE(depz_controls_count(p, DEPZ_SCOPE_INFERENCE, nullptr, &n) == DEPZ_OK);
  CHECK(n == 0);
  CHECK(depz_control_set_number(p, DEPZ_SCOPE_INFERENCE, nullptr, "consistency_check", 1) == DEPZ_E_NOT_FOUND);
  CHECK(last_details() == "{\"control\": \"consistency_check\", \"owner\": \"own-stereo\", \"valid\": []}");
  // the same through the inference (depz_inference_control_set_number / _text): its arguments,
  // then the same error and details as the scope's
  CHECK(depz_inference_control_set_number(nullptr, "x", 1) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_inference_control_set_number(inf, nullptr, 1) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_inference_control_set_text(inf, "x", nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_inference_control_set_number(inf, "consistency_check", 1) == DEPZ_E_NOT_FOUND);
  CHECK(last_details() == "{\"control\": \"consistency_check\", \"owner\": \"own-stereo\", \"valid\": []}");
  CHECK(depz_inference_control_set_text(inf, "consistency_check", "on") == DEPZ_E_NOT_FOUND);
  depz_control_t read{};
  CHECK(depz_inference_control_get(inf, "x", &read) == DEPZ_E_UNSUPPORTED_VERSION);  // no struct_size
  read.struct_size = sizeof read;
  CHECK(depz_inference_control_get(inf, "x", nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_inference_control_get(nullptr, "x", &read) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_inference_control_get(inf, "consistency_check", &read) == DEPZ_E_NOT_FOUND);
  // the filters: one scope per filter of the depth stage's chain, by slug
  REQUIRE(depz_controls_count(p, DEPZ_SCOPE_FILTER, "speckle", &n) == DEPZ_OK);
  CHECK(n == 3);  // enabled, max_size, max_diff
  CHECK(control(p, DEPZ_SCOPE_FILTER, "speckle", "enabled").value == 0);  // off by default
  CHECK(depz_control_set_text(p, DEPZ_SCOPE_FILTER, "speckle", "enabled", "on") == DEPZ_OK);
  CHECK(control(p, DEPZ_SCOPE_FILTER, "speckle", "enabled").value == 1);
  CHECK(depz_control_set_number(p, DEPZ_SCOPE_FILTER, "speckle", "max_diff", 1.26) == DEPZ_OK);
  CHECK(control(p, DEPZ_SCOPE_FILTER, "speckle", "max_diff").value == doctest::Approx(1.3));  // the 0.1 grid
  CHECK(depz_control_set_number(p, DEPZ_SCOPE_FILTER, "zclip", "nope", 1) == DEPZ_E_NOT_FOUND);
  depz_control_t ctl{};
  ctl.struct_size = sizeof ctl;
  CHECK(depz_control_get(p, DEPZ_SCOPE_FILTER, "zclip", "nope", &ctl) == DEPZ_E_NOT_FOUND);
  // a text: a bool's words, a number's decimal (Python: float(text)); refused, nothing stored
  CHECK(depz_control_set_text(p, DEPZ_SCOPE_FILTER, "zclip", "max", "4.0x") == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_control_set_text(p, DEPZ_SCOPE_FILTER, "zclip", "enabled", "maybe") == DEPZ_E_INVALID_ARGUMENT);
  CHECK(control(p, DEPZ_SCOPE_FILTER, "zclip", "enabled").value == 0);
  CHECK(depz_control_set_text(p, DEPZ_SCOPE_FILTER, "zclip", "max", " 2.0 ") == DEPZ_OK);
  CHECK(control(p, DEPZ_SCOPE_FILTER, "zclip", "max").value == 2.0);
  CHECK(depz_control_set_number(p, DEPZ_SCOPE_FILTER, "zclip", "enabled", 1) == DEPZ_OK);
  CHECK(control(p, DEPZ_SCOPE_FILTER, "zclip", "enabled").value == 1);
  REQUIRE(depz_control_set_number(p, DEPZ_SCOPE_FILTER, "zclip", "enabled", 0) == DEPZ_OK);  // the frames below: as before
  {
    // The values the reference stores (contracts/sdk filters vectors): lo + round((v - lo) / step)
    // * step rounded as Python does (no fused multiply-add), in any locale of the process (a text
    // is read with "."). The controls are put back after.
    const char *names[][2] = {{"zclip", "min"}, {"zclip", "max"}, {"bbox", "x_min"}, {"bbox", "x_max"},
                              {"bbox", "y_min"}, {"bbox", "y_max"}, {"bbox", "z_min"}, {"bbox", "z_max"}};
    double saved[8];
    for (int k = 0; k < 8; k++) saved[k] = control(p, DEPZ_SCOPE_FILTER, names[k][0], names[k][1]).value;
    auto check_all = [&] {
      CHECK(depz_control_set_number(p, DEPZ_SCOPE_FILTER, "zclip", "min", 0.3) == DEPZ_OK);
      CHECK(control(p, DEPZ_SCOPE_FILTER, "zclip", "min").value == 0.3);  // not 0.30000000000000004
      CHECK(depz_control_set_number(p, DEPZ_SCOPE_FILTER, "bbox", "x_min", 6) == DEPZ_OK);
      CHECK(control(p, DEPZ_SCOPE_FILTER, "bbox", "x_min").value == 6.0);
      CHECK(depz_control_set_number(p, DEPZ_SCOPE_FILTER, "bbox", "y_max", -6) == DEPZ_OK);
      CHECK(control(p, DEPZ_SCOPE_FILTER, "bbox", "y_max").value == -6.0);
      CHECK(depz_control_set_number(p, DEPZ_SCOPE_FILTER, "bbox", "z_min", 12) == DEPZ_OK);
      CHECK(control(p, DEPZ_SCOPE_FILTER, "bbox", "z_min").value == 12.000000000000002);  // 0.05 + 239 * 0.05
      CHECK(depz_control_set_text(p, DEPZ_SCOPE_FILTER, "zclip", "min", "0.3") == DEPZ_OK);
      CHECK(control(p, DEPZ_SCOPE_FILTER, "zclip", "min").value == 0.3);
      CHECK(depz_control_set_text(p, DEPZ_SCOPE_FILTER, "zclip", "min", "0,3") == DEPZ_E_INVALID_ARGUMENT);
    };
    check_all();
    const std::string before = std::setlocale(LC_NUMERIC, nullptr);
    const char *got = nullptr;
    for (const char *l : {"de_DE.UTF-8", "de_DE.utf8", "fr_FR.UTF-8", "fr_FR.utf8", "ru_RU.UTF-8", "ru_RU.utf8"})
      if ((got = std::setlocale(LC_NUMERIC, l)) != nullptr) break;
    if (got != nullptr) {
      std::fprintf(stderr, "filters: also checked under LC_NUMERIC=%s\n", got);
      check_all();
      std::setlocale(LC_NUMERIC, before.c_str());
    } else {
      std::fprintf(stderr, "filters: no locale with a \",\" decimal point here: the C locale only\n");
    }
    for (int k = 0; k < 8; k++)
      REQUIRE(depz_control_set_number(p, DEPZ_SCOPE_FILTER, names[k][0], names[k][1], saved[k]) == DEPZ_OK);
    for (int k = 0; k < 8; k++) CHECK(control(p, DEPZ_SCOPE_FILTER, names[k][0], names[k][1]).value == saved[k]);
  }
  CHECK(depz_controls_count(p, DEPZ_SCOPE_FILTER, "no_such_filter", &n) == DEPZ_E_NOT_FOUND);
  CHECK(last_details() == "{\"filter\": \"no_such_filter\"}");

  // the frames carry the stage's offset; their eye is the canvas's: a stereo model's is the
  // left one, whatever mono_eye says (the reference's test_a_stereo_model_ignores_mono_eye)
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  depz_frame *f = nullptr;
  REQUIRE(depz_pipeline_get(p, 1000, &f) == DEPZ_OK);
  depz_frame_info_t fi{};
  fi.struct_size = sizeof fi;
  depz_frame_info(f, &fi);
  CHECK(fi.right_shift_px == 7);
  CHECK(fi.eye == DEPZ_EYE_LEFT);
  depz_frame_release(f);
  // set while it runs: between frames
  CHECK(depz_control_set_number(p, DEPZ_SCOPE_STAGE, "depth", "disparity_offset_px", 3) == DEPZ_OK);
  CHECK(reset_refused(p, DEPZ_SCOPE_INFERENCE, nullptr) == "[]");  // nothing to reset
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  CHECK(knob.processed >= 1);
  depz_pipeline_release(p);
}

namespace {

// A program's source with camera controls (Python: a FrameSource's list_camera_controls
// and its camera_controls handle): "gain" a float 0..8, "mode" an enum of words, and the
// storage control "pan_absolute" (listed: the scope refuses writing it).
struct ControlSource {
  bool with_handle = true;  // camera_control_get / _set given
  bool refuses = false;     // camera_control_set takes nothing
  double gain = 2.0, mode = 1.0;
  std::vector<std::pair<std::string, double>> writes;  // every camera_control_set
  unsigned char pixels[4][16][3]{};

  depz_source *make(depz_context *ctx) {
    depz_source_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.user = this;
    vt.open = [](void *, depz_source_info_t *info) {
      info->width = 16;
      info->height = 4;
      info->is_stereo = 1;
      std::strcpy(info->name, "controls");
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.grab = [](void *u, int32_t, depz_image_t *img, int64_t *pts) {
      auto *s = static_cast<ControlSource *>(u);
      img->data = s->pixels;
      img->width = 16;
      img->height = 4;
      img->stride_bytes = 16 * 3;
      img->format = DEPZ_PIX_BGR8;
      *pts = 0;
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.close = [](void *) { return static_cast<depz_status>(DEPZ_OK); };
    vt.camera_controls_count = [](void *) -> size_t { return 3; };
    vt.camera_control_at = [](void *u, size_t i, depz_control_t *out) {
      auto *s = static_cast<ControlSource *>(u);
      depz_control_t c{};
      c.struct_size = sizeof c;
      c.writable = 1;
      c.has_value = 1;
      c.has_default = 1;
      c.min = c.max = c.step = std::nan("");
      if (i == 0) {
        std::strcpy(c.name, "gain");
        std::strcpy(c.label, "Gain");
        c.type = DEPZ_CONTROL_FLOAT;
        c.min = 0;
        c.max = 8;
        c.value = s->gain;
        c.default_value = 1;
      } else if (i == 1) {
        std::strcpy(c.name, "mode");
        std::strcpy(c.label, "Mode");
        c.type = DEPZ_CONTROL_ENUM;
        c.enum_count = 2;
        c.value = s->mode;
        c.default_value = 0;
      } else {
        std::strcpy(c.name, "pan_absolute");
        c.type = DEPZ_CONTROL_INT;
        c.value = 0;
        c.default_value = 0;
      }
      *out = c;
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.camera_control_enum_member = [](void *, const char *name, size_t i, depz_enum_member_t *out) {
      if (std::strcmp(name, "mode") != 0 || i > 1) {
        depz_error_set(DEPZ_E_INVALID_ARGUMENT, "no such member", nullptr);
        return static_cast<depz_status>(DEPZ_E_INVALID_ARGUMENT);
      }
      out->value = static_cast<double>(i);
      std::strcpy(out->label, i == 0 ? "manual" : "auto");
      return static_cast<depz_status>(DEPZ_OK);
    };
    if (with_handle) {
      vt.camera_control_get = [](void *u, const char *name, int32_t *has_value, double *value) {
        auto *s = static_cast<ControlSource *>(u);
        *has_value = 1;
        if (std::strcmp(name, "gain") == 0) {
          *value = s->gain;
        } else if (std::strcmp(name, "mode") == 0) {
          *value = s->mode;
        } else {
          *has_value = 0;  // not readable
        }
        return static_cast<depz_status>(DEPZ_OK);
      };
      vt.camera_control_set = [](void *u, const char *name, double value, int32_t *taken) {
        auto *s = static_cast<ControlSource *>(u);
        s->writes.emplace_back(name, value);
        *taken = 0;
        if (s->refuses) return static_cast<depz_status>(DEPZ_OK);
        if (std::strcmp(name, "gain") == 0) {
          s->gain = value;
          *taken = 1;
        } else if (std::strcmp(name, "mode") == 0) {
          s->mode = value;
          *taken = 1;
        } else if (std::strcmp(name, "fails") == 0) {
          depz_error_set(DEPZ_E_INTERNAL, "RuntimeError: the device went away", nullptr);
          return static_cast<depz_status>(DEPZ_E_INTERNAL);
        }
        return static_cast<depz_status>(DEPZ_OK);
      };
    }
    depz_source *src = nullptr;
    REQUIRE(depz_source_create_custom(ctx, &vt, &src) == DEPZ_OK);
    return src;
  }
};

std::string set_many(depz_pipeline *p, const char *values) {
  char buf[512];
  size_t needed = 0;
  REQUIRE(depz_controls_set_many_json(p, DEPZ_SCOPE_CAMERA, nullptr, values, buf, sizeof buf, &needed) == DEPZ_OK);
  return buf;
}

}  // namespace

// camera_controls_count has no status: a listing that fails says so with depz_error_set.
TEST_CASE("controls: a program's source that cannot list its controls fails with its error") {
  Context c;
  depz_source_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.open = [](void *, depz_source_info_t *info) {
    info->width = 16;
    info->height = 4;
    return static_cast<depz_status>(DEPZ_OK);
  };
  vt.grab = [](void *, int32_t, depz_image_t *, int64_t *) { return static_cast<depz_status>(DEPZ_E_TIMEOUT); };
  vt.close = [](void *) { return static_cast<depz_status>(DEPZ_OK); };
  vt.camera_controls_count = [](void *) -> size_t {
    depz_error_set(DEPZ_E_INVALID_DATA, "no controls today", nullptr);
    return 0;
  };
  vt.camera_control_at = [](void *, size_t, depz_control_t *) { return static_cast<depz_status>(DEPZ_OK); };
  depz_source *src = nullptr;
  REQUIRE(depz_source_create_custom(c.ctx, &vt, &src) == DEPZ_OK);
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, nullptr, 0, nullptr, &p) == DEPZ_OK);
  size_t n = 0;
  depz_error_t e{};
  e.struct_size = sizeof e;
  CHECK(depz_source_controls_count(src, &n) == DEPZ_E_INVALID_DATA);
  depz_last_error(&e);
  CHECK(std::string(e.message) == "no controls today");
  CHECK(depz_controls_count(p, DEPZ_SCOPE_CAMERA, nullptr, &n) == DEPZ_E_INVALID_DATA);
  depz_last_error(&e);
  CHECK(std::string(e.message) == "no controls today");
  depz_pipeline_release(p);
  depz_source_release(src);
}

TEST_CASE("controls: a program's stage that cannot list its controls fails with its error") {
  Context c;
  CountingSource cs;
  depz_source *src = cs.make(c.ctx);
  depz_stage_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.name = "listless";
  vt.process = [](void *, depz_frame *) { return static_cast<depz_status>(DEPZ_OK); };
  vt.control_count = [](void *) -> size_t {
    depz_error_set(DEPZ_E_INVALID_DATA, "no controls today", nullptr);
    return 0;
  };
  vt.control_at = [](void *, size_t, depz_control_t *) { return static_cast<depz_status>(DEPZ_OK); };
  depz_stage *st = nullptr;
  REQUIRE(depz_stage_create(&vt, &st) == DEPZ_OK);
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, &st, 1, nullptr, &p) == DEPZ_OK);
  size_t n = 0;
  CHECK(depz_controls_count(p, DEPZ_SCOPE_STAGE, "listless", &n) == DEPZ_E_INVALID_DATA);
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  CHECK(std::string(e.message) == "no controls today");
  depz_pipeline_release(p);
  depz_stage_release(st);
  depz_source_release(src);
}

TEST_CASE("controls: a program's source's camera controls through its vtable (Pipeline._camera_control_*)") {
  Context c;
  ControlSource cs;
  depz_source *src = cs.make(c.ctx);
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, nullptr, 0, nullptr, &p) == DEPZ_OK);

  size_t n = 0;
  REQUIRE(depz_controls_count(p, DEPZ_SCOPE_CAMERA, nullptr, &n) == DEPZ_OK);
  CHECK(n == 3);
  REQUIRE(depz_source_controls_count(src, &n) == DEPZ_OK);
  CHECK(n == 3);
  depz_control_t g = control(p, DEPZ_SCOPE_CAMERA, nullptr, "gain");
  CHECK(std::string(g.label) == "Gain");
  CHECK(g.has_value == 1);
  CHECK(g.value == 2.0);
  CHECK(g.max == 8.0);

  // the value goes to the handle as given: not truncated, not clamped (the source's own)
  REQUIRE(depz_control_set_number(p, DEPZ_SCOPE_CAMERA, nullptr, "gain", 3.75) == DEPZ_OK);
  CHECK(cs.gain == 3.75);
  CHECK(control(p, DEPZ_SCOPE_CAMERA, nullptr, "gain").value == 3.75);  // read back by get
  REQUIRE(depz_source_control_set_number(src, "gain", 4.5) == DEPZ_OK);
  CHECK(cs.gain == 4.5);

  // the enum's members by the source's callback
  depz_enum_member_t m{};
  m.struct_size = sizeof m;
  REQUIRE(depz_control_enum_member(p, DEPZ_SCOPE_CAMERA, nullptr, "mode", 1, &m) == DEPZ_OK);
  CHECK(std::string(m.label) == "auto");
  CHECK(m.value == 1.0);
  CHECK(depz_control_enum_member(p, DEPZ_SCOPE_CAMERA, nullptr, "mode", 2, &m) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_control_enum_member(p, DEPZ_SCOPE_CAMERA, nullptr, "nope", 0, &m) == DEPZ_E_NOT_FOUND);

  // a storage control: refused before the handle sees it
  const size_t writes = cs.writes.size();
  CHECK(depz_control_set_number(p, DEPZ_SCOPE_CAMERA, nullptr, "pan_absolute", 1) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(std::string(last_error().message).find("read-only") != std::string::npos);
  CHECK(cs.writes.size() == writes);

  // a value the handle does not take: unavailable "the camera refused"
  CHECK(depz_control_set_number(p, DEPZ_SCOPE_CAMERA, nullptr, "zoom", 1) == DEPZ_E_UNAVAILABLE);
  CHECK(std::string(last_error().message).find("the camera refused zoom=") == 0);
  // a callback's own failure: its error
  CHECK(depz_control_set_number(p, DEPZ_SCOPE_CAMERA, nullptr, "fails", 1) == DEPZ_E_INTERNAL);
  CHECK(std::string(last_error().message).find("the device went away") != std::string::npos);

  // set_many writes only what differs from the camera, refusals are names not applied
  cs.writes.clear();
  CHECK(set_many(p, R"({"gain": 4.5, "mode": 0, "pan_absolute": 1})") == R"(["pan_absolute"])");
  REQUIRE(cs.writes.size() == 1);
  CHECK(cs.writes[0].first == "mode");
  // a bool is 0 / 1, also when it is compared with what the camera has
  cs.writes.clear();
  CHECK(set_many(p, R"({"mode": false})") == "[]");
  CHECK(cs.writes.empty());
  CHECK(set_many(p, R"({"mode": true})") == "[]");
  REQUIRE(cs.writes.size() == 1);
  CHECK(cs.writes[0].second == 1.0);
  // no finite number: refused before the handle sees it
  CHECK(depz_control_set_number(p, DEPZ_SCOPE_CAMERA, nullptr, "gain", std::nan("")) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(cs.writes.size() == 1);
  cs.refuses = true;
  CHECK(set_many(p, R"({"gain": 6})") == R"(["gain"])");
  depz_pipeline_release(p);
  depz_source_release(src);
}

TEST_CASE("controls: a program's source that lists controls without a handle; one without any") {
  Context c;
  ControlSource cs;
  cs.with_handle = false;
  depz_source *src = cs.make(c.ctx);
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, nullptr, 0, nullptr, &p) == DEPZ_OK);
  // the values the list gives
  CHECK(control(p, DEPZ_SCOPE_CAMERA, nullptr, "gain").value == 2.0);
  CHECK(depz_control_set_number(p, DEPZ_SCOPE_CAMERA, nullptr, "gain", 3) == DEPZ_E_UNAVAILABLE);
  CHECK(std::string(last_error().message).find("a program's frames") != std::string::npos);
  depz_pipeline_release(p);
  depz_source_release(src);

  CountingSource plain;
  depz_source *none = plain.make(c.ctx);
  size_t n = 7;
  REQUIRE(depz_source_controls_count(none, &n) == DEPZ_OK);
  CHECK(n == 0);
  CHECK(depz_source_control_set_number(none, "gain", 1) == DEPZ_E_UNAVAILABLE);
  depz_source_release(none);
}

TEST_CASE("a recalibration history: its records are open") {
  size_t n = 7;
  depz_recal_event_t e{};
  e.struct_size = sizeof e;
  CHECK(depz_recal_history_count(nullptr, &n) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_recal_history_at(nullptr, 0, &e) == DEPZ_E_INVALID_ARGUMENT);
  depz_recal_history_release(nullptr);
  depz_recal_sample_t s{};
  s.struct_size = sizeof s;
  CHECK(depz_recal_samples_count(nullptr, &n) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_recal_samples_at(nullptr, 0, &s) == DEPZ_E_INVALID_ARGUMENT);
  depz_recal_samples_release(nullptr);
}

// Every closed entry point (src/common/closed.hpp): unavailable in a build
// without the closed part; with the closed part, every one of them checks its
// arguments (N4b, N6).
TEST_CASE("closed entry points") {
  const depz_status recal = DEPZ_TEST_WITH_PRIVATE ? DEPZ_E_INVALID_ARGUMENT : DEPZ_E_UNAVAILABLE;
  Context c;
  char buf[64];
  int32_t applied = 0;
  float out[4];
  const std::vector<std::pair<const char *, depz_status>> calls = {
      {"depz_recal_status", depz_recal_status(nullptr, nullptr)},
      {"depz_recal_unverified_reason", depz_recal_unverified_reason(nullptr, DEPZ_TERM_YAW, buf, sizeof buf)},
      {"depz_recal_configure", depz_recal_configure(nullptr, nullptr)},
      {"depz_recal_trigger", depz_recal_trigger(nullptr, 0, &applied)},
      {"depz_recal_reset", depz_recal_reset(nullptr, 0)},
      {"depz_recal_set_reference_distance", depz_recal_set_reference_distance(nullptr, 1.0, 1.1, 0)},
      {"depz_recal_history_get", depz_recal_history_get(nullptr, 0.0, nullptr)},
      {"depz_recal_samples_get", depz_recal_samples_get(nullptr, 0.0, nullptr)},
      {"depz_pipeline_set_roi", depz_pipeline_set_roi(nullptr, nullptr)},
      {"depz_pipeline_clear_roi", depz_pipeline_clear_roi(nullptr)},
      {"depz_pipeline_disparity_to_depth", depz_pipeline_disparity_to_depth(nullptr, nullptr, out, 16)},
      {"depz_pipeline_set_calibration", depz_pipeline_set_calibration(nullptr, nullptr)},
      {"depz_pipeline_apply_correction", depz_pipeline_apply_correction(nullptr, 0.0, 0.0, 0.0, 0.0)},
  };
  // The hooks of src/common/closed.hpp that have a C function: BaseHooks' here and the camera's
  // calibration and stored correction below, InferenceHooks' and DepthHooks' below
  // (depz_model_default elsewhere). A new one is added by hand.
  CHECK(calls.size() == 13);
  for (const auto &[name, status] : calls) {
    CAPTURE(name);
    CHECK(status == recal);
  }
  // the model base's (N5c): its arguments checked with the closed part
  const depz_status checked = DEPZ_TEST_WITH_PRIVATE ? DEPZ_E_INVALID_ARGUMENT : DEPZ_E_UNAVAILABLE;
  int32_t cached = 0;
  CHECK(depz_model_support(c.ctx, "m", "v", "onnx-cpu", 0, 0, nullptr) == checked);
  CHECK(depz_model_is_cached(c.ctx, "m", nullptr, nullptr, 0, 0, &cached) == checked);
  CHECK(depz_model_download(c.ctx, "m", nullptr, nullptr, 0, 0, nullptr, nullptr) == checked);
  // N8c: the files of a download, the engine caches (no out / no variant)
  CHECK(depz_model_files(c.ctx, "m", nullptr, nullptr, 0, 0, nullptr, 0, nullptr) == checked);
  CHECK(depz_engine_cache_status(c.ctx, "m", "v", nullptr) == checked);
  CHECK(depz_engine_caches_clear(nullptr, nullptr, nullptr, nullptr, nullptr, 0, nullptr) == checked);
  // the sizes a model's input may have (input_size_support): no slug
  {
    depz_input_sizes_t sizes{};
    sizes.struct_size = sizeof sizes;
    CHECK(depz_model_input_sizes(c.ctx, nullptr, nullptr, &sizes) == checked);
    CHECK(depz_model_input_sizes(nullptr, "sgbm", nullptr, &sizes) == checked);
    CHECK(depz_model_input_sizes(c.ctx, "sgbm", nullptr, nullptr) == checked);
  }
  if (DEPZ_TEST_WITH_PRIVATE) {
    // one of family / variant: refused before anything is deleted
    CHECK(depz_engine_caches_clear(c.ctx, nullptr, "lite-any-stereo", nullptr, nullptr, 0, nullptr) ==
          DEPZ_E_INVALID_ARGUMENT);
    depz_engine_cache_status_t st{};
    st.struct_size = sizeof st;
    CHECK(depz_engine_cache_status(c.ctx, "no-such-model", "v", &st) == DEPZ_E_NOT_FOUND);
    st.struct_size = 4;
    CHECK(depz_engine_cache_status(c.ctx, "lite-any-stereo", "v2-s-640x384", &st) == DEPZ_E_UNSUPPORTED_VERSION);
  }
  // depz_inference_create (N6b): its arguments checked with the closed part (no out)
  CHECK(depz_inference_create(c.ctx, "m", "v", nullptr, 0, 0, nullptr, nullptr, nullptr) == checked);
  CHECK(depz_inference_create_with_options(c.ctx, "m", "v", nullptr, 0, 0, nullptr, nullptr, nullptr, nullptr) ==
        checked);
  if (DEPZ_TEST_WITH_PRIVATE) {
    depz_inference *inf = nullptr;
    // a model the catalog does not have: not_found, nothing made
    CHECK(depz_inference_create(c.ctx, "no-such-model", "v", "onnx-cpu", 0, 0, nullptr, nullptr, &inf) ==
          DEPZ_E_NOT_FOUND);
    CHECK(inf == nullptr);
  }
  // the region plan (closed): its arguments checked with the closed part
  depz_region_plan_t plan{};
  plan.struct_size = sizeof plan;
  CHECK(depz_plan_region(c.ctx, nullptr, &plan) == checked);
  // the camera's calibration: the closed part's (a camera's argument checked)
  CHECK(depz_camera_calibration(nullptr, nullptr) ==
        (DEPZ_TEST_WITH_PRIVATE ? DEPZ_E_INVALID_ARGUMENT : DEPZ_E_UNAVAILABLE));
  // a camera's stored correction without a pipeline: the closed part's (its arguments checked)
  {
    int32_t stored = 0;
    double terms[4];
    depz_calibration *corrected = nullptr;
    const depz_status want = DEPZ_TEST_WITH_PRIVATE ? DEPZ_E_INVALID_ARGUMENT : DEPZ_E_UNAVAILABLE;
    CHECK(depz_camera_stored_correction(nullptr, &stored, terms) == want);
    CHECK(depz_camera_corrected_calibration(nullptr, &corrected) == want);
    CHECK(depz_camera_clear_correction(nullptr) == want);
  }
  depz_pipeline_set_roi(nullptr, nullptr);
  const std::string details = last_details();
  if (DEPZ_TEST_WITH_PRIVATE) {
    CHECK(details == "{\"argument\": \"p\"}");  // the closed part checks it (N6)
  } else {
    CHECK(details.find("\"function\": \"depz_pipeline_set_roi\"") != std::string::npos);
    CHECK(details.find("\"part\": \"closed\"") != std::string::npos);
  }
}

// The catalog's camera models (open): every field of depz_camera_metadata_codec.codec.CameraModel, the
// lookups' misses NOT_FOUND, the former skus through the text rule.
TEST_CASE("camera models: lookups by serial, product id and sku") {
  depz_camera_model_t m{};
  m.struct_size = sizeof m;
  REQUIRE(depz_camera_model_of_serial("CFAB12CD34", &m) == DEPZ_OK);
  CHECK(std::string(m.id) == "v_BC6C");
  CHECK(std::string(m.serial_prefix) == "CF");
  CHECK(std::string(m.camera_family) == "clarity");
  CHECK(std::string(m.usb_pid) == "e004");
  CHECK(m.mono == 0);
  CHECK(m.baseline_m == doctest::Approx(0.06));
  CHECK(std::string(m.name) == "Stereo Camera Clarity Ultra Fisheye Lenses Enclosed v2.1");
  CHECK(std::string(m.short_name) == "Clarity Ultra Fisheye Lenses Enclosed");
  REQUIRE(m.former_sku_count == 1);
  size_t needed = 0;
  CHECK(depz_camera_model_former_sku(m.id, 0, nullptr, 0, &needed) == DEPZ_E_INVALID_ARGUMENT);  // the size
  CHECK(needed == sizeof "STEREO-CAMERA-CLARITY-ULTRA-FISHEYE-LENSES-V21");
  std::string former(needed, '\0');
  REQUIRE(depz_camera_model_former_sku(m.id, 0, former.data(), former.size(), &needed) == DEPZ_OK);
  CHECK(std::string(former.c_str()) == "STEREO-CAMERA-CLARITY-ULTRA-FISHEYE-LENSES-V21");
  CHECK(depz_camera_model_former_sku(m.id, 1, former.data(), former.size(), &needed) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_camera_model_former_sku("v_NONE", 0, former.data(), former.size(), &needed) == DEPZ_E_NOT_FOUND);
  depz_camera_model_t by_pid{};
  by_pid.struct_size = sizeof by_pid;
  REQUIRE(depz_camera_model_of_pid("E004", &by_pid) == DEPZ_OK);
  CHECK(std::string(by_pid.id) == "v_BC6C");
  depz_camera_model_t by_sku{};
  by_sku.struct_size = sizeof by_sku;
  REQUIRE(depz_camera_model_of_sku("STEREO-CAMERA-CLARITY-ULTRA-FISHEYE-LENSES-V21", &by_sku) == DEPZ_OK);
  CHECK(std::string(by_sku.sku) == "STEREO-CAMERA-CLARITY-ULTRA-FISHEYE-LENSES-ENCLOSED-V21");
  CHECK(depz_camera_model_of_serial("CFAB12CD3", &m) == DEPZ_E_NOT_FOUND);
  CHECK(last_details() == "{\"serial\": \"CFAB12CD3\"}");
  CHECK(depz_camera_model_of_serial("CFab12cd34", &m) == DEPZ_E_NOT_FOUND);
  CHECK(depz_camera_model_of_pid("ffff", &m) == DEPZ_E_NOT_FOUND);
  CHECK(depz_camera_model_of_sku("NOT-A-SKU", &m) == DEPZ_E_NOT_FOUND);
  CHECK(depz_camera_model_of_serial(nullptr, &m) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_camera_model_of_sku("NOT-A-SKU", nullptr) == DEPZ_E_INVALID_ARGUMENT);
  // depz.hpp: false for a miss
  depz::CameraModel cm;
  CHECK_FALSE(depz::camera_model_of_serial("QQAB12CD34", cm));
  REQUIRE(depz::camera_model_of_serial("CFAB12CD34", cm));
  CHECK(cm.former_skus == std::vector<std::string>{"STEREO-CAMERA-CLARITY-ULTRA-FISHEYE-LENSES-V21"});
}

// A mono OpenCV calibration (sdk_json_vectors.json "opencv5_mono").
static const char *kMonoCalibration =
    R"({"version": 3, "calibrated_at": "2026-07-31T00:00:00+00:00", "cameras": [{"model": {"ptr_wrapper": )"
    R"({"data": {"parameters": {"f": {"val": 1025.340435, "state": 0}, "ar": {"val": 1.0003475187243542, )"
    R"("state": 0}, "cx": {"val": 657.9318771, "state": 0}, "cy": {"val": 347.1948978, "state": 0}, "k1": )"
    R"({"val": -0.004217595773, "state": 0}, "k2": {"val": 0.07018575811, "state": 0}, "k3": {"val": )"
    R"(-0.1115903081, "state": 0}, "k4": {"val": 0.0, "state": 0}, "k5": {"val": 0.0, "state": 0}, "k6": )"
    R"({"val": 0.0, "state": 0}, "p1": {"val": -5.691798247e-05, "state": 0}, "p2": {"val": -9.427669125e-05, )"
    R"("state": 0}, "s1": {"val": 0, "state": 2}, "s2": {"val": 0, "state": 2}, "s3": {"val": 0, "state": 2}, )"
    R"("s4": {"val": 0, "state": 2}, "tauX": {"val": 0, "state": 2}, "tauY": {"val": 0, "state": 2}}, )"
    R"("CameraModelCRT": {"CameraModelBase": {"imageSize": {"width": 1280, "height": 720}}}}, "valid": 1}, )"
    R"("polymorphic_id": 2147483649, "polymorphic_name": "LENSMODEL_OPENCV8"}, "transform": {"rotation": )"
    R"({"rx": 0, "ry": 0, "rz": 0}, "translation": {"x": 0, "y": 0, "z": 0}}, "camera_index": 0}]})";

// A calibration from its JSON (closed: unavailable without the closed part) and what
// is made of it: each change a new value, the one given unchanged. The numbers
// against the reference: the parity family calibration-api.
TEST_CASE("calibration: from JSON, controls, rescaled, a canvas, rectify, depth") {
  depz_calibration *cal = nullptr;
  const depz_status s = depz_calibration_from_json(kMonoCalibration, &cal);
  if (!DEPZ_TEST_WITH_PRIVATE) {
    CHECK(s == DEPZ_E_UNAVAILABLE);
    CHECK(cal == nullptr);
    CHECK(last_details().find("\"part\": \"closed\"") != std::string::npos);
    return;
  }
  REQUIRE(s == DEPZ_OK);
  depz_calibration *bad = nullptr;
  CHECK(depz_calibration_from_json("{\"version\": 3}", &bad) == DEPZ_E_CALIBRATION_MALFORMED);
  CHECK(bad == nullptr);
  CHECK(depz_calibration_from_json(nullptr, &bad) == DEPZ_E_INVALID_ARGUMENT);
  depz_calibration_info_t info{};
  info.struct_size = sizeof info;
  REQUIRE(depz_calibration_info(cal, &info) == DEPZ_OK);
  CHECK(info.is_stereo == 0);
  CHECK(info.image_width == 1280);
  CHECK(std::isnan(info.focal_canvas_px));
  CHECK(info.focal_native_px > 1000.0);
  CHECK(std::isnan(info.range_factor_m));  // a mono calibration: none
  {  // a caller of before range_factor_m: nothing past its size
    depz_calibration_info_t old;
    std::memset(&old, 0xAB, sizeof old);
    old.struct_size = static_cast<uint32_t>(offsetof(depz_calibration_info_t, range_factor_m));
    REQUIRE(depz_calibration_info(cal, &old) == DEPZ_OK);
    CHECK(std::isnan(old.focal_canvas_px));
    const auto *b = reinterpret_cast<const unsigned char *>(&old);
    CHECK(std::all_of(b + offsetof(depz_calibration_info_t, range_factor_m), b + sizeof old,
                      [](unsigned char x) { return x == 0xAB; }));
  }
  // the controls: canvas_fit_mode, rectify_alpha
  size_t n = 0;
  REQUIRE(depz_calibration_control_count(cal, &n) == DEPZ_OK);
  REQUIRE(n == 2);
  depz_control_t c{};
  c.struct_size = sizeof c;
  REQUIRE(depz_calibration_control_at(cal, 0, &c) == DEPZ_OK);
  CHECK(std::string(c.name) == "canvas_fit_mode");
  CHECK(c.is_text == 1);
  CHECK(std::string(c.value_text) == "fit-with-padding-middle");
  CHECK(c.enum_count == 3);
  depz_enum_member_t em{};
  em.struct_size = sizeof em;
  REQUIRE(depz_calibration_control_enum_member(cal, "canvas_fit_mode", 2, &em) == DEPZ_OK);
  CHECK(std::string(em.value_text) == "fill-with-cropping");
  CHECK(depz_calibration_control_enum_member(cal, "canvas_fit_mode", 3, &em) == DEPZ_E_INVALID_ARGUMENT);
  REQUIRE(depz_calibration_control_at(cal, 1, &c) == DEPZ_OK);
  CHECK(std::string(c.name) == "rectify_alpha");
  CHECK(c.max == 1.0);
  CHECK(depz_calibration_control_at(cal, 2, &c) == DEPZ_E_INVALID_ARGUMENT);
  depz_calibration *alpha = nullptr;
  REQUIRE(depz_calibration_with_control_number(cal, "rectify_alpha", 1.7, &alpha) == DEPZ_OK);
  REQUIRE(depz_calibration_control_at(alpha, 1, &c) == DEPZ_OK);
  CHECK(c.value == 1.0);  // clamped
  REQUIRE(depz_calibration_control_at(cal, 1, &c) == DEPZ_OK);
  CHECK(c.value == 0.0);  // the one given is unchanged
  depz_calibration *refused = nullptr;
  CHECK(depz_calibration_with_control_number(cal, "no_such", 1.0, &refused) == DEPZ_E_NOT_FOUND);
  CHECK(last_details() == "{\"control\": \"no_such\"}");
  CHECK(depz_calibration_with_control_text(cal, "canvas_fit_mode", "stretch", &refused) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_calibration_with_control_text(cal, "rectify_alpha", "x", &refused) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(refused == nullptr);
  depz_calibration_release(alpha);
  // rescaled: the same aspect ratio only
  depz_calibration *half = nullptr;
  REQUIRE(depz_calibration_rescaled(cal, 640, 360, &half) == DEPZ_OK);
  REQUIRE(depz_calibration_info(half, &info) == DEPZ_OK);
  CHECK(info.image_width == 640);
  CHECK(depz_calibration_rescaled(cal, 640, 240, &refused) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_calibration_rescaled(cal, 0, 720, &refused) == DEPZ_E_INVALID_ARGUMENT);
  depz_calibration_release(half);
  // no canvas yet
  depz_canvas_layout_t lay{};
  lay.struct_size = sizeof lay;
  CHECK(depz_calibration_canvas_layout(cal, &lay) == DEPZ_E_INVALID_STATE);
  float d1 = 1.0f, z1 = 0.0f;
  CHECK(depz_calibration_disparity_to_depth(cal, &d1, 1, 1, &z1) == DEPZ_E_UNAVAILABLE);  // mono
  // a canvas
  depz_canvas_options_t opt;
  depz_canvas_options_init(&opt);
  CHECK(opt.struct_size == sizeof opt);
  opt.canvas_width = 320;
  opt.canvas_height = 180;
  CHECK(depz_calibration_with_canvas(cal, nullptr, &refused) == DEPZ_E_INVALID_ARGUMENT);
  opt.eye = DEPZ_EYE_RIGHT;
  CHECK(depz_calibration_with_canvas(cal, &opt, &refused) == DEPZ_E_INVALID_ARGUMENT);  // mono: no right eye
  opt.eye = DEPZ_EYE_LEFT;
  depz_calibration *k = nullptr;
  REQUIRE(depz_calibration_with_canvas(cal, &opt, &k) == DEPZ_OK);
  REQUIRE(depz_calibration_canvas_layout(k, &lay) == DEPZ_OK);
  CHECK(lay.canvas_width == 320);
  CHECK(lay.canvas_height == 180);
  CHECK(lay.is_view == 0);
  CHECK(lay.is_border_replicate == 1);
  CHECK(lay.valid_w <= 320);
  REQUIRE(depz_calibration_info(k, &info) == DEPZ_OK);
  CHECK(info.focal_canvas_px > 0.0);
  double P[12];
  REQUIRE(depz_calibration_canvas_projection(k, DEPZ_EYE_LEFT, P) == DEPZ_OK);
  CHECK(P[0] == doctest::Approx(info.focal_canvas_px));
  CHECK(depz_calibration_canvas_projection(k, DEPZ_EYE_RIGHT, P) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_calibration_canvas_projection(cal, DEPZ_EYE_LEFT, P) == DEPZ_E_INVALID_STATE);
  const size_t px = 320 * 180;
  std::vector<int16_t> xy(2 * px);
  std::vector<uint16_t> idx(px);
  REQUIRE(depz_calibration_canvas_map(k, DEPZ_EYE_LEFT, xy.data(), idx.data(), px) == DEPZ_OK);
  CHECK(depz_calibration_canvas_map(k, DEPZ_EYE_LEFT, xy.data(), idx.data(), px - 1) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_calibration_canvas_map(k, DEPZ_EYE_RIGHT, xy.data(), idx.data(), px) == DEPZ_E_INVALID_ARGUMENT);
  // the canvas centre reads near the principal point (scale 0.25)
  const size_t centre = 90 * 320 + 160;
  CHECK(xy[2 * centre] == doctest::Approx(658.0).epsilon(0.05));
  CHECK(xy[2 * centre + 1] == doctest::Approx(347.0).epsilon(0.05));
  // rectify a uniform grey eye: a uniform grey canvas (border replicated)
  std::vector<unsigned char> raw(1280 * 720 * 3, 117), out(px * 3, 0);
  depz_image_t img{};
  img.struct_size = sizeof img;
  img.data = raw.data();
  img.width = 1280;
  img.height = 720;
  img.stride_bytes = 1280 * 3;
  img.format = DEPZ_PIX_BGR8;
  REQUIRE(depz_calibration_rectify(k, DEPZ_EYE_DEFAULT, &img, out.data(), 320 * 3) == DEPZ_OK);
  CHECK(std::all_of(out.begin(), out.end(), [](unsigned char v) { return v == 117; }));
  CHECK(depz_calibration_rectify(k, DEPZ_EYE_LEFT, &img, out.data(), 320 * 3 - 1) == DEPZ_E_INVALID_ARGUMENT);
  img.width = 0x55555556;  // 3 * width is 2 in 32 bits
  CHECK(depz_calibration_rectify(k, DEPZ_EYE_LEFT, &img, out.data(), 320 * 3) == DEPZ_E_INVALID_ARGUMENT);
  img.width = 1280;
  img.format = DEPZ_PIX_F32;
  CHECK(depz_calibration_rectify(k, DEPZ_EYE_LEFT, &img, out.data(), 320 * 3) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_calibration_rectify(cal, DEPZ_EYE_LEFT, &img, out.data(), 320 * 3) != DEPZ_OK);
  // points of a depth map: z is the depth on a pinhole canvas
  std::vector<float> depth(px, 2.0f), points(px * 3);
  REQUIRE(depz_calibration_depth_to_point_cloud(k, depth.data(), 320, 180, points.data()) == DEPZ_OK);
  CHECK(points[centre * 3 + 2] == doctest::Approx(2.0));
  // depz.hpp
  depz::Calibration hc = depz::Calibration::from_json(kMonoCalibration);
  CHECK(hc.controls().size() == 2);
  depz::Calibration hk = hc.with_control("canvas_fit_mode", "fill-with-cropping").with_canvas(opt);
  CHECK(hk.canvas_layout().valid_w == 320);
  try {
    hc.with_control("rectify_alpha", "x");
    FAIL("no exception");
  } catch (const depz::DepzError &e) {
    CHECK(e.code() == depz::ErrorCode::INVALID_ARGUMENT);
  }
  depz_calibration_release(k);
  depz_calibration_release(cal);
}

// A usable camera: its identity, its modes, its base calibration (read as it was
// resolved; none without the closed part), a source made but not opened.
static void check_usable_camera(depz_camera *cam, const std::string &serial) {
  depz_camera_info_t info{};
  info.struct_size = sizeof info;
  REQUIRE(depz_camera_info(cam, &info) == DEPZ_OK);
  CHECK(std::string(info.serial) == serial);
  CHECK(std::string(info.camera_family).size() > 0);
  // the stored calibration's facts: a usable camera's calibration verified, so its number,
  // scheme, crc (4 lower-case hexadecimal digits) and source are known; none without the
  // closed part
  if (DEPZ_TEST_WITH_PRIVATE) {
    CHECK(info.has_calibration_number == 1);
    CHECK(info.calibration_number >= 1);
    CHECK(info.has_calibration_scheme == 1);
    CHECK(info.calibration_source != DEPZ_CALIBRATION_SOURCE_NONE);
    const std::string crc = info.calibration_crc;
    CHECK(crc.size() == 4);
    CHECK(crc.find_first_not_of("0123456789abcdef") == std::string::npos);
  } else {
    CHECK(info.has_firmware == 0);
    CHECK(info.has_calibration_number == 0);
    CHECK(info.has_calibration_scheme == 0);
    CHECK(info.calibration_crc[0] == '\0');
    CHECK(info.calibration_source == DEPZ_CALIBRATION_SOURCE_NONE);
  }
  // a caller of before the append: the prefix its struct_size covers, nothing past it
  {
    depz_camera_info_t old{};
    std::memset(&old, 0x5a, sizeof old);
    old.struct_size = static_cast<uint32_t>(offsetof(depz_camera_info_t, has_firmware));
    REQUIRE(depz_camera_info(cam, &old) == DEPZ_OK);
    CHECK(std::string(old.serial) == serial);
    const auto *past = reinterpret_cast<const unsigned char *>(&old) + offsetof(depz_camera_info_t, has_firmware);
    CHECK(std::all_of(past, reinterpret_cast<const unsigned char *>(&old + 1), [](unsigned char b) { return b == 0x5a; }));
  }
  size_t modes = 0;
  REQUIRE(depz_camera_mode_count(cam, &modes) == DEPZ_OK);
  CHECK(modes > 0);
  int defaults = 0;
  for (size_t k = 0; k < modes; k++) {
    depz_mode_t m{};
    m.struct_size = sizeof m;
    REQUIRE(depz_camera_mode_at(cam, k, &m) == DEPZ_OK);
    defaults += m.is_default;
  }
  CHECK(defaults == 1);
  depz_mode_t m{};
  m.struct_size = sizeof m;
  CHECK(depz_camera_mode_at(cam, modes, &m) == DEPZ_E_INVALID_ARGUMENT);
  depz_calibration *cal = nullptr;
  CHECK(depz_camera_calibration(cam, &cal) == (DEPZ_TEST_WITH_PRIVATE ? DEPZ_OK : DEPZ_E_UNAVAILABLE));
  depz_calibration_release(cal);
  depz_source *src = nullptr;
  CHECK(depz_source_create_camera(cam, "1x1@1/MJPG", 0, 0, &src) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_source_create_camera(cam, nullptr, 320, 0, &src) == DEPZ_E_INVALID_ARGUMENT);
  REQUIRE(depz_source_create_camera(cam, nullptr, 0, 0, &src) == DEPZ_OK);  // opens nothing
  depz_source_info_t si{};
  si.struct_size = sizeof si;
  CHECK(depz_source_info(src, &si) == DEPZ_E_INVALID_STATE);
  depz_source_release(src);
}

// Cameras (open since 2026-12-03): what is attached is listed from sysfs.
// A build with the closed part reads a DEPZ camera's calibration as it resolves
// it - its flash record, through the camera's extension unit (requests to the
// camera) - so there no camera is resolved without the leave of
// DEPZ_TEST_CAMERA_SERIAL (the reference's hardware tests), and then only the
// one it names (find, never the scan, which resolves every attached camera).
// Without the closed part the scan reads sysfs alone and runs on any machine
// (none attached: an empty list). The hardware gate (hardware_gate.cmake) checks
// that every test that reaches a camera says so.
// The listing opens and reads no camera (enumeration and USB descriptors alone): it
// runs on any machine, with or without the closed part and a camera's leave.
TEST_CASE("cameras: the listing without opening any") {
  Context c;
  depz_attached_list *l = nullptr;
  CHECK(depz_list_cameras(c.ctx, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_list_cameras(nullptr, &l) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(l == nullptr);
  REQUIRE(depz_list_cameras(c.ctx, &l) == DEPZ_OK);
  REQUIRE(l != nullptr);
  size_t n = 99;
  REQUIRE(depz_attached_list_count(l, &n) == DEPZ_OK);
  depz_attached_camera_t a{};
  a.struct_size = sizeof a;
  CHECK(depz_attached_list_at(l, n, &a) == DEPZ_E_INVALID_ARGUMENT);
  for (size_t i = 0; i < n; i++) {
    REQUIRE(depz_attached_list_at(l, i, &a) == DEPZ_OK);
    CHECK(std::string(a.serial).size() > 0);
    CHECK(std::string(a.os_id).size() > 0);
    CHECK((a.accessible == -1 || a.accessible == 0 || a.accessible == 1));
  }
  depz_attached_list_release(l);
  depz_attached_list_release(nullptr);
}

// App-provided cameras (docs/architecture/app-usb-cameras.md): the argument checks, the
// platform, the event wait's timeout; the set itself is the parity family usbfs (app_devices).
TEST_CASE("cameras: app-provided cameras: the checks, remove of none, an event wait that times out") {
  Context c;
  depz_attached_camera_t a{};
  a.struct_size = sizeof a;
  CHECK(depz_usb_device_add(nullptr, 3, &a) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_usb_device_add(c.ctx, 3, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  depz_attached_camera_t unsized{};
  CHECK(depz_usb_device_add(c.ctx, 3, &unsized) == DEPZ_E_UNSUPPORTED_VERSION);
#if defined(__linux__)
  CHECK(depz_usb_device_add(c.ctx, -1, &a) == DEPZ_E_INVALID_ARGUMENT);
  {
    // a descriptor of another file: invalid_argument, and the caller's descriptor stays its own
    std::string path = (std::filesystem::temp_directory_path() / "depz-abi-usbfd-XXXXXX").string();
    const int fd = ::mkstemp(path.data());
    REQUIRE(fd >= 0);
    ::unlink(path.c_str());
    CHECK(depz_usb_device_add(c.ctx, fd, &a) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(::fcntl(fd, F_GETFD) != -1);
    ::close(fd);
  }
#else
  CHECK(depz_usb_device_add(c.ctx, 3, &a) == DEPZ_E_UNSUPPORTED_PLATFORM);
#endif
  int32_t removed = 7;
  CHECK(depz_usb_device_remove(c.ctx, nullptr, &removed) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_usb_device_remove(c.ctx, "RRX6L1PSJ4", nullptr) == DEPZ_E_INVALID_ARGUMENT);
  REQUIRE(depz_usb_device_remove(c.ctx, "RRX6L1PSJ4", &removed) == DEPZ_OK);
  CHECK(removed == 0);
  depz_camera_event_t e{};
  e.struct_size = sizeof e;
  CHECK(depz_camera_event_wait(nullptr, 0, &e) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_camera_event_wait(c.ctx, -2, &e) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_camera_event_wait(c.ctx, 0, &e) == DEPZ_E_TIMEOUT);
  const auto t0 = std::chrono::steady_clock::now();
  CHECK(depz_camera_event_wait(c.ctx, 50, &e) == DEPZ_E_TIMEOUT);
  CHECK(std::chrono::steady_clock::now() - t0 >= std::chrono::milliseconds(40));
  depz_attached_list *l = nullptr;  // nothing added: the listing is the system's alone
  REQUIRE(depz_list_cameras(c.ctx, &l) == DEPZ_OK);
  size_t n = 0;
  REQUIRE(depz_attached_list_count(l, &n) == DEPZ_OK);
  for (size_t i = 0; i < n; i++) {
    REQUIRE(depz_attached_list_at(l, i, &a) == DEPZ_OK);
    CHECK(a.app_provided == 0);
  }
  depz_attached_list_release(l);
}

#if defined(__linux__)
// A stand-in camera (DEPZ_TEST_SYSFS_ROOT: a sysfs tree of the test's own) scanned through the
// C ABI: with the closed part its calibration hook runs from cam::resolve_device, after the
// scope that chose it ended (the aarch64 scan crash: the hook read through a dangling
// reference; ASan's stack-use-after-scope). Its node does not exist: the flash read refuses.
TEST_CASE("cameras: a stand-in camera is scanned and listed; its calibration hook runs safely") {
  namespace fs = std::filesystem;
  const fs::path root = fs::temp_directory_path() /
                        ("depz-abi-sysfs-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  REQUIRE(root.filename().string().rfind("depz-abi-sysfs-", 0) == 0);
  auto put = [](const fs::path &p, const std::string &text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p) << text;
  };
  const std::string label = "DEPZ Minima AN8OTLFRM4-5-2-81-fef2";  // a real Minima's (the boards' crash)
  const fs::path usb = root / "devices" / "usb9" / "9-1";
  put(usb / "idVendor", "1bcf\n");
  put(usb / "idProduct", "e00b\n");
  put(usb / "product", label + "\n");
  put(usb / "serial", "AN8OTLFRM4-5-2-81-fef2\n");
  put(usb / "9-1:1.0" / "interface", label + "\n");
  const fs::path v4l = root / "class" / "video4linux" / "video97";
  put(v4l / "index", "0\n");
  fs::create_directory_symlink(usb / "9-1:1.0", v4l / "device");
  // the longest name of the vectors (contracts/cameras/listing.json: a packed calibration
  // word, 109 UTF-16 units, 259 UTF-8 bytes) on a second camera
  const std::string long_label =
      "DEPZ Varius v2.1 RNMU8D2H1L-1-1-8 "
      "\u28ff\u2823\u2847\u286a\u2844\u2887\u2801\u2890\u1406\u14d3\ua6b7\u15cc\u2a54\u1382\u148a\u2361"
      "\u4dd0\u16b8\u23df\u18b4\u23c1\u2a8d\u2802\ua540\u152b\u15e8\u151e\u250d\u1529\u1624\u2297\u2380"
      "\u255d\u2928\u2557\ua6c7\u16a1\u4ddb\ua501\u2dac\u2569\ua4d3\u2a98\ua590\u2845\u29b7\ua6d2\u1628"
      "\u2dc8\u2a2a\u12cb\u2a62\u28ee\u1569\u14fb\u15a7\u2d5d\u15c6\u1598\u2815\u2327\u2a12\ua522\u253f"
      "\u21bf\u289b\u148f\u2dde\u2ae9\u2d45\u2a46\u2536\u2a94\u14ff\u22c1";
  REQUIRE(long_label.size() == 259);
  const fs::path usb2 = root / "devices" / "usb9" / "9-2";
  put(usb2 / "idVendor", "1bcf\n");
  put(usb2 / "idProduct", "eed0\n");
  put(usb2 / "product", long_label + "\n");
  put(usb2 / "serial", "RNMU8D2H1L-1-1-8\n");
  put(usb2 / "9-2:1.0" / "interface", long_label + "\n");
  const fs::path v4l2 = root / "class" / "video4linux" / "video98";
  put(v4l2 / "index", "0\n");
  fs::create_directory_symlink(usb2 / "9-2:1.0", v4l2 / "device");
  setenv("DEPZ_TEST_SYSFS_ROOT", root.string().c_str(), 1);
  {
    Context c;
    depz_attached_list *l = nullptr;
    REQUIRE(depz_list_cameras(c.ctx, &l) == DEPZ_OK);
    size_t n = 0;
    REQUIRE(depz_attached_list_count(l, &n) == DEPZ_OK);
    REQUIRE(n == 2);
    depz_attached_camera_t a{};
    a.struct_size = sizeof a;
    REQUIRE(depz_attached_list_at(l, 0, &a) == DEPZ_OK);
    CHECK(std::string(a.name) == "DEPZ Minima");
    CHECK(std::string(a.serial) == "AN8OTLFRM4");
    CHECK(std::string(a.os_id) == "/dev/video97");
    REQUIRE(depz_attached_list_at(l, 1, &a) == DEPZ_OK);  // listing.json's answer for it
    CHECK(std::string(a.name) == "DEPZ");
    CHECK(std::string(a.serial) == "RNMU8D2H1L");
    CHECK(std::string(a.os_id) == "/dev/video98");
    depz_attached_list_release(l);
    for (int round = 0; round < 3; round++) {  // the hook's call, more than once
      // round 0 the plain call, 1 with web = 0 (no network for the call), 2 NULL options
      depz_camera_list *list = nullptr;
      depz_scan_options_t offline;
      depz_scan_options_init(&offline);
      CHECK(offline.web == 1);
      offline.web = 0;
      if (round == 0) {
        REQUIRE(depz_scan_cameras(c.ctx, &list) == DEPZ_OK);
      } else {
        REQUIRE(depz_scan_cameras_with_options(c.ctx, round == 1 ? &offline : nullptr, &list) == DEPZ_OK);
      }
      REQUIRE(depz_camera_list_count(list, &n) == DEPZ_OK);
      REQUIRE(n == 2);
      depz_camera_status_t st{};
      st.struct_size = sizeof st;
      REQUIRE(depz_camera_list_status(list, 0, &st) == DEPZ_OK);
      CHECK(std::string(st.serial) == "AN8OTLFRM4");
      CHECK(std::string(st.name) == "DEPZ Minima");
      if (DEPZ_TEST_WITH_PRIVATE) {
        CHECK(st.state == DEPZ_CAMERA_UNUSABLE);  // its flash cannot be read: /dev/video97 is not there
        CHECK(st.code != DEPZ_OK);
      }
      REQUIRE(depz_camera_list_status(list, 1, &st) == DEPZ_OK);
      CHECK(std::string(st.serial) == "RNMU8D2H1L");
      depz_camera_list_release(list);
    }
    depz_camera *cam = nullptr;
    const depz_status found = depz_find_camera(c.ctx, "AN8OTLFRM4", &cam);
    if (found == DEPZ_OK) depz_camera_release(cam);
    if (DEPZ_TEST_WITH_PRIVATE) CHECK(found != DEPZ_OK);
    depz_scan_options_t offline;
    depz_scan_options_init(&offline);
    offline.web = 0;
    cam = nullptr;
    const depz_status found_offline = depz_find_camera_with_options(c.ctx, "AN8OTLFRM4", &offline, &cam);
    if (found_offline == DEPZ_OK) depz_camera_release(cam);
    if (DEPZ_TEST_WITH_PRIVATE) CHECK(found_offline != DEPZ_OK);
    else CHECK(found_offline == found);
  }
  unsetenv("DEPZ_TEST_SYSFS_ROOT");
  std::error_code ec;
  fs::remove_all(root, ec);
}
#endif

#if defined(__linux__)
// Two cameras attached, one of them unusable: the good one is found by its serial, and without
// one, wherever it is in the list; the other's serial gives that camera's own reason.
TEST_CASE("cameras: two attached, one unusable: each is found by its own serial, in any order") {
  if (!DEPZ_TEST_WITH_PRIVATE) return;  // the calibration of the good one is read by the closed part
  namespace fs = std::filesystem;
  struct Unit {
    std::string label, usb_serial, pid;
  };
  // its calibration is in its name (contracts/cameras/resolve.json): usable without its flash
  const Unit good{
      "DEPZ Varius RRX6L1PSJ4-12-1-8-294a "
          "\u2801\u2a1f\u25d0\u1398\u133d\u297f\u1398\u162c\u1450\u2349\u220f\u1675\u220b\u16e6\u2914\ua589"
          "\u25dc\u143a\ua618\u21f4\ua549\u1455\u2238\u21a8\u2927\ua6d6\ua6de\u2300\u1640\u28ad\u162a\ua611"
          "\u2ae8\u23e2\u2348\u2335\u162c\u1567\u2d87\ua589\u123e\u2807\u1482\u29d4\u15aa\u22f7\u2273\u4dc8"
          "\u1609\u1522\u22fb\u250d\u2917\ua516\u4de8\u1395\u18b9\u2af1\ua5fe\u1296\u21c5\u2257\ua6c4\u2970"
          "\u2825\u2ad9",
      "RRX6L1PSJ4-12-1-8-294a", "e027"};
  struct Bad {
    Unit unit;
    const char *serial;
    depz_status code;
    depz_camera_state state;
  };
  const Bad bads[] = {
      {{"DEPZ Minima TESTMPRM7UGHV-1-1-81-ceb4", "TESTMPRM7UGHV-1-1-81-ceb4", "e000"},
       "TESTMPRM7UGHV", DEPZ_E_INVALID_SERIAL, DEPZ_CAMERA_UNUSABLE},
      {{"DEPZ Minima v2.1 MRQ7K2ZT4A", "MRQ7K2ZT4A", "acb8"},
       "MRQ7K2ZT4A", DEPZ_E_LEGACY_CAMERA, DEPZ_CAMERA_NEEDS_UPDATE},
  };
  depz_scan_options_t offline;
  depz_scan_options_init(&offline);
  offline.web = 0;
  for (const Bad &bad : bads)
    for (const bool good_first : {false, true}) {
      CAPTURE(std::string(bad.serial));
      CAPTURE(good_first);
      const fs::path root = fs::temp_directory_path() / ("depz-abi-two-" + std::to_string(std::chrono::steady_clock::now()
                                                                                             .time_since_epoch()
                                                                                             .count()));
      REQUIRE(root.filename().string().rfind("depz-abi-two-", 0) == 0);
      const auto put = [](const fs::path &p, const std::string &text) {
        fs::create_directories(p.parent_path());
        std::ofstream(p) << text;
      };
      const auto attach = [&](const Unit &u, const std::string &port, const std::string &node) {
        const fs::path usb = root / "devices" / "usb9" / port;
        put(usb / "idVendor", "1bcf\n");
        put(usb / "idProduct", u.pid + "\n");
        put(usb / "product", u.label + "\n");
        put(usb / "serial", u.usb_serial + "\n");
        put(usb / (port + ":1.0") / "interface", u.label + "\n");
        put(root / "class" / "video4linux" / node / "index", "0\n");
        fs::create_directory_symlink(usb / (port + ":1.0"), root / "class" / "video4linux" / node / "device");
      };
      attach(good, "9-1", good_first ? "video96" : "video98");
      attach(bad.unit, "9-2", "video97");
      setenv("DEPZ_TEST_SYSFS_ROOT", root.string().c_str(), 1);
      {
        Context c;
        for (const char *serial : {"RRX6L1PSJ4", static_cast<const char *>(nullptr)}) {
          depz_camera *cam = nullptr;
          REQUIRE(depz_find_camera_with_options(c.ctx, serial, &offline, &cam) == DEPZ_OK);
          depz_camera_info_t info{};
          info.struct_size = sizeof info;
          REQUIRE(depz_camera_info(cam, &info) == DEPZ_OK);
          CHECK(std::string(info.serial) == "RRX6L1PSJ4");
          depz_camera_release(cam);
        }
        std::string lower = bad.serial;
        for (char &ch : lower)
          if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        depz_camera *none = nullptr;
        CHECK(depz_find_camera_with_options(c.ctx, lower.c_str(), &offline, &none) == bad.code);
        CHECK(none == nullptr);
        CAPTURE(last_details());
        CHECK(last_details().find(std::string("\"serial\":\"") + bad.serial + "\"") != std::string::npos);
        depz_camera_list *list = nullptr;
        REQUIRE(depz_scan_cameras_with_options(c.ctx, &offline, &list) == DEPZ_OK);
        size_t n = 0;
        REQUIRE(depz_camera_list_count(list, &n) == DEPZ_OK);
        REQUIRE(n == 2);
        for (size_t i = 0; i < n; i++) {
          depz_camera_status_t st{};
          st.struct_size = sizeof st;
          REQUIRE(depz_camera_list_status(list, i, &st) == DEPZ_OK);
          const bool is_good = (i == 0) == good_first;
          CHECK(std::string(st.serial) == (is_good ? "RRX6L1PSJ4" : bad.serial));
          CHECK(st.state == (is_good ? DEPZ_CAMERA_USABLE : bad.state));
          CHECK(st.code == (is_good ? DEPZ_OK : bad.code));
        }
        depz_camera_list_release(list);
      }
      unsetenv("DEPZ_TEST_SYSFS_ROOT");
      std::error_code ec;
      fs::remove_all(root, ec);
    }
}
#endif

#if defined(__linux__)
// depz_camera_on_usb_port (Python: camera_on_usb_port; F-lead-35): a camera on its factory
// firmware (no DEPZ name: depz_list_cameras skips it) found by its USB port in a sysfs tree of
// the test's own, as the model named (its family, the turn of its eyes, no serial, no
// calibration); its source finds the device on the port again at every open (renumbered: the
// open goes to the new node; gone: camera_not_found with the port). The nodes do not exist, so
// each open stops at the stream with camera_not_found naming the node it went to.
TEST_CASE("cameras: a camera opened by its USB port as a model, found again by the port at every open") {
  namespace fs = std::filesystem;
  const fs::path root = fs::temp_directory_path() /
                        ("depz-abi-port-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  REQUIRE(root.filename().string().rfind("depz-abi-port-", 0) == 0);
  auto put = [](const fs::path &p, const std::string &text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p) << text;
  };
  const fs::path usb = root / "devices" / "usb3" / "3-2";
  put(usb / "idVendor", "1bcf\n");
  put(usb / "idProduct", "2c99\n");
  put(usb / "product", "SPCA Test Cam\n");
  fs::create_directories(usb / "3-2:1.0");
  auto node = [&](const std::string &name, const std::string &index) {
    const fs::path v4l = root / "class" / "video4linux" / name;
    put(v4l / "index", index + "\n");
    fs::create_directory_symlink(usb / "3-2:1.0", v4l / "device");
  };
  node("video95", "1");  // its metadata node: never the one opened
  node("video96", "0");
  setenv("DEPZ_TEST_SYSFS_ROOT", root.string().c_str(), 1);
  const char *blocked = std::getenv("DEPZ_TEST_NO_DEVICES");
  const std::string blocked_was = blocked != nullptr ? blocked : "";
  unsetenv("DEPZ_TEST_NO_DEVICES");  // the nodes of the tree do not exist: nothing real is opened
  auto model_of = [](const char *serial) {
    depz_camera_model_t m{};
    m.struct_size = sizeof m;
    REQUIRE(depz_camera_model_of_serial(serial, &m) == DEPZ_OK);
    return m;
  };
  const depz_camera_model_t varius_v = model_of("GVX6L1PSJ4");
  REQUIRE(varius_v.eye_rotations_deg[0] != 0);
  // a field of the last error's details: its text value ("" none)
  auto detail = [](const std::string &key) -> std::string {
    const std::string d = last_details();
    const std::regex re("\"" + key + "\": ?\"([^\"]*)\"");
    std::smatch m;
    return std::regex_search(d, m, re) ? m[1].str() : "";
  };
  {
    Context c;
    depz_attached_list *l = nullptr;
    REQUIRE(depz_list_cameras(c.ctx, &l) == DEPZ_OK);
    size_t n = 9;
    REQUIRE(depz_attached_list_count(l, &n) == DEPZ_OK);
    CHECK(n == 0);  // no DEPZ name: not a listed camera
    depz_attached_list_release(l);

    depz_camera *cam = nullptr;
    REQUIRE(depz_camera_on_usb_port(c.ctx, " 3-2 ", varius_v.id, &cam) == DEPZ_OK);
    depz_camera_info_t info{};
    info.struct_size = sizeof info;
    REQUIRE(depz_camera_info(cam, &info) == DEPZ_OK);
    CHECK(std::string(info.serial).empty());
    CHECK(std::string(info.name) == "SPCA Test Cam");
    CHECK(std::string(info.camera_family) == "varius");
    CHECK(info.eye_rotations_deg[0] == varius_v.eye_rotations_deg[0]);
    CHECK(info.eye_rotations_deg[1] == varius_v.eye_rotations_deg[1]);
    CHECK(info.eyes_swapped == varius_v.eyes_swapped);
    CHECK(info.is_stereo == 1);
    // (a name that carries no firmware number: the sensors as they are mounted, the model's own turns)
    CHECK((info.has_firmware | info.has_calibration_number | info.has_calibration_scheme) == 0);
    CHECK(info.calibration_source == DEPZ_CALIBRATION_SOURCE_NONE);
    size_t modes = 0;
    REQUIRE(depz_camera_mode_count(cam, &modes) == DEPZ_OK);
    CHECK(modes > 0);

    depz_source *src = nullptr;
    REQUIRE(depz_source_create_camera(cam, nullptr, 0, 0, &src) == DEPZ_OK);
    auto open_went_to = [&]() -> std::string {
      const depz_status st = depz_source_open(src);
      if (st == DEPZ_OK) {
        depz_source_close(src);
        return "opened";
      }
      if (st != DEPZ_E_CAMERA_NOT_FOUND) return depz_status_name(st);
      const std::string os_id = detail("os_id");
      return !os_id.empty() ? os_id : "port:" + detail("usb_port");
    };
    CHECK(open_went_to() == "/dev/video96");
    // renumbered: the node on the port now is the one opened
    fs::remove(root / "class" / "video4linux" / "video96" / "device");
    fs::remove_all(root / "class" / "video4linux" / "video96");
    node("video99", "0");
    CHECK(open_went_to() == "/dev/video99");
    // gone from the port
    fs::remove_all(root / "class" / "video4linux");
    CHECK(open_went_to() == "port:3-2");
    depz_source_release(src);
    depz_camera_release(cam);

    // refusals
    cam = nullptr;
    CHECK(depz_camera_on_usb_port(c.ctx, "3-9", varius_v.id, &cam) == DEPZ_E_CAMERA_NOT_FOUND);
    CHECK(detail("usb_port") == "3-9");
    CHECK(cam == nullptr);
    CHECK(depz_camera_on_usb_port(c.ctx, "   ", varius_v.id, &cam) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(detail("usb_port") == "   ");
    CHECK(depz_camera_on_usb_port(c.ctx, nullptr, varius_v.id, &cam) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(depz_camera_on_usb_port(c.ctx, "3-2", "v_NONE", &cam) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(detail("camera_model") == "v_NONE");
    CHECK(depz_camera_on_usb_port(c.ctx, "3-2", nullptr, &cam) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(depz_camera_on_usb_port(nullptr, "3-2", varius_v.id, &cam) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(depz_camera_on_usb_port(c.ctx, "3-2", varius_v.id, nullptr) == DEPZ_E_INVALID_ARGUMENT);

    // The firmware number its name carries decides the turn of a Varius V's eyes with the model
    // (contracts/camera_models.json right_half_turned_firmware: 3 turns the right half's sensor,
    // 2 does not); a name whose serial is a model without turned eyes counts another image's
    // numbers: not known, the sensors as mounted.
    struct Named {
      const char *port, *product;
      int has_firmware, firmware, right;
    };
    const Named named[] = {
        {"3-4", "DEPZ Varius GVX6L1PSJ4-3-0-0-e2f5", 1, 3, -varius_v.eye_rotations_deg[1]},
        {"3-5", "DEPZ Varius GVX6L1PSJ4-2-0-0-cb45", 1, 2, varius_v.eye_rotations_deg[1]},
        {"3-6", "DEPZ Varius VRX6L1PSJ4-3-0-0-2899", 0, 0, varius_v.eye_rotations_deg[1]},
    };
    int video = 80;
    for (const Named &cam_named : named) {
      const fs::path at = root / "devices" / "usb3" / cam_named.port;
      put(at / "idVendor", "1bcf\n");
      put(at / "idProduct", "2c99\n");
      put(at / "product", std::string(cam_named.product) + "\n");
      fs::create_directories(at / (std::string(cam_named.port) + ":1.0"));
      const fs::path v4l = root / "class" / "video4linux" / ("video" + std::to_string(video++));
      put(v4l / "index", "0\n");
      fs::create_directory_symlink(at / (std::string(cam_named.port) + ":1.0"), v4l / "device");
      depz_camera *turned = nullptr;
      REQUIRE(depz_camera_on_usb_port(c.ctx, cam_named.port, varius_v.id, &turned) == DEPZ_OK);
      depz_camera_info_t ti{};
      ti.struct_size = sizeof ti;
      REQUIRE(depz_camera_info(turned, &ti) == DEPZ_OK);
      INFO(cam_named.product);
      CHECK(ti.has_firmware == cam_named.has_firmware);
      CHECK(ti.firmware == cam_named.firmware);
      CHECK(ti.eye_rotations_deg[0] == varius_v.eye_rotations_deg[0]);
      CHECK(ti.eye_rotations_deg[1] == cam_named.right);
      CHECK(ti.eyes_swapped == varius_v.eyes_swapped);
      CHECK((ti.has_calibration_number | ti.has_calibration_scheme) == 0);
      depz_camera_release(turned);
    }
  }
  unsetenv("DEPZ_TEST_SYSFS_ROOT");
  if (blocked != nullptr) setenv("DEPZ_TEST_NO_DEVICES", blocked_was.c_str(), 1);
  std::error_code ec;
  fs::remove_all(root, ec);
}
#endif

#if defined(__linux__)
// depz_config_t.linux_backend (Python: Settings.linux_backend): usbfs lists the cameras as the
// usbfs backend does (sysfs's USB devices, os_id the /dev/bus/usb node; nothing opened), v4l2
// (the default) by their video nodes; a value of no backend is refused at the context's making.
TEST_CASE("settings: linux_backend usbfs lists the cameras by their usbfs nodes") {
  namespace fs = std::filesystem;
  const fs::path root = fs::temp_directory_path() /
                        ("depz-abi-usbfs-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  REQUIRE(root.filename().string().rfind("depz-abi-usbfs-", 0) == 0);
  auto put = [](const fs::path &p, const std::string &text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p) << text;
  };
  const std::string label = "DEPZ Minima AN8OTLFRM4-5-2-81-fef2";
  const fs::path dev = root / "bus" / "usb" / "devices" / "3-2";
  put(dev / "idVendor", "1bcf\n");
  put(dev / "idProduct", "e00b\n");
  put(dev / "product", label + "\n");
  put(dev / "serial", "AN8OTLFRM4-5-2-81-fef2\n");
  put(dev / "busnum", "3\n");
  put(dev / "devnum", "7\n");
  put(dev / "3-2:1.0" / "bInterfaceClass", "0e\n");
  put(dev / "3-2:1.0" / "bInterfaceSubClass", "01\n");
  put(dev / "3-2:1.0" / "interface", label + "\n");
  setenv("DEPZ_TEST_SYSFS_ROOT", root.string().c_str(), 1);
  auto listed = [](depz_linux_backend backend) {
    depz_config_t cfg;
    depz_config_init(&cfg);
    CHECK(cfg.linux_backend == DEPZ_LINUX_BACKEND_V4L2);
    cfg.calibration_web = cfg.calibration_cache = cfg.correction_local_copy = DEPZ_SWITCH_OFF;
    cfg.linux_backend = backend;
    depz_context *ctx = nullptr;
    REQUIRE(depz_context_create(&cfg, &ctx) == DEPZ_OK);
    depz_attached_list *l = nullptr;
    REQUIRE(depz_list_cameras(ctx, &l) == DEPZ_OK);
    size_t n = 0;
    REQUIRE(depz_attached_list_count(l, &n) == DEPZ_OK);
    std::vector<std::pair<std::string, std::string>> out;
    for (size_t i = 0; i < n; i++) {
      depz_attached_camera_t a{};
      a.struct_size = sizeof a;
      REQUIRE(depz_attached_list_at(l, i, &a) == DEPZ_OK);
      out.emplace_back(a.serial, a.os_id);
    }
    depz_attached_list_release(l);
    depz_context_release(ctx);
    return out;
  };
  const auto usbfs = listed(DEPZ_LINUX_BACKEND_USBFS);
  REQUIRE(usbfs.size() == 1);
  CHECK(usbfs[0].first == "AN8OTLFRM4");
  CHECK(usbfs[0].second == "/dev/bus/usb/003/007");
  CHECK(listed(DEPZ_LINUX_BACKEND_V4L2).empty());  // the tree has no video node
  unsetenv("DEPZ_TEST_SYSFS_ROOT");
  std::error_code ec;
  fs::remove_all(root, ec);
  depz_config_t bad;
  depz_config_init(&bad);
  bad.linux_backend = 7;
  depz_context *ctx = nullptr;
  CHECK(depz_context_create(&bad, &ctx) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(ctx == nullptr);
}
#endif

TEST_CASE("cameras: the scan, the list, a refused camera's reason, a camera's modes and source") {
  Context c;
  depz_camera *missing = nullptr;  // (resolves no camera: none has this serial)
  CHECK(depz_find_camera(c.ctx, "NOSUCHSERIAL", &missing) == DEPZ_E_CAMERA_NOT_FOUND);
  CHECK(missing == nullptr);
  CHECK(depz_find_camera(c.ctx, nullptr, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  {  // depz_scan_options_t: web is 0 or 1; NULL options are the defaults
    depz_scan_options_t bad;
    depz_scan_options_init(&bad);
    bad.web = 2;
    depz_camera_list *l = nullptr;
    CHECK(depz_scan_cameras_with_options(c.ctx, &bad, &l) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(l == nullptr);
    CHECK(depz_find_camera_with_options(c.ctx, "NOSUCHSERIAL", &bad, &missing) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(depz_find_camera_with_options(c.ctx, "NOSUCHSERIAL", nullptr, &missing) == DEPZ_E_CAMERA_NOT_FOUND);
    CHECK(depz_scan_cameras_with_options(nullptr, nullptr, &l) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(missing == nullptr);
  }
  if (DEPZ_TEST_WITH_PRIVATE) {
    const char *serial = std::getenv("DEPZ_TEST_CAMERA_SERIAL");
    REQUIRE_FALSE(no_test_may_touch(serial));
    if (serial == nullptr || *serial == '\0') {
      MESSAGE("skipped: a build with the closed part reads the camera's flash as it resolves it; "
              "DEPZ_TEST_CAMERA_SERIAL names the one camera it may read");
      return;
    }
    depz_camera *cam = nullptr;
    REQUIRE(depz_find_camera(c.ctx, serial, &cam) == DEPZ_OK);
    check_usable_camera(cam, serial);
    depz_camera_release(cam);
    return;
  }
  depz_camera_list *list = nullptr;
  REQUIRE(depz_scan_cameras(c.ctx, &list) == DEPZ_OK);
  REQUIRE(list != nullptr);
  size_t n = 99;
  REQUIRE(depz_camera_list_count(list, &n) == DEPZ_OK);
  depz_camera_status_t st{};
  st.struct_size = sizeof st;
  CHECK(depz_camera_list_status(list, n, &st) == DEPZ_E_INVALID_ARGUMENT);
  depz_camera *none = nullptr;
  CHECK(depz_camera_list_camera(list, n, &none) == DEPZ_E_INVALID_ARGUMENT);
  for (size_t i = 0; i < n; i++) {
    REQUIRE(depz_camera_list_status(list, i, &st) == DEPZ_OK);
    CAPTURE(st.serial);
    depz_camera *cam = nullptr;
    const depz_status got = depz_camera_list_camera(list, i, &cam);
    if (st.state != DEPZ_CAMERA_USABLE) {
      // the reason, as the reference's CameraStatus.code
      CHECK(st.code != DEPZ_OK);
      CHECK(got == st.code);
      CHECK(cam == nullptr);
      CHECK(st.state == (st.code == DEPZ_E_LEGACY_CAMERA ? DEPZ_CAMERA_NEEDS_UPDATE : DEPZ_CAMERA_UNUSABLE));
      continue;
    }
    REQUIRE(got == DEPZ_OK);
    check_usable_camera(cam, st.serial);
    depz_camera_release(cam);
  }
  depz_camera_list_release(list);
}

// A live camera through the C API: only when DEPZ_TEST_CAMERA_SERIAL names an
// attached usable one. Reads only: the stream's format is set and frames read
// (and, with the closed part, the camera's flash record as it is found).
TEST_CASE("cameras: a live camera's frames (DEPZ_TEST_CAMERA_SERIAL)") {
  const char *serial = std::getenv("DEPZ_TEST_CAMERA_SERIAL");
  REQUIRE_FALSE(no_test_may_touch(serial));
  if (serial == nullptr || *serial == '\0') return;
  Context c;
  depz_camera *cam = nullptr;
  REQUIRE(depz_find_camera(c.ctx, serial, &cam) == DEPZ_OK);
  depz_source *src = nullptr;
  REQUIRE(depz_source_create_camera(cam, nullptr, 0, 0, &src) == DEPZ_OK);
  REQUIRE(depz_source_open(src) == DEPZ_OK);
  depz_source_info_t si{};
  si.struct_size = sizeof si;
  REQUIRE(depz_source_info(src, &si) == DEPZ_OK);
  CHECK(si.is_live == 1);
  CHECK(std::string(si.serial) == serial);
  int64_t last_pts = -1;
  for (int i = 0; i < 5; i++) {
    depz_frame *f = nullptr;
    REQUIRE(depz_source_grab(src, 3000, &f) == DEPZ_OK);
    depz_frame_info_t fi{};
    fi.struct_size = sizeof fi;
    REQUIRE(depz_frame_info(f, &fi) == DEPZ_OK);
    CHECK(fi.pts_us > last_pts);
    last_pts = fi.pts_us;
    depz_image_t raw{};
    raw.struct_size = sizeof raw;
    REQUIRE(depz_frame_image(f, DEPZ_IMAGE_RAW, &raw) == DEPZ_OK);
    CHECK(raw.width == si.width);
    CHECK(raw.height == si.height);
    const void *data = nullptr;
    size_t size = 0;
    CHECK(depz_frame_payload(f, &data, &size) == DEPZ_OK);
    CHECK(size > 0);
    depz_frame_release(f);
  }
  CHECK(depz_source_close(src) == DEPZ_OK);
  // CameraSource.grab after a close: None at once (the gap of a reopen), not invalid_state
  depz_frame *none = nullptr;
  const auto t0 = std::chrono::steady_clock::now();
  CHECK(depz_source_grab(src, 3000, &none) == DEPZ_E_TIMEOUT);
  CHECK(none == nullptr);
  CHECK(std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(1000));
  REQUIRE(depz_source_open(src) == DEPZ_OK);  // and it opens again
  REQUIRE(depz_source_grab(src, 3000, &none) == DEPZ_OK);
  depz_frame_release(none);
  CHECK(depz_source_close(src) == DEPZ_OK);
  depz_source_release(src);
  depz_camera_release(cam);
}

// A live camera given a mono base calibration (depz_source_set_base_calibration; the
// reference's CameraSource.is_mono): the source is mono, the picture the mode's size.
// Only when DEPZ_TEST_CAMERA_SERIAL names an attached usable stereo one; reads only.
TEST_CASE("cameras: a mono base calibration makes a stereo camera's source mono (DEPZ_TEST_CAMERA_SERIAL)") {
  const char *serial = std::getenv("DEPZ_TEST_CAMERA_SERIAL");
  REQUIRE_FALSE(no_test_may_touch(serial));
  if (serial == nullptr || *serial == '\0' || !DEPZ_TEST_WITH_PRIVATE) return;
  Context c;
  depz_camera *cam = nullptr;
  REQUIRE(depz_find_camera(c.ctx, serial, &cam) == DEPZ_OK);
  depz_camera_info_t ci{};
  ci.struct_size = sizeof ci;
  REQUIRE(depz_camera_info(cam, &ci) == DEPZ_OK);
  if (ci.is_stereo == 0) {
    depz_camera_release(cam);
    return;
  }
  depz_source_info_t own{}, given{};
  own.struct_size = given.struct_size = sizeof own;
  depz_source *src = nullptr;
  REQUIRE(depz_source_create_camera(cam, nullptr, 0, 0, &src) == DEPZ_OK);
  REQUIRE(depz_source_open(src) == DEPZ_OK);
  REQUIRE(depz_source_info(src, &own) == DEPZ_OK);
  CHECK(own.is_stereo == 1);
  CHECK(depz_source_set_base_calibration(src, nullptr, 0) == DEPZ_E_INVALID_STATE);  // open
  CHECK(depz_source_close(src) == DEPZ_OK);
  depz_calibration *mono = nullptr;
  REQUIRE(depz_calibration_from_json(kMonoCalibration, &mono) == DEPZ_OK);
  REQUIRE(depz_source_set_base_calibration(src, mono, 0) == DEPZ_OK);
  depz_calibration_release(mono);  // borrowed
  REQUIRE(depz_source_open(src) == DEPZ_OK);
  REQUIRE(depz_source_info(src, &given) == DEPZ_OK);
  CHECK(given.is_stereo == 0);
  CHECK(given.width == own.width);  // the mode's size
  CHECK(given.height == own.height);
  depz_frame *f = nullptr;
  REQUIRE(depz_source_grab(src, 3000, &f) == DEPZ_OK);
  depz_image_t left{};
  left.struct_size = sizeof left;
  REQUIRE(depz_frame_image(f, DEPZ_IMAGE_LEFT, &left) == DEPZ_OK);
  CHECK(left.width == own.width);  // the picture as it comes is the one eye
  depz_frame_release(f);
  CHECK(depz_source_close(src) == DEPZ_OK);
  // a pipeline that runs on it: refused too (recalibration off: nothing is stored)
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.streams = DEPZ_STREAM_RAW;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, nullptr, 0, &cfg, &p) == DEPZ_OK);
  depz_recal_config_t rc;
  depz_recal_config_init(&rc);
  rc.mode = DEPZ_RECAL_OFF;
  REQUIRE(depz_recal_configure(p, &rc) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  CHECK(depz_source_set_base_calibration(src, nullptr, 0) == DEPZ_E_INVALID_STATE);
  CHECK(depz_pipeline_stop(p) == DEPZ_OK);
  depz_pipeline_release(p);
  depz_source_release(src);
  depz_camera_release(cam);
}

// The values the reference stores (contracts/sdk filters vectors): lo + round((v - lo) / step)
// * step rounded as Python does, in any locale of the process. A standalone filter has no text
// controls; a text of DEPZ_SCOPE_FILTER is read with "." by the shared coercion (unit_controls).
TEST_CASE("filters: a control stores the reference's value, in any locale") {
  Context c;
  depz_filter *zclip = nullptr, *bbox = nullptr;
  REQUIRE(depz_filter_create(c.ctx, "zclip", &zclip) == DEPZ_OK);
  REQUIRE(depz_filter_create(c.ctx, "bbox", &bbox) == DEPZ_OK);
  auto stored = [](depz_filter *f, const char *name, double value) {
    CHECK(depz_filter_control_set_number(f, name, value) == DEPZ_OK);
    depz_control_t row{};
    row.struct_size = sizeof row;
    CHECK(depz_filter_control_get(f, name, &row) == DEPZ_OK);
    return row.value;
  };
  auto check_all = [&] {
    CHECK(stored(zclip, "min", 0.3) == 0.3);  // not 0.30000000000000004 (a fused multiply-add)
    CHECK(stored(bbox, "x_min", 6) == 6.0);
    CHECK(stored(bbox, "y_max", -6) == -6.0);
    CHECK(stored(bbox, "z_min", 12) == 12.000000000000002);  // Python: 0.05 + 239 * 0.05
  };
  check_all();
  const std::string before = std::setlocale(LC_NUMERIC, nullptr);
  const char *got = nullptr;
  for (const char *l : {"de_DE.UTF-8", "de_DE.utf8", "fr_FR.UTF-8", "fr_FR.utf8", "ru_RU.UTF-8", "ru_RU.utf8"})
    if ((got = std::setlocale(LC_NUMERIC, l)) != nullptr) break;
  if (got != nullptr) {
    std::fprintf(stderr, "filters: also checked under LC_NUMERIC=%s\n", got);
    check_all();
    std::setlocale(LC_NUMERIC, before.c_str());
  } else {
    std::fprintf(stderr, "filters: no locale with a \",\" decimal point here: the C locale only\n");
  }
  depz_filter_release(zclip);
  depz_filter_release(bbox);
}

TEST_CASE("filters: the C API checks its arguments and keeps to the caller's rows") {
  Context c;
  depz_filter *f = nullptr;
  CHECK(depz_filter_create(nullptr, "zclip", &f) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_filter_create(c.ctx, nullptr, &f) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_filter_create(c.ctx, "zclip", nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_filter_create(c.ctx, "median", &f) == DEPZ_E_NOT_FOUND);
  CHECK(f == nullptr);
  REQUIRE(depz_filter_create(c.ctx, "zclip", &f) == DEPZ_OK);

  // the buffer rule: too small gives the size needed
  size_t needed = 0;
  CHECK(depz_filter_info(f, nullptr, 0, &needed) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(needed > 1);
  std::string info(needed, '\0');
  CHECK(depz_filter_info(f, info.data(), info.size(), &needed) == DEPZ_OK);
  CHECK(info.find("\"operates_on\":\"depth\"") != std::string::npos);

  // A standalone filter's own controls: the rows of DEPZ_SCOPE_FILTER, the same coercion.
  int32_t n = -1;
  CHECK(depz_filter_controls_count(f, &n) == DEPZ_OK);
  CHECK(n == 3);  // enabled, min, max
  depz_control_t row{};
  row.struct_size = sizeof row;
  CHECK(depz_filter_controls_at(f, 0, &row) == DEPZ_OK);
  CHECK(std::string(row.name) == "enabled");
  CHECK(row.value == 0.0);
  CHECK(depz_filter_controls_at(f, n, &row) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_filter_controls_at(f, -1, &row) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_filter_controls_count(nullptr, &n) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_filter_controls_count(f, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_filter_controls_at(f, 0, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_filter_control_get(f, nullptr, &row) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_filter_control_get(f, "max", nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_filter_control_set_number(nullptr, "max", 1) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_filter_control_set_number(f, nullptr, 1) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_filter_control_set_number(f, "nope", 1) == DEPZ_E_NOT_FOUND);
  CHECK(last_details().find("\"control\": \"nope\"") != std::string::npos);
  CHECK(depz_filter_control_get(f, "nope", &row) == DEPZ_E_NOT_FOUND);
  CHECK(depz_filter_control_set_number(f, "max", 2.0) == DEPZ_OK);
  CHECK(depz_filter_control_get(f, "max", &row) == DEPZ_OK);
  CHECK(row.value == 2.0);
  CHECK(depz_filter_control_set_number(f, "max", 1000.0) == DEPZ_OK);  // clamped to the range
  CHECK(depz_filter_control_get(f, "max", &row) == DEPZ_OK);
  CHECK(row.value == row.max);
  CHECK(depz_filter_control_set_number(f, "max", 2.0) == DEPZ_OK);
  CHECK(depz_filter_control_set_number(f, "min", 3.0) == DEPZ_OK);  // zclip keeps max above min
  CHECK(depz_filter_control_get(f, "max", &row) == DEPZ_OK);
  CHECK(row.value > 3.0);
  CHECK(depz_filter_control_set_number(f, "min", 0.3) == DEPZ_OK);
  CHECK(depz_filter_control_set_number(f, "max", 2.0) == DEPZ_OK);

  // disabled: the map stays as it is
  float map[2][4] = {{0.2f, 1.0f, 3.0f, -7.0f}, {9.0f, 9.0f, 9.0f, 9.0f}};
  CHECK(depz_filter_apply(f, &map[0][0], 3, 2, 4 * sizeof(float)) == DEPZ_OK);
  CHECK(map[0][0] == 0.2f);
  CHECK(depz_filter_control_set_number(f, "enabled", 7) == DEPZ_OK);  // a bool: nonzero is true
  CHECK(depz_filter_control_get(f, "enabled", &row) == DEPZ_OK);
  CHECK(row.value == 1.0);
  CHECK(depz_filter_apply(f, nullptr, 3, 2, 16) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_filter_apply(f, &map[0][0], 3, 2, 8) == DEPZ_E_INVALID_ARGUMENT);  // a stride shorter than a row
  CHECK(depz_filter_apply(f, &map[0][0], 0, 2, 16) == DEPZ_E_INVALID_ARGUMENT);
  // 3 of 4 columns per row: [0.3, 2.0] kept, the rest 0, the fourth column untouched
  CHECK(depz_filter_apply(f, &map[0][0], 3, 2, 4 * sizeof(float)) == DEPZ_OK);
  CHECK(map[0][0] == 0.0f);
  CHECK(map[0][1] == 1.0f);
  CHECK(map[0][2] == 0.0f);
  CHECK(map[0][3] == -7.0f);
  CHECK(map[1][0] == 0.0f);
  CHECK(map[1][3] == 9.0f);

  // the context: NULL is FilterContext()
  depz_filter *rel = nullptr;
  REQUIRE(depz_filter_create(c.ctx, "reliability", &rel) == DEPZ_OK);
  CHECK(depz_filter_set_context(rel, nullptr) == DEPZ_OK);
  depz_filter_domain d = -1;
  CHECK(depz_filter_domain_of(rel, &d) == DEPZ_OK);
  CHECK(d == DEPZ_FILTER_DISPARITY);
  CHECK(depz_filter_reset(nullptr) == DEPZ_E_INVALID_ARGUMENT);
  depz_filter_release(rel);
  depz_filter_release(f);
  depz_filter_release(nullptr);
}

// pipeline.md rule 8 through the C path (the end states: the parity family stage-failure).
struct FailsOn {
  int32_t fail_on = -1;
  depz_status code = DEPZ_OK;
  std::atomic<int32_t> seen{0};
  depz_stage *make() {
    depz_stage_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.name = "fails_on";
    // depth: a stream the default config wants, so the stage runs (stages pull: one none of
    // whose streams is on is never called, the reference's _stage_on)
    vt.streams = DEPZ_STREAM_DEPTH;
    vt.user = this;
    vt.process = [](void *u, depz_frame *) {
      auto *s = static_cast<FailsOn *>(u);
      const int32_t i = s->seen++;
      if (i == s->fail_on || s->fail_on == -2) {
        depz_error_set(s->code, "boom", "{\"frame\": 1}");
        return s->code;
      }
      return static_cast<depz_status>(DEPZ_OK);
    };
    depz_stage *st = nullptr;
    REQUIRE(depz_stage_create(&vt, &st) == DEPZ_OK);
    return st;
  }
};

TEST_CASE("rule 8: a failing stage drops its frame; a good frame clears last_error; aborted is quiet") {
  Context c;
  CountingSource cs;
  cs.n = 3;
  depz_source *src = cs.make(c.ctx);
  FailsOn st;
  st.fail_on = 1;
  st.code = DEPZ_E_INVALID_ARGUMENT;
  depz_stage *s = st.make();
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, &s, 1, nullptr, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  std::vector<int64_t> numbers;
  depz_frame *f = nullptr;
  while (numbers.size() < 2 && depz_pipeline_get(p, 2000, &f) == DEPZ_OK) {
    depz_frame_info_t fi{};
    fi.struct_size = sizeof fi;
    depz_frame_info(f, &fi);
    numbers.push_back(fi.frame_number);
    depz_frame_release(f);
  }
  CHECK(numbers == std::vector<int64_t>{0, 2});  // frame 1 dropped, the pipeline went on
  CHECK(st.seen == 3);
  depz_error_t e{};
  e.struct_size = sizeof e;
  REQUIRE(depz_pipeline_last_error(p, &e) == DEPZ_OK);
  CHECK(e.code == DEPZ_OK);  // frame 2 went through its stages after the failure: cleared
  depz_pipeline_release(p);
  depz_stage_release(s);

  // a failure on every frame: last_error the stage's code and "DepzError: boom", no frame
  FailsOn every;
  every.fail_on = -2;
  every.code = DEPZ_E_UNAVAILABLE;
  s = every.make();
  REQUIRE(depz_pipeline_create(src, &s, 1, nullptr, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  CHECK(depz_pipeline_get(p, 300, &f) == DEPZ_E_TIMEOUT);
  CHECK(every.seen == 3);
  REQUIRE(depz_pipeline_last_error(p, &e) == DEPZ_OK);
  CHECK(e.code == DEPZ_E_UNAVAILABLE);
  CHECK(std::string(e.message) == "DepzError: boom");
  depz_pipeline_release(p);
  depz_stage_release(s);

  // aborted (the stop path): the frame is dropped quietly, last_error stays empty
  FailsOn aborted;
  aborted.fail_on = -2;
  aborted.code = DEPZ_E_ABORTED;
  s = aborted.make();
  REQUIRE(depz_pipeline_create(src, &s, 1, nullptr, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  CHECK(depz_pipeline_get(p, 300, &f) == DEPZ_E_TIMEOUT);
  CHECK(aborted.seen == 3);
  REQUIRE(depz_pipeline_last_error(p, &e) == DEPZ_OK);
  CHECK(e.code == DEPZ_OK);
  depz_pipeline_release(p);
  depz_stage_release(s);
  depz_source_release(src);
}

namespace {

// A stage with a canvas request and a warmup (the vtable's appended entries).
struct CanvasStage {
  depz_canvas_request_t req{};  // eyes 0 by default: set by the test
  int32_t wants = 1;
  depz_status request_fails = DEPZ_OK, warmup_fails = DEPZ_OK;
  std::atomic<int> warmups{0}, prepared{0}, processed{0}, canvas_seen{0};
  std::atomic<int> prepared_before_warmup_end{0};
  depz_stage_geometry_t geometry{};
  std::atomic<int32_t> canvas_w{0}, canvas_h{0};  // a running pipeline writes them while the test reads
  std::atomic<depz_status> put_canvas{DEPZ_OK};

  depz_stage *make(const char *name) {
    depz_stage_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.name = name;
    vt.streams = DEPZ_STREAM_DEPTH;
    vt.user = this;
    vt.requested_canvas = [](void *u, depz_canvas_request_t *r, int32_t *wanted) {
      auto *s = static_cast<CanvasStage *>(u);
      if (s->request_fails != DEPZ_OK) {
        depz_error_set(s->request_fails, "no canvas for this stage", "{}");
        return s->request_fails;
      }
      const uint32_t size = r->struct_size;
      *r = s->req;
      r->struct_size = size;
      *wanted = s->wants;
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.warmup = [](void *u) {
      auto *s = static_cast<CanvasStage *>(u);
      s->warmups++;
      if (s->warmup_fails != DEPZ_OK) {
        depz_error_set(s->warmup_fails, "the engine did not compile", "{}");
        return s->warmup_fails;
      }
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.prepare = [](void *u, const depz_stage_geometry_t *g) {
      auto *s = static_cast<CanvasStage *>(u);
      s->prepared++;
      s->geometry = *g;
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.process = [](void *u, depz_frame *f) {
      auto *s = static_cast<CanvasStage *>(u);
      s->processed++;
      depz_image_t c{};
      c.struct_size = sizeof c;
      if (depz_frame_image(f, DEPZ_IMAGE_CANVAS_LEFT, &c) == DEPZ_OK) {
        s->canvas_seen++;
        s->canvas_w = c.width;
        s->canvas_h = c.height;
        s->put_canvas = depz_frame_put_image(f, DEPZ_IMAGE_CANVAS_LEFT, &c);
      }
      return static_cast<depz_status>(DEPZ_OK);
    };
    depz_stage *s = nullptr;
    REQUIRE(depz_stage_create(&vt, &s) == DEPZ_OK);
    return s;
  }
};

std::string last_message() {
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  return e.message;
}

struct ProgressLog {
  std::vector<std::string> calls;
  int cancel_at = -1;  // the index of the call that cancels
  static int32_t fn(void *u, const depz_progress_event_t *e) {
    static const char *const steps[] = {"camera", "download", "prepare", "picture", "engines"};
    static const char *const states[] = {" begin", " going", " end", " stopped"};
    auto *l = static_cast<ProgressLog *>(u);
    if (e->state == DEPZ_PROGRESS_GOING) return 0;  // told by the clock: not the same number each run
    l->calls.push_back(std::string(steps[e->step]) + states[e->state] +
                       (e->state == DEPZ_PROGRESS_BEGIN && e->detail == DEPZ_PROGRESS_DETAIL_WARMUP ? " warmup" : ""));
    return static_cast<int>(l->calls.size()) - 1 == l->cancel_at ? 1 : 0;
  }
};

}  // namespace

TEST_CASE("canvas: a stage reads the canvas inside process only; it is never put into a frame") {
  Context c;
  CountingSource cs;
  CanvasStage a;
  a.wants = 0;  // no wish: the eyes as captured (a program's source has no calibration)
  depz_source *src = cs.make(c.ctx);
  depz_stage *sa = a.make("a");
  depz_pipeline *p = nullptr;
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.output_drop_policy = DEPZ_DROP_BLOCK;
  REQUIRE(depz_pipeline_create(src, &sa, 1, &cfg, &p) == DEPZ_OK);
  ProgressLog log;
  REQUIRE(depz_pipeline_start(p, ProgressLog::fn, &log) == DEPZ_OK);
  CHECK(log.calls == std::vector<std::string>{"camera begin", "camera end", "prepare begin warmup", "prepare end"});
  CHECK(a.warmups == 1);
  CHECK(a.prepared == 1);
  CHECK(a.geometry.is_rectified == 0);
  CHECK(a.geometry.has_layout == 0);
  CHECK(a.geometry.eye == DEPZ_EYE_LEFT);
  depz_frame *f = nullptr;
  REQUIRE(depz_pipeline_get(p, 1000, &f) == DEPZ_OK);
  depz_image_t none{};
  none.struct_size = sizeof none;
  CHECK(depz_frame_image(f, DEPZ_IMAGE_CANVAS_LEFT, &none) == DEPZ_E_UNAVAILABLE);  // handed out: no canvas
  CHECK(depz_frame_image(f, DEPZ_IMAGE_CANVAS_RIGHT, &none) == DEPZ_E_UNAVAILABLE);
  depz_frame_release(f);
  CHECK(depz_pipeline_stop(p) == DEPZ_OK);
  // what the stage saw: read when its thread has ended
  CHECK(a.canvas_seen >= 1);
  CHECK(a.canvas_w == 8);  // one eye of the 16 x 4 side-by-side picture
  CHECK(a.canvas_h == 4);
  CHECK(a.put_canvas == DEPZ_E_INVALID_ARGUMENT);
  CHECK(a.warmups == 1);  // once, in start
  depz_pipeline_release(p);
  depz_stage_release(sa);
  depz_source_release(src);
}

TEST_CASE("canvas requests: they must agree; eyes 0 and a failing request fail start, the source closed") {
  Context c;
  std::string message;
  auto run = [&](CanvasStage &a, CanvasStage &b) {
    CountingSource cs;
    depz_source *src = cs.make(c.ctx);
    depz_stage *st[] = {a.make("a"), b.make("b")};
    depz_pipeline *p = nullptr;
    REQUIRE(depz_pipeline_create(src, st, 2, nullptr, &p) == DEPZ_OK);
    const depz_status s = depz_pipeline_start(p, nullptr, nullptr);
    message = last_message();
    if (s != DEPZ_OK) CHECK(cs.opened == cs.closed);  // a failed start holds no source
    depz_pipeline_release(p);
    depz_stage_release(st[0]);
    depz_stage_release(st[1]);
    depz_source_release(src);
    return s;
  };
  auto request = [](int32_t w, int32_t h, uint32_t eyes) {
    depz_canvas_request_t r{};
    r.width = w;
    r.height = h;
    r.eyes = eyes;
    return r;
  };
  {
    CanvasStage a, b;
    a.req = request(64, 32, DEPZ_CANVAS_EYE_LEFT);
    b.req = request(64, 32, DEPZ_CANVAS_EYE_RIGHT);
    CHECK(run(a, b) == DEPZ_OK);  // the same size: the eyes are the union
    CHECK(a.prepared == 1);
    CHECK(b.prepared == 1);
  }
  {
    CanvasStage a, b;
    a.req = request(64, 32, DEPZ_CANVAS_EYE_LEFT);
    b.req = request(32, 32, DEPZ_CANVAS_EYE_LEFT);
    CHECK(run(a, b) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(message.find("ask for different canvases") != std::string::npos);
    CHECK(a.prepared == 0);
  }
  {
    CanvasStage a, b;
    a.req = request(64, 32, 0);
    b.wants = 0;
    CHECK(run(a, b) == DEPZ_E_INVALID_ARGUMENT);
  }
  {
    CanvasStage a, b;
    a.req = request(64, 32, DEPZ_CANVAS_EYE_LEFT);
    a.req.right_shift_px = 4;  // a shift needs both eyes
    b.wants = 0;
    CHECK(run(a, b) == DEPZ_E_INVALID_ARGUMENT);
  }
  {
    CanvasStage a, b;
    a.request_fails = DEPZ_E_UNAVAILABLE;
    b.wants = 0;
    CHECK(run(a, b) == DEPZ_E_UNAVAILABLE);
    CHECK(message == "no canvas for this stage");
  }
}

TEST_CASE("warmup: once in start; its failure fails start; a cancelled start warms nothing up") {
  Context c;
  {
    CountingSource cs;
    CanvasStage a;
    a.wants = 0;
    a.warmup_fails = DEPZ_E_UNAVAILABLE;
    depz_source *src = cs.make(c.ctx);
    depz_stage *sa = a.make("a");
    depz_pipeline *p = nullptr;
    REQUIRE(depz_pipeline_create(src, &sa, 1, nullptr, &p) == DEPZ_OK);
    ProgressLog log;
    CHECK(depz_pipeline_start(p, ProgressLog::fn, &log) == DEPZ_E_UNAVAILABLE);
    CHECK(last_message() == "the engine did not compile");
    CHECK(a.warmups == 1);
    CHECK(cs.opened == 1);
    CHECK(cs.closed == 1);
    CHECK(log.calls == std::vector<std::string>{"camera begin", "camera end", "prepare begin warmup", "prepare stopped"});
    CHECK(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_E_INVALID_STATE);  // spent
    depz_pipeline_release(p);
    depz_stage_release(sa);
    depz_source_release(src);
  }
  {
    CountingSource cs;
    CanvasStage a;
    a.wants = 0;
    depz_source *src = cs.make(c.ctx);
    depz_stage *sa = a.make("a");
    depz_pipeline *p = nullptr;
    REQUIRE(depz_pipeline_create(src, &sa, 1, nullptr, &p) == DEPZ_OK);
    ProgressLog log;
    log.cancel_at = 0;
    CHECK(depz_pipeline_start(p, ProgressLog::fn, &log) == DEPZ_E_ABORTED);
    CHECK(a.warmups == 0);
    CHECK(a.prepared == 0);
    CHECK(cs.opened == 0);
    depz_pipeline_release(p);
    depz_stage_release(sa);
    depz_source_release(src);
  }
}

TEST_CASE("the first picture: told to the context's function once; a cancel ends the get, not the pipeline") {
  const auto run = [](ProgressLog &log, int gets) {
    Context c;
    CountingSource cs;
    REQUIRE(depz_context_set_progress(c.ctx, ProgressLog::fn, &log) == DEPZ_OK);
    depz_source *src = cs.make(c.ctx);
    depz_pipeline *p = nullptr;
    depz_pipeline_config_t cfg;
    depz_pipeline_config_init(&cfg);
    cfg.output_drop_policy = DEPZ_DROP_BLOCK;
    REQUIRE(depz_pipeline_create(src, nullptr, 0, &cfg, &p) == DEPZ_OK);
    REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);  // told to the context's too
    std::vector<depz_status> got;
    for (int i = 0; i < gets; i++) {
      depz_frame *f = nullptr;
      got.push_back(depz_pipeline_get(p, 5000, &f));
      if (f != nullptr) depz_frame_release(f);
    }
    CHECK(depz_pipeline_stop(p) == DEPZ_OK);
    depz_pipeline_release(p);
    depz_source_release(src);
    return got;
  };
  ProgressLog log;
  CHECK(run(log, 3) == std::vector<depz_status>(3, DEPZ_OK));
  CHECK(log.calls == std::vector<std::string>{"camera begin", "camera end", "picture begin", "picture end"});
  ProgressLog stop;
  stop.cancel_at = 2;
  CHECK(run(stop, 2) == std::vector<depz_status>{DEPZ_E_ABORTED, DEPZ_OK});
  CHECK(stop.calls == std::vector<std::string>{"camera begin", "camera end", "picture begin"});
}

TEST_CASE("the first picture: of two gets at once one tells, and the step ends once whoever takes the frame") {
  for (int round = 0; round < 40; round++) {
    CAPTURE(round);
    Context c;
    CountingSource cs;
    ProgressLog log;
    REQUIRE(depz_context_set_progress(c.ctx, ProgressLog::fn, &log) == DEPZ_OK);
    depz_source *src = cs.make(c.ctx);
    depz_pipeline *p = nullptr;
    REQUIRE(depz_pipeline_create(src, nullptr, 0, nullptr, &p) == DEPZ_OK);
    REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
    const auto get = [&](int32_t timeout_ms) {
      depz_frame *f = nullptr;
      const depz_status s = depz_pipeline_get(p, timeout_ms, &f);
      if (f != nullptr) depz_frame_release(f);
      return s;
    };
    std::thread other([&] { get(round % 3); });
    get(round % 2);
    other.join();
    CHECK(get(5000) == DEPZ_OK);
    std::string told;
    for (const std::string &call : log.calls) told += call + ", ";
    CAPTURE(told);
    CHECK(log.calls == std::vector<std::string>{"camera begin", "camera end", "picture begin", "picture end"});
    CHECK(depz_pipeline_stop(p) == DEPZ_OK);
    depz_pipeline_release(p);
    depz_source_release(src);
  }
}

TEST_CASE("the first picture: the get that told is gone when another takes the frame; the step still ends") {
  Context c;
  CountingSource cs;
  cs.n = 0;
  ProgressLog log;
  REQUIRE(depz_context_set_progress(c.ctx, ProgressLog::fn, &log) == DEPZ_OK);
  depz_source *src = cs.make(c.ctx);
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, nullptr, 0, nullptr, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  depz_status first = DEPZ_OK, second = DEPZ_E_INTERNAL;
  depz_frame *f = nullptr;
  std::thread tells([&] {
    depz_frame *none = nullptr;
    first = depz_pipeline_get(p, 400, &none);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(150));
  std::thread takes([&] { second = depz_pipeline_get(p, 10000, &f); });
  tells.join();
  cs.n = 1;
  takes.join();
  CHECK(first == DEPZ_E_TIMEOUT);
  CHECK(second == DEPZ_OK);
  CHECK(log.calls == std::vector<std::string>{"camera begin", "camera end", "picture begin", "picture end"});
  if (f != nullptr) depz_frame_release(f);
  CHECK(depz_pipeline_stop(p) == DEPZ_OK);
  depz_pipeline_release(p);
  depz_source_release(src);
}

#if !defined(_WIN32)
// What the library writes to standard error while `work` runs.
static std::string stderr_of(const std::function<void()> &work) {
  std::FILE *file = std::tmpfile();
  REQUIRE(file != nullptr);
  std::fflush(stderr);
  const int kept = ::dup(2);
  ::dup2(::fileno(file), 2);
  work();
  std::fflush(stderr);
  ::dup2(kept, 2);
  ::close(kept);
  std::string text(static_cast<size_t>(std::max(0L, (std::fseek(file, 0, SEEK_END), std::ftell(file)))), 0);
  std::rewind(file);
  text.resize(std::fread(text.data(), 1, text.size(), file));
  std::fclose(file);
  return text;
}

TEST_CASE("the first picture: no line of depz_progress_print for a start that was given a function") {
  // 0: no function; 1: one that shows them itself; 2: one that hands them on, to be able to cancel
  for (const int own : {0, 1, 2}) {
    CAPTURE(own);
    depz_config_t config;
    depz_config_init(&config);
    config.progress = DEPZ_PROGRESS_MODE_JSON;  // terminal or not
    depz_context *ctx = nullptr;
    REQUIRE(depz_context_create(&config, &ctx) == DEPZ_OK);
    REQUIRE(depz_context_set_progress(ctx, &depz_progress_print, ctx) == DEPZ_OK);
    CountingSource cs;
    depz_source *src = cs.make(ctx);
    depz_pipeline *p = nullptr;
    REQUIRE(depz_pipeline_create(src, nullptr, 0, nullptr, &p) == DEPZ_OK);
    ProgressLog log;
    depz_status got = DEPZ_E_TIMEOUT;
    const std::string text = stderr_of([&] {
      const auto hands_on = [](void *user, const depz_progress_event_t *e) { return depz_progress_print(user, e); };
      const depz_status started = own == 0   ? depz_pipeline_start(p, nullptr, nullptr)
                                  : own == 1 ? depz_pipeline_start(p, ProgressLog::fn, &log)
                                             : depz_pipeline_start(p, hands_on, ctx);
      if (started != DEPZ_OK) return;
      depz_frame *f = nullptr;
      got = depz_pipeline_get(p, 5000, &f);
      if (f != nullptr) depz_frame_release(f);
    });
    CHECK(got == DEPZ_OK);
    CHECK((text.find("\"picture\"") != std::string::npos) == (own != 1));
    CHECK((text.find("\"camera\"") != std::string::npos) == (own != 1));
    CHECK(depz_pipeline_stop(p) == DEPZ_OK);
    depz_pipeline_release(p);
    depz_source_release(src);
    depz_context_release(ctx);
  }
}
#endif

// A source's close and open are not starved by a grab loop (the lock is not fair: a thread
// that grabs again at once could keep a close waiting as long as the scheduler liked; seen:
// 2 minutes behind a pipeline's worker). Each grab of this source sleeps ~100 ms holding the
// source's lock, one thread grabs in a loop, and a close then an open from another thread
// each return within a second; 20 times.
TEST_CASE("a source's close and open are not starved by a grab loop") {
  Context c;
  depz_source_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.open = [](void *, depz_source_info_t *info) {
    info->width = 16;
    info->height = 4;
    info->is_stereo = 1;
    return static_cast<depz_status>(DEPZ_OK);
  };
  static unsigned char pixels[4][16][3]{};
  vt.grab = [](void *, int32_t, depz_image_t *img, int64_t *pts) {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));  // a slow device's read
    img->data = pixels;
    img->width = 16;
    img->height = 4;
    img->stride_bytes = 16 * 3;
    img->format = DEPZ_PIX_BGR8;
    *pts = 0;
    return static_cast<depz_status>(DEPZ_OK);
  };
  depz_source *s = nullptr;
  REQUIRE(depz_source_create_custom(c.ctx, &vt, &s) == DEPZ_OK);
  REQUIRE(depz_source_open(s) == DEPZ_OK);
  std::atomic<bool> stop{false};
  std::atomic<int> grabbed{0};
  std::thread grabber([&] {
    while (!stop) {
      depz_frame *f = nullptr;
      if (depz_source_grab(s, 1000, &f) == DEPZ_OK) {  // (closed for a moment: invalid_state)
        grabbed++;
        depz_frame_release(f);
      }
    }
  });
  const auto seconds = [](auto t0) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  };
  double worst = 0;
  for (int k = 0; k < 20; k++) {
    const int before = grabbed.load();
    while (grabbed.load() < before + 2) std::this_thread::sleep_for(std::chrono::milliseconds(5));  // looping
    auto t0 = std::chrono::steady_clock::now();
    REQUIRE(depz_source_close(s) == DEPZ_OK);
    worst = std::max(worst, seconds(t0));
    t0 = std::chrono::steady_clock::now();
    REQUIRE(depz_source_open(s) == DEPZ_OK);
    worst = std::max(worst, seconds(t0));
  }
  stop = true;
  grabber.join();
  CAPTURE(worst);
  CHECK(worst < 1.0);  // one grab's ~100 ms at most, with room for a loaded machine
  depz_source_close(s);
  depz_source_release(s);
}
