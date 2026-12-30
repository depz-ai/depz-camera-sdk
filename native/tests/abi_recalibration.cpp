// SPDX-License-Identifier: Apache-2.0
//
// Online recalibration through the C ABI, as the reference's
// tests/test_recalibration_controller.py runs it: a live program's own camera
// (depz_source_create_custom) whose right eye sits ROWS_OFF rows lower than its
// calibration says, the calibration its own (the source's calibration callback, as the
// reference's FrameSource gives one), driven only by depz_* calls.
// No correction store: a program's source has no camera controls (storage "none").
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "abi_recalibration_scene.hpp"

#include <filesystem>
#if !defined(_WIN32)
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <random>

// abi_recalibration_wrappers.cpp: depz.hpp's Recalibration::samples and history of the pipeline (in a
// file of its own: depz.hpp and the library's internal headers do not go into one).
std::vector<depz_recal_sample_t> wrapped_samples(depz_pipeline *p);
std::vector<depz_recal_event_t> wrapped_history(depz_pipeline *p);

// The base everything below stands on (the reference's public twin
// test_continuous_mode_aligns_the_eyes_of_a_programs_camera).
TEST_CASE("continuous mode aligns the eyes of a program's camera") {
  Context c;
  depz_pipeline *p = pipeline(c.ctx, DEPZ_RECAL_CONTINUOUS);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  CHECK(status(p).available == 1);
  CHECK(reached([&] { return status(p).corrections_applied >= 1; }));
  CHECK(reached([&] { return status(p).state == DEPZ_RECAL_STATE_ALIGNED; }));
  const depz_recal_status_t st = status(p);
  CHECK(std::abs(std::abs(st.vertical_px) - ROWS_OFF) < 0.3);
  // the shape and the distance, told apart: rows that were off are the shape; nothing was said of the distance
  CHECK(st.shape_grade == DEPZ_GRADE_GOOD);
  CHECK(std::isfinite(st.row_misalignment_px));
  CHECK(std::isfinite(st.row_uncertainty_px));
  CHECK(std::string(st.storage) == "none");
  CHECK(st.distance == DEPZ_DISTANCE_UNVERIFIED);
  const auto h = history(p);
  REQUIRE(!h.empty());
  CHECK(h.front().kind == DEPZ_RECAL_EVENT_AUTO);
  CHECK(right_rotation(active_calibration(p)) != right_rotation(calib_dict()));
  depz_pipeline_stop(p);
  depz_pipeline_release(p);
}

// struct_size: a caller of before RecalibrationStatus.error gets nothing past its struct.
TEST_CASE("recal status: an old caller's struct is written only up to its size") {
  Context c;
  depz_pipeline *p = pipeline(c.ctx, DEPZ_RECAL_MANUAL, 0);
  depz_recal_status_t old;
  std::memset(&old, 0xAB, sizeof old);
  old.struct_size = static_cast<uint32_t>(offsetof(depz_recal_status_t, error));
  REQUIRE(depz_recal_status(p, &old) == DEPZ_OK);
  CHECK((old.available == 0 || old.available == 1));  // within the old size: written
  const auto *b = reinterpret_cast<const unsigned char *>(&old);
  CHECK(std::all_of(b + offsetof(depz_recal_status_t, error), b + sizeof old,
                    [](unsigned char x) { return x == 0xAB; }));
  depz_recal_status_t now{};
  now.struct_size = sizeof now;
  REQUIRE(depz_recal_status(p, &now) == DEPZ_OK);
  CHECK(std::string(now.error).empty());  // none yet: ""
  depz_pipeline_release(p);
}

// The shape and the distance of the status (RecalibrationStatus.shape_grade, row_misalignment_px,
// row_uncertainty_px, distance, distance_shift_px, distance_uncertainty_px, distance_error_per_m): written
// whatever the caller's struct held, after a measurement and before any.
TEST_CASE("recal status: the shape and the distance are written, measured or not") {
  Context c;
  depz_pipeline *p = pipeline(c.ctx, DEPZ_RECAL_CONTINUOUS);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  CHECK(reached([&] { return status(p).state == DEPZ_RECAL_STATE_ALIGNED; }));  // measured
  depz_pipeline_stop(p);
  depz_recal_status_t now;
  std::memset(&now, 0xAB, sizeof now);
  now.struct_size = sizeof now;
  REQUIRE(depz_recal_status(p, &now) == DEPZ_OK);
  CHECK(now.struct_size == sizeof now);
  CHECK(now.available == 1);
  // this camera's rows were off, nothing else: a shape with its numbers, and nothing said of the distance
  CHECK(now.shape_grade != DEPZ_GRADE_UNKNOWN);
  CHECK(std::isfinite(now.row_misalignment_px));
  CHECK(std::isfinite(now.row_uncertainty_px));
  CHECK(now.distance == DEPZ_DISTANCE_UNVERIFIED);
  CHECK(std::string(now.error).empty());  // no failure: ""
  depz_pipeline_release(p);
  // before any measurement (a pipeline not started): unknown, NaN, unverified - written, not left as given
  depz_pipeline *q = pipeline(c.ctx, DEPZ_RECAL_MANUAL, 0);
  std::memset(&now, 0xAB, sizeof now);
  now.struct_size = sizeof now;
  REQUIRE(depz_recal_status(q, &now) == DEPZ_OK);
  CHECK(now.shape_grade == DEPZ_GRADE_UNKNOWN);
  CHECK(now.distance == DEPZ_DISTANCE_UNVERIFIED);
  CHECK(std::isnan(now.row_misalignment_px));
  CHECK(std::isnan(now.row_uncertainty_px));
  CHECK(std::isnan(now.distance_shift_px));
  CHECK(std::isnan(now.distance_uncertainty_px));
  CHECK(std::isnan(now.distance_error_per_m));
  depz_pipeline_release(q);
}

