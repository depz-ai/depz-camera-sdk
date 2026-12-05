// SPDX-License-Identifier: Apache-2.0
//
// Numbers as text in the "C" locale, whatever the process's (a program that calls
// setlocale(LC_ALL, "") in de_DE has "," as its decimal point; Python's float() and
// its formatting never do). Every native path that reads a double from text or writes
// one with printf goes through these; the shortest round-trip rendering is
// py_repr.hpp's float_repr (std::to_chars) and nlohmann's dump, neither of which
// reads the locale.
//
// Internal: never installed.
#pragma once

#include <locale.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#if defined(__APPLE__)
#include <xlocale.h>
#endif

namespace depz::cnum {

// strtod in the "C" locale: the correctly rounded value, errno ERANGE on an overflow
// (+-inf) or an underflow, *end after the last character read.
// (std::from_chars(double) would do, but Apple's libc++ has none.)
inline double strtod(const char *s, char **end) noexcept {
#if defined(_WIN32)
  static const _locale_t c = _create_locale(LC_ALL, "C");
  return _strtod_l(s, end, c);
#else
  static const locale_t c = newlocale(LC_ALL_MASK, "C", static_cast<locale_t>(0));
  return strtod_l(s, end, c);
#endif
}

// The whole of text as a double in the "C" locale (std::stod's contract without the
// exceptions): false when text is empty or has anything after the number.
inline bool parse(const std::string &text, double *out) noexcept {
  if (text.empty()) return false;
  char *end = nullptr;
  const double v = strtod(text.c_str(), &end);
  if (end != text.c_str() + text.size()) return false;
  *out = v;
  return true;
}

// snprintf of one double with a printf format ("%g", "%.*f" with its precision), the
// decimal point "." whatever the locale's (printf has no _l form on glibc).
inline std::string printf_double(const char *format, double x, int precision = -1) {
  char buf[512];
  if (precision >= 0)
    std::snprintf(buf, sizeof buf, format, precision, x);
  else
    std::snprintf(buf, sizeof buf, format, x);
  std::string s(buf);
  const char *point = localeconv()->decimal_point;
  if (point != nullptr && std::strcmp(point, ".") != 0 && point[0] != '\0') {
    const size_t at = s.find(point);
    if (at != std::string::npos) s.replace(at, std::strlen(point), ".");
  }
  return s;
}

}  // namespace depz::cnum
