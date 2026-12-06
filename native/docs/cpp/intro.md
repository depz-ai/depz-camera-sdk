<!-- SPDX-License-Identifier: Apache-2.0 -->
# C++ SDK

The DEPZ camera SDK for C++: `depz/depz.hpp`, a header-only C++17 layer over the
[C SDK](../c/intro.md)'s libraries. It turns a DEPZ stereo or mono camera, or an MKV recording
of one, into frame-numbered packets of raw and rectified eyes, disparity, metric depth and a
point cloud, with RAII handles, `std::string` and `std::vector` results, and every failure a
`depz::DepzError` carrying the C code (`e.code()`, a `depz::ErrorCode`). Its names follow the
Python SDK's.

It ships in the same archive as the C SDK, `depz-sdk-native-<version>-<platform>.tar.gz`
(`.zip` on Windows) on the GitHub Release: Linux x86_64 and ARM64 (glibc 2.28 or newer;
NVIDIA Jetson: preview, not fully verified in 0.3.0), Windows x64 and macOS 15 Sequoia or newer
on Apple Silicon (preview, not fully verified in 0.3.0). Windows ARM64: nothing ships for it in
0.3.0 (planned). The archive's layout, platforms and licences: the
[C SDK's introduction](../c/intro.md); on macOS, after unpacking a browser download, remove
the quarantine attribute first, as [it says](../c/intro.md#get-it).

A program links the libraries as a C program does (`depz::depz_depth` in CMake, `depz-depth`
in pkg-config) and includes `<depz/depz.hpp>`; the C declarations stay available beside it.

Removing it, and what it leaves outside the folder: the
[C SDK's introduction](../c/intro.md#removing-it).

## Next

- [Guide](guide.md): a first program, building it, the examples.
- [API reference](api.md): every declaration of `depz/depz.hpp` with its comment.
- Each camera family: its models, capture modes and controls (the links at the top of the
  API reference).
