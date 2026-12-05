// SPDX-License-Identifier: Apache-2.0
//
// fseek / ftell with 64-bit offsets. std::fseek takes a long, which is 32 bits on
// Windows (LLP64): a recording or a pack file past 2 GiB would be cut there.
// POSIX: std::fseek as before (long is 64 bits on the 64-bit targets).
//
// Internal: never installed.
#pragma once

#include <cstdint>
#include <cstdio>

namespace depz::file64 {

inline int seek(std::FILE *f, int64_t offset, int whence) noexcept {
#if defined(_WIN32)
  return ::_fseeki64(f, offset, whence);
#else
  return std::fseek(f, static_cast<long>(offset), whence);
#endif
}

inline int64_t tell(std::FILE *f) noexcept {
#if defined(_WIN32)
  return ::_ftelli64(f);
#else
  return static_cast<int64_t>(std::ftell(f));
#endif
}

}  // namespace depz::file64