// test_trigger_without_wait_and_with_nothing_to_fix
TEST_CASE("a trigger without waiting, with nothing to fix") {
  Context c;
  depz_pipeline *p = pipeline(c.ctx, DEPZ_RECAL_MANUAL, 0);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  int32_t applied = 7;
  REQUIRE(depz_recal_trigger(p, 0, &applied) == DEPZ_OK);  // returns at once
  CHECK(applied == 0);
  CHECK(reached([&] {
    const depz_recal_status_t st = status(p);
    return !st.busy && st.measurements >= 3;
  }));
  applied = 7;
  REQUIRE(depz_recal_trigger(p, 120000, &applied) == DEPZ_OK);
  CHECK(applied == 0);  // nothing to correct
  CHECK(status(p).corrections_applied == 0);
  depz_pipeline_stop(p);
  depz_pipeline_release(p);
}

// test_off_only_watches_until_switched_on(_a_programs_camera): mode "off" corrects and stores
// nothing, but measures now and then (every off_interval_s of the profile: 10 s for normal),
// the first time right after start, so the status shows how far off the eyes are and a program
// can warn (contracts/recalibration/status.json off.warning_misalignment_px).
TEST_CASE("off only watches until switched on") {
  Context c;
  depz_pipeline *p = pipeline(c.ctx, DEPZ_RECAL_OFF);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  CHECK(reached([&] { return status(p).measurements >= 1; }));
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  depz_recal_status_t st = status(p);
  CHECK(st.state == DEPZ_RECAL_STATE_OFF);
  CHECK(st.corrections_applied == 0);
  // rows that are off are the shape, and no matter of distance
  // (test_rows_that_are_off_are_the_shape_and_no_matter_of_distance)
  CHECK(st.shape_grade == DEPZ_GRADE_POOR);
  CHECK(std::isfinite(st.row_misalignment_px));
  CHECK(st.row_misalignment_px > 2.5);  // above the contract's warning (2.0)
  CHECK(st.distance == DEPZ_DISTANCE_UNVERIFIED);
  CHECK(st.interval_s >= 10.0);  // the normal profile's off_interval_s
  CHECK(right_rotation(active_calibration(p)) == right_rotation(calib_dict()));  // untouched
  set_mode(p, DEPZ_RECAL_CONTINUOUS);
  CHECK(status(p).mode == DEPZ_RECAL_CONTINUOUS);
  CHECK(reached([&] {
    const depz_recal_status_t s = status(p);
    return s.corrections_applied >= 1 && s.state == DEPZ_RECAL_STATE_ALIGNED;
  }));
  depz_pipeline_stop(p);
  depz_pipeline_release(p);
}

// The fake camera in a mode half as large: 320 x 180 px per eye (2 x 2 means of its frame), its
// calibration the same.
static depz_source *small_camera_source(depz_context *ctx, int rows_off) {
  const std::vector<uint8_t> full = side_by_side(rows_off);
  const size_t full_stride = static_cast<size_t>(EYE_W) * 2 * 3;
  auto *cam = new Camera{};
  cam->pixels.resize(static_cast<size_t>(EYE_W) * (EYE_H / 2) * 3);
  for (int y = 0; y < EYE_H / 2; ++y)
    for (int x = 0; x < EYE_W; ++x)
      for (int ch = 0; ch < 3; ++ch) {
        const size_t at = static_cast<size_t>(2 * y) * full_stride + static_cast<size_t>(2 * x) * 3 + ch;
        const int sum = full[at] + full[at + 3] + full[at + full_stride] + full[at + full_stride + 3];
        cam->pixels[(static_cast<size_t>(y) * EYE_W + x) * 3 + ch] = static_cast<uint8_t>((sum + 2) / 4);
      }
  depz_source_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.user = cam;
  vt.open = [](void *, depz_source_info_t *info) {
    info->width = EYE_W;  // both eyes
    info->height = EYE_H / 2;
    info->fps = 30.0;
    info->is_live = 1;
    info->is_stereo = 1;
    std::snprintf(info->name, sizeof info->name, "%s", "Fake");
    return static_cast<depz_status>(DEPZ_OK);
  };
  vt.grab = [](void *user, int32_t, depz_image_t *img, int64_t *pts) {
    auto *c = static_cast<Camera *>(user);
    std::this_thread::sleep_for(std::chrono::milliseconds(33));
    img->data = c->pixels.data();
    img->width = EYE_W;
    img->height = EYE_H / 2;
    img->stride_bytes = EYE_W * 3;
    img->format = DEPZ_PIX_BGR8;
    *pts = ++c->frame * 33333;
    return static_cast<depz_status>(DEPZ_OK);
  };
  vt.release = [](void *user) { delete static_cast<Camera *>(user); };
  depz_source *s = nullptr;
  REQUIRE(depz_source_create_custom(ctx, &vt, &s) == DEPZ_OK);
  s->own_calibration = depz::detail::own_calibration_of(Camera::calibration, vt.user);
  return s;
}

