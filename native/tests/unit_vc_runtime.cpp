// SPDX-License-Identifier: Apache-2.0
//
// windows_load_error (engines/vc_runtime.hpp): a plugin or runtime that does not load on Windows
// because the Microsoft Visual C++ runtime is missing (126) or older than 14.40 (1114, 126) says
// so and names the redistributable; any other failure keeps the loader's own words (field test
// F-win-07 / F-win-08: "LoadLibraryExW failed: 126" alone on a PC without the redistributable).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <string>

#include "engines/vc_runtime.hpp"

using depz::engines::VcRuntime;
using depz::engines::windows_load_error;

TEST_CASE("the runtime not installed: 126 names it, the missing file and the redistributable") {
  const std::string s = windows_load_error(126, VcRuntime{false, "msvcp140.dll", 0, 0});
  CHECK(s.rfind("LoadLibraryExW failed: 126 (", 0) == 0);
  CHECK(s.find("Microsoft Visual C++ runtime is not installed: msvcp140.dll not found") != std::string::npos);
#if defined(_M_ARM64)
  CHECK(s.find("Redistributable 2015-2022 arm64, 14.40 or newer: https://aka.ms/vs/17/release/vc_redist.arm64.exe") !=
        std::string::npos);
#else
  CHECK(s.find("Redistributable 2015-2022 x64, 14.40 or newer: https://aka.ms/vs/17/release/vc_redist.x64.exe") !=
        std::string::npos);
#endif
}

TEST_CASE("an older runtime (an app-local 14.36): 1114 and 126 name its version and the fix") {
  for (unsigned long code : {1114UL, 126UL}) {
    const std::string s = windows_load_error(code, VcRuntime{true, "", 14, 36});
    CHECK(s.find("msvcp140.dll 14.36, is older than the 14.40") != std::string::npos);
    CHECK(s.find(depz::engines::kVcRedistUrl) != std::string::npos);
  }
}

TEST_CASE("a current runtime or another error: the loader's words only") {
  CHECK(windows_load_error(126, VcRuntime{true, "", 14, 44}) == "LoadLibraryExW failed: 126");
  CHECK(windows_load_error(1114, VcRuntime{true, "", 0, 0}) == "LoadLibraryExW failed: 1114");
  CHECK(windows_load_error(193, VcRuntime{false, "msvcp140.dll", 0, 0}) == "LoadLibraryExW failed: 193");
  CHECK(windows_load_error(1114, VcRuntime{false, "msvcp140.dll", 0, 0}) == "LoadLibraryExW failed: 1114");
}

#if defined(_WIN32)
TEST_CASE("this process's runtime (a test machine has the redistributable): found, 14.40 or newer") {
  const VcRuntime vc = depz::engines::vc_runtime_now();
  CHECK(vc.found);
  CHECK((vc.major > 14 || (vc.major == 14 && vc.minor >= 40)));
}
#endif
