// SPDX-License-Identifier: Apache-2.0
//
// What a family of the parity harness reports, the checks a runner makes with,
// and how the closed part (depz-camera-sdk-native-private) gives the harness the
// runners of its own families: a build with the closed part links its parity
// runners into the harness (DEPZ_PARITY_CLOSED) and the harness asks them by
// family name. A build of the open tree alone reports those families "closed
// part not in this build: skipped".
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <nlohmann/json.hpp>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "finite_compare.hpp"

namespace depz::parity {

using json = nlohmann::json;

struct Result {
  size_t passed = 0, failed = 0;  // vectors (the items the family counts)
  // Vectors of the family that this port does not run on purpose (the reference's
  // writers, which are tools and never ported), with why: counted, not failed.
  size_t not_ported = 0;
  // Vectors this run cannot compare here, with why in the notes: a device or a
  // vendor file this machine lacks (an engine family's GPU / NPU runs, its wheel
  // absent), or closed code in a family that runs in a build without the closed part.
  size_t skipped = 0;
  // Why those are skipped; empty: the family's notes that say "skipped", "not compared"
  // or "not usable" (the runners of devices and vendor files) become it.
  std::string skipped_why;
  std::vector<std::string> failures;
  std::vector<std::string> notes;
  std::map<std::string, double> max_error;  // per quantity: the largest error seen (its unit: the quantity's)
};

using Runner = std::function<Result(const std::filesystem::path &contracts)>;

// Base64 (RFC 4648) of the vectors; padding and line breaks skipped.
inline std::vector<uint8_t> base64(const std::string &text) {
  auto value = [](char c) -> int {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
  };
  std::vector<uint8_t> out;
  uint32_t acc = 0;
  int bits = 0;
  for (char c : text) {
    const int v = value(c);
    if (v < 0) continue;  // '=' padding
    acc = (acc << 6) | static_cast<uint32_t>(v);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out.push_back(static_cast<uint8_t>((acc >> bits) & 0xFF));
    }
  }
  return out;
}

// A number of the vectors: NaN and the infinities are the strings "nan", "inf", "-inf"; a
// bool is 1 or 0.
inline double number(const json &j) {
  if (j.is_string()) {
    const std::string s = j;
    if (s == "nan") return NAN;
    if (s == "inf") return INFINITY;
    if (s == "-inf") return -INFINITY;
    throw std::invalid_argument("not a number of the vectors: " + s);
  }
  if (j.is_boolean()) return j.get<bool>() ? 1.0 : 0.0;
  return j.get<double>();
}

inline json load(const std::filesystem::path &p) {
  std::ifstream in(p);
  return json::parse(in);
}

// The checks of one vector: each comparison records its error; the vector
// passes when every comparison did.
class Check {
 public:
  Check(Result &r, std::string where) : r_(r), where_(std::move(where)) {}
  ~Check() {
    if (ok_) r_.passed++;
    else r_.failed++;
  }
  Check(const Check &) = delete;
  Check &operator=(const Check &) = delete;

  // |got - want| <= tol (abs) or tol * max(1, |want|) (rel), both finite (finite_compare.hpp).
  // A non-finite `want` is the contract's own: a JSON number is finite, so the runner decoded it
  // from the contract's explicit encoding (estimator_vectors: "null where the reference has NaN");
  // there `got` must be the same non-finite class (both NaN, the same infinity). Any other
  // non-finite value, a `got` against a finite `want` above all, is a mismatch.
  bool close(const std::string &what, double got, double want, double tol, bool rel = false,
             const std::string &quantity = "") {
    if (!std::isfinite(want) && same_nonfinite(got, want)) return true;
    const double err = abs_diff(got, want);  // +inf when either side is not finite
    const double scaled = rel && std::isfinite(err) ? err / std::max(1.0, std::fabs(want)) : err;
    note(quantity.empty() ? what : quantity, scaled);
    if (std::isfinite(scaled) && scaled <= tol) return true;
    std::ostringstream m;
    m.precision(17);
    m << what << ": " << got << " != " << want << " (error " << scaled << ", tolerance " << tol << ")";
    return fail(m.str());
  }
  template <class T, class U>
  bool equal(const std::string &what, const T &got, const U &want) {
    if (got == want) return true;
    std::ostringstream m;
    m << what << ": " << got << " != " << want;
    return fail(m.str());
  }
  bool truth(const std::string &what, bool ok) { return ok ? true : fail(what); }
  bool fail(const std::string &msg) {
    if (r_.failures.size() < 50) r_.failures.push_back(where_ + ": " + msg);
    ok_ = false;
    return false;
  }
  void note(const std::string &quantity, double err) {
    double &m = r_.max_error[quantity];
    m = std::max(m, err);
  }
  bool ok() const noexcept { return ok_; }

