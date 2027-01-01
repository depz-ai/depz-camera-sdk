// SPDX-License-Identifier: Apache-2.0
//
// The engines code's failures: an EngineError carries a status code, a
// message and JSON details; the C functions turn it into the thread's last
// error (to_status). Internal.
#pragma once

#include <depz/depz.h>

#include <filesystem>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <system_error>

#include "common/abi.hpp"
#include "common/visibility.hpp"

namespace depz::engines {

class DEPZ_EXCEPTION_VISIBLE EngineError : public std::runtime_error {
 public:
  EngineError(depz_status code, const std::string &message, nlohmann::json details = nlohmann::json::object())
      : std::runtime_error(message), code_(code), details_(std::move(details)) {}
  depz_status code() const noexcept { return code_; }
  const nlohmann::json &details() const noexcept { return details_; }

 private:
  depz_status code_;
  nlohmann::json details_;
};

// Sets the thread's last error from e and returns its code.
inline depz_status to_status(const EngineError &e) noexcept {
  try {
    const std::string d = e.details().dump(-1, ' ', true, nlohmann::json::error_handler_t::replace);
    depz_error_set(e.code(), e.what(), d.c_str());
  } catch (...) {
    depz_error_set(e.code(), e.what(), nullptr);
  }
  return e.code();
}

// The body of a C function of the engines code: an EngineError becomes its
// status; everything else as depz::detail::guarded maps it (DepzError, a text
// that is not UTF-8, out of memory, any other exception: c_api.md section 3).
template <class F>
depz_status engines_guarded(F &&f) noexcept {
  return depz::detail::guarded([&]() -> depz_status {
    try {
      return f();
    } catch (const EngineError &e) {
      return to_status(e);
    } catch (const std::filesystem::filesystem_error &e) {  // a folder, a rename, a copy
      if (e.code() != std::errc::no_space_on_device) throw;
      return to_status(EngineError(DEPZ_E_IO_ERROR, "a file cannot be written: the disk is full", {{"disk_full", true}}));
    }
  });
}

}  // namespace depz::engines
