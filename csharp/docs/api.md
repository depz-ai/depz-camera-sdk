<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- GENERATED from src/Depz.Camera.Sdk/*.cs. Do not edit. -->
# API reference

Generated from the public C# surface of `Depz.Camera.Sdk` (NuGet) under
`src/Depz.Camera.Sdk/`; the names follow the Python SDK's, one by one. Edit the `///`
comments in the sources, not this file.

## Contents

- **Pipeline (run, record, replay)**: [`Streams`](#streams), [`DropPolicy`](#droppolicy), [`ProgressCallback`](#progresscallback), [`PipelineConfig`](#pipelineconfig), [`PipelineInfo`](#pipelineinfo), [`PipelineMetrics`](#pipelinemetrics), [`ErrorInfo`](#errorinfo), [`Pipeline`](#pipeline), [`RecordingOptions`](#recordingoptions), [`RecordingResult`](#recordingresult), [`RecordingStatus`](#recordingstatus), [`Recording`](#recording), [`Replay`](#replay)
- **Stages**: [`StageGeometry`](#stagegeometry), [`StageFrame`](#stageframe), [`Stage`](#stage), [`DepthStage`](#depthstage)
- **Sources**: [`SourceInfo`](#sourceinfo), [`FrameSource`](#framesource), [`ReplayMode`](#replaymode), [`MkvSource`](#mkvsource), [`CameraSource`](#camerasource), [`CameraControls`](#cameracontrols), [`SourceImage`](#sourceimage), [`CustomFrameSource`](#customframesource)
- **Inference (models)**: [`InferenceSettings`](#inferencesettings), [`ModelInfo`](#modelinfo), [`ModelVariantInfo`](#modelvariantinfo), [`EngineInfo`](#engineinfo), [`ModelSupport`](#modelsupport), [`InferenceInfo`](#inferenceinfo), [`EngineCpus`](#enginecpus), [`EngineOptions`](#engineoptions), [`DepzInference`](#depzinference), [`Inference`](#inference)
- **Engines**: [`TensorType`](#tensortype), [`TensorSpec`](#tensorspec), [`Tensor`](#tensor), [`EngineSession`](#enginesession), [`InferenceEngine`](#inferenceengine), [`ModelSession`](#modelsession), [`EngineOutputs`](#engineoutputs), [`DepthInferenceBase`](#depthinferencebase)
- **Frames**: [`PixelFormat`](#pixelformat), [`ImageKind`](#imagekind), [`ImageView`](#imageview), [`FrameTiming`](#frametiming), [`RawFrame`](#rawframe), [`Eye`](#eye), [`FramePacket`](#framepacket), [`InferenceRoi`](#inferenceroi)
- **Cameras**: [`CameraState`](#camerastate), [`CameraStatus`](#camerastatus), [`CaptureMode`](#capturemode), [`CameraInfo`](#camerainfo), [`Calibration`](#calibration)
- **Controls**: [`ControlScope`](#controlscope), [`ControlType`](#controltype), [`EnumMember`](#enummember), [`Control`](#control), [`ControlSet`](#controlset)
- **Online recalibration**: [`RecalibrationMode`](#recalibrationmode), [`RecalibrationProfile`](#recalibrationprofile), [`RecalibrationState`](#recalibrationstate), [`RecalibrationGrade`](#recalibrationgrade), [`RecalibrationConfig`](#recalibrationconfig), [`Correction`](#correction), [`RecalibrationStatus`](#recalibrationstatus), [`RecalibrationEventKind`](#recalibrationeventkind), [`RecalibrationEvent`](#recalibrationevent), [`Recalibration`](#recalibration)
- **Settings and entry points (DepzSdk)**: [`CorrectionTerms`](#correctionterms), [`Settings`](#settings), [`DepzSdk`](#depzsdk)
- **Logging**: [`LogLevel`](#loglevel)
- **Errors**: [`DepzException`](#depzexception), [`ErrorCode`](#errorcode), [`ErrorCodeExtensions`](#errorcodeextensions)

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

### ProgressCallback

```csharp
public delegate bool ProgressCallback(string stage, long done, long total)
```

Progress of a blocking call: return false to cancel it (ErrorCode.Aborted).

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

Opens the source and prepares the stages (the depth stage warms its engine up). Blocks. Once per pipeline.

#### Pipeline.Stop

```csharp
public void Stop()
```

Stops it: closes the source, stops the SDK's threads. Frames still held stay valid.

#### Pipeline.ResetCameraSource

```csharp
public unsafe bool ResetCameraSource(TimeSpan? timeout = null)
```

Closes the live source and opens it again in place (a wedged camera); the worker runs on. false, nothing done: before Start, after Stop, a replay. A reopen that fails is tried once more after 0.5 s, then thrown. timeout (null: no limit): past it DepzException(Timeout), the reopen going on. Python: reset_camera_source().

#### Pipeline.Get

```csharp
public FramePacket? Get(TimeSpan? timeout = null)
```

The next frame, waiting up to timeout (null: until one comes, the pipeline stops or a replay ends). null: nothing in time, or the end (Replay.AtEof). After a failure ended the run (IsRunning false) the frames made before it still come, then the failure is thrown (depz_pipeline_get).

#### Pipeline.RequestPhoto

```csharp
public void RequestPhoto()
```

Photo mode (PipelineConfig.PhotoMode, the pipeline control "photo_mode"): run the stages on the next frame. The packet that carries their result has IsSnapshot set (WaitPhoto waits for it). Outside photo mode the stages run on every frame and this does nothing. Repeated requests before the photo is taken ask for one photo. Returns at once. Python: request_photo().

#### Pipeline.WaitPhoto

```csharp
public FramePacket? WaitPhoto(TimeSpan? timeout = null)
```

The packet of the photo RequestPhoto asked for: the next one with IsSnapshot, the preview packets before it dropped. null when the timeout passes (null: no limit), the pipeline stops or a replay ends. Outside photo mode no packet is a photo: use Get. Python: wait_photo(timeout).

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
public void SetStreamEnabled(Streams stream, bool enabled, bool cascade = false)
```

Turns a stream on or off while it runs; off is refused while a stream on depends on it unless cascade.

#### Pipeline.ActiveCalibration *(property)*

```csharp
public Calibration ActiveCalibration { get; }
```

The calibration in force now (with its correction): a snapshot.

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

## Stages

### StageGeometry

```csharp
public sealed record StageGeometry(int CanvasWidth, int CanvasHeight, double Fx, double Fy, double Cx, double Cy, double BaselineM, int EyeRotationDeg, bool IsStereo, bool IsRectified)
```

What the pipeline tells its stages before the first frame and after each change (Python: StageGeometry).

#### StageGeometry.HasIntrinsics *(property)*

```csharp
public bool HasIntrinsics { get; }
```

The canvas intrinsics are known.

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

The frame's number, times and eye.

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

#### FrameSource.Grab

```csharp
public RawFrame? Grab(TimeSpan? timeout = null)
```

The next frame, waiting up to timeout (null: no limit). null: nothing in time, or the end of a finite source (then `AtEof`).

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
public CameraSource(CameraInfo camera, string? modeSlug = null, (int Width, int Height)? eyeSize = null, IReadOnlyDictionary<string, double>? initialControls = null)
```

A camera's source in a mode (null: its default) at an eye size (null: the camera's rule). initialControls: {name: value} written at every Open right after the control handle opens, in the order given; one that fails is logged and skipped (Python: initial_controls).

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

Writes the value (as a whole number); false when the camera refused it or the handle is gone. A storage control is read-only: DepzException InvalidArgument.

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

The next picture within timeout (-1 ms: no limit); null: nothing in time. The end of a finite source: throw DepzException(ErrorCode.EndOfStream).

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

### DepzInference

```csharp
public static class DepzInference
```

The models, the engines and the cache (Python: the module depz_camera_sdk_inference).

#### DepzInference.Configure

```csharp
public static unsafe void Configure(InferenceSettings settings)
```

Puts the inference settings of the current context (Python: configure_inference).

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
public static unsafe (string Family, string Variant)? DefaultModel(string? engine)
```

The model to run on an engine when nobody chooses one, on this host: (family, variant), or null (none for this engine here; engine null: none). A recommendation: the SDK never applies it. Python: default_model.

#### DepzInference.ParseEngineSlug

```csharp
public static unsafe (string Kind, string DeviceOrEp) ParseEngineSlug(string slug)
```

An engine slug's two parts ("openvino-GPU.0": "openvino", "GPU.0"; a bare kind: its tail ""). A malformed slug: DepzException(invalid_argument). Python: parse_engine_slug.

#### DepzInference.IsModelCached

```csharp
public static unsafe bool IsModelCached(string slug, string variant, string? engine = null, (int Width, int Height)? inputSize = null)
```

Whether the files a build would use are in the cache (engine null: the default rule's). For offline preparation (Python: is_model_cached); not needed before `BuildInference`, which fetches what it lacks.

#### DepzInference.DownloadModel

```csharp
public static unsafe IReadOnlyList<string> DownloadModel(string slug, string variant, string? engine = null, (int Width, int Height)? inputSize = null, ProgressCallback? progress = null)
```

Downloads (and checks) a model's files for an engine and size. Blocks. For offline preparation - an installer, a cache filled ahead of time (Python: download_model); not needed before `BuildInference`, which fetches what it lacks on first use.

#### DepzInference.BuildInference

```csharp
public static unsafe Inference BuildInference(string slug, string variant, string? engine = null, (int Width, int Height)? inputSize = null, ProgressCallback? progress = null, EngineOptions? options = null)
```

Loads a model on an engine (Python: build_inference). engine null: the first engine of the host the rule allows; options null: the engine's defaults. The model's files are downloaded on first use (progress: the "download" stage) when the cache lacks them.

#### DepzInference.AddEngineSearchPath

```csharp
public static unsafe void AddEngineSearchPath(string dir)
```

Adds a directory the engines' runtimes are searched in (process-wide).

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

### ImageView

```csharp
public sealed unsafe class ImageView
```

An image of a frame, zero copy: its bytes are the native frame's. Valid while the frame it came from is not disposed (an access after that throws ObjectDisposedException); `Memory` holds a reference of its own and stays valid for as long as it is reachable. Read only: the library's frame is shared.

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

All the image's bytes, rows StrideBytes apart.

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

The bytes as Memory, with a native reference of its own: valid while the Memory (or a Span of it) is in use, even after the frame is disposed.

#### ImageView.ToArray

```csharp
public byte[] ToArray()
```

A copy of the pixels, rows packed (Width * BytesPerPixel apart).

### FrameTiming

```csharp
public sealed record FrameTiming(long ExposureStartNs, long ExposureEndNs, long MidExposureNs, long ExposureNs, long RowTimeNs, long TimestampUncertaintyNs, long ExposureUncertaintyNs, string ClockDomain, string TimeSource, long? UtcOffsetNs, int Rows)
```

When a frame's rows were exposed, on the host clock, ns (Python: FrameTiming).

#### FrameTiming.RowExposureNs

```csharp
public (long Start, long End) RowExposureNs(int y)
```

Row y's exposure: from ExposureStartNs + y * RowTimeNs for ExposureNs.

### RawFrame

```csharp
public sealed unsafe class RawFrame : IDisposable
```

A raw frame from a source: the camera's bytes and when it was taken (Python: RawFrame). Dispose it when done (its bytes are the native frame's).

#### RawFrame.PtsUs *(property)*

```csharp
public long PtsUs { get; }
```

Source-local time of the capture library, µs.

#### RawFrame.Sequence *(property)*

```csharp
public long Sequence { get; }
```

The grab counter (1 for the first grab).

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

The decoded frame (side by side for stereo); null when the frame has none.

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
public InferenceRoi? Roi { get; }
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

#### CameraInfo.EyeRotationDeg *(property)*

```csharp
public int EyeRotationDeg { get; }
```

0, 90 or -90 (a Varius V).

#### CameraInfo.IsStereo *(property)*

```csharp
public bool IsStereo { get; }
```

Two eyes.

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
public unsafe string LensModel { get; }
```

"opencv5", "opencv8", "kb4", "eucm", "splined".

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

The rectified focal length at the image size, px (a latitude-longitude model: pixels per radian). Python: focal_native_px.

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

## Controls

### ControlScope

```csharp
public enum ControlScope
{
    Pipeline = 1,
    Inference = 2,
    Calibration = 3,
    Camera = 4,
    Filter = 5,
    Recalibration = 6,
    Stage = 7,
}
```

Who a control belongs to.

- `Pipeline`: The pipeline.
- `Inference`: The model.
- `Calibration`: The calibration.
- `Camera`: The camera.
- `Filter`: A filter, by its slug.
- `Recalibration`: Recalibration.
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
public void SetMany(IReadOnlyDictionary<string, object> values)
```

Sets several controls.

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

- `Off`: Does not measure or correct.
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
public RecalibrationProfile Profile { get; init; } = RecalibrationProfile.Normal
```

The profile.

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
public string Code { get; init; } = ""
```

status.json "unavailable" code; "" when available.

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

#### RecalibrationStatus.Grade *(property)*

```csharp
public RecalibrationGrade Grade { get; init; }
```

The grade.

#### RecalibrationStatus.MisalignmentPx *(property)*

```csharp
public double MisalignmentPx { get; init; }
```

NaN until measured.

#### RecalibrationStatus.UncertaintyPx *(property)*

```csharp
public double UncertaintyPx { get; init; }
```

NaN until measured.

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

#### RecalibrationStatus.ScaleVerified *(property)*

```csharp
public bool ScaleVerified { get; init; }
```

The depth scale was checked.

#### RecalibrationStatus.Reason *(property)*

```csharp
public string Reason { get; init; } = ""
```

status.json "reason" code.

#### RecalibrationStatus.UnverifiedTerms *(property)*

```csharp
public CorrectionTerms UnverifiedTerms { get; init; }
```

Terms the matches could not vouch for.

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

Back to the camera's base calibration; forgets the stored correction.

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

### Settings

```csharp
public sealed record Settings
```

Everything the SDK would otherwise take from its environment (contracts/settings.json). Python: Settings. A source or pipeline made now uses the settings in force now (`DepzSdk.Configure`); one made earlier keeps its own.

#### Settings.DefaultCalibrationWeb *(constant)*

```csharp
public const string DefaultCalibrationWeb = "https://depz.ai"
```

The calibration web API's default server.

#### Settings.CacheDir *(property)*

```csharp
public string? CacheDir { get; init; }
```

Root folder of the models and the engines' caches; null: the platform's cache folder.

#### Settings.CalibrationWeb *(property)*

```csharp
public string CalibrationWeb { get; init; } = DefaultCalibrationWeb
```

Server of the calibration web API; "": never ask the web.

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

#### DepzSdk.Board *(property)*

```csharp
public static unsafe string Board { get; }
```

The single-board computer this is ("rpi4", "rk3588", "jetson", ... as contracts/boards.json names it); "" on any other computer. Python: system_info().board.

#### DepzSdk.Configure

```csharp
public static void Configure(Settings settings)
```

Puts the settings in force for what is made from now on.

#### DepzSdk.CurrentSettings *(property)*

```csharp
public static Settings CurrentSettings { get; }
```

The settings in force.

#### DepzSdk.ScanCameras

```csharp
public static IReadOnlyList<CameraStatus> ScanCameras()
```

Every attached DEPZ camera, usable or not, with why not.

#### DepzSdk.FindCamera

```csharp
public static unsafe CameraInfo FindCamera(string? serial = null)
```

The attached camera with this serial (letter case ignored); null: the first usable one. None: DepzException(camera_not_found).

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
}
```

A stable error code (contracts/errors.json): its frozen value is the C status; `ErrorCodeExtensions.Value` is its name ("camera_busy").

- `Aborted`: an operation was cancelled on request (an inference aborted by stop); not a fault
- `DownloadFailed`: a model download failed (network, HTTP status, truncated file, a slug the registry does not resolve, a file or archive whose size or SHA-256 is not the declared one)
- `LegacyCamera`: the camera has old firmware without its calibration (the legacy-v1 firmware); it is used once its firmware is updated
- `InvalidSerial`: the camera's serial is not a valid DEPZ serial (a catalog prefix + 8 characters), or its USB product id is not the one of the serial's variant
- `UnrecognisedCamera`: the camera's name or USB serial number is not of the form a DEPZ camera has, and it is not old firmware either
- `CameraNotFound`: no DEPZ camera is attached, or none with the requested serial
- `CameraBusy`: the camera did not open after retries: another program holds it, or its USB connection is in a wedged state
- `CameraPermissionDenied`: the system refused this program access to the camera (Linux: no permission on its video device; Windows: camera access is off in the privacy settings)
- `NoCalibration`: the camera has no calibration (number 0), or none of its sources gave one that can be read
- `UnsupportedScheme`: the camera carries a calibration of a scheme this SDK cannot use
- `UnknownCameraFamily`: the camera names a camera family this SDK does not know
- `UsbBandwidth`: not enough USB bandwidth for this mode: too many cameras on this USB hub/controller, or the mode needs more than the port gives (not another program holding the camera)
- `NoFrames`: a live source delivers no frames although its stream is open (reported while the pipeline runs; nothing is restarted)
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
- `UnsupportedPlatform`: writing a camera's firmware or calibration is not available on this operating system yet (Windows: until that path is verified on hardware); nothing was written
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
- `EngineDeviceLost`: the device under an inference engine failed during a run (a DirectML device removed or reset, a CUDA error that leaves the context unusable): the engine is dead, every later run of it fails the same, and nothing is re-created by the SDK; the program makes a new engine when it chooses to. details: engine, cause (the runtime's first line)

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
