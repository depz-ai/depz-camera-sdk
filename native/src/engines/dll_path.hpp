// SPDX-License-Identifier: Apache-2.0
//
// The loader's PATH rule for a preloaded library's siblings (engines/loader.cpp), on its own so
// its unit test (tests/unit_dll_path.cpp) needs nothing else of the loader.
#pragma once

#include <string>

#if defined(_WIN32)
#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <cwctype>
#endif

namespace depz::engines {

// Windows: the folder of `library` (a UTF-8 path) on this process's PATH, ahead of the rest,
// once (a folder already on it, in any letter case, is left where it is). A vendor library's
// own LoadLibrary of a sibling by name (cuDNN's sub-libraries) searches PATH, not the folder it
// was loaded from; the loader puts each preloaded library's folder there first, as the reference
// does (depz_camera_sdk_inference/cuda_runtime.py). Only this process's environment changes.
// Elsewhere it does nothing (a library's RPATH finds its siblings).
inline void put_folder_on_path(const std::string &library) {
#if defined(_WIN32)
  const int nw = MultiByteToWideChar(CP_UTF8, 0, library.data(), static_cast<int>(library.size()), nullptr, 0);
  std::wstring w(static_cast<size_t>(nw > 0 ? nw : 0), L'\0');
  if (nw > 0) MultiByteToWideChar(CP_UTF8, 0, library.data(), static_cast<int>(library.size()), w.data(), nw);
  const size_t cut = w.find_last_of(L"\\/");
  if (cut == std::wstring::npos || cut == 0) return;
  const std::wstring dir = w.substr(0, cut);
  const DWORD n = GetEnvironmentVariableW(L"PATH", nullptr, 0);
  std::wstring cur(n > 0 ? n - 1 : 0, L'\0');
  if (n > 0) GetEnvironmentVariableW(L"PATH", cur.data(), n);
  auto lower = [](std::wstring t) {
    std::transform(t.begin(), t.end(), t.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return t;
  };
  if ((L";" + lower(cur) + L";").find(L";" + lower(dir) + L";") != std::wstring::npos) return;
  const std::wstring next = cur.empty() ? dir : dir + L";" + cur;
  _wputenv_s(L"PATH", next.c_str());  // the C runtime's copy and the process environment both
#else
  (void)library;
#endif
}

}  // namespace depz::engines
