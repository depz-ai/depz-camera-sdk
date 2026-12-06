<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- GENERATED from Sources/DepzCameraSdk/*.swift. Do not edit. -->
# API reference

Generated from the public Swift surface of `DepzCameraSdk` (SwiftPM) under
`Sources/DepzCameraSdk/`; the names follow the Python SDK's in Swift's style (the README's
name map lists every one that changed). Edit the `///` comments in the sources, not this file.

## Contents

- **Pipeline (run, record, replay)**: [`Streams`](#streams), [`DropPolicy`](#droppolicy), [`RecalibrationConfig`](#recalibrationconfig), [`PipelineConfig`](#pipelineconfig), [`ErrorInfo`](#errorinfo), [`PipelineInfo`](#pipelineinfo), [`Pipeline`](#pipeline), [`RecordingResult`](#recordingresult), [`RecordingStatus`](#recordingstatus), [`Recording`](#recording), [`Replay`](#replay)
- **Sources**: [`SourceInfo`](#sourceinfo), [`FrameSource`](#framesource), [`ReplayMode`](#replaymode), [`MkvSource`](#mkvsource), [`CameraSource`](#camerasource), [`ReplayInfo`](#replayinfo)
- **Inference (models and the depth stage)**: [`Inference`](#inference), [`downloadModel`](#downloadmodel), [`InferenceInfo`](#inferenceinfo-1), [`buildInference`](#buildinference), [`Stage`](#stage), [`DepthStage`](#depthstage), [`InputSizeKind`](#inputsizekind), [`ModelSize`](#modelsize), [`RegionLimits`](#regionlimits), [`ModelSupport`](#modelsupport), [`modelSupport`](#modelsupport-1), [`inputSizeSupport`](#inputsizesupport), [`parseEngineSlug`](#parseengineslug), [`modelFiles`](#modelfiles), [`defaultModel`](#defaultmodel)
- **Frames**: [`PixelFormat`](#pixelformat), [`ImageKind`](#imagekind), [`ImageView`](#imageview), [`InferenceRoi`](#inferenceroi), [`FrameTiming`](#frametiming), [`Eye`](#eye), [`FramePacket`](#framepacket), [`RawFrame`](#rawframe)
- **Cameras**: [`CameraState`](#camerastate), [`CameraStatus`](#camerastatus), [`CaptureMode`](#capturemode), [`CameraInfo`](#camerainfo), [`scanCameras`](#scancameras), [`findCamera`](#findcamera), [`CameraModel`](#cameramodel), [`cameraModel`](#cameramodel-1), [`cameraFamilyModes`](#camerafamilymodes)
- **Calibrations**: [`Calibration`](#calibration)
- **Controls (settings by name)**: [`ControlType`](#controltype), [`ControlValue`](#controlvalue), [`EnumMember`](#enummember), [`Control`](#control), [`ControlScope`](#controlscope), [`ControlSet`](#controlset), [`cameraFamilyControls`](#camerafamilycontrols)
- **Settings and entry points**: [`RecalibrationMode`](#recalibrationmode), [`Settings`](#settings), [`configure`](#configure), [`currentSettings`](#currentsettings), [`version`](#version), [`apiVersion`](#apiversion), [`hostClockNs`](#hostclockns), [`cacheDir`](#cachedir)
- **Errors**: [`DepzError`](#depzerror), [`ErrorCode`](#errorcode)
- **JSON values**: [`JSONValue`](#jsonvalue)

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
public enum DropPolicy: Sendable, Equatable, Hashable {
    case oldest
    case block
}
```

What a full output queue does.

- `oldest`: Drops its oldest frame.
- `block`: The pipeline waits for the consumer.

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

#### RecalibrationConfig.init *(initializer)*

```swift
public init(mode: RecalibrationMode? = nil, persist: Bool = true, webCopy: Bool = true, heldTerms: UInt32 = 0)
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

#### PipelineConfig.init *(initializer)*

```swift
public init(streams: Streams? = nil, maxOutputQueue: Int32 = 4, pipelineDepth: Int32? = nil, outputDropPolicy: DropPolicy? = nil, photoMode: Bool = false, recalibration: RecalibrationConfig? = nil, roi: InferenceRoi? = nil, disparityOffsetPx: Int32 = 0, noFramesAfterS: Double? = 10.0, canvasSize: (width: Int32, height: Int32)? = nil, monoEye: Eye? = nil)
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

### Pipeline

```swift
public final class Pipeline
```

A source and its stages (Python: Pipeline). Frames are pulled with `get(timeout:)`. One consumer: not shared between threads.

#### Pipeline.atEOF *(property)*

```swift
public private(set) var atEOF
```

A replay played to its end and every frame of it taken.

#### Pipeline.init *(initializer)*

```swift
public init(source: FrameSource, stages: [Stage] = [], config: PipelineConfig = PipelineConfig()) throws(DepzError)
```

A pipeline on a source with its stages, run in this order on every frame. The pipeline holds its own references: the source and the stages may go. No I/O.

#### Pipeline.start

```swift
public func start() throws(DepzError)
```

Opens the source and prepares the stages (the depth stage warms its engine up). Blocks. Once per pipeline.

#### Pipeline.get

```swift
public func get(timeout: Duration? = nil) throws(DepzError) -> FramePacket?
```

The next frame, waiting up to timeout (nil: no limit). nil: nothing in time, not running, or a finite source at its end with every frame taken (`atEOF`).

#### Pipeline.stop

```swift
public func stop() throws(DepzError)
```

Closes the source and stops the SDK's threads of this pipeline. Frames still held stay valid.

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

A recording under way (Python: RecordingStatus).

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

### Recording

```swift
public struct Recording
```

Recording the pipeline's source, the camera's own bytes, to an MKV file (Python: pipeline.recording). One recording per pipeline at a time.

#### Recording.start

```swift
public func start(_ path: String, cameraControls: [String: JSONValue]? = nil) throws(DepzError)
```

Starts recording on the running pipeline; cameraControls: the controls the file starts with (nil: as the camera reports them).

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

### FrameSource

```swift
public class FrameSource
```

A source of frames a pipeline runs on (Python: FrameSource). The SDK's own: `MkvSource`, `CameraSource`. One consumer at a time: not shared between threads.

#### FrameSource.atEOF *(property)*

```swift
public internal(set) var atEOF
```

The end of a finite source was reached (a recording that does not loop).

#### FrameSource.isLive *(property)*

```swift
public var isLive: Bool { get }
```

A live camera (else a recording).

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
public init(_ camera: CameraInfo, modeSlug: String? = nil, eyeSize: (width: Int32, height: Int32)? = nil) throws(DepzError)
```

modeSlug: a `CaptureMode` slug, nil: the camera's default; eyeSize: the eye size delivered, nil: the camera's rule.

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

### downloadModel

```swift
public func downloadModel(_ slug: String, _ variant: String, engine: String? = nil) throws(DepzError) -> [String]
```

Fetches the files a model runs into the cache (Python: download_model), so that buildInference needs no network; the files' paths, the entry point first ([] for a classical matcher). A failed download: `download_failed`, nothing cached.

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

### buildInference

```swift
public func buildInference(_ slug: String, _ variant: String, engine: String? = nil, inputSize: (width: Int32, height: Int32)? = nil) throws(DepzError) -> Inference
```

A model of the catalog (contracts/models.json: slug "sgbm", "lightstereo", ...; its variant) on an engine (nil: the SDK's choice) at an input size (nil: the variant's own; a classical matcher takes any). Downloads it on first use (Python: build_inference).

### Stage

```swift
public class Stage: @unchecked Sendable
```

A stage of a pipeline (Python: Stage). The SDK's own: `DepthStage`.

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
public func defaultModel(engine: String?) throws(DepzError) -> (family: String, variant: String)?
```

The model to run on engine when nobody chooses one, on this host: (family, variant), or nil when there is no default for it here (Python: default_model). A recommendation only.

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
}
```

The images of a frame.

- `raw`: A grabbed frame decoded (side by side for stereo).
- `disparity`: Canvas pixels, Float; valid above 0.1 px.
- `depth`: Metres, Float; 0 = no depth.
- `pointCloud`: Metres, XYZ Float.

### ImageView

```swift
public struct ImageView: @unchecked Sendable
```

An image of a frame, read in place: it keeps its frame alive, and its bytes are never written again.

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

#### FrameTiming.rowExposureNs

```swift
public func rowExposureNs(_ y: Int32) -> (start: Int64, end: Int64)
```

When row y was exposed: (start, end), ns.

### Eye

```swift
public enum Eye: Sendable, Equatable, Hashable {
    case left
    case right
}
```

The eye depth and the point cloud are in.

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
public var roi: InferenceRoi? { get }
```

The region the model ran on, when any.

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

The grab counter (1 for the first grab, never reset).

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

#### RawFrame.payload

```swift
public func payload() throws(DepzError) -> [UInt8]
```

The bytes as the camera sent them (MJPEG or YUYV, by the mode's fourcc), copied.

#### RawFrame.image

```swift
public func image() throws(DepzError) -> ImageView?
```

The decoded frame (side by side for stereo).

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

#### CameraInfo.eyeRotationDeg *(property)*

```swift
public var eyeRotationDeg: Int32 { get }
```

0, 90, -90 (a Varius V).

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
public func scanCameras() throws(DepzError) -> [CameraStatus]
```

Every attached DEPZ camera, usable or not, with why not (Python: scan_cameras).

### findCamera

```swift
public func findCamera(_ serial: String? = nil) throws(DepzError) -> CameraInfo
```

The attached camera with this serial (letter case ignored); nil: the first usable one. None found: `camera_not_found` (Python: find_camera).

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

The family's firmware image, or "varius_v".

#### CameraModel.usbPid *(property)*

```swift
public let usbPid: String
```

4 lower-case hex digits.

#### CameraModel.eyeRotationDeg *(property)*

```swift
public let eyeRotationDeg: Int32
```

0, 90, -90 (a Varius V).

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

The rectified focal length at the image size, px (latitude-longitude: px per radian).

#### Calibration.focalCanvasPx *(property)*

```swift
public var focalCanvasPx: Double { get }
```

The canvas's focal length; NaN without a canvas.

#### Calibration.rangeFactorM *(property)*

```swift
public var rangeFactorM: Double? { get }
```

focal x baseline / image width (Python: range_factor_m); nil unless stereo and above 0.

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

### ControlScope

```swift
public enum ControlScope: Sendable, Equatable, Hashable, CustomStringConvertible {
    case pipeline
    case calibration
    case camera
    case inference
    case filter(String)
    case stage(String)
}
```

The controls one owner of a pipeline has (Python: the scope of pipeline.controls(scope)).

- `inference`: The depth stage's model.
- `filter`: A filter of the depth stage, by its slug.
- `stage`: A program's own stage, by its name.

#### ControlScope.init *(initializer)*

```swift
public init(_ name: String) throws(DepzError)
```

A scope by its name: "pipeline", "calibration", "camera", "inference", "filter:<slug>", "stage:<name>"; another: `not_found`.

#### ControlScope.description *(property)*

```swift
public var description: String { get }
```

A short text for logs (what `print` shows).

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

- `off`: Does not measure, correct or restore: the factory calibration.
- `manual`: Measures; corrects only on a trigger.
- `continuous`: Measures and corrects by itself.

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

#### Settings.calibrationWeb *(property)*

```swift
public var calibrationWeb: String
```

Server of the calibration web API; "": never ask the web.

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

#### Settings.init *(initializer)*

```swift
public init(cacheDir: String? = nil, calibrationWeb: String = "https://depz.ai", correctionStore: Bool = true, recalibration: RecalibrationMode? = nil, recalibrationHeldTerms: UInt32 = 0)
```

Settings; every argument has the SDK's default.

#### Settings.fromEnvironment

```swift
public static func fromEnvironment() throws(DepzError) -> Settings
```

The defaults with the DEPZ_* variables of the environment applied (depz_config_from_env).

### configure

```swift
public func configure(_ settings: Settings)
```

Puts the settings in force for what is made from now on (Python: configure). What was made before keeps the context it was made with.

### currentSettings

```swift
public func currentSettings() -> Settings
```

The settings in force (Python: current_settings).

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

A short English line for logs, never for people. Given empty: the code's meaning.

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
}
```

A stable error code (contracts/errors.json). Its frozen value is the C status; `name` is its name ("camera_busy").

- `aborted`: an operation was cancelled on request (an inference aborted by stop); not a fault
- `downloadFailed`: a model download failed (network, HTTP status, truncated file, a slug the registry does not resolve, a file or archive whose size or SHA-256 is not the declared one)
- `legacyCamera`: the camera has old firmware without its calibration (the legacy-v1 firmware); it is used once its firmware is updated
- `invalidSerial`: the camera's serial is not a valid DEPZ serial (a catalog prefix + 8 characters), or its USB product id is not the one of the serial's variant
- `unrecognisedCamera`: the camera's name or USB serial number is not of the form a DEPZ camera has, and it is not old firmware either
- `cameraNotFound`: no DEPZ camera is attached, or none with the requested serial
- `cameraBusy`: the camera did not open after retries: another program holds it, or its USB connection is in a wedged state
- `cameraPermissionDenied`: the system refused this program access to the camera (Linux: no permission on its video device; Windows: camera access is off in the privacy settings)
- `noCalibration`: the camera has no calibration (number 0), or none of its sources gave one that can be read
- `unsupportedScheme`: the camera carries a calibration of a scheme this SDK cannot use
- `unknownCameraFamily`: the camera names a camera family this SDK does not know
- `usbBandwidth`: not enough USB bandwidth for this mode: too many cameras on this USB hub/controller, or the mode needs more than the port gives (not another program holding the camera)
- `noFrames`: a live source delivers no frames although its stream is open (reported while the pipeline runs; nothing is restarted)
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
- `unsupportedPlatform`: writing a camera's firmware or calibration is not available on this operating system yet (Windows: until that path is verified on hardware); nothing was written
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
- `engineDeviceLost`: the device under an inference engine failed during a run (a DirectML device removed or reset, a CUDA error that leaves the context unusable): the engine is dead, every later run of it fails the same, and nothing is re-created by the SDK; the program makes a new engine when it chooses to. details: engine, cause (the runtime's first line)

#### ErrorCode.name *(property)*

```swift
public var name: String { get }
```

The code's name as in errors.json ("camera_busy").

#### ErrorCode.meaning *(property)*

```swift
public var meaning: String { get set }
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
