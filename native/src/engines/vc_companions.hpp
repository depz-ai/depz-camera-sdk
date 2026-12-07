// SPDX-License-Identifier: Apache-2.0
//
// Windows: the Microsoft VC++ runtime's companion DLLs that the native archive and the packages
// carry app-local beside the SDK's own DLLs (tools/native/make_dist.py VC_ENGINE_RUNTIME, the same
// list). No SDK DLL imports them, but the engine runtimes the loader loads do (onnxruntime.dll
// imports msvcp140_1.dll), and an engine runtime is loaded with the default search (its own
// folder, the app's, System32), which never looks beside depz.dll: without the VC++
// redistributable every engine failed with 126 (F-win-08).
//
// The rule (the ports lead's; one consistent runtime per process, a companion never newer than
// the core msvcp140.dll it extends: Microsoft supports a newer core with older companions, not
// the reverse), applied once per process before the first plugin or engine runtime is loaded:
//
//   - the process has no msvcp140.dll loaded yet: the bundled set is loaded (as the SDK's own
//     DLLs would load it);
//   - its msvcp140.dll is at least the bundled version (our bundled copy itself, or a newer
//     system one): the bundled companions fill in, each one the process cannot already resolve;
//   - its msvcp140.dll is older than 14.40 (an Oracle JDK 22's 14.36): nothing is preloaded; the
//     engine's load fails and the loader names the old runtime (1114 / 126, engines/vc_runtime.hpp);
//   - its msvcp140.dll is 14.40 or newer but older than the bundled one (Temurin 25's 14.40), or
//     of an unknown version: nothing is preloaded. An engine runtime that needs a companion the
//     process cannot resolve is refused before it is loaded (for the preload files: their import
//     and delay-import tables are read; what they pull in indirectly, onnxruntime_providers_*,
//     cuDNN's sub-DLLs, is not checked and may still fail with 126 later): DepzError
//     unavailable, details vc_runtime_missing (the companions) and msvcp140_version (the loaded
//     msvcp140's file version), the fix vc_redist.x64 (vc_redist.arm64 on ARM64). The same detail
//     keys as the Java and C# bindings' load errors.
//
// companion_action() and companion_refusal() are the rule, pure; tests/unit_vc_companions.cpp runs
// them on every system.
#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <istream>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace depz::engines {

inline constexpr const char *kVcCompanions[] = {"msvcp140_1.dll", "msvcp140_2.dll", "msvcp140_atomic_wait.dll",
                                                "msvcp140_codecvt_ids.dll", "vcruntime140_threads.dll"};

using VcVersion = std::array<unsigned, 4>;  // a file version: 14.44.35211.0; all 0 when unknown

enum class CompanionAction {
  none_bundled,  // no companion beside the SDK's DLLs (a build, not a package): nothing preloaded
  load_bundled,  // no msvcp140 loaded yet, or one at least the bundled version: the bundle fills in
  leave_old,     // a loaded msvcp140 older than 14.40: nothing preloaded, the 1114 / 126 message speaks
  no_preload,    // a loaded msvcp140 of 14.40+ older than the bundle (or of unknown version): nothing
                 // preloaded; a runtime needing an unresolved companion is refused (companion_refusal)
};

inline bool vc_known(const VcVersion &v) { return v[0] != 0; }

inline std::string vc_version_text(const VcVersion &v) {
  return std::to_string(v[0]) + "." + std::to_string(v[1]) + "." + std::to_string(v[2]) + "." + std::to_string(v[3]);
}

// The rule. bundled: a companion is beside the SDK's DLLs, bundled_version its file version;
// core_loaded: the process has an msvcp140.dll, core_version its file version.
inline CompanionAction companion_action(bool bundled, const VcVersion &bundled_version, bool core_loaded,
                                        const VcVersion &core_version) {
  if (!bundled) return CompanionAction::none_bundled;
  if (!core_loaded) return CompanionAction::load_bundled;
  if (vc_known(core_version) && (core_version[0] < 14 || (core_version[0] == 14 && core_version[1] < 40)))
    return CompanionAction::leave_old;
  if (vc_known(core_version) && vc_known(bundled_version) && core_version >= bundled_version)
    return CompanionAction::load_bundled;
  return CompanionAction::no_preload;
}

