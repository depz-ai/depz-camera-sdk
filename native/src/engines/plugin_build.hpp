// SPDX-License-Identifier: Apache-2.0
//
// The host's callback before a plugin's long build (plugin_abi.h: depz_engine_plugin_on_build),
// the calling thread's. Header-only: each plugin module has its own.
#pragma once

#include "engines/plugin_abi.h"

namespace depz::engines::plugin_build {

struct OnBuild {
  depz_engine_plugin_build_fn fn = nullptr;
  void *user = nullptr;
};
inline thread_local OnBuild t_on_build;

inline void set(depz_engine_plugin_build_fn fn, void *user) noexcept { t_on_build = {fn, user}; }

// Before the build: true when the host cancels it.
inline bool cancelled() { return t_on_build.fn != nullptr && t_on_build.fn(t_on_build.user) != 0; }

}  // namespace depz::engines::plugin_build
