// SPDX-License-Identifier: Apache-2.0
//
// Windows: what the loader says when a plugin or a runtime does not load (engines/loader.cpp),
// with the Microsoft Visual C++ runtime named when it is the cause: not installed (error 126,
// the module or one of its dependencies not found) or older than the 14.40 the SDK's libraries
// are built for (error 1114, a DLL's initialisation failed; an app that ships 14.36 next to its
// exe, an old JDK's bin). On its own so its unit test (tests/unit_vc_runtime.cpp) needs nothing
// else of the loader.
#pragma once

#include <string>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace depz::engines {

// The Visual C++ runtime this process would use: found (msvcp140.dll and vcruntime140_1.dll, on
// ARM64 vcruntime140.dll: vcruntime140_1.dll is for x64 programs there; loaded or loadable from the system's folders or the app's), the first one missing, and the
// loaded msvcp140.dll's file version (0.0 when unknown).
struct VcRuntime {
  bool found = true;
  std::string missing;
  unsigned major = 0, minor = 0;
};

// The redistributable of this build's architecture.
#if defined(_M_ARM64)
inline constexpr const char *kVcRedistArch = "arm64";
inline constexpr const char *kVcRedistUrl = "https://aka.ms/vs/17/release/vc_redist.arm64.exe";
#else
inline constexpr const char *kVcRedistArch = "x64";
inline constexpr const char *kVcRedistUrl = "https://aka.ms/vs/17/release/vc_redist.x64.exe";
#endif

// "LoadLibraryExW failed: <code>", and when the runtime is the likely cause, why and the fix.
inline std::string windows_load_error(unsigned long code, const VcRuntime &vc) {
  std::string s = "LoadLibraryExW failed: " + std::to_string(code);
  const std::string fix = std::string("install the Microsoft Visual C++ Redistributable 2015-2022 ") + kVcRedistArch +
                          ", 14.40 or newer: " + kVcRedistUrl;
  const bool old = vc.found && vc.major != 0 && (vc.major < 14 || (vc.major == 14 && vc.minor < 40));
  if (code == 126 && !vc.found) {
    s += " (the Microsoft Visual C++ runtime is not installed: " + vc.missing + " not found; " + fix + ")";
  } else if ((code == 126 || code == 1114) && old) {
    s += " (the Microsoft Visual C++ runtime of this process, msvcp140.dll " + std::to_string(vc.major) + "." +
         std::to_string(vc.minor) + ", is older than the 14.40 the SDK needs; " + fix +
         ", and remove or update an older msvcp140.dll shipped next to the program)";
  }
  return s;
}

#if defined(_WIN32)
namespace vc_detail {
// The file version of a loaded module from its own version resource (no version.lib).
inline void module_version(HMODULE h, unsigned &major, unsigned &minor) {
  HRSRC r = FindResourceW(h, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(16));  // VS_VERSION_INFO, RT_VERSION
  if (!r) return;
  HGLOBAL g = LoadResource(h, r);
  const auto *p = static_cast<const unsigned char *>(g ? LockResource(g) : nullptr);
  const DWORD n = SizeofResource(h, r);
  if (!p) return;
  for (DWORD i = 0; i + sizeof(VS_FIXEDFILEINFO) <= n; i += 4) {
    const auto *f = reinterpret_cast<const VS_FIXEDFILEINFO *>(p + i);
    if (f->dwSignature == 0xFEEF04BD) {
      major = HIWORD(f->dwFileVersionMS), minor = LOWORD(f->dwFileVersionMS);
      return;
    }
  }
}
}  // namespace vc_detail

// The runtime as a library loaded now would see it.
inline VcRuntime vc_runtime_now() {
  VcRuntime vc;
#if defined(_M_ARM64)
  const wchar_t *const second = L"vcruntime140.dll";
  const char *const second_name = "vcruntime140.dll";
#else
  const wchar_t *const second = L"vcruntime140_1.dll";
  const char *const second_name = "vcruntime140_1.dll";
#endif
  for (const wchar_t *name : {L"msvcp140.dll", second}) {
    HMODULE h = GetModuleHandleW(name);
    const bool ours = !h;
    if (!h) h = LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
    if (!h) {
      vc.found = false;
      vc.missing = name[0] == L'm' ? "msvcp140.dll" : second_name;
      return vc;
    }
    if (name[0] == L'm') vc_detail::module_version(h, vc.major, vc.minor);
    if (ours) FreeLibrary(h);
  }
  return vc;
}
#endif

}  // namespace depz::engines
