<!-- SPDX-License-Identifier: Apache-2.0 -->
# C SDK: guide

## Build a program

A build needs a C99 or C++17 compiler (gcc, clang, MSVC 2022) and CMake 3.16 or later
(3.21 on Windows) or pkg-config.

- Ubuntu or Debian: `sudo apt install build-essential cmake pkg-config`
- Fedora or RHEL: `sudo dnf install gcc gcc-c++ make cmake pkgconf`
- macOS: `xcode-select --install`, and CMake from cmake.org or Homebrew
- Windows: Visual Studio 2022 with "Desktop development with C++" (it brings CMake); run the
  commands below in the "Developer PowerShell for VS 2022": a plain PowerShell has no `cmake`
  on its PATH.

To run, Windows needs the Microsoft Visual C++ 2015-2022 runtime
(<https://aka.ms/vs/17/release/vc_redist.x64.exe>): the SDK does not carry it, and without it
`depz.exe` and every program on the SDK exit at once (status `0xC0000135`: `vcruntime140.dll`,
`msvcp140.dll` not found). A machine with Visual Studio has it.

CMake (`/opt/depz-sdk` is where the archive was unpacked):

```cmake
find_package(depz REQUIRED)
add_executable(app app.c)
target_link_libraries(app PRIVATE depz::depz_depth)   # brings depz_inference and depz
```

```bash
cmake -S . -B build -DCMAKE_PREFIX_PATH=/opt/depz-sdk
cmake --build build
```

pkg-config (Linux, macOS):

```bash
export PKG_CONFIG_PATH=/opt/depz-sdk/lib/pkgconfig
cc -std=c99 app.c $(pkg-config --cflags --libs depz-depth) -Wl,-rpath,/opt/depz-sdk/lib -o app
```

pkg-config prints its paths unquoted: unpack the SDK where its path has no space. CMake has
no such limit.

On Windows put `bin\` on `PATH`, or copy the DLLs **and the `depz-engines` folder** beside
your program (the example project does: `$<TARGET_FILE:depz::...>` and
`${depz_ENGINE_PLUGIN_DIR}` as `depz-engines\`). Copied without that folder, a program has no
neural engine ("the onnx engine plugin is not part of this SDK build").

On Linux a camera needs read access to `/dev/video*` (the `video` group).

## The examples

```bash
cmake -S /opt/depz-sdk/share/depz/examples -B ex -DCMAKE_PREFIX_PATH=/opt/depz-sdk
cmake --build ex
./ex/list_cameras                          # the attached cameras and their modes
./ex/depth_to_disk out/ - 10               # 10 depth frames of the first camera as PFM files
./ex/depth_to_disk out/ rec.mkv 10         # ... of a recording
./ex/custom_stage_c                        # an own pipeline stage
```

`list_cameras.c` is the shortest whole program: a context, `depz_scan_cameras`, each camera's
state, and for a usable one its family and capture modes. `depth_to_disk.c` runs a pipeline
with the depth stage. Both have a C++ form (`list_cameras_cpp`, `depth_to_disk_cpp`).

`depth_to_disk` uses the classical matcher `sgbm` by default: no download, no engine pack. A
neural model is named on its command line
(`depth_to_disk out/ - 10 lite-any-stereo v2-s-640x384`); it is downloaded on first use and
needs its engine's pack (below). Without one the program stops with the error that says which
pack to install.

## Engines

The plugins are in the archive; the vendor runtimes they run on (ONNX Runtime, OpenVINO,
TensorRT, ...) are installed separately, once per machine, into the shared engines directory
(`~/.local/share/depz/engines`; `%LOCALAPPDATA%\depz\engines`):

```bash
depz engines list                     # every pack: installed or not, download and disk size
depz engines install cpu              # ONNX Runtime for the CPU
depz engines install openvino         # Intel CPU / GPU / NPU
depz engines install tensorrt12 --accept-license nvidia
depz engines verify
```

On a Jetson TensorRT comes with JetPack (JetPack 6: TensorRT 10.3): `tensorrt-fp16` and
`tensorrt-fp32` use the system's TensorRT, nothing to install with `depz engines`.

`depz engines install` and the model downloads use the system's HTTP stack: libcurl on Linux
(the package `libcurl4`) and macOS, WinHTTP on Windows; the system's certificates and proxies
apply (`HTTPS_PROXY` / `NO_PROXY`). An interrupted download resumes; every file is checked
against its pinned sha256.

The SDK never downloads a runtime by itself: an engine whose pack is missing is listed as
unavailable, with the command that installs it (`depz_describe_engines`). For a machine
without network, make the pack on a connected one and carry it over:

```bash
depz engines pack cpu --platform linux-aarch64 -o engines.tar   # on the connected machine
depz engines install --from engines.tar                         # on the target
```

## Which model on which device

A depth stage names its model (`depz_inference_create(ctx, family, variant, ...)`); these are the ones to start with
(`depz_model_default` gives an engine's own default):

| Device | Model (family, variant) |
|---|---|
| PC: Windows, Linux, macOS | `lite-any-stereo`, `v2-s-640x384` |
| Rockchip RK3588 (NPU) | `lite-any-stereo-m`, `v2-m-640x384` |
| Rockchip RK3568 / RK3566 / RK3562 | `lite-any-stereo`, `v2-s-480x288` |
| Raspberry Pi 4 (CPU) | `lite-any-stereo`, `v2-s-320x192` |

## Rules every call follows

- Every struct starts with `struct_size`; fill input structs with their `*_init` function,
  output structs with `struct_size = sizeof` and zeros.
- Every call that can fail returns `depz_status`; `depz_last_error` says why (on this thread).
- Handles are reference counted and released with `*_release` (NULL is fine).
- Frames come from `depz_pipeline_get` and are yours until `depz_frame_release`.
- The `DEPZ_*` environment variables apply only through `depz_config_from_env`: a NULL config
  ignores the environment.

The whole interface, with these rules in full at the top: [API reference](api.md).
