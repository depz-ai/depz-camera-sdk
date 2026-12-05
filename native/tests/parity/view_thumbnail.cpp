// SPDX-License-Identifier: Apache-2.0
//
// The family `view-thumbnail` (contracts/imaging/view_thumbnail.json): the
// recalibration's 32 x 18 view thumbnail (cv::resize INTER_AREA) of each case's
// image, byte for byte; each image also inside a wider buffer (a stride).
#include <string>
#include <vector>

#include "parity.hpp"
#include "sources/view_thumbnail.hpp"

namespace fs = std::filesystem;

namespace depz::parity {

namespace {

// The case's image: tools/imaging/make_thumbnail_vectors.py's formulas.
uint8_t pixel(const std::string &pattern, int64_t x, int64_t y, int64_t seed) {
  if (pattern == "gradient") return static_cast<uint8_t>((7 * x + 3 * y) % 256);
  if (pattern == "blocks") return static_cast<uint8_t>(20 + 200 * ((x / 16 + y / 16) % 2));
  const uint64_t h = (static_cast<uint64_t>(x * 73856093) ^ static_cast<uint64_t>(y * 19349663) ^
                      static_cast<uint64_t>(seed * 83492791)) &
                     0xFFFFFFFFu;
  return static_cast<uint8_t>((h >> 11) & 255);
}

std::string hex(const sources::ViewThumbnail &t) {
  static const char *digits = "0123456789abcdef";
  std::string out;
  for (uint8_t v : t) {
    out += digits[v >> 4];
    out += digits[v & 15];
  }
  return out;
}

}  // namespace

Result run_view_thumbnail(const fs::path &contracts) {
  Result r;
  const json doc = load(contracts / "imaging" / "view_thumbnail.json");
  {
    Check c(r, "size");
    c.equal("size", json({sources::kThumbWidth, sources::kThumbHeight}), doc.at("size"));
  }
  for (const json &cs : doc.at("cases")) {
    const std::string pattern = cs.at("pattern");
    const int32_t w = cs.at("width"), h = cs.at("height");
    const int64_t seed = cs.at("seed");
    Check c(r, pattern + " " + std::to_string(w) + "x" + std::to_string(h));
    const int64_t stride = w + 13;  // the image inside a wider buffer
    std::vector<uint8_t> img(static_cast<size_t>(stride * h), 0xEE);
    for (int32_t y = 0; y < h; y++)
      for (int32_t x = 0; x < w; x++) img[static_cast<size_t>(y * stride + x)] = pixel(pattern, x, y, seed);
    c.equal("thumbnail", hex(sources::view_thumbnail(img.data(), w, h, stride)), cs.at("thumbnail_hex").get<std::string>());
  }
  return r;
}

}  // namespace depz::parity
