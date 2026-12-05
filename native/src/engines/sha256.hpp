// SPDX-License-Identifier: Apache-2.0
//
// SHA-256 (FIPS 180-4): the fetcher checks every pinned file with it. Our own
// small implementation, so that the fetcher needs no TLS or crypto library.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace depz::engines {

class Sha256 {
 public:
  Sha256() noexcept { reset(); }
  void reset() noexcept;
  void update(const void *data, size_t n) noexcept;
  std::array<uint8_t, 32> digest() noexcept;  // ends this hash; reset() to start again
  std::string hex() noexcept;                  // the digest, lower-case hex

 private:
  void block(const uint8_t *p) noexcept;
  uint32_t h_[8];
  uint8_t buf_[64];
  size_t used_ = 0;
  uint64_t bytes_ = 0;
};

// The hex SHA-256 of a file; throws EngineError (io_error) when it cannot be read.
std::string sha256_file(const std::string &path, uint64_t *size = nullptr);

}  // namespace depz::engines
