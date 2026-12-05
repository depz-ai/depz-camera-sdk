// SPDX-License-Identifier: Apache-2.0
//
// The family `classical-depth` (contracts/imaging/classical_depth.json, made by
// tools/imaging/make_classical_depth_vectors.py): the classical matchers'
// controls (descriptors, the coercion of every given value), their disparity on
// the formula pictures and the reference's sample (the OpenCV parameters, the
// float32 bytes' SHA-256 and every value where stored), the disparity offset
// added back and the left-right check. Exact, but the cases with a `tolerance`
// (StereoBM with disp12_max_diff >= 0: not reproducible, porting.md N6a).
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "common/abi.hpp"
#include "depth/disparity_rules.hpp"
#include "inference/classical_stereo.hpp"
#include "parity.hpp"
#include "sha256.hpp"

namespace fs = std::filesystem;

namespace depz::parity {

namespace {

using classical::Kind;


// A bound of a control as the reference's JSON has it: null when unbounded, an int when integral.
json opt_number(double v) {
  if (std::isnan(v)) return nullptr;
  if (v == std::trunc(v)) return static_cast<int64_t>(v);
  return v;
}

// The pictures of make_classical_depth_vectors.py (its docstring has the formulas).
uint8_t hash3(int64_t a, int64_t b, int64_t c) {
  const uint64_t h = (static_cast<uint64_t>(a * 73856093) ^ static_cast<uint64_t>(b * 19349663) ^
                      static_cast<uint64_t>(c * 83492791)) &
                     0xFFFFFFFFu;
  return static_cast<uint8_t>((h >> 11) & 255);
}

int64_t floordiv(int64_t a, int64_t b) {
  int64_t q = a / b;
  if ((a % b != 0) && ((a < 0) != (b < 0))) q -= 1;
  return q;
}

using Pair = StereoPair;  // BGR, rows of 3 * w + pad bytes

Pair formula_pair(const json &p, int32_t w, int32_t h) {
  Pair out;
  out.stride = 3 * static_cast<int64_t>(w) + 5;  // inside a wider buffer: a stride
  out.left.assign(static_cast<size_t>(out.stride * h), 0xEE);
  out.right = out.left;
  const int64_t seed = p.at("seed"), bg = p.at("bg"), fg = p.at("fg");
  const json &box = p.at("box");
  const int64_t bx0 = box[0], bx1 = box[1], by0 = box[2], by1 = box[3];
  int64_t fy0 = -1, fy1 = -1;
  if (p.contains("flat")) fy0 = p["flat"][0], fy1 = p["flat"][1];
  for (int64_t y = 0; y < h; y++)
    for (int64_t x = 0; x < w; x++) {
      const int64_t d = (x >= bx0 && x < bx1 && y >= by0 && y < by1) ? fg : bg;
      for (int64_t c = 0; c < 3; c++) {
        const size_t i = static_cast<size_t>(y * out.stride + 3 * x + c);
        const bool flat = y >= fy0 && y < fy1;
        out.left[i] = flat ? 128 : hash3(floordiv(x, 2), floordiv(y, 2), c + 3 * seed);
        out.right[i] = flat ? 128 : hash3(floordiv(x + d, 2), floordiv(y, 2), c + 3 * seed);
      }
    }
  return out;
}

Pair sample_pair(const json &sample) {
  Pair out;
  const int32_t w = sample.at("width"), h = sample.at("height");
  out.stride = 3 * static_cast<int64_t>(w);
  for (auto [key, dst] : {std::pair{"gray_left_b64", &out.left}, std::pair{"gray_right_b64", &out.right}}) {
    const std::vector<uint8_t> gray = base64(sample.at(key).get<std::string>());
    dst->resize(gray.size() * 3);
    for (size_t i = 0; i < gray.size(); i++) (*dst)[3 * i] = (*dst)[3 * i + 1] = (*dst)[3 * i + 2] = gray[i];
  }
  (void)h;
  return out;
}

Kind kind_of(const std::string &slug) { return slug == "sgbm" ? Kind::sgbm : Kind::stereo_bm; }

void check_controls(Result &r, const json &entry) {
  const std::string slug = entry.at("slug");
  const Kind kind = kind_of(slug);
  Check c(r, "controls " + slug);
  c.equal("slug", std::string(classical::slug(kind)), slug);
  c.equal("label", std::string(classical::label(kind)), entry.at("label").get<std::string>());
  const json &size = entry.at("canvas_size");
  c.equal("instance label", classical::Matcher(kind, size[0], size[1]).label(),
          entry.at("instance_label").get<std::string>());
  c.truth("neural", !entry.at("neural").get<bool>());
  c.truth("outputs_depth", !entry.at("outputs_depth").get<bool>());
  const auto specs = classical::controls(kind);
  const json &want = entry.at("controls");
  if (!c.equal("control count", specs.size(), want.size())) return;
  for (size_t i = 0; i < specs.size(); i++) {
    const classical::ControlSpec &s = specs[i];
    json members = json::array();
    for (const auto &m : s.members) members.push_back({m.value, m.label});
    const json got = {{"name", s.name},         {"type", s.type},
                      {"label", s.label},       {"unit", s.unit},
                      {"min", opt_number(s.min)}, {"max", opt_number(s.max)},
                      {"step", opt_number(s.step)}, {"default", s.default_value},
                      {"enum_values", members}, {"writable", true}};
    c.equal(std::string("control ") + s.name, got.dump(), want[i].dump());
  }
  for (const json &v : entry.at("coercions")) {
    const std::string name = v[0];
    const double given = number(v[1]);
    const classical::ControlSpec *s = classical::find_control(kind, name);
    if (!c.truth("a control named " + name, s != nullptr)) continue;
    std::string got;
    try {
      got = std::to_string(classical::coerce(*s, given));
    } catch (const detail::DepzError &e) {
      got = e.code() == DEPZ_E_INVALID_ARGUMENT ? "refused" : std::string("error ") + e.what();
    }
    const std::string expected = v[2].is_null() ? "refused" : std::to_string(v[2].get<int64_t>());
    c.equal("coerce " + name + " " + v[1].dump(), got, expected);
  }
}

void check_matcher(Result &r, const json &m, const json &sample) {
  const std::string name = m.at("name");
  Check c(r, "matcher " + name);
  const Kind kind = kind_of(m.at("kind"));
  const int32_t h = m.at("canvas_size")[0], w = m.at("canvas_size")[1];
  classical::Matcher mt(kind, h, w);
  std::vector<int32_t> applied;
  for (const json &cv : m.at("controls")) applied.push_back(mt.control_set(cv[0].get<std::string>(), number(cv[1])));
  c.equal("applied", json(applied).dump(), m.at("applied").dump());
  json values = json::object();
  for (const auto &s : classical::controls(kind)) values[s.name] = mt.control(s.name);
  c.equal("control values", values.dump(), m.at("control_values").dump());
  const classical::MatcherParams p = mt.params();
  json params = {{"MinDisparity", p.min_disparity},
                 {"NumDisparities", p.num_disparities},
                 {"BlockSize", p.block_size},
                 {"SpeckleWindowSize", p.speckle_window_size},
                 {"SpeckleRange", p.speckle_range},
                 {"Disp12MaxDiff", p.disp12_max_diff},
                 {"PreFilterCap", p.pre_filter_cap},
                 {"UniquenessRatio", p.uniqueness_ratio}};
  if (kind == Kind::sgbm) {
    params["P1"] = p.p1, params["P2"] = p.p2, params["Mode"] = p.mode;
  } else {
    params["PreFilterType"] = p.pre_filter_type, params["PreFilterSize"] = p.pre_filter_size;
    params["TextureThreshold"] = p.texture_threshold;
  }
  c.equal("matcher parameters", params.dump(), m.at("matcher").dump());

  const Pair pair = classical_picture(m.at("picture"), sample, w, h);
  classical::ValidRegion region{0, 0, w, h};
  if (!m.at("region").is_null()) {
    const json &g = m.at("region");
    region = {g[0], g[1], g[2], g[3]};
  }
  const classical::BgrView left{pair.left.data(), w, h, pair.stride}, right{pair.right.data(), w, h, pair.stride};
  std::vector<float> disp(static_cast<size_t>(region.valid_w) * static_cast<size_t>(region.valid_h));
  try {
    mt.compute(left, right, region, disp.data(), static_cast<int64_t>(region.valid_w) * 4);
  } catch (const detail::DepzError &e) {
    c.truth(std::string("refused as the reference: ") + e.what(),
            m.value("refused", false) && e.code() == DEPZ_E_INVALID_ARGUMENT);
    return;
  }
  if (!c.truth("the reference refuses it (cv2.error)", !m.value("refused", false))) return;
  const json &want = m.at("disparity");
  c.equal("size", json({region.valid_w, region.valid_h}).dump(), json({want.at("width"), want.at("height")}).dump());
  // Twice on the same object: the matcher and buffers are reused, the result the same.
  std::vector<float> again(disp.size());
  mt.compute(left, right, region, again.data(), static_cast<int64_t>(region.valid_w) * 4);
  if (!m.contains("tolerance"))  // not reproducible there, not even twice on one object
    c.truth("the same disparity from the reused matcher",
            std::memcmp(disp.data(), again.data(), disp.size() * 4) == 0);

  size_t valid = 0;
  double sum = 0;
  float lowest = INFINITY;
  for (float d : disp) {
    lowest = std::min(lowest, d);
    if (d > depth::kDisparityValidPx) valid++, sum += d;
  }
  std::vector<uint8_t> raw;
  if (want.contains("x16_int16_b64")) raw = base64(want.at("x16_int16_b64").get<std::string>());
  if (m.contains("tolerance")) {
    // Not reproducible (StereoBM's left-right check, the generator's docstring): the valid count within
    // valid_fraction of the pixels, at least identical_fraction of the pixels the same.
    const json &tol = m.at("tolerance");
    const double n = static_cast<double>(disp.size());
    if (!c.equal("values", raw.size(), disp.size() * 2)) return;
    size_t same = 0;
    for (size_t i = 0; i < disp.size(); i++)
      same += disp[i] == static_cast<float>(static_cast<int16_t>(raw[2 * i] | (raw[2 * i + 1] << 8))) / 16.0f;
    const double valid_off = std::fabs(static_cast<double>(valid) - want.at("valid").get<double>()) / n;
    const double differ = 1.0 - static_cast<double>(same) / n;
    c.close("valid count (fraction of the pixels)", valid_off, 0.0, tol.at("valid_fraction").get<double>(), false,
            "tolerance: valid count (fraction)");
    c.close("pixels not identical (fraction)", differ, 0.0, 1.0 - tol.at("identical_fraction").get<double>(), false,
            "tolerance: pixels differing (fraction)");
    return;
  }
  const std::string bytes(reinterpret_cast<const char *>(disp.data()), disp.size() * 4);  // little-endian hosts
  c.equal("disparity sha256", sha256_hex(bytes), want.at("sha256").get<std::string>());
  c.equal("valid pixels", valid, want.at("valid").get<size_t>());
  c.close("invalid value", lowest, want.at("invalid_value").get<double>(), 0.0, false, "disparity px");
  c.close("valid sum", sum, want.at("valid_sum").get<double>(), 0.0, false, "disparity sum");
  if (!raw.empty() && c.equal("values", raw.size(), disp.size() * 2)) {
    double worst = 0;
    for (size_t i = 0; i < disp.size(); i++) {
      const int16_t v = static_cast<int16_t>(raw[2 * i] | (raw[2 * i + 1] << 8));
      worst = std::max(worst, abs_diff(static_cast<double>(disp[i]), v / 16.0));  // a NaN: +inf, not dropped
    }
    c.close("disparity", worst, 0.0, 0.0, false, "disparity px");
  }
}

std::vector<float> floats(const json &a) {
  std::vector<float> out;
  for (const json &v : a) out.push_back(static_cast<float>(number(v)));
  return out;
}

// Bit for bit; a non-finite value only where the vector gives one (its "nan" / "inf" / "-inf"
// strings: the contract's explicit encoding), then of the same class; the largest difference noted.
void same_floats(Check &c, const std::string &what, const std::vector<float> &got, const std::vector<float> &want,
                 const std::string &quantity) {
  if (!c.equal(what + " size", got.size(), want.size())) return;
  double worst = 0;
  size_t differ = 0;
  for (size_t i = 0; i < got.size(); i++) {
    const bool allowed = !std::isfinite(want[i]);  // a JSON number is finite: the vector's own string
    const bool same = allowed ? same_nonfinite(got[i], want[i]) : std::memcmp(&got[i], &want[i], 4) == 0;
    if (!same) {
      differ++;
      worst = std::max(worst, abs_diff(got[i], want[i]));
    }
  }
  c.note(quantity, worst);
  if (differ) c.fail(what + ": " + std::to_string(differ) + " values differ, the largest by " + std::to_string(worst));
}

}  // namespace

StereoPair classical_picture(const json &picture, const json &sample, int32_t w, int32_t h) {
  return picture.at("pattern") == "sample" ? sample_pair(sample) : formula_pair(picture, w, h);
}

Result run_classical_depth(const fs::path &contracts) {
  Result r;
  const json doc = load(contracts / "imaging" / "classical_depth.json");
  for (const json &entry : doc.at("controls")) check_controls(r, entry);
  for (const json &m : doc.at("matchers")) check_matcher(r, m, doc.at("sample"));
  for (const json &v : doc.at("disparity_offset")) {
    Check c(r, "disparity offset " + v.at("right_shift_px").dump());
    c.equal("DISPARITY_VALID_PX", static_cast<double>(depth::kDisparityValidPx),
            static_cast<double>(static_cast<float>(doc.at("disparity_valid_px").get<double>())));
    const int32_t w = v.at("width"), h = v.at("height");
    std::vector<float> d = floats(v.at("disparity"));
    // a wider buffer (a stride): only the map's own columns change
    const int32_t sw = w + 3;
    std::vector<float> buf(static_cast<size_t>(sw) * h, 77.0f);
    for (int32_t y = 0; y < h; y++)
      std::memcpy(&buf[static_cast<size_t>(y) * sw], &d[static_cast<size_t>(y) * w], static_cast<size_t>(w) * 4);
    depth::add_disparity_offset(buf.data(), w, h, static_cast<int64_t>(sw) * 4, v.at("right_shift_px"));
    std::vector<float> got;
    for (int32_t y = 0; y < h; y++) {
      got.insert(got.end(), &buf[static_cast<size_t>(y) * sw], &buf[static_cast<size_t>(y) * sw] + w);
      for (int32_t x = w; x < sw; x++) c.truth("the stride's padding untouched", buf[static_cast<size_t>(y) * sw + x] == 77.0f);
    }
    same_floats(c, "out", got, floats(v.at("out")), "disparity offset px");
  }
  depth::LeftRightCheck lr;  // one object for every case: its work maps are reused
  for (const json &v : doc.at("left_right")) {
    const int32_t w = v.at("width"), h = v.at("height");
    Check c(r, "left-right " + std::to_string(w) + "x" + std::to_string(h));
    const json &g = v.at("region");
    const int32_t vw = g[2], vh = g[3];
    std::vector<float> out(static_cast<size_t>(vw) * vh);
    lr.run(floats(v.at("left")).data(), floats(v.at("mirrored")).data(), w, h, v.at("tolerance_px").get<double>(),
           g[0], g[1], vw, vh, out.data(), static_cast<int64_t>(vw) * 4);
    same_floats(c, "out", out, floats(v.at("out")), "left-right px");
  }
  return r;
}

}  // namespace depz::parity
