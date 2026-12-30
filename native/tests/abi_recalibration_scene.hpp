// SPDX-License-Identifier: Apache-2.0
//
// The scene of the recalibration's C-ABI tests (abi_recalibration.cpp, and the test build's
// abi_recalibration_hooks.cpp): a program's own live camera whose right eye sits ROWS_OFF
// rows lower than its calibration says, its calibration its own, a pipeline on it, and the
// status, history and calibration read back through depz_* calls. The reference's
// tests/test_recalibration_controller.py (_scene, _sbs_jpeg, _PublicCamera, _pipeline).
#pragma once

#include <doctest/doctest.h>

#include <depz/depz.h>

#include <nlohmann/json.hpp>

// The source vtable's calibration callback through the library's adapter
// (depz::detail::own_calibration_of, inline: no internal symbol), until the field lands with
// the header after the split (as abi_recording.cpp's "a program's own source with its calibration").
#include "base/objects.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

using json = nlohmann::json;

#ifdef _WIN32
// The MSVC runtime has no setenv / unsetenv: _putenv_s (an empty value removes the variable).
inline int setenv(const char *name, const char *value, int) { return _putenv_s(name, value); }
inline int unsetenv(const char *name) { return _putenv_s(name, ""); }
#endif

namespace recal_scene {

constexpr int EYE_W = 640, EYE_H = 360;
constexpr int ROWS_OFF = 3;    // the right eye is this many rows lower than calibrated
constexpr int DISPARITY = 24;

inline std::string last_message() {
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  return e.message;
}

// A sanitizer build (make test-native-san: ASan + UBSan, or TSan) runs the recalibration
// several times slower, and slower again beside the other tests of a ctest -j run: one
// case's 7 measurements took 180-240 s alone under ASan. Its deadlines get this factor
// there; a release or CI-compiler build keeps them as they are, and no assertion changes.
#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define DEPZ_TEST_UNDER_SANITIZER 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer) || \
    __has_feature(undefined_behavior_sanitizer)
#define DEPZ_TEST_UNDER_SANITIZER 1
#endif
#endif
#ifndef DEPZ_TEST_UNDER_SANITIZER
#define DEPZ_TEST_UNDER_SANITIZER 0
#endif
constexpr int kSanitizerDeadlineFactor = DEPZ_TEST_UNDER_SANITIZER ? 3 : 1;

// Polls `done` until it holds (the deadline is only how long a failure takes; scaled by
// kSanitizerDeadlineFactor).
template <typename F>
inline bool reached(F done, int deadline_ms = 180000) {
  const auto end = std::chrono::steady_clock::now() +
                   std::chrono::milliseconds(static_cast<int64_t>(deadline_ms) * kSanitizerDeadlineFactor);
  while (!done()) {
    if (std::chrono::steady_clock::now() > end) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
  }
  return true;
}

// tests/helpers/_helpers.py make_calib_dict(640, 360): zero distortion, f 500, the principal
// point at the centre, identity rotations, the right eye 6 cm to the side.
inline json camera(int idx, const char *role, double tx) {
  json params = {{"f", {{"val", 500.0}}}, {"ar", {{"val", 1.0}}}, {"cx", {{"val", EYE_W / 2.0}}},
                 {"cy", {{"val", EYE_H / 2.0}}}};
  for (const char *k : {"k1", "k2", "p1", "p2", "k3", "k4", "k5", "k6"}) params[k] = {{"val", 0.0}};
  json cam = {{"camera_index", idx},
              {"transform",
               {{"rotation", {{"rx", 0.0}, {"ry", 0.0}, {"rz", 0.0}}},
                {"translation", {{"x", tx}, {"y", 0.0}, {"z", 0.0}}}}},
              {"model",
               {{"polymorphic_name", "LENSMODEL_OPENCV8"},
                {"ptr_wrapper",
                 {{"data",
                   {{"CameraModelCRT", {{"CameraModelBase", {{"imageSize", {{"width", EYE_W}, {"height", EYE_H}}}}}}},
                    {"parameters", params}}}}}}}};
  cam["role"] = role;
  return cam;
}

inline json calib_dict() { return {{"cameras", json::array({camera(0, "left", 0.0), camera(1, "right", -0.06)})}}; }

inline depz_calibration *calibration_of(const json &j) {
  depz_calibration *c = nullptr;
  REQUIRE(depz_calibration_from_json(j.dump().c_str(), &c) == DEPZ_OK);
  return c;
}

// A textured left eye with corners all over it (the reference's _scene: blurred noise and
// rectangles; here a fixed LCG, so every run sees the same picture).
inline std::vector<uint8_t> scene() {
  std::vector<double> img(static_cast<size_t>(EYE_W) * EYE_H);
  uint64_t s = 0x9E3779B97F4A7C15ull;
  auto next = [&s]() {
    s = s * 6364136223846793005ull + 1442695040888963407ull;
    return static_cast<uint32_t>(s >> 33);
  };
  for (double &v : img) v = next() % 255;
  auto blur = [&img](int r) {  // a box blur, rows then columns, three times (about a Gaussian)
    std::vector<double> tmp(img.size());
    for (int pass = 0; pass < 3; ++pass) {
      for (int y = 0; y < EYE_H; ++y)
        for (int x = 0; x < EYE_W; ++x) {
          double sum = 0;
          for (int d = -r; d <= r; ++d) sum += img[y * EYE_W + std::clamp(x + d, 0, EYE_W - 1)];
          tmp[y * EYE_W + x] = sum / (2 * r + 1);
        }
      for (int y = 0; y < EYE_H; ++y)
        for (int x = 0; x < EYE_W; ++x) {
          double sum = 0;
          for (int d = -r; d <= r; ++d) sum += tmp[std::clamp(y + d, 0, EYE_H - 1) * EYE_W + x];
          img[y * EYE_W + x] = sum / (2 * r + 1);
        }
    }
  };
  blur(1);
  for (int i = 0; i < 140; ++i) {
    const int x = next() % EYE_W, y = next() % EYE_H, side = 6 + next() % 16, c = next() % 255;
    for (int yy = y; yy < std::min(EYE_H, y + side); ++yy)
      for (int xx = x; xx < std::min(EYE_W, x + side); ++xx) img[yy * EYE_W + xx] = c;
  }
  std::vector<uint8_t> out(img.size());
  for (size_t i = 0; i < img.size(); ++i) out[i] = static_cast<uint8_t>(std::lround(std::clamp(img[i], 0.0, 255.0)));
  return out;
}

inline int reflect(int v, int n) {  // cv2.BORDER_REFLECT: fedcba|abcdefgh|hgfedcb
  while (v < 0 || v >= n) v = v < 0 ? -v - 1 : 2 * n - v - 1;
  return v;
}

// Both eyes side by side, BGR8: the right eye is the left one DISPARITY px to the left and
// rows_off rows lower (the reference's warpAffine [[1, 0, -DISPARITY], [0, 1, rows_off]]).
inline std::vector<uint8_t> side_by_side(int rows_off) {
  static const std::vector<uint8_t> left = scene();  // drawn once: half a second in a sanitizer build
  std::vector<uint8_t> out(static_cast<size_t>(EYE_W) * 2 * EYE_H * 3);
  for (int y = 0; y < EYE_H; ++y)
    for (int x = 0; x < EYE_W; ++x) {
      const uint8_t l = left[y * EYE_W + x];
      const uint8_t r = left[reflect(y - rows_off, EYE_H) * EYE_W + reflect(x + DISPARITY, EYE_W)];
      uint8_t *pl = &out[(static_cast<size_t>(y) * EYE_W * 2 + x) * 3];
      uint8_t *pr = &out[(static_cast<size_t>(y) * EYE_W * 2 + EYE_W + x) * 3];
      pl[0] = pl[1] = pl[2] = l;
      pr[0] = pr[1] = pr[2] = r;
    }
  return out;
}

// The live camera: the same picture 30 times a second, and its calibration (as the
// reference's _PublicCamera: a FrameSource of the program's own with its calibration).
// stalled: no frame comes (grab waits its time out and says DEPZ_E_TIMEOUT).
struct Camera {
  std::vector<uint8_t> pixels;
  int64_t frame = 0;
  std::atomic<bool> stalled{false};
  static depz_status calibration(void *, depz_calibration **out) {
    return depz_calibration_from_json(calib_dict().dump().c_str(), out);
  }
};

inline depz_source *camera_source(depz_context *ctx, int rows_off, Camera **cam_out = nullptr) {
  depz_source_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.user = new Camera{side_by_side(rows_off)};
  vt.open = [](void *, depz_source_info_t *info) {
    info->width = EYE_W * 2;
    info->height = EYE_H;
    info->fps = 30.0;
    info->is_live = 1;
    info->is_stereo = 1;
    std::snprintf(info->name, sizeof info->name, "%s", "Fake");
    return static_cast<depz_status>(DEPZ_OK);
  };
  vt.grab = [](void *user, int32_t timeout_ms, depz_image_t *img, int64_t *pts) {
    auto *cam = static_cast<Camera *>(user);
    if (cam->stalled) {
      std::this_thread::sleep_for(std::chrono::milliseconds(timeout_ms < 0 ? 100 : std::min(timeout_ms, 100)));
      return static_cast<depz_status>(DEPZ_E_TIMEOUT);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(33));
    img->data = cam->pixels.data();
    img->width = EYE_W * 2;
    img->height = EYE_H;
    img->stride_bytes = EYE_W * 2 * 3;
    img->format = DEPZ_PIX_BGR8;
    *pts = ++cam->frame * 33333;
    return static_cast<depz_status>(DEPZ_OK);
  };
  vt.release = [](void *user) { delete static_cast<Camera *>(user); };
  depz_source *s = nullptr;
  REQUIRE(depz_source_create_custom(ctx, &vt, &s) == DEPZ_OK);
  s->own_calibration = depz::detail::own_calibration_of(Camera::calibration, vt.user);
  if (cam_out != nullptr) *cam_out = static_cast<Camera *>(vt.user);
  return s;
}

struct Context {
  depz_context *ctx = nullptr;
  Context() {
    // no correction store, no site (a program's camera has none either; the tests never
    // contact a site)
    setenv("DEPZ_CORRECTION_STORE", "off", 1);
    setenv("DEPZ_CALIBRATION_WEB", "off", 1);
    setenv("DEPZ_CALIBRATION_CACHE", "off", 1);
    setenv("DEPZ_CORRECTION_LOCAL_COPY", "off", 1);
    REQUIRE(depz_context_create(nullptr, &ctx) == DEPZ_OK);
  }
  ~Context() { depz_context_release(ctx); }
};

// A pipeline on the fake camera, canvas 640 x 360, recalibration in `mode` with the settings
// the SDK starts one with; the calibration given before start. Not started.
inline depz_pipeline *pipeline(depz_context *ctx, depz_recal_mode mode, int rows_off = ROWS_OFF,
                        depz_stage *const *stages = nullptr, size_t n_stages = 0, Camera **cam = nullptr) {
  depz_source *s = camera_source(ctx, rows_off, cam);
  depz_recal_config_t rc;
  depz_recal_config_init(&rc);
  rc.mode = mode;
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.recalibration = &rc;
  cfg.canvas_width = EYE_W;
  cfg.canvas_height = EYE_H;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, stages, n_stages, &cfg, &p) == DEPZ_OK);
  depz_source_release(s);
  return p;
}