// test_a_frame_too_small_is_not_measured_on, on a program's camera (no correction store): eyes
// of 320 px. A frame whose eyes are smaller than 640 px (the reference's
// recalibration.MEASURE_EYE_WIDTH) is not measured on: nothing is corrected - not on a trigger
// either - and the status says why (reason "low_resolution", state not_enough_data).
TEST_CASE("a frame too small is not measured on") {
  Context c;
  depz_source *s = small_camera_source(c.ctx, ROWS_OFF);
  depz_recal_config_t rc;
  depz_recal_config_init(&rc);
  rc.mode = DEPZ_RECAL_CONTINUOUS;
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.recalibration = &rc;
  cfg.canvas_width = EYE_W / 2;
  cfg.canvas_height = EYE_H / 2;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, nullptr, 0, &cfg, &p) == DEPZ_OK);
  depz_source_release(s);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  CHECK(reached([&] { return status(p).measurements >= 3; }));
  depz_recal_status_t st = status(p);
  CHECK(st.available == 1);
  CHECK(std::string(st.code).empty());
  CHECK(st.state == DEPZ_RECAL_STATE_NOT_ENOUGH_DATA);
  CHECK(std::string(st.reason) == "low_resolution");
  CHECK(st.shape_grade == DEPZ_GRADE_UNKNOWN);
  CHECK(std::isnan(st.row_misalignment_px));
  CHECK(std::isnan(st.row_uncertainty_px));
  CHECK(st.distance == DEPZ_DISTANCE_UNVERIFIED);
  CHECK(std::isnan(st.distance_shift_px));
  CHECK(st.points == 0);
  CHECK(st.corrections_applied == 0);
  int32_t applied = 7;
  REQUIRE(depz_recal_trigger(p, 120000, &applied) == DEPZ_OK);  // a trigger measures nothing either
  CHECK(applied == 0);
  st = status(p);
  CHECK(std::string(st.reason) == "low_resolution");
  CHECK(st.state == DEPZ_RECAL_STATE_NOT_ENOUGH_DATA);
  CHECK(st.corrections_applied == 0);
  CHECK(history(p).empty());
  CHECK(right_rotation(active_calibration(p)) == right_rotation(calib_dict()));  // as far off as it was: left as it is
  depz_pipeline_stop(p);
  depz_pipeline_release(p);
}

// ---- a fisheye pair ------------------------------------------------------------------------------

