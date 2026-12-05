<!-- SPDX-License-Identifier: Apache-2.0 -->
# C SDK

The DEPZ camera SDK for C: three libraries with a C99 interface that turn a DEPZ stereo or
mono camera, or an MKV recording of one, into frame-numbered packets of raw and rectified
eyes, disparity, metric depth and a point cloud. The same libraries carry the C++17 header
(the [C++ SDK](../cpp/intro.md)), the C# package and the Python SDK.

| Library | Header | What | CMake target | pkg-config |
|---|---|---|---|---|
| `libdepz` | `depz/depz.h` | cameras, recordings, calibration and recalibration, controls, the pipeline | `depz::depz` | `depz` |
| `libdepz_inference` | `depz/inference.h` | the model catalog and the inference engines | `depz::depz_inference` | `depz-inference` |
| `libdepz_depth` | `depz/depth.h` | the depth models and the pipeline's depth stage | `depz::depz_depth` | `depz-depth` |

## Get it

One archive per platform on the GitHub Release,
`depz-sdk-native-<version>-<platform>.tar.gz` (`.zip` on Windows), with a `.sha256`:

| Platform | Archive | Runs on |
|---|---|---|
| Linux x86_64 | `linux-x86_64` | glibc 2.28 or newer: Ubuntu 20.04+, Debian 11+, RHEL 8+ |
| Linux ARM64 | `linux-aarch64` | glibc 2.28 or newer: Raspberry Pi OS 11+, Rockchip boards; NVIDIA Jetson: preview, not fully verified in 0.3.0 |
| Windows x64 | `windows-amd64` | Windows 10 or newer, with the Visual C++ 2015-2022 runtime |
| macOS | `macos-arm64` | macOS 15 Sequoia or newer, Apple Silicon: preview, not fully verified in 0.3.0; Intel Macs are not supported |

Windows ARM64: nothing ships for it in 0.3.0 (planned). The archive works wherever it is
unpacked: each library finds the others beside it.

## What is in the archive

| Path | What |
|---|---|
| `lib/` | the three libraries (Windows: `bin/*.dll`, `lib/*.lib`; macOS: `lib/*.dylib`) |
| `lib/depz-engines/` | the engine plugins (Windows: `bin/depz-engines/`); on Linux aarch64 also MNN |
| `bin/depz` | the command line: `depz engines list / install / verify / prune / pack` |
| `include/depz/` | `depz.h`, `inference.h`, `depth.h` (C99) and `depz.hpp` (C++17) |
| `lib/cmake/depz/`, `lib/pkgconfig/` | `find_package(depz)` and pkg-config |
| `share/doc/depz/` | `EULA`, `LICENSE`, `NOTICE`, `third_party/` and these docs |
| `share/depz/examples/` | the example programs, with a CMake project and a pkg-config Makefile |

## Removing it

The SDK is the unpacked folder: delete it. What it fetched lives outside it, per user:
the engine runtimes (`~/.local/share/depz/engines`; macOS `~/Library/Application
Support/depz/engines`; Windows `%LOCALAPPDATA%\depz\engines`) and the downloaded models
(`~/.cache/depz`; macOS `~/Library/Caches/depz`; Windows `%LOCALAPPDATA%\depz\Cache`).
Delete those folders too when no other DEPZ program on the computer uses them (the viewer
and the Python SDK share the models folder). The library writes no other files.

## Next

- [Guide](guide.md): build a program, the examples, the engines, the rules every call follows.
- [API reference](api.md): every declaration of the three headers with its comment.
- Each camera family: its models, capture modes and controls (the links at the top of the
  API reference).

## Licence

The libraries are under the DEPZ Camera Software License Agreement (`EULA`): they work with
DEPZ cameras. The open sources of the SDK and its headers are under Apache-2.0 (`LICENSE`);
the third-party code they contain under its own licences (`NOTICE`, `third_party/`).
