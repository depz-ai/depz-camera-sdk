<!-- SPDX-License-Identifier: Apache-2.0 -->
# DEPZ camera SDK, native

The native SDK of DEPZ stereo cameras: C++20 inside, a C ABI outside, one
shared library per module, and a header-only C++ wrapper.

| Library | Header | What |
|---|---|---|
| `libdepz` | `depz/depz.h` | errors, context, cameras, calibration, frames, sources, the pipeline and its stages, controls, recalibration; an own source, an own stage |
| `libdepz_inference` | `depz/inference.h` | models, engines, inference; an own engine, an own model |
| `libdepz_depth` | `depz/depth.h` | the depth stage, its region, depth from disparity |
| `libdepz_slam` | `depz/slam.h` | SLAM: the camera's path and a map of the place. Closed, not built from this tree, an archive of its own: [`slam/`](slam/README.md) |
| (header only) | `depz/depz.hpp` | C++17 RAII handles, `depz::DepzError` with `depz::ErrorCode`, base classes of the extensions |

The rules of the interface (ownership, threads, errors, versions,
extensions) are in `contracts/sdk/c_api.md` of the SDK's development
repository; the decisions of the port in `contracts/sdk/porting.md`.

**State (0.4.x): the native SDK is the SDK that ships.** The C / C++ archives, the
client Python wheels (`depz-camera-sdk`), the C#, Unity, Rust, Java, TypeScript, Swift and
Android bindings and the viewer all run on these libraries; each port milestone is recorded in
`contracts/sdk/porting.md`. In the libraries:

- **Cameras**: finding and opening them (`depz_scan_cameras`, `depz_find_camera`,
  `depz_camera_on_usb_port`), live capture on Linux (V4L2, or the SDK's own UVC code over
  usbfs), Windows (Media Foundation), macOS (AVFoundation) and Android (the USB file
  descriptor of `UsbManager`), the camera clock of the UVC metadata, controls, the stand-in
  camera for tests.
- **Calibration and geometry**: the lens models (OpenCV's pinhole, Kannala-Brandt, EUCM,
  mrcal's splined stereographic), rectification, the wide-angle view window with its regions,
  `depz_calibration_view_direction_of_raw`, the stereo and mono (Odin) camera models, depth
  from disparity and the point cloud.
- **Recordings**: reading, replaying and writing the recording format of schema 6, the
  pipeline's own recordings.
- **The pipeline**: its worker, output queue, streams, metrics, photo mode, the standard
  filters, the region of interest, recalibration with the correction stored in the camera.
- **Inference**: the model catalog and downloads, the engine plugins (`libdepz_engine_*`:
  onnx with CPU, CUDA 12 / 13, DirectML, MIGraphX, CoreML and QNN; openvino; tensorrt and
  tensorrt11; rknn; mnn; litert), installed as engine packs (`depz engines install ...`);
  classical (SGBM, StereoBM), stereo and monocular neural depth.
- **Extension points**: an own source, stage, engine and model, run by the pipeline.

Every function of the headers exists. The parts that are closed (camera drivers,
calibration, rectification, recalibration, the catalog's models) live in the private part of
the build and return `DEPZ_E_UNAVAILABLE` in a build of this open tree alone; without the
closed part a camera opens without a calibration.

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
`DEPZ_CALIBRATION_WEB=off`, ...): each builds its config with `depz_config_from_env`. A NULL
config ignores the environment; use `depz_config_from_env` to honour `DEPZ_*`.

### The command `depz-camera`

```bash
./bin/depz-camera check      # in the build folder: ./build/depz-camera
./bin/depz-camera prepare
```

`check` says what is installed for the SDK on this computer, what is missing, and the one command that repairs it. It
installs and downloads nothing, opens no camera's stream and never offers a firmware. `prepare` does the work of a model's first
start ahead: the engine pack when it is missing, the model's files, and the model's preparation on its engine (minutes with
TensorRT); without a name it takes the model recommended for this computer. An engine part under another company's licence is never
accepted by itself: the command stops, names the licence and prints the command that accepts it. Both take `--json` for a
program and end with the installer's exit codes (`depz-camera --help`). The same as functions: `depz_check` and
`depz_prepare_model` (`depz/inference.h`), `depz::check_computer` and `depz::prepare_model`.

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
