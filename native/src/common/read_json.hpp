// SPDX-License-Identifier: Apache-2.0
//
// Reading JSON that somebody else wrote: a recording, a calibration file, a server's answer, a file in
// a cache folder. nlohmann/json parses any depth, but copies, compares and writes a value by recursion,
// so a document nested some ten thousand levels deep would use up the stack and end the program. Here
// it is an ordinary parse error, like any other damage.
#pragma once

#include <istream>
#include <iterator>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>

namespace depz {

// Far more than any document of ours has (a calibration: 8).
inline constexpr int kMaxJsonDepth = 256;

// Where the text goes deeper than kMaxJsonDepth; npos: nowhere. Brackets inside texts do not count.
inline size_t json_too_deep(std::string_view text) noexcept {
  int depth = 0;
  bool quoted = false;
  for (size_t i = 0; i < text.size(); i++) {
    const char c = text[i];
    if (quoted) {
      if (c == '\\') i++;
      else if (c == '"') quoted = false;
    } else if (c == '"') {
      quoted = true;
    } else if (c == '[' || c == '{') {
      if (++depth > kMaxJsonDepth) return i;
    } else if (c == ']' || c == '}') {
      depth--;
    }
  }
  return std::string_view::npos;
}

// As J::parse(text): throws J::parse_error.
template <class J>
J read_json(std::string_view text) {
  if (const size_t at = json_too_deep(text); at != std::string_view::npos)
    throw J::parse_error::create(101, at + 1, "nested deeper than " + std::to_string(kMaxJsonDepth) + " levels", nullptr);
  return J::parse(text.begin(), text.end());
}

// As J::parse(text, nullptr, false): what is not JSON is "discarded".
template <class J>
J try_read_json(std::string_view text) {
  if (json_too_deep(text) != std::string_view::npos) return J(J::value_t::discarded);
  return J::parse(text.begin(), text.end(), nullptr, false);
}

inline std::string text_of(std::istream &in) { return {std::istreambuf_iterator<char>(in), {}}; }

}  // namespace depz
