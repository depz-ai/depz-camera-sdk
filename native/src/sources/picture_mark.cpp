// SPDX-License-Identifier: Apache-2.0
#include "sources/picture_mark.hpp"

#include <algorithm>
#include <cstddef>

namespace depz::sources {

namespace {

constexpr std::string_view kWords = "DEPZ picture rows ";

// Calls seen(mark, segment) for each header segment; where the scan's mark stands, 0: no such header.
template <class Seen>
size_t header(std::string_view p, Seen &&seen) noexcept {
  const auto at = [p](size_t i) { return static_cast<unsigned char>(p[i]); };
  if (p.size() < 4 || at(0) != 0xFF || at(1) != 0xD8) return 0;
  for (size_t i = 2; i + 4 <= p.size() && at(i) == 0xFF;) {
    if (at(i + 1) == 0xFF) {  // a fill byte
      i++;
      continue;
    }
    if (at(i + 1) == 0xDA) return i;
    const size_t n = static_cast<size_t>(at(i + 2) << 8 | at(i + 3));
    if (n < 2 || i + 2 + n > p.size()) return 0;
    seen(at(i + 1), p.substr(i + 4, n - 2));
    i += 2 + n;
  }
  return 0;
}

}  // namespace

int32_t marked_rows(std::string_view payload) noexcept {
  int32_t rows = 0;
  const size_t scan = header(payload, [&rows](int mark, std::string_view s) {
    if (mark != 0xFE || s.substr(0, kWords.size()) != kWords || s.size() > kWords.size() + 5) return;
    int32_t v = 0;
    for (const char c : s.substr(kWords.size())) {
      if (c < '0' || c > '9') return;
      v = 10 * v + (c - '0');
    }
    rows = v;
  });
  return scan != 0 ? rows : 0;
}

std::string with_marked_rows(std::string jpeg, int32_t rows) {
  const size_t scan = header(jpeg, [](int, std::string_view) {});
  if (scan == 0 || rows <= 0) return jpeg;
  const std::string text = std::string(kWords) + std::to_string(rows);
  std::string segment = "\xFF\xFE";
  segment += '\0';
  segment += static_cast<char>(text.size() + 2);
  jpeg.insert(scan, segment + text);
  return jpeg;
}

std::array<int32_t, 4> picture_part(int32_t turn, int32_t w, int32_t h, int32_t rows) noexcept {
  if (turn == 90) return {0, 0, std::min(rows, w), h};
  if (turn == -90) return {std::max(w - rows, 0), 0, w, h};
  return {0, 0, w, std::min(rows, h)};
}

}  // namespace depz::sources
