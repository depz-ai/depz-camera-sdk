// SPDX-License-Identifier: Apache-2.0
//
// The family `decode-gray` (contracts/imaging/decode_gray.json): the recorded answers of
// FrameSource.decode_to_gray, the recalibration's decode. For each payload (MJPG,
// YUYV; stereo, mono; an odd size), eye layout and reduce: the size, the sha256 of
// the rows (exact) and the mean (within mean_tolerance); payloads that decode to
// nothing; a reduce other than 1, 2, 4 or 8 refused with invalid_argument.
#include <array>
#include <cmath>
#include <map>
#include <string>

#include "common/abi.hpp"
#include "parity.hpp"
#include "sha256.hpp"
#include "sources/decode.hpp"

namespace fs = std::filesystem;

namespace depz::parity {

namespace {

std::string unhex(const std::string &text) {
  std::string out;
  out.reserve(text.size() / 2);
  auto value = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
  for (size_t i = 0; i + 1 < text.size(); i += 2)
    out.push_back(static_cast<char>((value(text[i]) << 4) | value(text[i + 1])));
  return out;
}

struct Payload {
  std::string fourcc, bytes;
  int32_t width = 0, height = 0;
  bool stereo = true;
};

void compare(Check &c, const sources::Gray &got, const json &want, double tolerance) {
  if (want.is_null()) {
    c.truth("decodes to nothing", got.empty());
    return;
  }
  if (!c.truth("decodes", !got.empty())) return;
  c.equal("hw", json({got.height, got.width}), want.at("hw"));
  const std::string_view rows(reinterpret_cast<const char *>(got.data.data()), got.data.size());
  c.equal("sha256", sha256_hex(rows), want.at("sha256").get<std::string>());
  double sum = 0;
  for (unsigned char v : got.data) sum += v;
  c.close("mean", sum / static_cast<double>(got.data.size()), want.at("mean").get<double>(), tolerance, false,
          "mean (levels)");
}

}  // namespace

Result run_decode_gray(const fs::path &contracts) {
  Result r;
  const json doc = load(contracts / "imaging" / "decode_gray.json");
  const double tolerance = doc.at("mean_tolerance");
  std::map<std::string, Payload> payloads;
  for (const json &p : doc.at("payloads"))
    payloads[p.at("name")] = {p.at("fourcc"), unhex(p.at("hex")), p.at("width"), p.at("height"), p.at("stereo")};
  for (const json &cs : doc.at("cases")) {
    const Payload &p = payloads.at(cs.at("payload"));
    const sources::EyeLayout eyes{cs.at("eye_rotations_deg").get<std::array<int32_t, 2>>(), cs.at("eyes_swapped")};
    const int reduce = cs.at("reduce");
    Check c(r, cs.at("payload").get<std::string>() + " eyes " + cs.at("eye_rotations_deg").dump() +
                   (eyes.swapped ? " swapped" : "") + " reduce " + std::to_string(reduce));
    compare(c, sources::decode_to_gray(p.bytes, p.fourcc, p.width, p.height, eyes, p.stereo, reduce),
            cs.at("gray"), tolerance);
  }
  for (const json &cs : doc.at("nothing")) {
    Check c(r, "nothing: " + cs.at("what").get<std::string>() + " reduce " + std::to_string(cs.at("reduce").get<int>()));
    compare(c,
            sources::decode_to_gray(unhex(cs.at("hex")), cs.at("fourcc").get<std::string>(), cs.at("width"),
                                    cs.at("height"), {}, cs.at("stereo"), cs.at("reduce")),
            cs.at("gray"), tolerance);
  }
  const Payload &jpeg = payloads.at("stereo-mjpg");
  const Payload &yuyv = payloads.at("stereo-yuyv");
  for (const json &cs : doc.at("refused")) {
    const std::string fourcc = cs.at("fourcc");
    const int reduce = cs.at("reduce");
    Check c(r, "refused: " + fourcc + " reduce " + std::to_string(reduce));
    const Payload &p = fourcc == "YUYV" ? yuyv : jpeg;
    try {
      (void)sources::decode_to_gray(p.bytes, p.fourcc, p.width, p.height, {}, p.stereo, reduce);
      c.fail("taken");
    } catch (const detail::DepzError &e) {
      c.equal("code", std::string(depz_status_name(e.code())), cs.at("error").get<std::string>());
    }
  }
  return r;
}

}  // namespace depz::parity
