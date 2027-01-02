<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- GENERATED from Sources/DepzCameraSdk/*.swift. Do not edit. -->
# API reference

Generated from the public Swift surface of `DepzCameraSdk` (SwiftPM) under
`Sources/DepzCameraSdk/`; the names follow the Python SDK's in Swift's style (the README's
name map lists every one that changed). Edit the `///` comments in the sources, not this file.

## Contents

- **Pipeline (run, record, replay)**: [`Streams`](#streams), [`DropPolicy`](#droppolicy), [`RecalibrationConfig`](#recalibrationconfig), [`PipelineConfig`](#pipelineconfig), [`ErrorInfo`](#errorinfo), [`FilterDomain`](#filterdomain), [`FilterInfo`](#filterinfo), [`PipelineInfo`](#pipelineinfo), [`PipelineMetrics`](#pipelinemetrics), [`DepthScaleKind`](#depthscalekind), [`EyesView`](#eyesview), [`Pipeline`](#pipeline), [`RecordingResult`](#recordingresult), [`RecordingStatus`](#recordingstatus), [`RecordingOptions`](#recordingoptions), [`Recording`](#recording), [`Replay`](#replay)
- **Sources**: [`SourceInfo`](#sourceinfo), [`FrameSource`](#framesource), [`ReplayMode`](#replaymode), [`MkvSource`](#mkvsource), [`CameraSource`](#camerasource), [`ReplayInfo`](#replayinfo)
- **Inference (models and the depth stage)**: [`Inference`](#inference), [`downloadModel`](#downloadmodel), [`InferenceInfo`](#inferenceinfo-1), [`buildInference`](#buildinference), [`Stage`](#stage), [`DepthStage`](#depthstage), [`ScalePoint`](#scalepoint), [`DepthScale`](#depthscale), [`DepthOutput`](#depthoutput), [`DefaultFor`](#defaultfor), [`ModelVariantInfo`](#modelvariantinfo), [`ModelInfo`](#modelinfo), [`listModels`](#listmodels), [`InputSizeKind`](#inputsizekind), [`ModelSize`](#modelsize), [`RegionLimits`](#regionlimits), [`ModelSupport`](#modelsupport), [`modelSupport`](#modelsupport-1), [`inputSizeSupport`](#inputsizesupport), [`parseEngineSlug`](#parseengineslug), [`modelFiles`](#modelfiles), [`defaultModel`](#defaultmodel)
- **Frames**: [`PixelFormat`](#pixelformat), [`ImageKind`](#imagekind), [`ImageView`](#imageview), [`InferenceRoi`](#inferenceroi), [`TimeSource`](#timesource), [`FrameTiming`](#frametiming), [`Eye`](#eye), [`UvcFrameTime`](#uvcframetime), [`CameraFrameRecord`](#cameraframerecord), [`FramePacket`](#framepacket), [`RawFrame`](#rawframe)
- **Cameras**: [`CameraState`](#camerastate), [`CalibrationSource`](#calibrationsource), [`CameraStatus`](#camerastatus), [`CaptureMode`](#capturemode), [`CameraInfo`](#camerainfo), [`scanCameras`](#scancameras), [`AttachedCamera`](#attachedcamera), [`listCameras`](#listcameras), [`findCamera`](#findcamera), [`cameraCalibration`](#cameracalibration), [`storedCorrection`](#storedcorrection), [`clearCorrection`](#clearcorrection), [`CameraModel`](#cameramodel), [`cameraModel`](#cameramodel-1), [`cameraFamilyMode`](#camerafamilymode), [`cameraFamilyModes`](#camerafamilymodes)
- **Calibrations**: [`Calibration`](#calibration)
- **Controls (settings by name)**: [`ControlType`](#controltype), [`ControlValue`](#controlvalue), [`EnumMember`](#enummember), [`Control`](#control), [`ControlScope`](#controlscope), [`exposureLowNoise`](#exposurelownoise), [`exposureLowBlur`](#exposurelowblur), [`exposureLowLight`](#exposurelowlight), [`ControlSet`](#controlset), [`cameraFamilyControls`](#camerafamilycontrols)
- **Settings and entry points**: [`RecalibrationMode`](#recalibrationmode), [`LinuxBackend`](#linuxbackend), [`Settings`](#settings), [`InferenceSettings`](#inferencesettings), [`configure`](#configure), [`currentSettings`](#currentsettings), [`configureInference`](#configureinference), [`currentInferenceSettings`](#currentinferencesettings), [`version`](#version), [`apiVersion`](#apiversion), [`hostClockNs`](#hostclockns), [`hostClockDomain`](#hostclockdomain), [`cacheDir`](#cachedir)
- **Errors**: [`DepzError`](#depzerror), [`ErrorCode`](#errorcode)
- **JSON values**: [`JSONValue`](#jsonvalue)
- **Attached**: [`CameraLink`](#cameralink), [`requestCameraAccess`](#requestcameraaccess), [`cameraChanges`](#camerachanges)
- **Canvas**: [`CanvasMap`](#canvasmap), [`EyeRectification`](#eyerectification)
- **Check**: [`CheckStatus`](#checkstatus), [`CheckItem`](#checkitem), [`CheckReport`](#checkreport), [`check`](#check-1)
- **Engines**: [`EngineClass`](#engineclass), [`EngineInfo`](#engineinfo), [`describeEngines`](#describeengines), [`probeEngine`](#probeengine), [`addEngineSearchPath`](#addenginesearchpath), [`RunningEngineInfo`](#runningengineinfo), [`EngineCpus`](#enginecpus), [`EngineOptions`](#engineoptions), [`buildInference`](#buildinference-1), [`prepareModel`](#preparemodel), [`isModelCached`](#ismodelcached), [`EngineCacheStatus`](#enginecachestatus), [`engineCacheStatus`](#enginecachestatus-1), [`clearEngineCaches`](#clearenginecaches), [`EngineInstallOptions`](#engineinstalloptions), [`listEnginePacks`](#listenginepacks), [`installEngines`](#installengines), [`packEngines`](#packengines), [`verifyEngines`](#verifyengines), [`pruneEngines`](#pruneengines)
- **Filter**: [`filterSlugs`](#filterslugs), [`FilterContext`](#filtercontext), [`Filter`](#filter-1)
- **LensModel**: [`LensModel`](#lensmodel-1)
- **OwnEngine**: [`TensorType`](#tensortype), [`Tensor`](#tensor), [`EngineSession`](#enginesession), [`BoundSlot`](#boundslot), [`InferenceEngine`](#inferenceengine), [`InferenceEngineSession`](#inferenceenginesession), [`registerEngine`](#registerengine), [`unregisterEngine`](#unregisterengine)
- **OwnModel**: [`Intrinsics`](#intrinsics), [`DepthInferenceBase`](#depthinferencebase)
- **OwnSource**: [`SourceImage`](#sourceimage), [`OwnSource`](#ownsource-1), [`CustomFrameSource`](#customframesource), [`decodeBgr`](#decodebgr)
- **PointTime**: [`Picture`](#picture), [`PointTime`](#pointtime-1), [`PointTimes`](#pointtimes)
- **Progress**: [`ProgressStep`](#progressstep), [`ProgressState`](#progressstate), [`ProgressDetail`](#progressdetail), [`ProgressMode`](#progressmode), [`ProgressEvent`](#progressevent), [`ProgressFunction`](#progressfunction), [`setProgress`](#setprogress)
- **Recalibration**: [`RecalibrationProfile`](#recalibrationprofile), [`CorrectionTerms`](#correctionterms), [`Correction`](#correction), [`RecalibrationState`](#recalibrationstate), [`RecalibrationGrade`](#recalibrationgrade), [`RecalibrationDistance`](#recalibrationdistance), [`RecalibrationStatus`](#recalibrationstatus), [`RecalibrationEventKind`](#recalibrationeventkind), [`RecalibrationEvent`](#recalibrationevent), [`RecalibrationSample`](#recalibrationsample), [`Recalibration`](#recalibration-1), [`BoardInfo`](#boardinfo), [`boardInfo`](#boardinfo-1)
- **RecalibrationCodes**: [`RecalibrationReason`](#recalibrationreason), [`RecalibrationUnavailable`](#recalibrationunavailable)
- **Region**: [`RegionStatus`](#regionstatus), [`RegionPlan`](#regionplan), [`FrameRect`](#framerect), [`planRegion`](#planregion)
- **SourcePump**: [`SourceStats`](#sourcestats), [`GrayImage`](#grayimage), [`Fanout`](#fanout), [`SourceControls`](#sourcecontrols)
- **Stages**: [`CanvasLayout`](#canvaslayout), [`StageGeometry`](#stagegeometry), [`CanvasRequest`](#canvasrequest), [`OwnStage`](#ownstage), [`CustomStage`](#customstage)
- **View**: [`ViewRequest`](#viewrequest), [`ViewWindow`](#viewwindow), [`ViewGeometry`](#viewgeometry)

## Pipeline (run, record, replay)

### Streams

```swift
public struct Streams: OptionSet, Sendable, Hashable
```

Streams of a pipeline (Python: Stream). Enabling one enables what it needs.

#### Streams.rawValue *(property)*

```swift
public let rawValue: UInt32
```

The DEPZ_STREAM_* bits.

#### Streams.init *(initializer)*

```swift
public init(rawValue: UInt32)
```

Streams from their bits (DEPZ_STREAM_*).

#### Streams.raw *(static property)*

```swift
public static let raw
```

The decoded frame and the raw eyes.

#### Streams.rectified *(static property)*

```swift
public static let rectified
```

The rectified eyes on the canvas.

#### Streams.disparity *(static property)*

```swift
public static let disparity
```

Disparity, canvas pixels (a stereo model).

#### Streams.depth *(static property)*

```swift
public static let depth
```

Metric depth.

#### Streams.cloud *(static property)*

```swift
public static let cloud
```

The point cloud.

### DropPolicy

```swift
public struct DropPolicy: RawRepresentable, Sendable, Equatable, Hashable, CustomStringConvertible
```

What a full output queue does (`PipelineConfig/outputDropPolicy`; nil there: the source's). Its raw value is the C ABI's depz_drop_policy, so any value can be given, as in every other language: one the SDK does not know is refused when the pipeline is made (`invalid_argument`).

#### DropPolicy.rawValue *(property)*

```swift
public let rawValue: Int32
```

depz_drop_policy.

#### DropPolicy.init *(initializer)*

```swift
public init(rawValue: Int32)
```

A policy by its C value.

#### DropPolicy.oldest *(static property)*

```swift
public static let oldest
```

Drops its oldest frame.

#### DropPolicy.block *(static property)*

```swift
public static let block
```

The pipeline waits for the consumer.

#### DropPolicy.description *(property)*

```swift
public var description: String { get }
```

"oldest", "block", or "policy N" for another value.

### RecalibrationConfig

```swift
public struct RecalibrationConfig: Sendable, Equatable
```

Recalibration settings of a pipeline (Python: RecalibrationConfig).

#### RecalibrationConfig.mode *(property)*

```swift
public var mode: RecalibrationMode?
```

nil: continuous for a live camera, off for a recording.

#### RecalibrationConfig.persist *(property)*

```swift
public var persist: Bool
```

The correction is written to the camera.

#### RecalibrationConfig.webCopy *(property)*

```swift
public var webCopy: Bool
```

With persist: a copy of the correction on the web.

#### RecalibrationConfig.heldTerms *(property)*

```swift
public var heldTerms: UInt32
```

DEPZ_TERM_* bits auto-recalibration may not change.

#### RecalibrationConfig.profile *(property)*

```swift
public var profile: RecalibrationProfile?
```

nil: this computer's (`boardInfo()`: light on a Raspberry Pi 4, else normal).

#### RecalibrationConfig.init *(initializer)*

```swift
public init(mode: RecalibrationMode? = nil, persist: Bool = true, webCopy: Bool = true, heldTerms: UInt32 = 0, profile: RecalibrationProfile? = nil)
```

The defaults: the settings' mode, the correction kept in the camera with a web copy.

### PipelineConfig

```swift
public struct PipelineConfig: Sendable, Equatable
```

How a pipeline runs (Python: PipelineConfig). The defaults are the C ABI's. A value the reference refuses is refused by the native SDK when the pipeline is made (`invalid_argument`, the reference's message).

#### PipelineConfig.streams *(property)*

```swift
public var streams: Streams?
```

nil: depth with stages, rectified without.

#### PipelineConfig.maxOutputQueue *(property)*

```swift
public var maxOutputQueue: Int32
```

Frames the output queue holds before the drop policy applies.

#### PipelineConfig.pipelineDepth *(property)*

```swift
public var pipelineDepth: Int32?
```

Frames in flight; nil: the SDK's rule.

#### PipelineConfig.outputDropPolicy *(property)*

```swift
public var outputDropPolicy: DropPolicy?
```

nil: the source's (block for an every-frame replay, oldest otherwise).

#### PipelineConfig.photoMode *(property)*

```swift
public var photoMode: Bool
```

Frames only on request (Python: photo_mode).

#### PipelineConfig.recalibration *(property)*

```swift
public var recalibration: RecalibrationConfig?
```

nil: the settings' defaults.

#### PipelineConfig.roi *(property)*

```swift
public var roi: InferenceRoi?
```

nil: the whole frame.

#### PipelineConfig.disparityOffsetPx *(property)*

```swift
public var disparityOffsetPx: Int32
```

Pixels the right eye is shifted before matching (a near scene).

#### PipelineConfig.noFramesAfterS *(property)*

```swift
public var noFramesAfterS: Double?
```

Report no_frames after this many seconds; nil: never.

#### PipelineConfig.engineStallAfterS *(property)*

```swift
public var engineStallAfterS: Double?
```

An engine run unfinished for this many seconds, or 20 times the measured run if longer, ends the pipeline with engineStalled (a GPU driver hang); nil: never (0 or NaN: invalidArgument).

#### PipelineConfig.canvasSize *(property)*

```swift
public var canvasSize: (width: Int32, height: Int32)?
```

The canvas when no stage asks for one (width, height); nil: the eye's capture size.

#### PipelineConfig.monoEye *(property)*

```swift
public var monoEye: Eye?
```

The eye a mono model sees; nil: left (a recording: the eye it recorded).

#### PipelineConfig.defaultEngineStallAfterS *(static property)*

```swift
public static var defaultEngineStallAfterS: Double { get }
```

The C config's default engineStallAfterS (30 s; the reference's ENGINE_STALL_AFTER_S).

#### PipelineConfig.init *(initializer)*

```swift
public init(streams: Streams? = nil, maxOutputQueue: Int32 = 4, pipelineDepth: Int32? = nil, outputDropPolicy: DropPolicy? = nil, photoMode: Bool = false, recalibration: RecalibrationConfig? = nil, roi: InferenceRoi? = nil, disparityOffsetPx: Int32 = 0, noFramesAfterS: Double? = 10.0, engineStallAfterS: Double? = PipelineConfig.defaultEngineStallAfterS, canvasSize: (width: Int32, height: Int32)? = nil, monoEye: Eye? = nil)
```

A configuration; every field has the C ABI's default.

### ErrorInfo

```swift
public struct ErrorInfo: Sendable, Equatable
```

A problem of a running pipeline (Python: ErrorInfo).

#### ErrorInfo.code *(property)*

```swift
public let code: ErrorCode
```

What went wrong.

#### ErrorInfo.message *(property)*

```swift
public let message: String
```

A short English line for logs.

#### ErrorInfo.detail *(property)*

```swift
public let detail: String?
```

More about it (Python: ErrorInfo.detail); nil: none. The C ABI's depz_error_t carries no detail, so a running pipeline's errors have none.

#### ErrorInfo.init *(initializer)*

```swift
public init(code: ErrorCode, message: String, detail: String? = nil)
```

### FilterDomain

```swift
public struct FilterDomain: RawRepresentable, Sendable, Equatable, Hashable, CustomStringConvertible
```

What a filter of the depth stage's chain works on (Python: FilterInfo.operates_on). Its raw value is the C ABI's word, so a word this binding does not name is kept as it is.

#### FilterDomain.rawValue *(property)*

```swift
public let rawValue: String
```

"disparity", "depth" or "point_cloud".

#### FilterDomain.init *(initializer)*

```swift
public init(rawValue: String)
```

A domain by its word.

#### FilterDomain.disparity *(static property)*

```swift
public static let disparity
```

Disparity, before depth.

#### FilterDomain.depth *(static property)*

```swift
public static let depth
```

Depth, after it.

#### FilterDomain.pointCloud *(static property)*

```swift
public static let pointCloud
```

The point cloud.

#### FilterDomain.description *(property)*

```swift
public var description: String { get }
```

The word.

### FilterInfo

```swift
public struct FilterInfo: Sendable, Equatable, Hashable
```

One filter of a pipeline's depth stage's chain (Python: FilterInfo); its controls are the pipeline's scope "filter:<slug>".

#### FilterInfo.slug *(property)*

```swift
public let slug: String
```

Its id: "reliability", "speckle", ...

#### FilterInfo.label *(property)*

```swift
public let label: String
```

A short English name (the slug when it has none).

#### FilterInfo.operatesOn *(property)*

```swift
public let operatesOn: FilterDomain
```

What it works on.

### PipelineInfo

```swift
public struct PipelineInfo: Sendable, Equatable
```

What a pipeline runs (Python: PipelineInfo).

#### PipelineInfo.isRunning *(property)*

```swift
public let isRunning: Bool
```

Started and not stopped.

#### PipelineInfo.model *(property)*

```swift
public let model: String
```

The model slug of the depth stage; "" without one.

#### PipelineInfo.variant *(property)*

```swift
public let variant: String
```

Its variant.

#### PipelineInfo.engine *(property)*

```swift
public let engine: String
```

The engine it runs on.

#### PipelineInfo.inputWidth *(property)*

```swift
public let inputWidth: Int32
```

The model input, px.

#### PipelineInfo.inputHeight *(property)*

```swift
public let inputHeight: Int32
```

The model input, px.

#### PipelineInfo.streams *(property)*

```swift
public let streams: Streams
```

The streams in force.

#### PipelineInfo.monoEyeApplies *(property)*

```swift
public let monoEyeApplies: Bool
```

The depth stage runs a monocular model on a source with two eyes, so `PipelineConfig/monoEye` chooses the eye it sees; false otherwise (a stereo model, or a source of one eye, where monoEye is ignored) (Python: PipelineInfo.mono_eye_applies).

#### PipelineInfo.depthScaleKind *(property)*

```swift
public let depthScaleKind: DepthScaleKind
```

What the depth it delivers is now (Python: PipelineInfo.depth_scale_kind).

#### PipelineInfo.modelLabel *(property)*

```swift
public let modelLabel: String
```

The model's display name ("SGBM (360x640)", "lite-any-stereo on onnx-cpu"); "" without a model (Python: PipelineInfo.model_label).

#### PipelineInfo.roi *(property)*

```swift
public let roi: InferenceRoi?
```

The region of the depth stage in force; nil: the whole frame (Python: PipelineInfo.roi).

#### PipelineInfo.canvasIntrinsics *(property)*

```swift
public let canvasIntrinsics: Intrinsics?
```

The intrinsics of the images it delivers now; nil until the first frame, or for a source without a calibration (Python: PipelineInfo.canvas_intrinsics).

#### PipelineInfo.maxDisparityPx *(property)*

```swift
public let maxDisparityPx: Double?
```

The depth model's disparity ceiling, in its input's pixels; nil: none (a model without a fixed ceiling: a monocular one, a classical matcher; or no depth stage) (Python: PipelineInfo.max_disparity_px).

#### PipelineInfo.disparityOffsetVerified *(property)*

```swift
public let disparityOffsetVerified: Bool
```

The depth model was verified with a disparity offset; false without a depth stage (Python: PipelineInfo.disparity_offset_verified).

#### PipelineInfo.canvasFitMode *(property)*

```swift
public let canvasFitMode: String
```

How the rectified frame is fitted into the canvas: the calibration in force's control canvas_fit_mode ("fit-with-padding-middle", ...); "" while the source has no calibration (Python: PipelineInfo.canvas_fit_mode).

#### PipelineInfo.filters *(property)*

```swift
public let filters: [FilterInfo]
```

The filters of the depth stage's chain, in its order; none without a depth stage (Python: PipelineInfo.filters).

#### PipelineInfo.canvasLayout *(property)*

```swift
public let canvasLayout: CanvasLayout?
```

Where the rectified eye sits in the canvas; nil until the pipeline has placed its first frame (Python: PipelineInfo.canvas_layout).

#### PipelineInfo.eyesView *(property)*

```swift
public let eyesView: EyesView
```

Whether the two eyes see anything in common, from a look once a second at the pictures a stereo model gets; the depth itself does not change with it (Python: PipelineInfo.eyes_view).

#### PipelineInfo.nearestM *(property)*

```swift
public let nearestM: Double?
```

Nothing nearer than this has a depth, metres: the model's disparity ceiling at this camera's focal length and baseline; nil: not known (no ceiling, a wide-angle window, not started) (Python: PipelineInfo.nearest_m).

### PipelineMetrics

```swift
public struct PipelineMetrics: Sendable, Equatable
```

The live performance counters of a pipeline, a snapshot (Python: PipelineMetrics): rates smoothed over a window, totals since start, and p50 / p95 timings, microseconds.

#### PipelineMetrics.cameraFps *(property)*

```swift
public let cameraFps: Double
```

Frames grabbed per second.

#### PipelineMetrics.inferenceFps *(property)*

```swift
public let inferenceFps: Double
```

Frames through the stages per second.

#### PipelineMetrics.cameraDrops *(property)*

```swift
public let cameraDrops: Int64
```

Frames the source lost since start.

#### PipelineMetrics.outputDrops *(property)*

```swift
public let outputDrops: Int64
```

Frames the output queue dropped since start.

#### PipelineMetrics.cameraDropsPerS *(property)*

```swift
public let cameraDropsPerS: Double
```

Source losses per second now.

#### PipelineMetrics.outputDropsPerS *(property)*

```swift
public let outputDropsPerS: Double
```

Output drops per second now.

#### PipelineMetrics.decodeP50Us *(property)*

```swift
public let decodeP50Us: Int64
```

Decoding a frame, p50.

#### PipelineMetrics.rectifyP50Us *(property)*

```swift
public let rectifyP50Us: Int64
```

Rectifying a frame, p50.

#### PipelineMetrics.inferenceP50Us *(property)*

```swift
public let inferenceP50Us: Int64
```

The model's run, p50.

#### PipelineMetrics.inferenceP95Us *(property)*

```swift
public let inferenceP95Us: Int64
```

The model's run, p95.

#### PipelineMetrics.postprocessP50Us *(property)*

```swift
public let postprocessP50Us: Int64
```

What follows the model (filters, depth, point cloud), p50.

#### PipelineMetrics.workerLoopP50Us *(property)*

```swift
public let workerLoopP50Us: Int64
```

One turn of the pipeline's worker, p50.

#### PipelineMetrics.workerLoopP95Us *(property)*

```swift
public let workerLoopP95Us: Int64
```

One turn of the pipeline's worker, p95.

#### PipelineMetrics.inferenceInFlight *(property)*

```swift
public let inferenceInFlight: Int64
```

Engine runs under way.

### DepthScaleKind

```swift
public enum DepthScaleKind: Sendable, Equatable, Hashable {
    case metric
    case relative
    case userScaled
}
```

What the depth a pipeline delivers is now (Python: PipelineInfo.depth_scale_kind).

- `metric`: Metres: a stereo model, a metric monocular model with the canvas's focal length, or no depth stage.
- `relative`: The right order, no metres: Depth Anything at its defaults, Metric3D on a canvas without a focal length.
- `userScaled`: A monocular model whose depth_scale / depth_offset are not their defaults (`DepthStage/fitDepthScale(_:)`, or set).

### EyesView

```swift
public enum EyesView: Sendable, Equatable, Hashable {
    case unknown
    case common
    case noCommonPoints
}
```

Whether the two eyes of a stereo pipeline see anything in common (Python: PipelineInfo.eyes_view).

- `unknown`: No stereo depth stage, too few looks yet, no fresh frame, or a scene that does not let it be judged (a bare wall, a pattern that repeats): depth may well be right there.
- `common`: They do.
- `noCommonPoints`: A lens is covered, it is dark, or everything is nearer than `PipelineInfo/nearestM`: the depth shown now is a guess.

### Pipeline

```swift
public final class Pipeline
```

A source and its stages (Python: Pipeline). Frames are pulled with `get(timeout:)`. One consumer: not shared between threads.

#### Pipeline.atEOF *(property)*

```swift
public internal(set) var atEOF
```

A replay played to its end and every frame of it taken; false again after a seek or a step.

#### Pipeline.init *(initializer)*

```swift
public init(source: FrameSource, stages: [Stage] = [], config: PipelineConfig = PipelineConfig()) throws(DepzError)
```

A pipeline on a source with its stages, run in this order on every frame. The pipeline holds its own references: the source and the stages may go. No I/O.

#### Pipeline.start

```swift
public func start(progress: ProgressFunction? = nil) throws(DepzError)
```

Opens the source and prepares the stages (the depth stage warms its engine up). Blocks. Once per pipeline. progress: the step `ProgressStep/camera` while a camera opens (none for a recording), then `ProgressStep/prepare` while the model runs once; return false to cancel (`aborted`). nil: the function of `setProgress(_:)`, which alone is told of the wait for the first picture, in `get(timeout:)`.

#### Pipeline.get

```swift
public func get(timeout: Duration? = nil) throws(DepzError) -> FramePacket?
```

The next frame, waiting up to timeout (nil: no limit). nil: nothing in time, not running, or a finite source at its end with every frame taken (`atEOF`). A live camera that delivers no frames is reopened once; still none after that (`noFramesAfterS`), a get with no limit throws `noFrames` instead of waiting for ever.

#### Pipeline.resetCameraSource

```swift
public func resetCameraSource(timeout: Duration? = nil) throws(DepzError) -> Bool
```

Closes and reopens a live camera source while the pipeline runs (a wedged camera; Python: reset_camera_source), waiting up to timeout (nil: no limit; then `timeout`, the reopen going on). True: the source was opened again; false: nothing to do (before start, after stop, a replay). A reopen that fails twice: its failure (`camera_not_found`, ...).

#### Pipeline.stop

```swift
public func stop() throws(DepzError)
```

Closes the source and stops the SDK's threads of this pipeline. Frames still held stay valid. In a stage's or a source's own call it returns at once; a later stop waits for the end.

#### Pipeline.lastError

```swift
public func lastError() throws(DepzError) -> ErrorInfo?
```

The last problem of a running pipeline (no_frames, capture_stopped, ...); nil: none.

#### Pipeline.info

```swift
public func info() throws(DepzError) -> PipelineInfo
```

What the pipeline runs (Python: Pipeline.info).

#### Pipeline.metrics

```swift
public func metrics() throws(DepzError) -> PipelineMetrics
```

The live performance counters, a snapshot (Python: Pipeline.metrics).

#### Pipeline.requestPhoto

```swift
public func requestPhoto() throws(DepzError)
```

Photo mode (`PipelineConfig/photoMode`, the pipeline control photo_mode): the stages run on the next frame, the photo (its `FramePacket/isSnapshot` set). Requests before the photo is taken ask for one photo; before start the first frame is the photo; outside photo mode nothing (Python: Pipeline.request_photo). Returns at once.

#### Pipeline.waitPhoto

```swift
public func waitPhoto(timeout: Duration? = nil) throws(DepzError) -> FramePacket?
```

The photo `requestPhoto()` asked for: the next frame with isSnapshot, the frames before it dropped. nil when timeout passes (nil: no limit), at the end, or when the pipeline does not run (Python: Pipeline.wait_photo). Outside photo mode no frame is a photo: use `get(timeout:)`.

#### Pipeline.setStreams

```swift
public func setStreams(_ streams: Streams, cascade: Bool = false) throws(DepzError)
```

The streams in force from now on, while it runs or before (C: depz_pipeline_set_streams). Turning a stream off is refused (`invalid_argument`) while a stream on depends on it, unless cascade (those go off with it).

#### Pipeline.setStreamEnabled

```swift
public func setStreamEnabled(_ stream: Streams, _ enabled: Bool, cascade: Bool = false) throws(DepzError) -> (applied: Bool, reason: String)
```

One stream on or off (Python: Pipeline.set_stream_enabled): on also turns on what it needs (depth needs disparity); off is refused while a stream that needs it is on, unless cascade. Returns (true, "") when the change was made, (false, the reason) when it was refused; `info()` has the streams in force. stream not exactly one stream (none, or several): `invalid_argument` "unknown stream".

#### Pipeline.setRoi

```swift
public func setRoi(_ roi: InferenceRoi) throws(DepzError)
```

The depth stage's region from now on (Python: DepthStage.set_region; C: depz_pipeline_set_roi): a running pipeline applies it between two frames, one not running keeps it for start. A region that is not one of the frame or whose pixels do not fit the model input: `invalid_argument`, and the region in force stays.

#### Pipeline.clearRoi

```swift
public func clearRoi() throws(DepzError)
```

The whole frame again (Python: DepthStage.set_region(None); C: depz_pipeline_clear_roi).

#### Pipeline.sourceInfo

```swift
public func sourceInfo() throws(DepzError) -> SourceInfo
```

What its source delivers (Python: Pipeline.source_info).

#### Pipeline.controls

```swift
public func controls(_ scope: ControlScope) -> ControlSet
```

The controls of one scope (Python: pipeline.controls(scope)).

#### Pipeline.recording *(property)*

```swift
public var recording: Recording { get }
```

Recording what the source delivers (Python: pipeline.recording).

#### Pipeline.replay *(property)*

```swift
public var replay: Replay? { get }
```

Moving through a recording (Python: pipeline.replay); nil for a live camera.

#### Pipeline.setCalibration

```swift
public func setCalibration(_ calibration: Calibration) throws(DepzError)
```

Puts a calibration of the program's in force instead of the source's (Python: Pipeline.set_calibration): a running pipeline between two frames, one not running at once. A mono calibration on a stereo source: `invalid_argument`; a stereo one of another size is scaled to the source.

#### Pipeline.activeCalibration

```swift
public func activeCalibration() throws(DepzError) -> Calibration?
```

The calibration in force now, with its correction (Python: active_calibration); nil when the source has none.

#### Pipeline.disparityToDepth

```swift
public func disparityToDepth(_ disparity: ImageView) throws(DepzError) -> [Float]
```

Depth (metres, 0 where none) from a disparity image of this pipeline's canvas, as the pipeline computes it (width x height of the disparity, row by row). A mono pipeline: `unavailable`.

#### Pipeline.recalibration *(property)*

```swift
public var recalibration: Recalibration { get }
```

Its recalibration (Python: Pipeline.recalibration).

#### Pipeline.applyCorrection

```swift
public func applyCorrection(_ c: Correction) throws(DepzError)
```

Puts a correction in force, absolute against the source's calibration (Python: Pipeline.apply_correction). A term that is not finite: `invalid_argument`; no stereo calibration: `unavailable`.

### RecordingResult

```swift
public struct RecordingResult: Sendable, Equatable
```

What a recording ended with (Python: RecordingResult).

#### RecordingResult.path *(property)*

```swift
public let path: String
```

The file.

#### RecordingResult.frames *(property)*

```swift
public let frames: Int64
```

Frames written.

#### RecordingResult.bytes *(property)*

```swift
public let bytes: Int64
```

The camera's frames' bytes (not the file's size).

#### RecordingResult.durationS *(property)*

```swift
public let durationS: Double
```

Recorded time, first to last frame, by their times.

#### RecordingResult.dropped *(property)*

```swift
public let dropped: Int64
```

Frames the writer could not keep up with.

#### RecordingResult.width *(property)*

```swift
public let width: Int32
```

The frame as recorded, px.

#### RecordingResult.height *(property)*

```swift
public let height: Int32
```

The frame as recorded, px.

#### RecordingResult.captureMode *(property)*

```swift
public let captureMode: String
```

The capture mode's slug.

#### RecordingResult.error *(property)*

```swift
public let error: String?
```

The writer's failure; nil none.

### RecordingStatus

```swift
public struct RecordingStatus: Sendable, Equatable
```

A recording from its start until stop (Python: RecordingStatus); also after its writer failed (`isRecording` false, `error` set).

#### RecordingStatus.isRecording *(property)*

```swift
public let isRecording: Bool
```

True between `Recording/start(_:options:)` and `Recording/stop()` while the writer runs.

#### RecordingStatus.path *(property)*

```swift
public let path: String
```

The file being written.

#### RecordingStatus.framesWritten *(property)*

```swift
public let framesWritten: Int64
```

Frames written so far.

#### RecordingStatus.bytesWritten *(property)*

```swift
public let bytesWritten: Int64
```

The camera's frames' bytes so far.

#### RecordingStatus.dropped *(property)*

```swift
public let dropped: Int64
```

Frames the writer could not keep up with.

#### RecordingStatus.durationS *(property)*

```swift
public let durationS: Double
```

First frame to the latest, by their times.

#### RecordingStatus.isPaused *(property)*

```swift
public let isPaused: Bool
```

Paused: frames are not written.

#### RecordingStatus.width *(property)*

```swift
public let width: Int32
```

The frame as recorded, px.

#### RecordingStatus.height *(property)*

```swift
public let height: Int32
```

The frame as recorded, px.

#### RecordingStatus.captureMode *(property)*

```swift
public let captureMode: String
```

The capture mode's slug.

#### RecordingStatus.error *(property)*

```swift
public let error: String?
```

The writer's failure; nil none.

### RecordingOptions

```swift
public struct RecordingOptions: Sendable, Equatable
```

Options of `Recording/start(_:options:)` (Python: RecordingOptions).

#### RecordingOptions.cameraControls *(property)*

```swift
public var cameraControls: [String: JSONValue]?
```

The camera controls the recording starts with (its first camera_controls packet, {name: value}); nil: the values the camera reports at that moment.

#### RecordingOptions.init *(initializer)*

```swift
public init(cameraControls: [String: JSONValue]? = nil)
```

### Recording

```swift
public struct Recording
```

Recording the pipeline's source, the camera's own bytes, to an MKV file (Python: pipeline.recording). One recording per pipeline at a time.

#### Recording.start

```swift
public func start(_ path: String, options: RecordingOptions? = nil) throws(DepzError)
```

Starts recording on the running pipeline (one recording at a time); options nil: the defaults.

#### Recording.stop

```swift
public func stop() throws(DepzError) -> RecordingResult
```

Ends it: the file is complete.

#### Recording.pause

```swift
public func pause() throws(DepzError)
```

Stops writing frames until resume; the file stays open.

#### Recording.resume

```swift
public func resume() throws(DepzError)
```

Writes frames again.

#### Recording.status

```swift
public func status() throws(DepzError) -> RecordingStatus?
```

The recording under way; nil when idle.

#### Recording.captureStill

```swift
public func captureStill(_ path: String, timeout: Duration = .seconds(2)) throws(DepzError) -> RecordingResult
```

One frame as a recording of its own (Python: capture_still).

### Replay

```swift
public struct Replay
```

Moving through a recording on a running pipeline (Python: pipeline.replay): pause, seek, step. Not running: `invalid_state`.

#### Replay.isPaused *(property)*

```swift
public var isPaused: Bool { get throws(DepzError) }
```

Paused, also when it paused itself at its end.

#### Replay.atEOF *(property)*

```swift
public var atEOF: Bool { get throws(DepzError) }
```

Played to its end (without loop) and every frame taken; false again after a seek or a step.

#### Replay.pause

```swift
public func pause() throws(DepzError)
```

No new frames until resume (a seek or a step still shows the frame it lands on).

#### Replay.resume

```swift
public func resume() throws(DepzError)
```

Plays on from where it is.

#### Replay.seek

```swift
public func seek(ptsUs: Int64) throws(DepzError)
public func seek(frame: Int64) throws(DepzError)
```

To a time: microseconds from the first frame (FramePacket.ptsUs).

To a frame by its index (0-based); outside the recording: `invalid_argument`.

#### Replay.step

```swift
public func step(_ direction: Int32) throws(DepzError)
```

Exactly one frame forward (+1) or back (-1); pause first.

## Sources

### SourceInfo

```swift
public struct SourceInfo: Sendable, Equatable
```

What an opened source delivers (Python: SourceInfo).

#### SourceInfo.serial *(property)*

```swift
public let serial: String
```

The camera's serial (a recording: its camera's).

#### SourceInfo.name *(property)*

```swift
public let name: String
```

The camera's name.

#### SourceInfo.cameraFamily *(property)*

```swift
public let cameraFamily: String
```

"" when unknown.

#### SourceInfo.width *(property)*

```swift
public let width: Int32
```

The frame as delivered.

#### SourceInfo.height *(property)*

```swift
public let height: Int32
```

The frame as delivered, px.

#### SourceInfo.fps *(property)*

```swift
public let fps: Double
```

The rate asked for.

#### SourceInfo.isLive *(property)*

```swift
public let isLive: Bool
```

A live camera (else a recording).

#### SourceInfo.isStereo *(property)*

```swift
public let isStereo: Bool
```

Two eyes side by side.

#### SourceInfo.clockDomain *(property)*

```swift
public let clockDomain: String
```

"linux_monotonic", "windows_qpc", "macos_mach", a recording's tag; "unknown".

#### SourceInfo.fourcc *(property)*

```swift
public let fourcc: String
```

"MJPG", "YUYV"; "" = no payload.

#### SourceInfo.frameRecordsActive *(property)*

```swift
public let frameRecordsActive: Bool
```

The exposures come from the camera's own record of each frame (a DEPZ Odin with the firmware feature, on Linux; a Varius that writes it into its pictures; Python: CameraSource.frame_records_active).

#### SourceInfo.init *(initializer)*

```swift
public init(serial: String = "", name: String = "", cameraFamily: String = "", width: Int32, height: Int32, fps: Double, isLive: Bool = false, isStereo: Bool, clockDomain: String = "unknown", fourcc: String = "")
```

What a program's own source delivers (`OwnSource/open()`).

### FrameSource

```swift
public class FrameSource
```

A source of frames a pipeline runs on (Python: FrameSource). The SDK's own: `MkvSource`, `CameraSource`. One consumer at a time: not shared between threads.

#### FrameSource.atEOF *(property)*

```swift
public internal(set) var atEOF
```

The last grab reached the end of a finite source (a recording that does not loop); false again after a seek, a step or `open()`.

#### FrameSource.isLive *(property)*

```swift
public var isLive: Bool { get }
```

A live camera (else a recording).

#### FrameSource.isSeekable *(property)*

```swift
public var isSeekable: Bool { get }
```

It can seek (Python: is_seekable): a recording.

#### FrameSource.isPausable *(property)*

```swift
public var isPausable: Bool { get }
```

It can pause (Python: is_pausable): a recording.

#### FrameSource.open

```swift
public func open() throws(DepzError) -> SourceInfo
```

Opens it.

#### FrameSource.info

```swift
public func info() throws(DepzError) -> SourceInfo
```

What it delivers; before open: `invalid_state`.

#### FrameSource.captureSize

```swift
public func captureSize() throws(DepzError) -> (width: Int32, height: Int32)?
```

The size of the frames in a raw frame's payload, what a recorder declares for the stream (Python: FrameSource.capture_size), where it is not the delivered size of `info()`; nil otherwise, and for a source that does not say. A live camera says nothing yet: the C ABI has no streamed size for it (depz_source_info_t gives the delivered one), so nil.

#### FrameSource.grab

```swift
public func grab(timeout: Duration? = nil) throws(DepzError) -> RawFrame?
```

One raw frame, waiting up to timeout (nil: no limit). nil: nothing in time, or the end of a finite source (`atEOF`). While a pipeline runs on it: `busy`.

#### FrameSource.close

```swift
public func close() throws(DepzError)
```

Closes it; it may be opened again.

#### FrameSource.listCameraControls

```swift
public func listCameraControls() throws(DepzError) -> [Control]
```

Every camera control of the source with its value now, in the camera family's order (Python: list_camera_controls): a live camera's read from the device; a recording's, the values recorded at the frame played last. Empty while the source is not open, or a live camera gave no control handle, or the recording names no camera family the SDK knows.

#### FrameSource.stats

```swift
public func stats() throws(DepzError) -> SourceStats
```

The source's counters now (Python: FrameSource.stats()).

#### FrameSource.pumpStats

```swift
public func pumpStats() throws(DepzError) -> (grabbed: Int64, dropped: Int64)
```

The frames its capture thread read and dropped (drop-to-latest) since the last call; both reset on read (Python: get_pump_stats). A source without a capture thread of its own (an every-frame recording, a program's own source) gives (1, 0) per call.

#### FrameSource.t0MonotonicNs

```swift
public func t0MonotonicNs() throws(DepzError) -> Int64?
```

The host clock's time of pts_us = 0, ns, on `SourceInfo/clockDomain`'s clock (Python: t0_monotonic_ns); nil: not known yet (a camera before its first frame).

#### FrameSource.t0UtcNs

```swift
public func t0UtcNs() throws(DepzError) -> Int64?
```

The UTC time (Unix epoch, ns) of pts_us = 0 (Python: t0_utc_ns); nil: not known yet.

#### FrameSource.addFanout

```swift
public func addFanout(_ fn: @escaping @Sendable (RawFrame) -> Void) throws(DepzError) -> Fanout
```

Calls fn for every frame the source's capture thread reads, at the full rate, before drop-to-latest (Python: add_fanout: the recorder's feed): on that thread, so it must be cheap (hand the frame on). The frames have their payload and timing, no pictures (decode them with `decodeToBgr(_:)`). Kept across a reopen; `Fanout/fansOut` false: the source has no capture thread of its own and never calls it.

#### FrameSource.removeFanout

```swift
public func removeFanout(_ fanout: Fanout) throws(DepzError)
```

Takes a fan-out off: when this returns, its function is not running and is not called again. One already taken off: nothing.

#### FrameSource.decodeToBgr

```swift
public func decodeToBgr(_ payload: [UInt8]) throws(DepzError) -> ImageView?
```

A frame's bytes as this source gave them (`RawFrame/payload()`) decoded with its own geometry, BGR8, the whole frame (a stereo one both eyes side by side, each turned for a Varius V) (Python: decode_to_bgr). nil: the bytes do not decode (a dropped frame), or the source has no bytes (a program's own).

#### FrameSource.decodeToGray

```swift
public func decodeToGray(_ payload: [UInt8], reduce: Int32 = 1) throws(DepzError) -> GrayImage?
```

A frame's bytes as grayscale at the capture size divided by reduce (1, 2, 4 or 8), turned as `decodeToBgr(_:)` (Python: decode_to_gray). nil: the bytes do not decode.

#### FrameSource.activeCalibration

```swift
public func activeCalibration() throws(DepzError) -> Calibration?
```

The calibration in force on the source (Python: active_calibration): a camera's or a recording's after open, a program's source's latest; nil before the first.

#### FrameSource.isMono

```swift
public func isMono() throws(DepzError) -> Bool
```

One eye (Python: is_mono): an opened source's delivery.

#### FrameSource.cameraControls *(property)*

```swift
public var cameraControls: SourceControls { get }
```

The source's camera controls, read and written without a pipeline (Python: a CameraSource's camera_controls; a recording's are read-only).

### ReplayMode

```swift
public enum ReplayMode: Sendable, Equatable, Hashable {
    case realtime
    case everyFrame
}
```

How a recording is replayed.

- `realtime`: As the camera delivered: late frames are dropped.
- `everyFrame`: Every frame, none dropped.

### MkvSource

```swift
public final class MkvSource: FrameSource
```

A recording (contracts/recording/FORMAT.md, schema 6; Python: MkvSource).

#### MkvSource.path *(property)*

```swift
public let path: String
```

The recording's file.

#### MkvSource.isSeekable *(property)*

```swift
public override var isSeekable: Bool { get }
```

True: a recording seeks.

#### MkvSource.isPausable *(property)*

```swift
public override var isPausable: Bool { get }
```

True: a recording pauses.

#### MkvSource.recordingTracks

```swift
public func recordingTracks() throws(DepzError) -> JSONValue
```

Its tracks, as the recording's schema describes them (Python: MkvSource.recording_tracks).

#### MkvSource.init *(initializer)*

```swift
public init(_ path: String, replayMode: ReplayMode = .realtime, loop: Bool = false, pacePlayback: Bool = true) throws(DepzError)
```

A recording to replay; opens nothing yet. Schema 3: `recording_needs_migration`, another schema: `recording_unsupported`, a missing file: `not_found` (at open).

#### MkvSource.replayInfo

```swift
public func replayInfo() throws(DepzError) -> ReplayInfo
```

The recording's frames, rate and position (Python: MkvSource's frame_count, fps, ...); before open: `invalid_state`.

#### MkvSource.captureSize

```swift
public override func captureSize() throws(DepzError) -> (width: Int32, height: Int32)?
```

The frames as the file stores them, when the camera's eyes are turned (the file holds them unturned; Python: MkvSource.capture_size); else nil. Before open: `invalid_state`.

#### MkvSource.pause

```swift
public func pause() throws(DepzError)
```

Pauses the replay of an opened recording: no new frames until resume (a seek or a step still delivers the frame it lands on). While a pipeline runs on it: its replay control.

#### MkvSource.resume

```swift
public func resume() throws(DepzError)
```

Plays on from where it is.

#### MkvSource.step

```swift
public func step(_ direction: Int32) throws(DepzError)
```

Exactly one frame forward (+1) or back (-1).

#### MkvSource.seek

```swift
public func seek(ptsUs: Int64) throws(DepzError)
public func seek(frame: Int64) throws(DepzError)
```

To a time: microseconds from the first frame.

To a frame by its index (0-based); outside the recording: `invalid_argument`.

#### MkvSource.setLoop

```swift
public func setLoop(_ loop: Bool) throws(DepzError)
```

Rewinds at its end (true) or stops there.

#### MkvSource.baseCalibration

```swift
public func baseCalibration() throws(DepzError) -> Calibration?
```

The calibration of the recording's camera.json record (Python: base_calibration); nil without one.

#### MkvSource.recordedCameraControls

```swift
public func recordedCameraControls() throws(DepzError) -> [String: JSONValue]
```

The camera controls recorded at its position (the frame handed out last, or a seek's or a step's target): {name: value}; empty before the first packet and before open (Python: MkvSource.recorded_camera_controls).

#### MkvSource.recordedPipeline

```swift
public func recordedPipeline() throws(DepzError) -> [String: JSONValue]
```

The pipeline settings recorded at its position ("mono_eye": "left" / "right" when a monocular model saw one eye of a stereo camera); empty before the first packet and before open (Python: MkvSource.recorded_pipeline).

#### MkvSource.embeddedCameraInfo

```swift
public func embeddedCameraInfo() throws(DepzError) -> JSONValue?
```

The camera.json record it carries (Python: embedded_camera_info); nil without one.

### CameraSource

```swift
public final class CameraSource: FrameSource
```

A live camera (Python: CameraSource). Opens nothing until `open()` or a pipeline's start.

#### CameraSource.isLive *(property)*

```swift
public override var isLive: Bool { get }
```

True: a live camera.

#### CameraSource.init *(initializer)*

```swift
public init(_ camera: CameraInfo, modeSlug: String? = nil, eyeSize: (width: Int32, height: Int32)? = nil, initialControls: [String: JSONValue]? = nil, exposurePollS: Double? = nil) throws(DepzError)
```

modeSlug: a `CaptureMode` slug, nil: the camera's default; eyeSize: the eye size delivered, nil: the camera's rule. initialControls: {name: value} written at every open right after the control handle opens, in order (one that cannot be written is skipped); exposurePollS: how often the timing controls are read back, seconds (0: only at open; nil: 1 s) (Python: CameraSource(initial_controls=, exposure_poll_s=)).

#### CameraSource.setBaseCalibration

```swift
public func setBaseCalibration(_ calibration: Calibration?, hasCorrectionStore: Bool = false) throws(DepzError)
```

Puts a calibration of the program's in place of the camera's own: the source's base calibration and, for every pipeline made on it afterwards, the calibration before any recalibration (Python: a CameraInfo whose base_calibration the program set). Kept across a close and an open. A calibration of another eye size is scaled to the capture's. A mono calibration makes the source of a stereo camera deliver one eye; a stereo one on a mono camera leaves it mono. nil: the camera's own again, with its correction store. hasCorrectionStore: recalibration reads and writes the camera's stored correction - only when the calibration is the camera's own (an equal copy), else the corrections stored would be relative to the wrong base. An open source, or one a pipeline runs on: `invalid_state`.

### ReplayInfo

```swift
public struct ReplayInfo: Sendable, Equatable
```

A recording's frames, rate and position (depz_replay_info_t).

#### ReplayInfo.loop *(property)*

```swift
public let loop: Bool
```

Rewinds at its end.

#### ReplayInfo.frameCount *(property)*

```swift
public let frameCount: Int64
```

The frames of the file's frame index.

#### ReplayInfo.durationUs *(property)*

```swift
public let durationUs: Int64
```

The container's duration; 0 when it says none.

#### ReplayInfo.fpsMeasured *(property)*

```swift
public let fpsMeasured: Double
```

The rate of the frame index; NaN with fewer than 2 frames.

#### ReplayInfo.fpsTarget *(property)*

```swift
public let fpsTarget: Double
```

The rate the recorded capture mode declares.

#### ReplayInfo.currentFrame *(property)*

```swift
public let currentFrame: Int64?
```

The frame handed out last (or a seek's target); nil before the first.

#### ReplayInfo.isPaused *(property)*

```swift
public let isPaused: Bool
```

Paused, also when its end paused it.

#### ReplayInfo.atEOF *(property)*

```swift
public let atEOF: Bool
```

Played to its end without loop.

#### ReplayInfo.modeSlug *(property)*

```swift
public let modeSlug: String?
```

The recorded capture mode's slug ("64x36@30/MJPG/stereo"); nil without one or before open (Python: MkvSource.mode_slug).

## Inference (models and the depth stage)

### Inference

```swift
public final class Inference: @unchecked Sendable
```

A model loaded on an engine (Python: an InferenceBase); give it to a `DepthStage`. Its functions may be called from any thread (c_api.md section 5).

#### Inference.info

```swift
public func info() throws(DepzError) -> InferenceInfo
```

What it runs.

#### Inference.setControl

```swift
public func setControl(_ name: String, _ value: ControlValue) throws(DepzError)
```

Sets one of the model's controls (Python: the inference's control_set): a number, or a text for an enum of words. An unknown control: `not_found`; a value it does not take: `invalid_argument`.

#### Inference.getControl

```swift
public func getControl(_ name: String) throws(DepzError) -> Control
```

One of the model's controls with the value in force (Python: the inference's control_get), also after a pipeline's inference controls or `DepthStage/fitDepthScale(_:)` changed it. An unknown one: `not_found`. The members of an enum are not in it (members empty): the pipeline's inference controls (`Pipeline/controls(_:)`) give them.

#### Inference.engineInfo

```swift
public func engineInfo() throws(DepzError) -> RunningEngineInfo?
```

What its engine really runs as; nil for a model without an engine (a classical matcher) (Python: InferenceBase.engine_info()).

#### Inference.warmup

```swift
public func warmup() throws(DepzError)
```

The engine's first run (one run with every input zero: a GPU's or NPU's first compile happens here; Python: DepthInferenceBase.warmup). Blocks. What the depth stage calls before the first frame.

#### Inference.setIntrinsics

```swift
public func setIntrinsics(_ intrinsics: Intrinsics) throws(DepzError)
```

The canvas intrinsics, px (Python: DepthInferenceBase.set_intrinsics): the models that use them (a metric monocular model) keep them; the others ignore them.

#### Inference.infer

```swift
public func infer(left: [UInt8], right: [UInt8]?, width: Int32, height: Int32) throws(DepzError) -> [Float]
```

Runs the model once on a canvas pair: BGR8 pictures, rows packed, of width x height (the model's input size; any size when it has none); right nil for a mono model. The disparity in canvas px, or depth in metres when it outputs depth, width x height values row by row (Python: submit, then postprocess). Blocks.

### downloadModel

```swift
public func downloadModel(_ slug: String, _ variant: String, engine: String? = nil, inputSize: (width: Int32, height: Int32)? = nil, progress: ProgressFunction? = nil) throws(DepzError) -> [String]
```

Fetches the files a model runs into the cache (Python: download_model), so that buildInference needs no network; the files' paths, the entry point first ([] for a classical matcher). A failed download: `download_failed`, nothing cached. progress: the step `ProgressStep/download`, which of how many files, its bytes, the speed, the time left; nothing when all is there. A cancel keeps what came, and the next call goes on from it. nil: the function of `setProgress(_:)`.

### InferenceInfo

```swift
public struct InferenceInfo: Sendable, Equatable
```

What an inference runs (Python: the inference's model, variant, engine, input size).

#### InferenceInfo.model *(property)*

```swift
public let model: String
```

The model slug.

#### InferenceInfo.variant *(property)*

```swift
public let variant: String
```

Its variant.

#### InferenceInfo.engine *(property)*

```swift
public let engine: String
```

"" for an own model that names none.

#### InferenceInfo.inputWidth *(property)*

```swift
public let inputWidth: Int32
```

0, 0: any size (a classical matcher).

#### InferenceInfo.inputHeight *(property)*

```swift
public let inputHeight: Int32
```

The model input, px.

#### InferenceInfo.mono *(property)*

```swift
public let mono: Bool
```

A monocular depth model.

#### InferenceInfo.outputsDepth *(property)*

```swift
public let outputsDepth: Bool
```

Gives depth itself, not disparity.

#### InferenceInfo.maxDisparityPx *(property)*

```swift
public let maxDisparityPx: Double
```

The largest disparity the model gives, px.

#### InferenceInfo.disparityOffsetVerified *(property)*

```swift
public let disparityOffsetVerified: Bool
```

A disparity offset was measured to work with the model (the catalog's; false for an own model) (Python: DepthInferenceBase.disparity_offset_verified).

### buildInference

```swift
public func buildInference(_ slug: String, _ variant: String, engine: String? = nil, inputSize: (width: Int32, height: Int32)? = nil, progress: ProgressFunction? = nil) throws(DepzError) -> Inference
```

A model of the catalog (contracts/models.json: slug "sgbm", "lightstereo", ...; its variant) on an engine (nil: the SDK's choice) at an input size (nil: the variant's own; a classical matcher takes any). Downloads it on first use (Python: build_inference). progress: the step `ProgressStep/download` for the files that are not there, then `ProgressStep/prepare` while the engine is made; return false to cancel (`aborted`, nothing created). nil: the function of `setProgress(_:)`.

### Stage

```swift
public class Stage: @unchecked Sendable
```

A stage of a pipeline (Python: Stage). The SDK's own: `DepthStage`.

#### Stage.info

```swift
public func info() throws(DepzError) -> JSONValue
```

What the stage is, its info() JSON as the library gives it (Python: Stage.info()).

### DepthStage

```swift
public final class DepthStage: Stage, @unchecked Sendable
```

The depth stage: runs a depth model on the rectified eyes (Python: DepthStage).

#### DepthStage.init *(initializer)*

```swift
public init(_ inference: Inference) throws(DepzError)
```

The stage holds its own reference of the inference.

#### DepthStage.fitDepthScale

```swift
public func fitDepthScale(_ points: [ScalePoint]) throws(DepzError) -> DepthScale
```

Makes a monocular model's depth metres from known distances, on the depth map of the stage's last result (Python: DepthStage.fit_depth_scale): a relative model (`DepthOutput/relativeInverse`) gets depth_scale and depth_offset by least squares in inverse depth (2 points or more at different depths), a metric one a trim of depth_scale (1 point or more; the offset back to 0). They are set as the model's controls between two of its runs (frames in flight keep the values they were submitted with); not recorded (a replay starts at the defaults). A pipeline running the stage then reports `DepthScaleKind/userScaled`. Returns the values set. Refused, nothing changed: `invalid_argument` with details["reason"] "stereo_model", "too_few_points", "invalid_point", "point_outside", "no_depth_at_point" or "fit_out_of_range"; `invalid_state` before the stage's first result; `unavailable` for a model without the two controls (an own model that lists none); `internal` when the model refuses a value (both put back).

#### DepthStage.resetDepthScale

```swift
public func resetDepthScale() throws(DepzError) -> DepthScale
```

The model's depth_scale and depth_offset back to their defaults (the pipeline's `DepthScaleKind` back to metric / relative) (Python: DepthStage.reset_depth_scale). Returns the values set. A stereo model: `invalid_argument` (details["reason"] "stereo_model").

### ScalePoint

```swift
public struct ScalePoint: Sendable, Equatable
```

A point of known distance for `DepthStage/fitDepthScale(_:)`: pixel coordinates in the depth map of the last result (`FramePacket/depth()`: the canvas's valid region; a point is in the pixel floor(x + 0.5), floor(y + 0.5)) and the true distance there, metres (> 0).

#### ScalePoint.x *(property)*

```swift
public var x: Double
```

Column, depth-map pixels.

#### ScalePoint.y *(property)*

```swift
public var y: Double
```

Row, depth-map pixels.

#### ScalePoint.distanceM *(property)*

```swift
public var distanceM: Double
```

The true distance, metres.

#### ScalePoint.init *(initializer)*

```swift
public init(x: Double, y: Double, distanceM: Double)
```

A point of known distance.

### DepthScale

```swift
public struct DepthScale: Sendable, Equatable
```

A monocular model's depth scale: its controls depth_scale and depth_offset (Python: the controls dict fit_depth_scale / reset_depth_scale return).

#### DepthScale.depthScale *(property)*

```swift
public let depthScale: Double
```

The control depth_scale.

#### DepthScale.depthOffset *(property)*

```swift
public let depthOffset: Double
```

The control depth_offset.

### DepthOutput

```swift
public enum DepthOutput: Sendable, Equatable, Hashable {
    case metric
    case relativeInverse
}
```

What a model's depth is (contracts/models.json depth_output; Python: ModelInfo.depth_output).

- `metric`: Metres (a stereo model; Metric3D).
- `relativeInverse`: An affine function of the inverse depth (Depth Anything): metres only after a scale fit.

### DefaultFor

```swift
public enum DefaultFor: Sendable, Equatable, Hashable {
    case stereo
    case mono
}
```

The kind of source a model is the catalog's recommendation for (Python: ModelInfo.default_for, "stereo" / "mono").

- `stereo`: A source with two eyes.
- `mono`: A source with one eye.

### ModelVariantInfo

```swift
public struct ModelVariantInfo: Sendable, Equatable
```

One variant of a model (Python: ModelVariantInfo).

#### ModelVariantInfo.slug *(property)*

```swift
public let slug: String
```

The variant slug, "v2-s-640x384"; never changes.

#### ModelVariantInfo.label *(property)*

```swift
public let label: String
```

A short display name (data, English).

#### ModelVariantInfo.inputSize *(property)*

```swift
public let inputSize: ModelSize?
```

The variant's own model input (buildInference's default); nil when it pins none (a classical matcher).

#### ModelVariantInfo.disparityErrorPx *(property)*

```swift
public let disparityErrorPx: Double?
```

A stereo model's typical disparity error at this size, input pixels; nil: not measured.

### ModelInfo

```swift
public struct ModelInfo: Sendable, Equatable
```

One model of the catalog (Python: ModelInfo; contracts/models.json).

#### ModelInfo.slug *(property)*

```swift
public let slug: String
```

The model slug, "lite-any-stereo" (buildInference's first argument).

#### ModelInfo.label *(property)*

```swift
public let label: String
```

A short display name (data, English).

#### ModelInfo.neural *(property)*

```swift
public let neural: Bool
```

A network on an inference engine (false: a classical matcher: no engine, no download).

#### ModelInfo.mono *(property)*

```swift
public let mono: Bool
```

A monocular depth model: it sees one eye (the only kind a source with one eye runs).

#### ModelInfo.outputsDepth *(property)*

```swift
public let outputsDepth: Bool
```

It gives depth itself (monocular models), not disparity.

#### ModelInfo.depthOutput *(property)*

```swift
public let depthOutput: DepthOutput
```

What its depth is: metres, or relative until a scale fit.

#### ModelInfo.licence *(property)*

```swift
public let licence: String?
```

The licence of the weights, "MIT", "non-commercial"; nil: none named.

#### ModelInfo.licenceUrl *(property)*

```swift
public let licenceUrl: String?
```

Where the licence is written; nil: nowhere.

#### ModelInfo.defaultFor *(property)*

```swift
public let defaultFor: DefaultFor?
```

The catalog's recommended model for a source with two eyes / one eye; nil: neither.

#### ModelInfo.defaultVariant *(property)*

```swift
public let defaultVariant: String?
```

With defaultFor: the recommended variant.

#### ModelInfo.variants *(property)*

```swift
public let variants: [ModelVariantInfo]
```

The variants, in the catalog's order.

#### ModelInfo.maxDisparityPx *(property)*

```swift
public let maxDisparityPx: Double?
```

The largest disparity a stereo model outputs, input pixels; nil: no fixed ceiling or not known.

#### ModelInfo.disparityOffsetVerified *(property)*

```swift
public let disparityOffsetVerified: Bool
```

A disparity offset was measured to work with this model.

#### ModelInfo.consistencyCheck *(property)*

```swift
public let consistencyCheck: Bool
```

The model has the left-right consistency check (its control consistency_check).

### listModels

```swift
public func listModels() throws(DepzError) -> [ModelInfo]
```

Every model of the catalog (contracts/models.json), sorted by slug (Python: list_models). Pure: nothing is downloaded.

### InputSizeKind

```swift
public enum InputSizeKind: Sendable, Equatable, Hashable {
    case listed
    case any
}
```

Which input sizes a model or a region may use (Python: "any" / "listed").

- `listed`: Only the sizes given.
- `any`: Any size whose sides are multiples of the engine's input multiple.

### ModelSize

```swift
public struct ModelSize: Sendable, Equatable, Hashable
```

A size of a model input or a region: (height, width), height first as Python's (H, W).

#### ModelSize.height *(property)*

```swift
public let height: Int32
```

Pixels.

#### ModelSize.width *(property)*

```swift
public let width: Int32
```

Pixels.

#### ModelSize.init *(initializer)*

```swift
public init(height: Int32, width: Int32)
```

A size, height first.

### RegionLimits

```swift
public struct RegionLimits: Sendable, Equatable
```

The limits of a region and of a model input, px at the model's density (Python: RegionLimits; contracts/models/engines.json region_limits).

#### RegionLimits.minWidth *(property)*

```swift
public let minWidth: Int32
```

The narrowest region the helpers produce.

#### RegionLimits.minHeight *(property)*

```swift
public let minHeight: Int32
```

The lowest region the helpers produce.

#### RegionLimits.goodWidth *(property)*

```swift
public let goodWidth: Int32
```

Below this width the networks measurably lose accuracy.

#### RegionLimits.goodHeight *(property)*

```swift
public let goodHeight: Int32
```

Below this height the networks measurably lose accuracy.

#### RegionLimits.inputMultiple *(property)*

```swift
public let inputMultiple: Int32
```

A network's input sides are multiples of it.

#### RegionLimits.leftMarginMaxPx *(property)*

```swift
public let leftMarginMaxPx: Int32
```

Columns of real scene left of a region in the input, at most.

#### RegionLimits.leftMarginShare *(property)*

```swift
public let leftMarginShare: Int32
```

The left margin is at most the region's width divided by this.

### ModelSupport

```swift
public struct ModelSupport: Sendable, Equatable
```

Whether an engine may run a model at a size (Python: ModelSupport; contracts/models/engines.json model_support). Pure: no download, says nothing about the host.

#### ModelSupport.ok *(property)*

```swift
public let ok: Bool
```

The engine may run the model at this size.

#### ModelSupport.code *(property)*

```swift
public let code: String?
```

nil when ok, else an engines.json model_support code: "not_offered", "precision_not_verified", ...

#### ModelSupport.reason *(property)*

```swift
public let reason: String?
```

nil when ok, else the sentence for people.

#### ModelSupport.precision *(property)*

```swift
public let precision: String?
```

The precision the engine computes the model in ("fp32", "fp16", "tf32"); nil: the engine's own default.

#### ModelSupport.verified *(property)*

```swift
public let verified: Bool
```

DEPZ measured it on this engine.

#### ModelSupport.regionKind *(property)*

```swift
public let regionKind: InputSizeKind
```

The inputs a region of the variant's whole frame may use.

#### ModelSupport.regionSizes *(property)*

```swift
public let regionSizes: [ModelSize]
```

listed: the sizes, smallest first; empty with any.

#### ModelSupport.regionLimits *(property)*

```swift
public let regionLimits: RegionLimits
```

The limits of a region and of a model input.

#### ModelSupport.minInput *(property)*

```swift
public let minInput: ModelSize?
```

The smallest model input the engine takes for this model (compat.json min_input); nil: no such floor. An input with a side below it is refused: below_min_input.

### modelSupport

```swift
public func modelSupport(_ family: String, variant: String?, engine: String, inputSize: (width: Int32, height: Int32)? = nil) throws(DepzError) -> ModelSupport
```

Whether engine may run the model family's variant (nil: none, the family's rules) at inputSize (nil: the variant's own size) (Python: model_support).

### inputSizeSupport

```swift
public func inputSizeSupport(_ model: String, engine: String? = nil) throws(DepzError) -> (kind: InputSizeKind, sizes: [ModelSize])
```

Which model input sizes buildInference accepts for a model on engine (nil: the engine the default rule takes on this host) (Python: input_size_support). An unknown model: `not_found`.

### parseEngineSlug

```swift
public func parseEngineSlug(_ slug: String) throws(DepzError) -> (kind: String, deviceOrEp: String)
```

An engine slug's two parts, split at the first "-": the kind lowercased, the tail as it is ("openvino-GPU.0": ("openvino", "GPU.0")). Whether the engine exists is not asked (Python: parse_engine_slug). No "-", or not ASCII: `invalid_argument`.

### modelFiles

```swift
public func modelFiles(_ slug: String, _ variant: String, engine: String? = nil, inputSize: (width: Int32, height: Int32)? = nil) throws(DepzError) -> [String]
```

The files downloadModel fetches and buildInference runs for a model (absolute paths under the settings' cache folder, the entry point first; [] for a classical matcher). Downloads nothing; the request is checked as downloadModel checks it (`model_not_offered`, `not_found`, ...).

### defaultModel

```swift
public func defaultModel(engine: String? = nil, mono: Bool = false) throws(DepzError) -> (family: String, variant: String)?
```

The model to run on engine when nobody chooses one, on this host: (family, variant), or nil when the engine has no default of its own here (engine nil: nil) (Python: default_model). mono: the model for a depth source of one eye (a mono camera, or a monocular model on one eye of a stereo camera), the catalog's whatever the engine. A recommendation only.

## Frames

### PixelFormat

```swift
public enum PixelFormat: Sendable, Equatable, Hashable {
    case bgr8
    case f32
    case xyzF32
}
```

The pixel format of an image.

- `bgr8`: 3 x UInt8.
- `f32`: 1 x Float.
- `xyzF32`: 3 x Float.

#### PixelFormat.bytesPerPixel *(property)*

```swift
public var bytesPerPixel: Int { get }
```

Bytes per pixel.

#### PixelFormat.channels *(property)*

```swift
public var channels: Int { get }
```

Values per pixel.

### ImageKind

```swift
public enum ImageKind: Sendable, Equatable, Hashable, CaseIterable {
    case raw
    case left
    case right
    case rectifiedLeft
    case rectifiedRight
    case disparity
    case depth
    case pointCloud
    case canvasLeft
    case canvasRight
}
```

The images of a frame.

- `raw`: A grabbed frame decoded (side by side for stereo).
- `disparity`: Canvas pixels, Float; valid above 0.1 px.
- `depth`: Metres, Float; 0 = no depth.
- `pointCloud`: Metres, XYZ Float.
- `canvasLeft`: The whole canvas a stage works on, its border included, BGR8: inside an `OwnStage`'s process only, nil elsewhere, and its pixels hold until process returns (the next frames are rectified into them); it is not put (Python: StageFrame.left).
- `canvasRight`: The same of the right eye (Python: StageFrame.right).

### ImageView

```swift
public struct ImageView: @unchecked Sendable
```

An image of a frame, read in place: it keeps its frame alive, and its bytes are never written again (a stage's canvas, `ImageKind/canvasLeft`: until the stage's process returns).

#### ImageView.width *(property)*

```swift
public let width: Int32
```

Pixels.

#### ImageView.height *(property)*

```swift
public let height: Int32
```

Rows.

#### ImageView.strideBytes *(property)*

```swift
public let strideBytes: Int32
```

Bytes from one row to the next.

#### ImageView.format *(property)*

```swift
public let format: PixelFormat
```

The pixel format.

#### ImageView.withUnsafeBytes

```swift
public func withUnsafeBytes<R, E: Error>(_ body: (UnsafeRawBufferPointer) throws(E) -> R) throws(E) -> R
```

All rows with their stride (height x strideBytes bytes), valid inside body.

#### ImageView.row

```swift
public func row(_ y: Int) -> [UInt8]
```

Row y's pixels (width x bytesPerPixel bytes), copied.

#### ImageView.bytes

```swift
public func bytes() -> [UInt8]
```

The pixels without the stride's padding, row after row.

#### ImageView.floats

```swift
public func floats() -> [Float]?
```

The values of a Float image (f32, xyzF32), row after row; nil for bgr8.

#### ImageView.pixelBuffer

```swift
public func pixelBuffer() -> CVPixelBuffer?
```

The image for a Metal texture or a display layer, copied: BGRA (32BGRA) for a colour image, one 32-bit float a pixel (OneComponent32Float) for disparity and depth. nil for a point cloud, or without memory.

#### ImageView.cgImage

```swift
public func cgImage() -> CGImage?
```

A colour image as a CGImage, copied; nil for any other.

### InferenceRoi

```swift
public struct InferenceRoi: Sendable, Equatable
```

Region of the rectified frame the model runs on (Python: InferenceRoi).

#### InferenceRoi.x *(property)*

```swift
public let x: Double
```

Fractions of the rectified frame.

#### InferenceRoi.y *(property)*

```swift
public let y: Double
```

Top, a fraction of the frame's height.

#### InferenceRoi.w *(property)*

```swift
public let w: Double
```

Width, a fraction of the frame's width.

#### InferenceRoi.h *(property)*

```swift
public let h: Double
```

Height, a fraction of the frame's height.

#### InferenceRoi.frameWidth *(property)*

```swift
public let frameWidth: Int32
```

Width of the whole frame at the model's scale, px.

#### InferenceRoi.init *(initializer)*

```swift
public init(x: Double, y: Double, w: Double, h: Double, frameWidth: Int32)
```

A region; the native SDK refuses one the reference refuses (not finite, w or h not above 0, outside the frame, frameWidth below 32) when a pipeline is made with it: `invalid_argument` with the reference's message.

#### InferenceRoi.pixelRect

```swift
public func pixelRect(frameH: Int32) -> (x: Int32, y: Int32, w: Int32, h: Int32)
```

(x, y, w, h) in pixels of a frame frameWidth wide and frameH high, clipped to it (Python: InferenceRoi.pixel_rect; halves round to even, as there).

### TimeSource

```swift
public enum TimeSource: Sendable, Equatable, Hashable {
    case deviceClock
    case arrival
}
```

Where a frame's times come from (Python: TimeSource).

- `deviceClock`: The camera's own clock, put on the host's.
- `arrival`: When the frame arrived at the host.

### FrameTiming

```swift
public struct FrameTiming: Sendable, Equatable
```

When the frame's rows were exposed, on the host clock, ns (Python: FrameTiming).

#### FrameTiming.exposureStartNs *(property)*

```swift
public let exposureStartNs: Int64
```

Start of the first row's exposure.

#### FrameTiming.exposureEndNs *(property)*

```swift
public let exposureEndNs: Int64
```

End of the last row's exposure (its readout).

#### FrameTiming.midExposureNs *(property)*

```swift
public let midExposureNs: Int64
```

(start + end) / 2.

#### FrameTiming.exposureNs *(property)*

```swift
public let exposureNs: Int64
```

One row's exposure time.

#### FrameTiming.rowTimeNs *(property)*

```swift
public let rowTimeNs: Int64
```

From one row's start to the next.

#### FrameTiming.timestampUncertaintyNs *(property)*

```swift
public let timestampUncertaintyNs: Int64
```

How far the times may be off.

#### FrameTiming.exposureUncertaintyNs *(property)*

```swift
public let exposureUncertaintyNs: Int64
```

How far the exposure may be off.

#### FrameTiming.utcOffsetNs *(property)*

```swift
public let utcOffsetNs: Int64?
```

UTC (Unix epoch ns) = host time + this, when known.

#### FrameTiming.rows *(property)*

```swift
public let rows: Int32
```

Rows per eye of the captured frame; 0 when not known.

#### FrameTiming.timeSource *(property)*

```swift
public let timeSource: TimeSource
```

Where the times come from (Python: FrameTiming.time_source).

#### FrameTiming.gain *(property)*

```swift
public let gain: Double?
```

The camera's gain control the frame was taken with (its value, not a factor); nil: not known (the camera's own automatic runs, or the frame lies around a change of it). A Varius from firmware 6 on, a Varius V from 7, a Minima from 5, a Clarity from 4 say it in their MJPG pictures once a change has settled, in their own automatic too.

#### FrameTiming.rowExposureNs

```swift
public func rowExposureNs(_ y: Int32) -> (start: Int64, end: Int64)
```

When captured sensor row y was exposed: (start, end), ns. For a point of a picture use `FramePacket`.pointTimeNs.

### Eye

```swift
public struct Eye: RawRepresentable, Sendable, Equatable, Hashable, CustomStringConvertible
```

An eye of a stereo camera: the one depth and the point cloud are in, the one a monocular model sees (`PipelineConfig/monoEye`). Its raw value is the C ABI's depz_eye, so any value can be given, as in every other language: one the SDK does not know is refused when the pipeline is made (`invalid_argument`).

#### Eye.rawValue *(property)*

```swift
public let rawValue: Int32
```

depz_eye.

#### Eye.init *(initializer)*

```swift
public init(rawValue: Int32)
```

An eye by its C value.

#### Eye.left *(static property)*

```swift
public static let left
```

The left eye.

#### Eye.right *(static property)*

```swift
public static let right
```

The right eye.

#### Eye.description *(property)*

```swift
public var description: String { get }
```

"left", "right", or "eye <raw value>".

### UvcFrameTime

```swift
public struct UvcFrameTime: Sendable, Equatable, Hashable
```

What the UVC payload headers of one frame say about its time (Python: timing.uvc_meta.UvcFrameTime): raw camera clock values (ticks, u32) and host times (ns).

#### UvcFrameTime.sequence *(property)*

```swift
public let sequence: Int64
```

The driver's buffer sequence number (counts frames, gaps = lost).

#### UvcFrameTime.bufferNs *(property)*

```swift
public let bufferNs: Int64
```

The driver's buffer timestamp (host clock, ns).

#### UvcFrameTime.headers *(property)*

```swift
public let headers: Int64
```

Payload headers recorded for the frame.

#### UvcFrameTime.complete *(property)*

```swift
public let complete: Bool
```

false when the metadata buffer overflowed (the frame's last headers, with its EOF, are missing).

#### UvcFrameTime.pts *(property)*

```swift
public let pts: Int64?
```

The PTS the frame's data carries.

#### UvcFrameTime.firstDataStc *(property)*

```swift
public let firstDataStc: Int64?
```

STC of the first header carrying pts after headers that carried another PTS; nil when the buffer carries one PTS only.

#### UvcFrameTime.eofStc *(property)*

```swift
public let eofStc: Int64?
```

STC of the header with the EOF flag (the frame's last data).

#### UvcFrameTime.syncStc *(property)*

```swift
public let syncStc: Int64?
```

The STC of the frame's least late header: the sample the clock sync takes.

#### UvcFrameTime.syncHostNs *(property)*

```swift
public let syncHostNs: Int64?
```

Host time of that header, ns.

#### UvcFrameTime.init *(initializer)*

```swift
public init(sequence: Int64, bufferNs: Int64, headers: Int64, complete: Bool, pts: Int64?, firstDataStc: Int64?, eofStc: Int64?, syncStc: Int64?, syncHostNs: Int64?)
```

A record of these values (Python: UvcFrameTime(...)).

### CameraFrameRecord

```swift
public struct CameraFrameRecord: Sendable, Equatable, Hashable
```

What a camera recorded itself about one frame of its sensor (Python: CameraFrameRecord; contracts/frame-info: a DEPZ Odin with the firmware feature frame-info keeps it for every frame): the exposure and the frame length in sensor lines.

#### CameraFrameRecord.frame *(property)*

```swift
public let frame: Int64
```

The number of the stream's frame this record belongs to (the frame timer's sequence: the driver's, from 0 at the stream's start).

#### CameraFrameRecord.counter *(property)*

```swift
public let counter: Int64
```

The camera's frame counter of the record (frames since it started streaming after power-up; the low 16 bits kept on the camera, unwrapped by the reader).

#### CameraFrameRecord.exposureLines *(property)*

```swift
public let exposureLines: Int64
```

The exposure of that frame, sensor lines.

#### CameraFrameRecord.frameLengthLines *(property)*

```swift
public let frameLengthLines: Int64
```

The frame length (VTS) of that frame, sensor lines.

#### CameraFrameRecord.init *(initializer)*

```swift
public init(frame: Int64, counter: Int64, exposureLines: Int64, frameLengthLines: Int64)
```

A record of these values (Python: CameraFrameRecord(...)).

### FramePacket

```swift
public final class FramePacket: @unchecked Sendable, CustomStringConvertible
```

A frame of a pipeline (Python: FramePacket). Its images are views into it.

#### FramePacket.frameNumber *(property)*

```swift
public var frameNumber: Int64 { get }
```

The pipeline's counter.

#### FramePacket.intrinsics *(property)*

```swift
public var intrinsics: Intrinsics? { get }
```

The pinhole intrinsics of its images (the rectified eyes, disparity, depth); nil for a source without a calibration (Python: FramePacket.intrinsics).

#### FramePacket.ptsUs *(property)*

```swift
public var ptsUs: Int64 { get }
```

Source-local time of the capture library.

#### FramePacket.sourceFrameIdx *(property)*

```swift
public var sourceFrameIdx: Int64? { get }
```

Index in a recording; nil live.

#### FramePacket.rightShiftPx *(property)*

```swift
public var rightShiftPx: Int32 { get }
```

The pipeline's disparity offset.

#### FramePacket.isSnapshot *(property)*

```swift
public var isSnapshot: Bool { get }
```

A frame taken on request (photo mode).

#### FramePacket.eye *(property)*

```swift
public var eye: Eye { get }
```

The eye depth and the point cloud are in.

#### FramePacket.roi *(property)*

```swift
public var roi: FrameRect? { get }
```

The region the model ran on, when any (Python: FramePacket.roi).

#### FramePacket.timing

```swift
public func timing() throws(DepzError) -> FrameTiming?
```

When its rows were exposed; nil when not known.

#### FramePacket.image

```swift
public func image(_ kind: ImageKind) throws(DepzError) -> ImageView?
```

The image of this kind; nil for a stream the frame does not carry.

#### FramePacket.left

```swift
public func left() throws(DepzError) -> ImageView?
```

The raw left eye (BGR8).

#### FramePacket.right

```swift
public func right() throws(DepzError) -> ImageView?
```

The raw right eye (BGR8).

#### FramePacket.rectifiedLeft

```swift
public func rectifiedLeft() throws(DepzError) -> ImageView?
```

The rectified left eye on the canvas (BGR8).

#### FramePacket.rectifiedRight

```swift
public func rectifiedRight() throws(DepzError) -> ImageView?
```

The rectified right eye on the canvas (BGR8).

#### FramePacket.disparity

```swift
public func disparity() throws(DepzError) -> ImageView?
```

Disparity, canvas pixels (Float); valid above 0.1.

#### FramePacket.depth

```swift
public func depth() throws(DepzError) -> ImageView?
```

Depth, metres (Float); 0 = no depth.

#### FramePacket.pointCloud

```swift
public func pointCloud() throws(DepzError) -> ImageView?
```

The point cloud, metres (XYZ Float).

#### FramePacket.description *(property)*

```swift
public var description: String { get }
```

A short text for logs (what `print` shows).

#### FramePacket.calibration *(property)*

```swift
public var calibration: Calibration? { get throws(DepzError) }
```

The calibration the frame was rectified with, its canvas on it (Python: FramePacket.calibration; C: depz_frame_calibration): not changed by what the pipeline does after (a correction, a control, a recording's next calibration), so it describes this frame's images where `Pipeline/activeCalibration()` may already be the next one. nil for a frame that was not rectified.

#### FramePacket.pointTimeNs

```swift
public func pointTimeNs(x: Double, y: Double, picture: Picture, eye: Eye = .left) throws(DepzError) -> PointTime
public func pointTimeNs(x: [Double], y: [Double], picture: Picture, eye: Eye = .left) throws(DepzError) -> PointTimes
```

When the point (x, y) of a picture of this frame was exposed: a rolling shutter gives every row of the sensor its own time, and after the turn of the eyes and the rectification a pixel's row in the picture is not its row in the sensor. Pixel centres are at whole numbers, fractions are allowed. Not valid: outside the picture, a rectified pixel that shows nothing of the eye, no disparity there. `.depth` in the other eye than `eye`: when that eye saw the same point (needs the frame's disparity). A frame without timing: `unavailable`.

The same for many points at once: x and y of one length.

#### FramePacket.pointTimeOffsetsNs

```swift
public func pointTimeOffsetsNs(picture: Picture, eye: Eye = .left) throws(DepzError) -> ImageView
```

The start of every pixel's exposure as Float ns after `FrameTiming/exposureStartNs`, NaN: no time. Offsets, not times: add them to the start as Double or Int64. They stay the same while the rectification and the camera mode do.

#### FramePacket.putImage

```swift
public func putImage(_ kind: ImageKind, bytes: [UInt8], width: Int32, height: Int32, format: PixelFormat) throws(DepzError)
public func putImage(_ kind: ImageKind, floats: [Float], width: Int32, height: Int32, format: PixelFormat) throws(DepzError)
```

Puts an image into a frame that is still being made: inside an `OwnStage/process(_:)`, for the frame it got (a frame already handed out: `invalid_state`). bytes: rows packed, format's bytes per pixel; the pixels are copied. An image of this kind already in the frame is replaced. Bytes that are not a picture of that size: `invalid_argument`.

The same for Float pixels (f32: one value per pixel, xyzF32: three).

#### FramePacket.view *(property)*

```swift
public var view: ViewGeometry? { get throws(DepzError) }
```

The view window of a wide-angle camera's canvas (fisheye, EUCM, splined) the frame was rectified onto, with its mask and outline; nil on a pinhole calibration or a frame not rectified (Python: FramePacket.view).

### RawFrame

```swift
public final class RawFrame: @unchecked Sendable
```

A frame grabbed from a source directly (Python: RawFrame).

#### RawFrame.ptsUs *(property)*

```swift
public var ptsUs: Int64 { get }
```

Source-local time of the capture library.

#### RawFrame.sequence *(property)*

```swift
public var sequence: Int64 { get }
```

The source's frame counter, from 1, never reset. A camera: the frames captured, a gap is frames this program did not take or that came damaged. A recording: the grabs.

#### RawFrame.sourceFrameIdx *(property)*

```swift
public var sourceFrameIdx: Int64? { get }
```

Index in a recording; nil live.

#### RawFrame.timing

```swift
public func timing() throws(DepzError) -> FrameTiming?
```

When its rows were exposed; nil when not known.

#### RawFrame.deviceTime *(property)*

```swift
public var deviceTime: UvcFrameTime? { get }
```

The raw camera-clock record the frame's timing was made from (the frame's UVC payload headers summed up: Linux, a live camera with its metadata node, or a recording of one); nil when the system gave none (Python: RawFrame.device_time).

#### RawFrame.frameRecord *(property)*

```swift
public var frameRecord: CameraFrameRecord? { get }
```

The camera's own record of this frame its exposure was taken from (a DEPZ Odin with frame records, a Varius that writes them into its pictures, live or recorded); nil when the exposure came from the controls (Python: RawFrame.frame_record).

#### RawFrame.payload

```swift
public func payload() throws(DepzError) -> [UInt8]
```

The bytes as the camera sent them (MJPEG or YUYV, by the mode's fourcc), copied.

#### RawFrame.image

```swift
public func image() throws(DepzError) -> ImageView?
```

The decoded frame (side by side for stereo): decoded by the first call, on its thread; nil for a frame that does not decode (a damaged one).

## Cameras

### CameraState

```swift
public enum CameraState: Sendable, Equatable, Hashable {
    case usable
    case needsUpdate
    case unusable
    case busy
}
```

What an attached camera can be used for (Python: CameraStatus's state).

- `usable`: The SDK opens it.
- `needsUpdate`: Old firmware (legacy_camera): usable after an update.
- `unusable`: No update helps; the code says why.
- `busy`: Another program is writing the camera now (its firmware, name, calibration or a correction: it holds the camera's write lock); nothing of it was read. Not broken, and not to be updated: look again when the write is over (code `cameraBusy`).

### CalibrationSource

```swift
public enum CalibrationSource: Sendable, Equatable, Hashable {
    case name
    case flash
    case web
    case frames
    case cache
}
```

Where a camera's calibration came from (Python: CameraInfo.calibration_source).

- `name`: The word in the camera's USB name (schemes 5 and 8).
- `flash`: The camera's flash record (schemes 51, 81, 30, ...).
- `web`: The web copy, by serial and calibration number.
- `frames`: The camera's first pictures (a Varius from firmware 8 on, a Varius V from 7 on, a Clarity from 2 on, a Minima from 5 on).
- `cache`: This computer's copy of a calibration the first pictures or the web gave before (`Settings/calibrationCache`).

### CameraStatus

```swift
public struct CameraStatus: Sendable
```

One attached camera and what it can be used for (Python: CameraStatus).

#### CameraStatus.serial *(property)*

```swift
public let serial: String
```

"" for a unit that shows none.

#### CameraStatus.name *(property)*

```swift
public let name: String
```

"DEPZ Varius"; "" when it names none.

#### CameraStatus.state *(property)*

```swift
public let state: CameraState
```

What it can be used for.

#### CameraStatus.code *(property)*

```swift
public let code: ErrorCode?
```

nil for a usable camera, else why not.

#### CameraStatus.camera *(property)*

```swift
public let camera: CameraInfo?
```

The resolved camera, when usable.

### CaptureMode

```swift
public struct CaptureMode: Sendable, Equatable
```

One capture mode the SDK offers (Python: CaptureMode with its ModeGeometry).

#### CaptureMode.slug *(property)*

```swift
public let slug: String
```

"640x360@30/MJPG/stereo": a stable key.

#### CaptureMode.width *(property)*

```swift
public let width: Int32
```

The raw frame (side by side for stereo).

#### CaptureMode.height *(property)*

```swift
public let height: Int32
```

The raw frame, px.

#### CaptureMode.eyeWidth *(property)*

```swift
public let eyeWidth: Int32
```

One eye, px.

#### CaptureMode.eyeHeight *(property)*

```swift
public let eyeHeight: Int32
```

One eye, px.

#### CaptureMode.fps *(property)*

```swift
public let fps: Double
```

The rate asked for, not the rate delivered.

#### CaptureMode.fourcc *(property)*

```swift
public let fourcc: String
```

"MJPG", "YUYV".

#### CaptureMode.stereo *(property)*

```swift
public let stereo: Bool
```

Two eyes side by side.

#### CaptureMode.isDefault *(property)*

```swift
public let isDefault: Bool
```

The camera's default mode.

#### CaptureMode.scaleX *(property)*

```swift
public let scaleX: Double
```

Sensor pixels per frame pixel.

#### CaptureMode.scaleY *(property)*

```swift
public let scaleY: Double
```

Sensor rows per frame row.

#### CaptureMode.cropX *(property)*

```swift
public let cropX: Double
```

The part shown, in sensor pixels.

#### CaptureMode.cropY *(property)*

```swift
public let cropY: Double
```

The first sensor row shown.

#### CaptureMode.eye *(property)*

```swift
public let eye: String
```

A single-eye mode of a two-eye camera: "left", "right"; "" otherwise.

#### CaptureMode.kind *(property)*

```swift
public let kind: String
```

"native", "scale" (a removed mode's "anisotropic", "crop", "crop_anisotropic").

#### CaptureMode.mono *(property)*

```swift
public var mono: Bool { get }
```

A single-eye (mono) mode.

### CameraInfo

```swift
public final class CameraInfo: @unchecked Sendable, CustomStringConvertible
```

A resolved camera: identity, capture modes, calibration. A value: holds no device open (Python: CameraInfo).

#### CameraInfo.serial *(property)*

```swift
public var serial: String { get }
```

The bare serial ("VRX6L1PSJ4"): the camera's identity.

#### CameraInfo.name *(property)*

```swift
public var name: String { get }
```

The camera's USB name.

#### CameraInfo.cameraFamily *(property)*

```swift
public var cameraFamily: String { get }
```

"varius", "minima", "clarity", "odin", "odin_mini".

#### CameraInfo.eyeRotationsDeg *(property)*

```swift
public var eyeRotationsDeg: [Int32] { get }
```

The left and the right eye's turn: 0, 90, -90 (a Varius V: the SDK turns its eyes), by the camera's model and its firmware.

#### CameraInfo.eyesSwapped *(property)*

```swift
public var eyesSwapped: Bool { get }
```

The camera sends its left eye in the right half of the frame (the Ultra Short Varius V).

#### CameraInfo.isStereo *(property)*

```swift
public var isStereo: Bool { get }
```

Two eyes.

#### CameraInfo.firmware *(property)*

```swift
public var firmware: Int32? { get }
```

F of the name's "<serial>-<F>-<N>-<V>"; nil when not known.

#### CameraInfo.calibrationNumber *(property)*

```swift
public var calibrationNumber: Int32? { get }
```

N: 1 the factory's, then counting up; nil when not known.

#### CameraInfo.calibrationScheme *(property)*

```swift
public var calibrationScheme: Int32? { get }
```

V: 5, 8, 51, 81, ...; nil when not known.

#### CameraInfo.calibrationCrc *(property)*

```swift
public var calibrationCrc: String? { get }
```

The calibration record's CRC as read, 4 hexadecimal digits in lower case; nil when not known (Python: CameraInfo.calibration_crc).

#### CameraInfo.calibrationSource *(property)*

```swift
public var calibrationSource: CalibrationSource? { get }
```

Where the calibration came from; nil when not known (Python: CameraInfo.calibration_source).

#### CameraInfo.modes

```swift
public func modes() throws(DepzError) -> [CaptureMode]
```

The capture modes the SDK offers.

#### CameraInfo.mode

```swift
public func mode() throws(DepzError) -> CaptureMode?
```

The default capture mode.

#### CameraInfo.baseCalibration

```swift
public func baseCalibration() throws(DepzError) -> Calibration
```

The camera's base calibration (Python: CameraInfo.base_calibration).

#### CameraInfo.description *(property)*

```swift
public var description: String { get }
```

A short text for logs (what `print` shows).

### scanCameras

```swift
public func scanCameras(web: Bool = true) throws(DepzError) -> [CameraStatus]
```

Every attached DEPZ camera, usable or not, with why not (Python: scan_cameras). web false: no network for this call, the calibration from the camera alone (Python: web=False).

### AttachedCamera

```swift
public struct AttachedCamera: Sendable, Equatable
```

One attached DEPZ camera as the system lists it, found without opening or reading it (Python: AttachedCamera).

#### AttachedCamera.name *(property)*

```swift
public let name: String
```

As its USB descriptor gives it ("DEPZ Minima"); "" none.

#### AttachedCamera.serial *(property)*

```swift
public let serial: String
```

As its USB descriptor gives it; "" none.

#### AttachedCamera.device *(property)*

```swift
public let device: String
```

The system's name of its capture device, for people (Linux /dev/videoN; Windows the DirectShow name; macOS the AVFoundation index).

#### AttachedCamera.osId *(property)*

```swift
public let osId: String
```

The system's id of it.

#### AttachedCamera.accessible *(property)*

```swift
public let accessible: Bool?
```

Linux: whether this user may open it; nil where the system does not tell without opening.

#### AttachedCamera.link *(property)*

```swift
public var link: CameraLink { get }
```

The way its pictures come.

### listCameras

```swift
public func listCameras() throws(DepzError) -> [AttachedCamera]
```

The attached DEPZ cameras as the system lists them, WITHOUT opening or reading any (no flash, no web): enumeration and USB descriptors alone; whether the SDK can use one is `scanCameras()`'s answer. A system the library cannot list yet gives an empty list (Python: system_info(list_cameras=True).cameras).

### findCamera

```swift
public func findCamera(_ serial: String? = nil, web: Bool = true) throws(DepzError) -> CameraInfo
```

The attached camera with this serial (letter case ignored); nil: the first usable one. None found: `camera_not_found` (Python: find_camera).

### cameraCalibration

```swift
public func cameraCalibration(serial: String? = nil, corrected: Bool = true) throws(DepzError) -> Calibration
```

The calibration of the attached camera with this serial (nil: the first usable one), without starting a pipeline. `corrected` (the default): the base calibration with the camera's stored correction in force - the calibration a pipeline started on the camera rectifies with before its first measurement; no stored correction (see `storedCorrection`) is no error: the base calibration. `corrected` false: the base calibration. Only reads. Errors: `findCamera`'s (Python: camera_calibration).

### storedCorrection

```swift
public func storedCorrection(serial: String? = nil) throws(DepzError) -> Correction?
```

The correction stored for the attached camera with this serial (nil: the first usable one), without a pipeline: the correction (radians) a started pipeline puts in force, or nil. Read as a pipeline reads it: the camera's storage controls, the web copy only when they hold no valid correction for this base. nil ("no correction"): never written, a stored zero (what `clearCorrection` and a reset store), nothing valid in the camera nor on the web, a correction too large to be real; also a camera that keeps none (mono, a lens model without recalibration, usbfs, the correction store off). Only reads. Errors: `findCamera`'s (Python: stored_correction).

### clearCorrection

```swift
public func clearCorrection(serial: String? = nil) throws(DepzError)
```

Erases the correction stored for the attached camera with this serial (nil: the first usable one), without a pipeline: stores "no correction" exactly as a reset of recalibration stores it (the camera's storage controls during a short stream of its own, and its web copy, waited for a few seconds). A camera that holds none is cleared all the same. Errors: `findCamera`'s; `camera_busy`; `unavailable` where nothing can be stored (details reason "mono", "lens_model", "no_store", "no_place"); `io_error` when the camera did not take the write (Python: clear_correction).

### CameraModel

```swift
public struct CameraModel: Sendable, Equatable
```

One camera model of the product catalog (Python: CameraModel).

#### CameraModel.id *(property)*

```swift
public let id: String
```

The catalog's variant id: "v_BC6C".

#### CameraModel.sku *(property)*

```swift
public let sku: String
```

The sku of today.

#### CameraModel.formerSkus *(property)*

```swift
public let formerSkus: [String]
```

The skus it had before.

#### CameraModel.serialPrefix *(property)*

```swift
public let serialPrefix: String
```

A valid serial is this prefix and exactly 8 of A-Z 0-9.

#### CameraModel.cameraFamily *(property)*

```swift
public let cameraFamily: String
```

"varius", "minima", "clarity", "odin", "odin_mini".

#### CameraModel.firmwareImage *(property)*

```swift
public let firmwareImage: String
```

The family's firmware image (a Varius V: "varius").

#### CameraModel.usbPid *(property)*

```swift
public let usbPid: String
```

4 lower-case hex digits.

#### CameraModel.eyeRotationsDeg *(property)*

```swift
public let eyeRotationsDeg: [Int32]
```

The left and the right eye's turn: 0, 90, -90 (a Varius V), both 0 or both turned; of sensors that send the picture as they are mounted. A firmware can turn one of them: a camera's own are its info's.

#### CameraModel.eyesSwapped *(property)*

```swift
public let eyesSwapped: Bool
```

The left eye arrives in the right half of the frame (the Ultra Short Varius V).

#### CameraModel.mono *(property)*

```swift
public let mono: Bool
```

One eye.

#### CameraModel.lensClass *(property)*

```swift
public let lensClass: String
```

"narrow" ... "panoptic".

#### CameraModel.baselineM *(property)*

```swift
public let baselineM: Double
```

NaN: mono, or none in the catalog.

#### CameraModel.name *(property)*

```swift
public let name: String
```

The catalog's full model name.

#### CameraModel.shortName *(property)*

```swift
public let shortName: String
```

The name without kind words and version.

### cameraModel

```swift
public func cameraModel(ofSerial serial: String) throws(DepzError) -> CameraModel?
public func cameraModel(ofPid pid: String) throws(DepzError) -> CameraModel?
public func cameraModel(ofSku sku: String) throws(DepzError) -> CameraModel?
```

The model a valid serial names; nil for a serial that is not valid (Python: camera_model_of_serial).

The model of a USB product id, 4 hex digits in any case (Python: camera_model_of_pid).

The model of a catalog sku, of today or a former one (Python: camera_model_of_sku).

### cameraFamilyMode

```swift
public func cameraFamilyMode(_ cameraFamily: String, _ slug: String) throws(DepzError) -> CaptureMode
```

A camera family's mode by its slug (Python: CameraSpec.get_mode). One the firmware advertises that the SDK does not offer: `mode_not_offered`; a slug or family there is none of: `not_found`.

### cameraFamilyModes

```swift
public func cameraFamilyModes(_ cameraFamily: String) throws(DepzError) -> [CaptureMode]
```

A camera family's offered capture modes, without a camera (Python: camera_family_modes).

## Calibrations

### Calibration

```swift
public final class Calibration: @unchecked Sendable, CustomStringConvertible
```

A camera's calibration (its base, the one in force, or one read from its JSON). A change (another size, a control) makes a new one. Immutable, so it may be shared between threads.

#### Calibration.fromJSON

```swift
public static func fromJSON(_ json: String) throws(DepzError) -> Calibration
```

A calibration from the SDK calibration JSON (contracts/calibration/sdk_json.md); text that is not one: `calibration_malformed` (Python: Calibration.from_json).

#### Calibration.toJSON

```swift
public func toJSON() throws(DepzError) -> String
```

The SDK calibration JSON (Python: Calibration.to_json).

#### Calibration.rescaled

```swift
public func rescaled(width: Int32, height: Int32) throws(DepzError) -> Calibration
```

The same calibration for eyes of width x height, the same aspect ratio (Python: Calibration.rescaled); another aspect ratio: `invalid_argument`.

#### Calibration.settingControl

```swift
public func settingControl(_ name: String, to value: Double) throws(DepzError) -> Calibration
public func settingControl(_ name: String, to value: String) throws(DepzError) -> Calibration
```

A new calibration with one control set, coerced as the reference's control_set (Python: Calibration.control_set; this one is not changed). An unknown control: `not_found`.

The same for a control given as text (an enum of words; a number given as text is read as a number, a text that is no number for a number: `invalid_argument`).

#### Calibration.isStereo *(property)*

```swift
public var isStereo: Bool { get }
```

Two eyes (else one).

#### Calibration.baselineM *(property)*

```swift
public var baselineM: Double { get }
```

0 for a mono calibration.

#### Calibration.imageSize *(property)*

```swift
public var imageSize: (width: Int32, height: Int32) { get }
```

The eye size the calibration is for (width, height).

#### Calibration.lensModel *(property)*

```swift
public var lensModel: String { get }
```

"opencv5", "opencv8", "kb4", "eucm", "splined" (contracts/calibration/lens_models.json).

#### Calibration.focalNativePx *(property)*

```swift
public var focalNativePx: Double { get }
```

The rectified focal length at the image size, px (a wide-angle model: the lens's px per radian on its axis).

#### Calibration.focalCanvasPx *(property)*

```swift
public var focalCanvasPx: Double { get }
```

The canvas's focal length; NaN without a canvas.

#### Calibration.rangeFactorM *(property)*

```swift
public var rangeFactorM: Double? { get }
```

focal x baseline / image width, metres (Python: range_factor_m()): the number that turns a stereo model's disparity limits into distances at any frame size (depth = rangeFactorM x frame width / disparity), with the rectified focal length as this calibration is set; nil for a mono calibration or one without a usable geometry.

#### Calibration.rangeFactorM

```swift
public func rangeFactorM(rectifyAlpha: Double) throws(DepzError) -> Double?
```

The factor a pipeline rectifying with rectifyAlpha will have (-1: automatic; Python: range_factor_m(rectify_alpha)); this calibration is not changed. nil as `rangeFactorM`.

#### Calibration.description *(property)*

```swift
public var description: String { get }
```

A short text for logs (what `print` shows).

#### Calibration.controls

```swift
public func controls() throws(DepzError) -> [Control]
```

Its controls (rectify_alpha, canvas_fit_mode, ...; Python: Calibration.controls).

#### Calibration.withCanvas

```swift
public func withCanvas(width canvasWidth: Int32, height canvasHeight: Int32, eyeSize: (width: Int32, height: Int32)? = nil, roi: InferenceRoi? = nil, rightShiftPx: Int32 = 0, eye: Eye? = nil, view: ViewRequest? = nil) throws(DepzError) -> Calibration
```

A new calibration ready to rectify onto a canvas of canvasWidth x canvasHeight (Python: the canvas of a pipeline): eyeSize one eye as the camera delivers it (nil: the calibration's image size), roi a region of the rectified frame (nil: all of it; a pinhole canvas only), rightShiftPx the right eye's window this far to the left, eye the eye depth and points are in (nil: left). A canvas not above 0, a region outside the frame or larger than the canvas, a region on a wide-angle calibration's view window, the right eye of a mono calibration, eye sizes of another aspect ratio: `invalid_argument`. view is a wide-angle calibration's view window (the pipeline's "view" scope; nil: the whole field straight ahead; a pinhole calibration ignores it; `view()` gives the solved one), a projection the camera does not take (a sphere on a mono one, stereographic on a stereo pair): `invalid_argument`.

#### Calibration.canvasLayout

```swift
public func canvasLayout() throws(DepzError) -> CanvasLayout
```

Where the rectified eye sits in the canvas (Python: CanvasLayout); a calibration without a canvas: `invalid_state`.

#### Calibration.eyeRectification

```swift
public func eyeRectification(_ eye: Eye? = nil) throws(DepzError) -> EyeRectification
```

A pinhole eye's camera matrix, distortion, rectifying rotation and projection, as OpenCV names them (nil: the left eye; Python: Calibration.eye_rectification). A wide-angle lens has no pinhole model of its raw eye: `unavailable`, whichever eye is named; an eye that is neither, the right eye of a mono calibration: `invalid_argument`.

#### Calibration.canvasProjection

```swift
public func canvasProjection(_ eye: Eye? = nil) throws(DepzError) -> [Double]
```

The 3 x 4 projection (row major) of an eye on a pinhole canvas (nil: the canvas's eye). A view window has none: `unavailable`; without a canvas: `invalid_state`.

#### Calibration.canvasMap

```swift
public func canvasMap(_ eye: Eye? = nil) throws(DepzError) -> CanvasMap
```

The canvas's remap of an eye (nil: left); without a canvas: `invalid_state`.

#### Calibration.rectify

```swift
public func rectify(_ bgr: [UInt8], width: Int32, height: Int32, eye: Eye? = nil) throws(DepzError) -> [UInt8]
```

A raw eye (BGR8, rows packed, width x height) rectified onto the canvas (nil eye: left): OpenCV's remap, bilinear, with the canvas's border; the canvas's BGR8 picture, rows packed. Bytes that are not such a picture: `invalid_argument`; without a canvas: `invalid_state`.

#### Calibration.disparityToDepth

```swift
public func disparityToDepth(_ disparity: [Float], width: Int32, height: Int32) throws(DepzError) -> [Float]
```

Disparity on the canvas (canvas px, width x height, row by row) to depth in metres: z = f * B / d on a pinhole canvas, on a view window its depth kind (z on a plane, else the range); 0 where d <= 0.1 px (Python: Calibration.disparity_to_depth). A mono calibration: `unavailable`.

#### Calibration.depthToPointCloud

```swift
public func depthToPointCloud(_ depth: [Float], width: Int32, height: Int32) throws(DepzError) -> [Float]
```

Depth (m, width x height) to points (x, y, z per pixel, row by row) in the rectified frame of the canvas eye; a map of the canvas's valid size is its valid region (Python: Calibration.depth_to_point_cloud). A pinhole canvas not made yet: `invalid_state`.

#### Calibration.view

```swift
public func view() throws(DepzError) -> ViewGeometry?
```

The view window of a wide-angle calibration's canvas (`withCanvas(width:height:eyeSize:roi:rightShiftPx:eye:view:)`; fisheye, EUCM, splined); nil on a pinhole calibration. Without a canvas: `invalid_state`.

#### Calibration.viewCoverage

```swift
public func viewCoverage(hFovDeg: Double, width: Int32, height: Int32, azimuthDeg: Double = 0, elevationDeg: Double = 0) throws(DepzError) -> Double?
```

The coverage (0 to 1) of the view window that is `hFovDeg` degrees across through its centre (at `azimuthDeg` / `elevationDeg`) on a canvas of `width` x `height`: the largest window not wider, in the default projection; 1 when even the lens's whole field is not wider. nil on a pinhole calibration. Needs no canvas. An angle that is not a positive number or a canvas of no pixels: `invalid_argument` (Python: Calibration.view_coverage).

#### Calibration.viewDirectionOfRaw

```swift
public func viewDirectionOfRaw(x: Double, y: Double, eye: Eye? = nil) throws(DepzError)
```

`(azimuthDeg, elevationDeg)` of the view window pointed at what the raw pixel (`x`, `y`) of `eye` (nil: left) sees: the inverse of the lens model; both NaN where it sees nothing. nil on a pinhole calibration. Needs no canvas. A coordinate that is not finite or the right eye of a mono calibration: `invalid_argument` (Python: Calibration.view_direction_of_raw).

## Controls (settings by name)

### ControlType

```swift
public enum ControlType: Sendable, Equatable, Hashable {
    case int
    case float
    case bool
    case enumeration
}
```

What a control holds (Python: Control.type).

- `enumeration`: One of its members (`Control/members`).

### ControlValue

```swift
public enum ControlValue: Sendable, Equatable, CustomStringConvertible {
    case number(Double)
    case text(String)
}
```

A control's value: a number (int, float, bool as 0 / 1, a numeric enum) or a text (an enum of words).

#### ControlValue.description *(property)*

```swift
public var description: String { get }
```

A short text for logs (what `print` shows).

### EnumMember

```swift
public struct EnumMember: Sendable, Equatable
```

One member of an enum control.

#### EnumMember.value *(property)*

```swift
public let value: ControlValue
```

The value a program sets.

#### EnumMember.label *(property)*

```swift
public let label: String
```

Its name for people.

#### EnumMember.init *(initializer)*

```swift
public init(value: ControlValue, label: String)
```

### Control

```swift
public struct Control: Sendable, Equatable
```

A control: its description and current value (Python: Control).

#### Control.name *(property)*

```swift
public let name: String
```

The identifier within its owner.

#### Control.label *(property)*

```swift
public let label: String
```

Its name for people.

#### Control.unit *(property)*

```swift
public let unit: String
```

"px", "m", "%"; "" unitless.

#### Control.type *(property)*

```swift
public let type: ControlType
```

What it holds.

#### Control.min *(property)*

```swift
public let min: Double?
```

nil when not bounded or not stepped.

#### Control.max *(property)*

```swift
public let max: Double?
```

nil when not bounded.

#### Control.step *(property)*

```swift
public let step: Double?
```

nil when not stepped.

#### Control.value *(property)*

```swift
public let value: ControlValue?
```

nil: unknown (a camera control that could not be read, a description without a camera).

#### Control.defaultValue *(property)*

```swift
public let defaultValue: ControlValue?
```

nil: no default.

#### Control.members *(property)*

```swift
public let members: [EnumMember]
```

An enum control's members.

#### Control.writable *(property)*

```swift
public let writable: Bool
```

It may be set.

#### Control.autoCompanion *(property)*

```swift
public let autoCompanion: String?
```

The automatic switch that gates it; nil none.

#### Control.updatableByAuto *(property)*

```swift
public let updatableByAuto: Bool
```

Its value moves while that switch is on.

#### Control.init *(initializer)*

```swift
public init(name: String, label: String = "", unit: String = "", type: ControlType, min: Double? = nil, max: Double? = nil, step: Double? = nil, value: ControlValue?, defaultValue: ControlValue? = nil, members: [EnumMember] = [], writable: Bool = true)
```

A control's declaration, for a program's own model or stage (`DepthInferenceBase/controls`, `OwnStage/controls`): the library coerces a value set to a model's range, step and members first; a stage gets it as given.

### ControlScope

```swift
public enum ControlScope: Sendable, Equatable, Hashable, CustomStringConvertible {
    case pipeline
    case calibration
    case view
    case camera
    case inference
    case filter(String)
    case stage(String)
}
```

The controls one owner of a pipeline has (Python: the scope of pipeline.controls(scope)).

- `view`: A wide-angle calibration's view window (coverage, azimuth_deg, elevation_deg, projection).
- `inference`: The depth stage's model.
- `filter`: A filter of the depth stage, by its slug.
- `stage`: A program's own stage, by its name.

#### ControlScope.init *(initializer)*

```swift
public init(_ name: String) throws(DepzError)
```

A scope by its name: "pipeline", "calibration", "view", "camera", "inference", "filter:<slug>", "stage:<name>"; another: `not_found`.

#### ControlScope.description *(property)*

```swift
public var description: String { get }
```

A short text for logs (what `print` shows).

### exposureLowNoise

```swift
public let exposureLowNoise: KeyValuePairs<String, ControlValue>
```

Automatic exposure for the cleanest picture, the defaults: exposure first, as long as the frame allows, then gain: `pipeline.controls(.camera).setMany(exposureLowNoise)` (Python: EXPOSURE_LOW_NOISE).

### exposureLowBlur

```swift
public let exposureLowBlur: KeyValuePairs<String, ControlValue>
```

Automatic exposure for motion (SLAM, robots, a camera in the hand): gain first, and no exposure longer than one half period of the mains. It only sets these values: change any of them afterwards. Where the camera runs its own automatic, `setMany` returns the limits' names as not applied (Python: EXPOSURE_LOW_BLUR).

### exposureLowLight

```swift
public let exposureLowLight: KeyValuePairs<String, ControlValue>
```

Automatic exposure for dark rooms and a camera that stands still: as `exposureLowNoise`, with the longest exposure the camera has, longer than a frame: in the dark fewer frames per second (Python: EXPOSURE_LOW_LIGHT).

### ControlSet

```swift
public struct ControlSet
```

The controls of one scope of a pipeline (Python: ControlSet): read, and set by name.

#### ControlSet.scope *(property)*

```swift
public let scope: ControlScope
```

Whose controls these are.

#### ControlSet.all

```swift
public func all() throws(DepzError) -> [Control]
```

Every control of the scope, in its order.

#### ControlSet.get

```swift
public func get(_ name: String) throws(DepzError) -> Control
```

One control by its name; an unknown one: `not_found`.

#### ControlSet.set

```swift
public func set(_ name: String, _ value: ControlValue) throws(DepzError)
```

Sets a control (Python: control_set): a number, or a text for an enum of words.

#### ControlSet.setMany

```swift
public func setMany(_ values: [(name: String, value: ControlValue)]) throws(DepzError) -> [String]
public func setMany(_ values: KeyValuePairs<String, ControlValue>) throws(DepzError) -> [String]
```

Sets several controls, in the order given (Python: set_many); returns the names not applied (unknown, refused, a bad value), empty when all were. The model's, a filter's and the rectification's are applied in one step of a running pipeline: no frame shows some of them changed and the others not. The camera's go in the order a camera needs (the automatic switches first, then the camera's own order, unknown names last); one that already reads the value asked for is not written again.

`setMany(_:)` of a literal: `set.setMany(["mode": .number(2), "block_size": .number(7)])`.

#### ControlSet.reset

```swift
public func reset() throws(DepzError) -> [String]
```

Every control of the scope back to its default (Python: reset); the names not applied, empty when all were.

### cameraFamilyControls

```swift
public func cameraFamilyControls(_ cameraFamily: String) throws(DepzError) -> [Control]
```

A camera family's controls, without a camera (values unknown; Python: the family's controls).

## Settings and entry points

### RecalibrationMode

```swift
public enum RecalibrationMode: Sendable, Equatable, Hashable {
    case off
    case manual
    case continuous
}
```

What recalibration does while the pipeline runs (Python: RecalibrationMode).

- `off`: Keeps the stored correction in force and does not change it; only watches (status misalignment, every few seconds).
- `manual`: Measures; corrects only on a trigger.
- `continuous`: Measures and corrects by itself.

### LinuxBackend

```swift
public enum LinuxBackend: String, Sendable, Equatable, Hashable, CaseIterable {
    case v4l2
    case usbfs
}
```

How the SDK reaches cameras on Linux (`Settings/linuxBackend`; other systems ignore it) (Python: Settings.linux_backend).

- `v4l2`: The uvcvideo driver's video nodes (the default).
- `usbfs`: The USB device itself (/dev/bus/usb) with the SDK's own UVC code; read only: nothing is written into a camera, no stored correction is read or written.

### Settings

```swift
public struct Settings: Sendable, Equatable
```

The SDK's settings (contracts/settings.json). Put in force by `configure(_:)`.

#### Settings.cacheDir *(property)*

```swift
public var cacheDir: String?
```

Root folder of the models and the engines' caches; nil: the platform's cache folder.

#### Settings.dataDir *(property)*

```swift
public var dataDir: String?
```

Root folder of what this device keeps of the cameras: calibrations (calibrations/) and corrections (corrections/), which may exist nowhere else. Emptying the cache folder does not delete it; nil: the platform's data folder (Library/Application Support/depz).

#### Settings.calibrationWeb *(property)*

```swift
public var calibrationWeb: Bool
```

Use the calibration website: read a camera's calibration and correction there when the camera itself does not give them, and send it a copy of a new correction. false: nothing is read from it or sent to it (DEPZ_CALIBRATION_WEB).

#### Settings.calibrationWebURL *(property)*

```swift
public var calibrationWebURL: String
```

Address of the calibration website, http or https; empty or no such address makes every call that needs the settings throw `invalid_argument`, also while the website is off (DEPZ_CALIBRATION_WEB_URL).

#### Settings.calibrationWebTimeout *(property)*

```swift
public var calibrationWebTimeout: Double
```

Seconds one request to the website may take, all of it: name lookup, connection, answer; also what one look at the attached cameras waits for the website in all. Above 0 (DEPZ_CALIBRATION_WEB_TIMEOUT_S).

#### Settings.calibrationCache *(property)*

```swift
public var calibrationCache: Bool
```

Keep a calibration that came from the camera's first pictures or the website on this device (data folder, calibrations/) and read it there while the camera's name says it is the same one (DEPZ_CALIBRATION_CACHE).

#### Settings.correctionLocalCopy *(property)*

```swift
public var correctionLocalCopy: Bool
```

Keep the camera's correction on this device too (data folder, corrections/) and read it there when the camera holds none (DEPZ_CORRECTION_LOCAL_COPY).

#### Settings.correctionStore *(property)*

```swift
public var correctionStore: Bool
```

Read and write the calibration correction in the camera.

#### Settings.recalibration *(property)*

```swift
public var recalibration: RecalibrationMode?
```

The recalibration mode of a pipeline given no recalibration config; nil: continuous for a live camera, off for a recording.

#### Settings.recalibrationHeldTerms *(property)*

```swift
public var recalibrationHeldTerms: UInt32
```

DEPZ_TERM_* bits auto-recalibration may not change (0: none held).

#### Settings.linuxBackend *(property)*

```swift
public var linuxBackend: LinuxBackend
```

How the SDK reaches cameras on Linux (DEPZ_LINUX_BACKEND; other systems ignore it).

#### Settings.cameraClock *(property)*

```swift
public var cameraClock: Bool?
```

Time a live camera's frames by its own clock (`FrameTiming/timeSource` "device_clock"); false: every frame by its arrival, with a larger uncertainty; nil: on on Linux; on macOS, where the clock is read by command, for a Clarity only: about 80 % of its frames have the camera's time, the others say "arrival" (DEPZ_CAMERA_CLOCK).

#### Settings.progress *(property)*

```swift
public var progress: ProgressMode
```

How the SDK's own progress line is shown (DEPZ_PROGRESS).

#### Settings.init *(initializer)*

```swift
public init(cacheDir: String? = nil, dataDir: String? = nil, calibrationWeb: Bool = true, calibrationWebURL: String = "https://depz.ai", calibrationWebTimeout: Double = 2.0, calibrationCache: Bool = true, correctionLocalCopy: Bool = true, correctionStore: Bool = true, recalibration: RecalibrationMode? = nil, recalibrationHeldTerms: UInt32 = 0, linuxBackend: LinuxBackend = .v4l2, cameraClock: Bool? = nil, progress: ProgressMode = .auto)
```

Settings; every argument has the SDK's default.

#### Settings.fromEnv

```swift
public static func fromEnv() throws(DepzError) -> Settings
```

The defaults with the DEPZ_* variables of the environment applied (depz_config_from_env).

### InferenceSettings

```swift
public struct InferenceSettings: Sendable, Equatable
```

The inference library's settings (contracts/settings.json "inference_settings"; Python: depz_camera_sdk_inference.InferenceSettings). Put in force by `configureInference(_:)`.

#### InferenceSettings.tensorrtOptLevel *(property)*

```swift
public var tensorrtOptLevel: Int32
```

TensorRT's builder optimisation level, 0...5.

#### InferenceSettings.modelIndex *(property)*

```swift
public var modelIndex: String?
```

A mirror of the model files: a base URL (https://, file://) serving each at <base>/<registry slug>, asked instead of the depz.ai resolver; nil: the resolver.

#### InferenceSettings.engineIndex *(property)*

```swift
public var engineIndex: String?
```

A mirror of the engine packs' files for `installEngines(_:progress:options:)` (a base URL https://, http://, file://, or a folder serving each pinned file by its name; the options' `EngineInstallOptions/indexMirror` wins); nil: the manifest's URLs. The files are checked by the same sizes and hashes (Python: engine_index, DEPZ_ENGINE_INDEX).

#### InferenceSettings.init *(initializer)*

```swift
public init(tensorrtOptLevel: Int32 = 1, modelIndex: String? = nil, engineIndex: String? = nil)
```

Settings; every argument has the SDK's default.

#### InferenceSettings.fromEnv

```swift
public static func fromEnv() throws(DepzError) -> InferenceSettings
```

The defaults with the DEPZ_* variables of the environment applied (depz_inference_config_from_env).

### configure

```swift
public func configure(_ settings: Settings)
```

Puts the settings in force for what is made from now on (Python: configure). What was made before keeps the context it was made with. A value the SDK refuses (an empty `Settings/calibrationWebURL`, a time that is not above 0): the calls that need the settings throw `invalid_argument` until the next configure.

### currentSettings

```swift
public func currentSettings() -> Settings
```

The settings in force (Python: current_settings). A DEPZ_* variable the SDK cannot read: the defaults, and every call that needs the settings throws `invalid_argument` until `configure(_:)`.

### configureInference

```swift
public func configureInference(_ settings: InferenceSettings)
```

Puts the inference settings in force for the models built from now on (Python: configure_inference). A model built before keeps the ones it was built with.

### currentInferenceSettings

```swift
public func currentInferenceSettings() -> InferenceSettings
```

The inference settings in force (Python: current_inference_settings).

### version

```swift
public func version() -> String
```

The native library's version (semver).

### apiVersion

```swift
public let apiVersion: Int32
```

The C ABI version this binding was built for.

### hostClockNs

```swift
public func hostClockNs() -> Int64
```

The host clock frame times are on, ns (Python: host_clock_ns).

### hostClockDomain

```swift
public let hostClockDomain
public let hostClockDomain
public let hostClockDomain
```

### cacheDir

```swift
public func cacheDir() throws(DepzError) -> String
```

The SDK's cache root (Python: get_cache_dir).

## Errors

### DepzError

```swift
public struct DepzError: Error, Sendable, Equatable, CustomStringConvertible
```

The one error of the SDK: switch on `code`.

#### DepzError.code *(property)*

```swift
public let code: ErrorCode
```

The stable code (contracts/errors.json).

#### DepzError.message *(property)*

```swift
public let message: String
```

A short English line for logs; it may name the command or setting that fixes it, never a secret. A product's UI words its own text from the code and details. Given empty: the code's meaning.

#### DepzError.details *(property)*

```swift
public let details: [String: JSONValue]
```

What the code needs said (a serial, a path, ...); empty when nothing.

#### DepzError.init *(initializer)*

```swift
public init(_ code: ErrorCode, _ message: String = "", details: [String: JSONValue] = [:])
```

An error with a message (empty: the code's meaning, as the reference) and details.

#### DepzError.detailsJSON *(property)*

```swift
public var detailsJSON: String { get }
```

The details as JSON object text (what the C ABI keeps).

#### DepzError.description *(property)*

```swift
public var description: String { get }
```

A short text for logs (what `print` shows).

### ErrorCode

```swift
public enum ErrorCode: Int32, Sendable, CaseIterable, CustomStringConvertible {
    case aborted = 1
    case downloadFailed = 2
    case legacyCamera = 3
    case invalidSerial = 4
    case unrecognisedCamera = 5
    case cameraNotFound = 6
    case cameraBusy = 7
    case cameraPermissionDenied = 8
    case noCalibration = 9
    case unsupportedScheme = 10
    case unknownCameraFamily = 11
    case usbBandwidth = 12
    case noFrames = 13
    case captureStopped = 14
    case recordingNeedsMigration = 15
    case recalibrationDeferred = 16
    case modelNeedsStereo = 17
    case recordingUnsupported = 18
    case modelNotOffered = 19
    case modeNotOffered = 20
    case calibrationMalformed = 21
    case calibrationWeb = 22
    case flashDevice = 23
    case firmwareImage = 24
    case flashAborted = 25
    case unavailable = 26
    case unsupportedPlatform = 27
    case invalidArgument = 28
    case notFound = 29
    case ioError = 30
    case timeout = 31
    case `internal` = 32
    case invalidState = 33
    case busy = 34
    case notImplemented = 35
    case unsupportedVersion = 36
    case endOfStream = 37
    case engineBuildFailed = 38
    case invalidData = 39
    case calibrationFailed = 40
    case engineWrongDevice = 41
    case engineDeviceLost = 42
    case engineStalled = 43
    case engineOutOfMemory = 44
}
```

A stable error code (contracts/errors.json). Its frozen value is the C status; `name` is its name ("camera_busy").

- `aborted`: an operation was cancelled on request (an inference aborted by stop); not a fault
- `downloadFailed`: a model download failed (network, HTTP status, truncated file, a slug the registry does not resolve, a file or archive whose size or SHA-256 is not the declared one)
- `legacyCamera`: the camera has old firmware (the legacy-v1 firmware, or a firmware number below the first its model is run with); it is used once its firmware is updated
- `invalidSerial`: the camera's serial is not a valid DEPZ serial (a catalog prefix + 8 characters), or its USB product id is not the one of the serial's variant
- `unrecognisedCamera`: the camera's name or USB serial number is not of the form a DEPZ camera has, and it is not old firmware either
- `cameraNotFound`: no DEPZ camera is attached, or none with the requested serial
- `cameraBusy`: the camera did not open after retries: another program holds it, or its USB connection is in a wedged state
- `cameraPermissionDenied`: the system refused this program access to the camera (Linux: no permission on its video device; Windows: camera access is off in the privacy settings)
- `noCalibration`: the camera has no calibration (number 0), or none of its sources gave one that can be read
- `unsupportedScheme`: the camera carries a calibration of a scheme this SDK cannot use
- `unknownCameraFamily`: the camera names a camera family this SDK does not know
- `usbBandwidth`: not enough USB bandwidth for this mode: too many cameras on this USB hub/controller, or the mode needs more than the port gives (not another program holding the camera)
- `noFrames`: a live source delivers no frames although its stream is open (reported while the pipeline runs; a camera is reopened once, then a blocking get raises it)
- `captureStopped`: the camera's stream stopped while capturing (the device went away or failed)
- `recordingNeedsMigration`: the recording is of schema 3: it is opened once it is migrated to schema 6
- `recalibrationDeferred`: the pipeline cannot take a calibration correction now; retried later
- `modelNeedsStereo`: a stereo depth model was asked for a source with one eye (a mono camera, a single-eye recording)
- `recordingUnsupported`: the file is a recording of a schema that is neither opened nor migrated (1, 2, 4, 5, or newer than the SDK), or no DEPZ recording (no schema tag)
- `modelNotOffered`: the model, or the model at this input size, is not offered on the engine (contracts/models/compat.json: never, a TensorRT precision it is not verified for, below the engine's minimum input or at its maximum, a size not built for the Rockchip NPU or measured there outside the tolerance); nothing was downloaded
- `modeNotOffered`: a capture mode the camera's firmware advertises but the SDK does not offer: its picture is a crop of the sensor's or squeezed unevenly, so the calibration does not map onto it (asked for, or a recording made in one)
- `calibrationMalformed`: a calibration string, record or correction does not follow the format
- `calibrationWeb`: the calibration web API did not answer as its contract says
- `flashDevice`: the camera to flash is missing, is not a camera the flasher knows, or does not answer as expected
- `firmwareImage`: the firmware image could not be built or fails a structural check (the camera was not written)
- `flashAborted`: a firmware flash, update or restore stopped; the exception's camera_state says what the camera runs now (unchanged, isp: recovery mode, flashed, partial, unknown)
- `unavailable`: the system does not offer what was asked (no controls, no serial, no engine)
- `unsupportedPlatform`: writing a camera's firmware or calibration is not available on this operating system; nothing was written
- `invalidArgument`: an argument has the wrong type or value, or names a choice that is not one of the allowed ones
- `notFound`: a file, camera, model, stage, control or other named thing does not exist
- `ioError`: the operating system refused an operation or a file could not be read or written
- `timeout`: an operation did not finish in time
- `internal`: anything else: a bug, or a failure without a more precise code
- `invalidState`: the object is not in a state that allows the call: a pipeline started twice or used after stop, a source read while a pipeline owns it, an operation on something closed
- `busy`: another job runs that holds what the call needs (a flash, an update, a calibration, an extension unit another program uses); try again when it ends
- `notImplemented`: the call is part of the interface but this build of the SDK does not carry it out yet (the native SDK while it is ported); not a fault of the arguments or of the system
- `unsupportedVersion`: the program and the SDK library do not agree on the interface: the program was built for a newer API version than the library has, or passed a struct whose struct_size is too small to read (the native C interface)
- `endOfStream`: a finite source (a recording that does not loop) has delivered its last frame: none follows until it is repositioned (a seek, a step) or opened again; not a fault. The reference says it without raising: grab() and the pipeline's get() give None with at_eof set, iterating the pipeline stops; the C interface returns this code there
- `engineBuildFailed`: an inference engine could not build or compile the model for this device (a TensorRT plan that this GPU, precision and TensorRT version cannot build). It is not a fault of the model file or of the arguments. details: model, precision, gpu, sm, cause (the engine's first error line), and suggestion when another engine is expected to work (tensorrt-fp32 after a failed fp16 build)
- `invalidData`: a file or record the call reads does not follow its format (a JSON file of the wrong shape, a lens-model file, settings read from a file); not an argument of the call and not a calibration string (calibration_malformed)
- `calibrationFailed`: a calibration or a correction could not be computed from what was given: too few usable board views, the cameras never see the board together, the solver found no start, a correction larger than a camera can drift; nothing was changed
- `engineWrongDevice`: an inference engine would run the model, or a part of it, on another device than its own: ONNX Runtime nodes assigned to the CPU under a GPU provider, a provider that did not take the model, OpenVINO compiled for another device, a DirectML software adapter, MNN another backend, an RKNN layer on the CPU (contracts/models/engines.json placement). Nothing runs. details: engine, device, actual (what the runtime reported), and for ONNX Runtime cpu_nodes and cpu_ops
- `engineDeviceLost`: the device under an inference engine failed during a run or while the engine was made (a DirectML device removed or reset, a CUDA error that leaves the context unusable, an Intel GPU reset under OpenVINO): the engine is dead, every later run of it fails the same, and nothing is re-created by the SDK; the program makes a new engine when it chooses to. details: engine, cause (the line of the runtime's text that says so, else its first line)
- `engineStalled`: an inference engine has not finished a run for much longer than its runs take: no result for PipelineConfig.engine_stall_after_s (default 30 s) or 20 times the measured time of a run, whichever is longer (a GPU driver hang, a device that stopped answering). The pipeline cancels the run once without waiting for it and ends its worker with this error in last_error (is_running false); the stuck run is left behind and no other engine is chosen; a new pipeline builds a new engine. details: stage, engine, seconds (how long the run has waited), limit_s. An engine that waits for its runtime itself (OpenVINO: start_async + wait_for) fails the run with this error after the same limit (floor 30 s), cancels it once on a thread of its own and stays failed: every later run of it fails the same (details: engine, device, model, seconds, limit_s)
- `engineOutOfMemory`: the device has too little free memory for the model at this input size: making the engine or a run of it failed for want of memory (contracts/models/engines.json placement.out_of_memory). No other engine or size is taken: choose a smaller input size or a lighter model, or free the device's memory. A run that failed so does not end the engine: a later run may succeed. details: engine, model, cause (the runtime's line that says so)

#### ErrorCode.name *(property)*

```swift
public var name: String { get }
```

The code's name as in errors.json ("camera_busy").

#### ErrorCode.meaning *(property)*

```swift
public var meaning: String { get }
```

What the code means (errors.json).

#### ErrorCode.init *(initializer)*

```swift
public init?(name: String)
```

The code of a name ("camera_busy"); nil for an unknown one.

#### ErrorCode.description *(property)*

```swift
public var description: String { get }
```

The code's name (what `print` shows).

## JSON values

### JSONValue

```swift
public enum JSONValue: Sendable, Equatable, CustomStringConvertible {
    case null
    case bool(Bool)
    case int(Int64)
    case double(Double)
    case string(String)
    case array([JSONValue])
    case object([String: JSONValue])
}
```

A JSON value.

- `int`: A number written without a fraction or an exponent that fits 64 bits.

#### JSONValue.parse

```swift
public static func parse(_ text: String) throws(DepzError) -> JSONValue
public static func parse(utf8 bytes: [UInt8]) throws(DepzError) -> JSONValue
```

The text read as JSON; text that is not: `invalid_data`.

The bytes (UTF-8) read as JSON; bytes that are not: `invalid_data`.

#### JSONValue.description *(property)*

```swift
public var description: String { get }
```

Strict JSON text (keys sorted; a non-finite number: null).

#### JSONValue.subscript

```swift
public subscript(key: String) -> JSONValue? { get }
public subscript(index: Int) -> JSONValue? { get }
```

An object's value at key; nil for another kind or no such key.

An array's element at index; nil for another kind or out of range.

#### JSONValue.stringValue *(property)*

```swift
public var stringValue: String? { get }
```

The string; nil for another kind.

#### JSONValue.intValue *(property)*

```swift
public var intValue: Int64? { get }
```

An integer, or a number written with a fraction that is a whole number.

#### JSONValue.doubleValue *(property)*

```swift
public var doubleValue: Double? { get }
```

The number; nil for another kind.

#### JSONValue.boolValue *(property)*

```swift
public var boolValue: Bool? { get }
```

The bool; nil for another kind.

#### JSONValue.arrayValue *(property)*

```swift
public var arrayValue: [JSONValue]? { get }
```

The array; nil for another kind.

#### JSONValue.objectValue *(property)*

```swift
public var objectValue: [String: JSONValue]? { get }
```

The object; nil for another kind.

#### JSONValue.isNull *(property)*

```swift
public var isNull: Bool { get }
```

JSON null.

## Attached

### CameraLink

```swift
public enum CameraLink: Sendable, Equatable, Hashable {
    case usbVideo
    case midi
}
```

The way a camera's pictures reach this device.

- `usbVideo`: The system's video capture of a USB camera (on an iPad: one with USB-C).
- `midi`: USB MIDI 2.0 (iPhone and iPad, a camera with the firmware for it): one mode, no permission needed.

### requestCameraAccess

```swift
public func requestCameraAccess() async -> Bool
```

Whether this app may use a USB camera; asks the person the first time. A camera of `CameraLink/midi` needs no permission. The app's Info.plist names the reason (NSCameraUsageDescription), or the system ends the app.

### cameraChanges

```swift
public func cameraChanges() -> AsyncStream<Void>
```

An element at once, then one whenever a camera came or went (looked for once a second, nothing is opened). Ends when the task that reads it is cancelled.

## Canvas

### CanvasMap

```swift
public struct CanvasMap: Sendable, Equatable
```

The canvas's remap of an eye in OpenCV's fixed point (CV_16SC2 + CV_16UC1): canvas pixel k (row by row) reads the raw eye at (xy[2k] + (index[k] & 31) / 32, xy[2k+1] + (index[k] >> 5) / 32); (-1, -1, 0) where the lens model does not cover it.

#### CanvasMap.xy *(property)*

```swift
public let xy: [Int16]
```

Two values per canvas pixel: the whole raw-eye column and row.

#### CanvasMap.index *(property)*

```swift
public let index: [UInt16]
```

One value per canvas pixel: the 1/32 fractions (x in bits 0-4, y in bits 5-9).

### EyeRectification

```swift
public struct EyeRectification: Sendable, Equatable
```

A pinhole eye as OpenCV names its calibration (Python: EyeRectification; C: depz_eye_rectification_t): the raw eye's camera matrix and distortion, the rectifying rotation, the rectified projection. The matrices are row major.

#### EyeRectification.k *(property)*

```swift
public let k: [Double]
```

The raw eye's 3 x 3 camera matrix (9 numbers).

#### EyeRectification.d *(property)*

```swift
public let d: [Double]
```

The raw eye's 8 distortion coefficients: k1 k2 p1 p2 k3 k4 k5 k6.

#### EyeRectification.r *(property)*

```swift
public let r: [Double]
```

The 3 x 3 rotation that rectifies the eye (9 numbers).

#### EyeRectification.p *(property)*

```swift
public let p: [Double]
```

The eye's 3 x 4 projection after rectification (12 numbers).

#### EyeRectification.width *(property)*

```swift
public let width: Int32
```

The raw eye's width, px.

#### EyeRectification.height *(property)*

```swift
public let height: Int32
```

The raw eye's height, px.

## Check

### CheckStatus

```swift
public enum CheckStatus: String, Sendable, CaseIterable {
    case ok
    case info
    case warn
    case fail
}
```

How one line of the self-check came out.

- `ok`: It is in order.
- `info`: A fact, neither good nor bad.
- `warn`: Something does not work or may not; the rest does.
- `fail`: The SDK cannot do its work here until this is repaired.

### CheckItem

```swift
public struct CheckItem: Sendable, Equatable
```

One line of the self-check.

#### CheckItem.id *(property)*

```swift
public let id: String
```

What was looked at: "engines", "cameras", "camera_access", "model_cache", "disk", ...

#### CheckItem.status *(property)*

```swift
public let status: CheckStatus
```

How it came out.

#### CheckItem.code *(property)*

```swift
public let code: String
```

Which case of it, for programs; "" when there is one only.

#### CheckItem.message *(property)*

```swift
public let message: String
```

A sentence for people.

#### CheckItem.fix *(property)*

```swift
public let fix: String
```

The one command that repairs it, or what to do; "" when nothing is wrong.

### CheckReport

```swift
public struct CheckReport: Sendable, Equatable
```

What `check(expectEngine:cameraScan:)` found.

#### CheckReport.checks *(property)*

```swift
public let checks: [CheckItem]
```

Each thing it looked at.

#### CheckReport.json *(property)*

```swift
public let json: String
```

The whole report, as `depz-camera check --json` prints it (schema depz.check/1): also the versions, the computer, the engines, the cameras and the model folder.

#### CheckReport.ok *(property)*

```swift
public var ok: Bool { get }
```

No check failed.

### check

```swift
public func check(expectEngine: String? = nil, cameraScan: Bool = true) throws(DepzError) -> CheckReport
```

Looks at this computer (Python: check): what is installed for the SDK, what is missing and the one command that repairs it. Writes nothing, uses no network, opens no camera's stream. Blocks a few seconds at most. expectEngine: the engine this installation is for ("cpu", "coreml", "cuda", "tensorrt", ...): not there is a failure; nil: the board's own, else any. cameraScan false: the cameras are listed only.

## Engines

### EngineClass

```swift
public enum EngineClass: Sendable, Equatable, Hashable {
    case unknown
    case cpu
    case igpu
    case nvidia
}
```

An engine's coarse hardware class (contracts/models/engines.json "engine_classes"; Python: EngineInfo.engine_class).

- `unknown`: Not named by the contract (a program's own engine is cpu).
- `cpu`: The CPU.
- `igpu`: An integrated GPU or an accelerator beside the CPU (CoreML, DirectML, OpenVINO GPU / NPU).
- `nvidia`: An NVIDIA GPU.

### EngineInfo

```swift
public struct EngineInfo: Sendable, Equatable
```

One engine the SDK knows and whether this host runs it (Python: EngineInfo).

#### EngineInfo.slug *(property)*

```swift
public let slug: String
```

"onnx-cpu", "onnx-coreml", "openvino-GPU.0", "tensorrt-fp16".

#### EngineInfo.kind *(property)*

```swift
public let kind: String
```

The runtime: "onnx", "openvino", "tensorrt", "rknn", "mnn".

#### EngineInfo.device *(property)*

```swift
public let device: String
```

The slug's tail ("" for a bare slug: mnn).

#### EngineInfo.available *(property)*

```swift
public let available: Bool
```

This host can run it now.

#### EngineInfo.unavailableCode *(property)*

```swift
public let unavailableCode: ErrorCode?
```

nil when available, else why not as a code (`unavailable`).

#### EngineInfo.precisions *(property)*

```swift
public let precisions: [String]
```

The precisions it computes in: ["fp32", "fp16"].

#### EngineInfo.explicitOnly *(property)*

```swift
public let explicitOnly: Bool
```

Runs only when asked for by name (the default rule never picks it).

#### EngineInfo.options *(property)*

```swift
public let options: [String]
```

The engine options it takes (`EngineOptions`, its extras): ["cpus", "num_threads"].

#### EngineInfo.installed *(property)*

```swift
public let installed: Bool
```

Its plugin and its runtime's files are there (nothing loaded to say so).

#### EngineInfo.usable *(property)*

```swift
public let usable: Bool?
```

nil: not probed yet (`probeEngine(_:)` or its first use); true: probed and runs here.

#### EngineInfo.unavailableReason *(property)*

```swift
public let unavailableReason: String?
```

nil when available, else why, naming what installs the missing part.

#### EngineInfo.runtimeVersion *(property)*

```swift
public let runtimeVersion: String?
```

The vendor runtime's version ("1.26.0"); nil when none.

#### EngineInfo.untested *(property)*

```swift
public let untested: Bool
```

The runtime is newer than the newest version DEPZ tested.

#### EngineInfo.hidden *(property)*

```swift
public let hidden: Bool
```

Left out of what the host offers (built when asked for by name).

#### EngineInfo.engineClass *(property)*

```swift
public let engineClass: EngineClass
```

Its hardware class.

### describeEngines

```swift
public func describeEngines() throws(DepzError) -> [EngineInfo]
```

Every engine, in the order of contracts/models/engines.json (order_arm on ARM), and whether this host runs it: a snapshot that reads files only (Python: list_engines("all")).

### probeEngine

```swift
public func probeEngine(_ slug: String) throws(DepzError) -> EngineInfo
```

Whether an engine runs here: loads its runtime and checks the device and its driver (the "usable" level; `describeEngines()` only looks at files). Cached per process. An engine the SDK does not know: `invalid_argument`.

### addEngineSearchPath

```swift
public func addEngineSearchPath(_ dir: String) throws(DepzError)
```

One more folder the engines' runtimes are looked for in, before DEPZ_ENGINE_PATH and the shared engines folder (the engine plugins come only from the SDK's own folder).

### RunningEngineInfo

```swift
public struct RunningEngineInfo: Sendable, Equatable
```

What a model's engine really runs as (Python: RunningEngineInfo): the precision a TensorRT plan was built in, its layers kept in FP32, its optimization level.

#### RunningEngineInfo.slug *(property)*

```swift
public let slug: String
```

The engine's slug: "tensorrt-fp16", "onnx-coreml".

#### RunningEngineInfo.precision *(property)*

```swift
public let precision: String?
```

"fp16" / "fp32"; nil: the runtime's default for the device.

#### RunningEngineInfo.fp32Layers *(property)*

```swift
public let fp32Layers: Int32?
```

TensorRT: the layers an FP16 build kept in FP32; nil for other engines.

#### RunningEngineInfo.totalLayers *(property)*

```swift
public let totalLayers: Int32?
```

TensorRT: the plan's layers; nil for other engines.

#### RunningEngineInfo.optLevel *(property)*

```swift
public let optLevel: Int32?
```

TensorRT: the builder optimization level (0-5); nil for other engines.

#### RunningEngineInfo.maxConcurrentRuns *(property)*

```swift
public let maxConcurrentRuns: Int32
```

The runs in flight at once.

### EngineCpus

```swift
public enum EngineCpus: Sendable, Equatable, Hashable {
    case big
    case little
    case all
    case list([Int32])
}
```

The CPU cores an engine runs on (mnn; Python: engine_options cpus).

- `big`: The fast cores of a big.LITTLE CPU.
- `little`: The slow cores.
- `all`: Every core the process may use.
- `list`: These cores, by number (at most 64).

### EngineOptions

```swift
public struct EngineOptions: Sendable, Equatable
```

Options of the engine a model is built on (Python: build_inference's engine_options; the names an engine takes: `EngineInfo/options`). nil: the engine's default. An option the engine does not take, or a wrong value: `invalid_argument` naming it, before any download.

#### EngineOptions.numThreads *(property)*

```swift
public var numThreads: Int32?
```

The threads inside one run (onnx, openvino, mnn), 1-1024; nil: the CPUs this process may use.

#### EngineOptions.maxConcurrentRuns *(property)*

```swift
public var maxConcurrentRuns: Int32?
```

The runs in flight at once (onnx, openvino, rknn), 1-64; nil: the engine's default.

#### EngineOptions.cpus *(property)*

```swift
public var cpus: EngineCpus?
```

The cores (mnn); nil: the engine's default.

#### EngineOptions.extras *(property)*

```swift
public var extras: [String: String]
```

The engine's own options by name, each value as JSON text ("true", "3"): openvino do_models_cache, tensorrt builder_optimization_level. A field's name here passes a value its type cannot ("cpus": "\"middle\""), which the engine refuses naming it.

#### EngineOptions.init *(initializer)*

```swift
public init(numThreads: Int32? = nil, maxConcurrentRuns: Int32? = nil, cpus: EngineCpus? = nil, extras: [String: String] = [:])
```

No option: every one the engine's default.

### buildInference

```swift
public func buildInference(_ slug: String, _ variant: String, engine: String? = nil, inputSize: (width: Int32, height: Int32)? = nil, options: EngineOptions, progress: ProgressFunction? = nil) throws(DepzError) -> Inference
```

buildInference with engine options (Python: build_inference(..., engine_options=)). progress: as `buildInference(_:_:engine:inputSize:progress:)`.

### prepareModel

```swift
public func prepareModel(_ slug: String, _ variant: String, engine: String? = nil, inputSize: (width: Int32, height: Int32)? = nil, options: EngineOptions? = nil, progress: ProgressFunction? = nil) throws(DepzError)
```

Makes a later start with the same arguments fast: downloads the model and makes its engine once, so that a TensorRT plan is built and kept, then releases it. For an app's first screen or an installer. Blocks: never on the main thread of an app. An engine whose pack is missing is an error that names the install (`installEngines(_:progress:options:)`); nothing is installed here. progress: as `buildInference(_:_:engine:inputSize:progress:)`.

### isModelCached

```swift
public func isModelCached(_ slug: String, _ variant: String, engine: String? = nil, inputSize: (width: Int32, height: Int32)? = nil) throws(DepzError) -> Bool
```

Whether buildInference with these arguments starts from the cache, without the network, for offline preparation (Python: is_model_cached). Engine nil: the files of any engine the default rule would try are enough, as one whose file cannot be had gives way to the next.

### EngineCacheStatus

```swift
public struct EngineCacheStatus: Sendable, Equatable
```

What the engine caches hold for one model variant (Python: EngineCacheStatus).

#### EngineCacheStatus.tensorrtPlans *(property)*

```swift
public let tensorrtPlans: Int32
```

Its TensorRT plans (any precision, TensorRT version or GPU).

#### EngineCacheStatus.tensorrtBytes *(property)*

```swift
public let tensorrtBytes: Int64
```

Their bytes, with their descriptions.

#### EngineCacheStatus.tensorrtOptLevel *(property)*

```swift
public let tensorrtOptLevel: Int32?
```

The optimization level the newest was built with; nil without a plan.

### engineCacheStatus

```swift
public func engineCacheStatus(_ family: String, _ variant: String) throws(DepzError) -> EngineCacheStatus
```

What the engine caches under the cache folder hold for a model variant (Python: engine_cache_status). Reads file names and the plans' descriptions only. An unknown family or variant: `not_found`.

### clearEngineCaches

```swift
public func clearEngineCaches(kinds: [String]? = nil, family: String? = nil, variant: String? = nil) throws(DepzError) -> [String]
```

Deletes what engines compiled into the cache folder, the downloaded models kept (Python: clear_engine_caches): kinds nil = every kind ("openvino", "onnx", "tensorrt", "mnn", "coreml", "migraphx"); family and variant (both or neither): only that variant's TensorRT plans. What was deleted. Call it with no engine running.

### EngineInstallOptions

```swift
public struct EngineInstallOptions: Sendable, Equatable
```

Where the engine packs go and come from (Python: EngineInstallOptions; depz_engines_options_t; the `depz engines` options).

#### EngineInstallOptions.enginesDir *(property)*

```swift
public var enginesDir: String?
```

nil: the shared engines folder the library searches ($XDG_DATA_HOME/depz/engines or ~/.local/share/depz/engines; ~/Library/Application Support/depz/engines; %LOCALAPPDATA%\depz\engines). Packs installed elsewhere are found only through `addEngineSearchPath(_:)`.

#### EngineInstallOptions.indexMirror *(property)*

```swift
public var indexMirror: String?
```

nil: the inference settings' `InferenceSettings/engineIndex` (DEPZ_ENGINE_INDEX), else the manifest's URLs; a base URL (https://, file://) or a folder that serves the pinned files by name.

#### EngineInstallOptions.platform *(property)*

```swift
public var platform: String?
```

nil: this host; another host's ("linux-x86_64", "macos-arm64", ...) for `packEngines(_:to:progress:options:)` and `listEnginePacks(options:)`; ignored by `verifyEngines(options:)` and `pruneEngines(options:)` (this host's packs); the installers refuse one (`invalid_argument`).

#### EngineInstallOptions.acceptLicenses *(property)*

```swift
public var acceptLicenses: [String]
```

The licences accepted: ["nvidia", "rockchip"].

#### EngineInstallOptions.init *(initializer)*

```swift
public init(enginesDir: String? = nil, indexMirror: String? = nil, platform: String? = nil, acceptLicenses: [String] = [])
```

The defaults.

### listEnginePacks

```swift
public func listEnginePacks(options: EngineInstallOptions = EngineInstallOptions()) throws(DepzError) -> JSONValue
```

Every engine pack of the manifest for the platform (the `depz engines list` JSON: {"engines_dir", "platform", "packs": [{"name", "engines", "offered", "installed", "download_size", "disk_size", "components"}]}).

### installEngines

```swift
public func installEngines(_ packs: [String], progress: ProgressFunction? = nil, options: EngineInstallOptions = EngineInstallOptions()) throws(DepzError)
public func installEngines(fromArchive archive: String, progress: ProgressFunction? = nil, options: EngineInstallOptions = EngineInstallOptions()) throws(DepzError)
```

Installs engine packs (the runtimes the neural engines need: "cpu", "openvino", "cuda12-bundled", ...; contracts/models/engines.json) once per machine, as `depz engines install` does: downloads each pinned file (resuming an interrupted download), checks its sha256 and size, and unpacks it into the engines folder under its lock. Blocks; a pack already installed is not downloaded again; a model on the pack's engine can be built right after, in the same process. Errors: `invalid_argument` (no pack, a name with a comma, a platform, a licence not accepted: details "licence"), `not_found` (no pack of that name: details "packs"), `unsupported_platform`, `download_failed`, `io_error`, `aborted` (progress returned false; the partial download stays and the next call resumes it). Another install into the same folder (another process) holds its lock: this call waits for it.

Installs the packs of an archive written by `packEngines(_:to:progress:options:)` (or `depz engines pack`) for a machine without network: every file must be one this SDK pins for those packs on this host; anything else is refused before anything is installed. Blocks.

### packEngines

```swift
public func packEngines(_ packs: [String], to archivePath: String, progress: ProgressFunction? = nil, options: EngineInstallOptions = EngineInstallOptions()) throws(DepzError)
```

Downloads the packs' pinned files for options.platform and writes them into an archive for a host without network.

### verifyEngines

```swift
public func verifyEngines(options: EngineInstallOptions = EngineInstallOptions()) throws(DepzError) -> Int
```

Hashes every installed file again; the files checked. A difference: `io_error` with details {"mismatched": [...]}.

### pruneEngines

```swift
public func pruneEngines(options: EngineInstallOptions = EngineInstallOptions()) throws(DepzError) -> Int
```

Removes the components no SDK install references any more, and the finished downloads; the components removed.

## Filter

### filterSlugs

```swift
public func filterSlugs() throws(DepzError) -> [String]
```

The slugs of the standard filter chain in its order (Python: FILTER_SLUGS; depz_filter_slugs).

### FilterContext

```swift
public struct FilterContext: Sendable, Equatable
```

What the maps a filter is given are (Python: FilterContext): the columns of scene the model saw left of the map's first column, and the range of disparities it can give (ceiling nil: none).

#### FilterContext.leftRoomPx *(property)*

```swift
public var leftRoomPx: Int32
```

Columns of real scene left of the map's first column.

#### FilterContext.disparityFloorPx *(property)*

```swift
public var disparityFloorPx: Double
```

The smallest disparity the model gives (the pipeline's disparity offset), px.

#### FilterContext.disparityCeilingPx *(property)*

```swift
public var disparityCeilingPx: Double?
```

The largest; nil: the model declares none.

#### FilterContext.init *(initializer)*

```swift
public init(leftRoomPx: Int32 = 0, disparityFloorPx: Double = 0, disparityCeilingPx: Double? = nil)
```

### Filter

```swift
public final class Filter
```

A standard depth filter on its own (depz_filter_create; C++: depz::Filter; Python: the filter classes of depz_camera_sdk_depth.filters), its controls at their defaults (enabled false). An unknown slug: `not_found`. The filters of a pipeline's depth stage are other objects: their controls are the pipeline's `ControlScope/filter(_:)`. Not thread-safe: one thread at a time.

#### Filter.slug *(property)*

```swift
public let slug: String
```

Its id: "reliability", "speckle", ... (Python: Filter.SLUG).

#### Filter.label *(property)*

```swift
public let label: String
```

A short English name (Python: Filter.LABEL).

#### Filter.operatesOn *(property)*

```swift
public let operatesOn: FilterDomain
```

What its maps hold (Python: Filter.OPERATES_ON).

#### Filter.init *(initializer)*

```swift
public init(_ slug: String) throws(DepzError)
```

The filter of this slug (`filterSlugs()`).

#### Filter.info

```swift
public func info() throws(DepzError) -> JSONValue
```

{"slug", "label", "operates_on", "controls": [{"name", "type", "label", "unit", "min", "max", "step", "default", "value"}]} (depz_filter_info).

#### Filter.setContext

```swift
public func setContext(_ context: FilterContext) throws(DepzError)
```

What the maps it runs on are (Python: Filter.set_context).

#### Filter.channels *(property)*

```swift
public var channels: Int { get }
```

The values a map's pixel has: 3 for the point cloud (x, y, z), else 1.

#### Filter.apply

```swift
public func apply(_ data: inout [Float], width: Int32, height: Int32, strideValues: Int? = nil) throws(DepzError)
```

Runs the filter on data in place (Python: Filter.apply): height rows of width values (the point cloud: width points of 3 floats), strideValues floats apart (nil: packed rows); what lies between the rows stays. A dropped value becomes 0. A disabled filter leaves the map as it is. data too short for the rows: `invalid_argument`.

#### Filter.reset

```swift
public func reset() throws(DepzError)
```

Forgets what it keeps between frames: a new scene, a new size (Python: Filter.reset).

#### Filter.controls

```swift
public func controls() throws(DepzError) -> [Control]
```

Its controls, each with the value in force (Python: Filter.controls).

#### Filter.control

```swift
public func control(_ name: String) throws(DepzError) -> Control
```

The control of name, its value the one in force; none of that name: `not_found`.

#### Filter.controlGet

```swift
public func controlGet(_ name: String) throws(DepzError) -> ControlValue?
```

The value of the control of name (Python: Filter.control_get); a bool: 0 / 1.

#### Filter.controlSet

```swift
public func controlSet(_ name: String, _ value: Double) throws(DepzError) -> ControlValue?
```

Sets a control, coerced as the reference coerces it (clamped, snapped, an int rounded; a bool: nonzero true) (Python: Filter.control_set); the value stored. A value the coercion refuses (NaN to an int): `invalid_argument`, the value in force kept.

#### Filter.controlsToDict

```swift
public func controlsToDict() throws(DepzError) -> [String: ControlValue]
```

Every control's value, {name: value} (Python: Filter.controls_to_dict).

## LensModel

### LensModel

```swift
public enum LensModel: String, Sendable, CaseIterable, CustomStringConvertible {
    case opencv5 = "opencv5" /// OpenCV pinhole, rational: k1 k2 p1 p2 k3 k4 k5 k6
    case opencv8 = "opencv8" /// OpenCV fisheye (Kannala-Brandt), k1 k2 k3 k4
    case kb4 = "kb4" /// Enhanced Unified Camera Model, alpha beta
    case eucm = "eucm" /// mrcal splined stereographic
    case splined = "splined"
}
```

The lens model of a calibration (Python: LensModel; contracts/calibration/lens_models.json). Its raw value is the name `Calibration/lensModel` holds; `LensModel(rawValue:)` is nil for an unknown one.

- `opencv5`: OpenCV pinhole, k1 k2 p1 p2 k3
- `opencv8`: OpenCV pinhole, rational: k1 k2 p1 p2 k3 k4 k5 k6
- `kb4`: OpenCV fisheye (Kannala-Brandt), k1 k2 k3 k4
- `eucm`: Enhanced Unified Camera Model, alpha beta
- `splined`: mrcal splined stereographic

#### LensModel.meaning *(property)*

```swift
public var meaning: String { get }
```

What the model is (lens_models.json).

#### LensModel.wideAngle *(property)*

```swift
public var wideAngle: Bool { get }
```

Its calibrations are wide-angle ones: their canvas is a view window (the pipeline's view scope; a region is a part of it) (contracts/calibration/lens_models.json view_window).

#### LensModel.description *(property)*

```swift
public var description: String { get }
```

The name (what `print` shows).

## OwnEngine

### TensorType

```swift
public enum TensorType: Sendable, Equatable, Hashable, CaseIterable {
    case f32
    case f16
    case u8
    case i32
    case i64
}
```

A tensor's element type (Python: the array's dtype).

- `f32`: float32
- `f16`: float16
- `u8`: uint8
- `i32`: int32
- `i64`: int64

#### TensorType.bytes *(property)*

```swift
public var bytes: Int { get }
```

The bytes of one element.

### Tensor

```swift
public struct Tensor: Sendable, Equatable, CustomStringConvertible
```

A dense, row-major tensor: `shape` -1 for a dimension of any size (a description); `data` its bytes in the native byte order, nil for a shape only.

#### Tensor.type *(property)*

```swift
public var type: TensorType
```

The element type.

#### Tensor.shape *(property)*

```swift
public var shape: [Int64]
```

The dimensions (at most 8); -1: any size.

#### Tensor.data *(property)*

```swift
public var data: [UInt8]?
```

The elements' bytes; nil: a shape only.

#### Tensor.init *(initializer)*

```swift
public init(_ type: TensorType, shape: [Int64], data: [UInt8]? = nil)
public init(floats: [Float], shape: [Int64])
```

A tensor of these bytes (nil: a shape only).

A float32 tensor of these values.

#### Tensor.floats

```swift
public func floats() -> [Float]?
```

Its elements as float32 values; nil for another type or no data.

#### Tensor.byteCount *(property)*

```swift
public var byteCount: Int? { get }
```

The bytes of a tensor of this shape; nil when a dimension is free.

#### Tensor.description *(property)*

```swift
public var description: String { get }
```

### EngineSession

```swift
public final class EngineSession: @unchecked Sendable
```

A model file loaded on an engine (Python: make_engine's InferenceEngine): `engine` an engine's slug ("onnx-cpu", or a registered one's), `options` the engine's options (nil: none). A session runs from several threads at once; it is released with its last reference.

#### EngineSession.engine *(property)*

```swift
public let engine: String
```

The engine's slug.

#### EngineSession.modelPath *(property)*

```swift
public let modelPath: String
```

The model file.

#### EngineSession.init *(initializer)*

```swift
public init(engine: String, modelPath: String, options: [String: JSONValue]? = nil) throws(DepzError)
```

Opens modelPath on engine. An unknown engine: `invalid_argument`.

#### EngineSession.inputs

```swift
public func inputs() throws(DepzError) -> [Tensor]
```

Its inputs in declared order: type and shape (-1: any size), no data.

#### EngineSession.outputs

```swift
public func outputs() throws(DepzError) -> [Tensor]
```

Its outputs in declared order: type and shape (-1: free until a run; rank 0: known only after a run); [] for an engine that lists none.

#### EngineSession.parallelRuns

```swift
public func parallelRuns() throws(DepzError) -> Int32
```

The runs worth making at once (the engine's slots), at least 1.

#### EngineSession.runningInfo

```swift
public func runningInfo() throws(DepzError) -> RunningEngineInfo
```

What it runs as (Python: InferenceEngine.engine_info).

#### EngineSession.run

```swift
public func run(_ inputs: [Tensor]) throws(DepzError) -> [Tensor]
public func run(_ inputs: [Tensor], into outputs: [Tensor]) throws(DepzError) -> [Tensor]
```

One run on inputs (each with its data): the outputs of the shapes the run gave (Python: submit's arrays). Blocks.

One run into outputs of the shapes the caller gives (`outputs`: type and shape, every dimension known; their data ignored): the outputs with their data.

#### EngineSession.bind

```swift
public func bind(slot: Int32, inputs: [Tensor], outputs: [Tensor]) throws(DepzError) -> BoundSlot
```

Binds input and output buffers (of these types and shapes; the inputs' data written first) to slot (0 ..< parallelRuns()) once: `BoundSlot/run()` then runs it with no allocation. After the next bind of the slot, which waits for a run of it under way, the former BoundSlot runs no more (`invalid_state`).

### BoundSlot

```swift
public final class BoundSlot: @unchecked Sendable
```

A slot of an `EngineSession` with its buffers bound: inputs written before, outputs read after each run.

#### BoundSlot.session *(property)*

```swift
public let session: EngineSession
```

The session.

#### BoundSlot.slot *(property)*

```swift
public let slot: Int32
```

The slot.

#### BoundSlot.setInput

```swift
public func setInput(_ i: Int, _ bytes: [UInt8]) throws(DepzError)
```

Writes input i's bytes (the size it was bound with).

#### BoundSlot.run

```swift
public func run() throws(DepzError)
```

Runs the slot (no allocation in the library); slots may run at once. The slot bound again since: `invalid_state`.

#### BoundSlot.output

```swift
public func output(_ i: Int) throws(DepzError) -> Tensor
```

Output i after a run, with its data.

### InferenceEngine

```swift
public protocol InferenceEngine: AnyObject, Sendable
```

A program's own inference engine (Python: an InferenceEngine of the engine registry): registered (`registerEngine(_:)`), it is one more engine of `describeEngines()` and of `EngineSession`, by its slug. Its sessions' calls may come from several threads; what they throw fails that call (a `DepzError` with its code, another error as `internal` naming its type in the details' "exception_type").

#### InferenceEngine.kind *(property)*

```swift
public var kind: String { get }
```

#### InferenceEngine.precisions *(property)*

```swift
public var precisions: String { get }
```

#### InferenceEngine.isAvailable

```swift
public func isAvailable() -> Bool
```

### InferenceEngineSession

```swift
public protocol InferenceEngineSession: AnyObject, Sendable
```

A model file loaded on a program's own engine: what an `EngineSession` of it runs.

#### InferenceEngineSession.outputs

```swift
public func outputs() throws -> [Tensor]?
```

#### InferenceEngineSession.close

```swift
public func close()
```

### registerEngine

```swift
public func registerEngine(_ engine: any InferenceEngine) throws(DepzError)
```

Registers a program's own engine (the process's registry). A slug that is taken: `invalid_argument`.

### unregisterEngine

```swift
public func unregisterEngine(_ slug: String) throws(DepzError)
```

Takes an engine out of the registry; its open sessions stay valid. Unknown: `not_found`.

## OwnModel

### Intrinsics

```swift
public struct Intrinsics: Sendable, Equatable
```

Pinhole intrinsics, px (Python: Intrinsics).

#### Intrinsics.fx *(property)*

```swift
public var fx: Double
```

The focal length along x.

#### Intrinsics.fy *(property)*

```swift
public var fy: Double
```

The focal length along y.

#### Intrinsics.cx *(property)*

```swift
public var cx: Double
```

The principal point's x.

#### Intrinsics.cy *(property)*

```swift
public var cy: Double
```

The principal point's y.

#### Intrinsics.init *(initializer)*

```swift
public init(fx: Double, fy: Double, cx: Double, cy: Double)
```

### DepthInferenceBase

```swift
public protocol DepthInferenceBase: AnyObject, Sendable
```

A depth model of the program's (Python: DepthInferenceBase): `build()` makes it an `Inference` like one of the catalog, which a `DepthStage` runs. Give it a slug and `infer(left:right:width:height:)`; the rest has defaults. What a method throws fails that call (the frame, under a pipeline): a `DepzError` with its code, another error as `internal` naming its type in the details' "exception_type".

Under a pipeline `infer(left:right:width:height:)` runs on the model's own threads (`parallelRuns` of them), never on the pipeline's: the pipeline submits a frame and waits for it between its other work, so a stop does not wait for a model call under way (its late result is dropped), and the model is released once its last call has returned. An `Inference/infer(left:right:width:height:)` of the program's calls it on the caller's thread.

#### DepthInferenceBase.variant *(property)*

```swift
public var variant: String { get }
```

#### DepthInferenceBase.engine *(property)*

```swift
public var engine: String { get }
```

#### DepthInferenceBase.inputSize *(property)*

```swift
public var inputSize: ModelSize? { get }
```

#### DepthInferenceBase.mono *(property)*

```swift
public var mono: Bool { get }
```

#### DepthInferenceBase.outputsDepth *(property)*

```swift
public var outputsDepth: Bool { get }
```

#### DepthInferenceBase.depthOutput *(property)*

```swift
public var depthOutput: DepthOutput { get }
```

#### DepthInferenceBase.metricNeedsIntrinsics *(property)*

```swift
public var metricNeedsIntrinsics: Bool { get }
```

#### DepthInferenceBase.maxDisparityPx *(property)*

```swift
public var maxDisparityPx: Double? { get }
```

#### DepthInferenceBase.label *(property)*

```swift
public var label: String? { get }
```

#### DepthInferenceBase.parallelRuns *(property)*

```swift
public var parallelRuns: Int32 { get }
```

#### DepthInferenceBase.warmup

```swift
public func warmup() throws
```

#### DepthInferenceBase.setIntrinsics

```swift
public func setIntrinsics(_ intrinsics: Intrinsics) throws
```

#### DepthInferenceBase.controls *(property)*

```swift
public var controls: [Control] { get }
```

#### DepthInferenceBase.setControl

```swift
public func setControl(_ name: String, _ value: ControlValue) throws
```

#### DepthInferenceBase.build

```swift
public func build() throws(DepzError) -> Inference
```

The model as an `Inference` (a new one each call; Python: register_inference, then build_inference of its slug).

## OwnSource

### SourceImage

```swift
public struct SourceImage: Sendable, Equatable
```

A picture a program's own source gives: BGR8 (both eyes side by side for a stereo source), rows strideBytes apart, and its time ptsUs (source-local, microseconds).

#### SourceImage.bgr *(property)*

```swift
public let bgr: [UInt8]
```

The pixels.

#### SourceImage.width *(property)*

```swift
public let width: Int32
```

Pixels.

#### SourceImage.height *(property)*

```swift
public let height: Int32
```

Rows.

#### SourceImage.ptsUs *(property)*

```swift
public let ptsUs: Int64
```

Source-local time, us.

#### SourceImage.strideBytes *(property)*

```swift
public let strideBytes: Int32
```

Bytes from one row to the next.

#### SourceImage.init *(initializer)*

```swift
public init(bgr: [UInt8], width: Int32, height: Int32, ptsUs: Int64, strideBytes: Int32? = nil) throws(DepzError)
```

strideBytes nil: width x 3. bgr, width, height and stride that do not describe the picture: `invalid_argument`.

### OwnSource

```swift
public protocol OwnSource: AnyObject, Sendable
```

A program's own frame source (Python: a FrameSource subclass): wrapped in a `CustomFrameSource` it is used like any source, opened and grabbed, or under a pipeline. The library calls it on the thread that grabs (the pipeline's, under a pipeline), one call at a time. What it throws fails that call: a `DepzError` with its code, another error as `internal` naming its type.

#### OwnSource.close

```swift
public func close() throws
```

#### OwnSource.calibration

```swift
public func calibration() throws -> Calibration?
```

### CustomFrameSource

```swift
public final class CustomFrameSource: FrameSource
```

A program's `OwnSource` as a `FrameSource` (C: depz_source_create_custom).

#### CustomFrameSource.own *(property)*

```swift
public let own: any OwnSource
```

The program's source.

#### CustomFrameSource.init *(initializer)*

```swift
public init(_ own: any OwnSource) throws(DepzError)
```

### decodeBgr

```swift
public func decodeBgr(_ data: [UInt8], fourcc: String, width: Int32 = 0, height: Int32 = 0, eyeRotationsDeg: [Int32] = [0, 0], eyesSwapped: Bool = false, isStereo: Bool = false) throws(DepzError) -> FramePacket?
```

A camera's bytes decoded as the SDK decodes a grabbed frame, for a program's own source (Python: FrameSource.decode_to_bgr's default; depz_decode_bgr): YUYV (fourcc "YUYV" in any case, width x height its size), else MJPEG (it reads its own size); then the eyes put upright: eyeRotationsDeg (the left and the right eye's turn: 0, 90, -90; + = counter-clockwise), eyesSwapped (the left eye is the frame's right half), both eyes side by side when isStereo (else one picture, the left half's sensor). A frame holding only the raw picture (`image(.raw)`, BGR8); nil when the bytes do not decode (a corrupt JPEG, empty bytes, a short YUYV payload). Another rotation, two rotations not both 0 or both turned, or not two: `invalid_argument`.

## PointTime

### Picture

```swift
public enum Picture: Sendable, Equatable, Hashable, CaseIterable {
    case raw
    case rectified
    case depth
}
```

A picture of a frame, for the time of its points. The caller always says which: the same pixel has another time in each (Python: picture="raw" / "rectified" / "depth").

- `raw`: An eye as delivered (`FramePacket/left()`, `FramePacket/right()`).
- `rectified`: `FramePacket/rectifiedLeft()`, `FramePacket/rectifiedRight()`.
- `depth`: The grid of disparity, depth and the point cloud.

### PointTime

```swift
public struct PointTime: Sendable, Equatable, Hashable
```

When a point of a picture was exposed, on the host clock of the frame's `FrameTiming`, ns (Python: PointTime).

#### PointTime.noTimeNs *(static property)*

```swift
public static let noTimeNs
```

What the times of a point without one hold.

#### PointTime.startNs *(property)*

```swift
public let startNs: Int64
```

Start of the point's exposure; `noTimeNs` without a time.

#### PointTime.middleNs *(property)*

```swift
public let middleNs: Int64
```

Its middle: the one to use for a moving camera.

#### PointTime.endNs *(property)*

```swift
public let endNs: Int64
```

Its end, the readout of its row.

#### PointTime.uncertaintyNs *(property)*

```swift
public let uncertaintyNs: Int64
```

How far middleNs may be off: mostly common to all points of a frame.

#### PointTime.valid *(property)*

```swift
public var valid: Bool { get }
```

The point has a time.

### PointTimes

```swift
public struct PointTimes: Sendable, Equatable
```

The same for many points, one entry each: a point without a time holds `PointTime/noTimeNs` in all three.

#### PointTimes.startNs *(property)*

```swift
public let startNs: [Int64]
```

The starts of the points' exposures.

#### PointTimes.middleNs *(property)*

```swift
public let middleNs: [Int64]
```

Their middles.

#### PointTimes.endNs *(property)*

```swift
public let endNs: [Int64]
```

Their ends.

#### PointTimes.uncertaintyNs *(property)*

```swift
public let uncertaintyNs: Int64
```

How far a middle may be off: mostly common to all points of a frame.

#### PointTimes.count *(property)*

```swift
public var count: Int { get }
```

How many points.

#### PointTimes.valid

```swift
public func valid(_ i: Int) -> Bool
```

Point i has a time.

## Progress

### ProgressStep

```swift
public enum ProgressStep: Sendable, Hashable, CaseIterable {
    case camera
    case download
    case prepare
    case picture
    case engines
    case unknown(Int32)
}
```

What a call is at.

- `camera`: `Pipeline.start` opens the source; name: the camera's serial.
- `download`: A model's files; name: the file.
- `prepare`: The model on its engine; name: the engine's slug.
- `picture`: Waiting for a pipeline's first picture.
- `engines`: An engine pack's files; name: the component.
- `unknown`: A number this SDK has no word for: a later library's.

#### ProgressStep.allCases *(static property)*

```swift
public static let allCases: [Self]
```

Those with a word, in the order of their numbers.

#### ProgressStep.rawValue *(property)*

```swift
public var rawValue: String { get }
```

Its word in contracts/sdk/progress.json; "unknown" for a number without one.

### ProgressState

```swift
public enum ProgressState: Sendable, Hashable, CaseIterable {
    case begin
    case going
    case end
    case stopped
    case unknown(Int32)
}
```

Where a step is.

- `begin`: It begins.
- `going`: It goes on: told at least once a second.
- `end`: It did what it is for.
- `stopped`: It did not: the call says why, or goes on with another engine.
- `unknown`: A number this SDK has no word for: a later library's.

#### ProgressState.allCases *(static property)*

```swift
public static let allCases: [Self]
```

Those with a word, in the order of their numbers.

#### ProgressState.rawValue *(property)*

```swift
public var rawValue: String { get }
```

Its word in contracts/sdk/progress.json; "unknown" for a number without one.

### ProgressDetail

```swift
public enum ProgressDetail: Sendable, Hashable, CaseIterable {
    case none
    case waitingForOther
    case checking
    case unpacking
    case building
    case warmup
    case startingAgain
    case unknown(Int32)
}
```

What a step is doing when that is not its plain work.

- `none`: Its plain work.
- `waitingForOther`: Another program downloads or installs the same.
- `checking`: The size and the hash of what is there.
- `unpacking`: An archive is unpacked.
- `building`: TensorRT makes the model's plan: minutes, once per model, size and GPU.
- `warmup`: The engine's first run.
- `startingAgain`: One eye of the camera sent no picture: its stream is started again.
- `unknown`: A number this SDK has no word for: a later library's.

#### ProgressDetail.allCases *(static property)*

```swift
public static let allCases: [Self]
```

Those with a word, in the order of their numbers.

#### ProgressDetail.rawValue *(property)*

```swift
public var rawValue: String { get }
```

Its word in contracts/sdk/progress.json; "unknown" for a number without one.

### ProgressMode

```swift
public enum ProgressMode: String, Sendable, Equatable, Hashable, CaseIterable {
    case auto = "auto" /// Nothing.
    case off = "off" /// Lines of their own, one every 10 seconds.
    case plain = "plain" /// One JSON document a line.
    case json = "json"
}
```

How the SDK's own progress line is shown (`Settings/progress`, DEPZ_PROGRESS).

- `auto`: One line of a terminal; nothing where there is none.
- `off`: Nothing.
- `plain`: Lines of their own, one every 10 seconds.
- `json`: One JSON document a line.

### ProgressEvent

```swift
public struct ProgressEvent: Sendable, Equatable
```

One event of what takes time. A number that is not known is nil; none is a guess: `secondsLeft` is what is left of the bytes at the speed of the last seconds.

#### ProgressEvent.step *(property)*

```swift
public let step: ProgressStep
```

What the call is at.

#### ProgressEvent.state *(property)*

```swift
public let state: ProgressState
```

Where that is.

#### ProgressEvent.detail *(property)*

```swift
public let detail: ProgressDetail
```

What it is doing.

#### ProgressEvent.name *(property)*

```swift
public let name: String
```

The file, the engine, the component or the camera's serial; "" when there is none.

#### ProgressEvent.item *(property)*

```swift
public let item: Int
```

Which of `items` files, from 1.

#### ProgressEvent.items *(property)*

```swift
public let items: Int
```

How many files.

#### ProgressEvent.done *(property)*

```swift
public let done: Int64?
```

Bytes of this file so far.

#### ProgressEvent.total *(property)*

```swift
public let total: Int64?
```

Bytes of this file.

#### ProgressEvent.bytesPerSecond *(property)*

```swift
public let bytesPerSecond: Double?
```

Over the last 5 seconds.

#### ProgressEvent.secondsLeft *(property)*

```swift
public let secondsLeft: Double?
```

Only while bytes arrive.

#### ProgressEvent.quiet *(property)*

```swift
public let quiet: Double?
```

How long no byte has come, while some are awaited, in seconds.

#### ProgressEvent.elapsed *(property)*

```swift
public let elapsed: Double
```

Seconds since the step began.

#### ProgressEvent.earlier *(property)*

```swift
public let earlier: Double?
```

How many seconds the same preparation took on this machine before.

#### ProgressEvent.earlierOtherModel *(property)*

```swift
public let earlierOtherModel: Bool
```

`earlier` is another model's on this engine.

### ProgressFunction

```swift
public typealias ProgressFunction = (_ event: ProgressEvent) throws(DepzError) -> Bool
```

The progress of a blocking call, on its thread, at least once a second. Return false to cancel (`aborted`); an error it throws cancels too and is what the call throws. At a step's last event (`ProgressState/end`, `ProgressState/stopped`) there is nothing to cancel: an error thrown there is only logged (the system's log; on Linux, standard error), and the call keeps its result.

### setProgress

```swift
public func setProgress(_ function: (@Sendable (_ event: ProgressEvent) throws(DepzError) -> Bool)?) throws(DepzError)
```

The program's progress function: told what `downloadModel(_:_:engine:inputSize:progress:)`, `buildInference(_:_:engine:inputSize:progress:)`, `prepareModel(_:_:engine:inputSize:options:progress:)`, `installEngines(_:progress:options:)` and `Pipeline/start(progress:)` do when the call has no function of its own, and of a pipeline's wait for its first picture (`ProgressStep/picture`, in `Pipeline/get(timeout:)` and `Pipeline/waitPhoto(timeout:)`). It runs on the thread of the call: an app hands the event to its main actor. Return false to cancel: the call throws `aborted` (a pipeline whose first picture was awaited runs on); an error it throws is what the call throws, but at a step's last event it is only logged (`ProgressFunction`). Kept across a later `configure(_:)`, in force for everything made before too; a call that runs meanwhile tells the new one from its next event on (one that began with the SDK's own line keeps the line).

nil, as at the start: the platform's default. On macOS and Linux that is the SDK's own line, shown only where standard error is a terminal and a step takes longer than a second; on an iPhone and iPad nothing is ever printed. nil is not silence: that is `Settings/progress` = `ProgressMode/off`, or DEPZ_PROGRESS=off.

## Recalibration

### RecalibrationProfile

```swift
public enum RecalibrationProfile: Sendable, Equatable, Hashable {
    case normal
    case light
}
```

How much recalibration measures (Python: RecalibrationProfile). nil in a config: this computer's (light on a Raspberry Pi 4, else normal: `boardInfo()`).

- `normal`: Every measurement the matcher can afford.
- `light`: Fewer, cheaper measurements (a small computer).

### CorrectionTerms

```swift
public struct CorrectionTerms: OptionSet, Sendable, Hashable
```

The terms of a correction (DEPZ_TERM_* bits; Python: the term names "pitch", "roll", "yaw", "ty").

#### CorrectionTerms.rawValue *(property)*

```swift
public let rawValue: UInt32
```

#### CorrectionTerms.init *(initializer)*

```swift
public init(rawValue: UInt32)
```

#### CorrectionTerms.pitch *(static property)*

```swift
public static let pitch
```

#### CorrectionTerms.roll *(static property)*

```swift
public static let roll
```

#### CorrectionTerms.yaw *(static property)*

```swift
public static let yaw
```

#### CorrectionTerms.ty *(static property)*

```swift
public static let ty
```

### Correction

```swift
public struct Correction: Sendable, Equatable, Hashable
```

A correction of the stereo calibration's extrinsics (Python: Correction): the turns of the right eye and its move up or down (as an angle of the baseline), radians; all 0 is the base calibration.

#### Correction.pitch *(property)*

```swift
public var pitch: Double
```

#### Correction.roll *(property)*

```swift
public var roll: Double
```

#### Correction.yaw *(property)*

```swift
public var yaw: Double
```

#### Correction.ty *(property)*

```swift
public var ty: Double
```

#### Correction.init *(initializer)*

```swift
public init(pitch: Double = 0, roll: Double = 0, yaw: Double = 0, ty: Double = 0)
public init(fromArray a: [Double]) throws(DepzError)
```

From the four terms in the order of `asArray`; another count: `invalid_argument` (Python: from_array).

#### Correction.isFinite *(property)*

```swift
public var isFinite: Bool { get }
```

Every term a finite number.

#### Correction.isZero *(property)*

```swift
public var isZero: Bool { get }
```

No correction (the base calibration).

#### Correction.asArray *(property)*

```swift
public var asArray: [Double] { get }
```

The terms in the order pitch, roll, yaw, ty (Python: as_array).

#### Correction.vertical *(property)*

```swift
public var vertical: Double { get }
```

The row offset at the image centre, / focal length (Python: vertical).

#### Correction.offset *(property)*

```swift
public var offset: Double { get }
```

The disparity offset at the image centre, / focal length: what moves the depth scale (Python: offset).

### RecalibrationState

```swift
public enum RecalibrationState: Sendable, Equatable, Hashable {
    case unavailable, off
    case starting
    case noTexture
    case aligned
    case adjusting
    case drift
    case misaligned
    case notEnoughData
}
```

What recalibration is doing (Python: RecalibrationState).

- `starting`: No measurement yet.
- `noTexture`: Too few matched points.
- `adjusting`: A correction is pending and will be applied.
- `drift`: A correction is pending and waits for a trigger.
- `misaligned`: Poor, nothing pending: see `RecalibrationStatus/reason`.
- `notEnoughData`: Too few or too weak matches to judge the alignment (shape grade unknown): no evidence of a misalignment.

### RecalibrationGrade

```swift
public enum RecalibrationGrade: Sendable, Equatable, Hashable {
    case unknown, good, fair, poor
}
```

How well the rows of the eyes line up (Python: RecalibrationGrade, the status's shape grade).

### RecalibrationDistance

```swift
public enum RecalibrationDistance: Sendable, Equatable, Hashable {
    case unverified
    case verified
    case shifted
}
```

What the depth scale rests on (Python: RecalibrationDistance). A stereo pair shows its rows plainly and its depth scale hardly at all, so this is no grade.

- `unverified`: Nothing checks the depth scale: the factory's, a stored one, or the tracker's own.
- `verified`: The depth scale was set from a known distance in this run.
- `shifted`: The tracker sees the depth scale off by more than its bar, and it is not corrected.

### RecalibrationStatus

```swift
public struct RecalibrationStatus: Sendable, Equatable
```

The recalibration status of a pipeline (Python: RecalibrationStatus).

#### RecalibrationStatus.available *(property)*

```swift
public let available: Bool
```

false for a mono camera or a lens model without support.

#### RecalibrationStatus.code *(property)*

```swift
public let code: String
```

status.json "unavailable" code; "" when available.

#### RecalibrationStatus.mode *(property)*

```swift
public let mode: RecalibrationMode
```

The mode in force.

#### RecalibrationStatus.profile *(property)*

```swift
public let profile: RecalibrationProfile
```

The profile in force.

#### RecalibrationStatus.state *(property)*

```swift
public let state: RecalibrationState
```

#### RecalibrationStatus.shapeGrade *(property)*

```swift
public let shapeGrade: RecalibrationGrade
```

The shape: how well the rows of the two eyes meet, judged against what the active depth model tolerates (`.unknown` also with state `.notEnoughData`: the measurement cannot judge). It says nothing of the depth scale: that is `distance`.

#### RecalibrationStatus.rowMisalignmentPx *(property)*

```swift
public let rowMisalignmentPx: Double
```

How far the rows of the two eyes miss each other under the calibration in use (rms over the image), in pixels of the depth model's input; NaN until measured. `shapeGrade` is given for this number with two of its sigmas.

#### RecalibrationStatus.rowUncertaintyPx *(property)*

```swift
public let rowUncertaintyPx: Double
```

One-sigma uncertainty of `rowMisalignmentPx`; NaN until measured.

#### RecalibrationStatus.distance *(property)*

```swift
public let distance: RecalibrationDistance
```

The distance: what the depth scale rests on (`verified`: a known distance given in this run; `shifted`: the tracker sees an offset beyond its bar that is not corrected, see `distanceShiftPx`; `unverified`: neither). No grade: only a known distance verifies it.

#### RecalibrationStatus.distanceShiftPx *(property)*

```swift
public let distanceShiftPx: Double
```

How far the depth scale is seen off: the disparity offset the tracker sees and has not corrected (signed), in pixels of the depth model's input at the image centre; NaN while it sees none it can vouch for (no proof of a right scale: `distance`).

#### RecalibrationStatus.distanceUncertaintyPx *(property)*

```swift
public let distanceUncertaintyPx: Double
```

One-sigma uncertainty of `distanceShiftPx` (NaN with it).

#### RecalibrationStatus.distanceErrorPerM *(property)*

```swift
public let distanceErrorPerM: Double
```

`distanceShiftPx` as what it does to the distances: the share of its distance a point near the image centre is off by, for every metre the depth gives it (signed: positive, the depth reads too far); NaN with `distanceShiftPx`.

#### RecalibrationStatus.points *(property)*

```swift
public let points: Int32
```

#### RecalibrationStatus.coverage *(property)*

```swift
public let coverage: Double
```

0...1.

#### RecalibrationStatus.verticalPx *(property)*

```swift
public let verticalPx: Double
```

The correction in force, in model pixels / degrees.

#### RecalibrationStatus.rollDeg *(property)*

```swift
public let rollDeg: Double
```

#### RecalibrationStatus.offsetPx *(property)*

```swift
public let offsetPx: Double
```

#### RecalibrationStatus.correction *(property)*

```swift
public let correction: Correction
```

The correction in force, term by term.

#### RecalibrationStatus.reason *(property)*

```swift
public let reason: String
```

status.json "reason" code; "" when unavailable.

#### RecalibrationStatus.unverifiedTerms *(property)*

```swift
public let unverifiedTerms: CorrectionTerms
```

The terms the matches could not vouch for.

#### RecalibrationStatus.storage *(property)*

```swift
public let storage: String
```

status.json "storage" value ("camera", ...), or "not stored: <code>".

#### RecalibrationStatus.measurements *(property)*

```swift
public let measurements: Int64
```

#### RecalibrationStatus.correctionsApplied *(property)*

```swift
public let correctionsApplied: Int64
```

#### RecalibrationStatus.busy *(property)*

```swift
public let busy: Bool
```

A triggered recalibration runs.

#### RecalibrationStatus.measureMs *(property)*

```swift
public let measureMs: Double
```

#### RecalibrationStatus.intervalS *(property)*

```swift
public let intervalS: Double
```

#### RecalibrationStatus.error *(property)*

```swift
public let error: String?
```

Why the last correction could not be put in force (a log line); nil when it was (Python: RecalibrationStatus.error).

#### RecalibrationStatus.reasonCode *(property)*

```swift
public var reasonCode: RecalibrationReason? { get }
```

`reason` as a `RecalibrationReason`; nil when unavailable (or a code this binding does not know).

#### RecalibrationStatus.unavailableCode *(property)*

```swift
public var unavailableCode: RecalibrationUnavailable? { get }
```

`code` as a `RecalibrationUnavailable`; nil when available.

### RecalibrationEventKind

```swift
public enum RecalibrationEventKind: Sendable, Equatable, Hashable {
    case auto
    case manual
    case restore
    case reference
    case reset
    case rollback
    case unknown(Int32)
}
```

What happened to the correction (Python: RecalibrationEvent.kind).

- `auto`: Continuous mode.
- `manual`: A trigger.
- `restore`: The stored correction, applied at start.
- `reference`: A known distance.
- `rollback`: A correction that did not hold up, taken back.

### RecalibrationEvent

```swift
public struct RecalibrationEvent: Sendable, Equatable
```

One change of the correction (Python: RecalibrationEvent).

#### RecalibrationEvent.time *(property)*

```swift
public let time: Double
```

Wall clock, seconds since the epoch.

#### RecalibrationEvent.kind *(property)*

```swift
public let kind: RecalibrationEventKind
```

#### RecalibrationEvent.beforePx *(property)*

```swift
public let beforePx: Double
```

NaN when not measured.

#### RecalibrationEvent.afterPx *(property)*

```swift
public let afterPx: Double
```

#### RecalibrationEvent.verticalPx *(property)*

```swift
public let verticalPx: Double
```

#### RecalibrationEvent.rollDeg *(property)*

```swift
public let rollDeg: Double
```

#### RecalibrationEvent.offsetPx *(property)*

```swift
public let offsetPx: Double
```

#### RecalibrationEvent.correction *(property)*

```swift
public let correction: Correction
```

In force after it.

### RecalibrationSample

```swift
public struct RecalibrationSample: Sendable, Equatable
```

One measurement (Python: RecalibrationSample).

#### RecalibrationSample.time *(property)*

```swift
public let time: Double
```

Wall clock, seconds since the epoch.

#### RecalibrationSample.rowMisalignmentPx *(property)*

```swift
public let rowMisalignmentPx: Double
```

As `RecalibrationStatus.rowMisalignmentPx` at that time.

#### RecalibrationSample.rowUncertaintyPx *(property)*

```swift
public let rowUncertaintyPx: Double
```

Its one-sigma uncertainty.

#### RecalibrationSample.shapeGrade *(property)*

```swift
public let shapeGrade: RecalibrationGrade
```

The grade given for it (never `.unknown`: only measurements with an estimate are kept).

#### RecalibrationSample.distanceShiftPx *(property)*

```swift
public let distanceShiftPx: Double
```

As `RecalibrationStatus.distanceShiftPx` at that time (NaN: no offset seen).

#### RecalibrationSample.points *(property)*

```swift
public let points: Int32
```

Matched points the estimate rested on.

#### RecalibrationSample.coverage *(property)*

```swift
public let coverage: Double
```

Share of the image (0...1) that held matched points.

### Recalibration

```swift
public struct Recalibration
```

The recalibration of a pipeline (Python: Pipeline.recalibration).

#### Recalibration.status

```swift
public func status() throws(DepzError) -> RecalibrationStatus
```

The status now.

#### Recalibration.unverifiedReason

```swift
public func unverifiedReason(_ term: CorrectionTerms) throws(DepzError) -> String?
```

Why a term could not be vouched for (status.json "unverified" code); nil when it was.

#### Recalibration.configure

```swift
public func configure(_ config: RecalibrationConfig) throws(DepzError)
```

Changes the recalibration of the running pipeline.

#### Recalibration.trigger

```swift
public func trigger(wait: Duration? = nil) throws(DepzError) -> Bool
```

Recalibrates now: measures a short burst and applies a significant correction, whatever the mode. wait nil: returns at once (watch the status); else waits up to it (`timeout`). Whether a correction was applied.

#### Recalibration.resetCorrection

```swift
public func resetCorrection(wait: Duration? = nil) throws(DepzError)
```

Reset correction: back to the camera's base calibration, in force at once, and "no correction" stored in the camera (and its web copy when that is on) in every mode, whatever persist says; the mode stays (continuous starts over from the base calibration). A recording: `.unavailable`, details `{"source": "recording"}`.

#### Recalibration.setReferenceDistance

```swift
public func setReferenceDistance(trueM: Double, measuredM: Double, wait: Duration? = nil) throws(DepzError)
```

A known distance, to correct the scale: the true one and the one the depth gave.

#### Recalibration.history

```swift
public func history(since sinceS: Double = 0) throws(DepzError) -> [RecalibrationEvent]
```

The changes of the correction since sinceS (seconds since the epoch; 0: all kept).

#### Recalibration.samples

```swift
public func samples(since sinceS: Double = 0) throws(DepzError) -> [RecalibrationSample]
```

The measurements since sinceS (seconds since the epoch; 0: all kept).

### BoardInfo

```swift
public struct BoardInfo: Sendable, Equatable
```

The single-board computer this is (contracts/boards.json; Python: system_info().board and .recalibration_profile).

#### BoardInfo.board *(property)*

```swift
public let board: String
```

"rpi4", "rk3588", "jetson"; "" for none.

#### BoardInfo.recalibrationProfile *(property)*

```swift
public let recalibrationProfile: RecalibrationProfile
```

The recalibration profile it runs by default.

### boardInfo

```swift
public func boardInfo() -> BoardInfo
```

The board this runs on.

## RecalibrationCodes

### RecalibrationReason

```swift
public enum RecalibrationReason: String, Sendable, CaseIterable, CustomStringConvertible {
    case firstFrame = "first_frame" /// not enough matched points
    case fewPoints = "few_points" /// the matches do not determine a correction
    case undetermined = "undetermined" /// the matched points do not agree with one another
    case matchesDisagree = "matches_disagree" /// the last correction did not hold up on new frames: taken back
    case rolledBack = "rolled_back" /// the calibration is too far off to correct
    case tooFarOff = "too_far_off" /// no significant correction to apply
    case nothingSignificant = "nothing_significant" /// a correction is applied (in continuous mode, or on a trigger)
    case applied = "applied" /// within tolerance
    case withinTolerance = "within_tolerance" /// not significant yet
    case notSignificant = "not_significant" /// waiting for the change to persist
    case waitingPersist = "waiting_persist" /// waiting between patches
    case waitingInterval = "waiting_interval" /// waiting for more frames to confirm a finer correction
    case waitingFiner = "waiting_finer" /// misaligned in a term whose auto-correction is off
    case heldTerm = "held_term" /// a correction is due: recalibrate to apply it
    case correctionDue = "correction_due" /// the correction could not be applied yet
    case applyDeferred = "apply_deferred" /// the frame's aspect ratio differs from the calibration's
    case frameSize = "frame_size" /// the camera gives its eyes in swapped halves of the frame (its firmware): nothing is corrected or stored
    case eyesSwapped = "eyes_swapped" /// the frame is too small to measure on (less than 640 px per eye): nothing is measured or corrected, the correction in force stays
    case lowResolution = "low_resolution"
}
```

What the tracker decided: `RecalibrationStatus/reason` as a type (Python: RecalibrationReason; status.json "reason"). Its raw value is the code.

- `firstFrame`: waiting for the first frame
- `fewPoints`: not enough matched points
- `undetermined`: the matches do not determine a correction
- `matchesDisagree`: the matched points do not agree with one another
- `rolledBack`: the last correction did not hold up on new frames: taken back
- `tooFarOff`: the calibration is too far off to correct
- `nothingSignificant`: no significant correction to apply
- `applied`: a correction is applied (in continuous mode, or on a trigger)
- `withinTolerance`: within tolerance
- `notSignificant`: not significant yet
- `waitingPersist`: waiting for the change to persist
- `waitingInterval`: waiting between patches
- `waitingFiner`: waiting for more frames to confirm a finer correction
- `heldTerm`: misaligned in a term whose auto-correction is off
- `correctionDue`: a correction is due: recalibrate to apply it
- `applyDeferred`: the correction could not be applied yet
- `frameSize`: the frame's aspect ratio differs from the calibration's
- `eyesSwapped`: the camera gives its eyes in swapped halves of the frame (its firmware): nothing is corrected or stored
- `lowResolution`: the frame is too small to measure on (less than 640 px per eye): nothing is measured or corrected, the correction in force stays

#### RecalibrationReason.meaning *(property)*

```swift
public var meaning: String { get }
```

What the code means (status.json).

#### RecalibrationReason.description *(property)*

```swift
public var description: String { get }
```

The code (what `print` shows).

### RecalibrationUnavailable

```swift
public enum RecalibrationUnavailable: String, Sendable, CaseIterable, CustomStringConvertible {
    case mono = "mono" /// recalibration has no geometry for the calibration's lens model
    case lensModel = "lens_model"
}
```

Why recalibration is unavailable: `RecalibrationStatus/code` as a type (Python: RecalibrationUnavailable; status.json "unavailable"). Its raw value is the code.

- `mono`: the camera has one eye: there is nothing to align
- `lensModel`: recalibration has no geometry for the calibration's lens model

#### RecalibrationUnavailable.meaning *(property)*

```swift
public var meaning: String { get }
```

What the code means (status.json).

#### RecalibrationUnavailable.description *(property)*

```swift
public var description: String { get }
```

The code (what `print` shows).

## Region

### RegionStatus

```swift
public enum RegionStatus: Sendable, Equatable, Hashable {
    case supported
    case noSmallerSize
    case noInputSize
}
```

What a region plan made of the rectangle (Python: RegionStatus; contracts/region/ region_status.json). Every status but supported means the whole frame. Every calibration shows a region (a wide-angle one: a part of its view window); the retired id 1 (refused_wide_angle, last produced by 0.3.4) is never given.

- `supported`: The region runs (or the whole frame was asked for).
- `noSmallerSize`: The model runs only at listed sizes, none smaller than the whole frame's.
- `noInputSize`: The model declares no input size.

#### RegionStatus.name *(property)*

```swift
public var name: String { get }
```

The reference's name: "supported", "no_smaller_size", "no_input_size".

### RegionPlan

```swift
public struct RegionPlan: Sendable, Equatable
```

What a pipeline is built with to run a model on a region (Python: RegionPlan): build the model at modelInput (nil: the variant's own size) and give region to the pipeline (`PipelineConfig/roi`; nil: the whole frame).

#### RegionPlan.status *(property)*

```swift
public let status: RegionStatus
```

What the plan made of the rectangle.

#### RegionPlan.region *(property)*

```swift
public let region: InferenceRoi?
```

The region; nil: the whole frame.

#### RegionPlan.modelInput *(property)*

```swift
public let modelInput: ModelSize?
```

The model input that holds it; nil: the variant's own size.

### FrameRect

```swift
public struct FrameRect: Sendable, Equatable
```

A rectangle of the rectified frame, fractions of it (origin top left).

#### FrameRect.x *(property)*

```swift
public var x: Double
```

Left.

#### FrameRect.y *(property)*

```swift
public var y: Double
```

Top.

#### FrameRect.w *(property)*

```swift
public var w: Double
```

Width.

#### FrameRect.h *(property)*

```swift
public var h: Double
```

Height.

#### FrameRect.init *(initializer)*

```swift
public init(x: Double, y: Double, w: Double, h: Double)
```

A rectangle.

### planRegion

```swift
public func planRegion(_ rect: FrameRect?, model: String, variant: String, eyeSize: (width: Int32, height: Int32), engine: String? = nil, fullSize: ModelSize? = nil) throws(DepzError) -> RegionPlan
```

The model input and the region that run model / variant on rect of the frame, or on the whole frame (rect nil: a portrait eye gets the portrait input) (Python: plan_region). Pure: no download, no pipeline. eyeSize: one eye (width, height; only its aspect ratio matters); engine nil: the one an inference would take; fullSize: the whole frame's model input (the region's density; nil: the whole frame's own). A refusal is a status, never an error; an unknown model or variant: `not_found`; a bad eye size, rectangle or full size: `invalid_argument`.

## SourcePump

### SourceStats

```swift
public struct SourceStats: Sendable, Equatable
```

A source's counters (Python: SourceStats). All zero for a recording and a program's own source, and for a camera never opened.

#### SourceStats.framesCaptured *(property)*

```swift
public let framesCaptured: Int64
```

A camera: frames read from the device since the source was made (across a reopen).

#### SourceStats.framesLost *(property)*

```swift
public let framesLost: Int64
```

A camera: frames lost in the current stream (gaps in the driver's sequence; Linux only).

#### SourceStats.packetsWithoutTime *(property)*

```swift
public let packetsWithoutTime: Int64
```

A camera: packets without a timestamp (skipped).

#### SourceStats.framesSkippedAtStart *(property)*

```swift
public let framesSkippedAtStart: Int64
```

A camera: pictures of the current stream that carried the camera's calibration as a strip over the first lines (a Varius from firmware 8 on, a Varius V from 7 on, a Clarity from 2 on, a Minima from 5 on; else 0). Nobody gets them; they count in `framesCaptured`, not in `framesLost`.

### GrayImage

```swift
public struct GrayImage: Sendable, Equatable
```

A grayscale picture, rows packed (Python: decode_to_gray's array).

#### GrayImage.width *(property)*

```swift
public let width: Int32
```

Pixels.

#### GrayImage.height *(property)*

```swift
public let height: Int32
```

Rows.

#### GrayImage.pixels *(property)*

```swift
public let pixels: [UInt8]
```

width x height bytes, row after row.

### Fanout

```swift
public final class Fanout: @unchecked Sendable
```

A function a source calls for every frame its capture thread reads (`FrameSource/addFanout(_:)`); give it to `FrameSource/removeFanout(_:)` to take it off.

#### Fanout.fansOut *(property)*

```swift
public let fansOut: Bool
```

The source really calls it: it has a capture thread of its own (a camera, a realtime recording). False: registered, never called (an every-frame recording, a program's own source).

### SourceControls

```swift
public struct SourceControls
```

A source's camera controls (Python: the source's camera_controls handle).

#### SourceControls.all

```swift
public func all() throws(DepzError) -> [Control]
```

Every control with its value now (`FrameSource/listCameraControls()`).

#### SourceControls.get

```swift
public func get(_ name: String) throws(DepzError) -> Control
```

One control with its value now; an unknown one: `not_found`.

#### SourceControls.set

```swift
public func set(_ name: String, _ value: Double) throws(DepzError)
```

Writes the device at once, the value as a whole number (the SDK's exposures in ms, exposure_ms, exposure_min_ms and exposure_max_ms: as given). No control handle, or the camera refused it: `unavailable`; a storage control (pan_absolute, ...): `invalid_argument`.

## Stages

### CanvasLayout

```swift
public struct CanvasLayout: Sendable, Equatable
```

Where the rectified eye sits in a canvas (Python: CanvasLayout): the canvas scale, the valid region and its padding, the whole rectified frame at this scale when the canvas shows a part of it, the right eye's shift and the eye.

#### CanvasLayout.scale *(property)*

```swift
public let scale: Double
```

Canvas pixels per rectified-frame pixel.

#### CanvasLayout.validW *(property)*

```swift
public let validW: Int32
```

Width of the valid region, px.

#### CanvasLayout.validH *(property)*

```swift
public let validH: Int32
```

Height of the valid region, px.

#### CanvasLayout.padX *(property)*

```swift
public let padX: Int32
```

Left padding of the valid region, px.

#### CanvasLayout.padY *(property)*

```swift
public let padY: Int32
```

Top padding of the valid region, px.

#### CanvasLayout.eyeW *(property)*

```swift
public let eyeW: Int32
```

Width of one eye at this scale, px.

#### CanvasLayout.eyeH *(property)*

```swift
public let eyeH: Int32
```

Height of one eye at this scale, px.

#### CanvasLayout.frameX *(property)*

```swift
public let frameX: Int32
```

Column of the valid region's left edge inside the whole rectified frame at this scale; 0 when the canvas shows the whole frame.

#### CanvasLayout.frameY *(property)*

```swift
public let frameY: Int32
```

Row of the valid region's top edge inside the whole rectified frame.

#### CanvasLayout.frameW *(property)*

```swift
public let frameW: Int32
```

Width of the whole rectified frame at this scale; 0 when the canvas shows the whole frame.

#### CanvasLayout.frameH *(property)*

```swift
public let frameH: Int32
```

Height of the whole rectified frame; 0 when the canvas shows the whole frame.

#### CanvasLayout.rightShiftPx *(property)*

```swift
public let rightShiftPx: Int32
```

How far the right eye's window is moved to the left of the left eye's, px.

#### CanvasLayout.eye *(property)*

```swift
public let eye: Eye
```

The eye a monocular model sees, and depth and the point cloud are in.

#### CanvasLayout.canvasWidth *(property)*

```swift
public let canvasWidth: Int32
```

The canvas, px.

#### CanvasLayout.canvasHeight *(property)*

```swift
public let canvasHeight: Int32
```

The canvas, px.

#### CanvasLayout.isView *(property)*

```swift
public let isView: Bool
```

A wide-angle calibration's view window (C: is_view); else a pinhole canvas.

#### CanvasLayout.isBorderReplicate *(property)*

```swift
public let isBorderReplicate: Bool
```

The border is replicated, not black.

#### CanvasLayout.roi *(property)*

```swift
public var roi: (x: Double, y: Double, w: Double, h: Double)? { get }
```

The part of the rectified frame the valid region covers, fractions of the frame (x, y, w, h); nil when it is the whole frame.

### StageGeometry

```swift
public struct StageGeometry: Sendable, Equatable
```

What the pipeline tells its stages before the first frame and after each change of geometry (Python: StageGeometry).

#### StageGeometry.canvasWidth *(property)*

```swift
public let canvasWidth: Int32
```

Width of the canvases a stage gets, px.

#### StageGeometry.canvasHeight *(property)*

```swift
public let canvasHeight: Int32
```

Height of the canvases a stage gets, px.

#### StageGeometry.fx *(property)*

```swift
public let fx: Double
```

The canvas's focal length along x, px, of `eye`; NaN when not known.

#### StageGeometry.fy *(property)*

```swift
public let fy: Double
```

Focal length along y, px; NaN as fx.

#### StageGeometry.cx *(property)*

```swift
public let cx: Double
```

Principal point x, px; NaN as fx.

#### StageGeometry.cy *(property)*

```swift
public let cy: Double
```

Principal point y, px; NaN as fx.

#### StageGeometry.baselineM *(property)*

```swift
public let baselineM: Double
```

The stereo baseline, metres; NaN for one eye or when not known.

#### StageGeometry.eyeRotationsDeg *(property)*

```swift
public let eyeRotationsDeg: [Int32]
```

How the source turned the left and the right eye (a Varius V); [0, 0] otherwise.

#### StageGeometry.eyesSwapped *(property)*

```swift
public let eyesSwapped: Bool
```

The source took the eyes from swapped halves (the Ultra Short Varius V).

#### StageGeometry.isStereo *(property)*

```swift
public let isStereo: Bool
```

Two eyes.

#### StageGeometry.isRectified *(property)*

```swift
public let isRectified: Bool
```

The eyes are rectified (false: as captured).

#### StageGeometry.eye *(property)*

```swift
public let eye: Eye
```

The eye the intrinsics, depth and the point cloud are in.

#### StageGeometry.layout *(property)*

```swift
public let layout: CanvasLayout?
```

Where the rectified eye sits in the canvas; nil when the pipeline does not rectify.

#### StageGeometry.pxPerRadX *(property)*

```swift
public let pxPerRadX: Double
```

On a latitude-longitude canvas, its pixels per radian of longitude; NaN on a pinhole one.

#### StageGeometry.pxPerRadY *(property)*

```swift
public let pxPerRadY: Double
```

On a latitude-longitude canvas, its pixels per radian of latitude; NaN on a pinhole one.

#### StageGeometry.hasIntrinsics *(property)*

```swift
public var hasIntrinsics: Bool { get }
```

fx, fy, cx and cy are known.

### CanvasRequest

```swift
public struct CanvasRequest: Sendable, Equatable
```

The canvas a stage asks the pipeline to rectify onto (Python: CanvasRequest): the stages of one pipeline must agree on size, region and shift (start fails with `invalid_argument` otherwise); the eyes are their union.

#### CanvasRequest.width *(property)*

```swift
public let width: Int32
```

The canvas, px (a model's input).

#### CanvasRequest.height *(property)*

```swift
public let height: Int32
```

The canvas, px.

#### CanvasRequest.eyes *(property)*

```swift
public let eyes: Set<Eye>
```

The eyes: left, right or both (only the right: a monocular model, depth and the point cloud then in that eye's rectified frame).

#### CanvasRequest.region *(property)*

```swift
public let region: InferenceRoi?
```

A region of the rectified frame; nil: all of it.

#### CanvasRequest.rightShiftPx *(property)*

```swift
public let rightShiftPx: Int32
```

Both eyes only: the right eye's window this many px to the left.

#### CanvasRequest.init *(initializer)*

```swift
public init(width: Int32, height: Int32, eyes: Set<Eye> = [.left, .right], region: InferenceRoi? = nil, rightShiftPx: Int32 = 0) throws(DepzError)
```

A request; refused as the reference refuses it (`invalid_argument`): a side below 1, no eye or an unknown one, a negative shift, a shift without both eyes.

#### CanvasRequest.eye *(property)*

```swift
public var eye: Eye { get }
```

The eye of the request: right when it asks for the right eye alone, else left.

### OwnStage

```swift
public protocol OwnStage: AnyObject, Sendable
```

A program's own pipeline stage (Python: a Stage subclass): wrapped in a `CustomStage` it is given to a `Pipeline` as any stage. The library calls it from the pipeline's threads, one call at a time. What it throws fails that call: a `DepzError` with its code, another error as `internal` naming its type; a failing process drops that frame only.

#### OwnStage.prepare

```swift
public func prepare(_ geometry: StageGeometry) throws
```

#### OwnStage.info

```swift
public func info() throws -> JSONValue?
```

#### OwnStage.reset

```swift
public func reset()
```

#### OwnStage.requestedCanvas

```swift
public func requestedCanvas() throws -> CanvasRequest?
```

#### OwnStage.warmup

```swift
public func warmup() throws
```

#### OwnStage.controls *(property)*

```swift
public var controls: [Control] { get }
```

#### OwnStage.setControl

```swift
public func setControl(_ name: String, _ value: ControlValue) throws
```

### CustomStage

```swift
public final class CustomStage: Stage, @unchecked Sendable
```

A program's `OwnStage` as a `Stage` (C: depz_stage_create).

#### CustomStage.own *(property)*

```swift
public let own: any OwnStage
```

The program's stage.

#### CustomStage.init *(initializer)*

```swift
public init(_ own: any OwnStage) throws(DepzError)
```

## View

### ViewRequest

```swift
public struct ViewRequest: Sendable, Equatable
```

The view window asked of a wide-angle calibration (Python: ViewRequest; the pipeline's scope "view"): its size `coverage` (0 the smallest window, a 40 degree diagonal; 1 the lens's whole common field; clamped to 0 ... 1), its centre's `azimuthDeg` and `elevationDeg`, and the `projection` ("auto", "plane", "cylinder", "sphere" (stereo), "stereographic" (mono)). A number that is not finite or another projection: `invalid_argument`. `Calibration/withCanvas(width:height:eyeSize:roi:rightShiftPx:eye:view:)` solves it.

#### ViewRequest.coverage *(property)*

```swift
public let coverage: Double
```

The size asked for, clamped to 0 ... 1.

#### ViewRequest.azimuthDeg *(property)*

```swift
public let azimuthDeg: Double
```

The window centre's azimuth, degrees (towards +X).

#### ViewRequest.elevationDeg *(property)*

```swift
public let elevationDeg: Double
```

The window centre's elevation, degrees (up is +).

#### ViewRequest.projection *(property)*

```swift
public let projection: String
```

"auto" or one of `ViewGeometry/projections`.

#### ViewRequest.init *(initializer)*

```swift
public init(coverage: Double = 1.0, azimuthDeg: Double = 0.0, elevationDeg: Double = 0.0, projection: String = "auto") throws(DepzError)
```

A window request; the defaults are the whole field straight ahead, the projection the camera's.

### ViewWindow

```swift
public struct ViewWindow: Sendable, Equatable
```

A solved view window (Python: the view module's Window): what maps its pixels to rays. Its `projection`, whether it is a stereo pair's, the canvas size, its centre's angles `theta0` and `phi0` (radians), the angular `pitch` at the centre (radians per pixel, both axes), the `coverage` and its angles through the centre `hRad` and `vRad`; the whole window's size `frameWidth` x `frameHeight` and the images' top-left pixel in it `x0`, `y0` (a region of the window; else the images' size and 0, 0).

#### ViewWindow.projection *(property)*

```swift
public let projection: String
```

"plane", "cylinder", "sphere" or "stereographic".

#### ViewWindow.stereo *(property)*

```swift
public let stereo: Bool
```

A stereo pair's window (rows are epipolar planes).

#### ViewWindow.width *(property)*

```swift
public let width: Int32
```

Canvas width, pixels.

#### ViewWindow.height *(property)*

```swift
public let height: Int32
```

Canvas height, pixels.

#### ViewWindow.theta0 *(property)*

```swift
public let theta0: Double
```

The centre's azimuth, radians (stereo: clamped).

#### ViewWindow.phi0 *(property)*

```swift
public let phi0: Double
```

The centre's elevation, radians, in (-pi, pi].

#### ViewWindow.pitch *(property)*

```swift
public let pitch: Double
```

Radians per pixel at the centre, both axes.

#### ViewWindow.coverage *(property)*

```swift
public let coverage: Double
```

The size asked for, 0 ... 1.

#### ViewWindow.hRad *(property)*

```swift
public let hRad: Double
```

The window's angle across, through its centre, radians.

#### ViewWindow.vRad *(property)*

```swift
public let vRad: Double
```

The window's angle up-down, through its centre, radians.

#### ViewWindow.frameWidth *(property)*

```swift
public let frameWidth: Int32
```

The whole window's width, pixels (a region's whole frame; else the canvas's).

#### ViewWindow.frameHeight *(property)*

```swift
public let frameHeight: Int32
```

The whole window's height, pixels.

#### ViewWindow.x0 *(property)*

```swift
public let x0: Int32
```

The images' left column in the whole window (a region's; else 0).

#### ViewWindow.y0 *(property)*

```swift
public let y0: Int32
```

The images' top row in the whole window.

#### ViewWindow.cx *(property)*

```swift
public var cx: Double { get }
```

The centre column on the images (pixel centres at whole numbers).

#### ViewWindow.cy *(property)*

```swift
public var cy: Double { get }
```

The centre row on the images.

#### ViewWindow.dRad *(property)*

```swift
public var dRad: Double { get }
```

sqrt(H^2 + V^2), radians.

#### ViewWindow.depthKind *(property)*

```swift
public var depthKind: String { get }
```

"z" on a plane, else "range".

### ViewGeometry

```swift
public struct ViewGeometry: Sendable
```

The view window of a packet (`FramePacket/view`) or a calibration's canvas (`Calibration/view()`) on a wide-angle camera (fisheye, EUCM, splined; Python: ViewGeometry): which part of the lens's field the rectified images, the disparity, the depth and the point cloud cover, and how their pixels map to directions. nil on a pinhole calibration (no window).

Directions are rays of the camera frame, which the window does not move: a stereo pair's rectified frame (the left camera's centre, X along the baseline towards the right camera, Y down, Z forward), a mono camera's own frame. Canvas pixel centres at whole numbers.

#### ViewGeometry.projections *(static property)*

```swift
public static let projections
```

The projections a window can be: plane, cylinder, sphere (stereo), stereographic (mono), in the C ABI's order (DEPZ_VIEW_PLANE = 1 ...).

#### ViewGeometry.projection *(property)*

```swift
public let projection: String
```

What the canvas is.

#### ViewGeometry.azimuthDeg *(property)*

```swift
public let azimuthDeg: Double
```

The window centre's azimuth, degrees (towards +X).

#### ViewGeometry.elevationDeg *(property)*

```swift
public let elevationDeg: Double
```

The window centre's elevation, degrees (up is +).

#### ViewGeometry.coverage *(property)*

```swift
public let coverage: Double
```

The size asked for: 0 the smallest window, 1 the lens's whole common field.

#### ViewGeometry.width *(property)*

```swift
public let width: Int32
```

Canvas width, pixels.

#### ViewGeometry.height *(property)*

```swift
public let height: Int32
```

Canvas height, pixels.

#### ViewGeometry.hFovDeg *(property)*

```swift
public let hFovDeg: Double
```

The window's angle across, through its centre, degrees.

#### ViewGeometry.vFovDeg *(property)*

```swift
public let vFovDeg: Double
```

The window's angle up-down, through its centre, degrees.

#### ViewGeometry.dFovDeg *(property)*

```swift
public let dFovDeg: Double
```

sqrt(H^2 + V^2), degrees: the size the coverage is linear in.

#### ViewGeometry.pxPerDeg *(property)*

```swift
public let pxPerDeg: Double
```

Canvas pixels per degree at the window centre (both axes).

#### ViewGeometry.lensPxPerDeg *(property)*

```swift
public let lensPxPerDeg: Double
```

The left eye's raw pixels per degree in the same direction (NaN: not seen); above `pxPerDeg` the window magnifies beyond what the sensor resolves.

#### ViewGeometry.validFraction *(property)*

```swift
public let validFraction: Double
```

The share of the window's pixels every eye sees (`mask`).

#### ViewGeometry.edgeAccuracy *(property)*

```swift
public let edgeAccuracy: Double?
```

Stereo: the depth accuracy at the window's worst seen pixel as a share of straight ahead's; nil for a mono camera.

#### ViewGeometry.edgeWarning *(property)*

```swift
public let edgeWarning: Bool
```

The edge accuracy is below edge_accuracy_warn of contracts/view/view.json.

#### ViewGeometry.depthKind *(property)*

```swift
public let depthKind: String
```

"z": the distance along the window's axis (a plane); "range": from the eye's centre along the pixel's ray.

#### ViewGeometry.isStereo *(property)*

```swift
public let isStereo: Bool
```

A stereo pair's window.

#### ViewGeometry.baselineM *(property)*

```swift
public let baselineM: Double
```

The baseline, metres (NaN for a mono camera).

#### ViewGeometry.rightShiftPx *(property)*

```swift
public let rightShiftPx: Int32
```

The disparity offset the right eye's window was moved by (0 without).

#### ViewGeometry.mask *(property)*

```swift
public let mask: [UInt8]
```

height x width, row by row: 1 where every eye sees the pixel (no depth outside), else 0.

#### ViewGeometry.window *(property)*

```swift
public let window: ViewWindow
```

The solved window.

#### ViewGeometry.outlineLeftPx *(property)*

```swift
public let outlineLeftPx: [(x: Float, y: Float)]
```

The window's border in the raw left eye, pixels, NaN where the eye does not see it: what a mini map draws.

#### ViewGeometry.eyeSize *(property)*

```swift
public let eyeSize: (width: Int32, height: Int32)
```

The raw eye the outline is in.

#### ViewGeometry.azimuthRangeDeg *(property)*

```swift
public let azimuthRangeDeg: (min: Double, max: Double)
```

Where the window's centre can be turned to in azimuth, degrees: the lens's common field at elevation 0 (a stereo pair's within +-89); what an Azimuth slider spans (Python: azimuth_range_deg).

#### ViewGeometry.elevationRangeDeg *(property)*

```swift
public let elevationRangeDeg: (min: Double, max: Double)
```

Where the window's centre can be turned to in elevation, degrees, at azimuth 0 (Python: elevation_range_deg).

#### ViewGeometry.modelReachDeg *(property)*

```swift
public let modelReachDeg: Double?
```

The smallest off-axis angle (degrees, over the eyes) at which a lens model of the calibration turns back (a fit extrapolated past the corners its calibration saw); nil when none does within 179.5 degrees (Python: model_reach_deg).

#### ViewGeometry.pastModelReach *(property)*

```swift
public let pastModelReach: Bool
```

The window shows directions past `modelReachDeg` in that eye: its picture there is not mapped by the lens model (a viewer warns; Python: past_model_reach).

#### ViewGeometry.pixelToRay

```swift
public func pixelToRay(_ u: Double, _ v: Double) throws(DepzError) -> (x: Double, y: Double, z: Double)
```

The unit ray (x, y, z) of canvas pixel (u, v), camera frame (Python: pixel_to_ray).

#### ViewGeometry.rayToPixel

```swift
public func rayToPixel(_ ray: (x: Double, y: Double, z: Double)) throws(DepzError) -> (u: Double, v: Double)?
```

The canvas pixel (u, v) of a ray of the camera frame (any length); nil where the window's projection does not reach it (behind a plane, a stereo azimuth of 90 degrees or more, the stereographic antipode). It may lie outside the canvas: check 0 <= u < width (Python: ray_to_pixel, NaN there).

#### ViewGeometry.disparityToRange

```swift
public func disparityToRange(_ disparity: Double, _ u: Double, _ v: Double) throws(DepzError) -> Double
```

The range in metres from the left eye's centre along the ray of pixel (u, v) for a disparity in canvas pixels (the true one); NaN where there is none (Python: disparity_to_range). A mono window: `unavailable`.
