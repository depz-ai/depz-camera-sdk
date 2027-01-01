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

On Windows the archive carries the Microsoft Visual C++ runtime DLLs the SDK needs (`msvcp140.dll`,
`vcruntime140.dll`, ...) in `bin\` beside `depz.dll`: a program finds them with the SDK's own DLLs,
when `bin\` is on its `PATH` or when every DLL of `bin\` is copied beside its `.exe`. Without them
(only `depz.dll` copied) the program needs the Microsoft Visual C++ 2015-2022 Redistributable, 14.40
or newer (<https://aka.ms/vs/17/release/vc_redist.x64.exe>), or it exits at once (status
`0xC0000135`: `vcruntime140.dll`, `msvcp140.dll` not found).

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

pkg-config prints its paths unquoted, and older versions (0.29: Ubuntu 22.04, JetPack 6) also
escape every non-ASCII byte: unpack the SDK where its path has no space and only ASCII letters,
or reach it through a link of such a name. CMake has no such limit, and neither has the
examples' Makefile (`make -C <sdk>/share/depz/examples`): it takes the SDK's folders from its
own place, not from pkg-config.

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
depz --version                        # the SDK's version (also: depz version)
```

On a Jetson TensorRT comes with JetPack (JetPack 6: TensorRT 10.3): `tensorrt-fp16` and
`tensorrt-fp32` use the system's TensorRT, nothing to install with `depz engines`. The first start of
each model takes about 5 minutes there, while TensorRT prepares it (the progress function hears
`DEPZ_PROGRESS_DETAIL_BUILDING`, the log handler one warning); later starts take seconds.

`depz engines install` and the model downloads use the system's HTTP stack: libcurl on Linux
(the package `libcurl4`) and macOS, WinHTTP on Windows; the system's certificates and proxies
apply (`HTTPS_PROXY` / `NO_PROXY`; without them the system's settings on macOS and Windows; macOS: a
proxy script (PAC) is not read, set `HTTPS_PROXY`). An interrupted download resumes; every file is checked
against its pinned sha256.

Before it uses an installed runtime the SDK checks each of its files against the SHA-256 the
install recorded: a file cut short (a full disk, an interrupted copy) or replaced is reported as
"runtime damaged" (the engine is unavailable, with the command that installs it again) and never
loaded. A file is hashed once per size and modification time (kept in `.depz-verified.json`
beside it), so the check does not see a replacement that keeps both, nor bytes that change on
disk without a write (bit rot): `depz engines verify` hashes every file again.

The SDK never downloads a runtime by itself: an engine whose pack is missing is listed as
unavailable, with the command that installs it (`depz_describe_engines`). For a machine
without network, make the pack on a connected one and carry it over:

```bash
depz engines pack cpu --platform linux-aarch64 -o engines.tar   # on the connected machine
depz engines install --from engines.tar                         # on the target
```

### Where an engine runs

An engine runs on the device it names or not at all (no fallback to another device). The proof
is in the log: after each compile the OpenVINO engine logs, at debug level on the logger
`depz_camera_sdk_inference.engines.openvino`, the devices OpenVINO compiled the model for:

```
OpenVINO compiled model.onnx for GPU: EXECUTION_DEVICES GPU.0
```

The SDK is silent unless the context has a log handler; debug records need its `log_level` too:

```c
static void on_log(void *user, depz_log_level level, const char *logger, const char *msg) {
  (void)user;
  fprintf(stderr, "%d %s: %s\n", (int)level, logger, msg);
}

int main(void) {
  depz_config_t cfg;
  depz_config_init(&cfg);
  cfg.log = on_log;
  cfg.log_level = DEPZ_LOG_DEBUG;  /* default DEPZ_LOG_WARNING */
  depz_context *ctx = NULL;
  if (depz_context_create(&cfg, &ctx) != DEPZ_OK) return 1;
  /* ... a depth stage on "openvino-GPU": its compile is logged here ... */
  depz_context_release(ctx);
  return 0;
}
```

## SLAM

Where the camera is, the path it took and a map of the place: `depz/slam.h`, over a library of its own. `libdepz_slam` is not in
this archive: take `depz-slam-native-<version>-<platform>` of the same release and unpack it over this one, so that it lies beside
`libdepz`. A `depz_slam_session` runs on a camera or a recording, beside a pipeline or alone; the header describes it. On Linux
link it with `-l:libdepz_slam.so.0`; on Windows load `depz_slam.dll` at run time. On x86-64 it needs AVX2, FMA and BMI2.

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
- Stop a running pipeline (`depz_pipeline_stop`) before `main` returns or `exit` is called, not in an `atexit`
  handler: on Windows such a handler can wait for ever.
- The `DEPZ_*` environment variables apply only through `depz_config_from_env`: a NULL config
  ignores the environment.

The whole interface, with these rules in full at the top: [API reference](api.md).
