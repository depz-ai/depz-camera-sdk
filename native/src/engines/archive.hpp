// SPDX-License-Identifier: Apache-2.0
//
// The archives of the fetcher: a wheel (zip: the members the manifest's
// globs keep are extracted), and the offline archive of `depz engines pack`
// (tar, ustar: written deterministically - sorted, mtime 0, uid 0 - and read
// back by `install --from`). on_bytes: told of the bytes written, may throw to end the work. Internal.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "engines/sha256.hpp"

namespace depz::engines {

// A glob of the manifest's "files": '*' (not across '/'), '?', the rest literal.
bool glob_match(const std::string &pattern, const std::string &name);

// Extracts the members of a zip that match a glob into dir (their names
// without strip; created, mode 0755 for a shared library). Returns the
// relative paths written. A member that would leave dir is refused.
std::vector<std::string> zip_extract(const std::string &zip_path, const std::vector<std::string> &globs,
                                     const std::string &strip, const std::string &dir, const OnBytes &on_bytes = {});

// The members of a zip (the tests).
std::vector<std::string> zip_members(const std::string &zip_path);

// One member of a zip, by its full name, else the first file whose base name is
// `member`, copied to dest (created or truncated); its sha256 (hex) and size.
// No such member: EngineError download_failed naming the files there are.
std::string zip_extract_member(const std::string &zip_path, const std::string &member, const std::string &dest,
                               uint64_t *size, const OnBytes &on_bytes = {});

// Writes a tar of the files under root, with these relative paths (sorted by
// the caller), regular files only.
void tar_write(const std::string &tar_path, const std::string &root, const std::vector<std::string> &rel_paths,
               const OnBytes &on_bytes = {});

// Extracts a tar into dir; returns the relative paths of its files. Only
// regular files and directories; an absolute path or ".." is refused.
std::vector<std::string> tar_extract(const std::string &tar_path, const std::string &dir, const OnBytes &on_bytes = {});

}  // namespace depz::engines
