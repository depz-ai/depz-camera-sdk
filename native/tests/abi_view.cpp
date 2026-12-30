// SPDX-License-Identifier: Apache-2.0
//
// The view window through the C ABI (depz/base/view.h): contracts/view/view_vectors.json's
// c_abi section (depz_canvas_options_t's view fields, the refusals), the window's
// formulas on a depz_view_geometry_t against the vectors' rays and ranges, and a
// pipeline's view scope (Python: Pipeline.controls("view"), FramePacket.view) on a
// program's own source with a wide-angle and a pinhole calibration. The calibration is
// the closed part's: without it the test checks the refusal only.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <depz/depth.h>
#include <depz/depz.h>
#include <depz/inference.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include <nlohmann/json.hpp>

#ifndef DEPZ_TEST_WITH_PRIVATE
#define DEPZ_TEST_WITH_PRIVATE 0
#endif

namespace {

using json = nlohmann::json;

const char *contracts_dir() {
  const char *d = std::getenv("DEPZ_CONTRACTS_DIR");
  return d != nullptr && d[0] != '\0' ? d : nullptr;
}

json load(const std::string &rel) {
  std::ifstream f(std::string(contracts_dir()) + "/" + rel);
  REQUIRE(f.good());
  return json::parse(f);
}

std::string code_name(depz_status s) { return depz_status_name(s); }

// contracts/errors.json's names are the status names without the prefix, lower case.
depz_status status_of(const std::string &name) {
  static const std::map<std::string, depz_status> m = {
      {"not_found", DEPZ_E_NOT_FOUND},     {"unavailable", DEPZ_E_UNAVAILABLE},
      {"invalid_state", DEPZ_E_INVALID_STATE}, {"invalid_argument", DEPZ_E_INVALID_ARGUMENT}};
  return m.at(name);
}

struct Wires {
  json by_case = json::object();
  explicit Wires() {
    const json file = load("calibration/sdk_json_vectors.json");  // kept: a range-for over a temporary's member dangles
    for (const json &c : file.at("cases")) by_case[c.at("case").get<std::string>()] = c.at("wire");
  }
  depz_calibration *cal(const std::string &name) const {
    depz_calibration *c = nullptr;
    REQUIRE(depz_calibration_from_json(by_case.at(name).dump().c_str(), &c) == DEPZ_OK);
    return c;
  }
};

double num(const json &v) {
  if (v.is_string()) return v == "nan" ? std::numeric_limits<double>::quiet_NaN() : std::numeric_limits<double>::infinity();
  return v.get<double>();
}

depz_canvas_options_t options_of(const json &e, depz_roi_t &roi) {
  depz_canvas_options_t o;
  depz_canvas_options_init(&o);
  if (e.contains("roi")) {  // a region with the view window
    const json &r = e["roi"];
    roi.struct_size = sizeof roi;
    roi.x = r[0].get<double>();
    roi.y = r[1].get<double>();
    roi.w = r[2].get<double>();
    roi.h = r[3].get<double>();
    roi.frame_width = r[4].get<int32_t>();
    o.roi = &roi;
  }
  o.canvas_width = e["canvas"][0].get<int32_t>();
  o.canvas_height = e["canvas"][1].get<int32_t>();
  if (e.contains("struct_size") && e["struct_size"] == "before view_set")
    o.struct_size = static_cast<uint32_t>(offsetof(depz_canvas_options_t, view_set));
  if (e.contains("view") && !e["view"].is_null()) {
    const json &v = e["view"];
    o.view_set = v["view_set"].get<int32_t>();
    o.view_projection = v["view_projection"].get<int32_t>();
    o.view_coverage = num(v["view_coverage"]);
    o.view_azimuth_deg = num(v["view_azimuth_deg"]);
    o.view_elevation_deg = num(v["view_elevation_deg"]);
  }
  return o;
}

depz_view_geometry_t geometry_of(const depz_calibration *k) {
  depz_view_geometry_t g{};
  g.struct_size = sizeof g;
  REQUIRE(depz_calibration_view(k, &g) == DEPZ_OK);
  return g;
}

void same_window(const depz_view_geometry_t &g, const json &w, const json &numbers, const std::string &what) {
  INFO(what);
  CHECK(g.projection == numbers.at(w["projection"].get<std::string>()).get<int32_t>());
  for (const auto &[k, got] : {std::pair<const char *, double>{"theta0", g.theta0}, {"phi0", g.phi0}, {"pitch", g.pitch},
                               {"h_rad", g.h_rad}, {"v_rad", g.v_rad}}) {
    const double want = w[k].get<double>();
    INFO(k);
    CHECK(std::fabs(got - want) <= 1e-9 * std::max(1.0, std::fabs(want)));
  }
  for (const auto &[k, got] : {std::pair<const char *, int32_t>{"width", g.width}, {"height", g.height},
                               {"frame_width", g.frame_width}, {"frame_height", g.frame_height}, {"x0", g.x0},
                               {"y0", g.y0}})
    if (w.contains(k)) {
      INFO(k);
      CHECK(got == w[k].get<int32_t>());
    }
}

}  // namespace

