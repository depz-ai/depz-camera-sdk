// SPDX-License-Identifier: Apache-2.0
//
// UTF-8 paths and environment. The SDK's strings are UTF-8 (the C ABI says so), but
// on MSVC `std::filesystem::path(std::string)`, `path::string()`, `std::fopen`,
// `std::ifstream(std::string)` and `std::getenv` use the ANSI code page: a folder or a
// user name outside it (a Polish `C:\Users\Lukasz` with its L-stroke, a CJK %LOCALAPPDATA%) fails or is garbled.
// Every narrow path in src/ goes through these. POSIX: the narrow calls as before
// (the bytes are the path).
//
// Internal: never installed.
#pragma once

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <set>
#include <string>
#include <string_view>

#include "common/not_utf8.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace depz::u8 {

// Whether the bytes are UTF-8 (POSIX: any bytes are a path, always true).
inline bool is_utf8(std::string_view utf8) {
#if defined(_WIN32)
  if (utf8.empty()) return true;
  return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), static_cast<int>(utf8.size()), nullptr,
                             0) > 0;
#else
  (void)utf8;
  return true;
#endif
}

// The path a UTF-8 string names. Windows: bytes that are not UTF-8 name no file (a name is
// UTF-16 there): NotUtf8 (guarded: DEPZ_E_INVALID_ARGUMENT), never the system_error MSVC's
// conversion throws (which was DEPZ_E_INTERNAL).
inline std::filesystem::path path(std::string_view utf8) {
#if defined(_WIN32)
  if (!is_utf8(utf8)) throw NotUtf8();
  return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t *>(utf8.data()), utf8.size()));
#else
  return std::filesystem::path(std::string(utf8));
#endif
}

// A path as UTF-8 (never throws for a name outside the code page).
inline std::string str(const std::filesystem::path &p) {
#if defined(_WIN32)
  const std::u8string u = p.u8string();
  return std::string(reinterpret_cast<const char *>(u.data()), u.size());
#else
  return p.string();
#endif
}

// path::generic_string() as UTF-8 ('/' separators).
inline std::string generic(const std::filesystem::path &p) {
#if defined(_WIN32)
  const std::u8string u = p.generic_u8string();
  return std::string(reinterpret_cast<const char *>(u.data()), u.size());
#else
  return p.generic_string();
#endif
}

// std::fopen of a UTF-8 path. Windows: a path that is not UTF-8 names no file, so it is
// opened as a missing one: nullptr with errno ENOENT to read ("r", "rb": the reader says
// not_found, as for any file that is not there), EINVAL to write (no file is made under a
// name the bytes do not give).
inline std::FILE *fopen(const std::string &utf8, const char *mode) {
#if defined(_WIN32)
  if (!is_utf8(utf8)) {
    const std::string_view m(mode);
    errno = m.find_first_of("wa+") == std::string_view::npos ? ENOENT : EINVAL;
    return nullptr;
  }
  std::wstring wmode;
  for (const char *m = mode; *m; ++m) wmode.push_back(static_cast<wchar_t>(*m));
  return ::_wfopen(path(utf8).c_str(), wmode.c_str());
#else
  return std::fopen(utf8.c_str(), mode);
#endif
}

// To write a file from its start. An empty one that is there (a fresh temporary file) is opened as it is,
// not cut to nothing once more: ext4 writes a file that was cut to nothing out to the disk when it is closed,
// which cost 3.5 s of a Raspberry Pi's first start (a 37 MB model on an SD card, 2026-12-31).
inline std::FILE *fopen_from_start(const std::string &utf8) {
  std::error_code ec;
  const auto size = is_utf8(utf8) ? std::filesystem::file_size(path(utf8), ec) : 1;
  return u8::fopen(utf8, !ec && size == 0 ? "r+b" : "wb");
}

// std::getenv as UTF-8; nullptr when the variable is not set. Windows: the process's
// environment block (GetEnvironmentVariableW), not the C runtime's copy (_wgetenv),
// which misses what the host program sets after start through the OS
// (SetEnvironmentVariableW: Rust's std::env::set_var, .NET, the JVM); the answer is
// an interned copy, valid for the process's lifetime (one copy per distinct value).
// POSIX: the environment's own string, as std::getenv.
#if defined(_WIN32)
// GetEnvironmentVariableW's 0 (the last error cleared before the call): a variable set and
// empty only when no error came with it; not set (ERROR_ENVVAR_NOT_FOUND) or any other
// error: no value (nullptr), never an empty one.
inline bool env_zero_is_empty(DWORD last_error) { return last_error == ERROR_SUCCESS; }
#endif

inline const char *getenv(const char *name) {
#if defined(_WIN32)
  std::wstring wname;
  const int nn = MultiByteToWideChar(CP_UTF8, 0, name, -1, nullptr, 0);
  if (nn <= 0) return nullptr;
  wname.resize(static_cast<size_t>(nn));
  MultiByteToWideChar(CP_UTF8, 0, name, -1, wname.data(), nn);
  std::wstring w(64, L'\0');
  for (;;) {
    SetLastError(ERROR_SUCCESS);
    const DWORD got = GetEnvironmentVariableW(wname.c_str(), w.data(), static_cast<DWORD>(w.size()));
    if (got == 0) {
      if (!env_zero_is_empty(GetLastError())) return nullptr;
      w.clear();  // set and empty
      break;
    }
    if (got < w.size()) {
      w.resize(got);
      break;
    }
    w.assign(got, L'\0');  // too small: got is the size it needs, with the terminator
  }
  const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
  std::string v(static_cast<size_t>(n > 0 ? n - 1 : 0), '\0');
  if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, v.data(), n, nullptr, nullptr);
  static std::mutex mu;
  static std::set<std::string> held;  // node-based and never erased: a value's c_str() stays put
  const std::lock_guard<std::mutex> lock(mu);
  return held.insert(std::move(v)).first->c_str();
#else
  return std::getenv(name);
#endif
}

}  // namespace depz::u8
