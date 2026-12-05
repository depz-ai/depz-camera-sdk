// SPDX-License-Identifier: Apache-2.0
//
// put_folder_on_path (engines/dll_path.hpp): on Windows a preloaded library's folder goes onto this
// process's PATH once, ahead of the rest, and nothing else of PATH changes (cuDNN loads its
// sub-libraries by name; the reference's cuda_runtime.py prepends the same folders). Elsewhere
// PATH is left exactly as it was.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cstdlib>
#include <string>

#include "engines/dll_path.hpp"

#if defined(_WIN32)
#include <windows.h>
#endif

namespace {

std::string path_now() {
#if defined(_WIN32)
  const DWORD n = GetEnvironmentVariableA("PATH", nullptr, 0);
  std::string s(n > 0 ? n - 1 : 0, '\0');
  if (n > 0) GetEnvironmentVariableA("PATH", s.data(), n);
  return s;
#else
  const char *p = std::getenv("PATH");
  return p ? p : "";
#endif
}

}  // namespace

TEST_CASE("a preloaded library's folder on PATH: Windows once, first; elsewhere nothing") {
  const std::string before = path_now();
#if defined(_WIN32)
  const std::string dir = "C:\\depz-unit-dll-path\\cudnn\\bin";
  depz::engines::put_folder_on_path(dir + "\\cudnn64_9.dll");
  const std::string once = path_now();
  CHECK(once == dir + ";" + before);
  // the same folder again, another file, another letter case, the other slash: unchanged
  depz::engines::put_folder_on_path(dir + "\\cudnn_graph64_9.dll");
  depz::engines::put_folder_on_path("c:\\DEPZ-unit-dll-path\\CUDNN\\bin\\cudnn_ops64_9.dll");
  CHECK(path_now() == once);
  // the C runtime's copy agrees with the process environment
  const char *crt = std::getenv("PATH");
  REQUIRE(crt != nullptr);
  CHECK(std::string(crt) == once);
  // a bare name has no folder: nothing
  depz::engines::put_folder_on_path("nvcuda.dll");
  CHECK(path_now() == once);
  _putenv_s("PATH", before.c_str());
#else
  depz::engines::put_folder_on_path("/opt/depz-unit-dll-path/cudnn/lib/libcudnn.so.9");
  CHECK(path_now() == before);
#endif
}
