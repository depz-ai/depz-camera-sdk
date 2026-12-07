// SPDX-License-Identifier: Apache-2.0
//
// A shared library's version, read from its file without loading it: the
// names of its ELF version definitions (.gnu.version_d), as ONNX Runtime's
// "VERS_1.26.0"; or, for a runtime without them (OpenVINO), the vendor's
// build string in its read-only data, "2026.2.1-21919-ede283a88e3-..."; or
// a dynamic symbol named after the version (TensorRT).
// depz_describe_engines' "installed" level reads this and maps nothing.
// Internal.
#pragma once

#include <string>
#include <vector>

namespace depz::engines {

// The version definitions of an ELF file (its own soname first, as readelf
// lists them); empty when the file is not ELF or has none.
std::vector<std::string> elf_version_definitions(const std::string &path);

// The version a definition "<prefix><version>" gives ("1.26.0"), "" when none.
std::string elf_version_with_prefix(const std::string &path, const std::string &prefix);

// Whether a file starts with the ELF magic.
bool is_elf_file(const std::string &path);

// An ELF file cut short (an interrupted copy, a disk error): its header, its program headers,
// its section headers or a loadable segment's bytes lie past the file's end, "" when it is
// whole or not ELF (the platform's loader judges those), else what is missing ("the segments
// end at 21 MB, the file has 4096 bytes"). glibc's dlopen maps such a file and dies with
// SIGBUS on the missing pages: the loader asks this before it opens a runtime.
std::string elf_cut_short(const std::string &path);

// The version a dynamic symbol "<prefix><a>_<b>_<c>..." gives ("10.16.1.11" of
// tensorrt_version_10_16_1_11 with prefix "tensorrt_version_": TensorRT), "" when none: the
// file's .dynsym names, read with stdio, never loaded; remembered per path, size and mtime.
std::string elf_symbol_version(const std::string &path, const std::string &prefix);

// The version of the first build string "<Y>.<m>.<p>-<build>-<commit>" in a file's bytes
// ("2026.2.1" of "2026.2.1-21919-ede283a88e3-releases/2026/2": Y four digits, build
// digits, commit 7+ hex digits, the string starting after a NUL or at the file's start);
// "" when none. Read with stdio, never mapped; remembered per path, size and mtime.
std::string embedded_build_version(const std::string &path);
// The version written in a file's bytes after `marker` ("librknnrt version: 2.5.0 (...)"
// -> "2.5.0": digits, letters, '.', '+', '-'), "" when the marker is not there. A runtime
// without ELF version definitions (Rockchip's librknnrt) names itself this way; the
// reference reads it the same way (engines/rknn_engine.py, runtime_version).
std::string version_after_marker(const std::string &path, const std::string &marker);

}  // namespace depz::engines
