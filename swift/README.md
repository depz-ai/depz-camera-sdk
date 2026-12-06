<!-- SPDX-License-Identifier: Apache-2.0 -->
# DEPZ camera SDK for Swift

`DepzCameraSdk` is the Swift binding of the DEPZ stereo camera SDK. It runs on the native
SDK's C ABI (`libdepz`, `libdepz_inference`, `libdepz_depth`), which the Clang importer reads
from the real headers (the target `CDepz`), so no struct layout is written by hand.

| | |
|---|---|
| Platforms | **macOS 15.0 (Sequoia) or newer on Apple Silicon (arm64)**: the minimum. Linux x86_64 for development and tests. iOS: later |
| Swift | 6.0 or newer, Swift 6 language mode (tested: Xcode's 6.1 on macOS, swift.org 6.4.3 on Ubuntu 26.04) |
| Licence | the Swift sources: Apache-2.0; the native libraries in the binary targets: the DEPZ Camera Software License Agreement (EULA) |
| State | not published: the SwiftPM distribution below is built and tested, not released |

## Use

```swift
import DepzCameraSdk

for camera in try scanCameras() {
    print(camera.serial, camera.name, camera.state)
}

let model = try buildInference("sgbm", "360x640")
let pipeline = try Pipeline(source: CameraSource(findCamera()), stages: [DepthStage(model)],
                            config: PipelineConfig(streams: [.depth]))
try pipeline.start()
if let frame = try pipeline.get(timeout: .seconds(5)), let depth = try frame.depth() {
    let metres = depth.floats()!          // row after row, 0 = no depth
    print(metres[Int(depth.width) * Int(depth.height / 2) + Int(depth.width / 2)])
}
try pipeline.stop()
```

A recording works the same way, with `MkvSource(path, replayMode: .everyFrame)` as the source;
`pipeline.replay` then pauses, seeks and steps it, and `pipeline.recording` records any source to
a new file.

- **Errors**: every call throws one type, `DepzError` (`code`, `message`, `details`), with typed
  throws (`throws(DepzError)`), so `catch` gets a `DepzError`. `ErrorCode` holds the frozen codes
  of `contracts/errors.json` (generated, `tools/gen_bindings.py`). Its raw values are the C status
  values.
- **Lifetimes**: every native object is a class that releases its handle in `deinit`, in any
  order. A frame's images are `ImageView`s over the native frame, with no copy. An `ImageView`
  keeps its frame alive; `withUnsafeBytes` gives the bytes in place, `bytes()` / `floats()` /
  `row(_:)` copy them.
- **Threads**: `Calibration`, `CameraInfo`, `Inference`, `FramePacket`, `RawFrame` and
  `ImageView` are `Sendable` (the C ABI allows any thread on them and they never change);
  `Pipeline`, `MkvSource` and `CameraSource` have one consumer and are not `Sendable`.
- **Settings**: `configure(Settings(...))` before the first call; the defaults come from the
  `DEPZ_*` variables (`Settings.fromEnvironment()`).

## Examples

- `Examples/ReplayDepth`: a recording through the depth pipeline, each frame's median depth.
  `swift run ReplayDepth <recording.mkv> [model] [variant] [engine]`. Tested by
  `tools/run_tests.sh` (SGBM, and LightStereo on `onnx-cpu`).
- `Examples/ListCameras`: the attached cameras and their capture modes. It reads only. The tests
  run it only on a Mac with no camera at all (it then lists none), so a test never scans a
  developer's camera.

Both are products of the public package, so a package that depends on it runs them too:
`swift run ReplayDepth <recording.mkv>`, `swift run ListCameras`. On macOS
`tools/run_tests.sh` checks this with a separate package that depends on the public layout.

## Build and test

In the SDK's repository, `make test-swift` runs `tools/run_tests.sh`:

1. `tools/gen_bindings.py --check`: `ErrorCode.g.swift` and the layout test are current;
2. Swift: on Linux the swift.org toolchain, installed into `~/.cache/depz-ports/swift` when no
   Swift 6 is on `PATH` (its signature by gpg, or its recorded SHA-256); on macOS Xcode's;
3. the native SDK (`make native`, or `DEPZ_LIB_DIR`), the cpu engine pack (`depz engines install
   cpu`), the C layout probe;
4. `swift build` and `swift test` with warnings as errors, then the examples; on macOS also the
   binary-target package below. Each parity family prints `PARITY <family>: <n> passed`
   (`build/swift/parity-summary.txt`).

The tests check, against the vectors in `contracts/`: every struct's layout against the C
compiler's, the error codes and the error cases (`sdk/error_cases.json`), the camera catalog and
the calibration API (`calibration/api_vectors.json`, `sdk_json_vectors.json`), what of the
calibration storage the C ABI reaches (serials, product ids, the SDK JSON files), model support,
regions, input sizes and engine slugs (`model-support/`), and the golden cases
(`golden/`: six classical, four neural on `onnx-cpu`). They also check replay, replay control,
recording and controls.

To work on the package directly: `swift build -Xlinker -L<native build> -Xlinker -rpath -Xlinker
<native build>` (and the same for `swift test`, with `DEPZ_REPO` set to the repository).

## SwiftPM distribution (macos-arm64)

`tools/make_binary_targets.py --native <macOS build or unpacked macos-arm64 archive> --out <dir>`
writes:

- `DepzCameraSdk/Binaries/CDepz.xcframework`: `libdepz.1.dylib`, the C headers and the module
  map (module `CDepz`);
- `DepzCameraSdk/Binaries/DepzInference.xcframework`: `DepzInference.framework`, which is
  `libdepz_inference` with the engine plugins beside it (`Versions/A/depz-engines/`, the folder the
  library loads them from). It is a framework rather than a bare dylib because SwiftPM copies a binary
  target's dylib into the build products alone, but a framework whole. The script rewrites the
  install names (`install_name_tool`) and signs the changed files again ad hoc, so it runs on macOS;
- `DepzCameraSdk/Binaries/DepzDepth.xcframework`: `libdepz_depth.1.dylib`;
- `<name>.xcframework.zip`: each one, zipped reproducibly, and `checksums.json` with their SwiftPM
  checksums (the SHA-256 of the zip, as `swift package compute-checksum` prints it);
- `DepzCameraSdk/`: a package on the three binary targets (`path:`), with the Swift layer and the
  examples. A consumer builds it with no flags;
- `Package.release.swift`: the same manifest with `url:` and `checksum:` for the zips at
  `--base-url`, which is what a release would publish.

On macOS, `tools/run_tests.sh` builds that consumer package and runs `ReplayDepth` from it with no
`DYLD_*` variables: SGBM, and LightStereo on `onnx-cpu` through the framework's plugins.

## Names: Python to Swift

The names follow the Python SDK's (`depz_camera_sdk`, `depz_camera_sdk_inference`,
`depz_camera_sdk_depth`), changed only to Swift's conventions: lowerCamelCase members, UpperCamelCase types,
argument labels, enum cases instead of strings, and methods where reading can fail. Every name
that differs by more than its case is listed here.