TEST_CASE("view: the C ABI's canvas options and refusals (contracts/view/view_vectors.json c_abi)") {
  if (contracts_dir() == nullptr) return;
  if (!DEPZ_TEST_WITH_PRIVATE) {
    // the open build: no calibration codec (and the public contracts may lack the wires)
    std::ifstream f(std::string(contracts_dir()) + "/calibration/sdk_json_vectors.json");
    if (!f.good()) return;
    const json wires_file = json::parse(f);
    depz_calibration *probe = nullptr;
    CHECK(depz_calibration_from_json(wires_file.at("cases").at(0).at("wire").dump().c_str(), &probe) ==
          DEPZ_E_UNAVAILABLE);
    return;
  }
  const Wires wires;
  const json v = load("view/view_vectors.json")["c_abi"];
  const json &numbers = v["projection_numbers"];
  CHECK(numbers["auto"] == DEPZ_VIEW_AUTO);
  CHECK(numbers["plane"] == DEPZ_VIEW_PLANE);
  CHECK(numbers["cylinder"] == DEPZ_VIEW_CYLINDER);
  CHECK(numbers["sphere"] == DEPZ_VIEW_SPHERE);
  CHECK(numbers["stereographic"] == DEPZ_VIEW_STEREOGRAPHIC);
  CHECK(v["depth_kind_numbers"]["range"] == DEPZ_VIEW_DEPTH_RANGE);
  CHECK(v["depth_kind_numbers"]["z"] == DEPZ_VIEW_DEPTH_Z);

  json options = v["canvas_options"];
  for (const json &e : v["region_canvas_options"]) options.push_back(e);  // a roi with the view window
  for (const json &e : options) {
    const std::string what = e["what"].get<std::string>();
    INFO(what);
    depz_calibration *cal = wires.cal(e["case"].get<std::string>());
    depz_roi_t roi{};
    const depz_canvas_options_t o = options_of(e, roi);
    depz_calibration *k = nullptr;
    REQUIRE(depz_calibration_with_canvas(cal, &o, &k) == DEPZ_OK);
    depz_canvas_layout_t lay{};
    lay.struct_size = sizeof lay;
    REQUIRE(depz_calibration_canvas_layout(k, &lay) == DEPZ_OK);
    if (e["window"].is_null()) {
      CHECK(lay.is_view == 0);
      depz_view_geometry_t g{};
      g.struct_size = sizeof g;
      CHECK(depz_calibration_view(k, &g) == DEPZ_E_UNAVAILABLE);
    } else {
      CHECK(lay.is_view == 1);
      same_window(geometry_of(k), e["window"], numbers, what);
      double P[12];
      CHECK(depz_calibration_canvas_projection(k, DEPZ_EYE_LEFT, P) == DEPZ_E_UNAVAILABLE);
    }
    depz_calibration_release(k);
    depz_calibration_release(cal);
  }

  for (const json &e : v["view_coverage"]) {  // depz_calibration_view_coverage (Calibration.view_coverage)
    INFO(e.dump());
    depz_calibration *cal = wires.cal(e["case"].get<std::string>());
    double coverage = -1.0;
    REQUIRE(depz_calibration_view_coverage(cal, e["h_fov_deg"].get<double>(), e["canvas"][0].get<int32_t>(),
                                           e["canvas"][1].get<int32_t>(), e["azimuth_deg"].get<double>(),
                                           e["elevation_deg"].get<double>(), &coverage) == DEPZ_OK);
    CHECK(coverage == doctest::Approx(e["coverage"].get<double>()).epsilon(1e-9));
    depz_calibration_release(cal);
  }
  {
    depz_calibration *cal = wires.cal("kb4_stereo");
    double coverage = 0.0;
    CHECK(depz_calibration_view_coverage(cal, 0.0, 640, 384, 0.0, 0.0, &coverage) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(depz_calibration_view_coverage(cal, 60.0, 0, 384, 0.0, 0.0, &coverage) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(depz_calibration_view_coverage(cal, 60.0, 640, 384, std::nan(""), 0.0, &coverage) ==
          DEPZ_E_INVALID_ARGUMENT);
    CHECK(depz_calibration_view_coverage(nullptr, 60.0, 640, 384, 0.0, 0.0, &coverage) == DEPZ_E_INVALID_ARGUMENT);
    depz_calibration_release(cal);
    cal = wires.cal("opencv8_stereo");
    CHECK(depz_calibration_view_coverage(cal, 60.0, 640, 384, 0.0, 0.0, &coverage) == DEPZ_E_UNAVAILABLE);
    depz_calibration_release(cal);
  }

  for (const json &c : v["view_direction_of_raw"]) {  // depz_calibration_view_direction_of_raw
    INFO(c["case"].get<std::string>());
    depz_calibration *cal = nullptr;
    if (c.contains("wire"))
      REQUIRE(depz_calibration_from_json(c["wire"].dump().c_str(), &cal) == DEPZ_OK);
    else
      cal = wires.cal(c["case"].get<std::string>());
    for (const json &e : c["points"]) {
      INFO(e.dump());
      const depz_eye eye = e["eye"] == "right" ? DEPZ_EYE_RIGHT : DEPZ_EYE_LEFT;
      double az = 0.0, el = 0.0;
      REQUIRE(depz_calibration_view_direction_of_raw(cal, e["x"].get<double>(), e["y"].get<double>(), eye, &az,
                                                     &el) == DEPZ_OK);
      if (e["azimuth_deg"].is_null()) {
        CHECK(std::isnan(az));
        CHECK(std::isnan(el));
      } else {
        CHECK(az == doctest::Approx(e["azimuth_deg"].get<double>()).epsilon(1e-7));
        CHECK(el == doctest::Approx(e["elevation_deg"].get<double>()).epsilon(1e-7));
      }
    }
    depz_calibration_release(cal);
  }
  {
    depz_calibration *cal = wires.cal("splined_stereo");
    double az = 0.0, el = 0.0;
    CHECK(depz_calibration_view_direction_of_raw(cal, 10.0, 10.0, DEPZ_EYE_DEFAULT, &az, &el) == DEPZ_OK);
    CHECK(depz_calibration_view_direction_of_raw(cal, std::nan(""), 10.0, DEPZ_EYE_LEFT, &az, &el) ==
          DEPZ_E_INVALID_ARGUMENT);
    const double inf = std::numeric_limits<double>::infinity();
    CHECK(depz_calibration_view_direction_of_raw(cal, 10.0, inf, DEPZ_EYE_LEFT, &az, &el) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(depz_calibration_view_direction_of_raw(cal, 10.0, 10.0, 7, &az, &el) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(depz_calibration_view_direction_of_raw(cal, 10.0, 10.0, DEPZ_EYE_LEFT, nullptr, &el) ==
          DEPZ_E_INVALID_ARGUMENT);
    CHECK(depz_calibration_view_direction_of_raw(nullptr, 10.0, 10.0, DEPZ_EYE_LEFT, &az, &el) ==
          DEPZ_E_INVALID_ARGUMENT);
    depz_calibration_release(cal);
    cal = wires.cal("splined_mono");
    CHECK(depz_calibration_view_direction_of_raw(cal, 10.0, 10.0, DEPZ_EYE_RIGHT, &az, &el) ==
          DEPZ_E_INVALID_ARGUMENT);
    depz_calibration_release(cal);
    cal = wires.cal("opencv8_stereo");
    CHECK(depz_calibration_view_direction_of_raw(cal, 10.0, 10.0, DEPZ_EYE_LEFT, &az, &el) == DEPZ_E_UNAVAILABLE);
    depz_calibration_release(cal);
  }

  for (const json &e : v["refusals"]) {
    const std::string c = e["c"].get<std::string>(), what = e["what"].get<std::string>();
    const depz_status want = status_of(e["code"].get<std::string>());
    INFO(what);
    if (c.rfind("depz_controls_count", 0) == 0 || c == "depz_frame_view") continue;  // a pipeline's: below
    depz_calibration *cal = wires.cal(e["case"].get<std::string>());
    depz_calibration *k = nullptr;
    if (c == "depz_calibration_with_canvas") {
      depz_roi_t roi{};
      const depz_canvas_options_t o = options_of(e, roi);
      CHECK(code_name(depz_calibration_with_canvas(cal, &o, &k)) == code_name(want));
      CHECK(k == nullptr);
      depz_calibration_release(cal);
      continue;
    }
    if (!e["canvas"].is_null()) {
      depz_roi_t roi{};
      const depz_canvas_options_t o = options_of(e, roi);
      REQUIRE(depz_calibration_with_canvas(cal, &o, &k) == DEPZ_OK);
    }
    const depz_calibration *on = k != nullptr ? k : cal;
    if (c == "depz_calibration_view") {
      depz_view_geometry_t g{};
      g.struct_size = sizeof g;
      CHECK(code_name(depz_calibration_view(on, &g)) == code_name(want));
    } else if (c == "depz_calibration_view_mask") {
      size_t needed = 0;
      REQUIRE(depz_calibration_view_mask(on, nullptr, 0, &needed) == DEPZ_OK);
      CHECK(needed == static_cast<size_t>(e["canvas"][0].get<int32_t>()) * e["canvas"][1].get<size_t>());
      std::vector<uint8_t> buf(needed);
      size_t again = 0;
      CHECK(code_name(depz_calibration_view_mask(on, buf.data(), needed - 1, &again)) == code_name(want));
      CHECK(again == needed);
      CHECK(depz_calibration_view_mask(on, buf.data(), needed, &again) == DEPZ_OK);
    } else if (c == "depz_view_disparity_to_range") {
      const depz_view_geometry_t g = geometry_of(on);
      double r = 0.0;
      CHECK(code_name(depz_view_disparity_to_range(&g, 3.0, g.width / 2.0, g.height / 2.0, &r)) == code_name(want));
    } else {
      FAIL("a refusal this test does not know: " << c);
    }
    depz_calibration_release(k);
    depz_calibration_release(cal);
  }
}

// depz_calibration_eye_rectification (Python: Calibration.eye_rectification; the numbers are the parity family
// calibration-api's): the lens is checked before the eye, and the library writes only the bytes struct_size covers.
TEST_CASE("calibration: eye_rectification, its refusals and the caller's struct_size") {
  if (contracts_dir() == nullptr || !DEPZ_TEST_WITH_PRIVATE) return;
  const Wires wires;
  const auto rectification_of = [](depz_calibration *cal, depz_eye eye, depz_eye_rectification_t &out) {
    out = depz_eye_rectification_t{};
    out.struct_size = sizeof out;
    return depz_calibration_eye_rectification(cal, eye, &out);
  };
  depz_eye_rectification_t e{}, r{};
  {
    depz_calibration *cal = wires.cal("opencv8_stereo");
    REQUIRE(rectification_of(cal, DEPZ_EYE_LEFT, e) == DEPZ_OK);
    CHECK(e.width == 1280);
    CHECK(e.height == 720);
    CHECK(e.K[0] > 0.0);
    CHECK(e.P[0] > 0.0);
    depz_eye_rectification_t def{};
    REQUIRE(rectification_of(cal, DEPZ_EYE_DEFAULT, def) == DEPZ_OK);  // DEPZ_EYE_DEFAULT: the left
    CHECK(std::memcmp(def.K, e.K, sizeof e.K) == 0);
    REQUIRE(rectification_of(cal, DEPZ_EYE_RIGHT, r) == DEPZ_OK);
    CHECK(std::memcmp(r.R, e.R, sizeof e.R) != 0);  // the other eye: its own rotation
    CHECK(e.P[0] == doctest::Approx(r.P[0]));  // rectified, they share a focal length

    // the caller's struct_size: an older struct gets its prefix, nothing past it
    depz_eye_rectification_t old;
    std::memset(&old, 0xAB, sizeof old);
    old.struct_size = static_cast<uint32_t>(offsetof(depz_eye_rectification_t, D));
    CHECK(depz_calibration_eye_rectification(cal, DEPZ_EYE_LEFT, &old) == DEPZ_OK);
    CHECK(old.struct_size == offsetof(depz_eye_rectification_t, D));
    CHECK(old.width == 1280);  // within the old size: written
    CHECK(old.K[8] == e.K[8]);
    const auto *b = reinterpret_cast<const unsigned char *>(&old);
    CHECK(std::all_of(b + offsetof(depz_eye_rectification_t, D), b + sizeof old,
                      [](unsigned char x) { return x == 0xAB; }));
    std::memset(&old, 0xAB, sizeof old);
    old.struct_size = sizeof(uint32_t);  // only struct_size itself: nothing is written
    CHECK(depz_calibration_eye_rectification(cal, DEPZ_EYE_LEFT, &old) == DEPZ_OK);
    CHECK(std::all_of(b + sizeof(uint32_t), b + sizeof old, [](unsigned char x) { return x == 0xAB; }));
    old.struct_size = 0;
    CHECK(depz_calibration_eye_rectification(cal, DEPZ_EYE_LEFT, &old) == DEPZ_E_UNSUPPORTED_VERSION);
    old.struct_size = sizeof(uint32_t) - 1;
    CHECK(depz_calibration_eye_rectification(cal, DEPZ_EYE_LEFT, &old) == DEPZ_E_UNSUPPORTED_VERSION);

    CHECK(rectification_of(cal, 7, e) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(rectification_of(cal, -1, e) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(depz_calibration_eye_rectification(cal, DEPZ_EYE_LEFT, nullptr) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(depz_calibration_eye_rectification(nullptr, DEPZ_EYE_LEFT, &e) == DEPZ_E_INVALID_ARGUMENT);
    depz_calibration_release(cal);
  }
  {  // a mono calibration: the left eye is K | 0 with no rotation, there is no right eye
    depz_calibration *cal = wires.cal("opencv5_mono");
    REQUIRE(rectification_of(cal, DEPZ_EYE_LEFT, e) == DEPZ_OK);
    CHECK(e.R[0] == 1.0);
    CHECK(e.R[4] == 1.0);
    CHECK(e.R[1] == 0.0);
    CHECK(e.P[0] == doctest::Approx(e.K[0]));
    CHECK(e.P[3] == 0.0);
    CHECK(rectification_of(cal, DEPZ_EYE_RIGHT, e) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(rectification_of(cal, 7, e) == DEPZ_E_INVALID_ARGUMENT);
    depz_calibration_release(cal);
  }
  for (const char *wide : {"kb4_stereo", "eucm_stereo", "splined_stereo", "splined_mono"}) {
    INFO(wide);  // a wide-angle lens has no pinhole eye: unavailable whichever eye is named, even none
    depz_calibration *cal = wires.cal(wide);
    for (const depz_eye eye : std::initializer_list<depz_eye>{DEPZ_EYE_DEFAULT, DEPZ_EYE_LEFT, DEPZ_EYE_RIGHT, 7}) {
      CAPTURE(eye);
      CHECK(rectification_of(cal, eye, e) == DEPZ_E_UNAVAILABLE);
    }
    depz_calibration_release(cal);
  }
}

TEST_CASE("view: the window's formulas and figures on the vectors' cases (pixel_to_ray, ray_to_pixel, range)") {
  if (contracts_dir() == nullptr || !DEPZ_TEST_WITH_PRIVATE) return;
  const Wires wires;
  const json v = load("view/view_vectors.json");
  const json &numbers = v["c_abi"]["projection_numbers"];
  for (const json &cs : v["cases"]) {
    depz_calibration *cal = nullptr;
    if (cs.contains("wire"))
      REQUIRE(depz_calibration_from_json(cs["wire"].dump().c_str(), &cal) == DEPZ_OK);
    else
      cal = wires.cal(cs["case"].get<std::string>());
    for (const json &w : cs["windows"]) {
      const std::string what = cs["case"].get<std::string>() + ": " + w["what"].get<std::string>();
      INFO(what);
      depz_canvas_options_t o;
      depz_canvas_options_init(&o);
      o.canvas_width = w["canvas"][0].get<int32_t>();
      o.canvas_height = w["canvas"][1].get<int32_t>();
      o.right_shift_px = w["right_shift_px"].get<int32_t>();
      const json &q = w["request"];
      o.view_set = 1;
      o.view_projection = numbers.at(q["projection"].get<std::string>()).get<int32_t>();
      o.view_coverage = q["coverage"].get<double>();
      o.view_azimuth_deg = q["azimuth_deg"].get<double>();
      o.view_elevation_deg = q["elevation_deg"].get<double>();
      depz_calibration *k = nullptr;
      REQUIRE(depz_calibration_with_canvas(cal, &o, &k) == DEPZ_OK);
      const depz_view_geometry_t g = geometry_of(k);
      same_window(g, w["window"], numbers, what);
      CHECK(g.width == o.canvas_width);
      CHECK(g.height == o.canvas_height);
      CHECK(g.is_stereo == (cs["stereo"].get<bool>() ? 1 : 0));
      CHECK(g.depth_kind == (w["window"]["depth_kind"] == "z" ? DEPZ_VIEW_DEPTH_Z : DEPZ_VIEW_DEPTH_RANGE));
      CHECK(g.edge_warning == (w["figures"]["edge_warning"].get<bool>() ? 1 : 0));
      CHECK(g.px_per_deg == doctest::Approx(w["figures"]["px_per_deg"].get<double>()).epsilon(1e-9));
      CHECK(g.valid_fraction == doctest::Approx(w["figures"]["valid_fraction"].get<double>()).epsilon(1e-3));
      CHECK(g.azimuth_min_deg == doctest::Approx(w["figures"]["azimuth_range_deg"][0].get<double>()).epsilon(1e-9));
      CHECK(g.azimuth_max_deg == doctest::Approx(w["figures"]["azimuth_range_deg"][1].get<double>()).epsilon(1e-9));
      CHECK(g.elevation_min_deg ==
            doctest::Approx(w["figures"]["elevation_range_deg"][0].get<double>()).epsilon(1e-9));
      CHECK(g.elevation_max_deg ==
            doctest::Approx(w["figures"]["elevation_range_deg"][1].get<double>()).epsilon(1e-9));
      // the fold guard: where a lens model turns back (NaN: none) and whether the window goes past it
      if (w["figures"]["model_reach_deg"].is_null())
        CHECK(std::isnan(g.model_reach_deg));
      else
        CHECK(g.model_reach_deg == doctest::Approx(w["figures"]["model_reach_deg"].get<double>()).epsilon(1e-9));
      CHECK(g.past_model_reach == (w["figures"]["past_model_reach"].get<bool>() ? 1 : 0));
      CHECK(g.outline_points == w["outline_points"].get<size_t>());
      // the mask: its pixels in all and at the samples
      size_t needed = 0;
      REQUIRE(depz_calibration_view_mask(k, nullptr, 0, &needed) == DEPZ_OK);
      std::vector<uint8_t> mask(needed);
      REQUIRE(depz_calibration_view_mask(k, mask.data(), mask.size(), &needed) == DEPZ_OK);
      size_t count = 0;
      for (uint8_t m : mask) count += m != 0 ? 1 : 0;
      const double want_count = w["mask_count"].get<double>();
      CHECK(std::fabs(static_cast<double>(count) - want_count) <= 1e-3 * want_count + 1);
      size_t outline_floats = 0;
      REQUIRE(depz_calibration_view_outline(k, nullptr, 0, &outline_floats) == DEPZ_OK);
      CHECK(outline_floats == 2 * g.outline_points);
      std::vector<float> outline(outline_floats);
      REQUIRE(depz_calibration_view_outline(k, outline.data(), outline.size(), &outline_floats) == DEPZ_OK);
      for (size_t i = 0; i < w["outline_left_px"].size(); i++) {
        const json &p = w["outline_left_px"][i];
        for (size_t d = 0; d < 2; d++) {
          const float got = outline[2 * (8 * i) + d];
          if (p[d].is_null()) {
            CHECK(std::isnan(got));
          } else {
            const double want = p[d].get<double>();
            CHECK(std::fabs(got - want) <= 1e-5 * std::max(1.0, std::fabs(want)));  // float32
          }
        }
      }
      // rays, and back
      size_t i = 0;
      for (const json &row : w["rows"])
        for (const json &col : w["columns"]) {
          const double u = col.get<double>(), vv = row.get<double>();
          double ray[3];
          REQUIRE(depz_view_pixel_to_ray(&g, u, vv, ray) == DEPZ_OK);
          for (size_t d = 0; d < 3; d++) CHECK(std::fabs(ray[d] - w["rays"][i][d].get<double>()) <= 1e-9);
          double bu = 0, bv = 0;
          int32_t reached = -1;
          REQUIRE(depz_view_ray_to_pixel(&g, ray, &bu, &bv, &reached) == DEPZ_OK);
          const json &back = w["ray_to_pixel"][i];
          if (back[0].is_null()) {
            CHECK(reached == 0);
          } else {
            CHECK(reached == 1);
            CHECK(std::fabs(bu - back[0].get<double>()) <= 1e-9 * std::max(1.0, std::fabs(bu)) + 1e-9);
            CHECK(std::fabs(bv - back[1].get<double>()) <= 1e-9 * std::max(1.0, std::fabs(bv)) + 1e-9);
          }
          CHECK(mask[static_cast<size_t>(vv) * static_cast<size_t>(g.width) + static_cast<size_t>(u)] ==
                (w["mask"][i].get<bool>() ? 1 : 0));
          if (w.contains("disparity_to_depth"))
            for (const json &dd : w["disparity_to_depth"]) {
              double r = 0;
              REQUIRE(depz_view_disparity_to_range(&g, dd["disparity"].get<double>(), u, vv, &r) == DEPZ_OK);
              const json &want = dd["formula_range"][i];
              if (want.is_null())
                CHECK(std::isnan(r));
              else
                CHECK(std::fabs(r - want.get<double>()) <= 1e-9 * std::max(1.0, std::fabs(want.get<double>())));
            }
          i++;
        }
      depz_calibration_release(k);
    }
    depz_calibration_release(cal);
  }
}

namespace {

// A program's own source: side-by-side grey frames of eye_w x eye_h and one calibration.
struct OwnSource {
  int32_t eye_w = 320, eye_h = 180;
  bool stereo = true;
  std::vector<unsigned char> pixels;
  std::string calibration_json;
  bool given = false;
  int64_t frames = 0;
  std::atomic<int> opens{0}, closes{0};

  static depz_status calibration(void *u, depz_calibration **out) {
    auto *s = static_cast<OwnSource *>(u);
    *out = nullptr;
    if (s->given) return DEPZ_OK;
    s->given = true;
    return depz_calibration_from_json(s->calibration_json.c_str(), out);
  }

  depz_source *make(depz_context *ctx) {
    const int32_t w = stereo ? 2 * eye_w : eye_w;
    pixels.assign(static_cast<size_t>(w) * static_cast<size_t>(eye_h) * 3, 128);
    depz_source_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.user = this;
    vt.open = [](void *u, depz_source_info_t *info) {
      auto *s = static_cast<OwnSource *>(u);
      s->opens++;
      info->width = s->stereo ? 2 * s->eye_w : s->eye_w;
      info->height = s->eye_h;
      info->is_stereo = s->stereo ? 1 : 0;
      std::strcpy(info->name, "view test");
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.grab = [](void *u, int32_t, depz_image_t *img, int64_t *pts) {
      auto *s = static_cast<OwnSource *>(u);
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
      img->data = s->pixels.data();
      img->width = s->stereo ? 2 * s->eye_w : s->eye_w;
      img->height = s->eye_h;
      img->stride_bytes = img->width * 3;
      img->format = DEPZ_PIX_BGR8;
      *pts = s->frames++ * 33'000;
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.close = [](void *u) {
      static_cast<OwnSource *>(u)->closes++;
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.calibration = calibration;
    depz_source *s = nullptr;
    REQUIRE(depz_source_create_custom(ctx, &vt, &s) == DEPZ_OK);
    return s;
  }
};

// A stage that keeps the geometry it was prepared with.
struct GeometryStage {
  depz_stage_geometry_t g{};
  std::atomic<int> prepares{0}, warmups{0};
  depz_stage *make() {
    depz_stage_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.name = "geometry";
    vt.streams = DEPZ_STREAM_DEPTH;
    vt.user = this;
    vt.prepare = [](void *u, const depz_stage_geometry_t *geom) {
      auto *s = static_cast<GeometryStage *>(u);
      s->g = *geom;
      s->prepares++;
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.warmup = [](void *u) {
      static_cast<GeometryStage *>(u)->warmups++;
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.process = [](void *, depz_frame *) { return static_cast<depz_status>(DEPZ_OK); };
    depz_stage *st = nullptr;
    REQUIRE(depz_stage_create(&vt, &st) == DEPZ_OK);
    return st;
  }
};

depz_frame *next_frame(depz_pipeline *p) {
  for (int i = 0; i < 200; i++) {
    depz_frame *f = nullptr;
    if (depz_pipeline_get(p, 50, &f) == DEPZ_OK) return f;
  }
  FAIL("no frame");
  return nullptr;
}

// The view of the first frame made after now (frames in flight drained first).
depz_view_geometry_t frame_view_after(depz_pipeline *p, depz_status *status = nullptr) {
  depz_view_geometry_t g{};
  g.struct_size = sizeof g;
  for (int i = 0; i < 6; i++) depz_frame_release(next_frame(p));
  depz_frame *f = next_frame(p);
  const depz_status s = depz_frame_view(f, &g);
  if (status != nullptr) *status = s;
  else REQUIRE(s == DEPZ_OK);
  depz_frame_release(f);
  return g;
}

}  // namespace

TEST_CASE("view: a pipeline's view scope (Python: controls('view'), FramePacket.view)") {
  if (contracts_dir() == nullptr || !DEPZ_TEST_WITH_PRIVATE) return;
  const json wires = Wires().by_case;
  depz_context *ctx = nullptr;
  REQUIRE(depz_context_create(nullptr, &ctx) == DEPZ_OK);
  depz_recal_config_t rc;
  depz_recal_config_init(&rc);
  rc.mode = DEPZ_RECAL_OFF;
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.recalibration = &rc;

  SUBCASE("a pinhole calibration: no view scope, no frame view") {
    OwnSource src;
    src.calibration_json = wires.at("opencv8_stereo").dump();
    depz_source *s = src.make(ctx);
    depz_pipeline *p = nullptr;
    REQUIRE(depz_pipeline_create(s, nullptr, 0, &cfg, &p) == DEPZ_OK);
    size_t n = 0;
    CHECK(depz_controls_count(p, DEPZ_SCOPE_VIEW, nullptr, &n) == DEPZ_E_NOT_FOUND);
    CHECK(depz_control_set_number(p, DEPZ_SCOPE_VIEW, nullptr, "coverage", 0.5) == DEPZ_E_NOT_FOUND);
    REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
    depz_status st = DEPZ_OK;
    frame_view_after(p, &st);
    CHECK(st == DEPZ_E_UNAVAILABLE);
    depz_pipeline_stop(p);
    depz_pipeline_release(p);
    depz_source_release(s);
  }

  SUBCASE("a wide-angle stereo pair: the controls, a change rebuilds the maps, a refusal keeps the window") {
    OwnSource src;
    src.calibration_json = wires.at("kb4_stereo").dump();
    depz_source *s = src.make(ctx);
    GeometryStage gs;
    depz_stage *stage = gs.make();
    depz_pipeline *p = nullptr;
    REQUIRE(depz_pipeline_create(s, &stage, 1, &cfg, &p) == DEPZ_OK);
    size_t n = 0;
    REQUIRE(depz_controls_count(p, DEPZ_SCOPE_VIEW, nullptr, &n) == DEPZ_OK);
    CHECK(n == 4);
    depz_control_t c{};
    c.struct_size = sizeof c;
    REQUIRE(depz_control_get(p, DEPZ_SCOPE_VIEW, nullptr, "coverage", &c) == DEPZ_OK);
    CHECK(c.value == 1.0);
    REQUIRE(depz_control_get(p, DEPZ_SCOPE_VIEW, nullptr, "projection", &c) == DEPZ_OK);
    CHECK(std::string(c.value_text) == "auto");
    REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
    depz_view_geometry_t g = frame_view_after(p);
    CHECK(g.projection == DEPZ_VIEW_SPHERE);  // the whole field of a fisheye pair
    CHECK(g.coverage == 1.0);
    CHECK(gs.g.has_layout == 1);
    CHECK(gs.g.layout_is_view == 1);
    CHECK(std::isnan(gs.g.fx));
    CHECK(gs.g.px_per_rad_x == doctest::Approx(1.0 / g.pitch));
    CHECK(gs.g.px_per_rad_y == gs.g.px_per_rad_x);
    depz_pipeline_info_t info{};
    info.struct_size = sizeof info;
    REQUIRE(depz_pipeline_info(p, &info) == DEPZ_OK);
    CHECK(std::isnan(info.canvas_intrinsics_fx));

    // a plane, narrower, turned: the frames' window follows; the stages get its focal length
    char refused[64] = {};
    REQUIRE(depz_controls_set_many_json(p, DEPZ_SCOPE_VIEW, nullptr,
                                        R"({"coverage": 0.25, "azimuth_deg": 20, "projection": "plane"})", refused,
                                        sizeof refused, &n) == DEPZ_OK);
    CHECK(std::string(refused) == "[]");
    g = frame_view_after(p);
    CHECK(g.projection == DEPZ_VIEW_PLANE);
    CHECK(g.coverage == 0.25);
    CHECK(g.azimuth_deg == doctest::Approx(20.0));
    CHECK(g.depth_kind == DEPZ_VIEW_DEPTH_Z);
    CHECK(std::isfinite(gs.g.fx));
    CHECK(std::isnan(gs.g.px_per_rad_x));
    REQUIRE(depz_pipeline_info(p, &info) == DEPZ_OK);
    CHECK(std::isnan(info.canvas_intrinsics_fx));  // a view window's images: no camera-frame projection

    // a bool is 0 / 1, as in every scope
    REQUIRE(depz_controls_set_many_json(p, DEPZ_SCOPE_VIEW, nullptr, R"({"coverage": true})", refused, sizeof refused,
                                        &n) == DEPZ_OK);
    CHECK(std::string(refused) == "[]");
    REQUIRE(depz_control_get(p, DEPZ_SCOPE_VIEW, nullptr, "coverage", &c) == DEPZ_OK);
    CHECK(c.value == 1.0);

    // a stereographic window on a stereo pair: refused, the window in force stays
    CHECK(depz_control_set_text(p, DEPZ_SCOPE_VIEW, nullptr, "projection", "stereographic") ==
          DEPZ_E_INVALID_ARGUMENT);
    REQUIRE(depz_control_get(p, DEPZ_SCOPE_VIEW, nullptr, "projection", &c) == DEPZ_OK);
    CHECK(std::string(c.value_text) == "plane");
    g = frame_view_after(p);
    CHECK(g.projection == DEPZ_VIEW_PLANE);
    // a word that is no projection: refused by the control itself
    CHECK(depz_control_set_text(p, DEPZ_SCOPE_VIEW, nullptr, "projection", "fisheye") == DEPZ_E_INVALID_ARGUMENT);

    // the frame's mask and outline
    depz_frame *f = next_frame(p);
    size_t needed = 0;
    REQUIRE(depz_frame_view_mask(f, nullptr, 0, &needed) == DEPZ_OK);
    CHECK(needed == static_cast<size_t>(g.width) * static_cast<size_t>(g.height));
    std::vector<uint8_t> mask(needed);
    size_t again = 0;
    CHECK(depz_frame_view_mask(f, mask.data(), needed - 1, &again) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(again == needed);
    REQUIRE(depz_frame_view_mask(f, mask.data(), needed, &again) == DEPZ_OK);
    REQUIRE(depz_frame_view_outline(f, nullptr, 0, &needed) == DEPZ_OK);
    CHECK(needed == 2 * g.outline_points);
    depz_frame_release(f);

    // reset: the default window again
    CHECK(depz_controls_reset(p, DEPZ_SCOPE_VIEW, nullptr, refused, sizeof refused, &n) == DEPZ_OK);
    CHECK(std::string(refused) == "[]");
    g = frame_view_after(p);
    CHECK(g.projection == DEPZ_VIEW_SPHERE);
    CHECK(g.coverage == 1.0);
    depz_pipeline_stop(p);
    depz_pipeline_release(p);
    depz_stage_release(stage);
    depz_source_release(s);
  }

  SUBCASE("turning the window keeps the frames coming; calls from several threads: the latest wins") {
    // Python: tests/test_view_change_flow.py - the maps of a new window are built on the
    // caller's thread, the worker puts them in place between two frames
    OwnSource src;
    src.calibration_json = wires.at("kb4_stereo").dump();
    depz_source *s = src.make(ctx);
    GeometryStage gs;
    depz_stage *stage = gs.make();
    depz_pipeline *p = nullptr;
    REQUIRE(depz_pipeline_create(s, &stage, 1, &cfg, &p) == DEPZ_OK);
    REQUIRE(depz_control_set_number(p, DEPZ_SCOPE_VIEW, nullptr, "coverage", 0.5) == DEPZ_OK);
    REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
    std::atomic<bool> stop{false};
    std::atomic<int64_t> frames{0};
    std::thread reader([&] {
      while (!stop) {
        depz_frame *f = nullptr;
        if (depz_pipeline_get(p, 50, &f) == DEPZ_OK) {
          frames++;
          depz_frame_release(f);
        }
      }
    });
    auto rate = [&](double seconds) {
      const int64_t a = frames.load();
      std::this_thread::sleep_for(std::chrono::duration<double>(seconds));
      return static_cast<double>(frames.load() - a) / seconds;
    };
    const double before = rate(0.5);
    // a drag: a new direction every 5 ms for half a second, the frames counted meanwhile
    const int64_t at_drag = frames.load();
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 0; i < 100; i++) {
      char refused[64] = {};
      size_t n = 0;
      const std::string v = "{\"azimuth_deg\": " + std::to_string(-20.0 + 0.4 * i) + ", \"elevation_deg\": " +
                            std::to_string(0.1 * i) + "}";
      REQUIRE(depz_controls_set_many_json(p, DEPZ_SCOPE_VIEW, nullptr, v.c_str(), refused, sizeof refused, &n) ==
              DEPZ_OK);
      CHECK(std::string(refused) == "[]");
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    const double dragged = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    const double during = static_cast<double>(frames.load() - at_drag) / dragged;
    INFO("frames per second: " << before << " before, " << during << " while turning");
    CHECK(during >= 0.5 * before);
    // several threads at once, then the last call: its window
    std::vector<std::thread> callers;
    for (int k = 0; k < 4; k++)
      callers.emplace_back([&, k] {
        for (int i = 0; i < 20; i++)
          CHECK(depz_control_set_number(p, DEPZ_SCOPE_VIEW, nullptr, "azimuth_deg", 5.0 * k + 0.1 * i) == DEPZ_OK);
      });
    for (auto &t : callers) t.join();
    REQUIRE(depz_control_set_number(p, DEPZ_SCOPE_VIEW, nullptr, "azimuth_deg", 33.0) == DEPZ_OK);
    stop = true;
    reader.join();
    const depz_view_geometry_t g = frame_view_after(p);
    CHECK(g.azimuth_deg == doctest::Approx(33.0));
    depz_control_t c{};
    c.struct_size = sizeof c;
    REQUIRE(depz_control_get(p, DEPZ_SCOPE_VIEW, nullptr, "azimuth_deg", &c) == DEPZ_OK);
    CHECK(c.value == doctest::Approx(33.0));
    // not one of these windows opened the source or warmed the stage up again (Python:
    // test_view_window.py); the stage was told of the new geometry
    CHECK(gs.warmups == 1);
    CHECK(gs.prepares > 1);
    CHECK(src.opens == 1);
    CHECK(src.closes == 0);
    depz_pipeline_stop(p);
    CHECK(src.closes == 1);
    depz_pipeline_release(p);
    depz_stage_release(stage);
    depz_source_release(s);
  }

  SUBCASE("C-FFS runs on a sphere window wider than 120 degrees: the window limit is advisory, never a refusal") {
    OwnSource src;
    src.calibration_json = wires.at("kb4_stereo").dump();
    depz_source *s = src.make(ctx);
    // a program's own model that goes by the catalog's slug (what the check goes by); it gives a flat depth
    depz_model_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.slug = "c-fast-foundationstereo";
    vt.outputs_depth = 1;
    vt.infer = [](void *, const depz_image_t *, const depz_image_t *, float *out, int32_t stride) {
      (void)out;
      (void)stride;
      return static_cast<depz_status>(DEPZ_OK);
    };
    depz_inference *inf = nullptr;
    REQUIRE(depz_inference_create_custom(ctx, &vt, &inf) == DEPZ_OK);
    depz_stage *stage = nullptr;
    REQUIRE(depz_depth_stage_create(inf, &stage) == DEPZ_OK);
    depz_inference_release(inf);
    depz_pipeline *p = nullptr;
    REQUIRE(depz_pipeline_create(s, &stage, 1, &cfg, &p) == DEPZ_OK);
    REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
    // the default window: the whole field of the fisheye pair, a sphere wider than 120 degrees (compat.json
    // window_limits only warns: model_support(window=)'s warning, the viewer's mark); frames come, with depth
    const depz_view_geometry_t g = frame_view_after(p);
    CHECK(g.projection == DEPZ_VIEW_SPHERE);
    CHECK(g.h_fov_deg > 120.0);
    depz_frame *f = next_frame(p);
    depz_image_t depth{};
    depth.struct_size = sizeof depth;
    CHECK(depz_frame_image(f, DEPZ_IMAGE_DEPTH, &depth) == DEPZ_OK);
    depz_frame_release(f);
    depz_error_t err{};
    err.struct_size = sizeof err;
    REQUIRE(depz_pipeline_last_error(p, &err) == DEPZ_OK);
    CHECK(err.code == DEPZ_OK);
    depz_pipeline_stop(p);
    depz_pipeline_release(p);
    depz_stage_release(stage);
    depz_source_release(s);
  }

  SUBCASE("a wide-angle mono camera: a sphere is refused, disparity_to_range unavailable") {
    OwnSource src;
    src.stereo = false;
    src.calibration_json = wires.at("kb4_mono").dump();
    depz_source *s = src.make(ctx);
    depz_pipeline *p = nullptr;
    REQUIRE(depz_pipeline_create(s, nullptr, 0, &cfg, &p) == DEPZ_OK);
    REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
    depz_view_geometry_t g = frame_view_after(p);
    CHECK(g.projection == DEPZ_VIEW_STEREOGRAPHIC);
    CHECK(g.is_stereo == 0);
    CHECK(std::isnan(g.edge_accuracy));
    CHECK(std::isnan(g.baseline_m));
    double r = 0;
    CHECK(depz_view_disparity_to_range(&g, 3.0, 10, 10, &r) == DEPZ_E_UNAVAILABLE);
    CHECK(depz_control_set_text(p, DEPZ_SCOPE_VIEW, nullptr, "projection", "sphere") == DEPZ_E_INVALID_ARGUMENT);
    g = frame_view_after(p);
    CHECK(g.projection == DEPZ_VIEW_STEREOGRAPHIC);
    depz_pipeline_stop(p);
    depz_pipeline_release(p);
    depz_source_release(s);
  }
  depz_context_release(ctx);
}

// The reference logs it when the calibration is made (calibration/wide_angle.py, opencv_basic.py);
// here the pipeline does at its start: contracts/sdk/log_events.json lens-model-folds, distortion-folds.
TEST_CASE("a lens model that turns back inside the image is logged once at the start, as the reference logs it") {
  if (contracts_dir() == nullptr || !DEPZ_TEST_WITH_PRIVATE) return;
  struct Got {
    std::mutex mu;
    std::vector<std::tuple<std::string, int, std::string>> folds;  // (logger, level, message)
    static void handler(void *user, depz_log_level level, const char *logger, const char *msg) {
      auto *g = static_cast<Got *>(user);
      std::lock_guard<std::mutex> lock(g->mu);
      if (std::string(msg).find("turns back inside the image") != std::string::npos)
        g->folds.emplace_back(logger, static_cast<int>(level), msg);
    }
  };
  const auto case_of = [](const std::string &file, const char *list, const std::string &name) {
    const json doc = load(file);
    for (const json &c : doc.at(list))
      if (c.at("case") == name) return c;
    FAIL("no such case");
    return json();
  };
  const auto folds_of = [](const std::string &wire, int32_t w, int32_t h, bool stereo) {
    Got got;
    depz_config_t cfg;
    depz_config_init(&cfg);
    cfg.log = Got::handler;
    cfg.log_user = &got;
    cfg.log_level = DEPZ_LOG_INFO;
    depz_context *ctx = nullptr;
    REQUIRE(depz_context_create(&cfg, &ctx) == DEPZ_OK);
    OwnSource src;
    src.eye_w = w;
    src.eye_h = h;
    src.stereo = stereo;
    src.calibration_json = wire;
    depz_source *s = src.make(ctx);
    depz_pipeline *p = nullptr;
    REQUIRE(depz_pipeline_create(s, nullptr, 0, nullptr, &p) == DEPZ_OK);
    REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
    depz_frame_release(next_frame(p));
    depz_pipeline_stop(p);
    depz_pipeline_release(p);
    depz_source_release(s);
    depz_context_release(ctx);
    return got.folds;
  };
  const auto percent = [](const json &c) {
    char b[16];
    std::snprintf(b, sizeof b, "(at %.0f %%", 100.0 * c.at("distortion_reach").get<double>());
    return std::string(b);
  };
  SUBCASE("a splined pair: info") {
    const json c = case_of("view/view_vectors.json", "cases", "splined_bent_stereo");
    const auto folds = folds_of(c.at("wire").dump(), 480, 270, true);
    REQUIRE(folds.size() == 1);
    CHECK(std::get<0>(folds[0]) == "depz_camera_sdk.calibration.wide_angle");
    CHECK(std::get<1>(folds[0]) == DEPZ_LOG_INFO);
    CHECK(std::get<2>(folds[0]).find(percent(c)) != std::string::npos);
  }
  SUBCASE("an OpenCV pair: a warning") {
    const json c = case_of("rectification/rectification_vectors.json", "pinhole_stereo", "opencv5_folding_stereo");
    const auto folds = folds_of(c.at("wire").dump(), 640, 360, true);
    REQUIRE(folds.size() == 1);
    CHECK(std::get<0>(folds[0]) == "depz_camera_sdk.calibration.opencv_basic");
    CHECK(std::get<1>(folds[0]) == DEPZ_LOG_WARNING);
    CHECK(std::get<2>(folds[0]).find(percent(c)) != std::string::npos);
  }
  SUBCASE("a lens that does not turn back: nothing") {
    CHECK(folds_of(Wires().by_case.at("splined_stereo").dump(), 480, 270, true).empty());
  }
}
