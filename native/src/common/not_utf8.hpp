// SPDX-License-Identifier: Apache-2.0
//
// A text the library needs as Unicode is not UTF-8: on Windows a path (u8path.hpp), which
// names a file in UTF-16 and so cannot be made of such bytes. guarded() (abi.hpp) answers it
// DEPZ_E_INVALID_ARGUMENT, "a path is not UTF-8", as it answers a JSON text that is not
// UTF-8: never DEPZ_E_INTERNAL.
//
// Internal: never installed.
#pragma once

#include <stdexcept>

namespace depz::u8 {

class NotUtf8 : public std::invalid_argument {
 public:
  NotUtf8() : std::invalid_argument("a path is not UTF-8") {}
};

}  // namespace depz::u8
