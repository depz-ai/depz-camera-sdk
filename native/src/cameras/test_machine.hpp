// SPDX-License-Identifier: Apache-2.0
//
// TESTS ONLY (c_api.md section 7): the computer a test states in place of the one it runs on.
//
// DEPZ_TEST_MACHINE_ROOT: a folder read as "/" for the files that say which computer this is
//   (proc/device-tree/model and compatible, a board's own files as etc/nv_tegra_release), on every
//   system; a folder without them is a computer of no board. Read at every call.
// DEPZ_TEST_GPU_ARCH: the arch of GPU 0 ("sm_86") in place of the driver's answer; "none": no
//   NVIDIA GPU. The driver library is not loaded.
//
// Unset or empty: this computer. They decide only what the library ANSWERS about a computer (its
// board, a model's support, sizes, default and plan). What it downloads, creates or loads is always
// for the computer it runs on: ThisComputer. Header only: libdepz and libdepz_inference each have
// their own.
#pragma once

#include <optional>
#include <string>

#include "common/u8path.hpp"

namespace depz::cameras {

// While one lives, this thread reads the computer it runs on, whatever a test states.
class ThisComputer {
 public:
  ThisComputer() { ++depth(); }
  ~ThisComputer() { --depth(); }
  ThisComputer(const ThisComputer &) = delete;
  ThisComputer &operator=(const ThisComputer &) = delete;
  static bool asked() { return depth() > 0; }

 private:
  static int &depth() {
    static thread_local int n = 0;
    return n;
  }
};

inline std::optional<std::string> test_machine_root() {
  if (ThisComputer::asked()) return std::nullopt;
  const char *root = depz::u8::getenv("DEPZ_TEST_MACHINE_ROOT");
  return root != nullptr && *root != '\0' ? std::optional<std::string>(root) : std::nullopt;
}

// `path` ("/proc/device-tree/model") on this computer, or in the test's folder.
inline std::string machine_path(const std::string &path) {
  const std::optional<std::string> root = test_machine_root();
  return root ? *root + path : path;
}

inline std::optional<std::string> test_gpu_arch() {
  if (ThisComputer::asked()) return std::nullopt;
  const char *arch = depz::u8::getenv("DEPZ_TEST_GPU_ARCH");
  if (arch == nullptr || *arch == '\0') return std::nullopt;
  return std::string(arch) == "none" ? std::string() : std::string(arch);
}

}  // namespace depz::cameras
