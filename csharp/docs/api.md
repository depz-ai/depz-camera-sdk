<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- GENERATED from src/Depz.Camera.Sdk/*.cs. Do not edit. -->
# API reference

Generated from the public C# surface of `Depz.Camera.Sdk` (NuGet) under
`src/Depz.Camera.Sdk/`; the names follow the Python SDK's, one by one. Edit the `///`
comments in the sources, not this file.

## Contents

- **Pipeline (run, record, replay)**: [`Streams`](#streams), [`DropPolicy`](#droppolicy), [`PipelineConfig`](#pipelineconfig), [`PipelineInfo`](#pipelineinfo), [`FilterInfo`](#filterinfo), [`PipelineMetrics`](#pipelinemetrics), [`ErrorInfo`](#errorinfo), [`Pipeline`](#pipeline), [`RecordingOptions`](#recordingoptions), [`RecordingResult`](#recordingresult), [`RecordingStatus`](#recordingstatus), [`Recording`](#recording), [`Replay`](#replay)
- **Stages**: [`StageGeometry`](#stagegeometry), [`CanvasRequest`](#canvasrequest), [`StageFrame`](#stageframe), [`Stage`](#stage), [`DepthStage`](#depthstage)
- **Sources**: [`SourceInfo`](#sourceinfo), [`SourceStats`](#sourcestats), [`FrameSource`](#framesource), [`GrayImage`](#grayimage), [`ReplayMode`](#replaymode), [`MkvSource`](#mkvsource), [`CameraSource`](#camerasource), [`CameraControls`](#cameracontrols), [`SourceImage`](#sourceimage), [`CustomFrameSource`](#customframesource)
- **Inference (models)**: [`InferenceSettings`](#inferencesettings), [`ModelInfo`](#modelinfo), [`ModelVariantInfo`](#modelvariantinfo), [`EngineInfo`](#engineinfo), [`RegionLimits`](#regionlimits), [`ModelSupport`](#modelsupport), [`InferenceInfo`](#inferenceinfo), [`RunningEngineInfo`](#runningengineinfo), [`EngineCacheStatus`](#enginecachestatus), [`EnginePack`](#enginepack), [`EnginePackComponent`](#enginepackcomponent), [`EnginePacks`](#enginepacks), [`EngineCpus`](#enginecpus), [`EngineOptions`](#engineoptions), [`EngineInstallOptions`](#engineinstalloptions), [`RegionStatus`](#regionstatus), [`RegionPlan`](#regionplan), [`DepzInference`](#depzinference), [`Inference`](#inference)
- **Engines**: [`TensorType`](#tensortype), [`TensorSpec`](#tensorspec), [`Tensor`](#tensor), [`EngineSession`](#enginesession), [`InferenceEngine`](#inferenceengine), [`ModelSession`](#modelsession), [`EngineOutputs`](#engineoutputs), [`DepthInferenceBase`](#depthinferencebase)
- **Frames**: [`PixelFormat`](#pixelformat), [`ImageKind`](#imagekind), [`ImageView`](#imageview), [`FrameTiming`](#frametiming), [`UvcFrameTime`](#uvcframetime), [`CameraFrameRecord`](#cameraframerecord), [`RawFrame`](#rawframe), [`Eye`](#eye), [`Intrinsics`](#intrinsics), [`FramePacket`](#framepacket), [`InferenceRoi`](#inferenceroi)
- **Cameras**: [`CameraState`](#camerastate), [`AttachedCamera`](#attachedcamera), [`SystemInfo`](#systeminfo), [`CameraStatus`](#camerastatus), [`ModeGeometry`](#modegeometry), [`CaptureMode`](#capturemode), [`LensModel`](#lensmodel), [`LensModelExtensions`](#lensmodelextensions), [`CalibrationSource`](#calibrationsource), [`CameraInfo`](#camerainfo), [`Calibration`](#calibration), [`CameraModel`](#cameramodel)
- **Controls**: [`ControlScope`](#controlscope), [`ControlType`](#controltype), [`EnumMember`](#enummember), [`Control`](#control), [`ControlSet`](#controlset)
- **Online recalibration**: [`RecalibrationMode`](#recalibrationmode), [`RecalibrationProfile`](#recalibrationprofile), [`RecalibrationState`](#recalibrationstate), [`RecalibrationGrade`](#recalibrationgrade), [`RecalibrationDistance`](#recalibrationdistance), [`RecalibrationReason`](#recalibrationreason), [`RecalibrationUnavailable`](#recalibrationunavailable), [`RecalibrationCodeExtensions`](#recalibrationcodeextensions), [`RecalibrationConfig`](#recalibrationconfig), [`Correction`](#correction), [`RecalibrationStatus`](#recalibrationstatus), [`RecalibrationEventKind`](#recalibrationeventkind), [`RecalibrationEvent`](#recalibrationevent), [`RecalibrationSample`](#recalibrationsample), [`Recalibration`](#recalibration)
- **Settings and entry points (DepzSdk)**: [`CorrectionTerms`](#correctionterms), [`LinuxBackend`](#linuxbackend), [`Settings`](#settings), [`DepzSdk`](#depzsdk)
- **Logging**: [`LogLevel`](#loglevel)
- **Errors**: [`DepzException`](#depzexception), [`ErrorCode`](#errorcode), [`ErrorCodeExtensions`](#errorcodeextensions)
- **Canvas**: [`CanvasLayout`](#canvaslayout), [`CanvasMap`](#canvasmap), [`EyeRectification`](#eyerectification), [`FramePacket`](#framepacket-1), [`Calibration`](#calibration-1)
- **Check**: [`CheckStatus`](#checkstatus), [`CheckItem`](#checkitem), [`CheckReport`](#checkreport), [`DepzInference`](#depzinference-1)
- **Filters**: [`FilterContext`](#filtercontext), [`Filter`](#filter)
- **PointTime**: [`Picture`](#picture), [`PointTime`](#pointtime-1), [`PointTimes`](#pointtimes), [`FramePacket`](#framepacket-2)
- **Progress**: [`ProgressStep`](#progressstep), [`ProgressState`](#progressstate), [`ProgressDetail`](#progressdetail), [`ProgressEvent`](#progressevent), [`ProgressCallback`](#progresscallback), [`ProgressMode`](#progressmode), [`DepzProgress`](#depzprogress)
- **UsbDevices**: [`DepzSdk`](#depzsdk-1)
- **View**: [`ViewRequest`](#viewrequest), [`ViewWindow`](#viewwindow), [`ViewGeometry`](#viewgeometry), [`FramePacket`](#framepacket-3), [`Calibration`](#calibration-2)

## Pipeline (run, record, replay)

### Streams

```csharp
public enum Streams
{
    None = 0,
    Raw = 1,
    Rectified = 2,
    Disparity = 4,
    Depth = 8,
    Cloud = 16,
}
```

A stream of FramePacket the pipeline can hand out (DEPZ_STREAM_* bits).

- `None`: No stream.
- `Raw`: The raw eyes.
- `Rectified`: The rectified eyes.
- `Disparity`: Disparity.
- `Depth`: Depth.
- `Cloud`: The point cloud.

### DropPolicy

```csharp
public enum DropPolicy
{
    DropOldest = 0,
    Block = 1,
}
```

What a full output queue does.

- `DropOldest`: Drops its oldest frame.
- `Block`: The pipeline waits for the consumer.

### PipelineConfig

```csharp
public sealed record PipelineConfig
```

How a Pipeline runs (Python: PipelineConfig).

#### PipelineConfig.Streams *(property)*

```csharp
public Streams? Streams { get; init; }
```

The streams handed out, taken as given; null: depth for a pipeline with stages, the rectified eyes without (the C ABI's 0).

#### PipelineConfig.MaxOutputQueue *(property)*

```csharp
public int MaxOutputQueue { get; init; } = 4
```

The output queue's length.

#### PipelineConfig.PipelineDepth *(property)*

```csharp
public int? PipelineDepth { get; init; }
```

Frames in flight; null: the SDK's rule.

#### PipelineConfig.OutputDropPolicy *(property)*

```csharp
public DropPolicy? OutputDropPolicy { get; init; }
```

What a full output queue does; null: the source's (Block for an every-frame replay, so a slow consumer loses no frame; DropOldest otherwise).

#### PipelineConfig.PhotoMode *(property)*

```csharp
public bool PhotoMode { get; init; }
```

Photo mode.

#### PipelineConfig.Recalibration *(property)*

```csharp
public RecalibrationConfig? Recalibration { get; init; }
```

null: the settings' rule (Settings.RecalibrationConfigFor).

#### PipelineConfig.Roi *(property)*

```csharp
public InferenceRoi? Roi { get; init; }
```

The region the depth stage runs on; null: the whole frame.

#### PipelineConfig.DisparityOffsetPx *(property)*

```csharp
public int DisparityOffsetPx { get; init; }
```

The disparity offset, px.

#### PipelineConfig.MonoEye *(property)*

```csharp
public Eye? MonoEye { get; init; }
```

The eye a mono model sees; null: left (a recording: the eye it recorded).

#### PipelineConfig.NoFramesAfterS *(property)*

```csharp
public double? NoFramesAfterS { get; init; } = 10.0
```

Report no_frames after this many seconds; null: never.

#### PipelineConfig.EngineStallAfterS *(property)*

```csharp
public double? EngineStallAfterS { get; init; } = DefaultEngineStallAfterS()
```

An engine run unfinished for this many seconds, or 20 times the measured run if longer, ends the pipeline with EngineStalled (a GPU driver hang); null: never (0 or NaN: InvalidArgument). Default: the C config's, 30 s.

#### PipelineConfig.CanvasSize *(property)*

```csharp
public (int Width, int Height)? CanvasSize { get; init; }
```

The canvas when no stage asks for one; null: the eye's capture size.

### PipelineInfo

```csharp
public sealed record PipelineInfo(bool IsRunning, string Model, string Variant, string Engine, int InputWidth, int InputHeight, Streams Streams, InferenceRoi? Roi)
```

What the pipeline runs (Python: PipelineInfo).

#### PipelineInfo.ModelLabel *(property)*

```csharp
public string ModelLabel { get; init; } = ""
```

The model's display name ("SGBM (360x640)", "lite-any-stereo on onnx-cpu"); "" without a model (Python: PipelineInfo.model_label).

#### PipelineInfo.MonoEyeApplies *(property)*

```csharp
public bool MonoEyeApplies { get; init; }
```

A monocular model runs on a stereo source: `PipelineConfig.MonoEye` chooses the eye it sees. False on a source of one eye (a mono camera, a single-eye mode or recording): there is no eye to choose and MonoEye is ignored (kept, so a preference recorded on a stereo camera does not break the replay of a one-eye source). Python: PipelineInfo.mono_eye_applies.

#### PipelineInfo.DepthScaleKind *(property)*

```csharp
public string DepthScaleKind { get; init; } = "metric"
```

What the depth of this run is: "metric" (metres: a stereo model, a metric monocular model given the canvas's focal length, or no depth stage), "relative" (the right order but no metres: Depth Anything at its defaults, Metric3D on a canvas without a focal length) or "user_scaled" (a monocular model's depth_scale / depth_offset are not their defaults: `DepthStage.FitDepthScale`, or set). Python: PipelineInfo.depth_scale_kind.

#### PipelineInfo.InputSize *(property)*

```csharp
public (int Height, int Width) InputSize { get; }
```

The model's input, (Height, Width) pixels; without a model, the canvas (Python: PipelineInfo.input_size, in its order).

#### PipelineInfo.CanvasIntrinsics *(property)*

```csharp
public Intrinsics? CanvasIntrinsics { get; init; }
```

The pinhole intrinsics of the images the pipeline delivers now (as FramePacket.Intrinsics); null until it has placed its first frame, or for a source without a calibration (Python: PipelineInfo.canvas_intrinsics).

#### PipelineInfo.CanvasFitMode *(property)*

```csharp
public string CanvasFitMode { get; init; } = ""
```

How the rectified frame is fitted into the model's input: the calibration in force's control canvas_fit_mode ("fit-with-padding-middle", ...); "" for a source without a calibration yet (Python: PipelineInfo.canvas_fit_mode).

#### PipelineInfo.MaxDisparityPx *(property)*

```csharp
public double? MaxDisparityPx { get; init; }
```

The depth model's disparity ceiling, in its input's pixels; null for a model without a fixed one (a monocular model, a classical matcher) or without a depth stage (Python: PipelineInfo.max_disparity_px).

#### PipelineInfo.DisparityOffsetVerified *(property)*

```csharp
public bool DisparityOffsetVerified { get; init; }
```

The depth model was verified with a disparity offset; false without a depth stage (Python: PipelineInfo.disparity_offset_verified).

#### PipelineInfo.Filters *(property)*

```csharp
public IReadOnlyList<FilterInfo> Filters { get; init; } = Array.Empty<FilterInfo>()
```

The filters of the depth stage's chain, in its order; empty without a depth stage (Python: PipelineInfo.filters). Their controls are the scope Filter with the slug.

#### PipelineInfo.CanvasLayout *(property)*

```csharp
public CanvasLayout? CanvasLayout { get; init; }
```

Where the rectified eye sits in the canvas (as `Calibration.CanvasLayout` of the active calibration); null until the pipeline has placed its first frame (Python: PipelineInfo.canvas_layout).

#### PipelineInfo.EyesView *(property)*

```csharp
public string EyesView { get; init; } = "unknown"
```

Whether the two eyes see anything in common, from a look once a second at the pictures a stereo model gets: "common"; "no_common_points" (a lens is covered, it is dark, or everything is nearer than `NearestM`: the depth shown now is a guess); "unknown" (no stereo depth stage, too few looks yet, no fresh frame, or a scene that does not let it be judged, as a bare wall: depth may well be right there). The depth itself does not change with it. Python: PipelineInfo.eyes_view.

#### PipelineInfo.NearestM *(property)*

```csharp
public double? NearestM { get; init; }
```

Nothing nearer than this has a depth, metres: the model's disparity ceiling at this camera's focal length and baseline; null when not known (no ceiling, a wide-angle window, not started). Python: PipelineInfo.nearest_m.

### FilterInfo

```csharp
public sealed record FilterInfo(string Slug, string Label, string OperatesOn)
```

One filter of a pipeline's depth stage's chain (Python: FilterInfo).

Parameters:

- `Slug`: Its id: "reliability", "speckle", ...; its controls are the scope Filter with this owner.
- `Label`: A short English name (the slug when it has none).
- `OperatesOn`: "disparity" (before depth), "depth" (after) or "point_cloud".

### PipelineMetrics

```csharp
public sealed record PipelineMetrics(double CameraFps, double InferenceFps, long CameraDrops, long OutputDrops, double CameraDropsPerS, double OutputDropsPerS, long DecodeP50Us, long RectifyP50Us, long InferenceP50Us, long InferenceP95Us, long PostprocessP50Us, long WorkerLoopP50Us, long WorkerLoopP95Us, long InferenceInFlight)
```

The live performance counters, a snapshot (Python: PipelineMetrics).

### ErrorInfo

```csharp
public sealed record ErrorInfo(ErrorCode Code, string Message)
```

What went wrong in a running pipeline (Python: ErrorInfo).

#### ErrorInfo.Detail *(property)*

```csharp
public string? Detail { get; init; }
```

When the run ended on what a program's own callback threw (its source's grab, a stage's Process, ...): that exception's text and stack (Exception.ToString()); null otherwise (Python: detail, the traceback).

### Pipeline

```csharp
public sealed class Pipeline : IDisposable
```

The SDK's pipeline: source, decode, rectify, stages, FramePacket (Python: Pipeline). Construction does no I/O; Start opens the source (once per instance); Get gives the next frame; Stop is idempotent; Dispose stops and releases it.

#### Pipeline.Pipeline *(constructor)*

```csharp
public Pipeline(FrameSource source, IEnumerable<Stage>? stages = null, PipelineConfig? config = null)
```

A pipeline on a source with its stages, run in this order on every frame.

#### Pipeline.Source *(property)*

```csharp
public FrameSource Source { get; }
```

The source.

#### Pipeline.Stages *(property)*

```csharp
public IReadOnlyList<Stage> Stages { get; }
```

The stages, in order.

#### Pipeline.Stage

```csharp
public Stage? Stage(string name)
```

The stage of this name; null: none.

#### Pipeline.Recording *(property)*

```csharp
public Recording Recording { get; }
```

Recording of the source.

#### Pipeline.Replay *(property)*

```csharp
public Replay Replay { get; }
```

A replay's position.

#### Pipeline.Recalibration *(property)*

```csharp
public Recalibration Recalibration { get; }
```

Online recalibration.

#### Pipeline.Start

```csharp
public unsafe void Start(ProgressCallback? progress = null)
```

Opens the source and prepares the stages (the depth stage warms its engine up). Blocks. Once per pipeline. progress: the step Camera while a camera opens (none for a recording), then Prepare while the model runs once; return false to cancel (ErrorCode.Aborted). null: `DepzSdk.SetProgress`'s function, which alone is told of the wait for the first picture, in `Get`.

#### Pipeline.Stop

```csharp
public void Stop()
```

Stops it: closes the source, stops the SDK's threads. Frames still held stay valid. Inside a stage's or a source's own call it returns at once, and the pipeline ends after that call (a Stop from outside then waits for that end); inside a call that Start makes, Start throws DepzException(Aborted).

#### Pipeline.ResetCameraSource

```csharp
public unsafe bool ResetCameraSource(TimeSpan? timeout = null)
```

Closes the live source and opens it again in place (a wedged camera); the worker runs on. false, nothing done: before Start, after Stop, a replay. A reopen that fails is tried once more after 0.5 s, then thrown. timeout (null: no limit): past it DepzException(Timeout), the reopen going on. Python: reset_camera_source().

#### Pipeline.Get

```csharp
public FramePacket? Get(TimeSpan? timeout = null)
```

The next frame, waiting up to timeout (null: until one comes, the pipeline stops or a replay ends). null: nothing in time, or the end (Replay.AtEof). After a failure ended the run (IsRunning false) the frames made before it still come, then the failure is thrown (depz_pipeline_get). A live camera that delivers no frames is reopened once; still none after that (PipelineConfig.NoFramesAfterS), a Get with no timeout (and Frames()) throws DepzException(NoFrames) instead of waiting for ever.

#### Pipeline.RequestPhoto

```csharp
public void RequestPhoto()
```

Photo mode (PipelineConfig.PhotoMode, the pipeline control "photo_mode"): run the stages on the next frame. The packet that carries their result has IsSnapshot set (WaitPhoto waits for it). Outside photo mode the stages run on every frame and this does nothing. Repeated requests before the photo is taken ask for one photo. Returns at once. Python: request_photo().

#### Pipeline.WaitPhoto

```csharp
public FramePacket? WaitPhoto(TimeSpan? timeout = null)
```

The packet of the photo RequestPhoto asked for: the next one with IsSnapshot, the preview packets before it dropped. null when the timeout passes (null: no limit), the pipeline stops or a replay ends. Outside photo mode no packet is a photo: use Get. After a failure ended the run a photo made before it still comes, then the failure is thrown. Python: wait_photo(timeout).

#### Pipeline.Frames

```csharp
public IEnumerable<FramePacket> Frames()
```

Every frame until the pipeline stops or a replay ends. Each packet is the caller's to dispose.

#### Pipeline.IsRunning *(property)*

```csharp
public bool IsRunning { get; }
```

Started, not stopped, and its worker runs.

#### Pipeline.Info *(property)*

```csharp
public unsafe PipelineInfo Info { get; }
```

What it runs.

#### Pipeline.SourceInfo *(property)*

```csharp
public unsafe SourceInfo SourceInfo { get; }
```

The source as the pipeline sees it.

#### Pipeline.Metrics

```csharp
public unsafe PipelineMetrics Metrics()
```

The live performance counters.

#### Pipeline.LastError *(property)*

```csharp
public unsafe ErrorInfo? LastError { get; }
```

The last problem of the running pipeline; null: none.

#### Pipeline.SetStreamEnabled

```csharp
public (bool Applied, string Reason) SetStreamEnabled(Streams stream, bool enabled, bool cascade = false)
```

Switches one stream on or off while it runs (Python: set_stream_enabled). On also switches on what it needs (depth needs disparity, the point cloud both). Off is refused while a stream that needs this one is on, unless `cascade` (then those go off with it). Returns (Applied, Reason): (true, "") when the change was made, (false, "depended on by: depth, cloud") when it was refused, nothing changed; Info.Streams has the set in force. A set of more than one stream, or none: DepzException invalid_argument. Not atomic across threads: it reads the set in force, then sets the new one (Python's is one command to the pipeline's worker).

#### Pipeline.ActiveCalibration *(property)*

```csharp
public Calibration ActiveCalibration { get; }
```

The calibration in force now (with its correction): a snapshot.

#### Pipeline.SetCalibration

```csharp
public void SetCalibration(Calibration calibration)
```

Puts a whole calibration in force (Python: set_calibration): from then on it is what recalibration corrects, starting from no correction; a pipeline not running takes it at once. A running one: DepzException timeout / invalid_state as the reference's.

#### Pipeline.ApplyCorrection

```csharp
public void ApplyCorrection(Correction correction)
```

Corrects the source's calibration by a correction (Python: apply_correction): absolute against the source's calibration, so applying it twice changes nothing; extrinsics only. A term that is not a finite number: DepzException invalid_argument, nothing changed; a source without a stereo calibration: unavailable.

#### Pipeline.Controls

```csharp
public ControlSet Controls(ControlScope scope, string? owner = null)
```

The controls of a scope (a stage's: its name; a filter's: its slug).

#### Pipeline.SetRoi

```csharp
public unsafe void SetRoi(InferenceRoi? roi)
```

Sets the depth stage's region while it runs; null: the whole frame.

#### Pipeline.DisparityToDepth

```csharp
public unsafe void DisparityToDepth(ImageView disparity, Span<float> depth)
```

Depth (metres, 0 where none) from a disparity image of this pipeline's canvas.

#### Pipeline.Dispose

```csharp
public void Dispose()
```

Stops it and releases the native pipeline.

### RecordingOptions

```csharp
public sealed record RecordingOptions
```

Options of a recording (Python: RecordingOptions).

#### RecordingOptions.CameraControls *(property)*

```csharp
public IReadOnlyDictionary<string, object?>? CameraControls { get; init; }
```

{name: value} the file starts with; null: as the camera reports them.

### RecordingResult

```csharp
public sealed record RecordingResult(string Path, long Frames, long Bytes, double DurationS, long Dropped, int Width, int Height, string CaptureMode, string? Error)
```

A finished recording (Python: RecordingResult).

### RecordingStatus

```csharp
public sealed record RecordingStatus(bool IsRecording, string Path, long FramesWritten, long BytesWritten, long Dropped, double DurationS, bool IsPaused, int Width, int Height, string CaptureMode, string? Error)
```

A recording under way (Python: RecordingStatus).

### Recording

```csharp
public sealed class Recording
```

Records the pipeline's source to an MKV file (Python: pipeline.recording).

#### Recording.Start

```csharp
public unsafe void Start(string path, RecordingOptions? options = null)
```

Starts recording on a running pipeline.

#### Recording.Stop

```csharp
public unsafe RecordingResult Stop()
```

Finishes the file.

#### Recording.Pause

```csharp
public void Pause()
```

Stops writing frames, keeping the file open.

#### Recording.Resume

```csharp
public void Resume()
```

Writes frames again.

#### Recording.Status

```csharp
public unsafe RecordingStatus? Status()
```

The recording under way; null when idle.

#### Recording.CaptureStill

```csharp
public unsafe RecordingResult CaptureStill(string path, TimeSpan? timeout = null)
```

A recording of one frame: the next the source delivers.

### Replay

```csharp
public sealed class Replay
```

A replay's position (Python: pipeline.replay).

#### Replay.AtEof *(property)*

```csharp
public bool AtEof { get; }
```

True once a recording that does not loop has given its last frame.

#### Replay.IsPaused *(property)*

```csharp
public unsafe bool IsPaused { get; }
```

The replay is paused (also when it paused itself at its end). Python: is_paused.

#### Replay.Pause

```csharp
public void Pause()
```

No new frames until `Resume` (a seek or a step still shows the frame it lands on). Python: pause.

#### Replay.Resume

```csharp
public void Resume()
```

Plays on from where it is. Python: resume.

#### Replay.Seek

```csharp
public void Seek(long? ptsUs = null, long? frame = null)
```

Goes to a time (ptsUs, microseconds from the first frame: FramePacket.PtsUs) or to a frame by its index (frame, 0-based); exactly one (else DepzException(InvalidArgument)). On the running pipeline's worker between two frames: the frames in the output queue are dropped, stateful stages start over, and `AtEof` is false again (a seek of the source alone, `MkvSource.SeekRelativeUs`, leaves the end the pipeline saw). Not running: DepzException(InvalidState). Python: seek(pts_us, frame=).

#### Replay.Step

```csharp
public void Step(int direction)
```

Exactly one frame forward (+1) or back (-1); pause first, or playing on moves past it. Stateful stages keep their state. Python: step.

## Stages

### StageGeometry

```csharp
public sealed record StageGeometry(int CanvasWidth, int CanvasHeight, double Fx, double Fy, double Cx, double Cy, double BaselineM, (int Left, int Right) EyeRotationsDeg, bool EyesSwapped, bool IsStereo, bool IsRectified)
```

What the pipeline tells its stages before the first frame and after each change (Python: StageGeometry).

#### StageGeometry.HasIntrinsics *(property)*

```csharp
public bool HasIntrinsics { get; }
```

The canvas intrinsics are known.

#### StageGeometry.PxPerRadX *(property)*

```csharp
public double PxPerRadX { get; init; } = double.NaN
```

On a wide-angle camera's view window without a projection (Fx, Fy NaN: a cylinder, sphere or stereographic window) its pixels per radian at the centre (1 / pitch): the focal length of a pinhole with the same angular resolution there. NaN on a pinhole canvas. Python: StageGeometry.px_per_rad_x.

#### StageGeometry.PxPerRadY *(property)*

```csharp
public double PxPerRadY { get; init; } = double.NaN
```

As `PxPerRadX`, vertically (the same: one angular pitch on both axes). Python: StageGeometry.px_per_rad_y.

#### StageGeometry.Eye *(property)*

```csharp
public Eye Eye { get; init; } = Eye.Left
```

The eye the intrinsics, depth and point cloud are in: left, or right when a stage asked for that eye alone (`CanvasRequest.Eyes`). Python: StageGeometry.eye.

#### StageGeometry.Layout *(property)*

```csharp
public CanvasLayout? Layout { get; init; }
```

Where the rectified eye sits in the canvas (as `Calibration.CanvasLayout` gives it) when the pipeline rectifies; null for a source without a calibration (a program's own). Python: StageGeometry.layout.

### CanvasRequest

```csharp
public sealed record CanvasRequest(int Width, int Height)
```

What a stage asks the pipeline to rectify onto (Python: CanvasRequest; `Stage.RequestedCanvas`): a canvas of Width x Height px (a model's input). The requests of a pipeline's stages must agree on size, region and shift (Start fails with DepzException(InvalidArgument) otherwise); the eyes are their union.

#### CanvasRequest.Eyes *(property)*

```csharp
public IReadOnlyList<Eye> Eyes { get; init; }
```

The eyes the stage reads: both (the default), or one (a monocular model: depth and point cloud are then in that eye's rectified frame). Empty: Start fails (InvalidArgument).

#### CanvasRequest.Region *(property)*

```csharp
public InferenceRoi? Region { get; init; }
```

A region of the rectified frame instead of the whole frame; null: the whole frame.

#### CanvasRequest.RightShiftPx *(property)*

```csharp
public int RightShiftPx { get; init; }
```

Both eyes only: the right eye's window this many px to the left of the left eye's (a disparity offset).

#### CanvasRequest.Eye *(property)*

```csharp
public Eye Eye { get; }
```

The eye the canvas's intrinsics, depth and cloud are in: right when the stage reads the right eye alone, else left.

### StageFrame

```csharp
public sealed unsafe class StageFrame
```

The frame a stage gets in Process (Python: StageFrame): it reads the frame's images and adds its own. Valid only inside the Process call.

#### StageFrame.Image

```csharp
public ImageView? Image(ImageKind kind)
```

An image of the frame by kind; null when it does not carry it. The view is valid only inside Process.

#### StageFrame.FrameNumber *(property)*

```csharp
public long FrameNumber { get; }
```

The frame's number.

#### StageFrame.PutImage

```csharp
public void PutImage(ImageKind kind, ReadOnlySpan<byte> pixels, int width, int height, PixelFormat format, int strideBytes = 0)
```

Puts an image into the frame (copied); one of this kind is replaced.

#### StageFrame.PutImage

```csharp
public void PutImage(ImageKind kind, ReadOnlySpan<float> values, int width, int height)
```

Puts a float image (F32) into the frame (copied).

### Stage

```csharp
public abstract class Stage : IDisposable
```

A stage of a pipeline (Python: Stage): a program's own stage over the C ABI's stage callbacks, or the SDK's depth stage (`DepthStage`). The pipeline calls a stage on its own thread, one call at a time; an exception fails the frame with its code (a DepzException's own; any other exception's by its type: timeout, not_found, io_error, ...).

#### Stage.Name *(property)*

```csharp
public abstract string Name { get; }
```

Unique within a pipeline: "my_filter".

#### Stage.Streams *(property)*

```csharp
public virtual Streams Streams { get; }
```

The streams this stage adds.

#### Stage.Prepare

```csharp
public virtual void Prepare(StageGeometry geometry)
```

Before the first frame and after each change of geometry.

#### Stage.RequestedCanvas

```csharp
public virtual CanvasRequest? RequestedCanvas()
```

The canvas the stage needs (`CanvasRequest`), or null when any will do (the default). Asked on Start's thread before Prepare, never per frame; an exception fails Start with its code. Python: requested_canvas.

#### Stage.Process

```csharp
public abstract void Process(StageFrame frame)
```

Every frame, in the order of the pipeline's stages: reads the frame and adds to it.

#### Stage.Controls

```csharp
public virtual IReadOnlyList<Control> Controls()
```

Its controls (scope Stage with its name).

#### Stage.ControlSet

```csharp
public virtual void ControlSet(string name, double value)
```

Sets one of its controls (a number).

#### Stage.ControlSet

```csharp
public virtual void ControlSet(string name, string value)
```

Sets one of its controls (an enum of words).

#### Stage.Info

```csharp
public virtual IReadOnlyDictionary<string, object?> Info()
```

What it is, a JSON object; default {"name": Name}.

#### Stage.InfoJson

```csharp
public string InfoJson()
```

The stage's info() as the library reports it.

#### Stage.Dispose

```csharp
public void Dispose()
```

Releases this object's reference of the native stage (a pipeline keeps its own).

### DepthStage

```csharp
public sealed class DepthStage : Stage
```

The SDK's depth stage, named "depth": runs a model on every frame's canvas pair and adds disparity (or depth), depth and the point cloud (Python: DepthStage). Its region, disparity offset and mono eye are the pipeline config's.

#### DepthStage.DepthStage *(constructor)*

```csharp
public DepthStage(Inference inference)
```

A depth stage on a loaded model (it takes a reference of it).

#### DepthStage.Inference *(property)*

```csharp
public Inference Inference { get; }
```

The model it runs.

#### DepthStage.Name *(property)*

```csharp
public override string Name { get; }
```

Unique within a pipeline: "my_filter".

#### DepthStage.Streams *(property)*

```csharp
public override Streams Streams { get; }
```

The streams this stage adds.

#### DepthStage.Process

```csharp
public override void Process(StageFrame frame)
```

Runs natively: never called.

#### DepthStage.FitDepthScale

```csharp
public unsafe IReadOnlyDictionary<string, double> FitDepthScale(IEnumerable<(double X, double Y, double DistanceM)> points)
```

Makes a monocular model's depth metres from known distances: points (X, Y, DistanceM), pixels of the last result's depth map (`FramePacket.Depth`: the canvas's valid region; a point is in the pixel floor(X + 0.5), floor(Y + 0.5)) and the true distance there, metres. A relative model (`ModelInfo.DepthOutput` "relative_inverse") gets depth_scale and depth_offset by least squares in inverse depth (2 points or more, at different depths); a metric one a trim of depth_scale (1 point or more; the offset back to 0). Set between frames as the controls of `ControlScope.Inference` of the pipeline that runs the stage (not recorded: a replay starts at the defaults); `PipelineInfo.DepthScaleKind` becomes "user_scaled". Returns the controls set: {"depth_scale": s, "depth_offset": o}. Refused, nothing changed: DepzException(InvalidArgument) with Details["reason"] stereo_model (a stereo model: its depth is metres from the calibration), too_few_points, invalid_point, point_outside, no_depth_at_point, fit_out_of_range (contracts/errors.json); InvalidState before the stage's first result; Unavailable for a model without the two controls (a program's own model that lists none). Python: DepthStage.fit_depth_scale.

#### DepthStage.ResetDepthScale

```csharp
public unsafe IReadOnlyDictionary<string, double> ResetDepthScale()
```

The model's depth_scale / depth_offset back to their defaults (`PipelineInfo.DepthScaleKind` back to "metric" / "relative"); returns them, as `FitDepthScale`. A stereo model: DepzException(InvalidArgument), Details["reason"] stereo_model. Python: DepthStage.reset_depth_scale.

## Sources

### SourceInfo

```csharp
public sealed record SourceInfo(string Name, string Serial, int Width, int Height, double Fps, bool IsLive, string? CameraFamily = null)
```

Geometry and identity of a source (Python: SourceInfo).

#### SourceInfo.IsStereo *(property)*

```csharp
public bool IsStereo { get; init; } = true
```

Two eyes side by side.

#### SourceInfo.ClockDomain *(property)*

```csharp
public string ClockDomain { get; init; } = "unknown"
```

The clock the source's times are on, known at open: the host clock's name ("linux_monotonic", "windows_qpc", "macos_mach"), a recording's CLOCK_DOMAIN tag as written; "unknown" when not known (Python: SourceInfo.clock_domain).

#### SourceInfo.Fourcc *(property)*

```csharp
public string Fourcc { get; init; } = ""
```

The payload's format, known at open: "MJPG" / "YUYV" (upper case); "" = no payload (Python: FrameSource.fourcc).

#### SourceInfo.FrameRecordsActive *(property)*

```csharp
public bool FrameRecordsActive { get; init; }
```

The exposures come from the camera's own record of each frame (a DEPZ Odin with the firmware feature, on Linux; a Varius that writes it into its pictures); false for every other source (Python: CameraSource.frame_records_active). A program's own source cannot set it.

### SourceStats

```csharp
public sealed record SourceStats(long FramesCaptured = 0, long FramesLost = 0, long PacketsWithoutTime = 0, long FramesSkippedAtStart = 0)
```

A frame source's counters, read at one moment (Python: SourceStats). All zero for a source that counts nothing (a recording, a program's own source).

Parameters:

- `FramesCaptured`: Frames the capture read from the device since the source was made (across a reopen): a liveness signal independent of a slow or stalled pipeline.
- `FramesLost`: Frames the camera sent that the capture did not deliver in the current stream (gaps in the driver's frame sequence; Linux only).
- `PacketsWithoutTime`: Packets the capture library gave without a timestamp (skipped).
- `FramesSkippedAtStart`: Pictures of the current stream that carried the camera's calibration as a strip over the first lines (a Varius from firmware 8 on, a Varius V from 7 on, a Clarity from 2 on, a Minima from 5 on; else 0). Nobody gets them; they count in FramesCaptured, not in FramesLost.

### FrameSource

```csharp
public abstract class FrameSource : IDisposable
```

A source of frames (Python: FrameSource): a recording (`MkvSource`), a live camera (`CameraSource`), or a program's own (`CustomFrameSource`). Open, Grab, Close; or give it to a Pipeline.

#### FrameSource.AtEof *(property)*

```csharp
public bool AtEof { get; }
```

True once a finite source has given its last frame.

#### FrameSource.IsLive *(property)*

```csharp
public abstract bool IsLive { get; }
```

A live camera (not a recording or a program's own source).

#### FrameSource.Open

```csharp
public unsafe SourceInfo Open()
```

Opens the source.

#### FrameSource.Stats

```csharp
public unsafe SourceStats Stats()
```

The source's counters now (Python: stats): frames captured, lost, packets without a time. All zero for a recording, a program's own source, and a camera never opened.

#### FrameSource.GetPumpStats

```csharp
public unsafe (long Grabbed, long Dropped) GetPumpStats()
```

Frames the source's own capture thread read and dropped (drop-to-latest) since the last call; both reset on read (Python: get_pump_stats). A source without one (an every-frame recording, a program's own source) gives (1, 0) per call; a source a pipeline runs on gives the counts the pipeline's metrics have not taken.

#### FrameSource.Info *(property)*

```csharp
public unsafe SourceInfo Info { get; }
```

What the source delivers (after Open).

#### FrameSource.IsMono *(property)*

```csharp
public bool IsMono { get; }
```

One eye only.

#### FrameSource.Fourcc *(property)*

```csharp
public string Fourcc { get; }
```

The payload's format (after Open): "MJPG" / "YUYV"; "" = no payload (Python: FrameSource.fourcc).

#### FrameSource.IsSeekable *(property)*

```csharp
public virtual bool IsSeekable { get; }
```

Seeks (a recording; Python: is_seekable).

#### FrameSource.IsPausable *(property)*

```csharp
public virtual bool IsPausable { get; }
```

Pauses (a recording; Python: is_pausable).

#### FrameSource.DurationUs *(property)*

```csharp
public virtual long? DurationUs { get; }
```

The length of the source, µs; null when it has none (a camera) or says none (Python: duration_us).

#### FrameSource.CaptureSize *(property)*

```csharp
public virtual (int Width, int Height)? CaptureSize { get; }
```

(Width, Height) of the frames in `RawFrame.Payload` (what a recorder must declare for the stream) when they differ from the delivered size Open reports, else null (Python: capture_size). A recording of a camera with turned eyes: the frames as stored, unturned. A live camera: null - the C ABI gives no streamed size of a live source yet (depz_source_info_t has the delivered one).

#### FrameSource.T0MonotonicNs *(property)*

```csharp
public long? T0MonotonicNs { get; }
```

The host clock's time of pts_us = 0, ns, on `SourceInfo.ClockDomain`'s clock (Python: t0_monotonic_ns); null: not known yet (a camera before its first frame). A recording gives its T0_HOST_NS tag (0 before Open).

#### FrameSource.T0UtcNs *(property)*

```csharp
public long? T0UtcNs { get; }
```

The UTC time of pts_us = 0, ns since the Unix epoch (Python: t0_utc_ns); null: not known yet.

#### FrameSource.RecordedPipeline *(property)*

```csharp
public virtual IReadOnlyDictionary<string, object?> RecordedPipeline { get; }
```

The pipeline settings a recording holds at its position (its pipeline track's packet in force: {"mono_eye": "left" | "right"}); empty for a live camera, a program's own source, and a recording before Open or its first packet. Python: FrameSource.recorded_pipeline.

#### FrameSource.RecordedCameraControls *(property)*

```csharp
public virtual IReadOnlyDictionary<string, object?> RecordedCameraControls { get; }
```

The camera controls a recording holds at its position (its camera_controls track's packet in force: {name: value}); empty as `RecordedPipeline`. Python: FrameSource.recorded_camera_controls.

#### FrameSource.Grab

```csharp
public RawFrame? Grab(TimeSpan? timeout = null)
```

The next frame, waiting up to timeout (null: no limit). null: nothing in time, or the end of a finite source (then `AtEof`). The camera's bytes at once; the picture is decoded when first asked for (`RawFrame.Image`).

#### FrameSource.Close

```csharp
public void Close()
```

Closes it (idempotent); it may be opened again.

#### FrameSource.Dispose

```csharp
public void Dispose()
```

Closes it and releases the native source.

#### FrameSource.AddFanout

```csharp
public unsafe bool AddFanout(Action<RawFrame> callback)
```

Calls `callback` for every frame the source's capture thread reads, at the full rate, before drop-to-latest (Python: add_fanout: the recorder's feed), on that thread: it must be cheap (hand the frame on). The frame is the callback's (Dispose it, or keep it); it has its payload and timing, no picture (`DecodeToBgr(RawFrame)`). Kept across a reopen; the same callback twice is called twice. True: the source really calls it (a camera, a realtime recording); false: registered, never called (an every-frame recording, a program's own source). An exception from the callback is logged; the frame goes on.

#### FrameSource.RemoveFanout

```csharp
public unsafe void RemoveFanout(Action<RawFrame> callback)
```

Takes one registration of `callback` off (Python: remove_fanout): when this returns it is not running for it and is not called again. None: nothing. Allowed from inside the callback (it does not wait for the call it is in).

#### FrameSource.DecodeToBgr

```csharp
public unsafe ImageView? DecodeToBgr(ReadOnlySpan<byte> payload)
```

A frame's bytes as this source gave them (`RawFrame.Payload` of a grabbed or fanned-out frame) decoded with the source's own geometry: BGR8, the whole frame (a stereo one both eyes side by side, each turned for a Varius V) (Python: decode_to_bgr). Null: the bytes do not decode (a dropped frame), or the source has none (a program's own). A recording before Open with raw bytes: DepzException(InvalidState). Dispose the picture when it is read.

#### FrameSource.DecodeToBgr

```csharp
public ImageView? DecodeToBgr(RawFrame frame)
```

A frame decoded with the source's own geometry (`DecodeToBgr(ReadOnlySpan)` of its payload; Python: decode_to_bgr(raw)). A frame this source's Grab gave: its own picture, decoded once (`RawFrame.Image`); it stays valid after the frame is disposed.

#### FrameSource.DecodeBgr

```csharp
public static unsafe ImageView? DecodeBgr(ReadOnlySpan<byte> data, string fourcc, int width, int height, (int Left, int Right) eyeRotationsDeg = default, bool eyesSwapped = false, bool isStereo = false)
```

A camera's bytes decoded as the SDK decodes a grabbed frame, for a program's own source (Python: FrameSource.decode_to_bgr's default): YUYV (fourcc "YUYV" in any case, width x height its size), else MJPEG (it reads its own size; every other fourcc is read as MJPEG), its eyes then put upright (Python: rotate_eyes): with isStereo both eyes side by side, the left eye taken from the left half (the right half when eyesSwapped) and turned by eyeRotationsDeg.Left (0, 90, -90; + counter-clockwise), the right eye from the other half turned by eyeRotationsDeg.Right; one picture is the left half's sensor (turned by the turn of the eye it holds). BGR8. Null: the bytes do not decode (a corrupt JPEG, empty bytes, a short YUYV payload). Another turn, or one eye turned and the other not: DepzException(InvalidArgument). Dispose the picture when it is read.

#### FrameSource.DecodeToGray

```csharp
public unsafe GrayImage? DecodeToGray(ReadOnlySpan<byte> payload, int reduce = 1)
```

A frame's bytes as grayscale at the CAPTURE size divided by `reduce` (1, 2, 4 or 8; another: DepzException(InvalidArgument)), turned as `DecodeToBgr(ReadOnlySpan)` (Python: decode_to_gray). A JPEG rounds up (ceil(w / reduce)), raw bytes down. Null: the bytes do not decode.

#### FrameSource.DecodeToGray

```csharp
public GrayImage? DecodeToGray(RawFrame frame, int reduce = 1)
```

A frame as grayscale (`DecodeToGray(ReadOnlySpan, int)` of its payload; Python: decode_to_gray(raw, reduce)).

#### FrameSource.ActiveCalibration *(property)*

```csharp
public Calibration? ActiveCalibration { get; }
```

The calibration in force on the source (Python: active_calibration): a recording's at its position (its base before), a camera's base, a program's source's latest; null when it has none.

### GrayImage

```csharp
public sealed record GrayImage(int Width, int Height, byte[] Pixels)
```

A grayscale picture, rows packed (Python: decode_to_gray's array).

Parameters:

- `Width`: Pixels.
- `Height`: Rows.
- `Pixels`: Width x Height bytes, row after row.

### ReplayMode

```csharp
public enum ReplayMode
{
    Realtime = 0,
    EveryFrame = 1,
}
```

How a recording is replayed.

- `Realtime`: As the camera delivered: late frames are dropped.
- `EveryFrame`: Every frame, none dropped.

### MkvSource

```csharp
public sealed class MkvSource : FrameSource
```

A recording (contracts/recording/FORMAT.md, schema 6) as a source (Python: MkvSource).

#### MkvSource.MkvSource *(constructor)*

```csharp
public MkvSource(string path, ReplayMode replayMode = ReplayMode.Realtime, bool loop = false, bool pacePlayback = true)
```

A recording at path; nothing is read until Open.

#### MkvSource.Path *(property)*

```csharp
public string Path { get; }
```

The file.

#### MkvSource.ReplayMode *(property)*

```csharp
public ReplayMode ReplayMode { get; }
```

Realtime or every frame.

#### MkvSource.Loop *(property)*

```csharp
public bool Loop { get; set; }
```

Starts again at the end; settable while it plays (Python: loop).

#### MkvSource.PacePlayback *(property)*

```csharp
public bool PacePlayback { get; }
```

Never faster than recorded.

#### MkvSource.IsLive *(property)*

```csharp
public override bool IsLive { get; }
```

A live camera (not a recording or a program's own source).

#### MkvSource.Pause

```csharp
public void Pause()
```

Holds the replay at its position: Grab gives nothing until Resume or a step (Python: pause).

#### MkvSource.Resume

```csharp
public void Resume()
```

Plays on from the position (Python: resume).

#### MkvSource.StepOneForward

```csharp
public void StepOneForward()
```

One frame forward, paused (Python: step_one_forward). A step or a seek clears `FrameSource.AtEof`, as the native replay's at_eof.

#### MkvSource.StepOneBackward

```csharp
public void StepOneBackward()
```

One frame back, paused (Python: step_one_backward).

#### MkvSource.SeekRelativeUs

```csharp
public void SeekRelativeUs(long ptsUs)
```

Moves to the frame at ptsUs from the recording's start (Python: seek_relative_us).

#### MkvSource.SeekFrame

```csharp
public void SeekFrame(long frame)
```

Moves to the frame of this index of the file's frame index (0: the first), paused as a step (Python: the pipeline's replay.seek(frame=...); the source's own seek by frame).

#### MkvSource.CaptureSize *(property)*

```csharp
public override (int Width, int Height)? CaptureSize { get; }
```

(Width, Height) of the frames in `RawFrame.Payload` (what a recorder must declare for the stream) when they differ from the delivered size Open reports, else null (Python: capture_size). A recording of a camera with turned eyes: the frames as stored, unturned. A live camera: null - the C ABI gives no streamed size of a live source yet (depz_source_info_t has the delivered one).

#### MkvSource.FrameCount *(property)*

```csharp
public long FrameCount { get; }
```

The frames of the file's frame index (0 before Open). Python: frame_count.

#### MkvSource.IsPaused *(property)*

```csharp
public bool IsPaused { get; }
```

Paused, also when its end paused it. Python: is_paused.

#### MkvSource.IsSeekable *(property)*

```csharp
public override bool IsSeekable { get; }
```

Seeks (a recording; Python: is_seekable).

#### MkvSource.IsPausable *(property)*

```csharp
public override bool IsPausable { get; }
```

Pauses (a recording; Python: is_pausable).

#### MkvSource.DurationUs *(property)*

```csharp
public override long? DurationUs { get; }
```

The container's duration, µs; null before Open and when the file says none (Python: duration_us).

#### MkvSource.FpsMeasured *(property)*

```csharp
public double? FpsMeasured { get; }
```

The rate the file plays at, from its frame index; null before Open and with fewer than 2 frames (Python: fps_measured).

#### MkvSource.FpsTarget *(property)*

```csharp
public double FpsTarget { get; }
```

The rate the recorded capture mode declares (30 without one); not the rate it plays at (`FpsMeasured`). Python: fps_target.

#### MkvSource.ClockDomain *(property)*

```csharp
public string ClockDomain { get; }
```

The clock the recording's times are on, its CLOCK_DOMAIN tag (after Open; Python: clock_domain).

#### MkvSource.RecordedPipeline *(property)*

```csharp
public override unsafe IReadOnlyDictionary<string, object?> RecordedPipeline { get; }
```

The pipeline settings a recording holds at its position (its pipeline track's packet in force: {"mono_eye": "left" | "right"}); empty for a live camera, a program's own source, and a recording before Open or its first packet. Python: FrameSource.recorded_pipeline.

#### MkvSource.RecordedCameraControls *(property)*

```csharp
public override unsafe IReadOnlyDictionary<string, object?> RecordedCameraControls { get; }
```

The camera controls a recording holds at its position (its camera_controls track's packet in force: {name: value}); empty as `RecordedPipeline`. Python: FrameSource.recorded_camera_controls.

#### MkvSource.BaseCalibration *(property)*

```csharp
public Calibration? BaseCalibration { get; }
```

The recording's base calibration (its camera.json record's, known before Open; one eye or two); null when it has none. A snapshot the caller disposes. Python: MkvSource.base_calibration.

#### MkvSource.EmbeddedCameraInfo *(property)*

```csharp
public unsafe IReadOnlyDictionary<string, object?>? EmbeddedCameraInfo { get; }
```

The recording's camera record (camera.json); null without one.

#### MkvSource.RecordingTracks

```csharp
public unsafe IReadOnlyDictionary<string, IReadOnlyList<(long PtsUs, object? Packet)>> RecordingTracks()
```

Every track as read at Open: {title: [(pts_us, packet), ...]}; empty before Open.

### CameraSource

```csharp
public sealed class CameraSource : FrameSource
```

A live camera (Python: CameraSource). Opens nothing until Open or a pipeline starts.

#### CameraSource.CameraSource *(constructor)*

```csharp
public CameraSource(CameraInfo camera, string? modeSlug = null, (int Width, int Height)? eyeSize = null, IReadOnlyDictionary<string, double>? initialControls = null, TimeSpan? exposurePoll = null)
```

A camera's source in a mode (null: its default) at an eye size (null: the camera's rule). initialControls: {name: value} written at every Open right after the control handle opens, the automatic switches first, the rest in the order given; one that fails is logged and skipped (Python: initial_controls).

#### CameraSource.ExposurePoll *(property)*

```csharp
public TimeSpan? ExposurePoll { get; }
```

How often the capture reads the timing controls back (auto_exposure, exposure, power_line_frequency) to time each frame's exposure: every this much of frame arrival; zero: only at the open; null: the library's default, 1 s (Python: exposure_poll_s).

#### CameraSource.InitialControls *(property)*

```csharp
public IReadOnlyDictionary<string, double>? InitialControls { get; }
```

The controls written at every Open (null: none).

#### CameraSource.CameraControls *(property)*

```csharp
public unsafe CameraControls? CameraControls { get; }
```

The camera's control handle while the source is open (Python: camera_controls); null while it is not open or the system gave none.

#### CameraSource.ListCameraControls

```csharp
public unsafe IReadOnlyList<Control> ListCameraControls()
```

Every camera control with its value read from the device now; empty while the source is not open or gave no control handle (Python: list_camera_controls).

#### CameraSource.SetBaseCalibration

```csharp
public void SetBaseCalibration(Calibration? calibration, bool hasCorrectionStore = false)
```

Gives the source a base calibration in place of the one the camera was resolved with (one built by hand, or edited with `Calibration.WithControl(string, string)`: another rectify_alpha). It is the source's base calibration and, for every pipeline built on the source afterwards, the calibration before any recalibration: the canvas, the depth and recalibration's base. Kept across a close and reopen. The calibration is copied (it may be disposed at once); one of another eye size is scaled to the capture's. null: the camera's own again, with its correction store. A mono calibration makes the source of a stereo camera mono (`FrameSource.IsMono`: the picture as it comes is the one eye). hasCorrectionStore: keep the camera's stored correction (recalibration reads and writes it) - only when the calibration is the camera's own (an equal copy); false: none, as for a calibration built by hand. An open source, or one a pipeline runs on: DepzException(InvalidState). Python: a CameraSource over a CameraInfo whose base_calibration is not the camera's.

#### CameraSource.CameraInfo *(property)*

```csharp
public CameraInfo CameraInfo { get; }
```

The camera.

#### CameraSource.ModeSlug *(property)*

```csharp
public string? ModeSlug { get; }
```

The capture mode's slug; null: the camera's default.

#### CameraSource.EyeSize *(property)*

```csharp
public (int Width, int Height)? EyeSize { get; }
```

The eye size delivered; null: the camera's rule.

#### CameraSource.IsLive *(property)*

```csharp
public override bool IsLive { get; }
```

A live camera (not a recording or a program's own source).

#### CameraSource.FrameRecordsActive *(property)*

```csharp
public bool FrameRecordsActive { get; }
```

The exposures come from the camera's own record of each frame (a DEPZ Odin with the firmware feature frame-info, on Linux), read when asked: false once the thread that reads them gave up, and before Open; a Varius that writes it into its pictures: by the last one (Python: frame_records_active).

### CameraControls

```csharp
public sealed class CameraControls
```

A live camera's control handle (Python: CameraSource.camera_controls, get / set).

#### CameraControls.Get

```csharp
public unsafe double? Get(string name)
```

The control's value read from the device; null when it could not be read.

#### CameraControls.Set

```csharp
public unsafe bool Set(string name, double value)
```

Writes the value (as a whole number; the SDK's exposures in ms, exposure_ms, exposure_min_ms and exposure_max_ms, as given); false when the camera refused it or the handle is gone. A storage control is read-only: DepzException InvalidArgument.

### SourceImage

```csharp
public sealed class SourceImage
```

One picture a program's own source gives: BGR8 (both eyes side by side for a stereo source) and its time. The pixels are read in place (pinned) until the next grab.

#### SourceImage.SourceImage *(constructor)*

```csharp
public SourceImage(ReadOnlyMemory<byte> bgr, int width, int height, long ptsUs, int strideBytes = 0)
```

BGR8 pixels; rows StrideBytes apart (0: Width * 3).

#### SourceImage.Bgr *(property)*

```csharp
public ReadOnlyMemory<byte> Bgr { get; }
```

The pixels.

#### SourceImage.Width *(property)*

```csharp
public int Width { get; }
```

Width, pixels.

#### SourceImage.Height *(property)*

```csharp
public int Height { get; }
```

Height, pixels.

#### SourceImage.StrideBytes *(property)*

```csharp
public int StrideBytes { get; }
```

Bytes from one row to the next.

#### SourceImage.PtsUs *(property)*

```csharp
public long PtsUs { get; }
```

Source-local time, µs.

### CustomFrameSource

```csharp
public abstract class CustomFrameSource : FrameSource
```

A program's own frame source over the C ABI's custom source (Python: a FrameSource subclass). Override OpenSource and GrabImage (CloseSource if needed). The library calls them on the thread that grabs (the pipeline's, under a pipeline), one at a time. An exception becomes the call's failure: a DepzException with its code, any other with a code by its type (timeout, not_found, io_error, ...).

#### CustomFrameSource.OpenSource

```csharp
protected abstract SourceInfo OpenSource()
```

Opens it and describes it.

#### CustomFrameSource.GrabImage

```csharp
protected abstract SourceImage? GrabImage(TimeSpan? timeout)
```

The next picture within timeout (null: no limit); null: nothing in time. The end of a finite source: throw DepzException(ErrorCode.EndOfStream).

#### CustomFrameSource.CloseSource

```csharp
protected virtual void CloseSource()
```

Closes it; it may be opened again.

#### CustomFrameSource.ListCameraControls

```csharp
protected virtual IReadOnlyList<Control> ListCameraControls()
```

Its camera controls with their values now (Python: FrameSource.list_camera_controls): the pipeline's controls of scope Camera on it. Empty: none.

#### CustomFrameSource.HasCameraControlHandle *(property)*

```csharp
protected virtual bool HasCameraControlHandle { get; }
```

A control handle (Python: FrameSource.camera_controls not None): true, and CameraControlGet / CameraControlSet are the camera's. Asked once, when the library's source is made. False: a write is unavailable ("a program's frames"), a read gives the list's value.

#### CustomFrameSource.CameraControlGet

```csharp
protected virtual double? CameraControlGet(string name)
```

The handle's read of one control; null: not readable.

#### CustomFrameSource.CameraControlSet

```csharp
protected virtual bool CameraControlSet(string name, double value)
```

The handle's write of the value as given (not rounded); false: the camera refused it (unavailable). A storage control is refused before this is called.

#### CustomFrameSource.IsLive *(property)*

```csharp
public override bool IsLive { get; }
```

A live camera (not a recording or a program's own source).

## Inference (models)

### InferenceSettings

```csharp
public sealed record InferenceSettings
```

The inference library's settings (Python: InferenceSettings).

#### InferenceSettings.TensorrtOptLevel *(property)*

```csharp
public int TensorrtOptLevel { get; init; } = 1
```

TensorRT's builder optimisation level, 0..5.

#### InferenceSettings.ModelIndex *(property)*

```csharp
public string? ModelIndex { get; init; }
```

A mirror of the model files (https://, file://); null: the depz.ai resolver.

#### InferenceSettings.EngineIndex *(property)*

```csharp
public string? EngineIndex { get; init; }
```

A mirror of the engine packs' files for `DepzInference.InstallEngines` (a base URL https://, http://, file://, or a folder serving each pinned file by its name; its options' `EngineInstallOptions.IndexMirror` wins); null: the manifest's URLs. The files are checked by the same sizes and hashes. Python: engine_index (DEPZ_ENGINE_INDEX).

#### InferenceSettings.FromEnv

```csharp
public static unsafe InferenceSettings FromEnv()
```

The defaults overwritten by the DEPZ_* variables that are set.

### ModelInfo

```csharp
public sealed record ModelInfo(string Slug, string Label, bool Neural, bool Mono, bool OutputsDepth, double MaxDisparityPx, bool DisparityOffsetVerified, bool ConsistencyCheck, IReadOnlyList<ModelVariantInfo> Variants)
```

One model family of the catalog (Python: ModelInfo).

#### ModelInfo.DepthOutput *(property)*

```csharp
public string DepthOutput { get; init; } = "metric"
```

What the model's depth is (contracts/models.json depth_output): "metric" (metres: every stereo model, and Metric3D given the canvas's focal length) or "relative_inverse" (an affine function of the inverse depth: Depth Anything; its depth_scale / depth_offset make it metres, `DepthStage.FitDepthScale`). Python: ModelInfo.depth_output.

#### ModelInfo.DefaultFor *(property)*

```csharp
public string? DefaultFor { get; init; }
```

The catalog's recommendation: "stereo" (the default model of a stereo camera), "mono" (of one eye) or null. Python: ModelInfo.default_for.

#### ModelInfo.DefaultVariant *(property)*

```csharp
public string? DefaultVariant { get; init; }
```

With `DefaultFor`: the recommended variant; else null. Python: ModelInfo.default_variant.

#### ModelInfo.Licence *(property)*

```csharp
public string? Licence { get; init; }
```

The licence of the model's weights ("MIT", "non-commercial"); null: none given. Python: ModelInfo.licence.

#### ModelInfo.LicenceUrl *(property)*

```csharp
public string? LicenceUrl { get; init; }
```

Where the licence is written; null: nowhere given. Python: ModelInfo.licence_url.

### ModelVariantInfo

```csharp
public sealed record ModelVariantInfo(string Slug, string Label, int InputWidth, int InputHeight, double DisparityErrorPx)
```

One variant of a model (Python: ModelVariantInfo).

### EngineInfo

```csharp
public sealed record EngineInfo(string Slug, string Kind, string Device, bool Available, string Precisions, bool ExplicitOnly, string Options, bool Installed, int Usable, string UnavailableReason, string RuntimeVersion, bool Untested, bool Hidden)
```

One engine the SDK knows and whether this host runs it (Python: EngineInfo).

#### EngineInfo.EngineClass *(property)*

```csharp
public string EngineClass { get; init; } = "cpu"
```

The engine's coarse hardware class: "cpu", "igpu" or "nvidia" (engines.json engine_class; the classes and their ranks are its engine_classes); "cpu" for an engine the contract does not name (a program's own); "unknown" for a class this binding does not know (a later library's). What a model's recommended and minimum engine class are matched against. Python: EngineInfo.engine_class.

### RegionLimits

```csharp
public sealed record RegionLimits(int MinWidth, int MinHeight, int GoodWidth, int GoodHeight, int InputMultiple, int LeftMarginMaxPx, int LeftMarginShare)
```

The limits of a region of the frame and of a model input, in pixels at the model's density (engines.json region_limits: the same for every model and engine today). Python: RegionLimits.

### ModelSupport

```csharp
public sealed record ModelSupport(bool Ok, string Code, string Precision, bool Verified, string Reason)
```

Whether an engine may run a model at a size (Python: ModelSupport).

#### ModelSupport.RegionKind *(property)*

```csharp
public string RegionKind { get; init; } = "any"
```

"any": a region of the variant's frame runs at its own size; "listed": only at one of RegionSizes (Python: region_kind).

#### ModelSupport.RegionSizes *(property)*

```csharp
public IReadOnlyList<(int Height, int Width)> RegionSizes { get; init; } = Array.Empty<(int, int)>()
```

The sizes a region may use, (height, width), smallest first (Python: region_sizes).

#### ModelSupport.MinInput *(property)*

```csharp
public (int Height, int Width)? MinInput { get; init; }
```

The smallest input the engine computes the model correctly at, (height, width); null: no floor (Python: min_input).

#### ModelSupport.RegionLimits *(property)*

```csharp
public RegionLimits RegionLimits { get; init; } = new RegionLimits(0, 0, 0, 0, 0, 0, 0)
```

The limits of a region and of a model input: the narrowest and lowest region (MinWidth, MinHeight), the sizes below which the networks measurably lose accuracy (GoodWidth, GoodHeight), the multiple a model input's sides are (InputMultiple), and the left margin of real scene kept beside a region: min(LeftMarginMaxPx, region width / LeftMarginShare). Python: region_limits.

### InferenceInfo

```csharp
public sealed record InferenceInfo(string Model, string Variant, string Engine, int InputWidth, int InputHeight, bool Mono, bool OutputsDepth, int MaxConcurrentRuns, double? MaxDisparityPx = null)
```

What an inference runs. MaxDisparityPx: the model's disparity ceiling in input pixels (the catalog's, else the own model's; null: none or not known), which the depth stage's reliability filter drops the edge of (Python: max_disparity_px).

#### InferenceInfo.Label *(property)*

```csharp
public string Label { get; init; } = ""
```

Its display name (Python: InferenceBase.label).

### RunningEngineInfo

```csharp
public sealed record RunningEngineInfo(string Slug, string? Precision, int? Fp32Layers, int? TotalLayers, int? OptLevel, int MaxConcurrentRuns)
```

The engine a built model runs on, as it really runs: what a TensorRT plan was built as, which the slug alone does not say. Precision: "fp16" / "fp32", null when the engine leaves it to the runtime's default; Fp32Layers, TotalLayers, OptLevel: TensorRT's (the layers an FP16 build kept in FP32, the plan's layers, the builder optimization level 0-5), null for other engines; MaxConcurrentRuns: the runs in flight at once. Python: RunningEngineInfo.

### EngineCacheStatus

```csharp
public sealed record EngineCacheStatus(string Family, string Variant, int TensorrtPlans, long TensorrtBytes, int? TensorrtOptLevel)
```

What the engine caches hold for one model variant: its TensorRT plans (any precision, TensorRT version or GPU), their size on disk with their descriptions, and the builder optimization level (0-5) the newest was built with (null without a plan; a plan whose description does not record it: 3, TensorRT's own default). Python: EngineCacheStatus.

### EnginePack

```csharp
public sealed record EnginePack(string Name, IReadOnlyList<string> Engines, bool Offered, bool Installed, long DownloadSize, long DiskSize, IReadOnlyList<EnginePackComponent> Components)
```

One engine pack of the manifest for this platform (`DepzInference.ListEnginePacks`): its engines, whether the platform has files for it (Offered), whether every component is installed, the bytes to download and on disk, and its components.

### EnginePackComponent

```csharp
public sealed record EnginePackComponent(string Name, bool Offered, string? Version, string? Source, bool Installed, long DownloadSize, long DiskSize, string? Licence, bool LicenceAcceptance)
```

A component of an engine pack: Source "download" (fetched into the engines folder), "bundled" (ships with the SDK) or "system" (the operating system's); null Source: not offered for this platform. Licence: its licence id; LicenceAcceptance: whether installing it needs the licence accepted (`EngineInstallOptions.AcceptLicenses`).

### EnginePacks

```csharp
public sealed record EnginePacks(string EnginesDir, string Platform, IReadOnlyList<EnginePack> Packs)
```

The engine packs of the manifest for this platform, and where they install.

### EngineCpus

```csharp
public enum EngineCpus
{
    Default = 0,
    Big = 1,
    Little = 2,
    All = 3,
}
```

The CPU cores an engine runs on (mnn; DEPZ_CPUS_*).

- `Default`: The engine's default.
- `Big`: The fast cores of a big.LITTLE CPU.
- `Little`: The slow cores of a big.LITTLE CPU.
- `All`: Every core.

### EngineOptions

```csharp
public sealed record EngineOptions
```

Options of the engine that runs a model (Python: build_inference's engine_options; the names an engine takes: `EngineInfo.Options`). null: the engine's default. An option the engine does not take, or a wrong value: DepzException(invalid_argument) naming it, before anything is downloaded.

#### EngineOptions.NumThreads *(property)*

```csharp
public int? NumThreads { get; init; }
```

The threads inside one run (onnx, openvino, mnn), at least 1; null: the CPUs this process may use.

#### EngineOptions.MaxConcurrentRuns *(property)*

```csharp
public int? MaxConcurrentRuns { get; init; }
```

The runs in flight at once (onnx, openvino, rknn), at least 1; null: the engine's default.

#### EngineOptions.Cpus *(property)*

```csharp
public EngineCpus Cpus { get; init; } = EngineCpus.Default
```

The cores (mnn): big, little or all.

#### EngineOptions.CpuList *(property)*

```csharp
public IReadOnlyList<int>? CpuList { get; init; }
```

The cores (mnn) as core numbers, at most 64; instead of `Cpus`.

#### EngineOptions.Extras *(property)*

```csharp
public IReadOnlyDictionary<string, string>? Extras { get; init; }
```

The engine's own options by name, each value as JSON text ("true", "3"): openvino do_models_cache, tensorrt builder_optimization_level. Never num_threads, max_concurrent_runs or cpus (the properties above).

### EngineInstallOptions

```csharp
public sealed record EngineInstallOptions
```

Where and how `DepzInference.InstallEngines` installs (the C ABI's depz_engines_options_t). null members: the defaults.

#### EngineInstallOptions.EnginesDir *(property)*

```csharp
public string? EnginesDir { get; init; }
```

The engines folder; null: the shared one the library searches (%LOCALAPPDATA%\depz\engines; $XDG_DATA_HOME/depz/engines or ~/.local/share/depz/engines; ~/Library/Application Support/depz/engines). Packs installed elsewhere are found only through `DepzInference.AddEngineSearchPath`.

#### EngineInstallOptions.IndexMirror *(property)*

```csharp
public string? IndexMirror { get; init; }
```

A base URL (https://, http://, file://) or a folder that serves the pinned files by their names (a mirror; the files are still checked against the SDK's sha256 and size); null: DEPZ_ENGINE_INDEX, else the manifest's own URLs.

#### EngineInstallOptions.AcceptLicenses *(property)*

```csharp
public IReadOnlyList<string>? AcceptLicenses { get; init; }
```

The licences accepted, such as "nvidia" (the cuda and tensorrt packs) or "rockchip": a pack whose licence is not accepted is refused before any download.

### RegionStatus

```csharp
public enum RegionStatus
{
    Supported = 0,
    NoSmallerSize = 2,
    NoInputSize = 3,
}
```

What a region plan made of the rectangle (Python: RegionStatus; contracts/region/ region_status.json, frozen ids). Every status but Supported means the whole frame; a status is a result, never an error. Every calibration shows a region (a wide-angle one: a part of its view window); the retired id 1 (refused_wide_angle, last produced by 0.3.4) is never given.

- `Supported`: The plan holds: a region and its model input, or the whole frame (no rectangle asked for).
- `NoSmallerSize`: The model runs only at listed sizes and none is smaller than the whole frame's: the whole frame.
- `NoInputSize`: The model declares no input size (no density to plan the region at): the whole frame.

### RegionPlan

```csharp
public sealed record RegionPlan(RegionStatus Status, InferenceRoi? Region, (int Height, int Width)? ModelInput)
```

The result of `DepzInference.PlanRegion` (Python: RegionPlan): Region, the region to run (`PipelineConfig.Roi`; null: the whole frame); ModelInput, the model input (Height, Width) to build the model at (`DepzInference.BuildInference`'s input size; null: the variant's own).

### DepzInference

```csharp
public static class DepzInference
```

The models, the engines and the cache (Python: the module depz_camera_sdk_inference).

#### DepzInference.Configure

```csharp
public static void Configure(InferenceSettings settings)
```

Puts the inference settings of the SDK (Python: configure_inference): in force until the next call, whatever `DepzSdk.Configure` does.

#### DepzInference.CurrentInferenceSettings

```csharp
public static InferenceSettings CurrentInferenceSettings()
```

The inference settings in force: the last `Configure`'s, else `InferenceSettings.FromEnv`. Python: current_inference_settings.

#### DepzInference.ListModels

```csharp
public static unsafe IReadOnlyList<ModelInfo> ListModels()
```

The catalog's models (contracts/models.json).

#### DepzInference.DescribeEngines

```csharp
public static unsafe IReadOnlyList<EngineInfo> DescribeEngines()
```

Every engine and whether this host runs it, a snapshot.

#### DepzInference.ModelSupport

```csharp
public static unsafe ModelSupport ModelSupport(string slug, string? variant, string engine, (int Width, int Height)? inputSize = null)
```

Whether an engine may run a model at a size; size null: the variant's own.

#### DepzInference.InputSizeSupport

```csharp
public static unsafe (string Kind, IReadOnlyList<(int Height, int Width)> Sizes) InputSizeSupport(string slug, string? engine = null)
```

Which input sizes BuildInference's inputSize takes for a model on an engine (null: the default rule's): "any" (a multiple of the engine's step; Sizes the catalog's) or "listed" (only Sizes), each (height, width). An unknown model: DepzException(not_found). Python: input_size_support.

#### DepzInference.ModelFiles

```csharp
public static unsafe IReadOnlyList<string> ModelFiles(string slug, string variant, string? engine = null, (int Width, int Height)? inputSize = null)
```

The files DownloadModel fetches (and BuildInference runs) for the same arguments, without fetching anything: absolute paths under the cache root, the entry point first (none for a classical matcher). The request is checked as DownloadModel checks it.

#### DepzInference.DefaultModel

```csharp
public static unsafe (string Family, string Variant)? DefaultModel(string? engine = null, bool mono = false)
```

The model to run on an engine when nobody chooses one, on this host: (family, variant), or null (none for this engine here; engine null: none). A recommendation: the SDK never applies it. mono: the model for a depth source of one eye (a mono camera, or a monocular model on one eye of a stereo camera), whatever the engine: the catalog's default_for "mono" (Metric3D). Python: default_model(engine_slug, mono=).

#### DepzInference.ParseEngineSlug

```csharp
public static unsafe (string Kind, string DeviceOrEp) ParseEngineSlug(string slug)
```

An engine slug's two parts ("openvino-GPU.0": "openvino", "GPU.0"; a bare kind: its tail ""). A malformed slug: DepzException(invalid_argument). Python: parse_engine_slug.

#### DepzInference.IsModelCached

```csharp
public static unsafe bool IsModelCached(string slug, string variant, string? engine = null, (int Width, int Height)? inputSize = null)
```

Whether a build with the same arguments starts from the cache, without the network (engine null: the files of any engine the default rule would try are enough, as one whose file cannot be had gives way). For offline preparation (Python: is_model_cached); not needed before `BuildInference`, which fetches what it lacks.

#### DepzInference.DownloadModel

```csharp
public static unsafe IReadOnlyList<string> DownloadModel(string slug, string variant, string? engine = null, (int Width, int Height)? inputSize = null, ProgressCallback? progress = null)
```

Downloads (and checks) a model's files for an engine and size. Blocks. For offline preparation - an installer, a cache filled ahead of time (Python: download_model); not needed before `BuildInference`, which fetches what it lacks on first use. progress: the step Download, which of how many files, its bytes, the speed, the time left; nothing when all is there. A cancel keeps what came, and the next call goes on from it. null: `DepzSdk.SetProgress`'s function.

#### DepzInference.BuildInference

```csharp
public static unsafe Inference BuildInference(string slug, string variant, string? engine = null, (int Width, int Height)? inputSize = null, ProgressCallback? progress = null, EngineOptions? options = null)
```

Loads a model on an engine (Python: build_inference). engine null: the first engine of the host the rule allows; options null: the engine's defaults. The model's files are downloaded on first use when the cache lacks them. progress: the steps Download and Prepare (ProgressDetail.Building: TensorRT makes the model's plan, minutes, once per model, size and GPU); return false to cancel (ErrorCode.Aborted, nothing created). null: `DepzSdk.SetProgress`'s function.

#### DepzInference.PrepareModel

```csharp
public static void PrepareModel(string slug, string variant, string? engine = null, (int Width, int Height)? inputSize = null, EngineOptions? options = null, ProgressCallback? progress = null)
```

Makes a later start with the same arguments fast: downloads the model and makes its engine once, so that a TensorRT plan is built and kept, then releases it. For an installer or a program's first screen. Blocks. An engine whose pack is missing is an error that names the install (`InstallEngines`); nothing is installed here. Arguments and progress as `BuildInference`.

#### DepzInference.InstallEngines

```csharp
public static unsafe void InstallEngines(IReadOnlyList<string> packs, ProgressCallback? progress = null, EngineInstallOptions? options = null)
```

Installs engine packs (the runtimes the neural engines need: "cpu", "dml", "openvino", "cuda12-bundled", ...; contracts/models/engines.json) once per machine, as `depz engines install` does: downloads (resuming an interrupted download), checks each file's sha256 and size, and extracts it into the engines folder under its lock. Blocks; an installed pack is not downloaded again. progress: the step Engines, the bytes of each file; return false to cancel (ErrorCode.Aborted; the partial download stays and the next call resumes it). Errors (DepzException): InvalidArgument (no pack, a name with a comma, a licence not accepted: details "licence"), NotFound (no pack of that name: details "packs"), UnsupportedPlatform (the pack has no files for this host), DownloadFailed (the network, a file that is not the pinned one), IoError (the folder). Another process installing into the folder holds its lock: this call waits for it (ProgressDetail.WaitingForOther). A model on the pack's engine can be built right after, in the same process.

#### DepzInference.InstallEnginesFrom

```csharp
public static unsafe void InstallEnginesFrom(string archive, ProgressCallback? progress = null, EngineInstallOptions? options = null)
```

Installs the packs of an archive written by `depz engines pack` (for a machine without network): every file must be one this SDK pins for those packs on this host; anything else is refused before anything is installed. No network. Blocks.

#### DepzInference.ListEnginePacks

```csharp
public static unsafe EnginePacks ListEnginePacks(EngineInstallOptions? options = null)
```

The engine packs of the manifest for this platform: each with its engines, whether the platform has files for it, whether it is installed, its download and disk sizes and its components (as `depz engines list`). Reads the engines folder only.

#### DepzInference.VerifyEngines

```csharp
public static unsafe int VerifyEngines(EngineInstallOptions? options = null)
```

Re-hashes every installed engine file; returns how many were checked. A file that differs from the pinned one: DepzException(IoError, details "mismatched").

#### DepzInference.PruneEngines

```csharp
public static unsafe int PruneEngines(EngineInstallOptions? options = null)
```

Removes the engine components no installed SDK's reference names (another SDK's keeps them) and completed downloads (an unfinished one stays, to resume); returns the components removed. Only when called.

#### DepzInference.ListEngines

```csharp
public static IReadOnlyList<string> ListEngines(string scope = "available")
```

Engine slugs of a scope, in the contract's order (Python: list_engines): "available" (runs on this host now, without the hidden ones: what a program offers), "detected" (runs here, hidden ones too), "full" (every engine the SDK knows, no host check) or "hidden" (the policy-hidden ones). Another scope: DepzException(InvalidArgument).

#### DepzInference.ProbeEngine

```csharp
public static unsafe EngineInfo ProbeEngine(string slug)
```

Whether an engine runs here: loads its runtime and checks the device and driver (`EngineInfo.Usable` 0 or 1; cached per process). DescribeEngines only looks at files.

#### DepzInference.EngineCacheStatus

```csharp
public static unsafe EngineCacheStatus EngineCacheStatus(string family, string variant)
```

What the engine caches hold for one model variant (its TensorRT plans: a settings panel shows it and offers `ClearEngineCaches` for the variant after a GPU or power-mode change). An unknown family or variant: DepzException(NotFound). Python: engine_cache_status.

#### DepzInference.ClearEngineCaches

```csharp
public static unsafe IReadOnlyList<string> ClearEngineCaches(IReadOnlyList<string>? kinds = null, string? family = null, string? variant = null)
```

Deletes engine caches under the cache root (`DepzSdk.GetCacheDir`); downloaded models are kept. kinds: "openvino", "onnx", "tensorrt", "mnn" (a program's own ONNX files converted on the device), "coreml", "migraphx"; null: all. With family and variant (both or neither): only that variant's TensorRT plans (kinds null or "tensorrt"). Returns what was deleted (the folders, or the variant's files); a file that cannot be deleted does not stop the rest. Call it with no engine running. Errors: an unknown kind, one of family / variant, another kind with a family: InvalidArgument; an unknown family or variant: NotFound - nothing deleted. A list of more than 1 MiB of paths: InvalidArgument with details "cleared" true (the caches ARE cleared, the list is lost). Python: clear_engine_caches.

#### DepzInference.AddEngineSearchPath

```csharp
public static unsafe void AddEngineSearchPath(string dir)
```

Adds a directory the engines' runtimes are searched in (process-wide).

#### DepzInference.PlanRegion

```csharp
public static unsafe RegionPlan PlanRegion((double X, double Y, double W, double H)? roi, string inference, string variant, (int Width, int Height) eyeSize, string? engine = null, (int Height, int Width)? fullSize = null)
```

What a pipeline is built with to run a model on a region (Python: plan_region): the region, the model input that holds it, and what the plan made of the rectangle. roi: x, y, w, h, fractions of the rectified frame; null: the whole frame (Region null, ModelInput the variant's own size, or the portrait one for a portrait eye). inference / variant: the model (models.json slug and variant); eyeSize: one camera eye (Width, Height), only its aspect ratio matters; engine: null, the engine `BuildInference` would take; fullSize: the model input (Height, Width) the whole frame runs at (the region's density), null its own. Pure: no download, no pipeline. An unknown model or variant: DepzException(NotFound); a bad eye size, rectangle or full size: DepzException(InvalidArgument).

#### DepzInference.InputSizeForEye

```csharp
public static (int Height, int Width)? InputSizeForEye(string model, string variant, (int Width, int Height) eyeSize, string? engine = null)
```

The model input (Height, Width) to build variant with for the whole frame of a camera whose eye is eyeSize (Width, Height); null: the variant's own size (a landscape or square eye). A portrait eye (a Varius V) gets a portrait input. Python: input_size_for_eye (the whole-frame plan's model input).

### Inference

```csharp
public sealed class Inference : IDisposable
```

A model loaded on an engine (Python: an InferenceBase); give it to a `DepthStage`, or run it on a canvas pair yourself.

#### Inference.Info *(property)*

```csharp
public unsafe InferenceInfo Info { get; }
```

What it runs.

#### Inference.Infer

```csharp
public unsafe void Infer(ReadOnlySpan<byte> left, ReadOnlySpan<byte> right, int width, int height, Span<float> output)
```

Runs the model once on a canvas pair (BGR8, the model's input size; right null for a mono model) into output (F32, left's size, packed rows): disparity in canvas pixels, or depth in metres for a model that outputs depth.

#### Inference.EngineInfo

```csharp
public unsafe RunningEngineInfo? EngineInfo()
```

What its engine runs as (a TensorRT plan's precision and layers); null for a model without an engine (a classical matcher, an own model that reports none). Python: engine_info().

#### Inference.Warmup

```csharp
public void Warmup()
```

The engine's first run (one run with every input zero; a GPU's or NPU's first compile happens here), what a depth stage does before its first frame. Blocks. Python: warmup().

#### Inference.SetIntrinsics

```csharp
public void SetIntrinsics(double fx, double fy, double cx, double cy)
```

The canvas intrinsics in pixels: the models that use them (Metric3D: its metric depth) keep them, the others ignore them; what a depth stage does when the canvas changes. Python: set_intrinsics().

#### Inference.ControlSet

```csharp
public unsafe void ControlSet(string name, double value)
```

Sets one of the model's controls (SGBM's block_size): the same values, coercion and errors as the pipeline's inference controls (an unknown name: NotFound; a value it does not take, a read-only control: InvalidArgument). Waits for a running infer; the next one runs with the value. Python: control_set().

#### Inference.ControlSet

```csharp
public unsafe void ControlSet(string name, string value)
```

Sets a control that takes one word of a list (as `ControlSet(string, double)`).

#### Inference.ControlGet

```csharp
public unsafe Control ControlGet(string name)
```

One of the model's controls with the value in force, also after a pipeline's inference controls or `DepthStage.FitDepthScale` changed it (an unknown name: NotFound). The members of an enum are not in it (EnumValues empty): the pipeline's inference controls give them. Python: control_get().

#### Inference.Dispose

```csharp
public void Dispose()
```

Releases this reference (a depth stage keeps its own).

## Engines

### TensorType

```csharp
public enum TensorType
{
    F32 = 1,
    F16 = 2,
    U8 = 3,
    I32 = 4,
    I64 = 5,
}
```

The element type of a tensor.

- `F32`: float32.
- `F16`: float16.
- `U8`: uint8.
- `I32`: int32.
- `I64`: int64.

### TensorSpec

```csharp
public sealed record TensorSpec(TensorType Type, IReadOnlyList<long> Shape)
```

A model input's type and shape (-1: a dimension of any size).

### Tensor

```csharp
public sealed unsafe class Tensor : IDisposable
```

A dense row-major tensor over memory it does not own: the library's (inside an engine's Run: valid only during the call) or a pinned array (`FromArray`: valid until disposed).

#### Tensor.FromArray

```csharp
public static Tensor FromArray<T>(T[] data, TensorType type, params long[] shape) where T : unmanaged
```

A tensor over a managed array, pinned until Dispose.

#### Tensor.Type *(property)*

```csharp
public TensorType Type { get; }
```

The element type.

#### Tensor.Shape *(property)*

```csharp
public IReadOnlyList<long> Shape { get; }
```

The shape.

#### Tensor.Bytes *(property)*

```csharp
public Span<byte> Bytes { get; }
```

The bytes (writable: an engine writes its outputs here).

#### Tensor.As

```csharp
public Span<T> As<T>() where T : unmanaged
```

The elements as T.

#### Tensor.Dispose

```csharp
public void Dispose()
```

Unpins the array.

### EngineSession

```csharp
public abstract class EngineSession : IDisposable
```

A model file loaded on a program's engine (see `InferenceEngine`).

#### EngineSession.Inputs *(property)*

```csharp
public abstract IReadOnlyList<TensorSpec> Inputs { get; }
```

The model's inputs, in declared order.

#### EngineSession.Outputs *(property)*

```csharp
public virtual IReadOnlyList<TensorSpec> Outputs { get; }
```

The model's outputs, in declared order (what Run writes; -1: a dimension of any size). Empty: the engine lists none (`ModelSession.RunOutputs` then has nothing to allocate).

#### EngineSession.Run

```csharp
public abstract void Run(IReadOnlyList<Tensor> inputs, IReadOnlyList<Tensor> outputs)
```

One run: reads the inputs and writes the outputs' bytes (buffers of the library, of the sizes the model gives). Blocks.

#### EngineSession.ParallelRuns *(property)*

```csharp
public virtual int ParallelRuns { get; }
```

The runs worth making at once.

#### EngineSession.Dispose

```csharp
public virtual void Dispose()
```

Frees the session.

### InferenceEngine

```csharp
public abstract class InferenceEngine
```

A program's own inference engine over the C ABI's engine callbacks (Python: InferenceEngine). Registered, it is one more engine of DescribeEngines and of `ModelSession.Open`, by its slug (the registry is the process's).

#### InferenceEngine.Slug *(property)*

```csharp
public abstract string Slug { get; }
```

"my-npu": unique among the engines.

#### InferenceEngine.Kind *(property)*

```csharp
public virtual string Kind { get; }
```

The runtime ("custom").

#### InferenceEngine.Precisions *(property)*

```csharp
public virtual string Precisions { get; }
```

Comma-separated: "fp32,fp16".

#### InferenceEngine.IsAvailable

```csharp
public virtual bool IsAvailable()
```

Whether this host can run it now.

#### InferenceEngine.Open

```csharp
public abstract EngineSession Open(string modelPath, IReadOnlyDictionary<string, object?> options)
```

Loads a model file with the engine's options (a JSON object, empty for none).

#### InferenceEngine.Register

```csharp
public static unsafe void Register(InferenceEngine engine)
```

Adds an engine to the process's registry. A slug that is taken: InvalidArgument.

#### InferenceEngine.Unregister

```csharp
public static unsafe void Unregister(string slug)
```

Takes an engine out of the registry; its open sessions stay valid.

### ModelSession

```csharp
public sealed unsafe class ModelSession : IDisposable
```

A model file loaded on any registered engine, by its slug (the SDK's or a program's): what a program's own model runs.

#### ModelSession.Open

```csharp
public static ModelSession Open(string engine, string modelPath, IReadOnlyDictionary<string, object?>? options = null)
```

Loads a model file on an engine with its options (null: none).

#### ModelSession.Inputs *(property)*

```csharp
public IReadOnlyList<TensorSpec> Inputs { get; }
```

The model's inputs.

#### ModelSession.Outputs *(property)*

```csharp
public IReadOnlyList<TensorSpec> Outputs { get; }
```

The model's outputs (what Run takes, in this order): -1 a dimension the run gives; an empty shape: an output whose shape only a run gives (mnn). Empty: the engine lists none.

#### ModelSession.ParallelRuns *(property)*

```csharp
public int ParallelRuns { get; }
```

The runs worth making at once.

#### ModelSession.EngineInfo

```csharp
public RunningEngineInfo EngineInfo()
```

What the session runs as (the engine's precision, TensorRT's layers and level). Python: InferenceEngine.engine_info().

#### ModelSession.Bind

```csharp
public void Bind(int slot, IReadOnlyList<Tensor> inputs, IReadOnlyList<Tensor> outputs)
```

Binds tensors to a slot (0 .. `ParallelRuns` - 1) once, for `RunBound`: their memory stays the caller's and must stay valid (a `Tensor.FromArray` not disposed) while bound; a later bind of the slot replaces it. No such slot: DepzException(InvalidArgument, details "slots").

#### ModelSession.RunBound

```csharp
public void RunBound(int slot)
```

Runs a bound slot: no allocation. Slots run concurrently, one run per slot at a time. A slot never bound: DepzException(InvalidState). Blocks.

#### ModelSession.Run

```csharp
public void Run(IReadOnlyList<Tensor> inputs, IReadOnlyList<Tensor> outputs)
```

One run. Blocks.

#### ModelSession.RunOutputs

```csharp
public EngineOutputs RunOutputs(IReadOnlyList<Tensor> inputs)
```

One run whose outputs the library allocates, of the shapes the run gives (an output whose dimension only the run knows). An empty output, or one not of the model's declared shape: DepzException Internal (details "shape", "declared"); the session goes on. Blocks.

#### ModelSession.Dispose

```csharp
public void Dispose()
```

Frees the session.

### EngineOutputs

```csharp
public sealed unsafe class EngineOutputs : IDisposable
```

The outputs of one `ModelSession.RunOutputs`, in the library's memory: each `Tensor` is valid until this is disposed.

#### EngineOutputs.Tensors *(property)*

```csharp
public IReadOnlyList<Tensor> Tensors { get; }
```

The outputs, in the session's order.

#### EngineOutputs.Dispose

```csharp
public void Dispose()
```

Frees the outputs; their tensors end.

### DepthInferenceBase

```csharp
public abstract class DepthInferenceBase
```

A program's own depth model (Python: DepthInferenceBase): Build() makes it an `Inference` like one of the catalog, which a DepthStage runs.

#### DepthInferenceBase.Slug *(property)*

```csharp
public abstract string Slug { get; }
```

The model's name.

#### DepthInferenceBase.Variant *(property)*

```csharp
public virtual string Variant { get; }
```

The variant.

#### DepthInferenceBase.Engine *(property)*

```csharp
public virtual string Engine { get; }
```

The engine it runs on, for information.

#### DepthInferenceBase.Label *(property)*

```csharp
public virtual string? Label { get; }
```

Its display name; null: the default rule ("<slug> on <engine>", else the slug). Python: InferenceBase.label.

#### DepthInferenceBase.InputSize *(property)*

```csharp
public virtual (int Width, int Height)? InputSize { get; }
```

The input size; null: any size.

#### DepthInferenceBase.Mono *(property)*

```csharp
public virtual bool Mono { get; }
```

A monocular model: Infer gets right = null.

#### DepthInferenceBase.OutputsDepth *(property)*

```csharp
public virtual bool OutputsDepth { get; }
```

Infer writes depth in metres, not disparity.

#### DepthInferenceBase.DepthOutput *(property)*

```csharp
public virtual string DepthOutput { get; }
```

What that depth is (Python DEPTH_OUTPUT): "metric", or "relative_inverse", an affine function of the inverse depth. A slug of the catalog takes the catalog's.

#### DepthInferenceBase.MetricNeedsIntrinsics *(property)*

```csharp
public virtual bool MetricNeedsIntrinsics { get; }
```

Its depth is metres only with the canvas's focal length (`SetIntrinsics`; Python METRIC_NEEDS_INTRINSICS): on a canvas without one it is relative.

#### DepthInferenceBase.MaxDisparityPx *(property)*

```csharp
public virtual double? MaxDisparityPx { get; }
```

The model's disparity ceiling in input pixels (Python MAX_DISPARITY_PX); null: none or not known. A slug of the catalog takes the catalog's.

#### DepthInferenceBase.Warmup

```csharp
public virtual void Warmup()
```

Once before the first frame.

#### DepthInferenceBase.SetIntrinsics

```csharp
public virtual void SetIntrinsics(double fx, double fy, double cx, double cy)
```

The canvas intrinsics, when they change.

#### DepthInferenceBase.Controls

```csharp
public virtual IReadOnlyList<Control> Controls()
```

The model's controls with their values now (Python: ControlOwner.controls): the scope `ControlScope.Inference` of the pipeline that runs it, `Inference.ControlGet` and `Inference.ControlSet(string, double)`. Empty (the default): none. What they are (all but the value) is read once, by `Build`; the values are read again between the model's calls, never during one: while `Infer` runs, a program reads the values before it. A monocular model with numbers named "depth_scale" and "depth_offset", with defaults, can be scaled by `DepthStage.FitDepthScale`.

#### DepthInferenceBase.ControlSet

```csharp
public virtual void ControlSet(string name, double value)
```

Sets one of its controls (a number; a switch: 0 or 1), the value already brought to the control's range, step and members (Python: control_set). Never during `Infer`: the call that sets it waits for a run in progress (after 10 s: DepzException Timeout, not set). An exception refuses the value.

#### DepthInferenceBase.ControlSet

```csharp
public virtual void ControlSet(string name, string value)
```

Sets one of its controls (an enum of words), as `ControlSet(string, double)`.

#### DepthInferenceBase.Infer

```csharp
public abstract void Infer(ImageView left, ImageView? right, Span<float> output, int outputStride)
```

Runs the model on a canvas pair (views valid only during the call) into output (F32, left's size, rows outputStride floats apart).

#### DepthInferenceBase.Build

```csharp
public unsafe Inference Build()
```

The model as an Inference.

## Frames

### PixelFormat

```csharp
public enum PixelFormat
{
    Bgr8 = 1,
    F32 = 2,
    XyzF32 = 3,
}
```

The pixels of an image.

- `Bgr8`: 3 x uint8, blue green red.
- `F32`: 1 x float32.
- `XyzF32`: 3 x float32 (a point cloud: X right, Y down, Z forward, metres).

### ImageKind

```csharp
public enum ImageKind
{
    Raw = 1,
    Left = 2,
    Right = 3,
    RectifiedLeft = 4,
    RectifiedRight = 5,
    Disparity = 6,
    Depth = 7,
    PointCloud = 8,
    CanvasLeft = 9,
    CanvasRight = 10,
}
```

The images a frame can carry.

- `Raw`: A grabbed frame decoded (side by side for stereo).
- `Left`: Raw left eye, BGR8.
- `Right`: Raw right eye, BGR8.
- `RectifiedLeft`: Rectified on the model's canvas, BGR8.
- `RectifiedRight`: Rectified on the model's canvas, BGR8.
- `Disparity`: Canvas pixels, F32; valid above 0.1 px.
- `Depth`: Metres, F32; 0 = no depth.
- `PointCloud`: Metres, XYZ_F32.
- `CanvasLeft`: Inside a stage's Process only (Python: StageFrame.left): the whole canvas the stage reads, BGR8 (the size its `StageGeometry` and `Stage.RequestedCanvas` say); null elsewhere. Read only: `StageFrame.PutImage(ImageKind, ReadOnlySpan, int, int, PixelFormat, int)` of this kind is refused.
- `CanvasRight`: As `CanvasLeft`, the right eye's canvas (Python: StageFrame.right).

### ImageView

```csharp
public sealed unsafe class ImageView : IDisposable
```

An image of a frame, zero copy: its bytes are the native frame's. Valid while the frame it came from is not disposed (an access after that throws ObjectDisposedException); `Memory` holds a reference of its own and stays valid for as long as it is reachable. Read only: the library's frame is shared.

#### ImageView.Dispose

```csharp
public void Dispose()
```

Releases a decoded picture (`FrameSource.DecodeToBgr(ReadOnlySpan)`, FrameSource.DecodeBgr), which belongs to no frame. An image of a frame: nothing, the frame is disposed.

#### ImageView.Width *(property)*

```csharp
public int Width { get; }
```

Width, pixels.

#### ImageView.Height *(property)*

```csharp
public int Height { get; }
```

Height, pixels.

#### ImageView.StrideBytes *(property)*

```csharp
public int StrideBytes { get; }
```

Bytes from one row to the next.

#### ImageView.Format *(property)*

```csharp
public PixelFormat Format { get; }
```

The pixel format.

#### ImageView.BytesPerPixel *(property)*

```csharp
public int BytesPerPixel { get; }
```

Bytes of one pixel.

#### ImageView.Channels *(property)*

```csharp
public int Channels { get; }
```

Values per pixel (3 for BGR8 and XYZ, 1 for F32).

#### ImageView.Bytes *(property)*

```csharp
public ReadOnlySpan<byte> Bytes { get; }
```

All the image's bytes, rows StrideBytes apart. A Span keeps nothing: hold the frame (or a decoded picture's view) for as long as the Span is read.

#### ImageView.Row

```csharp
public ReadOnlySpan<byte> Row(int y)
```

Row y's bytes.

#### ImageView.Row

```csharp
public ReadOnlySpan<T> Row<T>(int y) where T : unmanaged
```

Row y as values of T (float for F32 and XYZ, byte for BGR8).

#### ImageView.Pixels

```csharp
public ReadOnlySpan<T> Pixels<T>() where T : unmanaged
```

The whole image as values of T; only for rows without padding.

#### ImageView.Memory *(property)*

```csharp
public ReadOnlyMemory<byte> Memory { get; }
```

The bytes as Memory, with a native reference of its own: valid while the Memory is reachable, even after the frame is disposed. A Span of it keeps nothing: hold the Memory for as long as the Span is read.

#### ImageView.ToArray

```csharp
public byte[] ToArray()
```

A copy of the pixels, rows packed (Width * BytesPerPixel apart).

### FrameTiming

```csharp
public sealed record FrameTiming(long ExposureStartNs, long ExposureEndNs, long MidExposureNs, long ExposureNs, long RowTimeNs, long TimestampUncertaintyNs, long ExposureUncertaintyNs, string ClockDomain, string TimeSource, long? UtcOffsetNs, int Rows, double? Gain)
```

When a frame's rows were exposed, on the host clock, ns (Python: FrameTiming). Gain: the camera's gain control the frame was taken with (its value, not a factor); null: not known (the camera's own automatic runs, or the frame lies around a change of it). A Varius from firmware 6 on, a Varius V from 7, a Minima from 5, a Clarity from 4 say it in their MJPG pictures once a change has settled, in their own automatic too.

#### FrameTiming.RowExposureNs

```csharp
public (long Start, long End) RowExposureNs(int y)
```

The exposure of captured sensor row y: from ExposureStartNs + y * RowTimeNs for ExposureNs. For a point of a picture use `FramePacket.PointTimeNs(double, double, Picture, Eye)`.

### UvcFrameTime

```csharp
public sealed record UvcFrameTime(long Sequence, long BufferNs, long Headers, bool Complete, long? Pts, long? FirstDataStc, long? EofStc, long? SyncStc, long? SyncHostNs)
```

What the UVC payload headers of one frame say about its time (Python: timing.uvc_meta.UvcFrameTime): raw camera clock values (ticks, u32) and host times (ns). The exposure model turns it into a `FrameTiming`.

Parameters:

- `Sequence`: The driver's buffer sequence number (counts frames, gaps = lost).
- `BufferNs`: The driver's buffer timestamp (host clock, ns).
- `Headers`: Payload headers recorded for the frame.
- `Complete`: False when the metadata buffer overflowed (the frame's last headers, with its EOF, are missing).
- `Pts`: The PTS the frame's data carries; null when absent.
- `FirstDataStc`: STC of the first header carrying `Pts` after headers that carried another PTS; null when the buffer carries one PTS only.
- `EofStc`: STC of the header with the EOF flag (the frame's last data); null when absent.
- `SyncStc`: The STC of the frame's least late header (the sample the clock sync takes).
- `SyncHostNs`: Host time of that header, ns.

### CameraFrameRecord

```csharp
public sealed record CameraFrameRecord(long Frame, long Counter, long ExposureLines, long FrameLengthLines)
```

What a camera recorded itself about one frame of its sensor (Python: CameraFrameRecord; contracts/frame-info: a DEPZ Odin with the firmware feature frame-info; contracts/frame-block: a Varius writes it into its pictures): the exposure and the frame length in sensor lines.

Parameters:

- `Frame`: The number of the stream's frame this record belongs to (the driver's sequence, from 0 at the stream's start).
- `Counter`: The camera's frame counter of the record (unwrapped).
- `ExposureLines`: The exposure of that frame, sensor lines.
- `FrameLengthLines`: The frame length (VTS) of that frame, sensor lines.

### RawFrame

```csharp
public sealed unsafe class RawFrame : IDisposable
```

A raw frame from a source: the camera's bytes and when it was taken (Python: RawFrame). Dispose it when done (its bytes are the native frame's).

#### RawFrame.DeviceTime *(property)*

```csharp
public UvcFrameTime? DeviceTime { get; }
```

The raw camera-clock record the frame's timing was made from (the frame's UVC payload headers summed up: Linux, a live camera with its metadata node, or a recording of one); null when the system gave none (Python: RawFrame.device_time).

#### RawFrame.FrameRecord *(property)*

```csharp
public CameraFrameRecord? FrameRecord { get; }
```

The camera's own record this frame's exposure was taken from (a DEPZ Odin with frame records, a Varius that writes them into its pictures, live or recorded); null when the exposure came from the controls (Python: RawFrame.frame_record).

#### RawFrame.PtsUs *(property)*

```csharp
public long PtsUs { get; }
```

Source-local time of the capture library, µs.

#### RawFrame.Sequence *(property)*

```csharp
public long Sequence { get; }
```

The source's frame counter, from 1, never reset. A camera: the frames captured, a gap is frames this program did not take or that came damaged. A recording: the grabs.

#### RawFrame.SourceFrameIdx *(property)*

```csharp
public long? SourceFrameIdx { get; }
```

Index in a recording; null live.

#### RawFrame.Timing *(property)*

```csharp
public FrameTiming? Timing { get; }
```

When its rows were exposed; null without timing.

#### RawFrame.Payload *(property)*

```csharp
public ReadOnlySpan<byte> Payload { get; }
```

The bytes as the camera sent them (MJPEG or YUYV); empty for a source that has none (a program's own source: see `Image`).

#### RawFrame.Image *(property)*

```csharp
public ImageView? Image { get; }
```

The decoded frame (side by side for stereo): decoded by the first question, on that thread; null when the frame has none (a damaged one: it does not decode).

#### RawFrame.Dispose

```csharp
public void Dispose()
```

Releases the frame's native reference.

### Eye

```csharp
public enum Eye
{
    Left = 1,
    Right = 2,
}
```

Which eye a frame's depth is in.

- `Left`: The left eye.
- `Right`: The right eye.

### Intrinsics

```csharp
public sealed record Intrinsics(double Fx, double Fy, double Cx, double Cy)
```

Pinhole intrinsics, pixels (Python: Intrinsics).

### FramePacket

```csharp
public sealed unsafe class FramePacket : IDisposable
```

One frame out of the pipeline: its number, times and images, null for a stream it does not carry (Python: FramePacket). The images are zero-copy views of the native frame: valid until this packet is disposed.

#### FramePacket.FrameNumber *(property)*

```csharp
public long FrameNumber { get; }
```

The pipeline's counter.

#### FramePacket.PtsUs *(property)*

```csharp
public long PtsUs { get; }
```

Source-local time, µs.

#### FramePacket.SourceFrameIdx *(property)*

```csharp
public long? SourceFrameIdx { get; }
```

Index in a recording; null live.

#### FramePacket.Timing *(property)*

```csharp
public FrameTiming? Timing { get; }
```

When its rows were exposed.

#### FramePacket.Intrinsics *(property)*

```csharp
public Intrinsics? Intrinsics { get; }
```

The pinhole intrinsics of this frame's images (the rectified eyes, disparity, depth: the canvas they were rectified onto), pixels (Python: FramePacket.intrinsics); null for a source without a calibration.

#### FramePacket.Image

```csharp
public ImageView? Image(ImageKind kind)
```

An image of this frame by kind; null when it does not carry it.

#### FramePacket.Left *(property)*

```csharp
public ImageView? Left { get; }
```

The raw left eye, BGR8.

#### FramePacket.Right *(property)*

```csharp
public ImageView? Right { get; }
```

The raw right eye, BGR8.

#### FramePacket.RectifiedLeft *(property)*

```csharp
public ImageView? RectifiedLeft { get; }
```

The rectified left eye on the canvas, BGR8.

#### FramePacket.RectifiedRight *(property)*

```csharp
public ImageView? RectifiedRight { get; }
```

The rectified right eye on the canvas, BGR8.

#### FramePacket.Disparity *(property)*

```csharp
public ImageView? Disparity { get; }
```

Disparity, canvas pixels, F32.

#### FramePacket.Depth *(property)*

```csharp
public ImageView? Depth { get; }
```

Depth, metres, F32; 0 = none.

#### FramePacket.PointCloud *(property)*

```csharp
public ImageView? PointCloud { get; }
```

Point cloud, metres, XYZ F32.

#### FramePacket.Roi *(property)*

```csharp
public (double X, double Y, double W, double H)? Roi { get; }
```

The region the model ran on (fractions of the rectified frame); null: the whole frame.

#### FramePacket.RightShiftPx *(property)*

```csharp
public int RightShiftPx { get; }
```

The pipeline's disparity offset.

#### FramePacket.IsSnapshot *(property)*

```csharp
public bool IsSnapshot { get; }
```

A photo-mode snapshot.

#### FramePacket.Eye *(property)*

```csharp
public Eye Eye { get; }
```

The eye depth and the point cloud are in.

#### FramePacket.RectifiedEye *(property)*

```csharp
public ImageView? RectifiedEye { get; }
```

The rectified picture Depth and the point cloud line up with, the one to show next to them: RectifiedRight when Eye is Right, else RectifiedLeft (Python: rectified_eye).

#### FramePacket.Dispose

```csharp
public void Dispose()
```

Releases the frame's native reference (the images' Spans end with it).

### InferenceRoi

```csharp
public sealed record InferenceRoi(double X, double Y, double W, double H)
```

A region of the rectified frame, fractions (Python: InferenceRoi).

#### InferenceRoi.FrameWidth *(property)*

```csharp
public int FrameWidth { get; init; }
```

The whole-frame width at the model's scale, px (0: not known).

#### InferenceRoi.PixelRect

```csharp
public (int X, int Y, int W, int H) PixelRect(int width, int height)
```

The region in pixels of a frame of this size: (x, y, w, h).

## Cameras

### CameraState

```csharp
public enum CameraState
{
    Usable = 0,
    NeedsUpdate = 1,
    Unusable = 2,
    Busy = 3,
}
```

What an attached camera can be used for.

- `Usable`: The SDK opens it.
- `NeedsUpdate`: Old firmware: usable after an update.
- `Unusable`: No update helps; the code says why.
- `Busy`: Another program writes it now (its write lock is held): nothing of it was read; look again later.

### AttachedCamera

```csharp
public sealed record AttachedCamera(string Name, string Serial, string Device, bool? Accessible)
```

A DEPZ camera the system lists (`DepzSdk.ListCameras`), found without opening it. Name and Serial as its USB descriptor gives them ("" none); Device: the system's name of its capture device, for people; Accessible: Linux: this user may open it, null where the system does not tell without opening (Python: AttachedCamera).

#### AttachedCamera.AppProvided *(property)*

```csharp
public bool AppProvided { get; init; }
```

The program handed this camera over (`DepzSdk.AddUsbDevice`); false: the system lists it (Python: app_provided).

### SystemInfo

```csharp
public sealed record SystemInfo(string Os, string OsRelease, string Machine, string? Board, RecalibrationProfile RecalibrationProfile, IReadOnlyList<AttachedCamera>? Cameras = null)
```

Facts about this computer (`DepzSdk.GetSystemInfo`), read at the time of the call (Python: SystemInfo). Os: "linux", "windows", "macos". OsRelease: the system's release as it reports it (Environment.OSVersion). Machine: the processor architecture in the system's own word ("x86_64", "aarch64", "AMD64", "arm64"). Board: the single-board computer of contracts/boards.json this is ("rpi4", "rk3588", "jetson"), null on any other. RecalibrationProfile: the profile this computer runs by default (light on a Raspberry Pi 4). Cameras: the DEPZ cameras the system lists (nothing opened); null when not asked or when the list cannot be read.

### CameraStatus

```csharp
public sealed class CameraStatus
```

One attached camera and what it can be used for (Python: CameraStatus).

#### CameraStatus.Serial *(property)*

```csharp
public string Serial { get; }
```

"" for a unit that shows none.

#### CameraStatus.Name *(property)*

```csharp
public string Name { get; }
```

"DEPZ Varius"; "" when it names none.

#### CameraStatus.State *(property)*

```csharp
public CameraState State { get; }
```

Usable, needs an update, or unusable.

#### CameraStatus.Code *(property)*

```csharp
public ErrorCode? Code { get; }
```

null for a usable camera, else why not.

#### CameraStatus.Message *(property)*

```csharp
public string Message { get; }
```

The code's meaning; "" for a usable camera.

#### CameraStatus.Camera *(property)*

```csharp
public CameraInfo? Camera { get; }
```

The resolved camera of a usable entry; null otherwise.

### ModeGeometry

```csharp
public sealed record ModeGeometry(double ScaleX, double ScaleY, double CropX = 0, double CropY = 0, string Eye = "", string Kind = "native")
```

Which part of the sensor's picture one eye of a capture mode shows, and at what scale (Python: ModeGeometry). The sensor's picture is the eye image the camera's calibration is for; the eye's pixel (x, y) shows the sensor's point (CropX + (x + 0.5) * ScaleX - 0.5, CropY + (y + 0.5) * ScaleY - 0.5). A mode the SDK offers has ScaleX == ScaleY and no crop.

### CaptureMode

```csharp
public sealed record CaptureMode(string Slug, int Width, int Height, int EyeW, int EyeH, double Fps, string Fourcc, bool Stereo, bool IsDefault)
```

One capture mode the SDK offers (Python: CaptureMode).

#### CaptureMode.Mono *(property)*

```csharp
public bool Mono { get; }
```

A mode of one eye.

#### CaptureMode.Geometry *(property)*

```csharp
public ModeGeometry Geometry { get; init; } = new ModeGeometry(1, 1)
```

The mode's geometry on the sensor's picture (Python: geometry).

### LensModel

```csharp
public enum LensModel
{
    Opencv5,
    Opencv8,
    Kb4,
    Eucm,
    Splined,
}
```

The lens model of a calibration (contracts/calibration/lens_models.json; Python: LensModel). Its word: `LensModelExtensions.Value`.

- `Opencv5`: "opencv5": OpenCV's pinhole model, 5 distortion terms.
- `Opencv8`: "opencv8": OpenCV's rational model, 8 distortion terms.
- `Kb4`: "kb4": Kannala-Brandt, a fisheye (wide-angle).
- `Eucm`: "eucm": the enhanced unified camera model (wide-angle).
- `Splined`: "splined": a splined model (wide-angle).

### LensModelExtensions

```csharp
public static class LensModelExtensions
```

The words of `LensModel`.

#### LensModelExtensions.Value

```csharp
public static string Value(this LensModel m)
```

The contract's word: "opencv5", "opencv8", "kb4", "eucm", "splined" (Python: value).

### CalibrationSource

```csharp
public enum CalibrationSource
{
    Name = 1,
    Flash = 2,
    Web = 3,
    Frames = 4,
    Cache = 5,
}
```

Where a camera's calibration was read from (Python: CalibrationSource).

- `Name`: The word in the camera's USB name (schemes 5 and 8).
- `Flash`: The camera's flash record (schemes 51, 81, 30, ...).
- `Web`: The web copy, by serial and calibration number.
- `Frames`: The camera's first pictures (a Varius from firmware 8 on, a Varius V from 7 on, a Clarity from 2 on, a Minima from 5 on).
- `Cache`: This computer's copy of a calibration the first pictures or the web gave before (`Settings.CalibrationCache`).

### CameraInfo

```csharp
public sealed class CameraInfo : IDisposable
```

A resolved camera: identity, capture modes, calibration. Holds no device open (Python: CameraInfo).

#### CameraInfo.Serial *(property)*

```csharp
public unsafe string Serial { get; }
```

The camera's serial.

#### CameraInfo.Name *(property)*

```csharp
public unsafe string Name { get; }
```

"DEPZ Varius".

#### CameraInfo.CameraFamily *(property)*

```csharp
public unsafe string CameraFamily { get; }
```

"varius", "minima", "clarity", "odin", "odin_mini".

#### CameraInfo.EyeRotationsDeg *(property)*

```csharp
public unsafe (int Left, int Right) EyeRotationsDeg { get; }
```

The turn of the left and of the right eye (degrees, + counter-clockwise; 0, 90 or -90): not (0, 0) for a Varius V, whose eyes the SDK turns; by the camera's model and its firmware (Python: eye_rotations_deg).

#### CameraInfo.EyesSwapped *(property)*

```csharp
public bool EyesSwapped { get; }
```

The camera sends its left eye in the right half of the frame and its right eye in the left half (the Ultra Short Varius V); the SDK puts them back (Python: eyes_swapped).

#### CameraInfo.IsStereo *(property)*

```csharp
public bool IsStereo { get; }
```

Two eyes.

#### CameraInfo.Firmware *(property)*

```csharp
public int? Firmware { get; }
```

F of the camera's name "<serial>-<F>-<N>-<V>" (Python: firmware); null: not known (a build without the calibration part).

#### CameraInfo.CalibrationNumber *(property)*

```csharp
public int? CalibrationNumber { get; }
```

N, the number of the calibration the camera carries: 1 the factory's, then counting up (Python: calibration_number); null: not known.

#### CameraInfo.CalibrationScheme *(property)*

```csharp
public int? CalibrationScheme { get; }
```

V, the scheme of the stored calibration: 5, 8, 51, 81, ... (Python: calibration_scheme); null: not known.

#### CameraInfo.CalibrationCrc *(property)*

```csharp
public unsafe string? CalibrationCrc { get; }
```

The stored calibration's CRC, 4 hexadecimal digits in lower case (Python: calibration_crc); null: none.

#### CameraInfo.CalibrationSource *(property)*

```csharp
public CalibrationSource? CalibrationSource { get; }
```

Where the calibration was read from (Python: calibration_source); null: not known.

#### CameraInfo.Modes *(property)*

```csharp
public unsafe IReadOnlyList<CaptureMode> Modes { get; }
```

The capture modes the SDK offers.

#### CameraInfo.Mode *(property)*

```csharp
public CaptureMode? Mode { get; }
```

The default capture mode.

#### CameraInfo.BaseCalibration *(property)*

```csharp
public Calibration BaseCalibration { get; }
```

The camera's base calibration (from its flash).

#### CameraInfo.Dispose

```csharp
public void Dispose()
```

Releases the native handle.

### Calibration

```csharp
public sealed class Calibration : IDisposable
```

A calibration, read only: a value (Python: Calibration).

#### Calibration.IsStereo *(property)*

```csharp
public bool IsStereo { get; }
```

Two eyes.

#### Calibration.BaselineM *(property)*

```csharp
public double BaselineM { get; }
```

The baseline, metres; 0 for a mono calibration.

#### Calibration.LensModel *(property)*

```csharp
public unsafe LensModel LensModel { get; }
```

The calibration's lens model (Python: lens_model).

#### Calibration.ImageWidth *(property)*

```csharp
public int ImageWidth { get; }
```

The eye width the calibration is for.

#### Calibration.ImageHeight *(property)*

```csharp
public int ImageHeight { get; }
```

The eye height the calibration is for.

#### Calibration.FocalNativePx *(property)*

```csharp
public double FocalNativePx { get; }
```

The rectified focal length at the image size, px (a wide-angle model: the lens's pixels per radian on its axis). Python: focal_native_px.

#### Calibration.FromJson

```csharp
public static unsafe Calibration FromJson(string json)
```

A calibration read from the SDK calibration JSON (contracts/calibration/sdk_json.md): one camera (mono) or two (stereo). Text that is not such a calibration: DepzException(calibration_malformed). Python: Calibration.from_json.

#### Calibration.Rescaled

```csharp
public Calibration Rescaled(int width, int height)
```

A new calibration for eyes of width x height, the same aspect ratio as the image size (another size or ratio: DepzException(invalid_argument)). Python: Calibration.rescaled.

#### Calibration.Controls

```csharp
public unsafe IReadOnlyList<Control> Controls()
```

The calibration's controls with their values in it: canvas_fit_mode, and rectify_alpha (OpenCV); a wide-angle model's view window is the pipeline's (ControlScope.View). Python: Calibration.controls().

#### Calibration.WithControl

```csharp
public unsafe Calibration WithControl(string name, double value)
```

A new calibration with one control set (a number; a bool is 0 / 1), coerced as the reference's control_set (clamped to [min, max], snapped to the step; rectify_alpha -1: OpenCV's automatic alpha) and the rectification made again. A name it has not: DepzException(NotFound); a value it does not take: DepzException(InvalidArgument). This calibration is not changed (a value). Python: Calibration.control_set.

#### Calibration.WithControl

```csharp
public Calibration WithControl(string name, bool value)
```

A new calibration with a bool control set (as `WithControl(string, double)` with 1 / 0).

#### Calibration.WithControl

```csharp
public unsafe Calibration WithControl(string name, string value)
```

A new calibration with an enum control of words set (canvas_fit_mode "fit", "fill", ...; a number given as text is read as a number). As `WithControl(string, double)`; a word the enum has not: DepzException(InvalidArgument).

#### Calibration.ToJson

```csharp
public unsafe string ToJson()
```

The SDK calibration JSON (contracts/calibration/sdk_json.md).

#### Calibration.Dispose

```csharp
public void Dispose()
```

Releases the native handle.

### CameraModel

```csharp
public sealed record CameraModel(string Id, string Sku, IReadOnlyList<string> FormerSkus, string SerialPrefix, string CameraFamily, string FirmwareImage, string UsbPid, (int Left, int Right) EyeRotationsDeg, bool EyesSwapped, bool Mono, string LensClass, double? BaselineM, string Name, string ShortName)
```

One camera model of the DEPZ product catalog (contracts/camera_models.json): what a valid serial names. Data compiled into the library: no I/O (Python: CameraModel). EyeRotationsDeg: of sensors that send the picture as they are mounted; a firmware can turn one of them, a camera's own are `CameraInfo.EyeRotationsDeg`.

#### CameraModel.OfSerial

```csharp
public static unsafe CameraModel? OfSerial(string serial)
```

The model a valid camera serial names (the bare serial "VRX6L1PSJ4": a catalog prefix + exactly 8 of A-Z 0-9); null for a serial that is not valid. Python: camera_model_of_serial.

#### CameraModel.OfPid

```csharp
public static unsafe CameraModel? OfPid(string pid)
```

The model of a USB product id: 4 hexadecimal digits, any case ("E004"); null: none. Python: depz_camera_metadata_codec.codec.camera_model_of_pid.

#### CameraModel.OfSku

```csharp
public static unsafe CameraModel? OfSku(string sku)
```

The model of a catalog sku, of today or a former one; null: none. Python: depz_camera_metadata_codec.codec.camera_model_of_sku.

#### CameraModel.ToDict

```csharp
public IReadOnlyDictionary<string, object?> ToDict()
```

Its fields by their snake_case names, in the reference's order (baseline_m null for a mono model). Python: to_dict().

## Controls

### ControlScope

```csharp
public enum ControlScope
{
    Pipeline = 1,
    Inference = 2,
    Calibration = 3,
    View = 8,
    Camera = 4,
    Filter = 5,
    Stage = 7,
}
```

Who a control belongs to.

- `Pipeline`: The pipeline.
- `Inference`: The model.
- `Calibration`: The calibration.
- `View`: A wide-angle calibration's view window (coverage, azimuth_deg, elevation_deg, projection).
- `Camera`: The camera.
- `Filter`: A filter, by its slug.
- `Stage`: A stage, by its name.

### ControlType

```csharp
public enum ControlType
{
    Int = 1,
    Float = 2,
    Bool = 3,
    Enum = 4,
}
```

A control's value type.

- `Int`: An integer.
- `Float`: A number.
- `Bool`: 0 or 1.
- `Enum`: One of its members.

### EnumMember

```csharp
public sealed record EnumMember(double Value, string? ValueText, string Label)
```

One member of an enum control.

### Control

```csharp
public sealed record Control
```

A control: data (Python: Control). A value is a number, or text for an enum whose members are words (`IsText`).

#### Control.Name *(property)*

```csharp
public string Name { get; init; } = ""
```

The identifier within its owner.

#### Control.Label *(property)*

```csharp
public string Label { get; init; } = ""
```

A short noun (data).

#### Control.Unit *(property)*

```csharp
public string Unit { get; init; } = ""
```

"px", "m", "%"; "" unitless.

#### Control.Type *(property)*

```csharp
public ControlType Type { get; init; } = ControlType.Float
```

The value type.

#### Control.IsText *(property)*

```csharp
public bool IsText { get; init; }
```

An enum of words: ValueText and DefaultText hold the values.

#### Control.Min *(property)*

```csharp
public double Min { get; init; } = double.NaN
```

The lower bound; NaN: none.

#### Control.Max *(property)*

```csharp
public double Max { get; init; } = double.NaN
```

The upper bound; NaN: none.

#### Control.Step *(property)*

```csharp
public double Step { get; init; } = double.NaN
```

The step; NaN: none.

#### Control.Value *(property)*

```csharp
public double Value { get; init; }
```

The value in force.

#### Control.ValueText *(property)*

```csharp
public string? ValueText { get; init; }
```

The value in force of an enum of words.

#### Control.Default *(property)*

```csharp
public double Default { get; init; }
```

The default.

#### Control.DefaultText *(property)*

```csharp
public string? DefaultText { get; init; }
```

The default of an enum of words.

#### Control.EnumValues *(property)*

```csharp
public IReadOnlyList<EnumMember> EnumValues { get; init; } = Array.Empty<EnumMember>()
```

The members of an enum control.

#### Control.Writable *(property)*

```csharp
public bool Writable { get; init; } = true
```

It can be set.

#### Control.HasValue *(property)*

```csharp
public bool HasValue { get; init; } = true
```

False: the value is not known (Python: value None), a camera control the camera could not read back; Value and ValueText then mean nothing.

#### Control.HasDefault *(property)*

```csharp
public bool HasDefault { get; init; } = true
```

False: the control has no default (Python: default None); Default and DefaultText then mean nothing.

#### Control.AutoCompanion *(property)*

```csharp
public string? AutoCompanion { get; init; }
```

The automatic switch that makes it read only while on ("auto_exposure" for "exposure"); null: none.

#### Control.UpdatableByAuto *(property)*

```csharp
public bool UpdatableByAuto { get; init; } = true
```

With AutoCompanion: its value reads back what the automatic sets while that switch is on.

### ControlSet

```csharp
public sealed class ControlSet
```

The controls of one scope of a pipeline (Python: ControlSet).

#### ControlSet.Scope *(property)*

```csharp
public ControlScope Scope { get; }
```

The scope.

#### ControlSet.Owner *(property)*

```csharp
public string? Owner { get; }
```

The stage's name or the filter's slug; null for the other scopes.

#### ControlSet.List

```csharp
public unsafe IReadOnlyList<Control> List()
```

Every control of the scope.

#### ControlSet.Get

```csharp
public unsafe Control Get(string name)
```

One control.

#### ControlSet.Set

```csharp
public unsafe void Set(string name, double value)
```

Sets a number (int, float, bool 0/1, a numeric enum); the value is coerced: Get gives the value in force.

#### ControlSet.Set

```csharp
public unsafe void Set(string name, string value)
```

Sets an enum of words.

#### ControlSet.SetMany

```csharp
public unsafe IReadOnlyList<string> SetMany(IReadOnlyDictionary<string, object> values)
```

Sets several controls (a number, a bool or an enum's word each); the names not applied (unknown, refused, a bad value), empty when all were (Python: set_many). The model's, the rectification's (view) and a filter's are applied in one step of a running pipeline, in the order given: no frame shows some of them only. The camera's: the automatic switches first, then the rest in the camera's own order, unknown names last; a control that already reads the value asked for is not written again (depz_controls_set_many_json).

#### ControlSet.SetMany

```csharp
public IReadOnlyList<string> SetMany(IReadOnlyDictionary<string, double> values)
```

`SetMany(IReadOnlyDictionary)` of numbers, such as a ready set of the automatic exposure (`DepzSdk.ExposureLowBlur`).

#### ControlSet.Reset

```csharp
public unsafe IReadOnlyList<string> Reset()
```

Every control of the scope back to its default: the names not applied; empty when all were (Python: reset() -> list[str]).

## Online recalibration

### RecalibrationMode

```csharp
public enum RecalibrationMode
{
    Off = 1,
    Manual = 2,
    Continuous = 3,
}
```

What recalibration does while the pipeline runs.

- `Off`: Keeps the stored correction in force and does not change it; only watches (the status's RowMisalignmentPx and DistanceShiftPx, every few seconds).
- `Manual`: Measures; corrects only on Recalibration.Trigger().
- `Continuous`: Measures and corrects by itself.

### RecalibrationProfile

```csharp
public enum RecalibrationProfile
{
    Normal = 1,
    Light = 2,
}
```

How much work recalibration does.

- `Normal`: The richer matcher, a measurement every 2 s in steady state.
- `Light`: A fifth of the matching cost, a measurement every 10 s.

### RecalibrationState

```csharp
public enum RecalibrationState
{
    Unavailable = 0,
    Off = 1,
    Starting = 2,
    NoTexture = 3,
    Aligned = 4,
    Adjusting = 5,
    Drift = 6,
    Misaligned = 7,
    NotEnoughData = 8,
}
```

Recalibration's state (contracts/recalibration/status.json).

- `Unavailable`: Not available.
- `Off`: Off.
- `Starting`: No measurement yet.
- `NoTexture`: Too few matched points.
- `Aligned`: Aligned.
- `Adjusting`: A correction is pending and will be applied.
- `Drift`: A correction is pending and waits for a trigger.
- `Misaligned`: Poor, nothing pending: see Reason.
- `NotEnoughData`: Too few or too weak matches to judge the alignment (ShapeGrade Unknown): no evidence of a misalignment.

### RecalibrationGrade

```csharp
public enum RecalibrationGrade
{
    Unknown = 0,
    Good = 1,
    Fair = 2,
    Poor = 3,
}
```

The alignment's grade.

- `Unknown`: Not measured.
- `Good`: Good.
- `Fair`: Fair.
- `Poor`: Poor.

### RecalibrationDistance

```csharp
public enum RecalibrationDistance
{
    Unverified = 0,
    Verified = 1,
    Shifted = 2,
}
```

What the depth scale rests on (Python: RecalibrationDistance). A stereo pair shows its rows plainly and its depth scale hardly at all, so this is no grade.

- `Unverified`: Nothing checks the depth scale: the factory's, a stored one, or the tracker's own.
- `Verified`: The depth scale was set from a known distance in this run.
- `Shifted`: The tracker sees the depth scale off by more than its bar, and it is not corrected.

### RecalibrationReason

```csharp
public enum RecalibrationReason
{
    FirstFrame,
    FewPoints,
    Undetermined,
    MatchesDisagree,
    RolledBack,
    TooFarOff,
    NothingSignificant,
    Applied,
    WithinTolerance,
    NotSignificant,
    WaitingPersist,
    WaitingInterval,
    WaitingFiner,
    HeldTerm,
    CorrectionDue,
    ApplyDeferred,
    FrameSize,
    EyesSwapped,
    LowResolution,
}
```

What the tracker decided at the last measurement (Python: RecalibrationReason; contracts/recalibration/status.json "reason"). Its word and meaning: `RecalibrationCodeExtensions`.

- `FirstFrame`: "first_frame": waiting for the first frame.
- `FewPoints`: "few_points": not enough matched points.
- `Undetermined`: "undetermined": the matches do not determine a correction.
- `MatchesDisagree`: "matches_disagree": the matched points do not agree with one another.
- `RolledBack`: "rolled_back": the last correction did not hold up on new frames: taken back.
- `TooFarOff`: "too_far_off": the calibration is too far off to correct.
- `NothingSignificant`: "nothing_significant": no significant correction to apply.
- `Applied`: "applied": a correction is applied (in continuous mode, or on a trigger).
- `WithinTolerance`: "within_tolerance": within tolerance.
- `NotSignificant`: "not_significant": not significant yet.
- `WaitingPersist`: "waiting_persist": waiting for the change to persist.
- `WaitingInterval`: "waiting_interval": waiting between patches.
- `WaitingFiner`: "waiting_finer": waiting for more frames to confirm a finer correction.
- `HeldTerm`: "held_term": misaligned in a term whose auto-correction is off.
- `CorrectionDue`: "correction_due": a correction is due: recalibrate to apply it.
- `ApplyDeferred`: "apply_deferred": the correction could not be applied yet.
- `FrameSize`: "frame_size": the frame's aspect ratio differs from the calibration's.
- `EyesSwapped`: "eyes_swapped": the camera gives its eyes in swapped halves of the frame (its firmware): nothing is corrected or stored.
- `LowResolution`: "low_resolution": the frame is too small to measure on (less than 640 px per eye): nothing is measured or corrected, the correction in force stays.

### RecalibrationUnavailable

```csharp
public enum RecalibrationUnavailable
{
    Mono,
    LensModel,
}
```

Why recalibration is unavailable (Python: RecalibrationUnavailable; contracts/recalibration/status.json "unavailable").

- `Mono`: "mono": the camera has one eye: there is nothing to align.
- `LensModel`: "lens_model": recalibration has no geometry for the calibration's lens model.

### RecalibrationCodeExtensions

```csharp
public static class RecalibrationCodeExtensions
```

The words of `RecalibrationReason` and `RecalibrationUnavailable` (status.json's codes) and their English meanings, for logs.

#### RecalibrationCodeExtensions.Value

```csharp
public static string Value(this RecalibrationReason r)
```

The code ("first_frame", ...). Python: value.

#### RecalibrationCodeExtensions.Meaning

```csharp
public static string Meaning(this RecalibrationReason r)
```

An English phrase for logs. Python: meaning.

#### RecalibrationCodeExtensions.Value

```csharp
public static string Value(this RecalibrationUnavailable u)
```

The code ("mono", "lens_model"). Python: value.

#### RecalibrationCodeExtensions.Meaning

```csharp
public static string Meaning(this RecalibrationUnavailable u)
```

An English phrase for logs. Python: meaning.

### RecalibrationConfig

```csharp
public sealed record RecalibrationConfig
```

Settings of recalibration (Python: RecalibrationConfig).

#### RecalibrationConfig.Mode *(property)*

```csharp
public RecalibrationMode Mode { get; init; } = RecalibrationMode.Continuous
```

The mode.

#### RecalibrationConfig.Profile *(property)*

```csharp
public RecalibrationProfile? Profile { get; init; }
```

The profile; null: this computer's (light on a Raspberry Pi 4, else normal; DEPZ_PROFILE_DEFAULT).

#### RecalibrationConfig.Persist *(property)*

```csharp
public bool Persist { get; init; } = true
```

The correction is written to the camera.

#### RecalibrationConfig.WebCopy *(property)*

```csharp
public bool WebCopy { get; init; } = true
```

With Persist: a copy of the correction on the web.

#### RecalibrationConfig.HeldTerms *(property)*

```csharp
public CorrectionTerms HeldTerms { get; init; } = CorrectionTerms.None
```

The terms recalibration may not change (Python: the auto_* fields off).

### Correction

```csharp
public sealed record Correction(double Pitch, double Roll, double Yaw, double Ty)
```

A calibration correction, term by term, radians (Python: Correction).

#### Correction.IsFinite *(property)*

```csharp
public bool IsFinite { get; }
```

All terms finite.

#### Correction.AsArray

```csharp
public double[] AsArray()
```

[pitch, roll, yaw, ty].

#### Correction.Vertical *(property)*

```csharp
public double Vertical { get; }
```

The row offset at the image centre, / focal length (Python: vertical): -Pitch.

#### Correction.Offset *(property)*

```csharp
public double Offset { get; }
```

The disparity offset at the image centre, / focal length: what moves the depth scale (Python: offset): Yaw.

### RecalibrationStatus

```csharp
public sealed record RecalibrationStatus
```

Recalibration's state, a snapshot (Python: RecalibrationStatus).

#### RecalibrationStatus.Available *(property)*

```csharp
public bool Available { get; init; }
```

false for a mono camera or a lens model without support.

#### RecalibrationStatus.Code *(property)*

```csharp
public RecalibrationUnavailable? Code { get; init; }
```

Why recalibration is unavailable (status.json "unavailable"); null when available.

#### RecalibrationStatus.Mode *(property)*

```csharp
public RecalibrationMode Mode { get; init; }
```

The mode in force.

#### RecalibrationStatus.Profile *(property)*

```csharp
public RecalibrationProfile Profile { get; init; }
```

The profile in force.

#### RecalibrationStatus.State *(property)*

```csharp
public RecalibrationState State { get; init; }
```

The state.

#### RecalibrationStatus.ShapeGrade *(property)*

```csharp
public RecalibrationGrade ShapeGrade { get; init; }
```

The shape: how well the rows of the two eyes meet, judged against what the active depth model tolerates. Rows that are off cost the depth its surfaces, at every distance. Unknown also with `RecalibrationState.NotEnoughData`: the measurement cannot judge. It says nothing of the depth scale: that is `Distance`.

#### RecalibrationStatus.RowMisalignmentPx *(property)*

```csharp
public double RowMisalignmentPx { get; init; }
```

How far the rows of the two eyes miss each other under the calibration in use (rms over the image), in pixels of the depth model's input; NaN until measured. `ShapeGrade` is given for this number with two of its sigmas.

#### RecalibrationStatus.RowUncertaintyPx *(property)*

```csharp
public double RowUncertaintyPx { get; init; }
```

One-sigma uncertainty of `RowMisalignmentPx`; NaN until measured.

#### RecalibrationStatus.Distance *(property)*

```csharp
public RecalibrationDistance Distance { get; init; }
```

The distance: what the depth scale rests on. `RecalibrationDistance.Verified`: a known distance given in this run; `RecalibrationDistance.Shifted`: the tracker sees a disparity offset beyond its bar (0.5 px of a 640-wide image) that is not corrected (`DistanceShiftPx`); `RecalibrationDistance.Unverified`: neither. There is no grade: only a known distance verifies it.

#### RecalibrationStatus.DistanceShiftPx *(property)*

```csharp
public double DistanceShiftPx { get; init; }
```

How far the depth scale is seen off: the disparity offset the tracker sees against the calibration in use and has not corrected (signed), in pixels of the depth model's input at the image centre. NaN (none) while it sees none it can vouch for. NaN is no proof of a right scale (`Distance`).

#### RecalibrationStatus.DistanceUncertaintyPx *(property)*

```csharp
public double DistanceUncertaintyPx { get; init; }
```

One-sigma uncertainty of `DistanceShiftPx`; NaN with it.

#### RecalibrationStatus.DistanceErrorPerM *(property)*

```csharp
public double DistanceErrorPerM { get; init; }
```

`DistanceShiftPx` as what it does to the distances: the share of its distance a point near the image centre is off by, for every metre the depth gives it (signed: positive, the depth reads too far). 0.02 is 2 % at 1 m, 10 % at 5 m. NaN with `DistanceShiftPx`.

#### RecalibrationStatus.Points *(property)*

```csharp
public int Points { get; init; }
```

Matched points.

#### RecalibrationStatus.Coverage *(property)*

```csharp
public double Coverage { get; init; }
```

0..1.

#### RecalibrationStatus.VerticalPx *(property)*

```csharp
public double VerticalPx { get; init; }
```

The correction in force, model pixels.

#### RecalibrationStatus.RollDeg *(property)*

```csharp
public double RollDeg { get; init; }
```

The correction in force, degrees.

#### RecalibrationStatus.OffsetPx *(property)*

```csharp
public double OffsetPx { get; init; }
```

The correction in force, model pixels.

#### RecalibrationStatus.Correction *(property)*

```csharp
public Correction Correction { get; init; } = new Correction(0, 0, 0, 0)
```

The correction in force, term by term.

#### RecalibrationStatus.Reason *(property)*

```csharp
public RecalibrationReason? Reason { get; init; }
```

What the tracker decided at the last measurement (status.json "reason"); null when unavailable.

#### RecalibrationStatus.UnverifiedTerms *(property)*

```csharp
public CorrectionTerms UnverifiedTerms { get; init; }
```

Terms the matches could not vouch for.

#### RecalibrationStatus.UnverifiedReasons *(property)*

```csharp
public IReadOnlyDictionary<CorrectionTerms, string> UnverifiedReasons { get; init; } = new Dictionary<CorrectionTerms, string>()
```

Why each term of `UnverifiedTerms` could not be vouched for: a status.json "unverified_terms" code ("camera_still", "too_early", "not_covered", "uncertain", "implausible"). Python: unverified_terms, {term: code}.

#### RecalibrationStatus.Storage *(property)*

```csharp
public string Storage { get; init; } = ""
```

status.json "storage" value.

#### RecalibrationStatus.Measurements *(property)*

```csharp
public long Measurements { get; init; }
```

Measurements made.

#### RecalibrationStatus.CorrectionsApplied *(property)*

```csharp
public long CorrectionsApplied { get; init; }
```

Corrections applied.

#### RecalibrationStatus.Busy *(property)*

```csharp
public bool Busy { get; init; }
```

A triggered recalibration runs.

#### RecalibrationStatus.MeasureMs *(property)*

```csharp
public double MeasureMs { get; init; }
```

The last measurement's time, ms.

#### RecalibrationStatus.IntervalS *(property)*

```csharp
public double IntervalS { get; init; }
```

The time between measurements, s.

#### RecalibrationStatus.Error *(property)*

```csharp
public string? Error { get; init; }
```

Why the last correction could not be put in force (a log line); null when it was (Python: RecalibrationStatus.error).

### RecalibrationEventKind

```csharp
public enum RecalibrationEventKind
{
    Auto = 1,
    Manual = 2,
    Restore = 3,
    Reference = 4,
    Reset = 5,
    Rollback = 6,
}
```

What a recalibration event was.

- `Auto`: Continuous mode.
- `Manual`: A trigger.
- `Restore`: The stored correction, applied at start.
- `Reference`: A known distance.
- `Reset`: Back to the base calibration.
- `Rollback`: A correction that did not hold up, taken back.

### RecalibrationEvent

```csharp
public sealed record RecalibrationEvent(double Time, RecalibrationEventKind Kind, double BeforePx, double AfterPx, double VerticalPx, double RollDeg, double OffsetPx, Correction Correction)
```

One change recalibration made (Python: RecalibrationEvent).

### RecalibrationSample

```csharp
public sealed record RecalibrationSample(double Time, double RowMisalignmentPx, double RowUncertaintyPx, RecalibrationGrade ShapeGrade, double DistanceShiftPx, int Points, double Coverage)
```

One measurement of recalibration (Python: RecalibrationSample): Time, wall clock, seconds since the epoch; RowMisalignmentPx and RowUncertaintyPx as `RecalibrationStatus`'s at that time (its one-sigma uncertainty); ShapeGrade, the grade given for it (never Unknown); DistanceShiftPx, as the status's at that time (NaN: no offset seen); Points, the matched points the estimate rested on; Coverage, the share of the image (0..1) that held them.

### Recalibration

```csharp
public sealed class Recalibration
```

Online recalibration of a pipeline (Python: pipeline.recalibration).

#### Recalibration.Status

```csharp
public unsafe RecalibrationStatus Status()
```

The state now.

#### Recalibration.Configure

```csharp
public unsafe void Configure(RecalibrationConfig config)
```

Changes the settings while the pipeline runs.

#### Recalibration.Trigger

```csharp
public unsafe bool Trigger(TimeSpan? wait = null)
```

Recalibrates now; waits up to wait (null or zero: returns at once). True when a correction was applied.

#### Recalibration.ResetCorrection

```csharp
public void ResetCorrection(TimeSpan? wait = null)
```

Reset correction: back to the camera's base calibration, in force at once, and "no correction" stored in the camera (and its web copy when that is on) in every mode, whatever persist says; the mode stays (continuous starts over from the base calibration). A recording: DepzException Unavailable, details {"source": "recording"}. Python: reset_correction.

#### Recalibration.SetReferenceDistance

```csharp
public void SetReferenceDistance(double trueM, double measuredM, TimeSpan? wait = null)
```

Sets the depth scale from one known distance.

#### Recalibration.History

```csharp
public unsafe IReadOnlyList<RecalibrationEvent> History(double sinceS = 0)
```

This run's changes at or after sinceS (wall clock, seconds since the epoch).

#### Recalibration.Samples

```csharp
public unsafe IReadOnlyList<RecalibrationSample> Samples(double sinceS = 0)
```

This run's measurements at or after sinceS (wall clock, seconds since the epoch), oldest first (the last 1200): a snapshot. Python: samples(since).

## Settings and entry points (DepzSdk)

### CorrectionTerms

```csharp
public enum CorrectionTerms
{
    None = 0,
    Pitch = 1,
    Roll = 2,
    Yaw = 4,
    Ty = 8,
}
```

A term of a calibration correction (DEPZ_TERM_* bits).

- `None`: No term.
- `Pitch`: The right eye's pitch.
- `Roll`: The right eye's roll.
- `Yaw`: The right eye's yaw.
- `Ty`: The right eye's move up or down.

### LinuxBackend

```csharp
public enum LinuxBackend
{
    V4l2 = 0,
    Usbfs = 1,
}
```

How the SDK reaches cameras on Linux (Python: Settings.linux_backend, a string of LINUX_BACKENDS; DEPZ_LINUX_BACKEND); other systems ignore it.

- `V4l2`: "v4l2": the uvcvideo driver's video nodes.
- `Usbfs`: "usbfs": the USB device itself (/dev/bus/usb) with the SDK's own UVC code; read only: nothing is written into a camera, no stored correction.

### Settings

```csharp
public sealed record Settings
```

Everything the SDK would otherwise take from its environment (contracts/settings.json). Python: Settings. A source or pipeline made now uses the settings in force now (`DepzSdk.Configure`); one made earlier keeps its own.

#### Settings.DefaultCalibrationWebUrl *(constant)*

```csharp
public const string DefaultCalibrationWebUrl = "https://depz.ai"
```

The calibration website's default address.

#### Settings.CacheDir *(property)*

```csharp
public string? CacheDir { get; init; }
```

Root folder of the models and the engines' caches; null: the platform's cache folder.

#### Settings.DataDir *(property)*

```csharp
public string? DataDir { get; init; }
```

Root folder of what this device keeps of the cameras: calibrations (calibrations/) and corrections (corrections/), which may exist nowhere else. Emptying the cache folder does not delete it; null: the platform's data folder (in a Unity app on Android: the app's internal storage, set by the Unity package).

#### Settings.CalibrationWeb *(property)*

```csharp
public bool CalibrationWeb { get; init; } = true
```

Use the calibration website: read a camera's calibration and correction there when the camera itself does not give them, and send it a copy of a new correction. false: nothing is read from it or sent to it (DEPZ_CALIBRATION_WEB).

#### Settings.CalibrationWebUrl *(property)*

```csharp
public string CalibrationWebUrl { get; init; } = DefaultCalibrationWebUrl
```

Address of the calibration website, http or https; empty or no such address is refused with invalid_argument, also while the website is off (DEPZ_CALIBRATION_WEB_URL).

#### Settings.CalibrationWebTimeoutS *(property)*

```csharp
public double CalibrationWebTimeoutS { get; init; } = 2.0
```

Seconds one request to the website may take, all of it: name lookup, connection, answer; also what one look at the attached cameras waits for the website in all. Above 0 (DEPZ_CALIBRATION_WEB_TIMEOUT_S).

#### Settings.CalibrationCache *(property)*

```csharp
public bool CalibrationCache { get; init; } = true
```

Keep a calibration that came from the camera's first pictures or the website on this device (data folder, calibrations/) and read it there while the camera's name says it is the same one (DEPZ_CALIBRATION_CACHE).

#### Settings.CorrectionLocalCopy *(property)*

```csharp
public bool CorrectionLocalCopy { get; init; } = true
```

Keep the camera's correction on this device too (data folder, corrections/) and read it there when the camera holds none (DEPZ_CORRECTION_LOCAL_COPY).

#### Settings.CorrectionStore *(property)*

```csharp
public bool CorrectionStore { get; init; } = true
```

Read and write the calibration correction in the camera.

#### Settings.Recalibration *(property)*

```csharp
public RecalibrationMode? Recalibration { get; init; }
```

The recalibration mode of a pipeline given no RecalibrationConfig; null: continuous for a live camera, off for a recording.

#### Settings.RecalibrationHeldTerms *(property)*

```csharp
public CorrectionTerms RecalibrationHeldTerms { get; init; } = CorrectionTerms.None
```

The terms auto-recalibration of such a pipeline may not change.

#### Settings.LinuxBackend *(property)*

```csharp
public LinuxBackend LinuxBackend { get; init; } = LinuxBackend.V4l2
```

How cameras are reached on Linux (DEPZ_LINUX_BACKEND); other systems ignore it.

#### Settings.CameraClock *(property)*

```csharp
public bool? CameraClock { get; init; }
```

Time a live camera's frames by its own clock (FrameTiming.TimeSource "device_clock"); false: every frame by its arrival, with a larger uncertainty; null: on on Linux; on Windows and macOS, where the clock is read by command, on by default for some camera families only: on macOS for the Clarity (docs/guide.md) (DEPZ_CAMERA_CLOCK).

#### Settings.Progress *(property)*

```csharp
public ProgressMode Progress { get; init; } = ProgressMode.Auto
```

How the SDK's own progress line is shown (DEPZ_PROGRESS).

#### Settings.Log *(property)*

```csharp
public Action<LogLevel, string, string>? Log { get; init; }
```

The SDK's log records (level, logger, message), at or above `LogLevel`; null: the SDK is silent. Called from any thread of the SDK, also while a context is released: it must be thread-safe and must not call into the SDK; an exception it throws is dropped. logger is the reference's module path (contracts/sdk/log_events.json), message one English line for logs.

#### Settings.LogLevel *(property)*

```csharp
public LogLevel LogLevel { get; init; } = LogLevel.Warning
```

The least level handed to `Log`.

#### Settings.FromEnv

```csharp
public static unsafe Settings FromEnv()
```

The defaults overwritten by the DEPZ_* variables that are set (read by the library's depz_config_from_env, the contract's rules).

#### Settings.RecalibrationConfigFor

```csharp
public RecalibrationConfig RecalibrationConfigFor(bool live)
```

The recalibration of a pipeline given no RecalibrationConfig.

### DepzSdk

```csharp
public static class DepzSdk
```

The SDK's process-wide entry points (Python: the module depz_camera_sdk).

#### DepzSdk.Version *(property)*

```csharp
public static unsafe string Version { get; }
```

The native library's version: its PEP 440 release version ("0.3.0", "0.3.0rc1"; c_api.md).

#### DepzSdk.ApiVersion *(constant)*

```csharp
public const int ApiVersion = 1
```

The C ABI version this binding was generated for.

#### DepzSdk.HostClockNs

```csharp
public static long HostClockNs()
```

The host clock frame times are on, ns.

#### DepzSdk.HostClockDomain *(property)*

```csharp
public static string HostClockDomain { get; }
```

The name of the host clock frame times are on (Python: timing.HOST_CLOCK_DOMAIN; FrameTiming.ClockDomain): contracts/camera-timing/timing.json host_clock for this platform, "linux_monotonic", "windows_qpc" or "macos_mach".

#### DepzSdk.ExposureLowNoise *(property)*

```csharp
public static IReadOnlyDictionary<string, double> ExposureLowNoise { get; } = ExposureSet(0, 0)
```

Automatic exposure for the cleanest picture, the defaults: exposure first, as long as the frame allows, then gain. For `pipeline.Controls(ControlScope.Camera).SetMany` or a camera source's initialControls (Python: EXPOSURE_LOW_NOISE).

#### DepzSdk.ExposureLowBlur *(property)*

```csharp
public static IReadOnlyDictionary<string, double> ExposureLowBlur { get; } = ExposureSet(10, 1)
```

Automatic exposure for motion (SLAM, robots, a camera in the hand): gain first, and no exposure longer than one half period of the mains. It only sets these values: change any of them afterwards. Where the camera runs its own automatic, SetMany returns the limits' names as not applied (Python: EXPOSURE_LOW_BLUR).

#### DepzSdk.ExposureLowLight *(property)*

```csharp
public static IReadOnlyDictionary<string, double> ExposureLowLight { get; } = ExposureSet(80, 0)
```

Automatic exposure for dark rooms and a camera that stands still: as `ExposureLowNoise`, with the longest exposure the camera has, longer than a frame: in the dark fewer frames per second (Python: EXPOSURE_LOW_LIGHT).

#### DepzSdk.GetSystemInfo

```csharp
public static unsafe SystemInfo GetSystemInfo(bool listCameras = false)
```

Facts about this computer, read at the time of the call (Python: system_info). listCameras: also the DEPZ cameras the system lists (`ListCameras`; nothing is opened); false (the default): `SystemInfo.Cameras` null.

#### DepzSdk.Configure

```csharp
public static void Configure(Settings settings)
```

Puts the settings in force for what is made from now on. A value the SDK refuses (an empty `Settings.CalibrationWebUrl`, a time that is not above 0): DepzException (invalid_argument), and the settings before stay.

#### DepzSdk.CurrentSettings *(property)*

```csharp
public static Settings CurrentSettings { get; }
```

The settings in force: Configure's, else the environment's, read once at the first use. A DEPZ_* variable of a value it cannot have: DepzException (invalid_argument), at each use until Configure or the variable is right.

#### DepzSdk.GetCacheDir

```csharp
public static unsafe string GetCacheDir()
```

The SDK's cache root in force, an absolute path (models under models/, the engines' caches): the settings' cache folder, else the platform's per-user cache. Not created here: whoever writes into it creates it. Python: get_cache_dir().

#### DepzSdk.ScanCameras

```csharp
public static unsafe IReadOnlyList<CameraStatus> ScanCameras(bool web = true)
```

Every attached DEPZ camera, usable or not, with why not. web: true (the default): each calibration also from the web when the settings allow it (`Settings.CalibrationWeb`); false: no network at all for this call, the calibration from the camera alone. Python: scan_cameras(web=...).

#### DepzSdk.ListCameras

```csharp
public static unsafe IReadOnlyList<AttachedCamera> ListCameras()
```

The attached DEPZ cameras as the system lists them, found WITHOUT opening or reading any (no flash, no web): enumeration and USB descriptors alone; whether the SDK can use one is `ScanCameras`'s answer. A system the library cannot list yet gives an empty list. Python: system_info(list_cameras=True).cameras.

#### DepzSdk.FindCamera

```csharp
public static unsafe CameraInfo FindCamera(string? serial = null, bool web = true)
```

The attached camera with this serial (letter case ignored); null: the first usable one. None: DepzException(camera_not_found). web: as `ScanCameras`. Python: find_camera(serial, web=...).

#### DepzSdk.CameraCalibration

```csharp
public static Calibration CameraCalibration(string? serial = null, bool corrected = true)
```

The calibration of the attached camera with this serial (null: the first usable one), without starting a pipeline. corrected (the default): the base calibration with the camera's stored correction in force - what a pipeline started on the camera rectifies with before its first measurement; a camera with no stored correction is no error: the base calibration. corrected false: the base calibration. Only reads. Throws what `FindCamera` throws. Python: camera_calibration(serial, corrected).

#### DepzSdk.StoredCorrection

```csharp
public static unsafe Correction? StoredCorrection(string? serial = null)
```

The correction stored for the attached camera with this serial (null: the first usable one), without a pipeline: the one a started pipeline puts in force (radians), or null when there is none - controls never written, a stored zero (what `ClearCorrection` stores), no valid correction for this base in the camera nor on the web, one too large to be real; also a mono camera, a lens model without recalibration, a camera read through usbfs, the correction store off. Only reads. Python: stored_correction(serial).

#### DepzSdk.ClearCorrection

```csharp
public static void ClearCorrection(string? serial = null)
```

Erases the correction stored for the attached camera with this serial (null: the first usable one), without a pipeline: "no correction" stored exactly as a reset stores it (the camera's storage controls during a short stream of its own, and its web copy). Throws camera_busy, unavailable (Details reason "mono", "lens_model", "no_store", "no_place"), io_error, and what `FindCamera` throws. Python: clear_correction(serial).

#### DepzSdk.CameraFamilyModes

```csharp
public static unsafe IReadOnlyList<CaptureMode> CameraFamilyModes(string cameraFamily)
```

The capture modes a camera family offers, without a camera attached: what `CameraInfo.Modes` has for a camera of that family ("varius", "minima", "clarity", "odin", "odin_mini"); empty for an unknown family. Python: camera_family_modes.

#### DepzSdk.CameraFamilyMode

```csharp
public static unsafe CaptureMode CameraFamilyMode(string cameraFamily, string slug)
```

A camera family's capture mode by its slug ("640x360@30/MJPG/stereo"). A mode the firmware advertises that the SDK does not offer (a crop, or squeezed unevenly): DepzException(ModeNotOffered); a slug the family has no mode of, or a family there is none of: DepzException(NotFound). Python: spec_by_camera_family(family).get_mode(slug).

#### DepzSdk.CameraFamilyControls

```csharp
public static unsafe IReadOnlyList<Control> CameraFamilyControls(string cameraFamily)
```

The controls of a camera family on this host (names, ranges, defaults, automatic switches; `Control.HasValue` false): what a camera of that family has, without one attached; empty for an unknown family. Python: camera_family_controls.

#### DepzSdk.SetProgress

```csharp
public static void SetProgress(ProgressCallback? progress)
```

The program's progress function: told what DownloadModel, BuildInference, PrepareModel, InstallEngines and Pipeline.Start do when the call has no function of its own, and of a pipeline's wait for its first picture (ProgressStep.Picture, in Pipeline.Get, Frames and WaitPhoto). It runs on the thread of the call (a window: `DepzProgress.On`). Return false to cancel: the call throws DepzException(Aborted) (a pipeline whose first picture was awaited runs on); what it throws, the call throws, but not at a step's last event (`ProgressCallback`). Kept across a later `Configure`, in force for everything made before too; a call that runs meanwhile tells the new one from its next event on (one that began with the SDK's own line keeps the line). null, as at the start: the SDK's own line, shown only where standard error is a terminal and a step takes longer than a second (never in Unity). null is not silence: that is Settings.Progress = ProgressMode.Off, or DEPZ_PROGRESS=off.

## Logging

### LogLevel

```csharp
public enum LogLevel
{
    Debug = 10,
    Info = 20,
    Warning = 30,
    Error = 40,
}
```

The level of a log record (DEPZ_LOG_*, the values of Python's logging). Any other value is passed through as it is.

- `Debug`: Detail for a developer.
- `Info`: What happens.
- `Warning`: Something went wrong and was handled.
- `Error`: Something failed.

## Errors

### DepzException

```csharp
public sealed class DepzException : Exception
```

The one exception of the SDK (Python: DepzError): a `ErrorCode`, a short English message for logs and details (a JSON object: what the code needs said, a serial, a path...). There are no subclasses: switch on `Code`.

#### DepzException.DepzException *(constructor)*

```csharp
public DepzException(ErrorCode code, string? message = null, IDictionary<string, object?>? details = null)
```

No message: the code's meaning (errors.json), as the reference.

#### DepzException.Code *(property)*

```csharp
public ErrorCode Code { get; }
```

The stable code.

#### DepzException.Details *(property)*

```csharp
public IReadOnlyDictionary<string, object?> Details { get; }
```

Strict JSON values: string, long, double, bool, null, lists and dictionaries of them.

#### DepzException.DetailsJson *(property)*

```csharp
public string DetailsJson { get; }
```

The details as JSON object text (what the C ABI keeps).

#### DepzException.ToString

```csharp
public override string ToString()
```

### ErrorCode

```csharp
public enum ErrorCode
{
    Aborted = 1,
    DownloadFailed = 2,
    LegacyCamera = 3,
    InvalidSerial = 4,
    UnrecognisedCamera = 5,
    CameraNotFound = 6,
    CameraBusy = 7,
    CameraPermissionDenied = 8,
    NoCalibration = 9,
    UnsupportedScheme = 10,
    UnknownCameraFamily = 11,
    UsbBandwidth = 12,
    NoFrames = 13,
    CaptureStopped = 14,
    RecordingNeedsMigration = 15,
    RecalibrationDeferred = 16,
    ModelNeedsStereo = 17,
    RecordingUnsupported = 18,
    ModelNotOffered = 19,
    ModeNotOffered = 20,
    CalibrationMalformed = 21,
    CalibrationWeb = 22,
    FlashDevice = 23,
    FirmwareImage = 24,
    FlashAborted = 25,
    Unavailable = 26,
    UnsupportedPlatform = 27,
    InvalidArgument = 28,
    NotFound = 29,
    IoError = 30,
    Timeout = 31,
    Internal = 32,
    InvalidState = 33,
    Busy = 34,
    NotImplemented = 35,
    UnsupportedVersion = 36,
    EndOfStream = 37,
    EngineBuildFailed = 38,
    InvalidData = 39,
    CalibrationFailed = 40,
    EngineWrongDevice = 41,
    EngineDeviceLost = 42,
    EngineStalled = 43,
    EngineOutOfMemory = 44,
}
```

A stable error code (contracts/errors.json): its frozen value is the C status; `ErrorCodeExtensions.Value` is its name ("camera_busy").

- `Aborted`: an operation was cancelled on request (an inference aborted by stop); not a fault
- `DownloadFailed`: a model download failed (network, HTTP status, truncated file, a slug the registry does not resolve, a file or archive whose size or SHA-256 is not the declared one)
- `LegacyCamera`: the camera has old firmware (the legacy-v1 firmware, or a firmware number below the first its model is run with); it is used once its firmware is updated
- `InvalidSerial`: the camera's serial is not a valid DEPZ serial (a catalog prefix + 8 characters), or its USB product id is not the one of the serial's variant
- `UnrecognisedCamera`: the camera's name or USB serial number is not of the form a DEPZ camera has, and it is not old firmware either
- `CameraNotFound`: no DEPZ camera is attached, or none with the requested serial
- `CameraBusy`: the camera did not open after retries: another program holds it, or its USB connection is in a wedged state
- `CameraPermissionDenied`: the system refused this program access to the camera (Linux: no permission on its video device; Windows: camera access is off in the privacy settings)
- `NoCalibration`: the camera has no calibration (number 0), or none of its sources gave one that can be read
- `UnsupportedScheme`: the camera carries a calibration of a scheme this SDK cannot use
- `UnknownCameraFamily`: the camera names a camera family this SDK does not know
- `UsbBandwidth`: not enough USB bandwidth for this mode: too many cameras on this USB hub/controller, or the mode needs more than the port gives (not another program holding the camera)
- `NoFrames`: a live source delivers no frames although its stream is open (reported while the pipeline runs; a camera is reopened once, then a blocking get raises it)
- `CaptureStopped`: the camera's stream stopped while capturing (the device went away or failed)
- `RecordingNeedsMigration`: the recording is of schema 3: it is opened once it is migrated to schema 6
- `RecalibrationDeferred`: the pipeline cannot take a calibration correction now; retried later
- `ModelNeedsStereo`: a stereo depth model was asked for a source with one eye (a mono camera, a single-eye recording)
- `RecordingUnsupported`: the file is a recording of a schema that is neither opened nor migrated (1, 2, 4, 5, or newer than the SDK), or no DEPZ recording (no schema tag)
- `ModelNotOffered`: the model, or the model at this input size, is not offered on the engine (contracts/models/compat.json: never, a TensorRT precision it is not verified for, below the engine's minimum input or at its maximum, a size not built for the Rockchip NPU or measured there outside the tolerance); nothing was downloaded
- `ModeNotOffered`: a capture mode the camera's firmware advertises but the SDK does not offer: its picture is a crop of the sensor's or squeezed unevenly, so the calibration does not map onto it (asked for, or a recording made in one)
- `CalibrationMalformed`: a calibration string, record or correction does not follow the format
- `CalibrationWeb`: the calibration web API did not answer as its contract says
- `FlashDevice`: the camera to flash is missing, is not a camera the flasher knows, or does not answer as expected
- `FirmwareImage`: the firmware image could not be built or fails a structural check (the camera was not written)
- `FlashAborted`: a firmware flash, update or restore stopped; the exception's camera_state says what the camera runs now (unchanged, isp: recovery mode, flashed, partial, unknown)
- `Unavailable`: the system does not offer what was asked (no controls, no serial, no engine)
- `UnsupportedPlatform`: writing a camera's firmware or calibration is not available on this operating system; nothing was written
- `InvalidArgument`: an argument has the wrong type or value, or names a choice that is not one of the allowed ones
- `NotFound`: a file, camera, model, stage, control or other named thing does not exist
- `IoError`: the operating system refused an operation or a file could not be read or written
- `Timeout`: an operation did not finish in time
- `Internal`: anything else: a bug, or a failure without a more precise code
- `InvalidState`: the object is not in a state that allows the call: a pipeline started twice or used after stop, a source read while a pipeline owns it, an operation on something closed
- `Busy`: another job runs that holds what the call needs (a flash, an update, a calibration, an extension unit another program uses); try again when it ends
- `NotImplemented`: the call is part of the interface but this build of the SDK does not carry it out yet (the native SDK while it is ported); not a fault of the arguments or of the system
- `UnsupportedVersion`: the program and the SDK library do not agree on the interface: the program was built for a newer API version than the library has, or passed a struct whose struct_size is too small to read (the native C interface)
- `EndOfStream`: a finite source (a recording that does not loop) has delivered its last frame: none follows until it is repositioned (a seek, a step) or opened again; not a fault. The reference says it without raising: grab() and the pipeline's get() give None with at_eof set, iterating the pipeline stops; the C interface returns this code there
- `EngineBuildFailed`: an inference engine could not build or compile the model for this device (a TensorRT plan that this GPU, precision and TensorRT version cannot build). It is not a fault of the model file or of the arguments. details: model, precision, gpu, sm, cause (the engine's first error line), and suggestion when another engine is expected to work (tensorrt-fp32 after a failed fp16 build)
- `InvalidData`: a file or record the call reads does not follow its format (a JSON file of the wrong shape, a lens-model file, settings read from a file); not an argument of the call and not a calibration string (calibration_malformed)
- `CalibrationFailed`: a calibration or a correction could not be computed from what was given: too few usable board views, the cameras never see the board together, the solver found no start, a correction larger than a camera can drift; nothing was changed
- `EngineWrongDevice`: an inference engine would run the model, or a part of it, on another device than its own: ONNX Runtime nodes assigned to the CPU under a GPU provider, a provider that did not take the model, OpenVINO compiled for another device, a DirectML software adapter, MNN another backend, an RKNN layer on the CPU (contracts/models/engines.json placement). Nothing runs. details: engine, device, actual (what the runtime reported), and for ONNX Runtime cpu_nodes and cpu_ops
- `EngineDeviceLost`: the device under an inference engine failed during a run or while the engine was made (a DirectML device removed or reset, a CUDA error that leaves the context unusable, an Intel GPU reset under OpenVINO): the engine is dead, every later run of it fails the same, and nothing is re-created by the SDK; the program makes a new engine when it chooses to. details: engine, cause (the line of the runtime's text that says so, else its first line)
- `EngineStalled`: an inference engine has not finished a run for much longer than its runs take: no result for PipelineConfig.engine_stall_after_s (default 30 s) or 20 times the measured time of a run, whichever is longer (a GPU driver hang, a device that stopped answering). The pipeline cancels the run once without waiting for it and ends its worker with this error in last_error (is_running false); the stuck run is left behind and no other engine is chosen; a new pipeline builds a new engine. details: stage, engine, seconds (how long the run has waited), limit_s. An engine that waits for its runtime itself (OpenVINO: start_async + wait_for) fails the run with this error after the same limit (floor 30 s), cancels it once on a thread of its own and stays failed: every later run of it fails the same (details: engine, device, model, seconds, limit_s)
- `EngineOutOfMemory`: the device has too little free memory for the model at this input size: making the engine or a run of it failed for want of memory (contracts/models/engines.json placement.out_of_memory). No other engine or size is taken: choose a smaller input size or a lighter model, or free the device's memory. A run that failed so does not end the engine: a later run may succeed. details: engine, model, cause (the runtime's line that says so)

### ErrorCodeExtensions

```csharp
public static class ErrorCodeExtensions
```

The name and the meaning of an `ErrorCode`.

#### ErrorCodeExtensions.Value

```csharp
public static string Value(this ErrorCode code)
```

The code's name as in errors.json ("camera_busy").

#### ErrorCodeExtensions.Meaning

```csharp
public static string Meaning(this ErrorCode code)
```

What the code means (errors.json).

#### ErrorCodeExtensions.TryParse

```csharp
public static bool TryParse(string value, out ErrorCode code)
```

The code of a name ("camera_busy"); false for an unknown one.

## Canvas

### CanvasLayout

```csharp
public sealed record CanvasLayout(double Scale, int ValidW, int ValidH, int PadX, int PadY, int EyeW, int EyeH, int FrameX, int FrameY, int FrameW, int FrameH, int RightShiftPx, Eye Eye)
```

Where the rectified eye sits in a model's input (Python: CanvasLayout).

Parameters:

- `Scale`: Canvas pixels per rectified-frame pixel.
- `ValidW`: Width of the valid region, px.
- `ValidH`: Height of the valid region, px.
- `PadX`: Left padding of the valid region, px.
- `PadY`: Top padding of the valid region, px.
- `EyeW`: Width of one eye at this scale, px.
- `EyeH`: Height of one eye at this scale, px.
- `FrameX`: Column of the valid region's left edge in the whole rectified frame at this scale; 0 when the canvas shows the whole frame.
- `FrameY`: Row of the valid region's top edge in the whole rectified frame.
- `FrameW`: Width of the whole rectified frame at this scale; 0 when the canvas shows the whole frame.
- `FrameH`: Height of the whole rectified frame; 0 when the canvas shows the whole frame.
- `RightShiftPx`: The right eye's window this far to the left, px.
- `Eye`: The eye depth and points are in.

#### CanvasLayout.CanvasWidth *(property)*

```csharp
public int CanvasWidth { get; init; }
```

The canvas's width, px (C: canvas_width).

#### CanvasLayout.CanvasHeight *(property)*

```csharp
public int CanvasHeight { get; init; }
```

The canvas's height, px (C: canvas_height).

#### CanvasLayout.IsView *(property)*

```csharp
public bool IsView { get; init; }
```

A wide-angle calibration's view window (no pinhole projection).

#### CanvasLayout.IsBorderReplicate *(property)*

```csharp
public bool IsBorderReplicate { get; init; }
```

The canvas's border replicates the eye's edge (else black).

#### CanvasLayout.Roi *(property)*

```csharp
public (double X, double Y, double W, double H)? Roi { get; }
```

The region of the rectified frame the valid area covers, (x, y, w, h) fractions of the frame; null when it is the whole frame (Python: CanvasLayout.roi).

### CanvasMap

```csharp
public sealed record CanvasMap(short[] Xy, ushort[] Index)
```

The canvas's remap of an eye in OpenCV's fixed point (CV_16SC2 + CV_16UC1): canvas pixel k (row by row) reads the raw eye at (Xy[2k] + (Index[k] & 31) / 32, Xy[2k+1] + (Index[k] >> 5) / 32); (-1, -1, 0) where the lens model does not cover it.

Parameters:

- `Xy`: Two values per canvas pixel: the whole raw-eye column and row.
- `Index`: One value per canvas pixel: the 1/32 fractions (x in bits 0-4, y in bits 5-9).

### EyeRectification

```csharp
public sealed record EyeRectification(double[] K, double[] D, double[] R, double[] P, int Width, int Height)
```

A pinhole eye as OpenCV names its calibration (Python: EyeRectification): the raw eye's camera matrix and distortion, the rectifying rotation, the rectified projection.

Parameters:

- `K`: The raw eye's 3 x 3 camera matrix, row major.
- `D`: The raw eye's 8 distortion coefficients: k1 k2 p1 p2 k3 k4 k5 k6.
- `R`: The 3 x 3 rotation that rectifies the eye, row major.
- `P`: The eye's 3 x 4 projection after rectification, row major.
- `Width`: The raw eye's width, px.
- `Height`: The raw eye's height, px.

### FramePacket

```csharp
public sealed unsafe class FramePacket
```

#### FramePacket.Calibration *(property)*

```csharp
public Calibration? Calibration { get; }
```

The calibration this frame was rectified with, its canvas on it: not changed by what the pipeline does after (a correction, a control, a recording's next calibration), so it describes this frame's images where `Pipeline.ActiveCalibration` may already be the next one; null for a frame that was not rectified (Python: FramePacket.calibration). The caller disposes it.

### Calibration

```csharp
public sealed class Calibration
```

#### Calibration.RangeFactorM

```csharp
public double? RangeFactorM(double? rectifyAlpha = null)
```

`focal · baseline / frame width`, metres: the number that turns a stereo model's pixel limits into distances at any frame size (depth = RangeFactorM · frame width / disparity), with the rectified focal length of `rectifyAlpha` (null: the calibration's own). Null for a mono calibration or one without a usable geometry (Python: Calibration.range_factor_m).

#### Calibration.WithCanvas

```csharp
public unsafe Calibration WithCanvas(int canvasWidth, int canvasHeight, (int Width, int Height)? eyeSize = null, InferenceRoi? roi = null, int rightShiftPx = 0, Eye? eye = null, ViewRequest? view = null)
```

A new calibration ready to rectify onto a canvas of `canvasWidth` x `canvasHeight` (Python: the canvas of a pipeline): `eyeSize` one eye as the camera delivers it (null: the calibration's image size), `roi` a region of the rectified frame (null: all of it; a pinhole canvas only), `rightShiftPx` the right eye's window this far to the left, `eye` the eye depth and points are in (null: left). A canvas not above 0, a region outside the frame or larger than the canvas, a region on a wide-angle calibration's view window, the right eye of a mono calibration, eye sizes of another aspect ratio: DepzException(InvalidArgument). `view` the view window of a wide-angle calibration (null: its default, the whole field straight ahead; ignored by a pinhole one; `View`). This calibration is not changed.

#### Calibration.CanvasLayout

```csharp
public unsafe global::Depz.Camera.Sdk.CanvasLayout CanvasLayout()
```

Where the rectified eye sits in the canvas (Python: CanvasLayout); a calibration without a canvas: DepzException(InvalidState).

#### Calibration.EyeRectification

```csharp
public unsafe EyeRectification EyeRectification(Eye eye = Eye.Left)
```

A pinhole eye's camera matrix, distortion, rectifying rotation and projection, as OpenCV names them (Python: Calibration.eye_rectification). A wide-angle lens has no pinhole model of its raw eye: DepzException(Unavailable), whichever eye is named; an eye that is neither, the right eye of a mono calibration: DepzException(InvalidArgument).

#### Calibration.CanvasProjection

```csharp
public unsafe double[] CanvasProjection(Eye? eye = null)
```

The 3 x 4 projection (row major) of an eye on a pinhole canvas (null: the canvas's eye). A view window has none: DepzException(Unavailable); without a canvas: InvalidState.

#### Calibration.CanvasMap

```csharp
public unsafe global::Depz.Camera.Sdk.CanvasMap CanvasMap(Eye? eye = null)
```

The canvas's remap of an eye (null: left); without a canvas: InvalidState.

#### Calibration.Rectify

```csharp
public unsafe byte[] Rectify(ReadOnlySpan<byte> bgr, int width, int height, Eye? eye = null)
```

A raw eye (BGR8, rows packed, `width` x `height`) rectified onto the canvas (null eye: left): OpenCV's remap, bilinear, with the canvas's border; the canvas's BGR8 picture, rows packed. Bytes that are not such a picture: DepzException(InvalidArgument); without a canvas: InvalidState.

#### Calibration.DisparityToDepth

```csharp
public unsafe float[] DisparityToDepth(ReadOnlySpan<float> disparity, int width, int height)
```

Disparity on the canvas (canvas px, `width` x `height`, row by row) to depth in metres: z = f · B / d on a pinhole canvas, on a view window its depth kind (z on a plane, else the range); 0 where there is none (Python: Calibration.disparity_to_depth). A mono calibration: DepzException(Unavailable).

#### Calibration.DepthToPointCloud

```csharp
public unsafe float[] DepthToPointCloud(ReadOnlySpan<float> depth, int width, int height)
```

Depth (m, `width` x `height`) to points (x, y, z per pixel, row by row) in the rectified frame of the canvas eye (X right, Y down, Z forward); a map of the canvas's valid size is its valid region (Python: Calibration.depth_to_point_cloud). A pinhole canvas not made yet: DepzException(InvalidState).

## Check

### CheckStatus

```csharp
public enum CheckStatus
{
    Ok = 0,
    Info = 1,
    Warn = 2,
    Fail = 3,
}
```

How one line of the self-check came out.

- `Ok`: It is in order.
- `Info`: A fact, neither good nor bad.
- `Warn`: Something does not work or may not; the rest does.
- `Fail`: The SDK cannot do its work here until this is repaired.

### CheckItem

```csharp
public sealed record CheckItem(string Id, CheckStatus Status, string Code, string Message, string Fix)
```

One line of the self-check. Id: what was looked at ("engines", "cameras", "camera_access", "model_cache", "disk", ...); Code: which case of it, for programs, "" when there is one only; Message: a sentence for people; Fix: the one command that repairs it, or what to do, "" when nothing is wrong.

### CheckReport

```csharp
public sealed record CheckReport(IReadOnlyList<CheckItem> Checks, string Json)
```

What `DepzInference.Check` found. Checks: each thing it looked at; Json: the whole report, as `depz-camera check --json` prints it (schema depz.check/1): also the versions, the computer, the engines, the cameras and the model folder.

#### CheckReport.Ok *(property)*

```csharp
public bool Ok { get; }
```

No check failed.

### DepzInference

```csharp
public static class DepzInference
```

#### DepzInference.Check

```csharp
public static unsafe CheckReport Check(string? expectEngine = null, bool cameraScan = true)
```

Looks at this computer (Python: check): what is installed for the SDK, what is missing and the one command that repairs it. Writes nothing, uses no network, opens no camera's stream. Blocks a few seconds at most. expectEngine: the engine this installation is for ("tensorrt", "cuda", "cpu", ...): not there is a failure; null: the board's own, else any. cameraScan false: the cameras are listed only.

## Filters

### FilterContext

```csharp
public sealed record FilterContext(int LeftRoomPx = 0, double DisparityFloorPx = 0, double? DisparityCeilingPx = null)
```

What the maps a filter is given are (Python: FilterContext): the columns of scene the model saw left of the map's first column (a pixel in column x whose disparity is larger than x + LeftRoomPx had its match outside the picture), and the range of disparities the model can give for them (the floor is the pipeline's disparity offset; the ceiling null when the model declares none).

### Filter

```csharp
public sealed class Filter : IDisposable
```

One of the standard filters of a depth stage's chain, standalone (Python: depz_camera_sdk_depth.filters.Filter; C: depz_filter_*): it works in place on a map of its domain (`OperatesOn`); a dropped value becomes 0 (a point: 0, 0, 0). Made with its controls at their defaults (enabled false). The filters of a pipeline's depth stage are other objects: their controls are the pipeline's scope ControlScope.Filter with the filter's slug. Not for two threads at a time.

#### Filter.Filter *(constructor)*

```csharp
public unsafe Filter(string slug)
```

The filter of this slug (`Slugs`: "reliability", "speckle", "zclip", "edge", "temporal_ema", "bbox", "stat_outlier"); another slug: DepzException(NotFound), details {"filter": slug}.

#### Filter.Slugs

```csharp
public static unsafe IReadOnlyList<string> Slugs()
```

The slugs of the standard chain, in its order.

#### Filter.Slug *(property)*

```csharp
public string Slug { get; }
```

Its slug (Python: SLUG).

#### Filter.Label *(property)*

```csharp
public string Label { get; }
```

Its display name (Python: LABEL).

#### Filter.OperatesOn *(property)*

```csharp
public string OperatesOn { get; }
```

What its map holds: "disparity" (h x w px, before depth), "depth" (h x w m) or "point_cloud" (h x w points of 3 floats, m; organized). Python: OPERATES_ON.

#### Filter.Info

```csharp
public unsafe IReadOnlyDictionary<string, object?> Info()
```

{"slug", "label", "operates_on", "controls": [{"name", "type", "label", "unit", "min", "max", "step", "default", "value"}]}.

#### Filter.SetContext

```csharp
public unsafe void SetContext(FilterContext context)
```

Says what the maps it gets are (`FilterContext`; new FilterContext(): no room, floor 0, no ceiling). Python: set_context.

#### Filter.Apply

```csharp
public unsafe void Apply(Span<float> data, int width, int height, int strideFloats = 0)
```

Runs the filter on data in place: height rows of width values (a point cloud: width points of 3 floats), strideFloats floats apart (0: rows packed; the floats between two rows are left as they are). A disabled filter leaves the data as it is. A buffer too small for the rows, a stride shorter than a row: DepzException(InvalidArgument). Python: apply.

#### Filter.Reset

```csharp
public void Reset()
```

Forgets what the filter keeps between frames (a new scene, a new size). Python: reset.

#### Filter.Controls

```csharp
public unsafe IReadOnlyList<Control> Controls()
```

Its controls with the values in force: the rows of the depth stage's scope "filter:<slug>". Python: controls.

#### Filter.ControlGet

```csharp
public unsafe double ControlGet(string name)
```

One control's value in force (a bool: 0 / 1); an unknown name: DepzException(NotFound). Python: control_get.

#### Filter.ControlSet

```csharp
public unsafe double ControlSet(string name, double value)
```

Sets a control, coerced as the depth stage's (clamped to [min, max], snapped to the step, an int rounded, the filter's own rules such as zclip's max kept above min); returns the value stored (Python: control_set). A value the coercion refuses (NaN to an int): DepzException(InvalidArgument), the value in force kept; an unknown name: DepzException(NotFound).

#### Filter.ControlSet

```csharp
public double ControlSet(string name, bool value)
```

A bool control set (as `ControlSet(string, double)` with 1 / 0).

#### Filter.ControlsToDict

```csharp
public IReadOnlyDictionary<string, double> ControlsToDict()
```

Every control's value in force, by name (Python: controls_to_dict).

#### Filter.Dispose

```csharp
public void Dispose()
```

Releases the native filter.

## PointTime

### Picture

```csharp
public enum Picture
{
    Raw = 1,
    Rectified = 2,
    Depth = 3,
}
```

A picture of a frame, for the time of its points. The caller always says which: the same pixel has another time in each (Python: picture="raw" / "rectified" / "depth").

- `Raw`: An eye as delivered: `FramePacket.Left`, `FramePacket.Right`.
- `Rectified`: `FramePacket.RectifiedLeft`, `FramePacket.RectifiedRight`.
- `Depth`: The grid of disparity, depth and the point cloud.

### PointTime

```csharp
public readonly record struct PointTime(long StartNs, long MiddleNs, long EndNs, long UncertaintyNs)
```

When a point of a picture was exposed, on the host clock of the frame's `FrameTiming`, ns (Python: PointTime).

Parameters:

- `StartNs`: Start of the point's exposure; `NoTimeNs` without a time.
- `MiddleNs`: Its middle: the one to use for a moving camera.
- `EndNs`: Its end, the readout of its row.
- `UncertaintyNs`: How far MiddleNs may be off: mostly common to all points of a frame.

#### PointTime.NoTimeNs *(constant)*

```csharp
public const long NoTimeNs = long.MinValue
```

What the times of a point without one hold.

#### PointTime.Valid *(property)*

```csharp
public bool Valid { get; }
```

The point has a time.

### PointTimes

```csharp
public sealed record PointTimes(long[] StartNs, long[] MiddleNs, long[] EndNs, long UncertaintyNs)
```

The same for many points, one entry each: a point without a time holds `PointTime.NoTimeNs` in all three.

#### PointTimes.Count *(property)*

```csharp
public int Count { get; }
```

How many points.

#### PointTimes.Valid

```csharp
public bool Valid(int i)
```

Point i has a time.

### FramePacket

```csharp
public sealed unsafe class FramePacket
```

#### FramePacket.PointTimeNs

```csharp
public PointTime PointTimeNs(double x, double y, Picture picture, Eye eye = Eye.Left)
```

When the point (x, y) of a picture of this frame was exposed: a rolling shutter gives every row of the sensor its own time, and after the turn of the eyes and the rectification a pixel's row in the picture is not its row in the sensor. Pixel centres are at whole numbers, fractions are allowed. Not valid: outside the picture, a rectified pixel that shows nothing of the eye, no disparity there. `Picture.Depth` in the other eye than `Eye`: when that eye saw the same point (needs the frame's disparity). ErrorCode.Unavailable: a frame without timing (Python: FramePacket.point_time_ns).

#### FramePacket.PointTimeNs

```csharp
public PointTimes PointTimeNs(ReadOnlySpan<double> x, ReadOnlySpan<double> y, Picture picture, Eye eye = Eye.Left)
```

The same for many points at once: x and y of one length.

#### FramePacket.PointTimeOffsetsNs

```csharp
public ImageView PointTimeOffsetsNs(Picture picture, Eye eye = Eye.Left)
```

The start of every pixel's exposure as float32 ns after `FrameTiming.ExposureStartNs`, NaN: no time. Offsets, not times: add them to the start as double or long. They stay the same while the rectification and the camera mode do. Valid until this packet is disposed (Python: FramePacket.point_time_offsets_ns).

## Progress

### ProgressStep

```csharp
public enum ProgressStep
{
    Camera = 0,
    Download = 1,
    Prepare = 2,
    Picture = 3,
    Engines = 4,
}
```

What a start or an install is at (contracts/sdk/progress.json: the words and the rules). A number without a name here is a later library's (Enum.IsDefined is false); so for ProgressState and ProgressDetail.

- `Camera`: Pipeline.Start opens the source; Name: the camera's serial.
- `Download`: A model's files; Name: the file.
- `Prepare`: The model on its engine; Name: the engine's slug.
- `Picture`: Waiting for a pipeline's first picture.
- `Engines`: An engine pack's files; Name: the component.

### ProgressState

```csharp
public enum ProgressState
{
    Begin = 0,
    Going = 1,
    End = 2,
    Stopped = 3,
}
```

Where a step is.

- `Begin`: It begins.
- `Going`: It goes on: told at least once a second.
- `End`: It did what it is for.
- `Stopped`: It did not: the call says why, or goes on with another engine.

### ProgressDetail

```csharp
public enum ProgressDetail
{
    None = 0,
    WaitingForOther = 1,
    Checking = 2,
    Unpacking = 3,
    Building = 4,
    Warmup = 5,
    StartingAgain = 6,
}
```

What a step is doing when that is not its plain work.

- `None`: Its plain work.
- `WaitingForOther`: Another program downloads or installs the same.
- `Checking`: The size and the hash of what is there.
- `Unpacking`: An archive is unpacked.
- `Building`: TensorRT makes the model's plan: minutes, once per model, size and GPU.
- `Warmup`: The engine's first run.
- `StartingAgain`: One eye of the camera sent no picture: its stream is started again.

### ProgressEvent

```csharp
public sealed record ProgressEvent
```

One event of what takes time (depz_progress_event_t). A number that is not known is null; none is a guess: SecondsLeft is what is left of the bytes at the speed of the last seconds.

#### ProgressEvent.Step *(property)*

```csharp
public ProgressStep Step { get; init; }
```

What the call is at.

#### ProgressEvent.State *(property)*

```csharp
public ProgressState State { get; init; }
```

Where that is.

#### ProgressEvent.Detail *(property)*

```csharp
public ProgressDetail Detail { get; init; }
```

What it is doing.

#### ProgressEvent.Name *(property)*

```csharp
public string Name { get; init; } = ""
```

The file, the engine, the component or the camera's serial; "" when there is none.

#### ProgressEvent.Item *(property)*

```csharp
public int Item { get; init; } = 1
```

Which of `Items` files, from 1.

#### ProgressEvent.Items *(property)*

```csharp
public int Items { get; init; } = 1
```

How many files.

#### ProgressEvent.Done *(property)*

```csharp
public long? Done { get; init; }
```

Bytes of this file so far.

#### ProgressEvent.Total *(property)*

```csharp
public long? Total { get; init; }
```

Bytes of this file.

#### ProgressEvent.BytesPerS *(property)*

```csharp
public double? BytesPerS { get; init; }
```

Over the last 5 seconds.

#### ProgressEvent.SecondsLeft *(property)*

```csharp
public double? SecondsLeft { get; init; }
```

Only while bytes arrive.

#### ProgressEvent.QuietS *(property)*

```csharp
public double? QuietS { get; init; }
```

How long no byte has come, while some are awaited.

#### ProgressEvent.ElapsedS *(property)*

```csharp
public double ElapsedS { get; init; }
```

Since the step began.

#### ProgressEvent.EarlierS *(property)*

```csharp
public double? EarlierS { get; init; }
```

How long the same preparation took on this machine before.

#### ProgressEvent.EarlierOtherModel *(property)*

```csharp
public bool EarlierOtherModel { get; init; }
```

`EarlierS` is another model's on this engine.

### ProgressCallback

```csharp
public delegate bool ProgressCallback(ProgressEvent e)
```

Progress of a blocking call, on its thread: return false to cancel it (ErrorCode.Aborted). An exception cancels too, and the call throws it; at a step's last event (ProgressState.End, Stopped) there is nothing to cancel: it is told to Settings.Log alone, and the call keeps its result.

### ProgressMode

```csharp
public enum ProgressMode
{
    Auto = 0,
    Off = 1,
    Plain = 2,
    Json = 3,
}
```

How the SDK's own progress line is shown (Settings.Progress, DEPZ_PROGRESS).

- `Auto`: One line of a terminal; nothing where there is none.
- `Off`: Nothing.
- `Plain`: Lines of their own, one every 10 seconds.
- `Json`: One JSON document a line.

### DepzProgress

```csharp
public static class DepzProgress
```

Progress for a program with a window.

#### DepzProgress.On

```csharp
public static ProgressCallback On(SynchronizationContext context, Action<ProgressEvent> show, CancellationToken cancel = default)
```

A progress function that hands every event to the thread of context (a window's, Unity's main thread: SynchronizationContext.Current there), in order, without waiting for it; cancel ends the call (ErrorCode.Aborted). The SDK's calls block: make them on another thread (Task.Run), or show runs inside the call and the window cannot draw. An event may still arrive after the call has returned. In Unity: Depz.Camera.Sdk.Unity.DepzUnityProgress.OnMainThread.

## UsbDevices

### DepzSdk

```csharp
public static class DepzSdk
```

#### DepzSdk.AddUsbDevice

```csharp
public static AttachedCamera AddUsbDevice(int usbFd)
```

Hands the SDK a USB descriptor the program opened (Android: UsbDeviceConnection.getFileDescriptor(); Linux: /dev/bus/usb/BBB/DDD opened for reading and writing), so that `ScanCameras`, `FindCamera` and `ListCameras` have the camera behind it. The SDK keeps a duplicate: close yours at once if you like. The camera is only read: no correction is stored in it. It stays across a `Configure`, until `RemoveUsbDevice` or until it is unplugged. The same camera added again replaces the earlier descriptor. Returns the camera as the listing shows it. Throws DepzException, keeping nothing: invalid_argument (not an open USB descriptor), unrecognised_camera (not a DEPZ camera, or no serial to read), invalid_serial, camera_permission_denied, camera_not_found (it is gone), unsupported_platform (not Linux or Android). Python: add_usb_device.

#### DepzSdk.RemoveUsbDevice

```csharp
public static unsafe bool RemoveUsbDevice(string serial)
```

Forgets a camera of `AddUsbDevice`, by its serial (letter case ignored); false: none such. A camera already found, and its sources, keep their descriptor until they are disposed. Python: remove_usb_device.

## View

### ViewRequest

```csharp
public sealed record ViewRequest
```

The view window asked of a wide-angle calibration (Python: ViewRequest; the pipeline's scope "view"): its size `Coverage` (0 the smallest window, a 40 degree diagonal; 1 the lens's whole common field; clamped to 0 ... 1), its centre's `AzimuthDeg` and `ElevationDeg`, and the `Projection` ("auto", "plane", "cylinder", "sphere" (stereo), "stereographic" (mono)). A number that is not finite or another projection: DepzException(InvalidArgument). `Calibration.WithCanvas` solves it.

#### ViewRequest.Coverage *(property)*

```csharp
public double Coverage { get; }
```

The size asked for, clamped to 0 ... 1.

#### ViewRequest.AzimuthDeg *(property)*

```csharp
public double AzimuthDeg { get; }
```

The window centre's azimuth, degrees (towards +X).

#### ViewRequest.ElevationDeg *(property)*

```csharp
public double ElevationDeg { get; }
```

The window centre's elevation, degrees (up is +).

#### ViewRequest.Projection *(property)*

```csharp
public string Projection { get; }
```

"auto" or one of `ViewGeometry.Projections`.

#### ViewRequest.ViewRequest *(constructor)*

```csharp
public ViewRequest(double coverage = 1.0, double azimuthDeg = 0.0, double elevationDeg = 0.0, string projection = "auto")
```

A window request; the defaults are the whole field straight ahead, the projection the camera's.

### ViewWindow

```csharp
public sealed record ViewWindow(string Projection, bool Stereo, int Width, int Height, double Theta0, double Phi0, double Pitch, double Coverage, double HRad, double VRad, int FrameWidth, int FrameHeight, int X0, int Y0)
```

A solved view window (Python: the view module's Window): what maps its pixels to rays.

Parameters:

- `Projection`: "plane", "cylinder", "sphere" or "stereographic".
- `Stereo`: A stereo pair's window (rows are epipolar planes).
- `Width`: Canvas width, pixels.
- `Height`: Canvas height, pixels.
- `Theta0`: The centre's azimuth, radians (stereo: clamped).
- `Phi0`: The centre's elevation, radians, in (-pi, pi].
- `Pitch`: Radians per pixel at the centre, both axes.
- `Coverage`: The size asked for, 0 ... 1.
- `HRad`: The window's angle across, through its centre, radians.
- `VRad`: The window's angle up-down, through its centre, radians.
- `FrameWidth`: The whole window's width, pixels (a region of the window: its whole frame; else the images').
- `FrameHeight`: The whole window's height, pixels.
- `X0`: The images' left column in the whole window (a region's; else 0).
- `Y0`: The images' top row in the whole window.

#### ViewWindow.Cx *(property)*

```csharp
public double Cx { get; }
```

The centre column on the images (pixel centres at whole numbers).

#### ViewWindow.Cy *(property)*

```csharp
public double Cy { get; }
```

The centre row on the images.

#### ViewWindow.DRad *(property)*

```csharp
public double DRad { get; }
```

sqrt(H^2 + V^2), radians.

#### ViewWindow.DepthKind *(property)*

```csharp
public string DepthKind { get; }
```

"z" on a plane, else "range".

### ViewGeometry

```csharp
public sealed class ViewGeometry
```

The view window of a packet (`FramePacket.View`) or a calibration's canvas (`Calibration.View`) on a wide-angle camera (fisheye, EUCM, splined; Python: ViewGeometry): which part of the lens's field the rectified images, the disparity, the depth and the point cloud cover, and how their pixels map to directions. Null on a pinhole calibration (no window).

Directions are rays of the camera frame, which the window does not move: a stereo pair's rectified frame (the left camera's centre, X along the baseline towards the right camera, Y down, Z forward), a mono camera's own frame. Canvas pixel centres at whole numbers.

#### ViewGeometry.Projections *(field)*

```csharp
public static readonly string[] Projections = { "plane", "cylinder", "sphere", "stereographic" }
```

The projections a window can be, in the C ABI's order (DEPZ_VIEW_PLANE = 1 ...).

#### ViewGeometry.Projection *(property)*

```csharp
public string Projection { get; }
```

What the canvas is.

#### ViewGeometry.AzimuthDeg *(property)*

```csharp
public double AzimuthDeg { get; }
```

The window centre's azimuth, degrees (towards +X).

#### ViewGeometry.ElevationDeg *(property)*

```csharp
public double ElevationDeg { get; }
```

The window centre's elevation, degrees (up is +).

#### ViewGeometry.Coverage *(property)*

```csharp
public double Coverage { get; }
```

The size asked for: 0 the smallest window, 1 the lens's whole common field.

#### ViewGeometry.Width *(property)*

```csharp
public int Width { get; }
```

Canvas width, pixels.

#### ViewGeometry.Height *(property)*

```csharp
public int Height { get; }
```

Canvas height, pixels.

#### ViewGeometry.HFovDeg *(property)*

```csharp
public double HFovDeg { get; }
```

The window's angle across, through its centre, degrees.

#### ViewGeometry.VFovDeg *(property)*

```csharp
public double VFovDeg { get; }
```

The window's angle up-down, through its centre, degrees.

#### ViewGeometry.DFovDeg *(property)*

```csharp
public double DFovDeg { get; }
```

sqrt(H^2 + V^2), degrees: the size the coverage is linear in.

#### ViewGeometry.PxPerDeg *(property)*

```csharp
public double PxPerDeg { get; }
```

Canvas pixels per degree at the window centre (both axes).

#### ViewGeometry.LensPxPerDeg *(property)*

```csharp
public double LensPxPerDeg { get; }
```

The left eye's raw pixels per degree in the same direction (NaN: not seen); above `PxPerDeg` the window magnifies beyond what the sensor resolves.

#### ViewGeometry.ValidFraction *(property)*

```csharp
public double ValidFraction { get; }
```

The share of the window's pixels every eye sees (`Mask`).

#### ViewGeometry.EdgeAccuracy *(property)*

```csharp
public double? EdgeAccuracy { get; }
```

Stereo: the depth accuracy at the window's worst seen pixel as a share of straight ahead's; null for a mono camera.

#### ViewGeometry.EdgeWarning *(property)*

```csharp
public bool EdgeWarning { get; }
```

The edge accuracy is below edge_accuracy_warn of contracts/view/view.json.

#### ViewGeometry.DepthKind *(property)*

```csharp
public string DepthKind { get; }
```

"z": the distance along the window's axis (a plane); "range": from the eye's centre along the pixel's ray.

#### ViewGeometry.IsStereo *(property)*

```csharp
public bool IsStereo { get; }
```

A stereo pair's window.

#### ViewGeometry.BaselineM *(property)*

```csharp
public double BaselineM { get; }
```

The baseline, metres (NaN for a mono camera).

#### ViewGeometry.RightShiftPx *(property)*

```csharp
public int RightShiftPx { get; }
```

The disparity offset the right eye's window was moved by (0 without).

#### ViewGeometry.Mask *(property)*

```csharp
public byte[] Mask { get; }
```

Height x width, row by row: 1 where every eye sees the pixel (no depth outside), else 0.

#### ViewGeometry.Window *(property)*

```csharp
public ViewWindow Window { get; }
```

The solved window.

#### ViewGeometry.OutlineLeftPx *(property)*

```csharp
public IReadOnlyList<(float X, float Y)> OutlineLeftPx { get; }
```

The window's border in the raw left eye, pixels, NaN where the eye does not see it: what a mini map draws.

#### ViewGeometry.EyeSize *(property)*

```csharp
public (int Width, int Height) EyeSize { get; }
```

The raw eye the outline is in.

#### ViewGeometry.AzimuthRangeDeg *(property)*

```csharp
public (double Min, double Max) AzimuthRangeDeg { get; }
```

Where the window's centre can be turned to in azimuth, degrees (min, max): the lens's common field at elevation 0 (a stereo pair's within +-89); what an Azimuth slider spans (Python: azimuth_range_deg).

#### ViewGeometry.ElevationRangeDeg *(property)*

```csharp
public (double Min, double Max) ElevationRangeDeg { get; }
```

Where the window's centre can be turned to in elevation, degrees (min, max), at azimuth 0 (Python: elevation_range_deg).

#### ViewGeometry.ModelReachDeg *(property)*

```csharp
public double? ModelReachDeg { get; }
```

The smallest off-axis angle (degrees, over the eyes) at which a lens model of the calibration turns back (a fit extrapolated past the corners its calibration saw); null when none does within 179.5 degrees (Python: model_reach_deg).

#### ViewGeometry.PastModelReach *(property)*

```csharp
public bool PastModelReach { get; }
```

The window shows directions past `ModelReachDeg` in that eye: its picture there is not mapped by the lens model (a viewer warns; Python: past_model_reach).

#### ViewGeometry.PixelToRay

```csharp
public unsafe (double X, double Y, double Z) PixelToRay(double u, double v)
```

The unit ray (x, y, z) of canvas pixel (u, v), camera frame (Python: pixel_to_ray).

#### ViewGeometry.RayToPixel

```csharp
public unsafe (double U, double V)? RayToPixel((double X, double Y, double Z) ray)
```

The canvas pixel (u, v) of a ray of the camera frame (any length); null where the window's projection does not reach it (behind a plane, a stereo azimuth of 90 degrees or more, the stereographic antipode). It may lie outside the canvas: check 0 <= u < Width (Python: ray_to_pixel, NaN there).

#### ViewGeometry.DisparityToRange

```csharp
public unsafe double DisparityToRange(double disparity, double u, double v)
```

The range in metres from the left eye's centre along the ray of pixel (u, v) for a disparity in canvas pixels (the true one); NaN where there is none (Python: disparity_to_range). A mono window: DepzException(Unavailable).

### FramePacket

```csharp
public sealed unsafe class FramePacket
```

#### FramePacket.View *(property)*

```csharp
public ViewGeometry? View { get; }
```

The view window of a wide-angle camera's canvas (fisheye, EUCM, splined) the frame was rectified onto, with its mask and outline; null on a pinhole calibration or a frame not rectified (Python: FramePacket.view).

### Calibration

```csharp
public sealed class Calibration
```

#### Calibration.View

```csharp
public unsafe ViewGeometry? View()
```

The view window of a wide-angle calibration's canvas (`WithCanvas`; fisheye, EUCM, splined); null on a pinhole calibration. Without a canvas: DepzException(InvalidState).

#### Calibration.ViewCoverage

```csharp
public unsafe double? ViewCoverage(double hFovDeg, int width, int height, double azimuthDeg = 0.0, double elevationDeg = 0.0)
```

The coverage (0 to 1) of the view window that is `hFovDeg` degrees across through its centre (at `azimuthDeg` / `elevationDeg`) on a canvas of width x height: the largest window not wider, in the default projection; 1 when even the lens's whole field is not wider. Null on a pinhole calibration. Needs no canvas. An angle that is not a positive number or a canvas of no pixels: DepzException(InvalidArgument) (Python: Calibration.view_coverage).

#### Calibration.ViewDirectionOfRaw

```csharp
public unsafe (double AzimuthDeg, double ElevationDeg)? ViewDirectionOfRaw(double x, double y, Eye eye = Eye.Left)
```

The direction (azimuth, elevation, degrees: `ViewRequest`'s angles) of the view window pointed at what the raw pixel (`x`, `y`) of `eye` sees: the inverse of the lens model; both NaN where it sees nothing. Null on a pinhole calibration. Needs no canvas. A coordinate that is not finite, an eye that is neither, the right eye of a mono calibration: DepzException(InvalidArgument) (Python: Calibration.view_direction_of_raw).
