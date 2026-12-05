// SPDX-License-Identifier: Apache-2.0
//
// The family `postprocess` (contracts/filters/postprocess.json, tools/native/make_postprocess_vectors.py):
// the depth stage's map step (depth/depth_maps.hpp, the function the stage runs) against the
// reference's Postprocessor.process with default_filter_chain(): for a stereo and a monocular
// model, every requested-streams combination - which of disparity, depth and the cloud the frame
// gets - and the values after the filters of each domain, in the domains' order. Bit for bit (a
// NaN matches any NaN). The canvas is the vectors' analytic one; the filters are depz_filter_*
// objects of the standard chain (their controls set with depz_filter_control_set_number, a
// standalone filter's own controls), the offset rule disparity_rules.hpp's (libdepz's image ops
// call the same).
#include <depz/depth.h>

#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "depth/depth_maps.hpp"
#include "depth/disparity_rules.hpp"
#include "parity.hpp"

namespace fs = std::filesystem;

namespace depz::parity {

namespace {

std::string error_text() {
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  return std::string(depz_status_name(e.code)) + ": " + e.message;
}

std::vector<float> floats_of(const std::string &text) {
  const std::vector<uint8_t> b = base64(text);
  std::vector<float> v(b.size() / 4);
  std::memcpy(v.data(), b.data(), v.size() * 4);
  return v;
}

bool same_bits(float a, float b) {
  if (std::isnan(a) && std::isnan(b)) return true;
  uint32_t x, y;
  std::memcpy(&x, &a, 4);
  std::memcpy(&y, &b, 4);
  return x == y;
}

struct FilterDeleter {
  void operator()(depz_filter *f) const { depz_filter_release(f); }
};
using FilterPtr = std::unique_ptr<depz_filter, FilterDeleter>;

// One map against the vectors' (null: the frame must not have it).
void compare(Check &c, const std::string &what, bool made, const std::vector<float> &got, const json &want) {
  if (want.is_null()) {
    c.truth(what + ": made, the reference gives none", !made);
    return;
  }
  if (!c.truth(what + ": not made, the reference gives one", made)) return;
  const std::vector<float> w = floats_of(want.get<std::string>());
  if (!c.equal(what + " size", got.size(), w.size())) return;
  size_t bad = 0, first = 0;
  for (size_t i = 0; i < w.size(); i++)
    if (!same_bits(got[i], w[i]) && bad++ == 0) first = i;
  if (bad > 0)
    c.fail(what + ": " + std::to_string(bad) + " values differ; first at " + std::to_string(first) + ": " +
           std::to_string(got[first]) + " != " + std::to_string(w[first]));
}

}  // namespace

Result run_postprocess(const fs::path &contracts) {
  Result r;
  const json doc = load(contracts / "filters" / "postprocess.json");
  const json &geo = doc.at("geometry");
  const float F = static_cast<float>(number(geo.at("F"))), FX = static_cast<float>(number(geo.at("FX")));
  const float CX = static_cast<float>(number(geo.at("CX"))), CY = static_cast<float>(number(geo.at("CY")));
  const float valid = static_cast<float>(number(geo.at("disparity_valid_px")));
  depz_context *ctx = nullptr;
  if (depz_context_create(nullptr, &ctx) != DEPZ_OK) {
    r.failed = 1;
    r.failures.push_back("depz_context_create: " + error_text());
    return r;
  }
  struct Ctx {
    depz_context *c;
    ~Ctx() { depz_context_release(c); }
  } hold{ctx};

  {
    Check c(r, "geometry");
    c.equal("disparity_valid_px", valid, depz::depth::kDisparityValidPx);
  }

  for (const json &k : doc.at("cases")) {
    Check c(r, k.at("case").get<std::string>());
    // the standard chain, in its order, with the case's controls
    std::vector<FilterPtr> chain;
    std::vector<depz_filter_domain> domains;
    bool ok = true;
    for (const json &slug : doc.at("chain")) {
      depz_filter *f = nullptr;
      ok = c.truth("create " + slug.get<std::string>() + ": " + error_text(),
                   depz_filter_create(ctx, slug.get<std::string>().c_str(), &f) == DEPZ_OK);
      if (!ok) break;
      chain.emplace_back(f);
      depz_filter_domain d = DEPZ_FILTER_DISPARITY;
      depz_filter_domain_of(f, &d);
      domains.push_back(d);
    }
    if (!ok) continue;
    for (const json &set : k.at("controls")) {
      const std::string slug = set[0], name = set[1];
      size_t i = 0;
      while (i < chain.size() && doc.at("chain")[i].get<std::string>() != slug) i++;
      ok = c.truth("set " + slug + "." + name + ": " + error_text(),
                   i < chain.size() &&
                       depz_filter_control_set_number(chain[i].get(), name.c_str(), number(set[2])) == DEPZ_OK);
      if (!ok) break;
    }
    if (!ok) continue;

    const int32_t w = k.at("width"), h = k.at("height");
    const bool outputs_depth = k.at("outputs_depth");
    uint32_t wanted = 0;
    for (const json &s : k.at("streams")) {
      const std::string name = s;
      wanted |= name == "disparity" ? DEPZ_STREAM_DISPARITY : name == "depth" ? DEPZ_STREAM_DEPTH : DEPZ_STREAM_CLOUD;
    }
    std::vector<float> disparity, depth, cloud;
    (outputs_depth ? depth : disparity) = floats_of(k.at("map"));
    if (!c.equal("map size", (outputs_depth ? depth : disparity).size(), size_t(w) * size_t(h))) continue;
    std::vector<std::string> order;  // the domains as the filters ran
    depz::depth::MapsMade made;
    const depz_status s = depz::depth::make_maps(
        outputs_depth, true, k.at("right_shift_px").get<int32_t>(), wanted, w, h, disparity, depth, cloud, made,
        [&](depz_filter_domain d, float *data, int32_t mw, int32_t mh) {
          order.push_back(d == DEPZ_FILTER_DISPARITY ? "disparity" : d == DEPZ_FILTER_DEPTH ? "depth" : "point_cloud");
          const int64_t stride = int64_t(mw) * (d == DEPZ_FILTER_POINT_CLOUD ? 3 : 1) * int64_t(sizeof(float));
          for (size_t i = 0; i < chain.size(); i++)
            if (domains[i] == d && depz_filter_apply(chain[i].get(), data, mw, mh, stride) != DEPZ_OK)
              c.fail("apply " + doc.at("chain")[i].get<std::string>() + ": " + error_text());
        },
        [&](float *d, int32_t mw, int32_t mh, int32_t shift) {
          depz::depth::add_disparity_offset(d, mw, mh, int64_t(mw) * 4, shift);
          return DEPZ_OK;
        },
        [&](const float *d, int32_t mw, int32_t mh, float *z) {
          // np.where(d > DISPARITY_VALID_PX, np.float32(F) / d, 0)
          for (size_t i = 0; i < size_t(mw) * size_t(mh); i++) z[i] = d[i] > valid ? F / d[i] : 0.0f;
          return DEPZ_OK;
        },
        [&](const float *z, int32_t mw, int32_t mh, float *pts) {
          // ((u - CX) * z / FX, (v - CY) * z / FX, z), float32, one operation at a time
          for (int32_t v = 0; v < mh; v++)
            for (int32_t u = 0; u < mw; u++) {
              const size_t i = size_t(v) * size_t(mw) + size_t(u);
              const float zz = z[i];
              const float a = static_cast<float>(u) - CX, b = static_cast<float>(v) - CY;
              const float ax = a * zz, by = b * zz;
              pts[3 * i] = ax / FX;
              pts[3 * i + 1] = by / FX;
              pts[3 * i + 2] = zz;
            }
          return DEPZ_OK;
        });
    if (!c.equal("status " + error_text(), s, DEPZ_OK)) continue;
    // the filters' domains in the order they ran: disparity (stereo), depth, the cloud
    const json &out = k.at("out");
    c.equal("domain order", json(order).dump(), out.at("domains").dump());
    compare(c, "disparity", made.disparity, disparity, out.at("disparity"));
    compare(c, "depth", made.depth, depth, out.at("depth"));
    compare(c, "cloud", made.cloud, cloud, out.at("cloud"));
  }
  return r;
}

}  // namespace depz::parity
