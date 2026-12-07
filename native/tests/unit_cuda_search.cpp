// SPDX-License-Identifier: Apache-2.0
//
// Where a CUDA line's libraries are looked for and the reason when they are not there
// (engines/cuda_search.hpp; the reference's cuda_libs.path_search_dirs / unlisted_install_dirs /
// missing_runtime_message): the onnx plugin's build and the loader's describe share them. On
// Windows, the loader's library_file finds a library in PATH's absolute folders as the build's
// probe loads it from there, never from a relative entry (F-win-26). Every system.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

#include "common/u8path.hpp"
#include "engines/cuda_search.hpp"
#include "engines/loader.hpp"

#if defined(_WIN32)
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace {

namespace fs = std::filesystem;

fs::path touch(const fs::path &file) {
  fs::create_directories(file.parent_path());
  std::ofstream(file).put('\0');
  return file.parent_path().lexically_normal().make_preferred();
}

std::string u8s(const fs::path &p) { return depz::u8::str(p); }

// A folder of this process alone (parallel ctest runs: the pid and a random value).
fs::path unique_temp(const char *stem) {
#if defined(_WIN32)
  const unsigned long pid = GetCurrentProcessId();
#else
  const unsigned long pid = static_cast<unsigned long>(getpid());
#endif
  std::random_device rd;
  return fs::temp_directory_path() /
         (std::string(stem) + std::to_string(pid) + "-" + std::to_string(rd()) + "-" + std::to_string(rd()));
}

}  // namespace

TEST_CASE("cuda search: the PATH folders searched are absolute ones only") {
  // F-libdisc-08 review: an empty, "." or relative entry names the current folder of the program
  // the SDK is in; a DLL put there must never load (the reference's path_search_dirs).
  const std::string win = ".;;bin;C:\\CUDA\\bin\\x64; \"D:/cudnn/x64\" ;\\\\srv\\share\\x;\\no-drive;C:rel;c:\\";
  CHECK(depz::engines::path_search_dirs(win, ';', true) ==
        std::vector<std::string>{"C:\\CUDA\\bin\\x64", "D:/cudnn/x64", "\\\\srv\\share\\x", "c:\\"});
  CHECK(depz::engines::path_search_dirs(".::lib:/usr/lib:/opt/x", ':', false) ==
        std::vector<std::string>{"/usr/lib", "/opt/x"});
}

TEST_CASE("cuda search: NVIDIA's installers' folders not on PATH (the reference's unlisted_install_dirs)") {
  const fs::path base = unique_temp("depz-unlisted-");
  // a Program Files folder outside every ANSI code page (UTF-8 in, UTF-8 out)
  const fs::path pf = base / depz::u8::path("Program Files \xC3\x9Cn\xC3\xAF \xD0\x9F\xD1\x80\xD0\xBE\xD0\xB3");
  const std::string pfs = u8s(pf);
  const auto cudnn13 = touch(pf / "NVIDIA/CUDNN/v9.29/bin/13.5/x64/cudnn64_9.dll");
  const auto cudnn12 = touch(pf / "NVIDIA/CUDNN/v9.29/bin/12.9/x64/cudnn64_9.dll");
  const auto toolkit = touch(pf / "NVIDIA GPU Computing Toolkit/CUDA/v13.2/bin/x64/cublasLt64_13.dll");
  touch(pf / "NVIDIA GPU Computing Toolkit/CUDA/v13.2/bin/cudart64_13.dll");  // holds none missing
  const std::vector<std::string> missing = {"cublasLt64_13.dll", "cudnn64_9.dll"};
#if defined(_WIN32)
  const bool windows = true;
#else
  const bool windows = false;
#endif
  auto sorted = std::vector<std::string>{u8s(cudnn13), u8s(toolkit)};
  std::sort(sorted.begin(), sorted.end());
  CHECK(depz::engines::unlisted_install_dirs(13, missing, pfs, "", ';', windows) == sorted);
  CHECK(depz::engines::unlisted_install_dirs(13, missing, pfs, u8s(toolkit) + ";x", ';', windows) ==
        std::vector<std::string>{u8s(cudnn13)});
  CHECK(depz::engines::unlisted_install_dirs(13, {"cublasLt64_13.dll"}, pfs, "", ';', windows) ==
        std::vector<std::string>{u8s(toolkit)});
  CHECK(depz::engines::unlisted_install_dirs(12, missing, pfs, "", ';', windows) ==
        std::vector<std::string>{u8s(cudnn12)});
  CHECK(depz::engines::unlisted_install_dirs(13, missing, "", "", ';', windows).empty());
  std::error_code ec;
  fs::remove_all(base, ec);
}

TEST_CASE("cuda search: the missing libraries' reason (the reference's missing_runtime_message)") {
  const std::string install = "depz engines install cuda13-bundled";
  CHECK(depz::engines::missing_runtime_message(13, {"cublasLt64_13.dll", "cudnn64_9.dll"}, true, install, {}) ==
        "CUDA 13 runtime libraries not loadable: cublasLt64_13.dll, cudnn64_9.dll; install them with depz engines "
        "install cuda13-bundled, or install NVIDIA's CUDA 13 Toolkit and cuDNN 9 for CUDA 13 with their DLL folders "
        "on PATH");
  const auto lin = depz::engines::missing_runtime_message(12, {"libcudnn.so.9"}, false, install, {});
  const std::string lin_end = "with their library folders on the loader's path (ldconfig or LD_LIBRARY_PATH)";
  CHECK(lin.size() > lin_end.size());
  CHECK(lin.compare(lin.size() - lin_end.size(), lin_end.size(), lin_end) == 0);
  const auto off = depz::engines::missing_runtime_message(13, {"cudnn64_9.dll"}, true, install, {"C:\\a\\x64", "C:\\b"});
  const std::string off_end = " (installed but not on PATH: C:\\a\\x64; C:\\b)";
  CHECK(off.size() > off_end.size());
  CHECK(off.compare(off.size() - off_end.size(), off_end.size(), off_end) == 0);
}

#if defined(_WIN32)
TEST_CASE("cuda search: Windows: describe finds a library in PATH's absolute folders, never a relative one") {
  // F-win-26: the build's probe loads cuBLAS-Lt / cuDNN from PATH's absolute folders after the
  // safe search (a CUDA Toolkit puts its bin there); describe found them only in the program's
  // folder and System32, and said "not found" where the build runs.
  const fs::path base = unique_temp("depz-libfile-");
  const fs::path cwd = base / "cwd";
  const fs::path good = base / depz::u8::path("\xD0\x9F\xD1\x80\xD0\xBE\xD0\xB3 abs");  // non-ASCII
  const char *name = "depz_libfile_test_64_9.dll";
  touch(cwd / name);
  touch(cwd / "rel" / name);
  touch(good / name);
  const fs::path before = fs::current_path();
  fs::current_path(cwd);
  CHECK(depz::engines::library_file(name, "", "").empty());
  CHECK(depz::engines::library_file(name, "", ".;rel;;").empty());  // the current folder: never
  CHECK(fs::equivalent(depz::u8::path(depz::engines::library_file(name, "", ".;rel;" + u8s(good) + ";" + u8s(cwd))),
                       good / name));
  fs::current_path(before);
  std::error_code ec;
  fs::remove_all(base, ec);
}
#endif