// The DLL names a PE file imports: its import directory (data directory 1) and its delay-import
// directory (13), read through the headers and the section table, a few KB whatever the file's
// size (TensorRT's and cuDNN's runtimes are hundreds of MB). A malformed or non-PE file: none.
inline std::vector<std::string> pe_imported_dlls(std::istream &f) {
  std::vector<std::string> out;
  auto read = [&f](uint64_t at, void *dst, size_t n) {
    f.clear();
    f.seekg(static_cast<std::streamoff>(at));
    f.read(static_cast<char *>(dst), static_cast<std::streamsize>(n));
    return static_cast<size_t>(f.gcount()) == n;
  };
  auto u16 = [](const unsigned char *b) { return static_cast<uint32_t>(b[0] | (b[1] << 8)); };
  auto u32 = [](const unsigned char *b) {
    return static_cast<uint32_t>(b[0]) | (static_cast<uint32_t>(b[1]) << 8) | (static_cast<uint32_t>(b[2]) << 16) |
           (static_cast<uint32_t>(b[3]) << 24);
  };
  unsigned char dos[64];
  if (!read(0, dos, sizeof dos) || dos[0] != 'M' || dos[1] != 'Z') return out;
  const uint32_t pe = u32(dos + 0x3C);
  unsigned char coff[24];
  if (!read(pe, coff, sizeof coff) || std::memcmp(coff, "PE\0\0", 4) != 0) return out;
  const uint32_t sections = u16(coff + 4 + 2), opt_size = u16(coff + 4 + 16);
  if (opt_size < 2 || opt_size > 4096 || sections > 96) return out;
  std::vector<unsigned char> opt(opt_size);
  if (!read(pe + 24, opt.data(), opt.size())) return out;
  const uint32_t magic = u16(opt.data());
  if (magic != 0x10b && magic != 0x20b) return out;
  const size_t dirs_at = magic == 0x20b ? 112 : 96, count_at = magic == 0x20b ? 108 : 92;
  if (opt.size() < dirs_at) return out;
  uint64_t image_base = 0;
  if (magic == 0x20b) image_base = u32(opt.data() + 24) | (static_cast<uint64_t>(u32(opt.data() + 28)) << 32);
  else image_base = u32(opt.data() + 28);
  const uint32_t dir_count = u32(opt.data() + count_at);
  auto dir_rva = [&](uint32_t i) -> uint32_t {
    if (i >= dir_count || opt.size() < dirs_at + 8 * (i + 1)) return 0;
    return u32(opt.data() + dirs_at + 8 * i);
  };
  std::vector<unsigned char> table(static_cast<size_t>(sections) * 40);
  if (!read(pe + 24 + opt_size, table.data(), table.size())) return out;
  auto offset_of = [&](uint64_t rva, uint64_t &off) {
    for (uint32_t i = 0; i < sections; ++i) {
      const unsigned char *s = table.data() + 40 * i;
      const uint32_t vsize = u32(s + 8), va = u32(s + 12), raw = u32(s + 16), ptr = u32(s + 20);
      const uint32_t span = vsize > raw ? vsize : raw;
      if (rva >= va && rva < static_cast<uint64_t>(va) + span) {
        if (rva - va >= raw) return false;  // in the zero-filled tail: not in the file
        off = ptr + (rva - va);
        return true;
      }
    }
    return false;
  };
  auto name_at = [&](uint64_t rva) {
    uint64_t off = 0;
    std::string name;
    if (!offset_of(rva, off)) return name;
    char buf[260] = {};
    f.clear();
    f.seekg(static_cast<std::streamoff>(off));
    f.read(buf, sizeof buf - 1);
    name.assign(buf, std::strlen(buf));
    std::transform(name.begin(), name.end(), name.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return name;
  };
  auto add = [&out](std::string name) {
    if (!name.empty() && std::find(out.begin(), out.end(), name) == out.end()) out.push_back(std::move(name));
  };
  constexpr uint32_t kMaxDescriptors = 4096;
  if (const uint32_t rva = dir_rva(1)) {  // IMAGE_IMPORT_DESCRIPTOR, 20 bytes, all-zero ends
    uint64_t off = 0;
    if (offset_of(rva, off))
      for (uint32_t i = 0; i < kMaxDescriptors; ++i) {
        unsigned char d[20];
        if (!read(off + 20ull * i, d, sizeof d)) break;
        if (u32(d) == 0 && u32(d + 12) == 0 && u32(d + 16) == 0) break;
        add(name_at(u32(d + 12)));
      }
  }
  if (const uint32_t rva = dir_rva(13)) {  // IMAGE_DELAYLOAD_DESCRIPTOR, 32 bytes, DllNameRVA 0 ends
    uint64_t off = 0;
    if (offset_of(rva, off))
      for (uint32_t i = 0; i < kMaxDescriptors; ++i) {
        unsigned char d[32];
        if (!read(off + 32ull * i, d, sizeof d)) break;
        const uint32_t attributes = u32(d), name = u32(d + 4);
        if (name == 0) break;
        // attribute bit 0 clear in a PE32: the old (VC6) layout holds 32-bit virtual addresses, not RVAs
        const bool va = magic == 0x10b && !(attributes & 1) && name >= image_base;
        add(name_at(va ? name - image_base : name));
      }
  }
  return out;
}

// The companions among a library's imported DLL names (pe_imported_dlls, lower case).
inline std::vector<std::string> companions_imported(const std::vector<std::string> &imports) {
  std::vector<std::string> out;
  for (const char *c : kVcCompanions)
    if (std::find(imports.begin(), imports.end(), std::string(c)) != imports.end()) out.push_back(c);
  return out;
}

struct CompanionRefusal {
  bool refused = false;
  std::string reason;      // the engine's unavailable reason
  nlohmann::json details;  // vc_runtime_missing, msvcp140_version
};

// Under no_preload (or none_bundled), a runtime that needs companions the process cannot resolve
// (`missing`) is refused before its load; under load_bundled and leave_old never (the bundle filled
// in; an old runtime's own 1114 / 126 message speaks).
inline CompanionRefusal companion_refusal(CompanionAction action, const std::vector<std::string> &missing,
                                          const VcVersion &core_version, bool arm64) {
  constexpr size_t kReasonMax = 255;
  CompanionRefusal r;
  if (missing.empty() || action == CompanionAction::load_bundled || action == CompanionAction::leave_old) return r;
  const char *arch = arm64 ? "arm64" : "x64";
  // The reason fits the C error's 255 bytes (depz_error_t.message): every name while it does,
  // else the first and how many more (all of them in details.vc_runtime_missing).
  auto reason = [&](const std::string &names) {
    return std::string("the engine's runtime cannot be loaded: this process's Microsoft Visual C++ runtime") +
           (vc_known(core_version) ? " (msvcp140.dll " + vc_version_text(core_version) + ")" : std::string()) +
           " lacks " + names + "; install the Visual C++ Redistributable 14.40+: https://aka.ms/vs/17/release/vc_redist." +
           arch + ".exe";
  };
  std::string names;
  for (const auto &m : missing) names += (names.empty() ? "" : ", ") + m;
  r.refused = true;
  r.reason = reason(names);
  if (r.reason.size() > kReasonMax && missing.size() > 1)
    r.reason = reason(missing.front() + " and " + std::to_string(missing.size() - 1) + " more");
  r.details = {{"vc_runtime_missing", missing}};
  if (vc_known(core_version)) r.details["msvcp140_version"] = vc_version_text(core_version);
  return r;
}

#if defined(_WIN32)
namespace vc_detail {
inline std::wstring widen(const std::string &s) {
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
  std::wstring w(static_cast<size_t>(n > 0 ? n : 0), L'\0');
  if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
  return w;
}
inline std::wstring module_path(HMODULE h) {
  std::wstring p(32768, L'\0');
  const DWORD n = GetModuleFileNameW(h, p.data(), static_cast<DWORD>(p.size()));
  p.resize(n < p.size() ? n : 0);
  return p;
}
inline VcVersion module_version(HMODULE h) {  // its own version resource (no version.lib)
  VcVersion v{0, 0, 0, 0};
  HRSRC r = FindResourceW(h, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(16));
  HGLOBAL g = r ? LoadResource(h, r) : nullptr;
  const auto *p = static_cast<const unsigned char *>(g ? LockResource(g) : nullptr);
  const DWORD n = r ? SizeofResource(h, r) : 0;
  for (DWORD i = 0; p && i + sizeof(VS_FIXEDFILEINFO) <= n; i += 4) {
    const auto *f = reinterpret_cast<const VS_FIXEDFILEINFO *>(p + i);
    if (f->dwSignature == 0xFEEF04BD) {
      v = {HIWORD(f->dwFileVersionMS), LOWORD(f->dwFileVersionMS), HIWORD(f->dwFileVersionLS),
           LOWORD(f->dwFileVersionLS)};
      break;
    }
  }
  return v;
}
inline VcVersion file_version(const std::wstring &path) {  // a file's, without running it
  HMODULE h = LoadLibraryExW(path.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
  if (!h) return {0, 0, 0, 0};
  const VcVersion v = module_version(h);
  FreeLibrary(h);
  return v;
}
inline bool resolvable(const std::wstring &name, const std::wstring &also_dir) {  // loaded, or loadable now
  if (GetModuleHandleW(name.c_str())) return true;
  if (!also_dir.empty() && GetFileAttributesW((also_dir + name).c_str()) != INVALID_FILE_ATTRIBUTES) return true;
  HMODULE h = LoadLibraryExW(name.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DEFAULT_DIRS | LOAD_LIBRARY_AS_DATAFILE);
  if (h) FreeLibrary(h);
  return h != nullptr;
}

struct State {
  CompanionAction action = CompanionAction::none_bundled;
  VcVersion core{0, 0, 0, 0};
};

inline const State &state() {  // the rule applied once per process
  static const State s = [] {
    State st;
    HMODULE self = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&state), &self))
      return st;
    const std::wstring sdk = module_path(self);
    const size_t cut = sdk.find_last_of(L"\\/");
    if (sdk.empty() || cut == std::wstring::npos) return st;
    const std::wstring dir = sdk.substr(0, cut + 1);
    bool bundled = false;
    VcVersion bundled_version{0, 0, 0, 0};
    for (const char *c : kVcCompanions) {
      const std::wstring full = dir + widen(c);
      if (GetFileAttributesW(full.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
      if (!bundled) bundled_version = file_version(full);
      bundled = true;
    }
    HMODULE core = GetModuleHandleW(L"msvcp140.dll");
    if (core) st.core = module_version(core);
    st.action = companion_action(bundled, bundled_version, core != nullptr, st.core);
    if (st.action != CompanionAction::load_bundled) return st;
    for (const char *c : kVcCompanions) {
      const std::wstring name = widen(c);
      if (resolvable(name, std::wstring())) continue;  // the process has it already: never a second copy
      const std::wstring full = dir + name;
      if (GetFileAttributesW(full.c_str()) == INVALID_FILE_ATTRIBUTES) continue;
      LoadLibraryExW(full.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);  // kept for the process's lifetime
    }
    return st;
  }();
  return s;
}
}  // namespace vc_detail
#endif

// Windows: the rule applied (once per process). Elsewhere nothing.
inline void load_vc_runtime_companions() {
#if defined(_WIN32)
  (void)vc_detail::state();
#endif
}

// Windows: whether the engine runtime at `path` (UTF-8) is refused before its load for a
// companion it imports (import or delay-import table) that this process cannot resolve
// (companion_refusal). Elsewhere never.
inline CompanionRefusal runtime_companion_refusal(const std::string &path) {
#if defined(_WIN32)
  const auto &st = vc_detail::state();
  if (st.action == CompanionAction::load_bundled || st.action == CompanionAction::leave_old) return {};
  const std::wstring w = vc_detail::widen(path);
  std::ifstream f(w.c_str(), std::ios::binary);  // its headers and import names only, never the whole file
  const size_t cut = w.find_last_of(L"\\/");
  const std::wstring dir = cut == std::wstring::npos ? std::wstring() : w.substr(0, cut + 1);
  std::vector<std::string> missing;
  for (const auto &name : companions_imported(pe_imported_dlls(f)))
    if (!vc_detail::resolvable(vc_detail::widen(name), dir)) missing.push_back(name);
#if defined(_M_ARM64)
  return companion_refusal(st.action, missing, st.core, true);
#else
  return companion_refusal(st.action, missing, st.core, false);
#endif
#else
  (void)path;
  return {};
#endif
}

}  // namespace depz::engines
