// SPDX-License-Identifier: Apache-2.0
//
// The family `jpeg-end` (contracts/imaging/jpeg_end.json): which JPEG payloads are whole (start mark,
// end mark, restart marks), and that one that is not gives no picture, in colour, gray or reduced;
// one with a hole inside a restart interval none in colour.
#include <string>

#include "parity.hpp"
#include "sources/decode.hpp"

namespace depz::parity {

Result run_jpeg_end(const std::filesystem::path &contracts) {
  Result r;
  const json doc = load(contracts / "imaging" / "jpeg_end.json");
  const int32_t w = doc.at("width"), h = doc.at("height");
  auto value = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
  for (const json &cs : doc.at("cases")) {
    Check c(r, cs.at("what").get<std::string>());
    const std::string hex = cs.at("hex");
    std::string bytes;
    for (size_t i = 0; i + 1 < hex.size(); i += 2)
      bytes.push_back(static_cast<char>((value(hex[i]) << 4) | value(hex[i + 1])));
    const bool decodes = cs.at("decodes"), decodes_gray = cs.at("decodes_gray");
    c.equal("whole", sources::jpeg_is_whole(bytes), cs.at("whole").get<bool>());
    const sources::Bgr bgr = sources::decode_to_bgr(bytes, "MJPG", w, h, {}, true, 0, 0);
    c.equal("decodes in colour", !bgr.empty(), decodes);
    if (!bgr.empty()) c.truth("its size", bgr.width == w && bgr.height == h);
    for (const int reduce : {1, 8})
      c.equal("decodes in gray, reduce " + std::to_string(reduce),
              !sources::decode_to_gray(bytes, "MJPG", w, h, {}, true, reduce).data.empty(), decodes_gray);
  }
  return r;
}

}  // namespace depz::parity
