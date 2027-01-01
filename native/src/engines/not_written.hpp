// SPDX-License-Identifier: Apache-2.0
//
// The error of a file that could not be written. A full disk is said as that ("disk_full" in the details,
// where a program reads it), from the write's own error; only where that is lost (a stream), from the room
// there is at this moment: made before the unfinished file is removed, which makes room again.
#pragma once

#include <cerrno>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>

#include <nlohmann/json.hpp>

#include "common/u8path.hpp"
#include "engines/errors.hpp"

namespace depz::engines {

inline bool disk_is_full(const std::string &path, int error) {
#if defined(EDQUOT)
  if (error == EDQUOT) return true;  // the user's share of it
#endif
  if (error != 0) return error == ENOSPC;
  std::error_code ec;
  const auto space = std::filesystem::space(u8::path(path).parent_path(), ec);
  return !ec && space.available < 64 * 1024;
}

// what: "the file cannot be written"; error: errno of the write (0: not known).
inline EngineError not_written(const std::string &what, const std::string &path, int error,
                               nlohmann::json details = nlohmann::json::object()) {
  details["path"] = path;
  if (error != 0) details["error"] = std::generic_category().message(error);
  if (!disk_is_full(path, error)) return {DEPZ_E_IO_ERROR, what, std::move(details)};
  details["disk_full"] = true;
  return {DEPZ_E_IO_ERROR, what + ": the disk is full", std::move(details)};
}

}  // namespace depz::engines
