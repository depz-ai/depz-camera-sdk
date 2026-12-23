// SPDX-License-Identifier: Apache-2.0
//
// The calibration-api family (contracts/calibration/api_vectors.json, made by
// tools/native/make_calibration_api_vectors.py): the C ABI's camera catalog
// (depz_camera_model_*) and calibration calls (depz_calibration_from_json, _info,
// _to_json, _rescaled, the controls, the canvas, rectify, depth, points) against
// the reference, through the public header only. The calibrations are those of
// calibration/sdk_json_vectors.json (by case). Reading a calibration is closed: a
// build without the closed part runs the catalog and skips the calibrations.
//
// The family frame-calibration (contracts/sdk/frame_calibration_vectors.json, made by
// tools/native/make_frame_calibration_vectors.py) is here too: depz_frame_calibration (Python:
// FramePacket.calibration) of each frame of a replay whose calibration changes, against what the
// reference's packets carry, and the snapshot (a control of the pipeline's calibration moves the
// active calibration, not the frames').
#include <depz/depz.h>

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include "parity.hpp"
#include "sha256.hpp"

namespace depz::parity {

namespace {

std::string status_name(depz_status s) { return depz_status_name(s); }

// ---- the catalog -------------------------------------------------------------------

json model_json(const depz_camera_model_t &m) {
  json former = json::array();
  for (int32_t i = 0; i < m.former_sku_count; i++) {
    char buf[256];
    size_t needed = 0;
    if (depz_camera_model_former_sku(m.id, static_cast<size_t>(i), buf, sizeof buf, &needed) == DEPZ_OK)
      former.push_back(std::string(buf));
    else
      former.push_back(nullptr);
  }
  return {{"id", m.id},
          {"sku", m.sku},
          {"former_skus", former},
          {"serial_prefix", m.serial_prefix},
          {"camera_family", m.camera_family},
          {"firmware_image", m.firmware_image},
          {"usb_pid", m.usb_pid},
          {"eye_rotations_deg", {m.eye_rotations_deg[0], m.eye_rotations_deg[1]}},
          {"eyes_swapped", m.eyes_swapped != 0},
          {"mono", m.mono != 0},
          {"lens_class", m.lens_class},
          {"baseline_m", std::isnan(m.baseline_m) ? json(nullptr) : json(m.baseline_m)},
          {"name", m.name},
          {"short_name", m.short_name}};
}

void run_camera_models_api(const json &doc, Result &r) {
  const json &models = doc.at("models");
  for (const json &l : doc.at("lookups")) {
    const std::string by = l.at("by"), key = l.at("key");
    Check c(r, "camera_model_of_" + by + "(" + key + ")");
    depz_camera_model_t m{};
    m.struct_size = sizeof m;
    const depz_status s = by == "serial" ? depz_camera_model_of_serial(key.c_str(), &m)
                          : by == "pid"  ? depz_camera_model_of_pid(key.c_str(), &m)
                                         : depz_camera_model_of_sku(key.c_str(), &m);
    if (l.at("id").is_null()) {
      c.equal("status", status_name(s), std::string("not_found"));
      continue;
    }
    if (!c.equal("status", status_name(s), std::string("ok"))) continue;
    const json want = models.at(l.at("id").get<std::string>());
    const json got = model_json(m);
    c.truth("record " + got.dump() + " != " + want.dump(), got == want);
  }
}

// ---- calibrations --------------------------------------------------------------------

struct Cal {
  depz_calibration *p = nullptr;
  Cal() = default;
  explicit Cal(depz_calibration *c) : p(c) {}
  Cal(const Cal &) = delete;
  Cal &operator=(const Cal &) = delete;
  Cal(Cal &&o) noexcept : p(o.p) { o.p = nullptr; }
  Cal &operator=(Cal &&o) noexcept {
    std::swap(p, o.p);
    return *this;
  }
  ~Cal() { depz_calibration_release(p); }
};

std::string to_json(const depz_calibration *c) {
  size_t needed = 0;
  depz_calibration_to_json(c, nullptr, 0, &needed);
  std::string buf(needed, '\0');
  if (depz_calibration_to_json(c, buf.data(), buf.size(), &needed) != DEPZ_OK) return "null";
  return buf.c_str();
}

depz_calibration_info_t info_of(const depz_calibration *c) {
  depz_calibration_info_t v{};
  v.struct_size = sizeof v;
  depz_calibration_info(c, &v);
  return v;
}

// Two JSON documents alike: the same structure, strings and integers equal, numbers within tol.
bool same_json(Check &c, const std::string &what, const json &got, const json &want, double tol) {
  if (want.is_number() && got.is_number()) {
    if (want.is_number_integer() && got.is_number_integer()) return c.equal(what, got.get<int64_t>(), want.get<int64_t>());
    return c.close(what, got.get<double>(), want.get<double>(), tol, true, "json numbers");
  }
  if (want.is_object()) {
    if (!got.is_object() || got.size() != want.size()) return c.fail(what + ": " + got.dump() + " != " + want.dump());
    bool ok = true;
    for (auto it = want.begin(); it != want.end(); ++it) {
      if (!got.contains(it.key())) return c.fail(what + ": no key " + it.key());
      ok = same_json(c, what + "." + it.key(), got.at(it.key()), it.value(), tol) && ok;
    }
    return ok;
  }
  if (want.is_array()) {
    if (!got.is_array() || got.size() != want.size()) return c.fail(what + ": " + got.dump() + " != " + want.dump());
    bool ok = true;
    for (size_t i = 0; i < want.size(); i++)
      ok = same_json(c, what + "[" + std::to_string(i) + "]", got[i], want[i], tol) && ok;
    return ok;
  }
  return c.truth(what + ": " + got.dump() + " != " + want.dump(), got == want);
}

void check_info(Check &c, const std::string &what, const depz_calibration *cal, const json &want, double tol) {
  const depz_calibration_info_t i = info_of(cal);
  c.equal(what + " lens_model", std::string(i.lens_model), want.at("lens_model").get<std::string>());
  c.equal(what + " is_stereo", i.is_stereo != 0, want.at("is_stereo").get<bool>());
  c.equal(what + " image_width", i.image_width, want.at("image_size")[0].get<int32_t>());
  c.equal(what + " image_height", i.image_height, want.at("image_size")[1].get<int32_t>());
  if (want.at("is_stereo").get<bool>())
    c.close(what + " baseline_m", i.baseline_m, want.at("baseline_m").get<double>(), tol, true, "baseline_m");
  else  // the reference's 0.0, exactly
    c.equal(what + " baseline_m of a mono calibration", i.baseline_m, want.at("baseline_m").get<double>());
  c.close(what + " focal_native_px", i.focal_native_px, want.at("focal_native_px").get<double>(), tol, true,
          "focal_native_px");
  // Python range_factor_m(): the C ABI's depz_calibration_info_t.range_factor_m, NaN for None
  const double rf = i.range_factor_m;
  if (want.at("range_factor_m").is_null())
    c.truth(what + " range_factor_m is none (NaN)", std::isnan(rf));
  else
    c.close(what + " range_factor_m", rf, want.at("range_factor_m").get<double>(), tol, true, "range_factor_m");
}

// depz_calibration_eye_rectification of both eyes, and of an eye that is neither (the value 7), against
// Calibration.eye_rectification: the numbers or the refusal, the lens checked before the eye.
void check_eyes(Check &c, const depz_calibration *cal, const json &want, double tol) {
  using Named = std::pair<const char *, depz_eye>;
  for (const auto &[name, eye] : {Named{"left", DEPZ_EYE_LEFT}, Named{"right", DEPZ_EYE_RIGHT}, Named{"neither", 7}}) {
    const json &w = want.at(name);
    depz_eye_rectification_t e{};
    e.struct_size = sizeof e;
    const depz_status s = depz_calibration_eye_rectification(cal, eye, &e);
    const std::string what = std::string("eye_rectification ") + name;
    if (w.contains("refused")) {
      c.equal(what + " refused", status_name(s), w.at("refused").get<std::string>());
      continue;
    }
    if (!c.equal(what + " status", status_name(s), std::string("ok"))) continue;
    const json got = {{"width", e.width}, {"height", e.height}, {"K", std::vector<double>(e.K, e.K + 9)},
                      {"D", std::vector<double>(e.D, e.D + 8)}, {"R", std::vector<double>(e.R, e.R + 9)},
                      {"P", std::vector<double>(e.P, e.P + 12)}};
    same_json(c, what, got, w, tol);
  }
}

// The control's value as the reference writes it: a number or a word.
json control_value(const depz_control_t &v) {
  if (v.is_text) return std::string(v.value_text);
  return v.value;
}

bool find_control(const depz_calibration *cal, const std::string &name, depz_control_t &out) {
  size_t n = 0;
  if (depz_calibration_control_count(cal, &n) != DEPZ_OK) return false;
  for (size_t i = 0; i < n; i++) {
    out = depz_control_t{};
    out.struct_size = sizeof out;
    if (depz_calibration_control_at(cal, i, &out) == DEPZ_OK && name == out.name) return true;
  }
  return false;
}

void check_controls(Check &c, const depz_calibration *cal, const json &want, double tol) {
  size_t n = 0;
  if (!c.equal("control_count status", status_name(depz_calibration_control_count(cal, &n)), std::string("ok")))
    return;
  if (!c.equal("control count", n, want.size())) return;
  for (size_t i = 0; i < n; i++) {
    const json &w = want[i];
    depz_control_t v{};
    v.struct_size = sizeof v;
    if (!c.equal("control_at status", status_name(depz_calibration_control_at(cal, i, &v)), std::string("ok")))
      continue;
    const std::string name = w.at("name");
    c.equal("control name", std::string(v.name), name);
    c.equal(name + " label", std::string(v.label), w.at("label").get<std::string>());
    c.equal(name + " unit", std::string(v.unit), w.at("unit").get<std::string>());
    c.equal(name + " writable", v.writable, 1);
    // the reference's None: a control without a value or a default says so (has_* 0), every
    // other has its flag set
    c.equal(name + " has_value", v.has_value, w.at("value").is_null() ? 0 : 1);
    c.equal(name + " has_default", v.has_default, w.at("default").is_null() ? 0 : 1);
    if (w.at("type") == "enum") {
      c.equal(name + " type", v.type, int32_t{DEPZ_CONTROL_ENUM});
      c.equal(name + " is_text", v.is_text, 1);
      c.equal(name + " value", std::string(v.value_text), w.at("value").get<std::string>());
      c.equal(name + " default", std::string(v.default_text), w.at("default").get<std::string>());
      const json &members = w.at("enum_values");
      if (!c.equal(name + " enum_count", static_cast<size_t>(v.enum_count), members.size())) continue;
      for (size_t k = 0; k < members.size(); k++) {
        depz_enum_member_t m{};
        m.struct_size = sizeof m;
        c.equal(name + " member status", status_name(depz_calibration_control_enum_member(cal, v.name, k, &m)),
                std::string("ok"));
        c.equal(name + " member", std::string(m.value_text), members[k].get<std::string>());
      }
    } else {
      c.equal(name + " type", v.type, int32_t{DEPZ_CONTROL_FLOAT});
      c.equal(name + " is_text", v.is_text, 0);
      c.close(name + " min", v.min, w.at("min").get<double>(), 0.0);
      c.close(name + " max", v.max, w.at("max").get<double>(), 0.0);
      c.close(name + " step", v.step, w.at("step").get<double>(), 0.0);
      c.close(name + " default", v.default_value, w.at("default").get<double>(), 0.0);
      c.close(name + " value", v.value, w.at("value").get<double>(), tol, true, "control values");
    }
  }
}

depz_status with_control(const depz_calibration *cal, const std::string &name, const json &value, Cal &out) {
  depz_calibration *p = nullptr;
  const depz_status s = value.is_string()
                            ? depz_calibration_with_control_text(cal, name.c_str(), value.get<std::string>().c_str(), &p)
                            : depz_calibration_with_control_number(cal, name.c_str(), value.get<double>(), &p);
  out = Cal(p);
  return s;
}

depz_eye eye_of(const std::string &e) { return e == "right" ? DEPZ_EYE_RIGHT : DEPZ_EYE_LEFT; }

std::vector<unsigned char> synthetic_eye(int32_t w, int32_t h, int eye) {
  std::vector<unsigned char> img(static_cast<size_t>(w) * h * 3);
  for (int64_t y = 0; y < h; y++)
    for (int64_t x = 0; x < w; x++)
      for (int64_t ch = 0; ch < 3; ch++)
        img[(static_cast<size_t>(y) * w + x) * 3 + ch] =
            static_cast<unsigned char>(((x * 37) ^ (y * 59) ^ (ch * 91) ^ (eye * 23)) & 255);
  return img;
}

// The C ABI's number of a projection's word (DEPZ_VIEW_*; "auto" 0).
int32_t view_projection_number(const std::string &word) {
  if (word == "plane") return DEPZ_VIEW_PLANE;
  if (word == "cylinder") return DEPZ_VIEW_CYLINDER;
  if (word == "sphere") return DEPZ_VIEW_SPHERE;
  if (word == "stereographic") return DEPZ_VIEW_STEREOGRAPHIC;
  return DEPZ_VIEW_AUTO;
}

void check_canvas(Result &r, const std::string &where, const depz_calibration *base, const json &v, double tol,
                  double tol32) {
  Check c(r, where);
  const json &o = v.at("options");
  Cal cal;
  depz_status s = DEPZ_OK;
  {
    depz_calibration *p = nullptr;
    depz_calibration_rescaled(base, info_of(base).image_width, info_of(base).image_height, &p);  // a copy
    cal = Cal(p);
  }
  for (const char *name : {"canvas_fit_mode"}) {
    if (s != DEPZ_OK || !o.contains(name)) continue;
    Cal next;
    s = with_control(cal.p, name, o.at(name), next);
    cal = std::move(next);
  }
  if (o.contains("controls"))  // a control's effect on the rectification
    for (const json &nv : o.at("controls")) {
      if (s != DEPZ_OK) break;
      Cal next;
      s = with_control(cal.p, nv.at(0).get<std::string>(), nv.at(1), next);
      cal = std::move(next);
    }
  Cal canvas;
  if (s == DEPZ_OK) {
    depz_canvas_options_t opt;
    depz_canvas_options_init(&opt);
    opt.canvas_width = o.at("canvas")[0];
    opt.canvas_height = o.at("canvas")[1];
    if (o.contains("eye_size")) {
      opt.eye_width = o.at("eye_size")[0];
      opt.eye_height = o.at("eye_size")[1];
    }
    depz_roi_t roi{};
    if (o.contains("roi") && !o.at("roi").is_null()) {
      const json &j = o.at("roi");
      roi.struct_size = sizeof roi;
      roi.x = j.at("x");
      roi.y = j.at("y");
      roi.w = j.at("w");
      roi.h = j.at("h");
      roi.frame_width = j.at("frame_width");
      opt.roi = &roi;
    }
    opt.right_shift_px = o.value("right_shift_px", 0);
    if (o.contains("eye")) opt.eye = eye_of(o.at("eye"));
    if (o.contains("view")) {  // the view window of a wide-angle calibration (base/view.h)
      const json &q = o.at("view");
      opt.view_set = 1;
      opt.view_projection = view_projection_number(q.value("projection", std::string("auto")));
      opt.view_coverage = q.value("coverage", 1.0);
      opt.view_azimuth_deg = q.value("azimuth_deg", 0.0);
      opt.view_elevation_deg = q.value("elevation_deg", 0.0);
    }
    depz_calibration *p = nullptr;
    s = depz_calibration_with_canvas(cal.p, &opt, &p);
    canvas = Cal(p);
  }
  if (v.contains("refused")) {
    c.equal("refused", status_name(s), v.at("refused").get<std::string>());
    return;
  }
  if (!c.equal("with_canvas", status_name(s), std::string("ok"))) return;
  const depz_calibration *k = canvas.p;
  depz_canvas_layout_t l{};
  l.struct_size = sizeof l;
  if (!c.equal("canvas_layout", status_name(depz_calibration_canvas_layout(k, &l)), std::string("ok"))) return;
  const json &wl = v.at("layout");
  c.close("layout scale", l.scale, wl.at("scale").get<double>(), tol, true, "layout");
  const std::pair<const char *, int32_t> ints[] = {
      {"valid_w", l.valid_w}, {"valid_h", l.valid_h}, {"pad_x", l.pad_x},     {"pad_y", l.pad_y},
      {"eye_w", l.eye_w},     {"eye_h", l.eye_h},     {"frame_x", l.frame_x}, {"frame_y", l.frame_y},
      {"frame_w", l.frame_w}, {"frame_h", l.frame_h}, {"right_shift_px", l.right_shift_px}};
  for (const auto &[name, got] : ints) c.equal(std::string("layout ") + name, got, wl.at(name).get<int32_t>());
  c.equal("layout eye", l.eye, eye_of(wl.at("eye")));
  const int32_t W = o.at("canvas")[0], H = o.at("canvas")[1];
  c.equal("canvas_width", l.canvas_width, W);
  c.equal("canvas_height", l.canvas_height, H);
  c.equal("border replicate", l.is_border_replicate != 0, v.at("border_replicate").get<bool>());
  c.equal("view", l.is_view != 0, v.contains("view"));
  if (v.contains("view")) {
    const json &wv = v.at("view");
    depz_view_geometry_t g{};
    g.struct_size = sizeof g;
    if (c.equal("calibration_view", status_name(depz_calibration_view(k, &g)), std::string("ok"))) {
      c.equal("view projection", g.projection, view_projection_number(wv.at("projection").get<std::string>()));
      c.equal("view stereo", g.is_stereo != 0, wv.at("stereo").get<bool>());
      c.equal("view width", g.width, wv.at("width").get<int32_t>());
      c.equal("view height", g.height, wv.at("height").get<int32_t>());
      // the whole window and the images' place in it (a region's; else the canvas, 0, 0)
      c.equal("view frame_width", g.frame_width, wv.at("frame_width").get<int32_t>());
      c.equal("view frame_height", g.frame_height, wv.at("frame_height").get<int32_t>());
      c.equal("view x0", g.x0, wv.at("x0").get<int32_t>());
      c.equal("view y0", g.y0, wv.at("y0").get<int32_t>());
      for (const auto &[name, got] : {std::pair<const char *, double>{"theta0", g.theta0}, {"phi0", g.phi0},
                                      {"pitch", g.pitch}, {"coverage", g.coverage}, {"h_rad", g.h_rad},
                                      {"v_rad", g.v_rad}})
        c.close(std::string("view ") + name, got, wv.at(name).get<double>(), tol, true, "view");
    }
  } else {
    depz_view_geometry_t g{};
    g.struct_size = sizeof g;
    c.equal("no view window", status_name(depz_calibration_view(k, &g)), std::string("unavailable"));
  }
  c.close("focal_canvas_px", info_of(k).focal_canvas_px, v.at("focal_canvas_px").get<double>(), tol, true,
          "focal_canvas_px");
  const bool stereo = info_of(k).is_stereo != 0;
  double P[12];
  if (v.at("projection").is_null()) {
    c.equal("no projection", status_name(depz_calibration_canvas_projection(k, DEPZ_EYE_DEFAULT, P)),
            std::string("unavailable"));
  } else {
    const json &wp = v.at("projection");
    for (const auto &[key, eye] : {std::pair<const char *, depz_eye>{"left", DEPZ_EYE_LEFT},
                                   {"right", DEPZ_EYE_RIGHT}, {"eye", DEPZ_EYE_DEFAULT}}) {
      const depz_status ps = depz_calibration_canvas_projection(k, eye, P);
      if (wp.at(key).is_null()) {
        c.truth(std::string("projection ") + key + " refused", ps != DEPZ_OK);
        continue;
      }
      if (c.equal(std::string("projection ") + key, status_name(ps), std::string("ok")))
        close_all(c, std::string("P_") + key, P, wp.at(key), tol, true, "projection");
    }
  }
  const json &us = v.at("columns"), &vs = v.at("rows");
  const size_t n = static_cast<size_t>(W) * H;
  const auto info = info_of(k);
  for (const auto &[side, eye] : {std::pair<std::string, depz_eye>{"left", DEPZ_EYE_LEFT}, {"right", DEPZ_EYE_RIGHT}}) {
    if (!v.contains("fixed_" + side)) {
      std::vector<int16_t> xy(2 * n);
      std::vector<uint16_t> idx(n);
      if (!stereo)
        c.equal("no right map", status_name(depz_calibration_canvas_map(k, eye, xy.data(), idx.data(), n)),
                std::string("invalid_argument"));
      continue;
    }
    std::vector<int16_t> xy(2 * n);
    std::vector<uint16_t> idx(n);
    if (!c.equal("canvas_map " + side, status_name(depz_calibration_canvas_map(k, eye, xy.data(), idx.data(), n)),
                 std::string("ok")))
      continue;
    const json &fx = v.at("fixed_" + side);
    size_t j = 0;
    for (const json &row : vs)
      for (const json &col : us) {
        const size_t p = static_cast<size_t>(row.get<int>()) * W + col.get<int>();
        const json &f = fx[j++];
        const double gx = xy[2 * p] + (idx[p] & 31) / 32.0, gy = xy[2 * p + 1] + (idx[p] >> 5) / 32.0;
        const double wx = f[0].get<int>() + (f[2].get<int>() & 31) / 32.0;
        const double wy = f[1].get<int>() + (f[2].get<int>() >> 5) / 32.0;
        const std::string at = side + " map (" + col.dump() + ", " + row.dump() + ")";
        c.close(at + " x", gx, wx, 1.0 / 32 + 1e-9, false, "map px");
        c.close(at + " y", gy, wy, 1.0 / 32 + 1e-9, false, "map px");
      }
    // the rectified synthetic eye
    const auto raw = synthetic_eye(info.image_width, info.image_height, eye == DEPZ_EYE_RIGHT ? 1 : 0);
    depz_image_t img{};
    img.struct_size = sizeof img;
    img.data = raw.data();
    img.width = info.image_width;
    img.height = info.image_height;
    img.stride_bytes = 3 * info.image_width;
    img.format = DEPZ_PIX_BGR8;
    std::vector<unsigned char> out(n * 3);
    if (!c.equal("rectify " + side, status_name(depz_calibration_rectify(k, eye, &img, out.data(), 3 * W)),
                 std::string("ok")))
      continue;
    const json &wr = v.at("rectified_" + side);
    // A view window's maps are float64 on both sides, rounded to 1/32 px, but their
    // transcendentals (asin, atan2, the lens model of every ray) are numpy's on one side and
    // the C library's here: one ulp apart is enough to land a map entry on the other side of
    // a 1/32 step somewhere, so the picture is not byte-identical: the sampled maps (1/32 px)
    // and pixels (1 level) are the check there. A pinhole canvas is byte-exact.
    if (!v.contains("view"))
      c.equal("rectified " + side + " sha256",
              sha256_hex(std::string_view(reinterpret_cast<const char *>(out.data()), out.size())),
              wr.at("sha256").get<std::string>());
    j = 0;
    for (const json &row : vs)
      for (const json &col : us) {
        const size_t p = static_cast<size_t>(row.get<int>()) * W + col.get<int>();
        const json &px = wr.at("pixels")[j++];
        for (int ch = 0; ch < 3; ch++)
          c.close("rectified " + side + " pixel", out[p * 3 + ch], px[ch].get<double>(), 1.0, false, "pixel");
      }
  }
  if (v.contains("depth")) {
    // a view window with a region: the depth of the delivered images (the valid region)
    const int32_t DW = v.contains("depth_size") ? v.at("depth_size")[0].get<int32_t>() : W;
    const int32_t DH = v.contains("depth_size") ? v.at("depth_size")[1].get<int32_t>() : H;
    const json &dus = v.contains("depth_columns") ? v.at("depth_columns") : us;
    const json &dvs = v.contains("depth_rows") ? v.at("depth_rows") : vs;
    const size_t dn = static_cast<size_t>(DW) * static_cast<size_t>(DH);
    std::vector<float> d(dn), depth(dn);
    for (int32_t y = 0; y < DH; y++)
      for (int32_t x = 0; x < DW; x++)
        d[static_cast<size_t>(y) * DW + x] =
            std::fmod(static_cast<float>(x), 17.0f) * 0.75f + static_cast<float>(y) * 0.01f;
    if (c.equal("disparity_to_depth", status_name(depz_calibration_disparity_to_depth(k, d.data(), DW, DH, depth.data())),
                std::string("ok"))) {
      std::vector<float> got;
      for (const json &row : dvs)
        for (const json &col : dus) got.push_back(depth[static_cast<size_t>(row.get<int>()) * DW + col.get<int>()]);
      close_all(c, "depth", got, v.at("depth"), tol32, true, "depth m");
    }
  }
  for (const char *key : {"points_canvas", "points_valid"}) {
    const json &wp = v.at(key);
    const int32_t w = key == std::string("points_canvas") ? W : l.valid_w;
    const int32_t h = key == std::string("points_canvas") ? H : l.valid_h;
    std::vector<float> depth(static_cast<size_t>(w) * h), pts(static_cast<size_t>(w) * h * 3);
    for (int32_t y = 0; y < h; y++)
      for (int32_t x = 0; x < w; x++)
        depth[static_cast<size_t>(y) * w + x] = 2.5f + static_cast<float>(x) / static_cast<float>(w);
    const depz_status ps = depz_calibration_depth_to_point_cloud(k, depth.data(), w, h, pts.data());
    if (wp.contains("refused")) {
      c.equal(std::string(key) + " refused", status_name(ps), wp.at("refused").get<std::string>());
      continue;
    }
    if (!c.equal(key, status_name(ps), std::string("ok"))) continue;
    std::vector<float> got;
    for (const json &row : wp.at("rows"))
      for (const json &col : wp.at("columns"))
        for (int ch = 0; ch < 3; ch++)
          got.push_back(pts[(static_cast<size_t>(row.get<int>()) * w + col.get<int>()) * 3 + ch]);
    close_all(c, key, got, wp.at("points"), tol32, true, "points m");
  }
}

void run_calibration(Result &r, const json &v, const json &wire, double tol, double tol32) {
  const std::string name = v.at("case");
  depz_calibration *p = nullptr;
  const depz_status s = depz_calibration_from_json(wire.dump().c_str(), &p);
  Cal cal(p);
  if (s == DEPZ_E_UNAVAILABLE) {
    r.skipped++;
    r.skipped_why = "closed part not in this build: the calibrations skipped";
    return;
  }
  {
    Check c(r, name + " from_json");
    if (v.contains("refused")) {
      c.equal("refused", status_name(s), v.at("refused").get<std::string>());
      return;
    }
    if (!c.equal("from_json", status_name(s), std::string("ok"))) return;
    check_info(c, "info", cal.p, v.at("info"), tol);
    check_eyes(c, cal.p, v.at("eyes"), tol);
    same_json(c, "to_json", json::parse(to_json(cal.p)), v.at("to_json"), tol);
  }
  {
    Check c(r, name + " controls");
    check_controls(c, cal.p, v.at("controls"), tol);
  }
  for (const json &set : v.at("control_sets")) {
    Check c(r, name + " control_set " + set.at("name").get<std::string>() + " = " + set.at("value").dump());
    Cal next;
    const depz_status cs = with_control(cal.p, set.at("name"), set.at("value"), next);
    if (set.contains("refused")) {
      c.equal("refused", status_name(cs), set.at("refused").get<std::string>());
      c.truth("no calibration with a refusal", next.p == nullptr);
      continue;
    }
    if (!c.equal("status", status_name(cs), std::string("ok"))) continue;
    depz_control_t ctl{};
    if (!c.truth("the control is there", find_control(next.p, set.at("name"), ctl))) continue;
    same_json(c, "coerced", control_value(ctl), set.at("coerced"), tol);
    c.equal("has_value after the set", ctl.has_value, set.at("coerced").is_null() ? 0 : 1);
    const auto i = info_of(next.p);
    c.close("focal_native_px", i.focal_native_px, set.at("focal_native_px").get<double>(), tol, true,
            "focal_native_px");
    if (i.is_stereo)
      c.close("baseline_m", i.baseline_m, set.at("baseline_m").get<double>(), tol, true, "baseline_m");
    else
      c.equal("baseline_m of a mono calibration", i.baseline_m, set.at("baseline_m").get<double>());
    // Python range_factor_m(rectify_alpha): the copy's focal * baseline / width (None unless > 0)
    const double want_rf = set.at("focal_native_px").get<double>() * set.at("baseline_m").get<double>() / i.image_width;
    if (i.is_stereo && want_rf > 0)
      c.close("range_factor_m", i.range_factor_m, want_rf, tol, true, "range_factor_m");
    else
      c.truth("range_factor_m is none (NaN)", std::isnan(i.range_factor_m));
    check_eyes(c, next.p, set.at("eyes"), tol);
    // the calibration given is not changed
    same_json(c, "unchanged", json::parse(to_json(cal.p)), v.at("to_json"), tol);
    if (set.contains("canvas"))
      check_canvas(r, name + " control_set " + set.at("name").get<std::string>() + " = " + set.at("value").dump() +
                          " canvas",
                   cal.p, set.at("canvas"), tol, tol32);
  }
  for (const json &rs : v.at("rescaled")) {
    Check c(r, name + " rescaled " + rs.at("size").dump());
    depz_calibration *q = nullptr;
    const depz_status st = depz_calibration_rescaled(cal.p, rs.at("size")[0], rs.at("size")[1], &q);
    Cal res(q);
    if (rs.contains("refused")) {
      c.equal("refused", status_name(st), rs.at("refused").get<std::string>());
      continue;
    }
    if (!c.equal("status", status_name(st), std::string("ok"))) continue;
    check_info(c, "info", res.p, rs.at("info"), tol);
    check_eyes(c, res.p, rs.at("eyes"), tol);
    same_json(c, "to_json", json::parse(to_json(res.p)), rs.at("to_json"), tol);
  }
  if (v.contains("depth_no_canvas")) {
    Check c(r, name + " disparity_to_depth without a canvas");
    const float d[8] = {0.0f, 0.05f, 0.1f, 0.11f, 1.0f, 7.5f, 32.0f, 100.25f};
    float depth[8];
    const depz_status st = depz_calibration_disparity_to_depth(cal.p, d, 8, 1, depth);
    const json &w = v.at("depth_no_canvas");
    if (w.is_object())
      c.equal("refused", status_name(st), w.at("refused").get<std::string>());
    else if (c.equal("status", status_name(st), std::string("ok")))
      close_all(c, "depth", depth, w, tol32, true, "depth m");
  }
  {
    Check c(r, name + " mono refusals");
    if (!info_of(cal.p).is_stereo) {
      const float d[1] = {1.0f};
      float out[1];
      c.equal("mono disparity_to_depth", status_name(depz_calibration_disparity_to_depth(cal.p, d, 1, 1, out)),
              std::string("unavailable"));
    }
    depz_canvas_layout_t l{};
    l.struct_size = sizeof l;
    c.equal("no canvas layout", status_name(depz_calibration_canvas_layout(cal.p, &l)), std::string("invalid_state"));
  }
  size_t i = 0;
  for (const json &cv : v.at("canvases"))
    check_canvas(r, name + " canvas " + std::to_string(i++) + " " + cv.at("options").dump(), cal.p, cv, tol, tol32);
}

// A calibration a frame carries against the vectors' record of it (info, canvas focal length, canvas
// layout and projections, each eye's raw model).
void check_frame_calibration(Check &c, const depz_calibration *k, const json &want, double tol) {
  check_info(c, "info", k, want.at("info"), tol);
  c.close("focal_canvas_px", info_of(k).focal_canvas_px, want.at("focal_canvas_px").get<double>(), tol, true,
          "focal_canvas_px");
  depz_canvas_layout_t l{};
  l.struct_size = sizeof l;
  if (c.equal("canvas_layout", status_name(depz_calibration_canvas_layout(k, &l)), std::string("ok"))) {
    const json &wl = want.at("layout");
    c.close("layout scale", l.scale, wl.at("scale").get<double>(), tol, true, "layout");
    const std::pair<const char *, int32_t> ints[] = {
        {"valid_w", l.valid_w}, {"valid_h", l.valid_h}, {"pad_x", l.pad_x},     {"pad_y", l.pad_y},
        {"eye_w", l.eye_w},     {"eye_h", l.eye_h},     {"frame_x", l.frame_x}, {"frame_y", l.frame_y},
        {"frame_w", l.frame_w}, {"frame_h", l.frame_h}, {"right_shift_px", l.right_shift_px}};
    for (const auto &[name, got] : ints) c.equal(std::string("layout ") + name, got, wl.at(name).get<int32_t>());
    c.equal("layout eye", l.eye, eye_of(wl.at("eye")));
  }
  double P[12];
  for (const auto &[key, eye] : {std::pair<const char *, depz_eye>{"left", DEPZ_EYE_LEFT},
                                 {"right", DEPZ_EYE_RIGHT}, {"eye", DEPZ_EYE_DEFAULT}}) {
    const json &wp = want.at("projection").at(key);
    const depz_status ps = depz_calibration_canvas_projection(k, eye, P);
    if (wp.is_null())
      c.truth(std::string("projection ") + key + " refused", ps != DEPZ_OK);
    else if (c.equal(std::string("projection ") + key, status_name(ps), std::string("ok")))
      close_all(c, std::string("P_") + key, P, wp, tol, true, "projection");
  }
  check_eyes(c, k, want.at("eyes"), tol);
}

}  // namespace

Result run_calibration_api(const std::filesystem::path &contracts) {
  Result r;
  const json doc = load(contracts / "calibration" / "api_vectors.json");
  const json sdk = load(contracts / "calibration" / "sdk_json_vectors.json");
  const double tol = doc.at("tolerance"), tol32 = doc.at("tolerance_f32");
  run_camera_models_api(doc.at("camera_models"), r);
  std::map<std::string, json> wires;
  for (const json &c : sdk.at("cases")) wires[c.at("case")] = c.at("wire");
  for (const json &v : doc.at("calibrations")) {
    const auto it = wires.find(v.at("case"));
    if (it == wires.end()) {
      Check c(r, v.at("case").get<std::string>());
      c.fail("no such case in calibration/sdk_json_vectors.json");
      continue;
    }
    run_calibration(r, v, it->second, tol, tol32);
  }
  return r;
}

Result run_frame_calibration(const std::filesystem::path &contracts) {
  Result r;
  const json doc = load(contracts / "sdk" / "frame_calibration_vectors.json");
#ifndef DEPZ_PARITY_CLOSED
  if (true) {
    r.skipped = doc.at("frames").size() + 1;
    r.skipped_why = "the calibration and its rectification are the closed part's: not in this build";
    return r;
  }
#endif
  const double tol = doc.at("tolerance");
  const json &frames = doc.at("frames");
  depz_context *ctx = nullptr;
  depz_source *src = nullptr;
  depz_pipeline *p = nullptr;
  std::vector<Cal> held;  // each frame's calibration, kept past the pipeline's control below
  {
    Check c(r, "pipeline on the recording");
    const std::string path = (contracts / doc.at("recording").get<std::string>()).string();
    depz_replay_options_t o;
    depz_replay_options_init(&o);
    o.replay_mode = DEPZ_REPLAY_EVERY_FRAME;
    o.pace_playback = DEPZ_SWITCH_OFF;
    depz_pipeline_config_t cfg;
    depz_pipeline_config_init(&cfg);
    cfg.output_drop_policy = DEPZ_DROP_BLOCK;
    cfg.streams = DEPZ_STREAM_RECTIFIED;
    const bool up = c.equal("context", depz_context_create(nullptr, &ctx), DEPZ_OK) &&
                    c.equal("source", depz_source_create_recording(ctx, path.c_str(), &o, &src), DEPZ_OK) &&
                    c.equal("pipeline", depz_pipeline_create(src, nullptr, 0, &cfg, &p), DEPZ_OK) &&
                    c.equal("start", depz_pipeline_start(p, nullptr, nullptr), DEPZ_OK);
    for (size_t i = 0; up && i < frames.size(); i++) {
      Check cf(r, "frame " + std::to_string(i));
      depz_frame *f = nullptr;
      if (!cf.equal("get", depz_pipeline_get(p, 30000, &f), DEPZ_OK)) break;
      depz_calibration *cal = nullptr;
      if (cf.equal("depz_frame_calibration", depz_frame_calibration(f, &cal), DEPZ_OK)) {
        held.emplace_back(cal);
        const json &want = frames[i];
        depz_frame_info_t fi{};
        fi.struct_size = sizeof fi;
        if (cf.equal("frame_info", depz_frame_info(f, &fi), DEPZ_OK) &&
            cf.equal("intrinsics given", fi.has_intrinsics, 1)) {
          const json &k = want.at("intrinsics");
          cf.close("fx", fi.intrinsics_fx, k.at("fx").get<double>(), tol, true);
          cf.close("fy", fi.intrinsics_fy, k.at("fy").get<double>(), tol, true);
          cf.close("cx", fi.intrinsics_cx, k.at("cx").get<double>(), tol, true);
          cf.close("cy", fi.intrinsics_cy, k.at("cy").get<double>(), tol, true);
        }
        check_frame_calibration(cf, cal, want.at("calibration"), tol);
      }
      depz_frame_release(f);
    }
    if (up) {
      depz_frame *f = nullptr;
      c.equal("end of stream", status_name(depz_pipeline_get(p, 30000, &f)), std::string("end_of_stream"));
    }
  }
  if (p != nullptr) {
    // the snapshot: a control moves the pipeline's calibration, not the calibration of a frame
    Check c(r, "snapshot");
    const json &after = doc.at("after_control");
    c.equal("control", depz_control_set_number(p, DEPZ_SCOPE_CALIBRATION, nullptr,
                                               after.at("control")[0].get<std::string>().c_str(),
                                               after.at("control")[1].get<double>()),
            DEPZ_OK);
    depz_calibration *active = nullptr;
    if (c.equal("active calibration", depz_pipeline_calibration(p, &active), DEPZ_OK)) {
      const Cal a(active);
      c.close("active focal_canvas_px", info_of(a.p).focal_canvas_px, after.at("active_focal_canvas_px").get<double>(),
              tol, true, "focal_canvas_px");
      c.close("active baseline_m", info_of(a.p).baseline_m, after.at("active_baseline_m").get<double>(), tol, true);
    }
    for (size_t i = 0; i < held.size(); i++) check_frame_calibration(c, held[i].p, frames[i].at("calibration"), tol);
    depz_pipeline_stop(p);
  }
  held.clear();
  depz_pipeline_release(p);
  depz_source_release(src);
  depz_context_release(ctx);
  return r;
}

}  // namespace depz::parity