namespace {

constexpr int FISH_W = 640, FISH_H = 480;
constexpr double FISH_F = 190.0;                     // equidistant: r = f theta, 193 degrees across
constexpr double FISH_TURN = 1.5 * 3.14159265358979323846 / 180.0;

json fisheye_calibration() {
  json cal = calib_dict();
  for (json &cam : cal["cameras"]) {
    cam["model"]["polymorphic_name"] = "LENSMODEL_OPENCV_FISHEYE";
    json &data = cam["model"]["ptr_wrapper"]["data"];
    data["CameraModelCRT"]["CameraModelBase"]["imageSize"] = {{"width", FISH_W}, {"height", FISH_H}};
    json params = {{"f", {{"val", FISH_F}}}, {"ar", {{"val", 1.0}}}, {"cx", {{"val", FISH_W / 2.0}}},
                   {"cy", {{"val", FISH_H / 2.0}}}};
    for (const char *k : {"k1", "k2", "k3", "k4"}) params[k] = {{"val", 0.0}};
    data["parameters"] = params;
  }
  return cal;
}

// Both eyes inside a cube of walls 1.5 m away, the scene's picture on each (turned over from wall to wall). The
// right eye stands 6 cm to the right and looks FISH_TURN off its calibration about the line between the eyes:
// a ray (x, y, z) of its own is (x, c y - s z, s y + c z) in the left eye's frame.
std::vector<uint8_t> fisheye_room() {
  const std::vector<uint8_t> wall = scene();
  constexpr double kHalf = 1.5;
  const double c = std::cos(FISH_TURN), s = std::sin(FISH_TURN);
  std::vector<uint8_t> out(static_cast<size_t>(FISH_W) * 2 * FISH_H * 3);
  for (int eye = 0; eye < 2; ++eye)
    for (int y = 0; y < FISH_H; ++y)
      for (int x = 0; x < FISH_W; ++x) {
        const double mx = (x - FISH_W / 2.0) / FISH_F, my = (y - FISH_H / 2.0) / FISH_F, theta = std::hypot(mx, my);
        const double k = theta > 1e-12 ? std::sin(theta) / theta : 1.0;
        std::array<double, 3> d{mx * k, my * k, std::cos(theta)};
        if (eye == 1) d = {d[0], c * d[1] - s * d[2], s * d[1] + c * d[2]};
        const std::array<double, 3> from{eye == 1 ? 0.06 : 0.0, 0.0, 0.0};
        size_t axis = 0;
        double nearest = 1e9;  // (not "far": a macro of windows.h)
        for (size_t a = 0; a < 3; ++a) {
          if (std::abs(d[a]) < 1e-12) continue;
          const double t = (std::copysign(kHalf, d[a]) - from[a]) / d[a];
          if (t < nearest) nearest = t, axis = a;
        }
        const size_t a = axis == 0 ? 1 : 0, b = axis == 2 ? 1 : 2;
        double u = (from[a] + d[a] * nearest) / kHalf, v = (from[b] + d[b] * nearest) / kHalf;  // -1 .. 1 on the wall
        if (axis == 1) std::swap(u, v);
        if (d[axis] < 0) u = -u, v = -v;
        const double px = std::clamp((u + 1) / 2 * (EYE_W - 1), 0.0, EYE_W - 1.001);
        const double py = std::clamp((v + 1) / 2 * (EYE_H - 1), 0.0, EYE_H - 1.001);
        const int ix = static_cast<int>(px), iy = static_cast<int>(py);
        const double fx = px - ix, fy = py - iy;
        const auto at = [&](int row, int col) { return static_cast<double>(wall[static_cast<size_t>(row) * EYE_W + col]); };
        const double value = (1 - fy) * ((1 - fx) * at(iy, ix) + fx * at(iy, ix + 1)) +
                             fy * ((1 - fx) * at(iy + 1, ix) + fx * at(iy + 1, ix + 1));
        uint8_t *to = &out[(static_cast<size_t>(y) * FISH_W * 2 + static_cast<size_t>(eye) * FISH_W + x) * 3];
        to[0] = to[1] = to[2] = static_cast<uint8_t>(std::lround(value));
      }
  return out;
}

depz_source *fisheye_source(depz_context *ctx) {
  depz_source_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.user = new Camera{fisheye_room()};
  vt.open = [](void *, depz_source_info_t *info) {
    info->width = FISH_W * 2;
    info->height = FISH_H;
    info->fps = 30.0;
    info->is_live = 1;
    info->is_stereo = 1;
    std::snprintf(info->name, sizeof info->name, "%s", "Fake fisheye");
    return static_cast<depz_status>(DEPZ_OK);
  };
  vt.grab = [](void *user, int32_t, depz_image_t *img, int64_t *pts) {
    auto *cam = static_cast<Camera *>(user);
    std::this_thread::sleep_for(std::chrono::milliseconds(33));
    img->data = cam->pixels.data();
    img->width = FISH_W * 2;
    img->height = FISH_H;
    img->stride_bytes = FISH_W * 2 * 3;
    img->format = DEPZ_PIX_BGR8;
    *pts = ++cam->frame * 33333;
    return static_cast<depz_status>(DEPZ_OK);
  };
  vt.release = [](void *user) { delete static_cast<Camera *>(user); };
  depz_source *s = nullptr;
  REQUIRE(depz_source_create_custom(ctx, &vt, &s) == DEPZ_OK);
  s->own_calibration = depz::detail::own_calibration_of(
      [](void *, depz_calibration **out) { return depz_calibration_from_json(fisheye_calibration().dump().c_str(), out); },
      vt.user);
  return s;
}

}  // namespace

