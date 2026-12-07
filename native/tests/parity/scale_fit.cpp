// SPDX-License-Identifier: Apache-2.0
//
// The family `scale-fit` (contracts/neural-depth/scale_fit_vectors.json,
// tools/native/make_scale_fit_vectors.py): the depth-scale fit of a monocular model
// (depth/scale_fit.hpp, what depz_depth_stage_fit_scale runs) against the reference's
// depz_camera_sdk_depth.scale_fit (depth_at_points, then fit_scale): the fitted depth_scale /
// depth_offset (a relative tolerance of 1e-9, an absolute one of 1e-12), or the refusal's code,
// details.reason and details. A point that is not three numbers cannot be written in C
// (depz_scale_point_t is three doubles): that case is not ported.
#include <depz/depth.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "depth/scale_fit.hpp"
#include "parity.hpp"

namespace depz::parity {

namespace {

bool near(double got, double want) {
  return std::fabs(got - want) <= std::max(1e-12, 1e-9 * std::fabs(want));
}

// A refusal's details against the vectors': the same keys, numbers within the tolerance.
bool same_details(const json &got, const json &want) {
  if (!got.is_object() || !want.is_object() || got.size() != want.size()) return false;
  for (const auto &[k, w] : want.items()) {
    if (!got.contains(k)) return false;
    const json &g = got.at(k);
    if (w.is_number() && g.is_number()) {
      if (!near(g.get<double>(), w.get<double>())) return false;
    } else if (g != w) {
      return false;
    }
  }
  return true;
}

depz_depth_output output_of(const std::string &s) {
  return s == "relative_inverse" ? DEPZ_DEPTH_OUTPUT_RELATIVE_INVERSE : DEPZ_DEPTH_OUTPUT_METRIC;
}

}  // namespace

Result run_scale_fit(const std::filesystem::path &contracts) {
  Result r;
  const json doc = load(contracts / "neural-depth" / "scale_fit_vectors.json");
  for (const json &cs : doc.at("cases")) {
    const std::string name = cs.at("name");
    bool three = true;
    std::vector<depz_scale_point_t> pts;
    for (const json &p : cs.at("points")) {
      if (p.size() != 3) {
        three = false;
        break;
      }
      pts.push_back({static_cast<uint32_t>(sizeof(depz_scale_point_t)), p.at(0).get<double>(), p.at(1).get<double>(),
                     p.at(2).get<double>()});
    }
    if (!three) {
      r.not_ported++;
      r.notes.push_back("scale-fit " + name + ": a point of " + std::string("other than three numbers") +
                        " cannot be written in C (depz_scale_point_t is x, y, distance_m)");
      continue;
    }
    Check c(r, "scale-fit " + name);
    const std::string output = cs.at("depth_output");
    if (!c.truth("depth_output is metric or relative_inverse", output == "metric" || output == "relative_inverse"))
      continue;
    const int32_t w = cs.at("width"), h = cs.at("height");
    std::vector<float> depth;
    for (const json &v : cs.at("depth")) depth.push_back(v.get<float>());
    if (!c.equal("depth map size", depth.size(), size_t(w) * size_t(h))) continue;
    const json &expect = cs.at("expect");
    try {
      const auto samples = depz::depth::depth_at_points(depth.data(), w, h, pts.data(), pts.size());
      const auto [s, o] = depz::depth::fit_scale(
          output_of(output), samples, cs.at("depth_scale").get<double>(), cs.at("depth_offset").get<double>(),
          cs.at("scale_range").at(0).get<double>(), cs.at("scale_range").at(1).get<double>(),
          cs.at("offset_range").at(0).get<double>(), cs.at("offset_range").at(1).get<double>());
      if (!c.truth("the reference refuses: " + expect.dump(), !expect.contains("error"))) continue;
      c.truth("depth_scale " + std::to_string(s) + ", the reference " + expect.at("depth_scale").dump(),
              near(s, expect.at("depth_scale").get<double>()));
      c.truth("depth_offset " + std::to_string(o) + ", the reference " + expect.at("depth_offset").dump(),
              near(o, expect.at("depth_offset").get<double>()));
    } catch (const depz::detail::DepzError &e) {
      if (!c.truth(std::string("refused (") + e.what() + "), the reference fits: " + expect.dump(),
                   expect.contains("error")))
        continue;
      const json &want = expect.at("error");
      c.equal("code", std::string(depz_status_name(e.code())), want.at("code").get<std::string>());
      json got = json::parse(e.details(), nullptr, false);
      if (!c.truth("details are a JSON object: " + e.details(), got.is_object())) continue;
      c.equal("reason", got.value("reason", std::string()), want.at("reason").get<std::string>());
      got.erase("reason");
      c.truth("details " + got.dump() + ", the reference " + want.at("details").dump(),
              same_details(got, want.at("details")));
    }
  }
  return r;
}

}  // namespace depz::parity