| Python | Swift |
|---|---|
| `DepzError(code, message, details)` | `DepzError(_:_:details:)`; `.code`, `.message`, `.details` (`[String: JSONValue]`) |
| `ErrorCode.CAMERA_BUSY` (value `"camera_busy"`) | `ErrorCode.cameraBusy` (`.name == "camera_busy"`, `.rawValue == 7`, `.meaning`) |
| `configure(settings)`, `current_settings()` | `configure(_:)`, `currentSettings()` |
| `Settings.from_env()` | `Settings.fromEnvironment()` |
| `get_cache_dir()` | `cacheDir()` |
| `host_clock_ns()` | `hostClockNs()` |
| `scan_cameras()`, `find_camera(serial)` | `scanCameras()`, `findCamera(_:)` |
| `CameraStatus.state` (`"usable"`, `"needs_update"`, `"unusable"`) | `CameraStatus.state` (`CameraState.usable / .needsUpdate / .unusable`) |
| `CameraInfo.base_calibration` | `CameraInfo.baseCalibration()` |
| `CameraInfo.modes`, `.mode` | `CameraInfo.modes()`, `.mode()` |
| `CaptureMode.eye_w`, `.eye_h` | `CaptureMode.eyeWidth`, `.eyeHeight` |
| `camera_model_of_serial(s)`, `_of_pid(p)`, `_of_sku(s)` | `cameraModel(ofSerial:)`, `cameraModel(ofPid:)`, `cameraModel(ofSku:)` |
| `CameraModel.mono` | `CameraModel.mono` (C: `is_mono`) |
| `camera_family_modes(f)` | `cameraFamilyModes(_:)` |
| a camera family's controls | `cameraFamilyControls(_:)` |
| `Calibration.from_json(text)`, `.to_json()` | `Calibration.fromJSON(_:)`, `.toJSON()` |
| `Calibration.rescaled(w, h)` | `Calibration.rescaled(width:height:)` |
| `Calibration.control_set(name, value)` (the binding's: a new calibration) | `Calibration.settingControl(_:to:)` (a new calibration; this one is unchanged) |
| `Calibration.controls` | `Calibration.controls()` |
| `Calibration.range_factor_m()` | `Calibration.rangeFactorM` (nil unless stereo and above 0) |
| `Calibration.image_size` | `Calibration.imageSize` (`(width:height:)`) |
| `FrameSource`, `MkvSource(path, replay_mode=..., loop=..., pace_playback=...)` | `FrameSource` (a base class), `MkvSource(_:replayMode:loop:pacePlayback:)` |
| `ReplayMode` `"realtime"`, `"every_frame"` | `ReplayMode.realtime`, `.everyFrame` |
| `MkvSource.embedded_camera_info` | `MkvSource.embeddedCameraInfo()` (`JSONValue?`) |
| `MkvSource.frame_count`, `fps`, ... | `MkvSource.replayInfo()` (`ReplayInfo`) |
| `FrameSource.grab(timeout)` | `FrameSource.grab(timeout:)` (`Duration?`) |
| `CameraSource(camera, mode=..., eye_size=...)` | `CameraSource(_:modeSlug:eyeSize:)` |
| `Pipeline(source, stages, config)` | `Pipeline(source:stages:config:)` |
| `Pipeline.get(timeout)` | `Pipeline.get(timeout:)` (`Duration?`) |
| `Pipeline.last_error` | `Pipeline.lastError()` |
| `Pipeline.active_calibration` | `Pipeline.activeCalibration()` |
| `Pipeline.source_info` | `Pipeline.sourceInfo()` |
| `Pipeline.controls(scope)` (`"pipeline"`, `"inference"`, `"filter:<slug>"`, ...) | `Pipeline.controls(_:)` (`ControlScope.pipeline`, `.inference`, `.filter(slug)`, ...; `ControlScope("filter:<slug>")` from a name) |
| `ControlSet.controls`, `.control_get(name)`, `.control_set(name, value)` | `ControlSet.all()`, `.get(_:)`, `.set(_:_:)` (`ControlValue.number / .text`) |
| `Control.enum_values` | `Control.members` (`[EnumMember]`) |
| `Pipeline.recording.start(path, options)` | `Pipeline.recording.start(_:cameraControls:)` |
| `Recording.capture_still(path, timeout=)` | `Recording.captureStill(_:timeout:)` |
| `Pipeline.replay.seek(pts_us)`, `.seek(frame=)` | `Pipeline.replay?.seek(ptsUs:)`, `.seek(frame:)` |
| `PipelineConfig(streams=[Stream.DEPTH, ...])` | `PipelineConfig(streams: [.depth, ...])` (`Streams`, an option set) |
| `PipelineConfig.output_drop_policy` `"oldest"` / `"block"` | `PipelineConfig.outputDropPolicy` `DropPolicy.oldest / .block` |
| `PipelineConfig.canvas_size` `(height, width)` | `PipelineConfig.canvasSize` `(width:height:)` |
| `PipelineConfig.pipeline_depth` | `PipelineConfig.pipelineDepth` |
| `PipelineConfig.mono_eye` `"left"` / `"right"` | `PipelineConfig.monoEye` `Eye.left / .right` |
| `InferenceRoi(x, y, w, h, frame_width)` | `InferenceRoi(x:y:w:h:frameWidth:)` (what Python refuses here, the native SDK refuses when the pipeline is made, with the same message) |
| `FramePacket.left`, `.right`, `.rectified_left`, `.disparity`, `.depth`, `.point_cloud`, ... | `FramePacket.left()`, `.right()`, `.rectifiedLeft()`, `.disparity()`, `.depth()`, `.pointCloud()` (methods: reading can fail) |
| `FramePacket.source_frame_idx`, `.pts_us`, `.right_shift_px` | `.sourceFrameIdx`, `.ptsUs`, `.rightShiftPx` |
| NumPy images | `ImageView` (`withUnsafeBytes`, `bytes()`, `floats()`, `row(_:)`) |
| `RawFrame.payload` | `RawFrame.payload()` (a copy) |
| `build_inference(slug, variant, engine=, input_size=)` | `buildInference(_:_:engine:inputSize:)` |
| `download_model(slug, variant, engine=)` | `downloadModel(_:_:engine:)` |
| the inference's `control_set(name, value)` | `Inference.setControl(_:_:)` |
| `DepthStage(inference)` | `DepthStage(_:)` |
| `model_support(family, variant, engine, input_size)` | `modelSupport(_:variant:engine:inputSize:)` |
| `ModelSupport.region_sizes` `((h, w), ...)` | `ModelSupport.regionSizes` `[ModelSize]` (`height`, `width`) |
| `input_size_support(model, engine)` | `inputSizeSupport(_:engine:)` |
| `parse_engine_slug(slug)` | `parseEngineSlug(_:)` (`(kind:deviceOrEp:)`) |
| — | `JSONValue` (Swift only: the JSON of details and of the C ABI's texts) |

Not bound yet: recalibration, filters by name beyond their controls, a program's own sources,
stages and engines, engine packs and caches, the canvas and rectification calls, photos and
metrics.
