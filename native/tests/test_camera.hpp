// SPDX-License-Identifier: Apache-2.0
// The camera a live test may open: the one DEPZ_TEST_CAMERA_SERIAL names, never one of the two
// no test may touch (the root conftest.py's NEVER_A_TEST_CAMERA), whatever is set.
#pragma once

#include <cctype>
#include <string>

// ``text``: a serial, or a text with one in it (a camera's name, its USB serial number).
inline bool no_test_may_touch(const char *text) {
  std::string s = text == nullptr ? "" : text;
  for (char &c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return s.find("RN8P7C9IN2") != std::string::npos || s.find("CUF0JU4F9C") != std::string::npos;
}
