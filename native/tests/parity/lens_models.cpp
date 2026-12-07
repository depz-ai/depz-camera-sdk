// SPDX-License-Identifier: Apache-2.0
//
// The lens models (contracts/calibration-storage): projection_vectors.json
// (mrcal's splined model, cv2.fisheye), opencv_projection_vectors.json (cv2's
// pinhole model: projectPoints, undistortPoints), eucm_vectors.json, kb4_vectors.json and
// splined_steep_vectors.json (a steep real splined lens: the damped Newton of splined_unproject).
#include <cmath>

#include "geometry/lens.hpp"
#include "parity.hpp"

namespace depz::parity {

namespace {

using lens::Vec2;
using lens::Vec3;

lens::Mat3 mat3(const json &j) {
  const auto v = flat(j);
  lens::Mat3 m{};
  for (size_t i = 0; i < 9; i++) m[i] = v.at(i);
  return m;
}
Vec3 vec3(const json &j) { return {j[0].get<double>(), j[1].get<double>(), j[2].get<double>()}; }
Vec2 vec2(const json &j) { return {j[0].get<double>(), j[1].get<double>()}; }

}  // namespace

Result run_lens_models(const std::filesystem::path &contracts) {
  Result r;
  const auto root = contracts / "calibration-storage";
  {
    const json v = load(root / "projection_vectors.json");
    const double tpx = v["tolerance_px"].get<double>(), trad = v["tolerance_rad"].get<double>();
    for (const json &s : v["splined"]) {
      Check c(r, "splined " + s["what"].get<std::string>());
      const lens::SplinedLens l = lens::splined_lens_from_name(s["lensmodel"].get<std::string>());
      c.equal("name", l.name(), s["lensmodel"].get<std::string>());
      const auto intr = flat(s["intrinsics"]);
      for (size_t i = 0; i < s["points"].size(); i++) {
        const auto p = lens::splined_project(vec3(s["points"][i]), intr.data(), l);
        close_all(c, "pixel " + std::to_string(i), p.pixel, s["pixels"][i], tpx, false, "splined project px");
      }
      for (size_t i = 0; i < s["unproject_pixels"].size(); i++) {
        const auto ray = lens::splined_unproject(vec2(s["unproject_pixels"][i]), intr.data(), l);
        if (!c.truth("unproject " + std::to_string(i), ray.has_value())) continue;
        close_all(c, "ray " + std::to_string(i), *ray, s["unproject_rays"][i], trad, false, "splined unproject rad");
      }
    }
    for (const json &f : v["fisheye"]) {
      Check c(r, "fisheye " + f["what"].get<std::string>());
      const auto D = flat(f["D"]);
      for (size_t i = 0; i < f["points"].size(); i++) {
        const Vec2 q = lens::fisheye_project(vec3(f["points"][i]), mat3(f["K"]), {D[0], D[1], D[2], D[3]});
        close_all(c, "pixel " + std::to_string(i), q, f["pixels"][i], tpx, false, "fisheye project px");
      }
    }
  }
  {
    const json v = load(root / "opencv_projection_vectors.json");
    const double tol = v["tolerance"].get<double>();
    const int exact_n = v["exact_criteria"]["max_count"].get<int>();
    const double exact_eps = v["exact_criteria"]["epsilon"].get<double>();
    for (const json &cs : v["cases"]) {
      Check c(r, "opencv " + cs["calibration"].get<std::string>() + " " + cs["eye"].get<std::string>());
      const lens::Mat3 K = mat3(cs["K"]);
      const auto d = flat(cs["D"]);
      lens::Dist8 D{};
      for (size_t i = 0; i < 8 && i < d.size(); i++) D[i] = d[i];
      for (size_t i = 0; i < cs["pixels"].size(); i++) {
        const Vec2 px = vec2(cs["pixels"][i]);
        const Vec2 def = lens::opencv_undistort_point(px, K, D, nullptr, nullptr);
        close_all(c, "undistorted_default " + std::to_string(i), def, cs["undistorted_default"][i], tol, false,
                  "undistortPoints (normalised)");
        const Vec2 ex = lens::opencv_undistort_point(px, K, D, nullptr, nullptr, exact_n, exact_eps);
        close_all(c, "undistorted_exact " + std::to_string(i), ex, cs["undistorted_exact"][i], tol, false,
                  "undistortPointsIter (normalised)");
        const Vec2 back = lens::opencv_project(
            {cs["undistorted_exact"][i][0].get<double>(), cs["undistorted_exact"][i][1].get<double>(), 1.0}, K, D);
        close_all(c, "reprojected_exact " + std::to_string(i), back, cs["reprojected_exact"][i], tol, false,
                  "projectPoints px");
      }
      for (size_t i = 0; i < cs["rays"].size(); i++) {
        const Vec2 q = lens::opencv_project(vec3(cs["rays"][i]), K, D);
        close_all(c, "projected " + std::to_string(i), q, cs["projected"][i], tol, false, "projectPoints px");
      }
    }
  }
  {
    const json v = load(root / "eucm_vectors.json");
    const double tpx = v["tolerance_px"].get<double>(), trad = v["tolerance_rad"].get<double>();
    for (const json &m : v["models"]) {
      Check c(r, "eucm " + m["what"].get<std::string>());
      const auto pv = flat(m["params"]);
      const lens::EucmParams p = {pv[0], pv[1], pv[2], pv[3], pv[4], pv[5]};
      for (size_t i = 0; i < m["project"].size(); i++) {
        const json &e = m["project"][i];
        const auto q = lens::eucm_project(vec3(e["point"]), p);
        if (e["pixel"].is_null()) {
          c.truth("projected a point the model does not " + std::to_string(i), !q.has_value());
          continue;
        }
        if (c.truth("not projected " + std::to_string(i), q.has_value()))
          close_all(c, "pixel " + std::to_string(i), *q, e["pixel"], tpx, false, "eucm project px");
      }
      for (size_t i = 0; i < m["unproject"].size(); i++) {
        const json &e = m["unproject"][i];
        const auto ray = lens::eucm_unproject(vec2(e["pixel"]), p);
        if (e["ray"].is_null()) {
          c.truth("unprojected a pixel the model does not " + std::to_string(i), !ray.has_value());
          continue;
        }
        if (c.truth("not unprojected " + std::to_string(i), ray.has_value()))
          close_all(c, "ray " + std::to_string(i), *ray, e["ray"], trad, false, "eucm unproject rad");
      }
      for (size_t i = 0; i < m["jacobians"].size(); i++) {
        const json &e = m["jacobians"][i];
        const auto j = lens::eucm_jacobians(vec3(e["point"]), p);
        if (!c.truth("no jacobians " + std::to_string(i), j.has_value())) continue;
        std::vector<double> dp, dk;
        for (const auto &row : j->d_point) dp.insert(dp.end(), row.begin(), row.end());
        for (const auto &row : j->d_params) dk.insert(dk.end(), row.begin(), row.end());
        close_all(c, "d_point " + std::to_string(i), dp, e["d_point"], 1e-9, true, "eucm jacobian (rel)");
        close_all(c, "d_params " + std::to_string(i), dk, e["d_params"], 1e-9, true, "eucm jacobian (rel)");
      }
    }
  }
  {
    // Kannala-Brandt past 90 degrees and past theta_max (kb4_vectors.json, the reference's kb4_model)
    const json v = load(root / "kb4_vectors.json");
    const double tpx = v["tolerance_px"], trad = v["tolerance_rad"];
    for (const json &m : v["models"]) {
      Check c(r, "kb4 " + m["what"].get<std::string>());
      const auto kv = flat(m["k"]);
      const lens::K4 k{kv[0], kv[1], kv[2], kv[3]};
      const lens::Mat3 K = mat3(m["K"]);
      c.close("theta_max", lens::kb4_theta_max(k), m["theta_max"].get<double>(), 1e-12, false, "kb4 theta_max rad");
      for (size_t i = 0; i < m["points"].size(); i++) {
        const auto [q, covered] = lens::kb4_project(vec3(m["points"][i]), K, k);
        c.equal("covered " + std::to_string(i), covered, m["valid"][i].get<bool>());
        c.truth("finite pixel " + std::to_string(i), std::isfinite(q[0]) && std::isfinite(q[1]));
        close_all(c, "pixel " + std::to_string(i), q, m["pixels"][i], tpx, false, "kb4 project px");
      }
      for (size_t i = 0; i < m["unproject_pixels"].size(); i++) {
        const auto [ray, ok] = lens::kb4_unproject(vec2(m["unproject_pixels"][i]), K, k);
        if (!c.equal("ray valid " + std::to_string(i), ok, m["rays_valid"][i].get<bool>()) || !ok) continue;
        close_all(c, "ray " + std::to_string(i), ray, m["rays"][i], trad, false, "kb4 unproject rad");
      }
    }
  }
  {
    // a steep real splined lens (splined_steep_vectors.json, the reference's damped Newton)
    const json v = load(root / "splined_steep_vectors.json");
    const double trad = v["tolerance_rad"].get<double>();
    const lens::SplinedLens l = lens::splined_lens_from_name(v["lensmodel"].get<std::string>());
    for (const json &e : v["eyes"]) {
      Check c(r, "splined steep " + e["eye"].get<std::string>());
      const auto intr = flat(e["intrinsics"]);
      for (size_t i = 0; i < e["unproject_pixels"].size(); i++) {
        const auto ray = lens::splined_unproject(vec2(e["unproject_pixels"][i]), intr.data(), l);
        if (!c.equal("ray valid " + std::to_string(i), ray.has_value(), e["rays_valid"][i].get<bool>()) ||
            !ray)
          continue;
        close_all(c, "ray " + std::to_string(i), *ray, e["unproject_rays"][i], trad, false, "splined unproject rad");
      }
    }
  }
  return r;
}

}  // namespace depz::parity
