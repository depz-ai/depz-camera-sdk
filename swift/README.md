<!-- SPDX-License-Identifier: Apache-2.0 -->
# DEPZ camera SDK for Swift

`DepzCameraSdk` is the Swift binding of the DEPZ stereo camera SDK. It runs on the native
SDK's C ABI (`libdepz`, `libdepz_inference`, `libdepz_depth`), which the Clang importer reads
from the real headers (the target `CDepz`), so no struct layout is written by hand.

| | |
|---|---|
| Platforms | **macOS 15.0 (Sequoia) or newer on Apple Silicon (arm64)**: the minimum. Linux x86_64 for development and tests. iOS and iPadOS 17: `docs/ios/` |
| Swift | 6.0 or newer, Swift 6 language mode (tested: Xcode's 6.1 on macOS, swift.org 6.4.3 on Ubuntu 26.04) |
| Licence | the Swift sources: Apache-2.0; the native libraries in the binary targets: the DEPZ Camera Software License Agreement (EULA) |
| State | iPhone and iPad: `DepzCameraSdk-ios-<version>.zip` on the [release](https://github.com/depz-ai/depz-camera-sdk/releases/latest) (`docs/ios/install.md`). macOS: not published, the SwiftPM distribution below is built and tested, not released |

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
  A pipeline's handles (`controls(_:)`, `recording`, `replay`, `recalibration`) are values made
  at each access that keep the pipeline while they live; the pipeline keeps none of them, so it
  is freed when its last reference goes (no cycle).
- **Threads**: `Calibration`, `CameraInfo`, `Inference`, `FramePacket`, `RawFrame` and
  `ImageView` are `Sendable` (the C ABI allows any thread on them and they never change);
  `Pipeline`, `MkvSource` and `CameraSource` have one consumer and are not `Sendable`.
- **Settings**: `configure(Settings(...))` before the first call; the defaults come from the
  `DEPZ_*` variables (`Settings.fromEnv()`).

## A camera on a robot

A camera that moves wants short exposures. The set `exposureLowBlur` lets the SDK's automatic
exposure raise the gain first and keep the exposure under one half period of the mains; `exposureLowNoise` is
the default, the cleanest picture. `exposureLowLight` is for dark
rooms and a camera that stands still: longer exposures, fewer frames per second.

```swift
import DepzCameraSdk

let pipeline = try Pipeline(source: CameraSource(findCamera()), config: PipelineConfig(streams: [.raw]))
try pipeline.start()
let camera = pipeline.controls(.camera)
let notApplied = try camera.setMany(exposureLowBlur)
if notApplied.isEmpty { try camera.set("exposure_max_ms", .number(5)) }   // shorter still
if let frame = try pipeline.get(timeout: .seconds(5)), let t = try frame.timing() {
    print(Double(t.exposureNs) / 1e6, "ms, gain", t.gain.map { "\($0)" } ?? "not known")
}
try pipeline.stop()
```

The settings of the automatic (`exposure_min_ms`, `exposure_max_ms`, `gain_min`, `gain_max`,
`exposure_priority`, `exposure_lock`) and the exposure in ms (`exposure_ms`, written in manual
exposure: `auto_exposure` 1) are ordinary camera controls, listed only where the SDK runs the
exposure: today a Varius, a Minima or a Clarity on Linux. Elsewhere `setMany` returns their names as
not applied and the camera keeps its own automatic; the code above works either way.

Units: the timing's exposure is in ns, these controls' in ms, fractions included: a limit of 0 is
none, and a limit reads as the step in force. The gain is the value of the camera's `gain`
control, not a factor, and is `nil` when it is not known: the camera's own automatic runs, or the
frame lies around a change of it.

## Engine packs

A neural model (such as `buildInference("lite-any-stereo", "v2-s-640x384")`) runs on an engine
whose runtime is installed once per machine: an engine pack (`cpu`: ONNX Runtime on the CPU, and
CoreML on macOS; `openvino`: Intel; `cuda12-bundled`: NVIDIA, a large download under NVIDIA's
licence; the full list: `contracts/models/engines.json`). A program installs them itself:

```swift
try installEngines(["cpu"], progress: { stage, done, total in
    print(stage, done, total)
    return true                       // false cancels
})
try installEngines(["cuda12-bundled"], options: EngineInstallOptions(acceptLicenses: ["nvidia"]))
```

- It downloads each pinned file (resuming an interrupted download), checks its sha256 and size and
  unpacks it into the shared engines folder, under that folder's lock. A pack already installed
  is not downloaded again. A model on the pack's engine can be built right after, in the same
  process.
- `progress` gets the `"download"` stage, the bytes done of the current file and its total;
  returning `false` cancels the install (`ErrorCode.aborted`; the partial download is kept and the
  next call resumes it). A `DepzError` it throws cancels too and is what `installEngines` throws.
- `EngineInstallOptions`: `enginesDir` (another folder; the library then finds the packs only
  through `addEngineSearchPath(_:)`), `indexMirror` (a URL or folder serving the pinned files by
  name), `acceptLicenses`.
- Errors: `invalidArgument` (no pack, a name with a comma, a licence not accepted: details
  `licence`), `notFound` (no pack of that name: details `packs`), `unsupportedPlatform`,
  `downloadFailed`, `ioError`, `aborted` (progress returned false). Another install into the same
  folder holds its lock: the call waits for it.
- Without network: `packEngines(_:to:)` (or `depz engines pack` of the native SDK archive) writes
  the packs' files into an archive on a machine that has network, and
  `installEngines(fromArchive:)` installs from it. `listEnginePacks()`, `verifyEngines()` and
  `pruneEngines()` are the rest of `depz engines`.

Without its pack, building a model on that engine fails with `ErrorCode.unavailable`, and the
message names the call to make, such as `engine pack not installed: installEngines(["cpu"])`
(`details["install"]` keeps the command). `describeEngines()` lists every engine and whether it
runs here (`available`, `unavailableReason`, `engineClass`); `probeEngine(_:)` loads one to be sure.

The packs go to the shared engines folder, where the library finds them:

- Linux: `$XDG_DATA_HOME/depz/engines` when that is set, else `~/.local/share/depz/engines`
- macOS: `~/Library/Application Support/depz/engines`

## SLAM

Where the camera is, the path it took and a map of the place: the optional Swift package `DepzCameraSdkSlam`, with a
native library of its own. A `SlamSession` runs beside a `Pipeline` on the same source or alone, live or on a recording.
This package does not need it; without its library a session fails with `ErrorCode.unavailable`, "SLAM is not installed".
Its sources are in `slam/`, open as these; the library is closed and comes compiled, `depz-slam-native-<version>-macos-arm64` on the
release.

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
(`golden/`), most of them through the conformance suite (`sdk/conformance/`). They also check replay, replay control,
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
  examples. A consumer builds it with no flags.

The release's own manifest (`url:` and `checksum:`) is `tools/make_public_package.py`'s.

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
| `Settings.from_env()` | `Settings.fromEnv()` |
| `Settings.linux_backend` (`"v4l2"` / `"usbfs"`) | `Settings.linuxBackend` (`LinuxBackend.v4l2` / `.usbfs`) |
| `Settings.camera_clock` | `Settings.cameraClock` |
| `get_cache_dir()` | `cacheDir()` |
| `host_clock_ns()` | `hostClockNs()` |
| `scan_cameras()`, `find_camera(serial)` | `scanCameras()`, `findCamera(_:)` |
| `system_info(list_cameras=True).cameras` (`AttachedCamera`) | `listCameras()` (`AttachedCamera`) |
| `CameraStatus.state` (`"usable"`, `"needs_update"`, `"unusable"`) | `CameraStatus.state` (`CameraState.usable / .needsUpdate / .unusable`) |
| `CameraInfo.base_calibration` | `CameraInfo.baseCalibration()` |
| `CameraInfo.modes`, `.mode` | `CameraInfo.modes()`, `.mode()` |
| `CaptureMode.eye_w`, `.eye_h` | `CaptureMode.eyeWidth`, `.eyeHeight` |
| `camera_model_of_serial(s)`, `_of_pid(p)`, `_of_sku(s)` | `cameraModel(ofSerial:)`, `cameraModel(ofPid:)`, `cameraModel(ofSku:)` |
| `CameraModel.mono` | `CameraModel.mono` |
| `camera_family_modes(f)` | `cameraFamilyModes(_:)` |
| a camera family's controls | `cameraFamilyControls(_:)` |
| `Calibration.from_json(text)`, `.to_json()` | `Calibration.fromJSON(_:)`, `.toJSON()` |
| `Calibration.rescaled(w, h)` | `Calibration.rescaled(width:height:)` |
| `Calibration.control_set(name, value)` (the binding's: a new calibration) | `Calibration.settingControl(_:to:)` (a new calibration; this one is unchanged) |
| `Calibration.controls` | `Calibration.controls()` |
| `Calibration.range_factor_m()`, `.range_factor_m(rectify_alpha)` | `Calibration.rangeFactorM` (nil unless stereo and above 0), `.rangeFactorM(rectifyAlpha:)` |
| `Calibration.image_size` | `Calibration.imageSize` (`(width:height:)`) |
| `FrameSource`, `MkvSource(path, replay_mode=..., loop=..., pace_playback=...)` | `FrameSource` (a base class), `MkvSource(_:replayMode:loop:pacePlayback:)` |
| `ReplayMode` `"realtime"`, `"every_frame"` | `ReplayMode.realtime`, `.everyFrame` |
| `MkvSource.embedded_camera_info` | `MkvSource.embeddedCameraInfo()` (`JSONValue?`) |
| `MkvSource.frame_count`, `fps`, ... | `MkvSource.replayInfo()` (`ReplayInfo`) |
| `FrameSource.grab(timeout)` | `FrameSource.grab(timeout:)` (`Duration?`) |
| `CameraSource.list_camera_controls()`, `MkvSource.list_camera_controls()` | `FrameSource.listCameraControls()` (`[Control]`; `CameraSource` and `MkvSource` inherit it) |
| `CameraSource(camera, mode=..., eye_size=...)` | `CameraSource(_:modeSlug:eyeSize:)` |
| `Pipeline(source, stages, config)` | `Pipeline(source:stages:config:)` |
| `Pipeline.get(timeout)` | `Pipeline.get(timeout:)` (`Duration?`) |
| `Pipeline.last_error` | `Pipeline.lastError()` |
| `Pipeline.active_calibration` | `Pipeline.activeCalibration()` |
| `Pipeline.source_info` | `Pipeline.sourceInfo()` |
| `Pipeline.controls(scope)` (`"pipeline"`, `"inference"`, `"filter:<slug>"`, ...) | `Pipeline.controls(_:)` (`ControlScope.pipeline`, `.inference`, `.filter(slug)`, ...; `ControlScope("filter:<slug>")` from a name) |
| `ControlSet.controls`, `.control_get(name)`, `.control_set(name, value)`, `.set_many(values)`, `.reset()` | `ControlSet.all()`, `.get(_:)`, `.set(_:_:)` (`ControlValue.number / .text`), `.setMany(_:)` (in the order given; the names not applied), `.reset()` |
| `Control.enum_values` | `Control.members` (`[EnumMember]`) |
| `depz_camera_sdk_depth.filters` (a filter by its slug), `FILTER_SLUGS`, `FilterContext` | `Filter(_:)` (`apply(_:width:height:strideValues:)`, `controlGet` / `controlSet`, `setContext(_:)`), `filterSlugs()`, `FilterContext` |
| `Pipeline.recording.start(path, options)` | `Pipeline.recording.start(_:options:)` (`RecordingOptions(cameraControls:)`) |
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
| `RawFrame.device_time` (`UvcFrameTime`) | `RawFrame.deviceTime` (`UvcFrameTime`; nil: none) |
| `RawFrame.frame_record` (`CameraFrameRecord`) | `RawFrame.frameRecord` (`CameraFrameRecord`; nil: the exposure came from the controls) |
| `RecalibrationStatus.error` | `RecalibrationStatus.error` (nil: the last correction was put in force) |
| `build_inference(slug, variant, engine=, input_size=)` | `buildInference(_:_:engine:inputSize:)` |
| `download_model(slug, variant, engine=)` | `downloadModel(_:_:engine:)` |
| the inference's `control_get(name)`, `control_set(name, value)` | `Inference.getControl(_:)`, `.setControl(_:_:)` |
| `DepthStage(inference)` | `DepthStage(_:)` |
| `model_support(family, variant, engine, input_size)` | `modelSupport(_:variant:engine:inputSize:)` |
| `ModelSupport.region_sizes` `((h, w), ...)` | `ModelSupport.regionSizes` `[ModelSize]` (`height`, `width`) |
| `input_size_support(model, engine)` | `inputSizeSupport(_:engine:)` |
| `parse_engine_slug(slug)` | `parseEngineSlug(_:)` (`(kind:deviceOrEp:)`) |
| `build_inference(..., engine_options={...})` | `buildInference(_:_:engine:inputSize:options:)` (`EngineOptions`: `numThreads`, `maxConcurrentRuns`, `cpus`, `extras`) |
| `list_engines("all")`, `EngineInfo` | `describeEngines()`, `EngineInfo` (`engineClass`: `EngineClass`) |
| the engine probe | `probeEngine(_:)` |
| `InferenceBase.engine_info()` -> `RunningEngineInfo` | `Inference.engineInfo()` -> `RunningEngineInfo?` |
| `is_model_cached(slug, variant, engine=)` | `isModelCached(_:_:engine:inputSize:)` |
| `engine_cache_status(family, variant)`, `clear_engine_caches(kinds, family, variant)` | `engineCacheStatus(_:_:)`, `clearEngineCaches(kinds:family:variant:)` |
| — (`depz engines install / list / pack / verify / prune`) | `installEngines(_:progress:options:)`, `installEngines(fromArchive:progress:options:)`, `listEnginePacks(options:)`, `packEngines(_:to:progress:options:)`, `verifyEngines(options:)`, `pruneEngines(options:)` (`EngineInstallOptions`) |
| — (`depz_engine_add_search_path`) | `addEngineSearchPath(_:)` |
| `Pipeline.recalibration.status()`, `.configure(c)`, `.trigger(wait=)`, `.reset_correction()`, `.set_reference_distance(t, m)`, `.history()`, `.samples()` | `Pipeline.recalibration.status()`, `.configure(_:)`, `.trigger(wait:)`, `.resetCorrection(wait:)`, `.setReferenceDistance(trueM:measuredM:wait:)`, `.history(since:)`, `.samples(since:)`, `.unverifiedReason(_:)` |
| `Pipeline.apply_correction(Correction(pitch, roll, yaw, ty))` | `Pipeline.applyCorrection(Correction(pitch:roll:yaw:ty:))` |
| `Correction.as_array()`, `Correction.from_array(a)`, `.vertical`, `.offset` | `Correction.asArray`, `Correction(fromArray:)`, `.vertical`, `.offset` |
| `RecalibrationConfig(mode, profile, persist, web_copy, held_terms)` | `RecalibrationConfig(mode:persist:webCopy:heldTerms:profile:)` (`RecalibrationProfile.normal / .light`) |
| `system_info().board`, `.recalibration_profile` | `boardInfo()` (`BoardInfo.board`, `.recalibrationProfile`) |
| `CameraInfo.calibration_crc`, `.calibration_source` | `CameraInfo.calibrationCrc`, `.calibrationSource` (`CalibrationSource.name / .flash / .frames / .cache / .web`) |
| `InferenceSettings(tensorrt_opt_level=, model_index=)`, `.from_env()` | `InferenceSettings(tensorrtOptLevel:modelIndex:)`, `.fromEnv()` |
| `configure_inference(s)`, `current_inference_settings()` | `configureInference(_:)`, `currentInferenceSettings()` |
| `Intrinsics(fx, fy, cx, cy)`, `FramePacket.intrinsics`, `PipelineInfo.canvas_intrinsics` | `Intrinsics(fx:fy:cx:cy:)`, `FramePacket.intrinsics`, `PipelineInfo.canvasIntrinsics` (nil: no calibration) |
| `DepthInferenceBase` (`SLUG`, `INPUT_SIZE`, `MONO`, `OUTPUTS_DEPTH`, `MAX_DISPARITY_PX`, `LABEL`, `warmup`, `set_intrinsics`, `submit` + `postprocess`), `register_inference` | the protocol `DepthInferenceBase` (`slug`, `inputSize`, `mono`, `outputsDepth`, `maxDisparityPx`, `label`, `parallelRuns`, `warmup()`, `setIntrinsics(_:)`, `infer(left:right:width:height:)`), `.build()` -> `Inference` |
| `InferenceBase.warmup()`, `.set_intrinsics(...)`, one run | `Inference.warmup()`, `.setIntrinsics(_:)`, `.infer(left:right:width:height:)` |
| `InferenceEngine` (an engine of the registry: `input_shapes`, `submit`, `shutdown`) | the protocols `InferenceEngine` (`slug`, `kind`, `precisions`, `isAvailable()`, `open(modelPath:options:)`) and `InferenceEngineSession` (`inputs()`, `outputs()`, `run(_:)`, `close()`); `registerEngine(_:)`, `unregisterEngine(_:)` |
| `make_engine(engine, model_path, options)` | `EngineSession(engine:modelPath:options:)`: `inputs()`, `outputs()`, `parallelRuns()`, `runningInfo()`, `run(_:)`, `run(_:into:)`, `bind(slot:inputs:outputs:)` (`BoundSlot`); `Tensor`, `TensorType` |
| a `Stage` subclass (`name`, `streams`, `prepare(geometry)`, `process(frame)`, `info()`, `requested_canvas()`, `warmup()`, `_reset()`, `controls`, `control_set(name, value)`) | the protocol `OwnStage` (`name`, `streams`, `prepare(_:)`, `process(_:)`, `info()`, `requestedCanvas()`, `warmup()`, `reset()`, `controls`, `setControl(_:_:)`) in a `CustomStage(_:)`; `Stage.info()` |
| `StageGeometry`, `CanvasLayout`, `CanvasRequest(width, height, eyes, region, right_shift_px)` | `StageGeometry`, `CanvasLayout` (`validW`, `padX`, ..., `roi`), `CanvasRequest(width:height:eyes:region:rightShiftPx:)` |
| a stage writing its frame | `FramePacket.putImage(_:bytes:width:height:format:)`, `.putImage(_:floats:width:height:format:)` |
| `Pipeline.metrics()` (`PipelineMetrics`) | `Pipeline.metrics()` (`PipelineMetrics`) |
| `Pipeline.request_photo()`, `.wait_photo(timeout)` | `Pipeline.requestPhoto()`, `.waitPhoto(timeout:)` |
| `Pipeline.set_stream_enabled(stream, enabled, cascade=)` | `Pipeline.setStreamEnabled(_:_:cascade:)` -> `(applied, reason)`, `.setStreams(_:cascade:)` |
| `DepthStage.set_region(roi)` | `Pipeline.setRoi(_:)`, `.clearRoi()` |
| `PipelineInfo.model_label`, `.roi` | `PipelineInfo.modelLabel`, `.roi` |
| `PipelineInfo.max_disparity_px`, `.disparity_offset_verified`, `.canvas_fit_mode`, `.filters` (`FilterInfo`), `.canvas_layout` | `PipelineInfo.maxDisparityPx` (nil: none), `.disparityOffsetVerified`, `.canvasFitMode`, `.filters` (`FilterInfo`: `slug`, `label`, `operatesOn: FilterDomain`), `.canvasLayout` (nil: before the first frame) |
| `InferenceRoi.pixel_rect(frame_h)` | `InferenceRoi.pixelRect(frameH:)` |
| `plan_region(roi, inference=, variant=, eye_size=, engine=, full_size=)` (`RegionPlan`, `RegionStatus`) | `planRegion(_:model:variant:eyeSize:engine:fullSize:)` (`RegionPlan`, `RegionStatus`, `FrameRect`) |
| the canvas of a pipeline (`Calibration._prepare_canvas`), `CanvasLayout`, `Calibration.disparity_to_depth(d)`, `.depth_to_point_cloud(z)` | `Calibration.withCanvas(width:height:eyeSize:roi:rightShiftPx:eye:view:)`, `.canvasLayout()`, `.canvasProjection(_:)`, `.canvasMap(_:)`, `.rectify(_:width:height:eye:)`, `.disparityToDepth(_:width:height:)`, `.depthToPointCloud(_:width:height:)` |
| `Pipeline.disparity_to_depth(d)` | `Pipeline.disparityToDepth(_:)` |
| `ViewGeometry` (`window`, `mask`, `outline_left_px`, `eye_size`, `pixel_to_ray`, `ray_to_pixel`, `disparity_to_range`), `FramePacket.view`, `ViewRequest` | `ViewGeometry` (`window`: `ViewWindow`, `mask`, `outlineLeftPx`, `eyeSize`, `pixelToRay(_:_:)`, `rayToPixel(_:)` (nil: not reached), `disparityToRange(_:_:_:)`), `FramePacket.view` (nil: a pinhole canvas), `Calibration.view()`, `ViewRequest(coverage:azimuthDeg:elevationDeg:projection:)` |
| `RecalibrationReason`, `RecalibrationUnavailable` | `RecalibrationReason`, `RecalibrationUnavailable` (generated from status.json); `RecalibrationStatus.reasonCode`, `.unavailableCode` |
| `FrameSource.stats()`, `.get_pump_stats()`, `.t0_monotonic_ns`, `.t0_utc_ns` | `FrameSource.stats()` (`SourceStats`), `.pumpStats()`, `.t0MonotonicNs()`, `.t0UtcNs()` (nil: not known yet) |
| `FrameSource.add_fanout(fn)`, `.remove_fanout(fn)` | `FrameSource.addFanout(_:)` -> `Fanout` (`.fansOut`), `.removeFanout(_:)` |
| `FrameSource.decode_to_bgr(data)`, `.decode_to_gray(data, reduce)` | `FrameSource.decodeToBgr(_:)` (`ImageView?`), `.decodeToGray(_:reduce:)` (`GrayImage?`; nil: the bytes do not decode) |
| `FrameSource.active_calibration`, `.is_mono`, `.is_seekable`, `.is_pausable` | `FrameSource.activeCalibration()`, `.isMono()`, `.isSeekable`, `.isPausable` |
| `CameraSource.camera_controls` (get / set) | `FrameSource.cameraControls` (`SourceControls`: `all()`, `get(_:)`, `set(_:_:)`) |
| `CameraSource(..., initial_controls=, exposure_poll_s=)`, `.frame_records_active` | `CameraSource(_:modeSlug:eyeSize:initialControls:exposurePollS:)`, `SourceInfo.frameRecordsActive` |
| a `FrameSource` subclass (`open`, `grab`, `close`, `active_calibration`) | the protocol `OwnSource` (`open()`, `grab(timeoutMs:)` -> `SourceImage?`, `close()`, `calibration()`) in a `CustomFrameSource(_:)` |
| `Pipeline.reset_camera_source()` | `Pipeline.resetCameraSource(timeout:)` |
| `scan_cameras(web=)`, `find_camera(serial, web=)` | `scanCameras(web:)`, `findCamera(_:web:)` |
| `CameraSpec.get_mode(slug)` | `cameraFamilyMode(_:_:)` |
| `FrameTiming.time_source` | `FrameTiming.timeSource` (`TimeSource.deviceClock / .arrival`) |
| — | `JSONValue` (Swift only: the JSON of details and of the C ABI's texts) |
