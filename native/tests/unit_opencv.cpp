// SPDX-License-Identifier: Apache-2.0
//
// The OpenCV this build links is the one cmake/OpenCV.cmake asked for: 4.14.0, its own
// libjpeg-turbo, and the JPEG decoder's SIMD as configured (DEPZ_OPENCV_JPEG_SIMD).
// Decoding must be bit-exact either way; the parity family `recording` checks it
// (decoded_sha256), and this test says which of the two a run checked
// (ctest -L jpeg-simd / -L jpeg-no-simd).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <opencv2/core/utility.hpp>
#include <opencv2/core/version.hpp>
#include <regex>
#include <string>

TEST_CASE("the OpenCV of cmake/OpenCV.cmake") {
  CHECK(std::string(CV_VERSION) == "4.14.0");
  const std::string info = cv::getBuildInformation();
  CHECK(info.find("build-libjpeg-turbo") != std::string::npos);
  // the JPEG block of the build summary: "SIMD Support Request: NO" when it was not
  // asked for, else "SIMD Support: YES" or "NO" (what libjpeg-turbo's build found)
  const size_t at = info.find("JPEG:");
  REQUIRE(at != std::string::npos);
  const std::string block = info.substr(at, 400);
  std::smatch m;
  const bool simd = std::regex_search(block, m, std::regex(R"(SIMD Support:\s*YES)"));
  MESSAGE("libjpeg-turbo SIMD: " << std::string(simd ? "yes" : "no"));
  CHECK(simd == static_cast<bool>(DEPZ_JPEG_SIMD));
}