inline depz_recal_status_t status(depz_pipeline *p) {
  depz_recal_status_t st{};
  st.struct_size = sizeof st;
  REQUIRE(depz_recal_status(p, &st) == DEPZ_OK);
  return st;
}

inline void set_mode(depz_pipeline *p, depz_recal_mode mode) {
  depz_recal_config_t rc;
  depz_recal_config_init(&rc);
  rc.mode = mode;
  REQUIRE(depz_recal_configure(p, &rc) == DEPZ_OK);
}

inline std::vector<depz_recal_event_t> history(depz_pipeline *p) {
  depz_recal_history *h = nullptr;
  REQUIRE(depz_recal_history_get(p, 0.0, &h) == DEPZ_OK);
  size_t n = 0;
  REQUIRE(depz_recal_history_count(h, &n) == DEPZ_OK);
  std::vector<depz_recal_event_t> out(n);
  for (size_t i = 0; i < n; ++i) {
    out[i].struct_size = sizeof out[i];
    REQUIRE(depz_recal_history_at(h, i, &out[i]) == DEPZ_OK);
  }
  depz_recal_history_release(h);
  return out;
}

inline json active_calibration(depz_pipeline *p) {
  depz_calibration *c = nullptr;
  REQUIRE(depz_pipeline_calibration(p, &c) == DEPZ_OK);
  size_t needed = 0;
  REQUIRE(depz_calibration_to_json(c, nullptr, 0, &needed) == DEPZ_E_INVALID_ARGUMENT);
  std::string buf(needed, '\0');
  REQUIRE(depz_calibration_to_json(c, buf.data(), buf.size(), &needed) == DEPZ_OK);
  depz_calibration_release(c);
  return json::parse(buf.c_str());
}