// test_a_fisheye_pipeline_recalibrates(_of_a_programs_camera): the whole pipeline on a wide lens. The answer is the
// turn the pictures were made with; the lenses stay the factory's, and the view window has no part in it.
TEST_CASE("a fisheye pipeline recalibrates: the turn of its right eye is found, whatever window is looked through") {
  Context c;
  depz_source *s = fisheye_source(c.ctx);
  depz_recal_config_t rc;
  depz_recal_config_init(&rc);
  rc.mode = DEPZ_RECAL_CONTINUOUS;
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.recalibration = &rc;
  cfg.canvas_width = 640;
  cfg.canvas_height = 360;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, nullptr, 0, &cfg, &p) == DEPZ_OK);
  depz_source_release(s);
  CHECK(status(p).available == 1);
  CHECK(std::string(status(p).code).empty());
  const json factory = active_calibration(p);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  REQUIRE(reached([&] {
    const depz_recal_status_t st = status(p);
    return st.corrections_applied >= 1 && st.state == DEPZ_RECAL_STATE_ALIGNED;
  }));
  // the correction turns what the left eye sees into the right one's frame: the inverse of the eye's own turn
  const double tenth = 0.1 * 3.14159265358979323846 / 180.0;
  const depz_recal_status_t st = status(p);
  CHECK(std::abs(st.correction_pitch + FISH_TURN) < tenth);
  CHECK(std::abs(st.correction_roll) < tenth);
  CHECK(st.shape_grade == DEPZ_GRADE_GOOD);
  const json now = active_calibration(p);
  CHECK(right_rotation(now)["rx"].get<double>() == doctest::Approx(st.correction_pitch).epsilon(0.02));
  for (size_t i = 0; i < 2; ++i) CHECK(now["cameras"][i]["model"] == factory["cameras"][i]["model"]);

  char refused[64] = {};
  size_t n = 0;
  REQUIRE(depz_controls_set_many_json(p, DEPZ_SCOPE_VIEW, nullptr, "{\"coverage\": 0.2, \"azimuth_deg\": 25.0}", refused,
                                      sizeof refused, &n) == DEPZ_OK);
  CHECK(std::string(refused) == "[]");
  const int64_t measured = status(p).measurements;
  CHECK(reached([&] { return status(p).measurements >= measured + 2; }));
  const depz_recal_status_t turned = status(p);
  CHECK(std::abs(turned.correction_pitch + FISH_TURN) < tenth);
  CHECK(turned.shape_grade == DEPZ_GRADE_GOOD);
  depz_pipeline_stop(p);
  depz_pipeline_release(p);
}

// test_status_never_says_applied_for_a_correction_that_was_not (its public half: in manual
// mode between triggers the status says the correction is due, not applied)
TEST_CASE("manual mode says a correction is due, not applied") {
  Context c;
  depz_pipeline *p = pipeline(c.ctx, DEPZ_RECAL_MANUAL);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  CHECK(reached([&] { return status(p).state == DEPZ_RECAL_STATE_DRIFT; }));
  const depz_recal_status_t st = status(p);
  CHECK(st.corrections_applied == 0);
  CHECK(std::string(st.reason) == "correction_due");
  depz_pipeline_stop(p);
  depz_pipeline_release(p);
}

// test_a_region_of_interest_does_not_tighten_the_thresholds: with a region the model image
// is narrow but an angle is as many pixels as before; a correct camera is judged exactly as
// on the whole frame (good, nothing corrected).
TEST_CASE("a region of interest does not tighten the thresholds") {
  Context c;
  for (const bool region : {false, true}) {
    CAPTURE(region);
    depz_stage *st = stage(StageState{region, 0});
    depz_pipeline *p = pipeline(c.ctx, DEPZ_RECAL_CONTINUOUS, 0, &st, 1);
    depz_stage_release(st);
    REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
    CHECK(reached([&] { return status(p).measurements >= 7; }));
    const depz_recal_status_t s = status(p);
    CHECK(s.corrections_applied == 0);
    CHECK(s.shape_grade == DEPZ_GRADE_GOOD);
    depz_pipeline_stop(p);
    depz_pipeline_release(p);
  }
}

// test_replacing_the_calibration_of_a_stopped_pipeline (its public half: no thread to serve
// the request, the new calibration is taken at once and is the one the pipeline runs with)
TEST_CASE("replacing the calibration of a stopped pipeline") {
  Context c;
  depz_pipeline *p = pipeline(c.ctx, DEPZ_RECAL_MANUAL, 0);
  json turned = calib_dict();
  for (json &cam : turned["cameras"])
    if (cam["role"] == "right") cam["transform"]["rotation"]["rx"] = 0.002;
  depz_calibration *t = calibration_of(turned);
  REQUIRE(depz_pipeline_set_calibration(p, t) == DEPZ_OK);  // must not fail
  depz_calibration_release(t);
  const json before_start = right_rotation(active_calibration(p));
  CHECK(before_start["rx"].get<double>() == doctest::Approx(0.002).epsilon(1e-9));
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  CHECK(reached([&] { return status(p).measurements >= 1; }));
  CHECK(right_rotation(active_calibration(p)) == before_start);
  CHECK(status(p).correction_pitch == 0.0);  // recalibration corrects the replaced one, from nothing
  depz_pipeline_stop(p);
  depz_pipeline_release(p);
}

