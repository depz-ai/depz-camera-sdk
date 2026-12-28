// SPDX-License-Identifier: Apache-2.0
#pragma once

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace depz::detail {

// A detached thread runs this library's code until it ends: the library stays loaded for
// the rest of the process (an unload under it would crash), however its program unloads it.
inline void pin_library() {
#if defined(_WIN32)
  HMODULE h = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                     reinterpret_cast<LPCWSTR>(&pin_library), &h);
#else
  Dl_info info{};
  if (dladdr(reinterpret_cast<void *>(&pin_library), &info) != 0 && info.dli_fname != nullptr)
    dlopen(info.dli_fname, RTLD_NOW | RTLD_NOLOAD | RTLD_NODELETE);  // a reference never dropped
#endif
}

}  // namespace depz::detail