inline json right_rotation(const json &cal) {
  for (const json &c : cal["cameras"])
    if (c.value("role", "") == "right") return c["transform"]["rotation"];
  return nullptr;
}

// A stage that asks for the whole frame or a region of it (the reference's region_stage),
// optionally holding the worker for hold_ms on each frame (a slow depth model).
struct StageState {
  bool region = false;
  int hold_ms = 0;
};

inline depz_stage *stage(StageState state) {
  depz_stage_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.name = "region";
  vt.streams = DEPZ_STREAM_RECTIFIED;
  vt.user = new StageState(state);
  vt.process = [](void *user, depz_frame *) {
    const int ms = static_cast<StageState *>(user)->hold_ms;
    if (ms > 0) std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    return static_cast<depz_status>(DEPZ_OK);
  };
  vt.requested_canvas = [](void *user, depz_canvas_request_t *req, int32_t *wanted) {
    req->width = EYE_W;
    req->height = EYE_H;
    req->eyes = DEPZ_CANVAS_EYE_LEFT | DEPZ_CANVAS_EYE_RIGHT;
    if (static_cast<StageState *>(user)->region) {
      req->has_region = 1;
      req->region_x = req->region_y = 0.25;
      req->region_w = req->region_h = 0.5;
      req->region_frame_width = EYE_W;
    }
    *wanted = 1;
    return static_cast<depz_status>(DEPZ_OK);
  };
  vt.release = [](void *user) { delete static_cast<StageState *>(user); };
  depz_stage *s = nullptr;
  REQUIRE(depz_stage_create(&vt, &s) == DEPZ_OK);
  return s;
}

}  // namespace recal_scene

using namespace recal_scene;
