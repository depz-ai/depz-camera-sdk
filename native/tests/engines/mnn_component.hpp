// SPDX-License-Identifier: Apache-2.0
//
// The mnn component for a test, through the public C API:
//   - Linux aarch64: bundled with the SDK (depz-engines/mnn-<version>/ beside the plugins:
//     cmake/MNNBundle.cmake, the release build of tools/native/build_mnn_linux_aarch64.sh):
//     `depz engines list` must show it installed, and `depz_engines_install(mnn)` has nothing
//     to do (no _runtimes/ made). Absent: skipped, said.
//   - another Linux host (the x86 PC, no mnn pack there): the test build of MNN
//     (DEPZ_MNN_TEST_BUILD: DEPZ_MNN_TEST_LIBRARY) put where an installed component
//     would be, _runtimes/mnn-<version>-testbuild/ with the fetcher's record
//     (.depz-component.json) naming this platform. Absent: skipped, said.
#pragma once

#include <depz/inference.h>

#include <nlohmann/json.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace depz_test {

// The thread's last error as "<code name>: <message>".
inline std::string mnn_last_error() {
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  return std::string(depz_status_name(e.code)) + ": " + e.message;
}

// Puts the mnn component into `engines` (a folder of the test's). true: done (the folder
// is then to be added as a search path); false: *skip says why the test cannot run here,
// or *error why it failed.
inline bool put_mnn_component(const std::filesystem::path &engines, std::string *skip, std::string *error) {
  namespace fs = std::filesystem;
#if defined(__linux__) && defined(__aarch64__)
  const std::string dir = engines.string();
  depz_engines_options_t o;
  depz_engines_options_init(&o);
  o.engines_dir = dir.c_str();
  size_t needed = 0;
  depz_engines_list(&o, nullptr, 0, &needed);
  std::string buf(needed, '\0');
  if (depz_engines_list(&o, buf.data(), buf.size(), &needed) != DEPZ_OK) {
    *error = "depz_engines_list: " + mnn_last_error();
    return false;
  }
  bool bundled = false;
  const nlohmann::json list = nlohmann::json::parse(buf.c_str());
  for (const auto &p : list.at("packs"))
    if (p.at("name") == "mnn") bundled = p.at("installed") == true && p.at("components").at(0).at("source") == "bundled";
  if (!bundled) {
    *skip = "the bundled libMNN is not beside the SDK's plugins (cmake/MNNBundle.cmake: DEPZ_MNN_BUNDLE_DIR)";
    return false;
  }
  if (depz_engines_install(&o, "mnn", nullptr, nullptr) != DEPZ_OK) {
    *error = "depz_engines_install mnn: " + mnn_last_error();
    return false;
  }
  if (fs::exists(engines / "_runtimes")) {
    *error = "depz_engines_install mnn installed something; the runtime is bundled";
    return false;
  }
  return true;
#elif defined(__linux__)
  (void)error;
  const std::string lib = DEPZ_MNN_TEST_LIBRARY;
  std::error_code ec;
  if (lib.empty() || !fs::is_regular_file(lib, ec)) {
    *skip = "no MNN test build here (DEPZ_MNN_TEST_BUILD: cmake/MNN.cmake)";
    return false;
  }
  const fs::path c = engines / "_runtimes" / "mnn-3.6.2-testbuild";
  fs::create_directories(c);
  fs::copy_file(lib, c / "libMNN.so", fs::copy_options::overwrite_existing);
#if defined(__x86_64__)
  const char *platform = "linux-x86_64";
#else
  const char *platform = "unknown";
#endif
  std::ofstream(c / ".depz-component.json")
      << "{\"name\": \"mnn\", \"kind\": \"mnn\", \"version\": \"3.6.2\", \"platform\": \"" << platform
      << "\", \"library\": \"libMNN.so\", \"preload\": [\"libMNN.so\"], \"test_build\": true}\n";
  return true;
#else
  (void)engines;
  (void)error;
  *skip = "the mnn tests run on Linux";
  return false;
#endif
}

}  // namespace depz_test
