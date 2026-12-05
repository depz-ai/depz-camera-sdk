// SPDX-License-Identifier: Apache-2.0
//
// The file name of the engine plugin of `kind` ("onnx"): libdepz_engine_onnx.so on Linux,
// .dylib on macOS, depz_engine_onnx.dll on Windows. The loader looks for these names;
// cmake/Engines.cmake builds the plugins under them (DEPZ_ENGINE_PLUGIN_PREFIX / _SUFFIX),
// and engines_api_tests checks that the built files are named so. Internal.
#pragma once

#include <string>

namespace depz::engines {

inline std::string plugin_file_name(const std::string &kind) {
#if defined(_WIN32)
  return "depz_engine_" + kind + ".dll";
#elif defined(__APPLE__)
  return "libdepz_engine_" + kind + ".dylib";
#else
  return "libdepz_engine_" + kind + ".so";
#endif
}

}  // namespace depz::engines