 private:
  Result &r_;
  std::string where_;
  bool ok_ = true;
};

// Every number of a (nested) JSON array, in order.
inline std::vector<double> flat(const json &j) {
  std::vector<double> out;
  if (j.is_array()) {
    for (const auto &v : j) {
      const auto sub = flat(v);
      out.insert(out.end(), sub.begin(), sub.end());
    }
  } else {
    out.push_back(j.get<double>());
  }
  return out;
}

// Every number of got against want (as many), relative to max(1, |want|) or absolute.
template <class Seq>
bool close_all(Check &c, const std::string &what, const Seq &got, const json &want, double tol, bool rel,
               const std::string &quantity) {
  const std::vector<double> w = flat(want);
  if (!c.equal(what + " size", static_cast<size_t>(std::size(got)), w.size())) return false;
  bool ok = true;
  size_t i = 0;
  for (const auto &g : got) {
    ok = c.close(what + "[" + std::to_string(i) + "]", static_cast<double>(g), w[i], tol, rel, quantity) && ok;
    i++;
  }
  return ok;
}

// The open runners (tests/parity/*.cpp).
Result run_camera_timing(const std::filesystem::path &contracts);
Result run_usbfs(const std::filesystem::path &contracts);
Result run_camera_models(const std::filesystem::path &contracts);
Result run_calibration_api(const std::filesystem::path &contracts);
Result run_cache_dir(const std::filesystem::path &contracts);
Result run_metrics(const std::filesystem::path &contracts);
Result run_camera_listing(const std::filesystem::path &contracts);
Result run_camera_family_modes(const std::filesystem::path &contracts);
Result run_camera_family_controls(const std::filesystem::path &contracts);
Result run_classical_depth(const std::filesystem::path &contracts);
Result run_model_catalog(const std::filesystem::path &contracts);
Result run_scale_fit(const std::filesystem::path &contracts);
Result run_engine_slugs(const std::filesystem::path &contracts);
Result run_controls(const std::filesystem::path &contracts);
Result run_lens_models(const std::filesystem::path &contracts);
Result run_frame_block(const std::filesystem::path &contracts);
Result run_frame_info(const std::filesystem::path &contracts);
Result run_recording(const std::filesystem::path &contracts);
Result run_view_thumbnail(const std::filesystem::path &contracts);
Result run_filters(const std::filesystem::path &contracts);
Result run_postprocess(const std::filesystem::path &contracts);
Result run_stage_failure(const std::filesystem::path &contracts);
Result run_photo(const std::filesystem::path &contracts);
Result run_pipeline_config(const std::filesystem::path &contracts);
Result run_canvas(const std::filesystem::path &contracts);
Result run_frame_calibration(const std::filesystem::path &contracts);
Result run_filters_ceiling(const std::filesystem::path &contracts);
Result run_pipeline_corrections(const std::filesystem::path &contracts);
Result run_decode_gray(const std::filesystem::path &contracts);
Result run_decode_nv12(const std::filesystem::path &contracts);
Result run_jpeg_end(const std::filesystem::path &contracts);
Result run_start_pictures(const std::filesystem::path &contracts);
// camera-resolve's open_failures (open_failures.cpp), into r: a part of camera-resolve,
// whose cases are the closed part's (the calibration read)
void run_open_failures(const json &doc, Result &r);

// recording.cpp, for the closed family recording-live: what the native Matroska reader
// reads of a recording (the vectors' "container", without the volatile tags), and the
// first difference of two JSON values ("" when equal; numbers by value).
json recording_container_facts(const std::string &path, const json &volatile_tags);
json recording_container_wanted(const json &container, const json &volatile_tags);
std::string recording_diff(const json &got, const json &want);

// A stereo pair of contracts/imaging/classical_depth.json (classical_depth.cpp): a case's
// "picture" (a formula, or "sample": the vectors' "sample"), BGR rows `stride` bytes apart.
struct StereoPair {
  std::vector<uint8_t> left, right;
  int64_t stride = 0;
};
StereoPair classical_picture(const json &picture, const json &sample, int32_t w, int32_t h);

}  // namespace depz::parity

// Filled by the closed part's parity runners (its tests/parity_closed.cpp).
void depz_private_parity_runners(std::map<std::string, depz::parity::Runner> &out);
