// SPDX-License-Identifier: Apache-2.0
//
// Where a CUDA line's runtime libraries are looked for, and the reason when they are not there:
// the rules the onnx plugin's build applies (engines/onnx/cuda_lines.hpp: its probe loads from
// PATH's absolute folders) and the loader's describe applies from files (loader.cpp
// library_file), so both find the same libraries and say the same words. The reference's
// cuda_libs.path_search_dirs / unlisted_install_dirs / missing_runtime_message. All text UTF-8.
#pragma once

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <set>
#include <string>
#include <system_error>
#include <vector>

#include "common/u8path.hpp"

namespace depz::engines {

namespace detail {

// A folder's text for "is it on PATH?": normalised, no trailing separator, ASCII lower case on
// Windows (the reference's os.path.normcase(os.path.normpath(...))). UTF-8 in and out.
inline std::string path_key(const std::filesystem::path &p) {
  std::string s = depz::u8::str(p.lexically_normal().make_preferred());
  while (s.size() > 1 && (s.back() == '/' || s.back() == '\\')) s.pop_back();
#if defined(_WIN32)
  std::transform(s.begin(), s.end(), s.begin(),
                 [](unsigned char c) { return c < 0x80 ? static_cast<char>(std::tolower(c)) : static_cast<char>(c); });
#endif
  return s;
}

// The sub-folders of `dir` whose name starts with `prefix` (ASCII).
inline std::vector<std::filesystem::path> children_starting(const std::filesystem::path &dir, const std::string &prefix) {
  std::vector<std::filesystem::path> out;
  std::error_code ec;
  for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
    if (it->is_directory(ec) && depz::u8::str(it->path().filename()).rfind(prefix, 0) == 0) out.push_back(it->path());
  return out;
}

}  // namespace detail

// Whether a PATH entry names a folder by itself: Windows, a drive and its root (C:\, C:/) or a
// UNC share (\\server\share); elsewhere, from '/'. The reference's cuda_libs._absolute_dir.
inline bool absolute_dir(const std::string &entry, bool windows) {
  if (windows) {
    const auto c = static_cast<unsigned char>(entry.empty() ? 0 : entry[0]);
    return (entry.size() >= 3 && c < 0x80 && std::isalpha(c) && entry[1] == ':' && (entry[2] == '\\' || entry[2] == '/')) ||
           entry.rfind("\\\\", 0) == 0 || entry.rfind("//", 0) == 0;
  }
  return !entry.empty() && entry[0] == '/';
}

// The folders of a PATH text (UTF-8) the CUDA probe looks in, in order: its absolute entries
// (surrounding blanks and double quotes dropped). An empty, "." or other relative entry names the
// current folder of whatever program the SDK is in, where anyone may have put a DLL: never
// searched. The reference's cuda_libs.path_search_dirs.
inline std::vector<std::string> path_search_dirs(const std::string &path, char sep, bool windows) {
  std::vector<std::string> out;
  for (size_t start = 0; start <= path.size();) {
    const size_t end = std::min(path.find(sep, start), path.size());
    std::string entry = path.substr(start, end - start);
    start = end + 1;
    const size_t first = entry.find_first_not_of(" \t");
    entry = first == std::string::npos ? std::string() : entry.substr(first, entry.find_last_not_of(" \t") - first + 1);
    if (entry.size() >= 2 && entry.front() == '"' && entry.back() == '"') entry = entry.substr(1, entry.size() - 2);
    if (absolute_dir(entry, windows)) out.push_back(entry);
  }
  return out;
}

// The folders of NVIDIA's CUDA `major` Toolkit and cuDNN 9 installers under `program_files` that
// hold one of `missing` but are not among `path`'s searched folders (path_search_dirs; PATH's text,
// `sep` between folders): an install the libraries' search does not see (cuDNN's installer adds no
// folder to PATH). The places: NVIDIA GPU Computing Toolkit/CUDA/v<major>.*/bin[/x64] and
// NVIDIA/CUDNN/v9.*/bin/<major>.*[/x64]; sorted by their text. All text UTF-8. The reference's
// cuda_libs.unlisted_install_dirs (asked on Windows only, by the onnx plugin and the loader's describe).
inline std::vector<std::string> unlisted_install_dirs(int major, const std::vector<std::string> &missing,
                                                      const std::string &program_files, const std::string &path,
                                                      char sep, bool windows) {
  namespace fs = std::filesystem;
  if (missing.empty() || program_files.empty() || !depz::u8::is_utf8(program_files)) return {};
  const fs::path root = depz::u8::path(program_files);
  const std::string line = std::to_string(major) + ".";
  std::vector<fs::path> candidates;
  for (const auto &v : detail::children_starting(root / "NVIDIA GPU Computing Toolkit" / "CUDA", "v" + line)) {
    candidates.push_back(v / "bin");
    candidates.push_back(v / "bin" / "x64");
  }
  for (const auto &v : detail::children_starting(root / "NVIDIA" / "CUDNN", "v9."))
    for (const auto &c : detail::children_starting(v / "bin", line)) {
      candidates.push_back(c);
      candidates.push_back(c / "x64");
    }
  std::set<std::string> listed;
  for (const auto &d : path_search_dirs(path, sep, windows))
    if (depz::u8::is_utf8(d)) listed.insert(detail::path_key(depz::u8::path(d)));
  std::set<std::string> found;
  std::error_code ec;
  for (const auto &d : candidates) {
    if (!fs::is_directory(d, ec) || listed.count(detail::path_key(d))) continue;
    for (const auto &lib : missing)
      if (fs::is_regular_file(d / depz::u8::path(lib), ec)) {
        found.insert(depz::u8::str(d.lexically_normal().make_preferred()));
        break;
      }
  }
  return {found.begin(), found.end()};
}

// onnx-cuda's unavailable reason when the line's libraries do not load: what is missing, the
// engine pack that brings them (`install`: depz engines install cudaNN-bundled), NVIDIA's own
// installers as the other way, and the installed folders the search does not see. The
// reference's cuda_libs.missing_runtime_message, word for word.
inline std::string missing_runtime_message(int major, const std::vector<std::string> &missing, bool windows,
                                           const std::string &install, const std::vector<std::string> &unlisted) {
  const std::string m = std::to_string(major);
  std::string names, dirs;
  for (const auto &n : missing) names += (names.empty() ? "" : ", ") + n;
  for (const auto &d : unlisted) dirs += (dirs.empty() ? "" : "; ") + d;
  std::string text = "CUDA " + m + " runtime libraries not loadable: " + names + "; install them with " + install +
                     ", or install NVIDIA's CUDA " + m + " Toolkit and cuDNN 9 for CUDA " + m + " with their " +
                     (windows ? "DLL folders on PATH" : "library folders on the loader's path (ldconfig or LD_LIBRARY_PATH)");
  if (!unlisted.empty()) text += " (installed but not on PATH: " + dirs + ")";
  return text;
}

}  // namespace depz::engines