// RecalibrationSample: a measurement's shape and distance at its time, the points behind them. A caller's
// struct is written whole, and one that ends before coverage gets nothing past its size.
TEST_CASE("recal samples: the shape and the distance of a measurement, and struct_size is honoured") {
  Context c;
  depz_pipeline *p = pipeline(c.ctx, DEPZ_RECAL_MANUAL);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  int32_t applied = 0;
  REQUIRE(depz_recal_trigger(p, 120000, &applied) == DEPZ_OK);
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_recal_samples *sm = nullptr;
  REQUIRE(depz_recal_samples_get(p, 0.0, &sm) == DEPZ_OK);
  size_t n = 0;
  REQUIRE(depz_recal_samples_count(sm, &n) == DEPZ_OK);
  REQUIRE(n >= 1);
  depz_recal_sample_t now;
  std::memset(&now, 0xAB, sizeof now);
  now.struct_size = sizeof now;
  REQUIRE(depz_recal_samples_at(sm, 0, &now) == DEPZ_OK);
  CHECK(now.time > 0.0);
  CHECK(now.shape_grade != DEPZ_GRADE_UNKNOWN);  // only measurements with an estimate are kept
  CHECK(std::isfinite(now.row_misalignment_px));
  CHECK(std::isfinite(now.row_uncertainty_px));
  CHECK(now.points > 0);
  CHECK(now.coverage > 0.0);
  // a caller whose struct ends before coverage: written up to its size, nothing past it
  depz_recal_sample_t old;
  std::memset(&old, 0xAB, sizeof old);
  old.struct_size = static_cast<uint32_t>(offsetof(depz_recal_sample_t, coverage));
  REQUIRE(depz_recal_samples_at(sm, 0, &old) == DEPZ_OK);
  CHECK(old.time == now.time);
  CHECK(old.row_misalignment_px == now.row_misalignment_px);
  CHECK(old.row_uncertainty_px == now.row_uncertainty_px);
  CHECK(old.shape_grade == now.shape_grade);
  CHECK(old.points == now.points);
  const auto *b = reinterpret_cast<const unsigned char *>(&old);
  CHECK(std::all_of(b + offsetof(depz_recal_sample_t, coverage), b + sizeof old,
                    [](unsigned char x) { return x == 0xAB; }));
  depz_recal_samples_release(sm);
  // the C++ wrapper's lists: the same records
  const std::vector<depz_recal_sample_t> samples = wrapped_samples(p);
  REQUIRE(samples.size() == n);
  CHECK(samples[0].time == now.time);
  CHECK(samples[0].row_misalignment_px == now.row_misalignment_px);
  CHECK(samples[0].points == now.points);
  const std::vector<depz_recal_event_t> events = history(p);
  const std::vector<depz_recal_event_t> wrapped = wrapped_history(p);
  REQUIRE(!events.empty());
  REQUIRE(wrapped.size() == events.size());
  for (size_t i = 0; i < events.size(); i++) {
    CHECK(wrapped[i].kind == events[i].kind);
    CHECK(wrapped[i].time == events[i].time);
  }
  depz_pipeline_release(p);
}

// test_history_lists_each_change_once_after_stop: a pipeline is started once (a second start
// is refused); its history stays readable after stop, each change listed once.
TEST_CASE("the history lists each change once after stop") {
  Context c;
  depz_pipeline *p = pipeline(c.ctx, DEPZ_RECAL_MANUAL);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  int32_t applied = 0;
  REQUIRE(depz_recal_trigger(p, 120000, &applied) == DEPZ_OK);
  CHECK(applied == 1);
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  CHECK(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_E_INVALID_STATE);
  CHECK(last_message().find("cannot be started again") != std::string::npos);
  int manual = 0;
  for (const depz_recal_event_t &e : history(p)) manual += e.kind == DEPZ_RECAL_EVENT_MANUAL;
  CHECK(manual == 1);
  depz_pipeline_release(p);
}

// test_stopping_the_pipeline_fails_a_trigger_in_flight: a trigger waits while the camera
// gives no frames; the pipeline stops under it. The caller hears DEPZ_E_ABORTED (not a
// result), and recalibration is no longer busy.
TEST_CASE("stopping the pipeline fails a trigger in flight") {
  Context c;
  Camera *cam = nullptr;
  // nothing to fix: a trigger needs several measurements, so it cannot finish on the frame
  // already handed over (the reference replaces _next_frame instead)
  depz_pipeline *p = pipeline(c.ctx, DEPZ_RECAL_MANUAL, 0, nullptr, 0, &cam);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  CHECK(reached([&] { return status(p).measurements >= 1; }));
  cam->stalled = true;  // the source stops delivering
  std::this_thread::sleep_for(std::chrono::milliseconds(500));  // the frames in flight are gone
  std::atomic<int> got{-1};
  int32_t applied = 7;
  std::thread waiter([&] { got = depz_recal_trigger(p, 60000, &applied); });
  CHECK(reached([&] { return status(p).busy == 1; }, 30000));
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  waiter.join();
  CHECK(got.load() == DEPZ_E_ABORTED);
  CHECK(status(p).busy == 0);
  depz_pipeline_release(p);
}

// TODO(n/live-rec-source handed over): apply_correction on a program's own source (the
// reference's test_apply_correction_*: the correction on the source's own calibration),
// once L1's source-calibration callback is in this branch's base.

