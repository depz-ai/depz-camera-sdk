<!-- SPDX-License-Identifier: Apache-2.0 -->
# DEPZ camera SDK, native

The native SDK of DEPZ stereo cameras: C++20 inside, a C ABI outside, one
shared library per module, and a header-only C++ wrapper.

| Library | Header | What |
|---|---|---|
| `libdepz` | `depz/depz.h` | errors, context, cameras, calibration, frames, sources, the pipeline and its stages, controls, recalibration; an own source, an own stage |
| `libdepz_inference` | `depz/inference.h` | models, engines, inference; an own engine, an own model |
| `libdepz_depth` | `depz/depth.h` | the depth stage, its region, depth from disparity |
| (header only) | `depz/depz.hpp` | C++17 RAII handles, `depz::DepzError` with `depz::ErrorCode`, base classes of the extensions |

The rules of the interface (ownership, threads, errors, versions,
extensions) are in `contracts/sdk/c_api.md` of the SDK's development
repository; the decisions of the port in `contracts/sdk/porting.md`.

**State: the milestones N2 (timing and geometry), N3 (capture, recordings, the
pipeline), N4 (recalibration), N5a-c (the engine plugins, the engines onnx-cpu,
openvino, onnx with CUDA, TensorRT, rknn and mnn, model support) and N6a
(classical depth), each recorded in `contracts/sdk/porting.md`; what is
listed below is what N2 and N3 brought.** Every function of the headers exists.
The extension points work (an own source, stage, engine and model, run by the
pipeline). Ported: the errors (the reference's `DepzError`), the settings
(`depz_config_from_env`), frame timing with the camera families' timing model
and the camera-clock sync, the lens models' maths (EUCM, mrcal's splined
stereographic, Kannala-Brandt, OpenCV's pinhole model, the wide-angle
view window, and the OpenCV routines the reference's geometry calls, reproduced),
the frame-info ring, the catalog's camera models and the serial rule, depth
from disparity and the point cloud, the recording format of schema 6
(reading, replaying and writing a recording, bit-exact on the contract's
vectors), the pipeline's worker thread, output queue, metrics and streams,
the recordings of a pipeline (`depz_recording_*`), the calibration handle
(its controls, canvas, maps, rectifying, depth and points over the closed
geometry), the catalog's lookups (`depz_camera_model_of_*`), the context's
cache root (`depz_context_cache_dir`),
Linux capture (V4L2 with the camera clock of the UVC metadata node), and
finding cameras (`depz_scan_cameras`, `depz_find_camera`: the attached
devices from Linux's sysfs, the DEPZ name rule, the camera specifications as
data) with their live source (`depz_source_create_camera`), the classical
matchers SGBM and StereoBM (OpenCV's, with the reference's controls and
output; internal until the depth stage is wired) and the depth stage's
disparity rules; in the closed part, the calibration reader with the flash
read, the calibration and rectification. Without the closed part a camera
opens without a calibration.
Everything else returns `DEPZ_E_NOT_IMPLEMENTED`. The parts that are closed
(camera drivers, calibration, rectification, recalibration, the catalog's
models) return `DEPZ_E_UNAVAILABLE` in a build of this open tree alone.

## Build

Needs CMake 3.28 or later and a C++20 compiler (gcc 11+, clang 14+).
nlohmann/json (header only, the libraries' JSON) and, for the tests, doctest
are fetched at configure time, each pinned by its SHA-256. OpenCV 4.14.0
(`core`, `imgproc`, `imgcodecs` with its own libjpeg-turbo, `flann`,
`features2d`, `calib3d`; `cmake/OpenCV.cmake`, pinned by SHA-256) is built
once per machine into `~/.cache/depz-native-deps/opencv-4.14.0-<hash>` and
reused by every build (`-DDEPZ_NATIVE_DEPS_DIR`,
`-DDEPZ_OPENCV_ARCHIVE=<local copy of the archive>`, or
`-DDEPZ_OPENCV_DIR=<a prebuilt OpenCV>`). `nasm` on the PATH gives its JPEG
decoder its SIMD (`-DDEPZ_OPENCV_JPEG_SIMD=AUTO|ON|OFF`).

```bash
cmake -S . -B build -G "Unix Makefiles"
cmake --build build -j 10
ctest --test-dir build -j 10 --output-on-failure
```

Options: `-DDEPZ_BUILD_TESTS=OFF`, `-DDEPZ_BUILD_EXAMPLES=OFF`,
`-DDEPZ_WARNINGS_AS_ERRORS=ON` (CI), `-DDEPZ_WITH_PRIVATE=OFF|ON` (the
closed part; on when `../depz-camera-sdk-native-private` is there, or set
`DEPZ_PRIVATE_DIR`), `-DDEPZ_CONTRACTS_DIR=<contracts>` (the vectors of the
parity harness), `-DDEPZ_VERSION=X.Y.Z` (the version the libraries
report; a developer build is 0.0.0). `cmake --install build --prefix <dir>`
installs the SDK as a program uses it (`cmake/Install.cmake`): the libraries
(RPATH `$ORIGIN`), the engine plugins in `<libdir>/depz-engines/`, the `depz`
command line, the headers, the CMake package (`find_package(depz)`:
`depz::depz`, `depz::depz_inference`, `depz::depz_depth`), pkg-config files
(`depz`, `depz-inference`, `depz-depth`), the licences and notices, the docs
(`docs/c/`, `docs/cpp/`) and the examples with a CMake project
and a Makefile (`examples/installed/`; no pkg-config needed in the installed SDK). The release archives are
that tree, built with the closed part (`docs/c/guide.md`).

In the development repository: `make native` and `make test-native`.

## Run

Windows: the engines' runtimes (ONNX Runtime) need the Microsoft Visual C++ runtime 14.40 or newer in the process. The SDK itself also loads with an older one in versions after 0.3.4 (up to 0.3.4 `depz.dll` failed to load there: LoadLibrary error 1114, ERROR_DLL_INIT_FAILED, or the process ended while loading it). A process that loads an older copy first (a JDK that bundles msvcp140 14.36, such as Oracle JDK 22) gets `unavailable` from those engines ("LoadLibraryExW failed: 1114"). With a JDK, use one that bundles 14.40 or newer (Temurin 25 does): a JDK's own runtime is loaded before the system's, so installing the redistributable does not replace its msvcp140; such a JDK's msvcp140 14.40 comes without msvcp140_1, which the onnx-cpu engine also needs and which is then loaded from the system: there `depz.dll` and openvino load, and onnx-cpu needs the VC++ Redistributable 14.40+ installed (without it the engine is refused as `unavailable`, `vc_runtime_missing` naming msvcp140_1.dll); otherwise install the current VC++ Redistributable (x64).

The examples are built into `build/examples/` and run by ctest:

```bash
./build/examples/custom_source   # an own frame source (a synthetic stereo camera), C
./build/examples/custom_stage    # an own pipeline stage, C++
./build/examples/custom_engine   # an own inference engine, C
./build/examples/custom_model    # an own depth model under the depth stage, C++
./build/examples/replay_record in.mkv copy.mkv   # a recording replayed and recorded again, C++
./build/examples/list_cameras    # the attached cameras (C; list_cameras_cpp: C++)
./build/examples/depth_to_disk out/ rec.mkv 10   # depth frames as PFM files (C; depth_to_disk_cpp: C++); no model: SGBM on two eyes, the catalog's mono model on one
./build/examples/custom_stage_c  # an own pipeline stage, C
```

The examples honour the `DEPZ_*` settings (`DEPZ_RECALIBRATION=off`, `DEPZ_CORRECTION_STORE=off`,
`DEPZ_CALIBRATION_API=off`, ...): each builds its config with `depz_config_from_env`. A NULL
config ignores the environment; use `depz_config_from_env` to honour `DEPZ_*`.

A program of your own:

```bash
cc  -std=c99   prog.c   -Iinclude -Lbuild -ldepz_depth -ldepz_inference -ldepz
c++ -std=c++17 prog.cpp -Iinclude -Lbuild -ldepz_depth -ldepz_inference -ldepz
```

## Tests

`ctest` runs: `abi` (the C ABI: versions, struct sizes, errors, lifetimes,
extensions, every stub and every closed entry point, the cameras attached;
a camera streamed only with `DEPZ_TEST_CAMERA_SERIAL=<serial>`), `abi.recording`
(replays, the pipeline's worker, recordings), `exports.*` (each library
exports exactly its header's functions), `example.*`, `unit.*` (`unit.open`:
the geometry, timing model, frame-info ring, camera catalog, DEPZ name rule,
camera specifications, depth maths, classical matchers and disparity rules on
small cases the reference generated, `tests/open_fixtures.inc`;
`unit.classical`: the classical matchers and the disparity rules;
`unit.opencv`: the OpenCV linked; `unit.capture`: the Linux capture and the
sysfs listing on a tree of its own, a camera streamed only with
`DEPZ_TEST_CAMERA=/dev/videoN,family,fourcc,width,height,fps,stereo`) and
`parity.unit` (the harness's own cases, and that its list names every
family), one `parity.<family>` per vector family (the reference's vectors,
which are not published with this tree: "contracts not found: skipped"
without them; `tests/run_parity.py` prints the report per family) and
`dist.installed` (this build installed into a folder with a space in its name,
the examples built against it through `find_package(depz)` and pkg-config, and
run: `tests/check_installed.cmake`, also installed as
`share/depz/examples/check/` to check an unpacked archive).

The API references, `docs/c/api.md` and `docs/cpp/api.md`, are generated from the headers
(`scripts/gen_api_md.py`; the camera-family pages beside them from the catalog:
`tools/docs/gen_camera_family_docs.py`, both run by `scripts/regen_docs.sh`); change the
headers' comments, not the files.

See `CONTRIBUTING.md` for the style and for adding an extension.

## Licence

Apache License 2.0: see `LICENSE` and `NOTICE`. The closed parts
(`DEPZ_WITH_PRIVATE`) are not part of this tree and are not under this licence.