// TESTS ONLY: the stand-in camera of DEPZ_TEST_STAND_IN_CAMERA (src/platform/stand_in_camera.hpp,
// c_api.md section 7). Unset or empty: inert (no stand-in listed). A file that cannot be read or
// is not {"calibration": {...}}: the listing fails with invalid_argument, naming the file. Set: the
// one stand-in camera, a pipeline on it started, a packet, its source info's clock, stopped -
// again and again (under the sanitizer build, the stream's close against its reader).
TEST_CASE("the test-only stand-in camera: inert unless set, a bad file refused, a live pipeline on it") {
  namespace fs = std::filesystem;
  // a folder of this run's own (the CI-compiler and sanitizer builds run this test at the same
  // time on one machine: an unseeded rand() gave both the same folder), removed at the end
  // also when a check fails
  struct OwnDir {
    fs::path path;
    OwnDir() {
      std::random_device rd;
      for (int i = 0; i < 100 && path.empty(); i++) {
        const fs::path p =
            fs::temp_directory_path() / ("depz-stand-in-" + std::to_string(rd()) + "-" + std::to_string(rd()));
        std::error_code ec;
        if (fs::create_directory(p, ec)) path = p;  // false: it existed (another run's)
      }
      REQUIRE(!path.empty());
    }
    ~OwnDir() {
      std::error_code ec;
      fs::remove_all(path, ec);
    }
  } own;
  const fs::path &dir = own.path;
  auto listed = [](depz_context *ctx, std::string *serials) -> depz_status {
    depz_attached_list *l = nullptr;
    const depz_status s = depz_list_cameras(ctx, &l);
    if (s != DEPZ_OK) return s;
    size_t n = 0;
    depz_attached_list_count(l, &n);
    for (size_t i = 0; i < n; i++) {
      depz_attached_camera_t a{};
      a.struct_size = sizeof a;
      depz_attached_list_at(l, i, &a);
      *serials += std::string(a.serial) + ";";
    }
    depz_attached_list_release(l);
    return DEPZ_OK;
  };
  // the library's block of real devices for the whole case: no real camera is ever listed or
  // read here, whatever is attached; the stand-in is listed under it (it is none)
  const char *was_blocked = std::getenv("DEPZ_TEST_NO_DEVICES");
  const std::string blocked_before = was_blocked != nullptr ? was_blocked : "";
  setenv("DEPZ_TEST_NO_DEVICES", "1", 1);
  depz_config_t cfg;
  depz_config_init(&cfg);
  cfg.correction_store = DEPZ_SWITCH_OFF;
  cfg.calibration_web = cfg.calibration_cache = cfg.correction_local_copy = DEPZ_SWITCH_OFF;
  cfg.recalibration = DEPZ_RECAL_OFF;
  depz_context *ctx = nullptr;
  REQUIRE(depz_context_create(&cfg, &ctx) == DEPZ_OK);

  setenv("DEPZ_TEST_STAND_IN_CAMERA", "", 1);  // empty: unset (Windows: removed)
  std::string serials;
  REQUIRE(listed(ctx, &serials) == DEPZ_OK);
  CHECK(serials.find("AN8OTLFRM4") == std::string::npos);

  const fs::path bad = dir / "bad.json";
  std::ofstream(bad) << "{\"not\": \"a stand-in\"}";
  setenv("DEPZ_TEST_STAND_IN_CAMERA", bad.string().c_str(), 1);
  serials.clear();
  CHECK(listed(ctx, &serials) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(recal_scene::last_message().find("bad.json") != std::string::npos);
  setenv("DEPZ_TEST_STAND_IN_CAMERA", (dir / "missing.json").string().c_str(), 1);
  CHECK(listed(ctx, &serials) == DEPZ_E_INVALID_ARGUMENT);

  {  // its calibration is read by the closed part's geometry (this test runs with it only)
    const fs::path good = dir / "stand_in.json";
    std::ofstream(good) << json{{"calibration", recal_scene::calib_dict()}, {"clock_domain", "depz_stand_in_clock"}}.dump();
    setenv("DEPZ_TEST_STAND_IN_CAMERA", good.string().c_str(), 1);
    serials.clear();
    REQUIRE(listed(ctx, &serials) == DEPZ_OK);
    CHECK(serials == "AN8OTLFRM4;");
    {  // depz_source_grab of the camera: never opened invalid_state; closed after an open no frame
       // (DEPZ_E_TIMEOUT: the reference's reopen gap, CameraSource.grab -> None)
      depz_camera *cam = nullptr;
      REQUIRE(depz_find_camera(ctx, "AN8OTLFRM4", &cam) == DEPZ_OK);
      depz_source *src = nullptr;
      REQUIRE(depz_source_create_camera(cam, nullptr, 0, 0, &src) == DEPZ_OK);
      depz_camera_release(cam);
      depz_frame *f = nullptr;
      CHECK(depz_source_grab(src, 10, &f) == DEPZ_E_INVALID_STATE);
      REQUIRE(depz_source_open(src) == DEPZ_OK);
      REQUIRE(depz_source_grab(src, 10000, &f) == DEPZ_OK);
      depz_frame_release(f);
      f = nullptr;
      REQUIRE(depz_source_close(src) == DEPZ_OK);
      CHECK(depz_source_grab(src, 10, &f) == DEPZ_E_TIMEOUT);
      CHECK(f == nullptr);
      REQUIRE(depz_source_close(src) == DEPZ_OK);
      CHECK(depz_source_grab(src, 10, &f) == DEPZ_E_TIMEOUT);
      depz_source_release(src);
    }
    for (int round = 0; round < 10; round++) {
      CAPTURE(round);
      depz_camera *cam = nullptr;
      REQUIRE(depz_find_camera(ctx, "AN8OTLFRM4", &cam) == DEPZ_OK);
      depz_source *src = nullptr;
      REQUIRE(depz_source_create_camera(cam, nullptr, 0, 0, &src) == DEPZ_OK);
      depz_camera_release(cam);
      depz_pipeline_config_t pc;
      depz_pipeline_config_init(&pc);
      pc.output_drop_policy = DEPZ_DROP_OLDEST;
      depz_pipeline *p = nullptr;
      REQUIRE(depz_pipeline_create(src, nullptr, 0, &pc, &p) == DEPZ_OK);
      depz_source_release(src);
      REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
      depz_frame *f = nullptr;
      REQUIRE(depz_pipeline_get(p, 10000, &f) == DEPZ_OK);
      depz_frame_release(f);
      depz_source_info_t si{};
      si.struct_size = sizeof si;
      REQUIRE(depz_pipeline_source_info(p, &si) == DEPZ_OK);
      CHECK(std::string(si.clock_domain) == "depz_stand_in_clock");
      CHECK(std::string(si.serial) == "AN8OTLFRM4");
      if (round % 2 == 1) std::this_thread::sleep_for(std::chrono::milliseconds(round));  // stop mid-frame too
      REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
      depz_pipeline_release(p);
    }
    {  // the camera's write lock (platform/camera_lock.hpp; porting.md "The camera write lock"):
       // another program writes the camera (it holds the lock; the stand-in has no USB port, so
       // its serial is the key): the scan lists it busy, find_camera refuses it, nothing is
       // read; the writer gone, it is usable again
      const fs::path locks = dir / "locks";
      setenv("DEPZ_CAMERA_LOCK_DIR", locks.string().c_str(), 1);
      auto scanned = [&](depz_camera_status_t *st, std::string *details) {
        depz_camera_list *l = nullptr;
        REQUIRE(depz_scan_cameras(ctx, &l) == DEPZ_OK);
        size_t n = 0;
        REQUIRE(depz_camera_list_count(l, &n) == DEPZ_OK);
        REQUIRE(n == 1);
        st->struct_size = sizeof *st;
        REQUIRE(depz_camera_list_status(l, 0, st) == DEPZ_OK);
        depz_camera *cam = nullptr;
        if (depz_camera_list_camera(l, 0, &cam) == DEPZ_OK) {
          depz_camera_release(cam);
        } else {  // the entry's reason: its details through the last error
          char buf[512] = {0};
          size_t need = 0;
          if (depz_last_error_details(buf, sizeof buf, &need) == DEPZ_OK) *details = buf;
        }
        depz_camera_list_release(l);
      };
#if !defined(_WIN32)
      // another program's lock, taken as the reference's depz_camera_metadata_codec._camlock takes it: flock on
      // <folder>/serial-AN8OTLFRM4.lock (the key rule: contracts/sdk/camera_lock_keys.json)
      fs::create_directories(locks);
      const std::string file = (locks / "serial-AN8OTLFRM4.lock").string();
      auto lock_file = [&](int how) {
        const int fd = open(file.c_str(), O_RDWR | O_CREAT, 0666);
        REQUIRE(fd >= 0);
        if (flock(fd, how | LOCK_NB) != 0) {
          close(fd);
          return -1;
        }
        return fd;
      };
      {
        const int writer = lock_file(LOCK_EX);
        REQUIRE(writer >= 0);
        depz_camera_status_t st{};
        std::string details;
        scanned(&st, &details);
        CHECK(st.state == DEPZ_CAMERA_BUSY);
        CHECK(st.code == DEPZ_E_CAMERA_BUSY);
        CHECK(std::string(st.serial) == "AN8OTLFRM4");
        CHECK(details.find("being_written") != std::string::npos);
        depz_camera *cam = nullptr;
        CHECK(depz_find_camera(ctx, "AN8OTLFRM4", &cam) == DEPZ_E_CAMERA_BUSY);
        CHECK(cam == nullptr);
        close(writer);
      }
      depz_camera_status_t st{};
      std::string details;
      scanned(&st, &details);
      CHECK(st.state == DEPZ_CAMERA_USABLE);
      {  // another program's scan holds it shared: this scan reads the camera as well
        const int scan = lock_file(LOCK_SH);
        REQUIRE(scan >= 0);
        scanned(&st, &details);
        CHECK(st.state == DEPZ_CAMERA_USABLE);
        close(scan);
      }
#endif
      setenv("DEPZ_CAMERA_LOCK_DIR", "", 1);
    }
  }
  setenv("DEPZ_TEST_STAND_IN_CAMERA", "", 1);
  setenv("DEPZ_TEST_NO_DEVICES", blocked_before.c_str(), 1);  // "" : not blocked, as before
  depz_context_release(ctx);
}
