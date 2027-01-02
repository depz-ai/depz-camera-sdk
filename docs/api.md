# API reference

The Python SDK as `pip install depz-camera-sdk` installs it: the modules
`depz_camera_sdk` (package depz-camera-sdk-base), `depz_camera_sdk_inference`
(depz-camera-sdk-inference) and `depz_camera_sdk_depth` (depz-camera-sdk-depth), the
union of their `__all__`. Generated from the docstrings in the source: never edit
this file.

Each camera family has its own pages next to this one:
[DEPZ Varius](varius/introduction.md) · [DEPZ Varius V](varius-v/introduction.md) · [DEPZ Minima](minima/introduction.md) · [DEPZ Clarity](clarity/introduction.md) · [DEPZ Odin](odin/introduction.md) · [DEPZ Odin Mini](odin-mini/introduction.md).

## Contents

- **Pipeline**: [`Pipeline`](#pipeline), [`PipelineConfig`](#pipelineconfig), [`PipelineInfo`](#pipelineinfo), [`FilterInfo`](#filterinfo), [`ErrorInfo`](#errorinfo), [`Stream`](#stream), [`Replay`](#replay), [`Recording`](#recording), [`RecordingOptions`](#recordingoptions), [`Stage`](#stage), [`StageFrame`](#stageframe), [`StageGeometry`](#stagegeometry), [`StagePending`](#stagepending), [`CanvasRequest`](#canvasrequest), [`StageBuildContext`](#stagebuildcontext), [`build_pipeline`](#build_pipeline), [`register_stage_kind`](#register_stage_kind), [`FramePacket`](#framepacket), [`PipelineMetrics`](#pipelinemetrics), [`RecordingStatus`](#recordingstatus), [`RecordingResult`](#recordingresult), [`Recalibration`](#recalibration), [`RecalibrationConfig`](#recalibrationconfig), [`RecalibrationMode`](#recalibrationmode), [`RecalibrationProfile`](#recalibrationprofile), [`RecalibrationStatus`](#recalibrationstatus), [`RecalibrationEvent`](#recalibrationevent), [`Correction`](#correction), [`ControlSet`](#controlset), [`Intrinsics`](#intrinsics), [`RecalibrationState`](#recalibrationstate), [`RecalibrationGrade`](#recalibrationgrade), [`RecalibrationDistance`](#recalibrationdistance), [`RecalibrationReason`](#recalibrationreason), [`RecalibrationUnavailable`](#recalibrationunavailable), [`RecalibrationSample`](#recalibrationsample)
- **Sources**: [`CameraSource`](#camerasource), [`MkvSource`](#mkvsource), [`FrameSource`](#framesource), [`RawFrame`](#rawframe), [`FrameTiming`](#frametiming), [`PointTime`](#pointtime), [`SourceInfo`](#sourceinfo), [`SourceStats`](#sourcestats), [`RECORDING_SCHEMA`](#recording_schema), [`RecordingTrack`](#recordingtrack), [`RecordingAttachment`](#recordingattachment), [`RecordedCamera`](#recordedcamera), [`RecordingInfo`](#recordinginfo), [`read_recording_info`](#read_recording_info), [`recording_json`](#recording_json)
- **Inference**: [`__version__`](#__version__), [`InferenceSettings`](#inferencesettings), [`configure_inference`](#configure_inference), [`current_inference_settings`](#current_inference_settings), [`build_inference`](#build_inference), [`download_model`](#download_model), [`input_size_support`](#input_size_support), [`is_model_cached`](#is_model_cached), [`prepare_model`](#prepare_model), [`check`](#check), [`list_models`](#list_models), [`ModelInfo`](#modelinfo), [`ModelVariantInfo`](#modelvariantinfo), [`InferenceBase`](#inferencebase), [`get_inference`](#get_inference), [`register_inference`](#register_inference), [`InferenceVariant`](#inferencevariant), [`ModelFile`](#modelfile), [`host_info`](#host_info), [`HostInfo`](#hostinfo), [`GpuInfo`](#gpuinfo)
- **Engines**: [`describe_engines`](#describe_engines), [`list_engines`](#list_engines), [`EngineInfo`](#engineinfo), [`model_support`](#model_support), [`ModelSupport`](#modelsupport), [`RegionLimits`](#regionlimits), [`RunningEngineInfo`](#runningengineinfo), [`default_model`](#default_model), [`engine_cache_status`](#engine_cache_status), [`EngineCacheStatus`](#enginecachestatus), [`clear_engine_caches`](#clear_engine_caches), [`install_engines`](#install_engines), [`install_engines_from`](#install_engines_from), [`EngineInstallOptions`](#engineinstalloptions), [`list_engine_packs`](#list_engine_packs), [`verify_engine_packs`](#verify_engine_packs), [`prune_engine_packs`](#prune_engine_packs), [`EventFuture`](#eventfuture), [`InferenceEngine`](#inferenceengine), [`InferenceFuture`](#inferencefuture), [`make_engine`](#make_engine), [`parse_engine_slug`](#parse_engine_slug), [`tensorrt_precision`](#tensorrt_precision)
- **Depth**: [`__version__`](#__version__), [`DepthStage`](#depthstage), [`DepthInferenceBase`](#depthinferencebase), [`NeuralInferenceBase`](#neuralinferencebase), [`NeuralStereoInferenceBase`](#neuralstereoinferencebase), [`NeuralMonoInferenceBase`](#neuralmonoinferencebase), [`ClassicStereoInferenceBase`](#classicstereoinferencebase), [`StereoPairOutput`](#stereopairoutput), [`IMAGENET_BLOB_MEAN`](#imagenet_blob_mean), [`IMAGENET_BLOB_SCALE`](#imagenet_blob_scale), [`plan_region`](#plan_region), [`RegionPlan`](#regionplan), [`RegionStatus`](#regionstatus), [`input_size_for_eye`](#input_size_for_eye), [`region_limits`](#region_limits), [`SgbmInference`](#sgbminference), [`StereoBMInference`](#stereobminference)
- **Calibration**: [`Calibration`](#calibration), [`CanvasLayout`](#canvaslayout), [`EyeRectification`](#eyerectification), [`LensModel`](#lensmodel), [`InferenceRoi`](#inferenceroi), [`ViewGeometry`](#viewgeometry)
- **Filters**: [`Filter`](#filter), [`FilterContext`](#filtercontext), [`DisparityFilter`](#disparityfilter), [`DepthFilter`](#depthfilter), [`PointCloudFilter`](#pointcloudfilter)
- **Cameras**: [`scan_cameras`](#scan_cameras), [`find_camera`](#find_camera), [`camera_calibration`](#camera_calibration), [`stored_correction`](#stored_correction), [`clear_correction`](#clear_correction), [`CameraStatus`](#camerastatus), [`CameraInfo`](#camerainfo), [`CalibrationSource`](#calibrationsource), [`camera_on_usb_port`](#camera_on_usb_port), [`camera_family_controls`](#camera_family_controls), [`CameraModel`](#cameramodel), [`camera_model_of_serial`](#camera_model_of_serial), [`camera_family_modes`](#camera_family_modes), [`CaptureMode`](#capturemode), [`ModeGeometry`](#modegeometry), [`add_usb_device`](#add_usb_device), [`remove_usb_device`](#remove_usb_device), [`wait_camera_event`](#wait_camera_event), [`CameraEvent`](#cameraevent), [`CameraEventKind`](#cameraeventkind), [`CameraState`](#camerastate)
- **Controls**: [`Control`](#control), [`IntControl`](#intcontrol), [`FloatControl`](#floatcontrol), [`BoolControl`](#boolcontrol), [`StrControl`](#strcontrol)
- **Cache**: [`get_cache_dir`](#get_cache_dir)
- **Depz_Camera_Sdk**: [`__version__`](#__version__), [`EXPOSURE_LOW_BLUR`](#exposure_low_blur), [`EXPOSURE_LOW_LIGHT`](#exposure_low_light), [`EXPOSURE_LOW_NOISE`](#exposure_low_noise)
- **System**: [`system_info`](#system_info), [`SystemInfo`](#systeminfo), [`AttachedCamera`](#attachedcamera)
- **Progress**: [`ProgressEvent`](#progressevent), [`set_progress`](#set_progress)
- **_Settings**: [`Settings`](#settings), [`configure`](#configure), [`current_settings`](#current_settings)
- **Logging_Setup**: [`configure_logging`](#configure_logging), [`enable_default_logging`](#enable_default_logging)
- **Errors**: [`DepzError`](#depzerror), [`ErrorCode`](#errorcode)
- **Timing**: [`host_clock_ns`](#host_clock_ns)
- **Recalibration**: [`MEASURE_EYE_WIDTH`](#measure_eye_width)

## Pipeline

### Pipeline

```python
class Pipeline(source: depz_camera_sdk.FrameSource, stages: Iterable[depz_camera_sdk.Stage] = (), config: Optional[depz_camera_sdk.PipelineConfig] = None) -> None
```

The SDK's pipeline: ``source`` → decode → rectify → ``stages`` →
:class:`FramePacket`. Captures from any :class:`FrameSource` (a live
camera, ``CameraSource(find_camera(serial), mode)``, or a recording,
``MkvSource(path)``), rectifies each frame once with the unit's
calibration, keeps the calibration aligned (:attr:`recalibration`),
records (:attr:`recording`) and replays (:attr:`replay`); its stages add
their streams (``Pipeline(source, [DepthStage(build_inference(...))])``:
depth). Without stages it hands out the rectified and raw frames.
:func:`build_pipeline` builds one from a description (data).

Construction does no I/O: the source and the stages are built by the
caller, and ``config`` (:class:`PipelineConfig`) says how it runs. The
source is opened and the stages warmed up in :meth:`start`; frames come
out of :meth:`get`; :meth:`stop` ends it.

Single-shot: one ``start()`` … ``stop()`` per instance — ``stop()``
shuts the stages down, and so does a ``start()`` that fails; a second
``start()`` raises ``DepzError`` (``invalid_state``). To change the
source or a model, build a new pipeline. ``stop()`` is the thread
boundary: once it returns, no thread of the SDK touches the pipeline.

Runtime changes: :meth:`controls` (per scope), :meth:`set_stream_enabled`,
:meth:`set_calibration`, :meth:`apply_correction`, a stage's own
(:meth:`stage`); a running pipeline applies them between frames.
:meth:`info` and :attr:`metrics` describe it.

#### Pipeline.start

```python
start(self, progress: Optional[Callable[[depz_camera_sdk.ProgressEvent], Optional[bool]]] = None) -> None
```

Open source, warm the stages up, spawn worker.

``progress(event)`` is told, on the caller's thread, the steps ``"camera"``
(the source is opened) and ``"prepare"`` (the ``"warmup"`` of the stages' engines: a
first compile on some engines takes a minute); a true return cancels the start (``DepzError`` ``aborted``) —
:mod:`depz_camera_sdk.progress`. Without one: the function of
:func:`~depz_camera_sdk.set_progress`, else a line in a terminal.

If any step fails the pipeline is torn down exactly as
:meth:`stop` would (source closed, warmup joined, stages shut
down) before the error propagates — a failed start holds no
resources, and the instance is spent like a stopped one.

A pipeline is started once: stop(), a failed start and a crashed
worker abort and shut down its stages, which cannot run again. A
second start() raises ``DepzError`` (``invalid_state``); build a new pipeline.

#### Pipeline.stop

```python
stop(self) -> None
```

Stop the worker and release the source, the engine and any
recording. Idempotent. Also the cleanup call after a worker
crash (:attr:`is_running` already False, :attr:`last_error` set):
the device and the engine stay held until this runs. Called on the
pipeline's own worker (inside a stage's ``process``) it does not wait
for the worker, which ends after that call; called inside
:meth:`start` (a stage's ``warmup`` or ``prepare``, a source's
``open``) that start ends with ``DepzError`` ``aborted``.

#### Pipeline.reset_camera_source

```python
reset_camera_source(self) -> bool
```

Close and reopen the underlying capture device in place.

Recovers a wedged camera — e.g. the UVC auto-exposure fault that
emits uniform frames until the device is power-cycled (the
"unplugging fixes it" bug). Live sources only; a no-op (returns
``False``) for replay/mock sources. The worker keeps running: its
``grab()`` returns ``None`` during the brief reopen gap, which it
already tolerates, so this is safe to call on a running pipeline.

Frame geometry is unchanged across a same-device reopen, so no
calibration rebuild is needed. Returns ``True`` if a reopen was
performed; ``False``, touching nothing, before :meth:`start` and
after :meth:`stop` (the source stays closed).

The pipeline also calls it by itself, on a thread of its own, when a
live source delivers no frames (:attr:`PipelineConfig.no_frames_after_s`,
:meth:`_auto_reopen`). The open may hang (a camera that sends nothing):
a call here then waits as long; :meth:`stop` does not (the automatic
reopen's thread closes the source when its open returns).

#### Pipeline.get

```python
get(self, timeout: Optional[float] = None) -> Optional[depz_camera_sdk.FramePacket]
```

Pop the next :class:`FramePacket` from the output queue.

Default ``timeout=None`` blocks until a packet arrives; it
returns ``None`` only when there is nothing more to wait for —
the pipeline is not running, or a replay reached end-of-file
(:attr:`Replay.at_eof`). A camera the pipeline has given up on
(no frames, also after it reopened it:
:attr:`PipelineConfig.no_frames_after_s`) raises ``DepzError``
``no_frames`` (details ``seconds``, ``camera_resets``) instead of
waiting for ever. Pass an explicit ``timeout=<seconds>`` to
treat a slow / hung worker as a watchdog event — the call
returns ``None`` when no packet shows up in that window.
One consumer: call it from one thread.

#### Pipeline.request_photo

```python
request_photo(self) -> None
```

Photo mode (the ``pipeline`` control ``photo_mode``): run the
model on the next frame. The packet that carries its result has
:attr:`FramePacket.is_snapshot` set (:meth:`wait_photo` waits for
it). Outside photo mode the model runs on every frame and this
does nothing.

Repeated requests before the photo is taken ask for one photo.
Returns at once: a burst of requests during a slow inference lands
in the command queue together and is merged there.

#### Pipeline.wait_photo

```python
wait_photo(self, timeout: Optional[float] = None) -> Optional[depz_camera_sdk.FramePacket]
```

The packet of the photo :meth:`request_photo` asked for: the next
one with :attr:`FramePacket.is_snapshot`, dropping the preview
packets before it. ``None`` when ``timeout`` seconds pass (``None``:
no limit) or the pipeline stops. Outside photo mode no packet is a
photo — use :meth:`get`.

#### Pipeline.is_running *(property)*

True while the worker thread is alive. False after a worker
crash (see :attr:`last_error`) — :meth:`stop` must still be
called then to release the source and the engine.

#### Pipeline.source *(property)*

The frame source this pipeline reads from — for querying it
(``duration_us``, ``is_mono``, …). The pipeline owns its lifecycle
once started: do not ``open()`` / ``close()`` it or call ``grab()``
on it while the pipeline is running.

#### Pipeline.stages *(property)*

The stages, in the order they run on every frame.

#### Pipeline.stage

```python
stage(self, name: str) -> depz_camera_sdk.Stage
```

The stage named ``name``; ``DepzError`` ``not_found`` when there is none.

#### Pipeline.last_error *(property)*

What went wrong (:class:`ErrorInfo`), or ``None`` while healthy.
Set when the worker dies on an unhandled exception (:attr:`is_running`
then False; :attr:`ErrorInfo.detail` has the traceback); while it
runs, when a stage raises in ``process`` or in its pending's
``finish`` (that frame is dropped; the code is the exception's
``DepzError`` code, ``internal`` for any other exception (a bug), the
message ``"Type: message"``; cleared when a
later frame gets through its stages), or with the code ``no_frames`` when a live source has delivered no
frame for :attr:`PipelineConfig.no_frames_after_s` seconds (a camera is
then reopened once, and the pipeline gives up on it when that does not
help either; cleared when frames come again); cleared by :meth:`start`. Poll together
with :attr:`is_running` to tell "stopped on request", "stalled" and
"crashed" apart.

#### Pipeline.active_calibration *(property)*

The calibration in effect right now: the source's, with every
change made since (controls, :meth:`set_calibration`,
:meth:`apply_correction`, recalibration's corrections, a replay's
recorded history). What the worker rectifies each frame with, and
what to use for any geometry question.

#### Pipeline.info

```python
info(self) -> depz_camera_sdk.PipelineInfo
```

What the pipeline runs, as of now (:class:`PipelineInfo`): the
source, the stages (each one's :meth:`Stage.info`), the streams, the
canvas fit; the model, its engine and input, the region and the
filters of a depth stage.

#### Pipeline.metrics *(property)*

The live performance counters (a snapshot).

#### Pipeline.streams *(property)*

Every :class:`Stream` the packets carry now (:meth:`set_stream_enabled` switches one).

#### Pipeline.set_stream_enabled

```python
set_stream_enabled(self, stream: depz_camera_sdk.Stream | str, enabled: bool, *, cascade: bool = False) -> tuple[bool, str]
```

Switch one :class:`Stream` of the packets on or off.

Switching on also switches on what it needs (``depth`` needs
``disparity``). Switching off is refused while a stream that
needs this one is on, unless ``cascade=True`` — then those go off
with it.

Returns ``(applied, reason)``: ``(True, "")`` when the change was
made, ``(False, "depended on by: …")`` when it was refused.
:meth:`info` has the resulting set (``streams``).

#### Pipeline.set_calibration

```python
set_calibration(self, calibration: depz_camera_sdk.Calibration) -> None
```

Rectify with ``calibration`` from now on (the camera's own one
is left as it is). It is the calibration online recalibration
corrects from then on, starting from no correction, and a camera's
stored correction no longer applies to it. A recording notes the
change with its next frame.

A stereo source needs a stereo calibration, and a calibration of
another lens model than the one in force (its class: an OpenCV one,
5 or 8 terms, is one model here) is not taken either (``DepzError``
``invalid_argument``; nothing changes).

#### Pipeline.apply_correction

```python
apply_correction(self, correction: depz_camera_sdk.Correction) -> None
```

Correct the source's calibration by ``correction`` (the eyes
turned by its angles; :class:`Correction`) — absolute against the
source's calibration, so applying it twice changes nothing. Like
:meth:`set_calibration`, the result is what recalibration corrects
from then on. Stereo only (``DepzError`` ``unavailable``
otherwise); terms that are not finite numbers are refused
(``invalid_argument``; nothing changes).

#### Pipeline.recording *(property)*

Record the camera to an MKV file (:class:`Recording`).

#### Pipeline.replay *(property)*

Pause, seek and step a recording (:class:`Replay`); ``None`` for
a live camera.

#### Pipeline.recalibration *(property)*

Online recalibration of the stereo calibration: its settings
(``config`` / ``configure``), ``status()``, ``history()``,
``samples()``, ``trigger()``, ``reset_correction()`` and
``set_reference_distance()``. Always present;
``recalibration.status().available`` is False for a mono camera.

#### Pipeline.controls

```python
controls(self, scope: str) -> depz_camera_sdk.ControlSet
```

The controls of one ``scope`` (:class:`ControlSet`):
``"pipeline"``, ``"calibration"``, ``"camera"``, ``"view"`` (the view
window of a wide-angle calibration), ``"stage:<name>"``
(a stage's own) and the scopes a stage adds (the depth stage:
``"inference"``, ``"filter:<slug>"``, :attr:`PipelineInfo.filters`).
An unknown scope raises ``DepzError`` ``not_found``.

### PipelineConfig

```python
class PipelineConfig(streams: Optional[frozenset[depz_camera_sdk.Stream]] = None, max_output_queue: int = 4, pipeline_depth: Optional[int] = None, output_drop_policy: Optional[str] = None, photo_mode: bool = False, recalibration: Optional[depz_camera_sdk.RecalibrationConfig] = None, no_frames_after_s: Optional[float] = 10.0, canvas_size: Optional[tuple[int, int]] = None, engine_stall_after_s: Optional[float] = 30.0) -> None
```

How a :class:`Pipeline` runs: ``Pipeline(source, stages,
PipelineConfig(...))``. Every field has a default; the ones that are
also ``pipeline`` controls (``photo_mode``, ``output_drop_policy``) can
be changed while it runs (``pipeline.controls("pipeline").set(...)``).
What belongs to a stage is its own (the depth stage's region, disparity
offset and mono eye: :class:`~depz_camera_sdk_depth.DepthStage`).

### PipelineInfo

```python
class PipelineInfo(source: Optional[depz_camera_sdk.SourceInfo], model: str, model_label: str, engine: Optional[str], input_size: tuple[int, int], max_disparity_px: Optional[float], disparity_offset_verified: bool, roi: Optional[depz_camera_sdk.InferenceRoi], streams: frozenset[depz_camera_sdk.Stream], filters: tuple[depz_camera_sdk.FilterInfo, ...], canvas_fit_mode: str, mono_eye_applies: bool, canvas_layout: Optional[depz_camera_sdk.CanvasLayout] = None, canvas_intrinsics: Optional[depz_camera_sdk.Intrinsics] = None, stages: tuple[dict, ...] = (), depth_scale_kind: str = 'metric', eyes_view: str = 'unknown', nearest_m: Optional[float] = None) -> None
```

What a :class:`Pipeline` runs, as of the call
(:meth:`Pipeline.info`). The model's fields are its depth stage's (empty
without one).

### FilterInfo

```python
class FilterInfo(slug: str, label: str, operates_on: str) -> None
```

One filter of the pipeline's chain (:attr:`PipelineInfo.filters`);
its controls are ``pipeline.controls("filter:<slug>")``.

### ErrorInfo

```python
class ErrorInfo(code: depz_camera_sdk.ErrorCode, message: str, detail: Optional[str] = None) -> None
```

What went wrong in a running pipeline
(:attr:`Pipeline.last_error`).

### Stream

```python
class Stream(*values)
```

A stream of :class:`FramePacket` the pipeline can hand out
(:attr:`PipelineConfig.streams`, :meth:`Pipeline.set_stream_enabled`).
Enabling one enables what it needs (``depth`` needs ``disparity``,
``cloud`` both).

### Replay

```python
class Replay(pipeline: depz_camera_sdk.Pipeline) -> None
```

Moving through a recording (``pipeline.replay``; ``None`` for a live
camera). Seeking and stepping need a running pipeline
(``DepzError`` ``invalid_state`` otherwise).

#### Replay.is_paused *(property)*

The replay is paused (also when it paused itself at its end).

#### Replay.at_eof *(property)*

The recording has been played to its end (without ``loop``) and
every packet it produced has been taken. False again after a seek
or a step.

#### Replay.pause

```python
pause(self) -> None
```

Pause: no new frames until :meth:`resume` (a seek or a step
still shows the frame it lands on).

#### Replay.resume

```python
resume(self) -> None
```

Play on from where it is.

#### Replay.seek

```python
seek(self, pts_us: Optional[int] = None, *, frame: Optional[int] = None) -> None
```

Go to a time (``pts_us``, microseconds from the first frame:
:attr:`FramePacket.pts_us`) or to a frame by its index (``frame``,
0-based). Give exactly one. Stateful filters start over.

#### Replay.step

```python
step(self, direction: int) -> None
```

Exactly one frame forward (``+1``) or back (``-1``); pause
first, or playing on moves past it. Stateful filters keep their
state.

### Recording

```python
class Recording(pipeline: depz_camera_sdk.Pipeline) -> None
```

Recording what the camera delivers to an MKV file
(``pipeline.recording``): the raw stream as it came, the camera's
identity and calibration, the calibration changes and the camera's
settings over time — a file that replays through a pipeline like the
camera itself. One recording at a time.

#### Recording.start

```python
start(self, path: str | pathlib.Path, options: Optional[depz_camera_sdk.RecordingOptions] = None) -> None
```

Start recording to ``path`` (``DepzError`` ``invalid_state``
when a recording runs).

#### Recording.stop

```python
stop(self) -> depz_camera_sdk.RecordingResult
```

Finish the recording and return its summary (a writer failure in
:attr:`RecordingResult.error`). ``DepzError`` ``invalid_state`` when
nothing is being recorded.

#### Recording.pause

```python
pause(self) -> None
```

Stop writing frames, keeping the file open (no-op when not
recording).

#### Recording.resume

```python
resume(self) -> None
```

Write frames again into the same file.

#### Recording.status

```python
status(self) -> Optional[depz_camera_sdk.RecordingStatus]
```

The recording's progress; ``None`` when nothing is recorded.

#### Recording.capture_still

```python
capture_still(self, path: str | pathlib.Path, *, timeout: float = 2.0) -> depz_camera_sdk.RecordingResult
```

Save the next frame as a one-frame MKV at ``path``: a still with
the calibration, replayable like any recording. Blocks until it is
written or ``timeout`` seconds pass (then ``frames == 0``).
``DepzError`` ``invalid_state`` while a recording runs.

### RecordingOptions

```python
class RecordingOptions(camera_controls: Optional[dict[str, float]] = None) -> None
```

Options of ``pipeline.recording.start(path, options)``.

### Stage

```python
class Stage() -> None
```

One stage of a :class:`~depz_camera_sdk.Pipeline`: it adds
:attr:`streams` to every frame that wants them. Subclass it, declare the
stage's controls as class attributes (:class:`~depz_camera_sdk.IntControl`
…; their scope is ``"stage:<name>"``) and implement :meth:`process`.

The rules (``contracts/sdk/pipeline.md``): a stage runs on the pipeline's
worker, on the frame the pipeline rectified once; it never rectifies,
grabs frames, queues frames or starts threads of its own; the canvases it
gets are the pipeline's buffers (no copy). It is told the geometry by
:meth:`prepare`, asks for its canvas with :meth:`requested_canvas`, and is
called once per frame (:meth:`process`; an asynchronous stage's
:meth:`StagePending.finish` once more).

#### Stage.streams *(property)*

The streams this stage adds to frames (none: it is never called).

#### Stage.pipeline *(property)*

The pipeline the stage belongs to (``None`` before it is given to
one).

#### Stage.requested_canvas

```python
requested_canvas(self) -> Optional[depz_camera_sdk.CanvasRequest]
```

The canvas the stage needs (:class:`CanvasRequest`), or ``None``
when any will do. Asked before the first frame and after each of the
stage's controls changes (never per frame).

#### Stage.prepare

```python
prepare(self, geometry: depz_camera_sdk.StageGeometry) -> None
```

Before the first frame and after every change of the geometry
(:class:`StageGeometry`), on the pipeline's worker (or the caller's
thread of a stopped pipeline). Frames in flight are gone by then.

#### Stage.process

```python
process(self, frame: depz_camera_sdk.StageFrame) -> Optional[depz_camera_sdk.StagePending]
```

One frame (:class:`StageFrame`): compute the wanted streams and set
them on ``frame.packet``. Return ``None`` when done, or a
:class:`StagePending` when the work runs on (an engine's own
threads).

#### Stage.info

```python
info(self) -> dict
```

What the stage is, a JSON object: at least ``name``, ``kind``,
``streams`` and ``parallel_runs`` (frames it computes at once; the
pipeline keeps one more than the largest in flight).

#### Stage.warmup

```python
warmup(self) -> None
```

Heavy preparation (a model's first compile), on start, next to the
source's opening.

#### Stage.abort

```python
abort(self) -> None
```

Cancel the work in flight now (the pipeline stops).

#### Stage.shutdown

```python
shutdown(self, abandon: bool = False) -> None
```

Release what the stage holds; ``abandon``: without waiting for
work in flight.

#### Stage.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### Stage.control_set

```python
control_set(self, name: str, value: Any) -> Any
```

Apply one control update: look up descriptor, coerce + clamp by
``type``/``min``/``max``/``step``/``enum_values``, ``setattr``
onto ``_control_<name>``. Returns the value actually stored.

Subclasses override to add side effects (e.g. SGBM rebuilds
its matcher when controls change) — call ``super().control_set(...)``
for the coerce/store, then act on the new value.

#### Stage.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### Stage.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

### StageFrame

```python
class StageFrame(packet: depz_camera_sdk.FramePacket, left: Optional[numpy.ndarray], right: Optional[numpy.ndarray], wanted: frozenset[depz_camera_sdk.Stream]) -> None
```

The frame a stage gets in :meth:`Stage.process`: the packet being made
(the stage writes its streams into it), the canvases and the streams the
frame wants. The canvases are the pipeline's own buffers, valid until
``process`` returns (an asynchronous stage copies them into its input
then).

### StageGeometry

```python
class StageGeometry(canvas_width: int, canvas_height: int, fx: float, fy: float, cx: float, cy: float, baseline_m: float, eye_rotations_deg: tuple[int, int], eyes_swapped: bool, is_stereo: bool, is_rectified: bool, eye: str, layout: Optional[depz_camera_sdk.CanvasLayout] = None, px_per_rad_x: float = nan, px_per_rad_y: float = nan) -> None
```

What the pipeline tells its stages (:meth:`Stage.prepare`) before the
first frame and after every change of calibration, capture size or
request: the canvas the stage's images are on. The C form is
``depz_stage_geometry_t``.

#### StageGeometry.has_intrinsics *(property)*

The canvas has a projection matrix (:attr:`fx` is a number).

### StagePending

```python
class StagePending(*args, **kwargs)
```

An asynchronous stage's frame in flight (:meth:`Stage.process`'s
return): the pipeline polls :meth:`done` / :meth:`wait` and then calls
:meth:`finish` once, on its worker, in frame order.

#### StagePending.done

```python
done(self) -> bool
```

The work is complete (no wait).

#### StagePending.wait

```python
wait(self, timeout: Optional[float] = None) -> bool
```

Wait up to ``timeout`` seconds; True when complete.

#### StagePending.finish

```python
finish(self) -> None
```

Write the stage's streams into the frame; raises what the work
raised.

### CanvasRequest

```python
class CanvasRequest(width: int, height: int, eyes: tuple[str, ...] = ('left', 'right'), region: Optional[depz_camera_sdk.InferenceRoi] = None, right_shift_px: int = 0) -> None
```

What a stage asks the pipeline to rectify onto
(:meth:`Stage.requested_canvas`). The stages of one pipeline must agree on
size, region and shift; the eyes are their union.

#### CanvasRequest.eye *(property)*

The eye the canvas's intrinsics, depth and cloud are in.

### StageBuildContext

```python
class StageBuildContext(source: depz_camera_sdk.FrameSource, progress: Optional[Callable[[depz_camera_sdk.ProgressEvent], Optional[bool]]] = None) -> None
```

What a stage's builder (:func:`register_stage_kind`) gets besides its
part of the description.

### build_pipeline

```python
build_pipeline(source: depz_camera_sdk.FrameSource, description: dict, config: Optional[depz_camera_sdk.PipelineConfig] = None, *, progress: Optional[Callable[[depz_camera_sdk.ProgressEvent], Optional[bool]]] = None) -> depz_camera_sdk.Pipeline
```

THE factory: a :class:`Pipeline` on ``source`` running the stages
``description`` lists (``contracts/sdk/pipeline_description.schema.json``)
with ``config``. A description the schema refuses raises ``DepzError``
``invalid_argument`` (details ``path``: where); a kind no installed
module provides, ``unavailable``. The description's ``canvas`` is
:attr:`PipelineConfig.canvas_size` (a config naming another size:
``invalid_argument``, path ``/canvas``). Building a stage may download and
load its model (the depth stage: ``build_inference``), reported to
``progress`` (``progress(event)``,
:mod:`depz_camera_sdk.progress`; a cancel raises ``aborted``). Does no
other I/O: :meth:`Pipeline.start` opens the source.

### register_stage_kind

```python
register_stage_kind(kind: str, build: Callable[[dict, depz_camera_sdk.StageBuildContext], depz_camera_sdk.Stage], schema: Optional[dict] = None) -> None
```

Register the builder of one kind of stage: ``build(spec, context)`` gets
the stage's part of a description (``{"kind": kind, ...}``, valid by the
schema) and a :class:`StageBuildContext`, and returns the
:class:`Stage`. Called by the module that provides the kind (the depth
stage: ``"depth"``), or by a program for a stage of its own; registering
a kind again replaces its builder (and schema).

``schema``: what the stage's part of a description must meet, a JSON
Schema (``type``, ``required``, ``properties``, ``additionalProperties``,
``const``, ``enum``, ``minimum`` / ``maximum`` / ``exclusiveMinimum``,
``minLength``, ``items`` / ``minItems`` / ``maxItems``, ``anyOf``,
``oneOf``); a description it refuses raises ``invalid_argument`` with the
path of the fault. ``None``: only ``kind`` is checked, the builder checks
the rest. A kind of the contract's schema (``"depth"``) keeps the
contract's: a ``schema`` for it raises ``DepzError`` ``invalid_argument``.

### FramePacket

```python
class FramePacket(frame_number: int, pts_us: int, source_frame_idx: Optional[int] = None, timing: Optional[depz_camera_sdk.FrameTiming] = None, left: Optional[numpy.ndarray] = None, right: Optional[numpy.ndarray] = None, rectified_left: Optional[numpy.ndarray] = None, rectified_right: Optional[numpy.ndarray] = None, disparity: Optional[numpy.ndarray] = None, depth: Optional[numpy.ndarray] = None, point_cloud: Optional[numpy.ndarray] = None, roi: Optional[tuple[float, float, float, float]] = None, right_shift_px: int = 0, is_snapshot: bool = False, eye: str = 'left', intrinsics: Optional[depz_camera_sdk.Intrinsics] = None, calibration: Optional[depz_camera_sdk.Calibration] = None, view: Optional[depz_camera_sdk.ViewGeometry] = None) -> None
```

One processed stereo frame — what `pipeline.get()` returns.

All array fields are optional and may be None when their stream has
been disabled via `set_stream_enabled`. Shapes/dtypes are documented
on each field.

#### FramePacket.rectified_eye *(property)*

The rectified picture :attr:`depth` and :attr:`point_cloud` line
up with — the one to show next to them: :attr:`rectified_right`
when :attr:`eye` is ``"right"``, else :attr:`rectified_left`.

#### FramePacket.point_time_ns

```python
point_time_ns(self, x, y, eye: str = 'left', *, picture: str) -> depz_camera_sdk.PointTime
```

When the point ``(x, y)`` of a picture of this packet was exposed
(:class:`~depz_camera_sdk.PointTime`: start, middle and end on the host clock, ns). A
DEPZ camera has a rolling shutter: every row of its sensor has its own time, and after the
turn of the eyes and the rectification a pixel's row in the picture is not its row in
the sensor. Everything that lies between is taken from the packet.

``x``, ``y``: pixels of the picture you hold, numbers or arrays (pixel centres at whole
numbers, fractions allowed). ``picture`` says which one, and has no default: the same pixel
has another time in each.

- ``"rectified"``: :attr:`rectified_left` / :attr:`rectified_right`, by ``eye``;
- ``"raw"``: :attr:`left` / :attr:`right`, by ``eye``;
- ``"depth"``: :attr:`disparity`, :attr:`depth` and the grid of :attr:`point_cloud`. In the eye
  they are in (:attr:`eye`) the same as ``"rectified"``; ``eye="right"`` is when the right eye
  saw that same point (at ``x - disparity``; needs :attr:`disparity`, else :class:`DepzError`
  ``invalid_state``).

The streams of the pictures need not be on. A point without a time has ``valid`` False and the
others keep theirs: outside the picture or NaN, outside the lens circle, a rectified pixel
that shows nothing of the eye. ``invalid_argument``: shapes that do not go together, an
unknown eye or picture. ``unavailable``: a frame without :attr:`timing`.

#### FramePacket.point_time_offsets_ns

```python
point_time_offsets_ns(self, eye: str = 'left', *, picture: str) -> numpy.ndarray
```

How long after ``timing.exposure_start_ns`` the exposure of each pixel of a picture starts
(``picture`` as in :meth:`point_time_ns`): float32 nanoseconds, ``H x W`` of that picture;
NaN where there is no time. Offsets, not times: for times add them as
``timing.exposure_start_ns + offsets.astype(numpy.float64)`` (float32 cannot hold a time of the
host clock), or ask :meth:`point_time_ns`. The middle of a pixel's exposure is
``timing.exposure_ns / 2`` after its start.

They do not depend on the exposure, and stay the same array while the rectification and
the camera mode do (read-only, shared by the packets: copy it to write into it); only the
other eye of ``"depth"`` is made anew for each frame.

### PipelineMetrics

```python
class PipelineMetrics(camera_fps: float, inference_fps: float, camera_drops: int, output_drops: int, camera_drops_per_s: float, output_drops_per_s: float, decode_p50_us: int, rectify_p50_us: int, inference_p50_us: int, inference_p95_us: int, postprocess_p50_us: int, worker_loop_p50_us: int, worker_loop_p95_us: int, inference_in_flight: int) -> None
```

Snapshot of pipeline performance — produced by `pipeline.metrics`.

### RecordingStatus

```python
class RecordingStatus(is_recording: bool, path: Optional[str], frames_written: int, bytes_written: int, dropped: int, duration_s: float, is_paused: bool = False, width: int = 0, height: int = 0, capture_mode: str = '', error: Optional[str] = None) -> None
```

What :meth:`Recording.status` tells: the recording that runs now, or that none does.

### RecordingResult

```python
class RecordingResult(path: str, frames: int, bytes: int, duration_s: float, dropped: int, width: int = 0, height: int = 0, capture_mode: str = '', error: Optional[str] = None) -> None
```

What :meth:`Recording.stop` returns: the finished file.

### Recalibration

```python
class Recalibration(pipeline: depz_camera_sdk.Pipeline, config: depz_camera_sdk.RecalibrationConfig) -> None
```

Online recalibration of a stereo pipeline (``pipeline.recalibration``).

Its settings are one :class:`RecalibrationConfig` (:attr:`config`,
:meth:`configure`); :meth:`status` and :meth:`history` /
:meth:`samples` say what it does; :meth:`trigger`,
:meth:`reset_correction` and :meth:`set_reference_distance` act.

#### Recalibration.config *(property)*

The settings in force.

#### Recalibration.configure

```python
configure(self, config: depz_camera_sdk.RecalibrationConfig) -> None
```

Put new settings in force; they take effect at the next
measurement. Change one field with ``dataclasses.replace``::

    r.configure(replace(r.config, mode=RecalibrationMode.MANUAL))

After a change of the mode to ``manual`` or ``continuous`` on a
running stream that measurement comes 3 seconds after the change,
whatever the mode before was waiting for (``off`` measures every 10
or 30 seconds): the camera's automatic exposure and white balance
settle first. A fresh acquisition phase starts with it. A
:meth:`trigger` in those seconds measures at once.

Switching ``persist`` on stores the correction already in force too;
leaving ``off`` stores a web copy put in force while off.

#### Recalibration.status

```python
status(self) -> depz_camera_sdk.RecalibrationStatus
```

Current state — cheap, callable from any thread.

#### Recalibration.history

```python
history(self, since: float = 0.0) -> list[depz_camera_sdk.RecalibrationEvent]
```

This run's calibration changes at or after wall-clock time
``since``, oldest first (:class:`RecalibrationEvent`). A run is one
pipeline: the history is kept in memory only (the last 200).

#### Recalibration.samples

```python
samples(self, since: float = 0.0) -> list[depz_camera_sdk.pipeline.RecalibrationSample]
```

This run's measurements at or after wall-clock time ``since``,
oldest first (:class:`RecalibrationSample`; the last 1200, only
those with an estimate).

#### Recalibration.trigger

```python
trigger(self, *, wait: bool = False, timeout: float = 10.0) -> Optional[depz_camera_sdk.RecalibrationEvent]
```

Recalibrate now: measure a short burst of stereo pairs and apply
any significant correction, whatever the mode. A term whose
auto-correction is off (``auto_<term>``) keeps its value here too:
switching ``auto_yaw`` off keeps a depth scale set from a known
distance through every recalibration.

``wait=False`` returns at once (watch :meth:`status`). ``wait=True``
blocks up to ``timeout`` seconds and returns the applied
:class:`RecalibrationEvent`, or ``None`` when no correction was
needed or the scene gave too few matched points.

#### Recalibration.reset_correction

```python
reset_correction(self, *, timeout: float = 10.0) -> Optional[depz_camera_sdk.RecalibrationEvent]
```

Reset the correction: back to the factory calibration, in force
at once, and stored as "no correction" in the camera (and its web
copy, when that is on) in every mode and whatever ``persist`` says -
an explicit reset is never left for the old correction to come back
from at the next start. The mode stays: ``continuous`` starts over
from the factory calibration (a fresh acquisition) and will correct
again; ``manual`` and ``off`` stay on it.

A recording has no stored correction to reset: ``DepzError``
``unavailable`` (``details["source"] == "recording"``).

#### Recalibration.set_reference_distance

```python
set_reference_distance(self, true_m: float, measured_m: float, *, timeout: float = 10.0) -> Optional[depz_camera_sdk.RecalibrationEvent]
```

Fix the depth scale from one known distance: a point the camera
reports at ``measured_m`` metres really is ``true_m`` metres away.

This sets the yaw between the eyes (toe-in), the part of the
extrinsics that moves the depth scale and that row alignment barely
shows. Measure near the image centre, on a far target (2–5 m): the
same tape-measure error matters less there. To keep the tracker from
changing the yaw afterwards, switch ``auto_yaw`` off (the viewer
offers it).

The correction it makes is stored at once. A patch of the tracker's
own that is still being checked (``status().storage`` "verifying")
is taken back first: only its yaw, which the distance was measured
with, carries over; the other terms return to the verified ones.

The target must be near the centre of the FULL frame: a yaw changes
the disparity by yaw·f·(1 + x²) at horizontal position x (in focal
lengths), so a target at the edge of a 64° lens is over-corrected by
up to 39 %. With a region of interest off-centre, aim at the frame
centre, not the region's.

### RecalibrationConfig

```python
class RecalibrationConfig(mode: depz_camera_sdk.RecalibrationMode = <RecalibrationMode.CONTINUOUS: 'continuous'>, profile: depz_camera_sdk.RecalibrationProfile = <factory>, persist: bool = True, web_copy: bool = True, auto_pitch: bool = True, auto_roll: bool = True, auto_yaw: bool = True, auto_ty: bool = True) -> None
```

Settings of recalibration: ``PipelineConfig(recalibration=...)`` at
construction, :meth:`Recalibration.configure` while it runs,
:attr:`Recalibration.config` to read them.

The defaults are what a live camera runs with when nothing is said:
measure and correct by itself, store every correction in the camera
with a copy on the web, all four terms.

#### RecalibrationConfig.held_terms *(property)*

The terms recalibration may not change (``auto_<term>`` off).

#### RecalibrationConfig.to_dict

```python
to_dict(self) -> dict
```

JSON-safe dict of the fields.

#### RecalibrationConfig.from_dict *(classmethod)*

```python
from_dict(cls, d: dict) -> depz_camera_sdk.RecalibrationConfig
```

From :meth:`to_dict`'s form; missing fields take their defaults,
an unknown one is refused (``DepzError`` ``invalid_argument``).

### RecalibrationMode

```python
class RecalibrationMode(*values)
```

What recalibration does while the pipeline runs.

### RecalibrationProfile

```python
class RecalibrationProfile(*values)
```

How much work recalibration does.

### RecalibrationStatus

```python
class RecalibrationStatus(available: bool, code: Optional[depz_camera_sdk.pipeline.RecalibrationUnavailable], mode: depz_camera_sdk.RecalibrationMode, profile: depz_camera_sdk.RecalibrationProfile, state: depz_camera_sdk.pipeline.RecalibrationState, shape_grade: depz_camera_sdk.pipeline.RecalibrationGrade, reason: Optional[depz_camera_sdk.pipeline.RecalibrationReason], row_misalignment_px: Optional[float], row_uncertainty_px: Optional[float], distance: depz_camera_sdk.pipeline.RecalibrationDistance, distance_shift_px: Optional[float], distance_uncertainty_px: Optional[float], distance_error_per_m: Optional[float], points: int, coverage: float, vertical_px: float, roll_deg: float, offset_px: float, correction: depz_camera_sdk.Correction, measurements: int, corrections_applied: int, busy: bool, measure_ms: float, interval_s: float, last_event: Optional[depz_camera_sdk.RecalibrationEvent] = None, error: Optional[str] = None, unverified_terms: dict = <factory>, storage: str = 'none') -> None
```

Snapshot of recalibration: how well the two eyes are aligned right
now and what the tracker is doing about it. Returned by
``pipeline.recalibration.status()``. Every field is a number or a code;
a program (or the viewer) words them.

#### RecalibrationStatus.to_dict

```python
to_dict(self) -> dict
```

JSON-safe dict of the fields (``last_event`` and ``correction``
nested, codes as strings).

### RecalibrationEvent

```python
class RecalibrationEvent(time: float, kind: str, before_px: Optional[float], after_px: Optional[float], vertical_px: float, roll_deg: float, offset_px: float, correction: depz_camera_sdk.Correction = <factory>) -> None
```

One change that recalibration made to the calibration.

#### RecalibrationEvent.to_dict

```python
to_dict(self) -> dict
```

JSON-safe dict of the fields (``correction`` as its dict).

### Correction

```python
class Correction(pitch: float = 0.0, roll: float = 0.0, yaw: float = 0.0, ty: float = 0.0) -> None
```

A correction of the factory extrinsics: how the right eye turned and
moved against the left since the camera was calibrated. Absolute
against the base calibration, independent of image size; all zero is
the base calibration itself. Extrinsics only — the intrinsics are never
changed.

``pitch`` — a turn about the horizontal axis (one eye looks up),
``roll`` — about the optical axis, ``yaw`` — about the vertical axis
(toe-in or toe-out: it moves the depth scale), radians; ``ty`` — the
eye moved up or down: the baseline turned about the optical axis by this
angle, radians (1 mm on a 100 mm baseline is 0.01).

#### Correction.as_array

```python
as_array(self) -> numpy.ndarray
```

The terms in the order of ``pitch, roll, yaw, ty``.

#### Correction.from_array *(classmethod)*

```python
from_array(cls, a) -> depz_camera_sdk.Correction
```

From the four terms in the order of :meth:`as_array`.

#### Correction.to_dict

```python
to_dict(self) -> dict
```

``{"pitch", "roll", "yaw", "ty"}`` — radians, plain floats.

#### Correction.from_dict *(classmethod)*

```python
from_dict(cls, d: dict) -> depz_camera_sdk.Correction
```

Missing terms are zero; anything else in ``d`` is ignored.

#### Correction.is_finite

```python
is_finite(self) -> bool
```

All four terms are finite numbers.

#### Correction.vertical *(property)*

Row offset at the image centre, / focal length.

#### Correction.offset *(property)*

Disparity offset at the image centre, / focal length — what moves
the depth scale.

### ControlSet

```python
class ControlSet(pipeline: depz_camera_sdk.Pipeline, scope: str) -> None
```

The controls of one scope of a pipeline (:meth:`Pipeline.controls`):

- ``"pipeline"`` — the pipeline's own (``photo_mode``,
  ``output_drop_policy``, ``replay_calibration_mode``);
- ``"stage:<name>"`` — a stage's own (the depth stage's
  ``disparity_offset_px``, ``mono_eye``);
- ``"inference"`` — the depth model's (a classical matcher's block size,
  a network's left-right check, …);
- ``"calibration"`` — the rectification's (``rectify_alpha``,
  ``canvas_fit_mode``, …);
- ``"view"`` — the view window's of a wide-angle camera (where it looks,
  its field of view, …);
- ``"filter:<slug>"`` — one filter's (:attr:`PipelineInfo.filters`);
- ``"camera"`` — the camera's own (exposure, gain, …): written to the
  device directly; a recording has its recorded values and no writes.

:meth:`list` describes them with their current values
(:class:`~depz_camera_sdk.Control`, ``value`` filled in). :meth:`set`
coerces a value to the control (clamped to its range, snapped to its
step) and returns what was applied; an unknown name raises
``DepzError`` ``not_found``, a value of the wrong kind ``invalid_argument``. A change of a
running pipeline is applied between frames.

#### ControlSet.scope *(property)*

The scope this set belongs to.

#### ControlSet.list

```python
list(self) -> list[depz_camera_sdk.Control]
```

Every control of the scope, its current value in ``value``. For
the camera: the live values (a recording: the values recorded at
the frame played last); a control the device could not read has
``value`` ``None``.

#### ControlSet.get

```python
get(self, name: str) -> Any
```

The current value of one control (``DepzError`` ``not_found`` for an unknown
name). For the camera: the value read from the device, ``None``
when it cannot be read or the camera has no such control.

#### ControlSet.set

```python
set(self, name: str, value: Any) -> Any
```

Change one control; returns the value applied (after coercion).
For the camera: written to the device at once; returns the value
read back (``None`` when it cannot be read back); ``DepzError``
``unavailable`` when the camera refuses it or the source has no
writable controls (a recording); ``invalid_argument`` (``details``
``{"name", "reason": "storage_control"}``) for the controls that hold
the stored calibration correction (``pan_absolute``, ``tilt_absolute``,
``focus_absolute``, ``zoom_absolute``): read-only here, the
recalibration's correction store writes them.

#### ControlSet.set_many

```python
set_many(self, values: Mapping[str, Any]) -> list[str]
```

Change several controls. Returns the names not applied (unknown,
refused, a bad value: each is logged), ``[]`` when all were.

The model's, the rectification's and a filter's are applied in one
step of a running pipeline, in the order given (one wait, not one
per control). For the camera the order is the one a camera needs:
the automatic switches first (a control gated by one is not
writable while it is on), then the rest in the camera's own order,
unknown names last; a control that already reads the value asked
for is not written again, unless its switch is changed here too (what
the automatic had set by then may be another value). With
``exposure_ms``, ``exposure`` is ignored: the same setting twice.

#### ControlSet.reset

```python
reset(self) -> list[str]
```

Every control of the scope back to its default. Returns the
names not applied (``[]``: all were). For the camera (UVC cameras
keep their settings across a replug): the automatic switches off
first, so what they gate is writable, then every other control to
its default, then the switches to theirs.

### Intrinsics

```python
class Intrinsics(fx: float, fy: float, cx: float, cy: float) -> None
```

The pinhole intrinsics of the images a pipeline delivers
(:attr:`FramePacket.rectified_left` / ``rectified_right``, and the
disparity, depth and point cloud on the same grid), in their pixels: a
point ``(X, Y, Z)`` of :attr:`FramePacket.point_cloud` is at column
``fx * X / Z + cx``, row ``fy * Y / Z + cy``. The padding and the region
of the canvas are already taken into account. All NaN for a wide-angle
camera's view window (fisheye, EUCM, splined; :attr:`FramePacket.view`
maps its pixels). In C the four fields are flattened into ``depz_frame_info_t``
(``intrinsics_fx`` ...) and ``depz_pipeline_info_t``
(``canvas_intrinsics_fx`` ...).

### RecalibrationState

```python
class RecalibrationState(*values)
```

One word for what recalibration is doing (:attr:`RecalibrationStatus.state`).

### RecalibrationGrade

```python
class RecalibrationGrade(*values)
```

How well the rows of the two eyes meet under the calibration in use,
against what the active depth model tolerates
(:attr:`RecalibrationStatus.shape_grade`).

### RecalibrationDistance

```python
class RecalibrationDistance(*values)
```

What is known of the depth scale - of the distances the depth is in
(:attr:`RecalibrationStatus.distance`). A stereo pair shows its rows
plainly and its depth scale hardly at all, so this is no grade: it
says what the scale rests on.

### RecalibrationReason

```python
class RecalibrationReason(*values)
```

What the tracker decided at the last measurement
(:attr:`RecalibrationStatus.reason`; contracts/recalibration/status.json).

### RecalibrationUnavailable

```python
class RecalibrationUnavailable(*values)
```

Why recalibration is unavailable (:attr:`RecalibrationStatus.code`).

### RecalibrationSample

```python
class RecalibrationSample(time: float, row_misalignment_px: float, row_uncertainty_px: float, shape_grade: depz_camera_sdk.pipeline.RecalibrationGrade, distance_shift_px: Optional[float], points: int, coverage: float) -> None
```

One measurement of the alignment (:meth:`Recalibration.samples`).

#### RecalibrationSample.to_dict

```python
to_dict(self) -> dict
```

JSON-safe dict of the fields.

## Sources

### CameraSource

```python
class CameraSource(camera_info: depz_camera_sdk.CameraInfo, mode: Optional[depz_camera_sdk.CaptureMode] = None, initial_controls: Optional[dict[str, float]] = None, output_eye: Optional[tuple[int, int]] = None, exposure_poll_s: float = 1.0) -> None
```

Live camera capture. Constructor parameters describe the desired
capture mode; `open()` actually grabs the device.

#### CameraSource.open

```python
open(self) -> depz_camera_sdk.SourceInfo
```

#### CameraSource.grab

```python
grab(self, timeout: Optional[float] = 1.0) -> Optional[depz_camera_sdk.RawFrame]
```

Pop the latest available frame (drops older ones).

Blocks up to `timeout` seconds for a frame to appear if buffer
empty. Returns None on timeout (camera momentarily silent).

Raises :class:`DepzError` (``capture_stopped``) once the capture thread has died (device
error, stream ended) and its last frame has been handed out —
the camera will not produce another frame until it is reopened,
and a silent ``None`` forever would look like a healthy but idle
pipeline.

During a :meth:`Pipeline.reset_camera_source` reopen gap the
source is transiently closed — grab() returns ``None`` then, so
the pipeline worker rides through the reset. A never-opened
source raises — that's a caller bug, not a transient state.

A stream whose first frames come without a JPEG header (the camera
sends such a one now and then, for as long as it runs) is stopped
and started again here, up to three times in a
row: this call then takes as long as the open. An open that fails raises.

#### CameraSource.close

```python
close(self) -> None
```

#### CameraSource.frame_records_active *(property)*

Whether this stream's exposures come from the camera's own record
of each frame (a DEPZ Odin with the firmware feature frame-info, on
Linux) - while the thread that reads them runs; a Varius that writes
them into its MJPG pictures: when the last picture had one.

#### CameraSource.camera_info *(property)*

The resolved camera identity bound to this source. Always
non-None: :meth:`__init__` rejects raw paths so this is
guaranteed to carry path + sku + spec + calibration. Read by
:meth:`Pipeline.start_recording` to embed the camera-info
payload as an MKV attachment without the caller having to
plumb anything separately.

#### CameraSource.mode *(property)*

#### CameraSource.mode_slug *(property)*

Round-trip identifier for the capture mode (see
:attr:`CaptureMode.slug`). Live source returns its bound mode's
slug; recorder embeds it as a Matroska tag so replay can pick
the same :class:`CaptureMode` from the matched
:class:`CameraSpec`.

#### CameraSource.fourcc *(property)*

The bytes of the frames: while open what the system delivers (macOS: ``NV12``
for a camera's MJPEG), else the mode's.

#### CameraSource.is_live *(property)*

#### CameraSource.is_seekable *(property)*

#### CameraSource.is_pausable *(property)*

True iff `pause()` / `resume()` are meaningful for this source.
Live cameras hardware-pace and can't be paused without dropping
frames; only replay sources implement pause.

#### CameraSource.is_paused *(property)*

Current pause state. Always False for non-pausable sources.

#### CameraSource.at_eof *(property)*

True once a bounded source has delivered its last frame and
will produce no more until it is repositioned (seek / step /
re-open). ``grab()`` returning ``None`` is ambiguous on its own —
it also means "paused" or "nothing yet" — so the pipeline reads
this flag to tell a finished replay from a slow one. Live sources
and looping replays never reach EOF: always False.

#### CameraSource.is_mono *(property)*

True when the source delivers a single-eye frame (no SBS
split). Live cameras read this from the active
:class:`CaptureMode`; replay sources read it from the embedded
calibration's :attr:`Calibration.is_stereo` (inverted). Default
False keeps existing stereo sources unaffected.

#### CameraSource.capture_size *(property)*

``(width, height)`` the device actually streams — the size of
every :attr:`RawFrame.payload`, and therefore of a recording.
With ``output_eye`` the delivered frames (and the
:class:`SourceInfo` from :meth:`open`) are smaller. ``None``
until the source has been opened.

#### CameraSource.base_calibration *(property)*

Bound calibration — same object as
:attr:`camera_info.base_calibration`. Live cameras have no
playback timeline so :attr:`active_calibration` returns the
same instance.

#### CameraSource.active_calibration *(property)*

Same as :attr:`base_calibration` for live sources — no
replay timeline, no history catch-up.

#### CameraSource.t0_monotonic_ns *(property)*

CLOCK_MONOTONIC anchor of the first emitted frame, or None
until the pump has produced its first packet. Once set, stays
constant for the lifetime of the source. `pts_us=0` corresponds
to this anchor.

#### CameraSource.t0_utc_ns *(property)*

UTC (Unix epoch ns) of ``pts_us = 0``: on Linux exact to the host's
wall clock (the kernel's frame time is on CLOCK_MONOTONIC, whose
offset to UTC the source takes); on Windows and macOS the first
frame's arrival (the capture library's clock cannot be read).
``None`` until the first frame. Taken again at the first frame after
each :meth:`open` (``pts_us`` goes on across a reopen): it stays the
UTC of ``pts_us = 0``, with the UTC offset of the current stream.

#### CameraSource.stats

```python
stats(self) -> depz_camera_sdk.SourceStats
```

The capture's counters now (:class:`SourceStats`): frames read
from the device since the source was created, frames lost in the
current stream (gaps in the driver's frame sequence; a frame without
a camera-clock record counts a gap in the kernel's frame times only
by the period the camera clock measured, never by the mode's nominal
one; Linux only; and, on every system, a JPEG that came with a part
missing: seen before anyone gets the frame, or when it is
decoded), packets without a timestamp (skipped), pictures left out at
the current stream's start.

#### CameraSource.add_fanout

```python
add_fanout(self, cb: Callable[[depz_camera_sdk.RawFrame], NoneType]) -> bool
```

Register a callback for every frame at full source rate, run on
the pump thread before drop-to-latest (it must be cheap, typically
``queue.put_nowait``). Returns whether the pump will really call
it; when not, the recorder takes its frames from the pipeline
worker instead.

#### CameraSource.remove_fanout

```python
remove_fanout(self, cb: Callable[[depz_camera_sdk.RawFrame], NoneType]) -> None
```

#### CameraSource.get_pump_stats

```python
get_pump_stats(self) -> tuple[int, int]
```

(frames grabbed, frames dropped) since the last call; both reset
on read. Without a running pump, (1, 0) per call so the pipeline's
metrics still tick.

#### CameraSource.decode_to_bgr

```python
decode_to_bgr(self, raw: depz_camera_sdk.RawFrame) -> Optional[numpy.ndarray]
```

Decode wire bytes to BGR, then resize to the delivered size
when an ``output_eye`` target is set, then turn each eye by
:attr:`eye_rotations_deg` (from its half: :attr:`eyes_swapped`). Overrides the base impl
because a raw (YUYV / NV12) reshape must use the CAPTURED dims (``_info`` may
already report the scaled size).

#### CameraSource.decode_to_gray

```python
decode_to_gray(self, raw: depz_camera_sdk.RawFrame, reduce: int = 1) -> Optional[numpy.ndarray]
```

Grayscale frame at the CAPTURED size divided by ``reduce`` —
never the ``output_eye`` size. See :meth:`FrameSource.decode_to_gray`.

#### CameraSource.camera_controls *(property)*

The camera's control handle while the source is open (``get`` / ``set`` by
canonical name); ``None`` while it is not open or the system gave none.

#### CameraSource.list_camera_controls

```python
list_camera_controls(self) -> list[depz_camera_sdk.Control]
```

Snapshot of every camera control on this device: the camera's
:attr:`CameraInfo.controls` (what controls exist, their type, range
or members, default, automatic switch; the exposures those of the
open mode) with ``value`` read from the device now (``None`` for
one that could not be read).

Returns ``[]`` when the source isn't open or gave no control
handle.

#### CameraSource.eye_rotations_deg *(property)*

The turn of the left and of the right eye (degrees, + =
counter-clockwise; 0, 90 or -90) every decode applies
(:func:`rotate_eyes`): not (0, 0) for a camera whose sensors are
mounted turned (a Varius V), whose calibration is for the turned
eyes. Taken from the camera model the serial names and the camera's
firmware number (a firmware can turn one sensor's picture itself),
at ``open()``; (0, 0) before.

#### CameraSource.eyes_swapped *(property)*

True when the camera sends its left eye in the right half of the
frame and its right eye in the left half (the Ultra Short Varius V):
every decode puts them back, left eye left (:func:`rotate_eyes`).
Taken from the camera model the serial names, at ``open()``; False
before.

#### CameraSource.recorded_camera_controls *(property)*

The camera controls a recording holds at the current frame
(its ``camera_controls`` track: ``{name: value}``). ``{}`` for a
live camera and for sources that are no recording.

#### CameraSource.recorded_pipeline *(property)*

The pipeline settings a recording holds at the current frame
(its ``pipeline`` track: ``mono_eye``). ``{}`` for a live camera and
for sources that are no recording.

#### CameraSource.duration_us *(property)*

Total duration in microseconds, or None for unbounded (live) sources.

#### CameraSource.seek_relative_us

```python
seek_relative_us(self, pts_us: int) -> None
```

Seek to a stream-relative microsecond offset. Default raises.

#### CameraSource.pause

```python
pause(self) -> None
```

Pause the source — `grab()` blocks until `resume()`. Default
raises so live-camera consumers fail fast.

#### CameraSource.resume

```python
resume(self) -> None
```

Inverse of `pause()`. Default raises.

### MkvSource

```python
class MkvSource(path: str | pathlib.Path, replay_mode: str = 'realtime', loop: bool = False, build_frame_index: bool = True, pace_playback: bool = True) -> None
```

Replay an SDK-recorded MKV as a `FrameSource`.

A DEPZ recording of schema 6 (``contracts/recording/FORMAT.md``; an
older one is refused with ``DepzError`` ``recording_needs_migration`` or
``recording_unsupported``). On ``open()`` it reads the camera record
(``camera.json``) and the tracks, then paces frames per ``replay_mode``
(``"realtime"`` = wall-clock pump thread + drop-to-latest;
``"every_frame"`` = synchronous, blocks on the consumer). Exposes
pause / resume, PTS seek, and exact single-step (when
``build_frame_index=True``). ``active_calibration`` advances during
playback as recorded online-recal patches apply.

#### MkvSource.open

```python
open(self) -> depz_camera_sdk.SourceInfo
```

#### MkvSource.grab

```python
grab(self, timeout: Optional[float] = 1.0) -> Optional[depz_camera_sdk.RawFrame]
```

#### MkvSource.close

```python
close(self) -> None
```

#### MkvSource.is_live *(property)*

#### MkvSource.is_seekable *(property)*

#### MkvSource.is_pausable *(property)*

#### MkvSource.at_eof *(property)*

True once a recording that does not loop has delivered its last frame (no
grab needed: the replay's own state); False again after a seek or a step.

#### MkvSource.is_paused *(property)*

#### MkvSource.frame_count *(property)*

Number of video frames in the recording — exact, from the
packet index built by :meth:`open`. 0 before ``open()`` and when
the source was created with ``build_frame_index=False``.

#### MkvSource.duration_us *(property)*

#### MkvSource.fps_measured *(property)*

Rate the file actually plays at, derived from the frame-pts
index. ``None`` when the index was not built.

#### MkvSource.fps_target *(property)*

The rate the recorded capture mode declares (its ``CAPTURE_MODE``
slug; 30 without one). Not the rate delivered (:attr:`fps_measured`);
playback does not use it.

#### MkvSource.base_calibration *(property)*

Calibration parsed once at :meth:`open` from the
recording's ``camera.json`` attachment — frozen for the
lifetime of this source.

#### MkvSource.active_calibration *(property)*

Calibration active at the most recently emitted frame's PTS.

Walks the ``calibration`` subtitle track for the latest
full-state entry with ``rel_us <= pts_us``. Each entry is a
complete cereal-shape calibration (not a delta) — random
access is O(N) walk + O(1) build, no replay-from-base needed.
Falls back to :attr:`base_calibration` when no entries precede
the current PTS.

Maintained inside :meth:`grab` / :meth:`seek_relative_us` /
the step methods — consumers read it after those calls.

#### MkvSource.pause

```python
pause(self) -> None
```

No frame until :meth:`resume` (a seek or a step lets one through); before
:meth:`open` or a pipeline's start too.

#### MkvSource.resume

```python
resume(self) -> None
```

#### MkvSource.seek_relative_us

```python
seek_relative_us(self, pts_us: int) -> None
```

To the frame at or before ``pts_us`` (from the recording's start); a paused
replay hands out that one frame.

#### MkvSource.step_one_forward

```python
step_one_forward(self) -> None
```

Advance to frame at ``_current_idx + 1``.

Looks up the next frame's pts in the eager frame index built
at open(), seeks libav to it. Exact: every packet in MJPG /
rawvideo is a keyframe, so libav's "seek to keyframe ≤ target"
lands precisely on that frame. No fps-jitter or pts arithmetic.

Caller must pause the source first; the bypass flag emits one
packet through the paused gate. No-op at end of file.

Raises if the source was opened with ``build_frame_index=False``.

#### MkvSource.step_one_backward

```python
step_one_backward(self) -> None
```

Move to frame at ``_current_idx - 1``. No-op at frame 0.

Raises if the source was opened with ``build_frame_index=False``.

#### MkvSource.is_mono *(property)*

One eye per frame: the recorded capture mode is a one-eye mode
(its slug without ``/stereo``: a mono camera, or a single-eye mode
of a stereo camera, whose calibration has two eyes); without the
tag, the calibration's (one camera).

#### MkvSource.replay_mode *(property)*

``"realtime"`` or ``"every_frame"`` — fixed at construction.

#### MkvSource.loop *(property)*

Whether playback rewinds to the first frame at end-of-file
instead of stopping there. May be switched while playing; it is
read each time the end is reached.

#### MkvSource.clock_domain *(property)*

The clock the recording's times are on (its ``CLOCK_DOMAIN`` tag, known at
:meth:`open`; ``"unknown"`` before).

#### MkvSource.embedded_camera_info *(property)*

A copy of the recording's camera record (``camera.json``: the
serial, the name, the firmware, the calibration's number, scheme,
crc and source, ``base_calibration``, ``stored_correction``), or
``None`` when the file carries none.

#### MkvSource.recording_tracks

```python
recording_tracks(self) -> dict[str, list[tuple[int, dict]]]
```

Every track of the recording as read at :meth:`open`
(``contracts/recording/FORMAT.md`` section 4): ``{title: [(pts_us,
packet), ...]}`` in time order - the calibration's causes and
corrections, the recalibration's state, the camera controls, the
pipeline settings, the frame timing, the counters, the pauses. For
analysis; a replay applies them by itself. ``{}`` before ``open()``.

#### MkvSource.fourcc *(property)*

Wire format of the recorded video stream. Cached from codec
metadata at open(); ``"MJPG"`` before open() (matches the ABC
default).

#### MkvSource.capture_size *(property)*

``(width, height)`` of the recorded frames when they differ
from the delivered ones (a camera with turned sensors: the file
holds them unturned), else ``None``.

#### MkvSource.mode_slug *(property)*

Capture-mode slug recorded by the producer (read from the
``CAPTURE_MODE`` Matroska tag). ``None`` for older
recordings that don't carry the tag.

#### MkvSource.t0_monotonic_ns *(property)*

#### MkvSource.t0_utc_ns *(property)*

#### MkvSource.recorded_camera_controls *(property)*

The camera controls recorded at the current frame (advanced
with every grab, step and seek); ``{}`` before the first packet.

#### MkvSource.recorded_pipeline *(property)*

The pipeline settings recorded at the current frame
(``mono_eye``); ``{}`` before the first packet.

#### MkvSource.list_camera_controls

```python
list_camera_controls(self) -> list[depz_camera_sdk.Control]
```

Replay-time camera-control snapshot — exactly the same shape
:class:`CameraSource.list_camera_controls` returns for live
cameras, so consumer UIs (web-viewer's camera panel) get live-
updating values during playback without special-casing replay.

Built from the matched :class:`CameraSpec`'s control literals
plus the ``camera_controls`` packet in force (advanced per frame), and, where the camera
ran on the SDK's automatic exposure, its settings as they were recorded. Empty list
when no SKU / spec match (recordings from cameras the SDK
doesn't know).

#### MkvSource.add_fanout

```python
add_fanout(self, cb: Callable[[depz_camera_sdk.RawFrame], NoneType]) -> bool
```

Register a callback for every frame at full source rate, run on
the pump thread before drop-to-latest (it must be cheap, typically
``queue.put_nowait``). Returns whether the pump will really call
it; when not, the recorder takes its frames from the pipeline
worker instead.

#### MkvSource.remove_fanout

```python
remove_fanout(self, cb: Callable[[depz_camera_sdk.RawFrame], NoneType]) -> None
```

#### MkvSource.get_pump_stats

```python
get_pump_stats(self) -> tuple[int, int]
```

(frames grabbed, frames dropped) since the last call; both reset
on read. Without a running pump, (1, 0) per call so the pipeline's
metrics still tick.

#### MkvSource.eye_rotations_deg *(property)*

The turn of the left and of the right eye (degrees, + =
counter-clockwise; 0, 90 or -90) every decode applies
(:func:`rotate_eyes`): not (0, 0) for a camera whose sensors are
mounted turned (a Varius V), whose calibration is for the turned
eyes. Taken from the camera model the serial names and the camera's
firmware number (a firmware can turn one sensor's picture itself),
at ``open()``; (0, 0) before.

#### MkvSource.eyes_swapped *(property)*

True when the camera sends its left eye in the right half of the
frame and its right eye in the left half (the Ultra Short Varius V):
every decode puts them back, left eye left (:func:`rotate_eyes`).
Taken from the camera model the serial names, at ``open()``; False
before.

#### MkvSource.decode_to_bgr

```python
decode_to_bgr(self, raw: depz_camera_sdk.RawFrame) -> Optional[numpy.ndarray]
```

Decode the wire bytes into a BGR HxWx3 uint8 array.

Default implementation handles MJPG (the library's decode reads the size
from the JPEG header), YUYV and NV12 (raw layouts — frame size taken
from the ``_info`` attribute the source sets in ``open()``).
Sources with other byte layouts, or whose payload size differs
from the size they report, override.

With turned sensors (:attr:`eye_rotations_deg`) each eye comes
turned.

Returns None when the frame cannot be decoded — corrupt JPEG,
truncated raw payload — and the caller skips it.

#### MkvSource.decode_to_gray

```python
decode_to_gray(self, raw: depz_camera_sdk.RawFrame, reduce: int = 1) -> Optional[numpy.ndarray]
```

Decode the wire bytes into a grayscale HxW uint8 array at the
CAPTURE size divided by ``reduce`` (1, 2, 4 or 8) — the frame as the
camera sent it, not the delivered size ``decode_to_bgr`` may have
scaled it to. Both eyes side by side for a stereo source, each
put upright (:attr:`eye_rotations_deg`, :attr:`eyes_swapped`).

A reduced image is the box average of the full one, so a pixel
centre maps back as ``x_full = reduce * x + (reduce - 1) / 2``.

Safe to call from any thread: it reads only the payload and the
geometry fixed at ``open()``. Returns None when the frame cannot be
decoded.

#### MkvSource.camera_controls *(property)*

Camera-control handle (CameraControls). None for replay/mock.

#### MkvSource.stats

```python
stats(self) -> depz_camera_sdk.SourceStats
```

The source's counters now (:class:`SourceStats`: frames captured,
lost, packets without a time). All zero by default: a recording or a
mock counts nothing.

#### MkvSource.mode *(property)*

CaptureMode the source was configured with. None when irrelevant.

### FrameSource

```python
class FrameSource()
```

Frame source — yields raw frames (SBS-stereo or single-eye-mono)
one at a time. Two concrete impls: :class:`CameraSource` (live UVC),
:class:`MkvSource` (recording replay).

Lifecycle: ``open()`` once → ``grab()`` until None (EOF) →
``close()``. Sources are NOT thread-safe; the pipeline owns and
uses them from the worker thread only (CameraSource's internal
pump thread is an implementation detail; consumers see the
single-threaded surface).

#### FrameSource.open

```python
open(self) -> depz_camera_sdk.SourceInfo
```

Open underlying device or file. Returns geometry/identity.
Raises on failure.

#### FrameSource.grab

```python
grab(self, timeout: float = 1.0) -> Optional[depz_camera_sdk.RawFrame]
```

Return the next frame, waiting up to ``timeout`` seconds.

``None`` means "nothing right now": the timeout elapsed, the
source is paused, or a bounded source reached its end (check
:attr:`at_eof` to tell that case apart). A source that can no
longer produce frames at all — a camera whose capture thread
died — raises instead of returning ``None`` forever.

#### FrameSource.close

```python
close(self) -> None
```

Release resources. Idempotent.

#### FrameSource.is_live *(property)*

#### FrameSource.is_seekable *(property)*

#### FrameSource.at_eof *(property)*

True once a bounded source has delivered its last frame and
will produce no more until it is repositioned (seek / step /
re-open). ``grab()`` returning ``None`` is ambiguous on its own —
it also means "paused" or "nothing yet" — so the pipeline reads
this flag to tell a finished replay from a slow one. Live sources
and looping replays never reach EOF: always False.

#### FrameSource.is_mono *(property)*

True when the source delivers a single-eye frame (no SBS
split). Live cameras read this from the active
:class:`CaptureMode`; replay sources read it from the embedded
calibration's :attr:`Calibration.is_stereo` (inverted). Default
False keeps existing stereo sources unaffected.

#### FrameSource.fourcc *(property)*

The fourcc of the `RawFrame.payload` layout: ``"MJPG"`` (a JPEG,
the default), ``"YUYV"`` or ``"NV12"`` (macOS hands a camera's MJPEG
over decoded, as NV12). Sources producing other byte layouts override.

#### FrameSource.eye_rotations_deg *(property)*

The turn of the left and of the right eye (degrees, + =
counter-clockwise; 0, 90 or -90) every decode applies
(:func:`rotate_eyes`): not (0, 0) for a camera whose sensors are
mounted turned (a Varius V), whose calibration is for the turned
eyes. Taken from the camera model the serial names and the camera's
firmware number (a firmware can turn one sensor's picture itself),
at ``open()``; (0, 0) before.

#### FrameSource.eyes_swapped *(property)*

True when the camera sends its left eye in the right half of the
frame and its right eye in the left half (the Ultra Short Varius V):
every decode puts them back, left eye left (:func:`rotate_eyes`).
Taken from the camera model the serial names, at ``open()``; False
before.

#### FrameSource.capture_size *(property)*

``(width, height)`` of the frames in :attr:`RawFrame.payload`
— what a recorder must declare for the stream — or ``None`` when
it is the same as the delivered size reported by ``open()``.
Differs only for sources that rescale after decoding
(:class:`CameraSource` with ``output_eye``) or turn the eyes
(:attr:`eye_rotations_deg`).

#### FrameSource.decode_to_bgr

```python
decode_to_bgr(self, raw: depz_camera_sdk.RawFrame) -> Optional[numpy.ndarray]
```

Decode the wire bytes into a BGR HxWx3 uint8 array.

Default implementation handles MJPG (the library's decode reads the size
from the JPEG header), YUYV and NV12 (raw layouts — frame size taken
from the ``_info`` attribute the source sets in ``open()``).
Sources with other byte layouts, or whose payload size differs
from the size they report, override.

With turned sensors (:attr:`eye_rotations_deg`) each eye comes
turned.

Returns None when the frame cannot be decoded — corrupt JPEG,
truncated raw payload — and the caller skips it.

#### FrameSource.decode_to_gray

```python
decode_to_gray(self, raw: depz_camera_sdk.RawFrame, reduce: int = 1) -> Optional[numpy.ndarray]
```

Decode the wire bytes into a grayscale HxW uint8 array at the
CAPTURE size divided by ``reduce`` (1, 2, 4 or 8) — the frame as the
camera sent it, not the delivered size ``decode_to_bgr`` may have
scaled it to. Both eyes side by side for a stereo source, each
put upright (:attr:`eye_rotations_deg`, :attr:`eyes_swapped`).

A reduced image is the box average of the full one, so a pixel
centre maps back as ``x_full = reduce * x + (reduce - 1) / 2``.

Safe to call from any thread: it reads only the payload and the
geometry fixed at ``open()``. Returns None when the frame cannot be
decoded.

#### FrameSource.recorded_camera_controls *(property)*

The camera controls a recording holds at the current frame
(its ``camera_controls`` track: ``{name: value}``). ``{}`` for a
live camera and for sources that are no recording.

#### FrameSource.recorded_pipeline *(property)*

The pipeline settings a recording holds at the current frame
(its ``pipeline`` track: ``mono_eye``). ``{}`` for a live camera and
for sources that are no recording.

#### FrameSource.camera_controls *(property)*

Camera-control handle (CameraControls). None for replay/mock.

#### FrameSource.list_camera_controls

```python
list_camera_controls(self) -> list[depz_camera_sdk.Control]
```

Snapshot of the camera controls available on this
source. Returns ``[]`` for sources that don't expose controls
(replay, mocks). Live cameras override.

Each :class:`~depz_camera_sdk.Control` carries a *snapshot* of its `value`
/ `min` / `max` / `step` at the moment of the call — these may
change over time (auto-exposure, manual writes). Re-call to
refresh.

Controls not actually available on the current platform are
omitted. The returned list is therefore "what you can really
use right now" — safe to drive a UI from directly.

#### FrameSource.stats

```python
stats(self) -> depz_camera_sdk.SourceStats
```

The source's counters now (:class:`SourceStats`: frames captured,
lost, packets without a time). All zero by default: a recording or a
mock counts nothing.

#### FrameSource.mode *(property)*

CaptureMode the source was configured with. None when irrelevant.

#### FrameSource.add_fanout

```python
add_fanout(self, cb: Callable[[depz_camera_sdk.RawFrame], NoneType]) -> bool
```

Register a callback invoked on every grabbed frame at full
source rate (BEFORE drop-to-latest). Used by the recorder.

Returns True when the source will really call ``cb`` — it has
its own capture thread. The default has none: it registers
nothing and returns False, and the recorder is fed by the
pipeline worker instead, one frame per consumed frame.

#### FrameSource.remove_fanout

```python
remove_fanout(self, cb: Callable[[depz_camera_sdk.RawFrame], NoneType]) -> None
```

Inverse of add_fanout. Default: no-op.

#### FrameSource.get_pump_stats

```python
get_pump_stats(self) -> tuple[int, int]
```

Return (frames_grabbed, frames_dropped) since last call.
For sources without an internal pump thread (replay, mocks),
returns (1, 0) per call so the pipeline metrics still tick.

Worker calls this once per consumed frame; counter resets on read.

#### FrameSource.base_calibration *(property)*

The calibration as loaded at :meth:`open` time — frozen for
the lifetime of this source. ``None`` if the source doesn't
ship one.

For :class:`CameraSource`: the calibration bound to the
:class:`CameraInfo` (read from the camera itself).
For :class:`MkvSource`: parsed once from the recording's
``camera.json`` attachment.

Pair with :attr:`active_calibration` for the in-effect-now one
(which differs only on replay sources that crossed an
online-recal history boundary).

#### FrameSource.active_calibration *(property)*

The calibration in effect at the source's *current*
playback position, or ``None`` if the source doesn't ship one.

For replay sources whose calibration was auto-tuned during
recording, this advances as the source crosses online-recal
history-entry boundaries (in :meth:`grab` /
:meth:`seek_relative_us`), so consumers always see what was
active at the most recently emitted frame's PTS. Without
history, equals :attr:`base_calibration`. For live cameras
also equals :attr:`base_calibration` (no playback timeline).

Stable identity: when the history epoch hasn't changed,
consecutive reads return the *same instance* — consumers can
cheap-detect "nothing changed" with an ``is`` compare instead
of a dict diff.

#### FrameSource.duration_us *(property)*

Total duration in microseconds, or None for unbounded (live) sources.

#### FrameSource.mode_slug *(property)*

Round-trip slug for the capture mode this source emits (see
:attr:`CaptureMode.slug`). Live cameras supply their bound
mode's slug; replay sources read it back from the
``CAPTURE_MODE`` Matroska tag. ``None`` when the source
doesn't model a discrete mode (mocks).

#### FrameSource.t0_monotonic_ns *(property)*

Anchor of ``RawFrame.pts_us`` on :attr:`SourceInfo.clock_domain`
(the capture library's clock: CLOCK_MONOTONIC on Linux only).
Live cameras set this on the first emitted frame; replay sources
set it eagerly from the recording's first packet timestamp.
``None`` until the source has produced its first frame. When a
frame was exposed, on a host clock: ``RawFrame.timing``.

#### FrameSource.t0_utc_ns *(property)*

UTC anchor for ``RawFrame.pts_us`` in nanoseconds. Replay
sources read this from the recording's metadata; a live camera
takes it at its first frame. ``None`` before.

#### FrameSource.seek_relative_us

```python
seek_relative_us(self, pts_us: int) -> None
```

Seek to a stream-relative microsecond offset. Default raises.

#### FrameSource.is_pausable *(property)*

True iff `pause()` / `resume()` are meaningful for this source.
Live cameras hardware-pace and can't be paused without dropping
frames; only replay sources implement pause.

#### FrameSource.is_paused *(property)*

Current pause state. Always False for non-pausable sources.

#### FrameSource.pause

```python
pause(self) -> None
```

Pause the source — `grab()` blocks until `resume()`. Default
raises so live-camera consumers fail fast.

#### FrameSource.resume

```python
resume(self) -> None
```

Inverse of `pause()`. Default raises.

### RawFrame

```python
class RawFrame(payload: bytes, pts_us: int, sequence: int, source_frame_idx: Optional[int] = None, timing: Optional[depz_camera_sdk.FrameTiming] = None, device_time: Optional[depz_camera_sdk.timing.uvc_meta.UvcFrameTime] = None, frame_record: Optional[depz_camera_sdk.sources.types.CameraFrameRecord] = None) -> None
```

Raw frame straight from a FrameSource — packet bytes + a single
timestamp.

``payload`` is the source's wire bytes — MJPEG packet for MJPG
captures, raw YUYV frame for YUYV captures. Suitable for either
decode (cv2.imdecode for MJPG) or fan-out to recorder (no
re-encode).

``pts_us`` is microseconds since stream start on the capture
library's clock (:attr:`SourceInfo.clock_domain`). Source-local —
integer math, no rounding. A live camera anchors at the frame time
the capture library gave its first frame (Linux: the kernel's V4L2
timestamp, CLOCK_MONOTONIC: when the driver handled the frame's first
packet, 0..4 ms late; Windows / macOS: DirectShow's / AVFoundation's
own frame time); replay anchors at the MKV stream start (== container
PTS, milliseconds).

Absolute time on that clock is ``source.t0_monotonic_ns + pts_us *
1000``; UTC ``source.t0_utc_ns + pts_us * 1000``. Neither says when
the frame was EXPOSED (tens of ms earlier, row by row): that is
:attr:`timing` (:class:`FrameTiming`), on a host clock a program can
read, with its uncertainty.

### FrameTiming

```python
class FrameTiming(exposure_start_ns: int, exposure_end_ns: int, exposure_ns: int, row_time_ns: int, timestamp_uncertainty_ns: int, exposure_uncertainty_ns: int, clock_domain: str, utc_offset_ns: Optional[int], time_source: str, rows: int = 0, gain: Optional[float] = None) -> None
```

When a frame was exposed, row by row, on the host clock.

A DEPZ camera has a rolling shutter: sensor row ``y`` (``y`` = 0 at the top of
the captured frame, before any turn of a Varius V's eyes) was exposed from
``exposure_start_ns + y * row_time_ns`` for ``exposure_ns``. :attr:`exposure_end_ns`
is the end of the last row's.

These rows are those of the CAPTURED frame (:attr:`rows` of them, per eye), not of a
picture you hold: that one may be scaled, turned or rectified. When a pixel of it was
exposed says :meth:`FramePacket.point_time_ns`.

Times are integer nanoseconds on the host clock :attr:`clock_domain`
(:func:`depz_camera_sdk.host_clock_ns` reads it now); UTC is
``t + utc_offset_ns``. How good they are says
:attr:`timestamp_uncertainty_ns` (when rows were read out) and
:attr:`exposure_uncertainty_ns` (how long they were exposed), honestly:
a camera clock read through the Linux metadata node gives tens of
microseconds, a frame timed by its arrival milliseconds.
The model and its constants: ``contracts/camera-timing/``.

#### FrameTiming.mid_exposure_ns *(property)*

The middle of the frame's exposure (middle row, middle of its
exposure): one number for those who need one.

#### FrameTiming.row_exposure_ns

```python
row_exposure_ns(self, row: int, rows: Optional[int] = None) -> tuple[int, int]
```

``(start, end)`` of the exposure of row ``row`` (host clock, ns) of the captured sensor rows;
for a point of a picture use ``FramePacket.point_time_ns(..., picture=...)``: a picture may be
turned or rectified, and its rows are then not these. With ``rows``: a row of a frame of
``rows`` rows that shows the same picture only smaller (``output_eye``), its centre on the
captured rows.

### PointTime

```python
class PointTime(start_ns: Union[int, numpy.ndarray], middle_ns: Union[int, numpy.ndarray], end_ns: Union[int, numpy.ndarray], valid: Union[bool, numpy.ndarray], uncertainty_ns: int) -> None
```

When points of a picture were exposed (:meth:`FramePacket.point_time_ns`), on the host clock
of the frame's timing (:attr:`FrameTiming.clock_domain`; UTC: ``+ timing.utc_offset_ns``). One
point asked: numbers; arrays asked: int64 arrays of their shape.

### SourceInfo

```python
class SourceInfo(name: str, serial: str, width: int, height: int, fps: float, is_live: bool, clock_domain: str, camera_family: Optional[str] = None) -> None
```

Geometry + identity descriptor for a live or replayed source (a
frame source's; the attached camera itself is
:class:`~depz_camera_sdk.cameras.CameraInfo`).

### SourceStats

```python
class SourceStats(frames_captured: int = 0, frames_lost: int = 0, packets_without_time: int = 0, frames_skipped_at_start: int = 0) -> None
```

A frame source's counters (:meth:`FrameSource.stats`), read at one
moment. All zero for a source that counts nothing (a recording, a
mock).

### RECORDING_SCHEMA

`int` constant.

The schema of the recordings this SDK writes - and the only one it opens.

### RecordingTrack

```python
class RecordingTrack(*values)
```

The tracks of a recording (subtitle streams found by this ``title``;
``contracts/recording/FORMAT.md`` section 4), in the order the writer
declares them. A ``str``: it compares with its value.

### RecordingAttachment

```python
class RecordingAttachment(*values)
```

The attachments of a recording (FORMAT.md section 3). A ``str``.

### RecordedCamera

```python
class RecordedCamera(serial: str, name: str, firmware: Optional[int], calibration_number: Optional[int], calibration_scheme: Optional[int], calibration_crc: Optional[str], calibration_source: Optional[str], base_calibration: Optional[dict], stored_correction: Optional[depz_camera_sdk.Correction]) -> None
```

The camera record a recording carries (its ``camera.json``, FORMAT.md
section 3). Each field but ``serial`` and ``name`` is ``None`` when the
file does not know it (a source that was no live camera, a migrated file).

### RecordingInfo

```python
class RecordingInfo(schema: int, capture_mode: Optional[str], clock_domain: str, timing_clock_domain: Optional[str], t0_host_ns: int, t0_utc_ns: int, sdk_version: Optional[str], timing_model: Optional[str], migrated_from_schema: Optional[int], camera: Optional[depz_camera_sdk.sources.recording_schema.RecordedCamera]) -> None
```

What a recording says of itself (FORMAT.md sections 2 and 3): its tags
and its camera record. :func:`read_recording_info` reads it from a file.

### read_recording_info

```python
read_recording_info(path: str | pathlib.Path) -> depz_camera_sdk.sources.recording_schema.RecordingInfo
```

The tags and the camera record of the recording at ``path`` (its header:
no frame is read). Refuses a file of another schema as
:class:`~depz_camera_sdk.MkvSource` does: ``DepzError``
``recording_needs_migration`` (schema 3) or ``recording_unsupported``; ``not_found`` /
``io_error`` for a file that is not there or cannot be read.

### recording_json

```python
recording_json(value, *, indent: int | None = None) -> bytes
```

The UTF-8 JSON of a recording's metadata (the ``camera.json``
attachment, with ``indent=2``; one packet of a track, compact). A float that is not finite is written
as ``null``: JSON has no NaN or Infinity, and a reader of another
language refuses them (``contracts/recording/FORMAT.md``).

## Inference

### __version__

`str` constant.

### InferenceSettings

```python
class InferenceSettings(tensorrt_opt_level: int = 1, rknn_runtime: Optional[str] = None, litert_accelerator: Optional[str] = None, opencl_library: Optional[str] = None, model_index: Optional[str] = None, engine_index: Optional[str] = None) -> None
```

Everything the engines would otherwise take from the environment.

The package starts with :meth:`from_env` of the environment it was
imported in; :func:`configure_inference` replaces the settings for the
process. Each field names its ``DEPZ_*`` variable
(``contracts/settings.json`` ``inference_settings``).

#### InferenceSettings.from_env *(classmethod)*

```python
from_env(cls, environ: Optional[Mapping[str, str]] = None) -> depz_camera_sdk_inference.InferenceSettings
```

The settings ``environ`` (default: this process's environment
now) gives; a variable that is not set leaves its field's default.

### configure_inference

```python
configure_inference(settings: depz_camera_sdk_inference.InferenceSettings) -> None
```

Replace the inference settings for this process. Child processes do
not inherit them: give a child the record (it is picklable) and call
``configure_inference`` there.

### current_inference_settings

```python
current_inference_settings() -> depz_camera_sdk_inference.InferenceSettings
```

The inference settings in force: the last :func:`configure_inference`'s,
else :meth:`InferenceSettings.from_env` of the environment the package
was imported in.

### build_inference

```python
build_inference(inference_slug: str, inference_variant_slug: str, *, engine: Optional[str] = None, input_size: Optional[tuple[int, int]] = None, progress: Optional[Callable[[depz_camera_sdk.ProgressEvent], Optional[bool]]] = None, engine_options: Optional[dict] = None) -> depz_camera_sdk_inference.InferenceBase
```

One-shot: ``(inference_slug, variant_slug)`` → fully-initialized
:class:`InferenceBase`.

1. :func:`~depz_camera_sdk_inference.get_inference` resolves the
   inference class (an unknown slug: ``not_found``), then
   :meth:`get_variant` looks up the variant.
2. The files are fetched as :func:`download_model` does (downloads on
   first use; a cache hit is read-only ``stat()`` calls).
3. Classical inferences (``cls.NEURAL = False``) are constructed
   directly with ``variant.inference_kwargs``. Neural ones get an
   :class:`InferenceEngine` built around the entry-point file and
   passed via ``engine=``.

``engine`` — the engine slug (:func:`~depz_camera_sdk_inference.describe_engines`), in
any case (``openvino-npu`` is ``openvino-NPU``); one that is not listed there
raises ``DepzError`` ``invalid_argument`` before anything is downloaded. Given,
the model runs on EXACTLY that engine, never another: an engine that
must not run this model at this size raises ``DepzError`` with the code
``model_not_offered`` (:func:`~depz_camera_sdk_inference.model_support` — today:
Depth Anything on TensorRT, Metric3D on ``tensorrt-fp16``, Metric3D
and C-Fast-FoundationStereo on the Intel NPU, C-FFS on TensorRT at
1920x1088 and on ``tensorrt-fp16`` from 960 px, some Lite Any Stereo
sizes on the Intel NPU; on the Rockchip NPU, a model or a size DEPZ did
not build for the board, or whose file is outside the tolerance on
it); an engine this host does not have raises ``unavailable`` as the
engine is constructed, before the model is loaded — its message names
what is missing (the Rockchip NPU off a supported board: before the
size is looked at). The precision the engine computes in is the
contract's (:attr:`~depz_camera_sdk_inference.ModelSupport.precision`). Omitted, the
rule of the data applies: the first engine of the contract's fixed
order (``contracts/models/engines.json`` ``order``: TensorRT, CUDA, …,
the CPU) that the host has, that is not ``explicit_only`` and for which
:func:`~depz_camera_sdk_inference.model_support` is ok and verified — on an
NVIDIA GPU with TensorRT ``tensorrt-fp16`` / ``-fp32`` for the models
verified for it, CUDA for the others; on a Rockchip board the NPU for
the models and sizes DEPZ built for it, the CPU for the rest. No engine
installed raises ``unavailable``. All of these are raised before
anything is downloaded; a failed download raises ``download_failed``.

``progress(event)`` — told, on the caller's thread, the steps
``"download"`` (its bytes) and ``"prepare"`` (the engine is created for the
model; ``"building"``: TensorRT builds a plan, minutes, once); a true
return cancels the call (``aborted``) —
:mod:`depz_camera_sdk.progress`. Without one: the function of
:func:`~depz_camera_sdk.set_progress`, else a line in a terminal.

``input_size`` — ``(H, W)`` of the model input when it should differ
from the variant's own, e.g. the canvas of a region of interest
(``depz_camera_sdk_depth.plan_region``). A classical matcher takes any size. A
network needs sides that are multiples of
:data:`INPUT_SIZE_MULTIPLE`; it takes any such size when its family
ships a file for free sizes
and the engine can pin one (ONNX Runtime, OpenVINO, TensorRT);
otherwise the size must be one of the catalog's — the file of the
variant with that size is used. On the Rockchip NPU (``rknn-npu``)
the size — ``input_size`` or the variant's own — must be one DEPZ
built for the board's processor; that file is downloaded. :func:`input_size_support` tells
which case applies. The variant still names the model and what is
known about it; the engine is built for ``input_size``.

``engine_options`` — options of the engine that runs the model, as
``engines.json`` ``options`` lists them for its kind and
:attr:`EngineInfo.options` names them. ``num_threads`` is the threads
inside one run (ONNX Runtime, OpenVINO, MNN; default: the CPUs this
process may use - a container's quota, the affinity, the fast cores of
a big.LITTLE CPU - at most ``engines.json`` ``default_threads.max``),
``max_concurrent_runs`` the runs in flight at once (ONNX Runtime,
OpenVINO, RKNN); ``mnn`` also takes ``device`` = ``"cpu"`` (the only
device today) and ``cpus`` = ``"big"`` /
``"little"`` / ``"all"`` / a list of core numbers, OpenVINO
``do_models_cache``, TensorRT ``builder_optimization_level``. A classical
matcher (``sgbm``, ``stereo_bm``) has no engine and takes ``num_threads``
alone: the threads of the SDK's OpenCV, one number for the process
(decoding and rectifying take it too; the last one given counts; the
disparity does not change; default: the board's, else one a core). An option
that engine does not take, or a wrong value, is ``DepzError``
``invalid_argument`` (before anything is downloaded). What
``build_inference`` sets itself (``engines.json`` ``make_engine_options``
of the kind: the input shape, the output, the precision,
the board's processor, ``cache_dir``) is not an option here: build the
engine yourself for those: ``cls(engine=make_engine(slug, path, **options))``.

### download_model

```python
download_model(inference_slug: str, inference_variant_slug: str, *, engine: Optional[str] = None, input_size: Optional[tuple[int, int]] = None, progress: Optional[Callable[[depz_camera_sdk.ProgressEvent], Optional[bool]]] = None) -> list[pathlib.Path]
```

Download (and check) the files :func:`build_inference` would run for
the same arguments, without loading anything; the paths, the entry
point first (empty for a classical matcher, which has none). Files
already in the cache are not fetched again (a cache hit is a few
``stat()`` calls).

The engine and the size are checked first, as in
:func:`build_inference`: a model the engine may not run raises
``DepzError`` (``model_not_offered``) before any byte is fetched; with
no ``engine`` the engine :func:`build_inference` would take decides the
file (on a Rockchip board the NPU's own file). A failed download raises
``download_failed``. ``progress(event)`` is told the
step ``"download"`` on the caller's thread; a true return cancels
(``aborted``) — :mod:`depz_camera_sdk.progress`.

### input_size_support

```python
input_size_support(inference_slug: str, engine: Optional[str] = None) -> tuple[str, tuple[tuple[int, int], ...]]
```

Which model input sizes ``input_size=`` of :func:`build_inference`
accepts for an inference, as ``(kind, sizes)``, on ``engine`` - for
None the engine :func:`build_inference` would take for the family
(its recommended variant, else its first) on this host:

* ``("any", sizes)`` — any ``(H, W)`` whose sides are multiples of
  :data:`INPUT_SIZE_MULTIPLE`: a classical matcher, or a network
  that ships a file for free sizes and an engine that can use it
  (``engine`` given and one of ONNX Runtime, OpenVINO,
  MNN, TensorRT);
* ``("listed", sizes)`` — only the listed sizes: the catalog's
  variants; on an engine that runs only files built ahead for the
  device (the Rockchip NPU, ``rknn-npu``) the sizes DEPZ built for
  this board's processor (``contracts/models/artifacts.json``) —
  empty when the model is not offered there.

``sizes`` is the catalog's own ``(H, W)`` list, or the prebuilt list
(without the sizes whose files are not accurate enough on this
processor). Pure — no downloads.

### is_model_cached

```python
is_model_cached(inference_slug: str, variant_slug: str, *, engine: Optional[str] = None, input_size: Optional[tuple[int, int]] = None) -> bool
```

Whether :func:`build_inference` with the same arguments starts from
the cache, without the network: the file the engine would run is there
(on the Rockchip NPU the file DEPZ built for this board and size, at
a size that is not the variant's own the family's free-size file or
the catalog file of that size, else the variant's files). With no
``engine`` every engine :func:`build_inference` would try is asked in
its order: an engine whose file cannot be had gives way to the next, so
one with its file here is enough (with the network the first engine's
file is still downloaded then).
Read-only: ``stat()`` calls, no download, no hashing. A model that
cannot run on the engine (or at the size) is ``False``.

### prepare_model

```python
prepare_model(inference_slug: str, inference_variant_slug: str, *, engine: Optional[str] = None, input_size: Optional[tuple[int, int]] = None, progress: Optional[Callable[[depz_camera_sdk.ProgressEvent], Optional[bool]]] = None, engine_options: Optional[dict] = None) -> None
```

Do now what the first start of a model would wait for: its files are downloaded and the
engine is made for it once, so that what the engine keeps (a TensorRT plan, which takes
minutes; OpenVINO's and ONNX Runtime's caches) is there. Then all is let go again: the next
:func:`build_inference` with the same arguments takes seconds and needs no network.

The arguments, the errors and ``progress`` are :func:`build_inference`'s: give the engine, the
size and the options the program will use. Prepared already, it takes as long as a cached
start. An engine pack that is missing is not installed (:func:`install_engines`, which asks for
the licences).

### check

```python
check(expect_engine: Optional[str] = None, camera_scan: bool = True) -> dict
```

Look at this computer and say what works, what does not and the one command that repairs it.
What the command ``depz-camera check --json`` prints, as a dict (schema ``depz.check/1``), an engine
pack named as the ``pip install`` that brings it::

    report = check()
    for c in report["checks"]:
        if c["status"] in ("warn", "fail"):
            print(c["message"], "->", c.get("fix", ""))

``report["ok"]`` is False when a check failed: the SDK cannot do its work here until that is
repaired. ``checks``: each with ``id``, ``status`` (``"ok"``, ``"info"``, ``"warn"``, ``"fail"``),
``message``, and where there is one ``fix`` and ``code``; beside them ``versions``, ``host``,
``device``, ``engines``, ``cameras`` and ``model_cache``. The home folder is written ``~``.

``expect_engine``: the engine this installation is for (``"tensorrt"``, ``"cuda"``, ``"rknn"``,
``"cpu"``, ...; an unknown one is ``DepzError`` ``invalid_argument``): not there is a failure; None: the
board's own, else any. ``camera_scan=False`` lists the attached cameras without asking what they are.

Writes nothing, uses no network, opens no camera's stream. Blocks a few seconds; other
threads run meanwhile.

### list_models

```python
list_models() -> list[depz_camera_sdk_inference.ModelInfo]
```

Every model the SDK can build (:func:`~depz_camera_sdk_inference.build_inference`),
sorted by slug: the registered inference classes, the catalog's and a
program's own (:func:`register_inference`). Pure: nothing is
downloaded.

### ModelInfo

```python
class ModelInfo(slug: str, label: str, neural: bool, mono: bool, outputs_depth: bool, licence: Optional[str], licence_url: Optional[str], default_for: Optional[str], default_variant: Optional[str], variants: tuple[depz_camera_sdk_inference.ModelVariantInfo, ...], max_disparity_px: Optional[float] = None, disparity_offset_verified: bool = False, consistency_check: bool = False, depth_output: str = 'metric') -> None
```

One model of the catalog (:func:`list_models`).

### ModelVariantInfo

```python
class ModelVariantInfo(slug: str, label: str, input_size: Optional[tuple[int, int]], disparity_error_px: Optional[float] = None) -> None
```

One variant of a model (:attr:`ModelInfo.variants`).

### InferenceBase

```python
class InferenceBase()
```

A model as the inference package sees it: its catalog facts (the
class), and an instance that takes input images and returns the engine's
raw output.

Lifecycle (driven by the stage that runs it):
  - construction: cheap. No model load, no matcher allocation.
  - :meth:`warmup`: heavy compile / allocation, once, on the pipeline's
    start.
  - per frame: :meth:`submit` with the input images, an
    :class:`~depz_camera_sdk_inference.engines.InferenceFuture` back.
  - :meth:`shutdown`: release native resources. Idempotent.

Controls are declared as class attributes (``ControlOwner``: the
descriptors of ``depz_camera_sdk``).

Concrete classes register via ``@register_inference("slug")`` — the
decorator sets :data:`SLUG` and adds the class to the registry. The class
declares its facts (:attr:`LABEL`, :attr:`NEURAL`, :attr:`MONO`); its
variants are the catalog's (``contracts/models.json``), so a program can
list it without instantiating.

#### InferenceBase.variants *(classmethod)*

```python
variants(cls) -> tuple
```

Catalog of every supported variant (:class:`InferenceVariant`),
each bound to this inference's :data:`SLUG` (the cache layout, the
download flow and :func:`build_inference` need that back-pointer).
Pure — no I/O, cheap to recompute.

Do not override: declare the variants in :meth:`_variants`.

#### InferenceBase.get_variant *(classmethod)*

```python
get_variant(cls, slug: str)
```

Look up a single variant by slug. Convenience over
``next(v for v in cls.variants() if v.slug == slug)``. An
unknown slug raises ``DepzError`` with the code ``not_found``
(the known variant slugs in its details).

#### InferenceBase.input_size *(property)*

``(H, W)`` of the model's input: a network's compiled input
size; a classical matcher's, what it was constructed with.

#### InferenceBase.label *(property)*

Human-readable label for UI / logs (e.g. ``"lightstereo on
openvino-CPU"``).

#### InferenceBase.parallel_runs *(property)*

How many submitted inputs the model computes at the same time:
1, or its engine's (a Rockchip NPU with several cores runs one per
core). A stage reports it in its ``info()`` and a pipeline keeps one
more frame than this in flight by default.

#### InferenceBase.engine_info

```python
engine_info(self) -> Optional[depz_camera_sdk_inference.RunningEngineInfo]
```

The engine the model runs on, as it really runs
(:class:`~depz_camera_sdk_inference.RunningEngineInfo`: the precision a
TensorRT plan computes in, its layers kept in FP32, its optimization
level); None for a model without an engine (a classical matcher).

#### InferenceBase.control_set

```python
control_set(self, name: str, value: Any) -> Any
```

Apply one control update: look up descriptor, coerce + clamp by
``type``/``min``/``max``/``step``/``enum_values``, ``setattr``
onto ``_control_<name>``. Returns the value actually stored.

Subclasses override to add side effects (e.g. SGBM rebuilds
its matcher when controls change) — call ``super().control_set(...)``
for the coerce/store, then act on the new value.

#### InferenceBase.submit

```python
submit(self, *images) -> depz_camera_sdk_inference.engines.InferenceFuture
```

Submit one inference on the input images (BGR uint8 ``H×W×3``,
:attr:`input_size`). Synchronous models wrap the result in a
completed :class:`~depz_camera_sdk_inference.engines.EventFuture`
so the caller's polling is uniform.

#### InferenceBase.warmup

```python
warmup(self) -> None
```

Pre-compile / pre-allocate. Default no-op (classical
models usually have nothing to warm); networks compile their
engine here.

#### InferenceBase.abort

```python
abort(self) -> None
```

Abort the in-flight inference NOW (stop/cancel path).
Default no-op — classical models run synchronously; networks
delegate to the engine (see
:class:`~depz_camera_sdk_inference.engines.base.AbortedInference`).

#### InferenceBase.shutdown

```python
shutdown(self, abandon: bool = False) -> None
```

Release native resources. Default no-op; override only when
a model holds GPU/NPU contexts. ``abandon=True`` (stop path)
must not block on in-flight work.

#### InferenceBase.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### InferenceBase.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### InferenceBase.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

### get_inference

```python
get_inference(slug: str) -> Type[depz_camera_sdk_inference.InferenceBase]
```

The registered inference class of a model slug (the extension
surface: its variants, controls and class facts). An unknown slug
raises ``DepzError`` with the code ``not_found``.

### register_inference

```python
register_inference(slug: str)
```

Decorator: register a concrete :class:`InferenceBase`
subclass under ``slug`` and set its :attr:`SLUG`. Nothing is
changed on the class if registration is refused.

### InferenceVariant

```python
class InferenceVariant(slug: str, label: str, files_to_download: tuple[depz_camera_sdk_inference.ModelFile, ...] = (), input_size: Optional[tuple[int, int]] = None, inference_kwargs: dict[str, typing.Any] = <factory>, configurations: dict[str, typing.Any] = <factory>) -> None
```

One concrete configuration of an inference.

``slug`` is the second identifier in the (inference, variant)
pair — stable, URL-safe, unique within the inference's catalog.
``label`` is the human-facing string the UI shows in the dropdown.

``files_to_download`` lists every file the variant needs on disk.
Empty tuple = nothing to fetch (classical algorithms — SGBM,
StereoBM). For neural variants the **first** entry
is the entry point the engine loads.

``input_size`` is the ``(H, W)`` canvas the variant runs at — the
model's fixed input size for neural variants, the chosen working
size for classical ones. ``None`` when a variant does not pin one.

``inference_kwargs`` are forwarded verbatim to the inference's
constructor by :func:`build_inference`
(``cls(engine=..., **variant.inference_kwargs)``). Use this for
per-variant ctor args — SGBM/StereoBM ``canvas_size``,
etc.

``configurations`` is opaque to the framework — free-form metadata
for consumers; the catalog stores the viewer's model-picker facts
under ``"selector_meta"``. Not passed to the constructor or the
engine.

``inference_slug`` is bound by :meth:`InferenceBase.variants`
when the inference enumerates its catalog — concrete classes don't
pass it when constructing the dataclass.

#### InferenceVariant.inference_slug *(property)*

Inference identifier (e.g. ``"lightstereo"``). Raises
``DepzError`` ``invalid_argument`` when read on a variant whose registry binding
hasn't happened (``_inference_slug`` is empty).

#### InferenceVariant.cache_dir *(property)*

Deterministic cache directory for this variant. Read-only
path computation — does NOT create the directory. Layout:
``<cache dir>/models/<inference_slug>/<slug>/`` (:func:`depz_camera_sdk.get_cache_dir`).

#### InferenceVariant.inference *(property)*

The inference class this variant belongs to — looked up
via :func:`get_inference` from :attr:`inference_slug`.

#### InferenceVariant.is_cached *(property)*

True iff every file in :attr:`files_to_download` passes
:meth:`ModelFile.is_cached` (present, size consistent). Cheap:
``stat()`` calls and small sidecar reads only.

#### InferenceVariant.resolve_files

```python
resolve_files(self, *, download_progress_cb: Optional[Callable[[int, int], NoneType]] = None) -> list[pathlib.Path]
```

Ensure the variant's cache directory is populated, then
return absolute paths of every file in
:attr:`files_to_download` (entry-point first).

Silent by default. ``download_progress_cb(done_bytes,
total_bytes)`` is called while a file is being transferred
(never on a cache hit).

### ModelFile

```python
class ModelFile(slug: str, filename: str, sha256: Optional[str] = None, size_bytes: Optional[int] = None, archive_member: Optional[str] = None, archive_sha256: Optional[str] = None) -> None
```

One file an :class:`InferenceVariant` needs at runtime.

``slug`` is the model-registry identifier; the SDK resolves it
to a public download URL at fetch time via the catalog service.
Slugs are stable — moving a model between mirrors / CDNs / buckets
is a server-side edit, not a client-side code change.

``filename`` is the on-disk basename inside the variant cache
directory. For archive downloads (``archive_member`` set), this
is the *extracted* filename — the archive itself is discarded.

``sha256`` and ``size_bytes`` are optional declarations of what the
stored file must be; both are verified when the file is downloaded
(a mismatch fails the download and caches nothing). ``size_bytes``
also gives the UI a progress total before the HTTP response is read.

``archive_member`` extracts a single file from an archive payload
(zip currently supported). The resolved URL points at an archive,
we open it in-memory / via tempfile, copy the named member into
``filename``, and discard the archive — variant cache stays small.
``archive_sha256``, when declared, is checked on the downloaded
archive itself before anything is extracted (``sha256`` remains the
extracted file's).

#### ModelFile.is_cached

```python
is_cached(self, target: pathlib.Path) -> bool
```

True iff ``target`` is on disk and passes the cheap integrity
checks. Read-only — never opens a socket, never hashes.

Checked: the file exists; its size equals :attr:`size_bytes`
(when declared); and, when the SDK's ``<file>.meta.json`` sidecar
is present, the size equals the one recorded at download time
and the sidecar was written for this same :attr:`slug`. A file
without a sidecar (placed by hand, or cached by an older SDK) is
accepted on the size check alone.

sha256 is NOT recomputed here — it is verified once, at download
time, before the file enters the cache.

#### ModelFile.resolve

```python
resolve(self, target: pathlib.Path, download_progress_cb: Optional[Callable[[int, int], NoneType]] = None) -> None
```

Make sure the file is on disk at ``target``: nothing to do when :meth:`is_cached`.
The SDK does not download a program's own model file: one that is not there raises
:class:`~depz_camera_sdk.DepzError` (``not_implemented``); put the file there first. The files of the
catalog's models are fetched by :func:`~depz_camera_sdk_inference.download_model` and
:func:`~depz_camera_sdk_inference.build_inference`.

#### ModelFile.download

```python
download(self, target: pathlib.Path, download_progress_cb: Optional[Callable[[int, int], NoneType]] = None, *, timeout: float = 30.0) -> None
```

Raises :class:`~depz_camera_sdk.DepzError` (``not_implemented``): the SDK downloads the
files of the catalog's models only (:func:`~depz_camera_sdk_inference.download_model`), not a
program's own.

### host_info

```python
host_info(*, check_cuda_libs: bool = False) -> depz_camera_sdk_inference.HostInfo
```

The facts about this computer (:class:`HostInfo`), read now; never raises (a fact that
cannot be read is None / False). ``check_cuda_libs``: also try to load the CUDA libraries
of the installed ONNX Runtime's line (:attr:`HostInfo.cuda_libs_missing`) - this loads them
into the process. Facts only: which engine to use, what to tell a user, is the caller's.
The board, the operating system and the attached cameras are the base's
(``depz_camera_sdk.system_info``).

### HostInfo

```python
class HostInfo(gpu: Optional[depz_camera_sdk_inference.GpuInfo], cuda_major: Optional[int], cuda_line: int, cuda_libs_missing: Optional[tuple[str, ...]], wsl: bool, wsl_gpu: bool, jetson_model: Optional[str], rockchip_soc: Optional[str], rknn_runtime: Optional[str], rknn_runtime_version: Optional[str], cpu_clusters: tuple[tuple[int, ...], ...] = ()) -> None
```

Facts about this computer (:func:`host_info`), read at the time of the call.

### GpuInfo

```python
class GpuInfo(name: Optional[str], driver: Optional[str], compute_capability: Optional[tuple[int, int]], vram_mb: Optional[int]) -> None
```

The first NVIDIA GPU as NVML reports it; a field is None when NVML does not tell it.

## Engines

### describe_engines

```python
describe_engines() -> list[depz_camera_sdk_inference.EngineInfo]
```

Every engine the SDK knows, in the contract's fixed order
(``contracts/models/engines.json`` ``order``), each with whether this
host can run it (:class:`EngineInfo`). An OpenVINO device the host has
several of is listed once per device (``openvino-GPU.0``,
``openvino-GPU.1``); a detected engine the order does not name comes
last. Facts only: which one to use is the caller's choice
(``build_inference`` without an engine takes the first of these that
is available, not ``explicit_only`` and may run the model:
:func:`~depz_camera_sdk_inference.model_support`). The C API's
``depz_describe_engines``.

### list_engines

```python
list_engines(scope: str = 'available') -> list[str]
```

Engine slugs for the requested `scope`, in the contract's fixed
order (``contracts/models/engines.json`` ``order``).

scope="available" (default)
    Loadable on this host right now, minus policy-hidden engines —
    what UIs should offer.
scope="detected"
    Loadable on this host *including* hidden engines — for
    diagnostics ("what did the probe actually see?").
scope="full"
    Every (kind, device/EP) combination the SDK supports, straight
    from the contract's order — static, no host probing. Includes
    hidden entries; a slug's absence here means the SDK has no code
    path for it at all.
scope="hidden"
    The policy-hidden slugs (the contract's ``hidden``) — what
    separates "detected" from "available".

### EngineInfo

```python
class EngineInfo(slug: str, kind: str, device: str, available: bool, unavailable_reason: Optional[str], precisions: tuple[str, ...], explicit_only: bool = False, options: tuple[str, ...] = (), installed: bool = False, usable: Optional[bool] = None, runtime_version: Optional[str] = None, untested: bool = False, hidden: bool = False, engine_class: str = 'cpu') -> None
```

One inference engine and whether this host can run it — a fact,
no recommendation (:func:`describe_engines`).

### model_support

```python
model_support(family: str, variant: Optional[str], engine: str, input_size: Optional[tuple[int, int]] = None, window: Optional[tuple[str, float]] = None) -> depz_camera_sdk_inference.ModelSupport
```

Whether ``engine`` may run ``family`` / ``variant`` (at
``input_size`` ``(H, W)``, else the variant's own size), from
``contracts/models/compat.json`` and the size data. Not ok: a
``never`` entry (C-Fast-FoundationStereo on the Rockchip NPU and the
Intel NPU, Depth Anything on TensorRT, Metric3D on the Intel NPU), a
TensorRT precision below the lowest offered one (Metric3D on
``tensorrt-fp16``), a size below the engine's ``min_input`` (the Intel
NPU on small Lite Any Stereo inputs) or at one of its ``refused_from``
sizes (C-FFS on TensorRT at 1920x1088, on ``tensorrt-fp16`` from 960
px), or — on the Rockchip NPU — a size DEPZ did not build for this
board, or whose file is not accurate enough there
(``contracts/models/artifacts.json``). ``window`` ``(projection, h_fov_deg)``, the
view window of a wide-angle camera, never makes it not ok: on a window wider than the family is
accurate on (``compat.json`` ``window_limits``: C-Fast-FoundationStereo on a sphere window above
120 degrees across) :attr:`ModelSupport.warning` says so. OpenVINO device suffixes
(``NPU.0``) are ignored; the slug is taken in any case (``openvino-npu``
is ``openvino-NPU``), and one that is not an engine of the SDK is not
ok (``unknown_engine``). Says nothing about whether this host has the
engine (:func:`~depz_camera_sdk_inference.describe_engines`). Pure — no download.
On TensorRT, :attr:`ModelSupport.precision` is the one offered for this
host's GPU arch, and a lower precision offered for other archs only
(``tensorrt-fp16`` of C-Fast-FoundationStereo or LightStereo off an
sm_120 GPU) is ok with ``verified`` False.

``build_inference(..., engine=engine)`` raises
``DepzError`` (``model_not_offered``) with :attr:`ModelSupport.reason` exactly
when this is not ok. A ``family`` that is not a ``str`` is ``DepzError``
``invalid_argument`` (details: ``family``, its repr).

### ModelSupport

```python
class ModelSupport(family: str, variant: Optional[str], engine: str, input_size: Optional[tuple[int, int]], ok: bool, code: Optional[str], reason: Optional[str], precision: Optional[str], verified: bool = True, region_kind: str = 'any', region_sizes: tuple[tuple[int, int], ...] = (), region_limits: depz_camera_sdk_inference.RegionLimits = <factory>, min_input: Optional[tuple[int, int]] = None, warning: Optional[str] = None) -> None
```

Whether an engine may run a model at a size: the answer of
:func:`model_support` (``contracts/models/engines.json``
``model_support`` documents the shape and the codes).

### RegionLimits

```python
class RegionLimits(min_width: int = 128, min_height: int = 64, good_width: int = 320, good_height: int = 96, input_multiple: int = 32, left_margin_max_px: int = 96, left_margin_share: int = 8) -> None
```

The limits of a region of the frame and of a model input, in pixels at
the model's density (:attr:`ModelSupport.region_limits`; ``engines.json``
``region_limits``: the same for every model and engine today).

### RunningEngineInfo

```python
class RunningEngineInfo(slug: str, precision: Optional[str] = None, fp32_layers: Optional[int] = None, total_layers: Optional[int] = None, opt_level: Optional[int] = None, max_concurrent_runs: int = 1) -> None
```

The engine a built model runs on, as it really runs
(:meth:`~depz_camera_sdk_inference.InferenceBase.engine_info`):
what a TensorRT plan was built as, which the slug alone does not say.

### default_model

```python
default_model(engine_slug: Optional[str] = None, *, mono: bool = False) -> Optional[tuple[str, str]]
```

The model ``(family, variant)`` to run on ``engine_slug`` when
nobody chooses one, or None when the engine has no default of its own
(the caller's applies: the catalog's recommended model,
:attr:`ModelInfo.default_for <depz_camera_sdk_inference.ModelInfo.default_for>`,
the viewer's preset order). On the Rockchip NPU it is the board's
``default`` of ``contracts/models/prebuilt_sizes.json``: a whole frame
at the PC size - Lite Any Stereo M on the strong NPUs (RK3588 / RK3576),
S on the weak ones - never a strip or a region; None when that file runs
layers on the board's CPU (``artifacts.json`` ``cpu_ops``: not offered).
On a CPU board of
``devices.json`` ``boards`` (Raspberry Pi 4) it is the board's
``default`` on the engines it names: a whole frame at the size the
board runs at a usable frame rate.

Pure data, a recommendation for a program to show or offer: the SDK
never applies it. A pipeline, :func:`~depz_camera_sdk_inference.build_inference`
and :class:`~depz_camera_sdk_depth.DepthStage` always take the model
the program names (there is no default model); a program (the viewer)
decides whether to use this one.

``mono=True``: the model for a depth source of one eye (a mono camera,
or a monocular model on one eye of a stereo camera) - the catalog's
``default_for`` ``"mono"`` family and its ``default_variant``
(``contracts/models/catalog.json``: Metric3D), whatever the engine: the
engines' and boards' own defaults are stereo models. None when the
catalog names none.

### engine_cache_status

```python
engine_cache_status(family: str, variant: str) -> depz_camera_sdk_inference.EngineCacheStatus
```

What the engine caches hold for one model variant: its TensorRT
plans, their size and the optimization level of the newest one (a
settings panel shows it, and offers :func:`clear_engine_caches` for the
variant after a GPU or power-mode change). Reads file names and the
plans' descriptions only. An unknown family or variant raises
``DepzError`` (``not_found``).

### EngineCacheStatus

```python
class EngineCacheStatus(family: str, variant: str, tensorrt_plans: int, tensorrt_bytes: int, tensorrt_opt_level: Optional[int]) -> None
```

What the engine caches hold for one model variant
(:func:`engine_cache_status`).

### clear_engine_caches

```python
clear_engine_caches(kinds: tuple[str, ...] | list[str] | None = None, *, family: Optional[str] = None, variant: Optional[str] = None) -> list[str]
```

Delete the engines' on-disk caches under :func:`depz_camera_sdk.get_cache_dir`:
``openvino`` (compiled blobs), ``onnx`` (optimized graphs), ``tensorrt`` (built plans),
``mnn`` (a program's own ONNX files converted on the device; the catalog's MNN files are
downloads, kept with the models), ``coreml`` (ONNX Runtime's CoreML compiled models),
``migraphx`` (ONNX Runtime's MIGraphX compiled models).
``kinds``: the engine kinds to clear (None: all). The next start of a model on such an
engine compiles (TensorRT: builds) again - slower once. Downloaded models are kept.

With ``family`` and ``variant``: only that model variant's TensorRT plans (and their
descriptions), so the next start builds one for the GPU as it is now; ``kinds`` must
then be None or ``("tensorrt",)`` (the other caches cannot be told apart per model).
An unknown family or variant raises ``DepzError`` (``not_found``).

Returns what was deleted: the folders, or for one variant its files. A file that
cannot be deleted (read-only on Windows: its attribute is cleared and the delete
retried) does not stop the rest. Call it with no engine running.

### install_engines

```python
install_engines(packs: Sequence[str], progress: Optional[Callable[[depz_camera_sdk.ProgressEvent], Optional[bool]]] = None, options: Optional[depz_camera_sdk_inference.EngineInstallOptions] = None) -> None
```

Installs engine packs (the runtimes the neural engines need: ``"cpu"``, ``"openvino"``,
``"cuda12-bundled"``, ``"rknn"``, ...; ``contracts/models/engines.json`` ``packs``) once per
machine into the engines folder, as ``depz engines install`` does: downloads each pinned file
(an interrupted download is resumed), checks its sha256 and size, and extracts it, under the
folder's lock. Blocks; an installed pack is not downloaded again.

``progress(event)``: the step ``"engines"``, which of how many files, its bytes; a true
return cancels (``aborted``; the partial download stays, the next call resumes it).
``options``: :class:`EngineInstallOptions`.

Errors (:class:`~depz_camera_sdk.DepzError`): ``invalid_argument`` (no pack, a name with a
comma, a licence not accepted: details ``component``, ``licence``, ``url``), ``not_found`` (no
pack of that name: details ``pack``, ``packs``; a system runtime missing), ``unsupported_platform``
(the pack has no files for this host: details ``pack``, ``component``, ``platform``),
``download_failed`` (a file that is not the pinned one: details ``url``, ``size``,
``expected_size``, ``sha256``, ``expected_sha256``; the network: details ``url``,
``http_status``, ``error`` - an http(s) download that breaks on the way, with no answer, a cut,
a 5xx, 408 or 429, is tried again from the bytes it kept after 2, 4, 8, 16 and 30 s, 6 tries in
all, the last failure adding ``tries``, ``have``, ``size``, ``resume``), ``io_error`` (the folder), ``aborted``. Another
install that holds the folder's lock (of this SDK or a native one) is waited for.

After it, the engines are probed again in this process: a pack whose runtime this SDK loads
from the folder (``rknn``) serves right away; the others' Python packages come from the pip
extras (a new package needs a new process).

### install_engines_from

```python
install_engines_from(archive: str, progress: Optional[Callable[[depz_camera_sdk.ProgressEvent], Optional[bool]]] = None, options: Optional[depz_camera_sdk_inference.EngineInstallOptions] = None) -> None
```

Installs the packs of an archive written by ``depz engines pack`` (a machine without a
network): every file must be one this SDK pins for those packs on this host, anything else is
refused before anything is installed. No network; blocks; the engines are probed again after.

### EngineInstallOptions

```python
class EngineInstallOptions(engines_dir: Optional[str] = None, index_mirror: Optional[str] = None, accept_licenses: Sequence[str] = <factory>) -> None
```

Where and how :func:`install_engines` installs (the C ABI's ``depz_engines_options_t``).

``engines_dir``: the engines folder; None: the shared one every DEPZ SDK searches
(``$XDG_DATA_HOME/depz/engines`` or ``~/.local/share/depz/engines``;
``~/Library/Application Support/depz/engines``; ``%LOCALAPPDATA%\depz\engines``).
``index_mirror``: a base URL (``https://``, ``http://``, ``file://``) or a folder serving the
pinned files by their names (still checked against the pinned sha256 and size); None:
:attr:`InferenceSettings.engine_index` (``DEPZ_ENGINE_INDEX``), else the files' own URLs. ``accept_licenses``: the licences accepted,
such as ``"nvidia"`` (the cuda and tensorrt packs) or ``"rockchip"``: a pack whose licence is
not accepted is refused before any download.

### list_engine_packs

```python
list_engine_packs(options: Optional[depz_camera_sdk_inference.EngineInstallOptions] = None) -> dict
```

Every engine pack of this SDK for this host, as ``depz engines list`` (the native
``depz_engines_list``'s JSON): ``{"engines_dir", "platform", "packs": [{"name", "engines",
"offered" (the pack has files for this host), "installed", "download_size", "disk_size",
"components": [{"name", "version", "source" ("download", "bundled", "system"), "installed",
...}]}]}``. Reads the folder only; no lock, no network.

### verify_engine_packs

```python
verify_engine_packs(options: Optional[depz_camera_sdk_inference.EngineInstallOptions] = None) -> int
```

Hashes every installed file again (``depz engines verify``) and returns how many were
checked. A file that differs from what was installed, or is gone: ``io_error`` with details
``mismatched`` (``<component folder>/<file>``) and ``engines_dir``. Under the folder's lock
(another install is waited for).

### prune_engine_packs

```python
prune_engine_packs(options: Optional[depz_camera_sdk_inference.EngineInstallOptions] = None) -> int
```

Removes the installed components no SDK install references (``_refs/``: another SDK's
reference keeps them) and the completed downloads (an unfinished one stays, to be resumed), as
``depz engines prune``; returns how many components were removed. Only when called; under the
folder's lock (another install is waited for).

### EventFuture

```python
class EventFuture() -> None
```

Generic Future for engines that fire a callback on completion
(OpenVINO AsyncInferQueue, ThreadPoolExecutor.submit's wrapper).

Two-sided contract:
- **Consumer side** (pipeline) sees only the
  :class:`InferenceFuture` interface (`done` / `wait` / `result`).
- **Engine side** (subclass / engine implementer) calls exactly one
  of :meth:`set_result` / :meth:`set_error` when inference
  completes. The first call wins; a later one is a no-op (an
  engine that aborts finishes its futures itself, and a backend
  callback may still come after that).

#### EventFuture.done

```python
done(self) -> bool
```

#### EventFuture.wait

```python
wait(self, timeout: Optional[float] = None) -> bool
```

#### EventFuture.result

```python
result(self) -> numpy.ndarray
```

#### EventFuture.set_result

```python
set_result(self, result: numpy.ndarray) -> None
```

Mark the future complete with a result. Engine-side.

#### EventFuture.set_error

```python
set_error(self, exc: BaseException) -> None
```

Mark the future failed. Engine-side.

### InferenceEngine

```python
class InferenceEngine(model_path: str) -> None
```

Stereo inference backend.

Lifecycle:
    engine = SomeEngine(model_path, ...)
    engine.warmup()
    future = engine.submit(*blobs)
    ...
    if future.done(): disp = future.result()
    ...
    engine.shutdown()

Most stereo nets have 2 image inputs (L, R). Multi-stage variants
(e.g. CREStereo "combined" with init/next pairs at two resolutions)
declare 4 inputs. The architecture's `preprocess` produces blobs in
the order the model declares them; the engine just forwards them.

Thread-safety:
    - submit() / shutdown() called from the pipeline worker thread only.
    - InferenceFuture.done()/result() may be called from the same
      worker — no other thread should touch them.

#### InferenceEngine.input_shapes *(property)*

Per-input NCHW shapes in declared model order. The single
engine-introspection primitive: warmup uses it to allocate
zero-filled blobs, and :attr:`input_size` derives the canvas
H×W from it.

#### InferenceEngine.input_size *(property)*

(canvas_h, canvas_w) of the *largest* model input — the
architecture's canvas size. Multi-resolution models report
the full-res input; downsampled inputs are produced by the
architecture's preprocess from the same canvas.

#### InferenceEngine.parallel_runs *(property)*

How many submitted frames the engine computes at the same time
(1; a Rockchip NPU with several cores runs one per core). A
pipeline keeps one more than this in flight by default.

#### InferenceEngine.engine_info

```python
engine_info(self) -> depz_camera_sdk_inference.RunningEngineInfo
```

What this engine runs as (:class:`RunningEngineInfo`). The
default: the slug and the ``precision`` attribute an engine sets
when it was asked for one.

#### InferenceEngine.submit

```python
submit(self, *blobs: numpy.ndarray) -> depz_camera_sdk_inference.engines.InferenceFuture
```

Submit one inference. The number/shape of blobs must match
:attr:`input_shapes` in declared order.

#### InferenceEngine.abort

```python
abort(self) -> None
```

Abort the in-flight inference NOW (milliseconds, not minutes).
Terminal for the engine instance — only the stop/cancel path
calls it, right before :meth:`shutdown`. The aborted future
fails with :class:`AbortedInference`. Default no-op (classical
backends run synchronously and have nothing in flight).

#### InferenceEngine.shutdown

```python
shutdown(self, abandon: bool = False) -> None
```

Release resources. ``abandon=True`` (the stop path, after
:meth:`abort`) must NOT block on in-flight work — the process
is about to exit and any straggler native thread dies with it.

#### InferenceEngine.warmup

```python
warmup(self) -> None
```

Pre-compile + first inference. Submits one all-zeros tensor
per declared input. GPU/NPU first-compile can take 30–60 s;
OpenVINO caches the result on disk so subsequent loads are
sub-second. Override only if a backend has a cheaper warmup.

### InferenceFuture

```python
class InferenceFuture()
```

Result handle for one in-flight inference.

#### InferenceFuture.done

```python
done(self) -> bool
```

#### InferenceFuture.wait

```python
wait(self, timeout: Optional[float] = None) -> bool
```

Block up to `timeout` seconds. Return True if completed.

#### InferenceFuture.result

```python
result(self) -> numpy.ndarray
```

Return raw disparity output (h_canvas × w_canvas float32).
Raises if errored or not yet done.

### make_engine

```python
make_engine(slug: str, model_path: str, **kwargs) -> depz_camera_sdk_inference.engines.InferenceEngine
```

Construct the engine identified by `slug` against `model_path`.
`slug` is one of the strings returned by :func:`list_engines`,
e.g. ``"openvino-CPU"`` or ``"onnx-cuda"``. User input is accepted
in any case — both kind and device/EP tail are normalized to the
canonical form each backend expects (OpenVINO devices uppercase,
ONNX EPs lowercase).

Keyword options go to the engine constructor. Every kind accepts
``input_shape`` (pin a dynamic-shape model), ``output_name`` (pick
one output of a multi-head model) and ``cache_dir`` (override
:func:`depz_camera_sdk.get_cache_dir` for the engine's on-disk
cache: ``<cache_dir>/openvino/`` compiled blobs,
``<cache_dir>/onnx-opt/`` optimized graphs, ``<cache_dir>/tensorrt/``
TensorRT plans; the RKNN engine keeps no cache). ``num_threads`` (the
threads inside one run) is ONNX Runtime's, OpenVINO's and MNN's;
``max_concurrent_runs`` (the runs in flight at once) ONNX Runtime's,
OpenVINO's and RKNN's; ``do_models_cache`` is OpenVINO-only;
``builder_optimization_level`` is TensorRT-only; ``soc`` is RKNN-only
(``engines.json``: ``options`` and ``make_engine_options`` per kind).
An option the chosen kind does not have is ``DepzError``
``invalid_argument`` naming it and listing the ones that apply.

### parse_engine_slug

```python
parse_engine_slug(slug: str) -> tuple[str, str]
```

Split an engine slug into (kind, device_or_ep). A slug is
``<kind>-<device_or_ep>`` (both parts not empty) or a bare ``<kind>``
(ASCII letters, digits and ``_``; its device_or_ep is ``""``: ``mnn``).
The kind is lowercased — user input is accepted in any case; the tail is
returned verbatim and normalized later by :func:`make_engine`
per-kind. Raises ``DepzError`` ``invalid_argument`` if the slug has
neither shape, or is not ASCII (every engine slug is: one lowercasing
everywhere, the native library's too). Whether the slug names an engine
of the SDK is not this function's question: a well-formed unknown slug
(``bogus``) is ``unknown_engine`` where an engine is looked up.

>>> parse_engine_slug("openvino-CPU")
('openvino', 'CPU')
>>> parse_engine_slug("onnx-cuda")
('onnx', 'cuda')
>>> parse_engine_slug("OPENVINO-CPU")
('openvino', 'CPU')
>>> parse_engine_slug("MNN")
('mnn', '')
>>> parse_engine_slug("onnx-")
Traceback (most recent call last):
    ...
depz_camera_sdk.DepzError: engine slug must look like '<kind>' or '<kind>-<device_or_ep>', got 'onnx-'

### tensorrt_precision

```python
tensorrt_precision(inference_slug: str, variant_slug: Optional[str] = None) -> Optional[str]
```

The precision ``inference_slug`` runs in on TensorRT on
this host's GPU (``"fp16"`` / ``"fp32"``), or None: none, stay
on CUDA. A precision ``compat.json`` offers on other GPU archs only
(``verified_on``: C-Fast-FoundationStereo and LightStereo in FP16 on
an RTX 5070 Ti, sm_120) gives way to the entry's
``precision_elsewhere`` (FP32) on any other GPU or none. Families
missing from the table (a user's own model) are None.

## Depth

### __version__

`str` constant.

### DepthStage

```python
class DepthStage(inference: depz_camera_sdk_depth.DepthInferenceBase, *, region: Optional[depz_camera_sdk.InferenceRoi] = None, mono_eye: Optional[str] = None, disparity_offset_px: int = 0) -> None
```

A depth model as a pipeline stage: ``Pipeline(source,
[DepthStage(build_inference(model, variant))])``. Name and kind
``depth``; adds the streams ``disparity`` (a stereo model), ``depth`` and
``cloud``.

``region``: run the model on a part of the rectified frame
(:class:`~depz_camera_sdk.InferenceRoi`; :meth:`set_region` while it
runs). ``mono_eye``: the eye a monocular model sees on a stereo camera
(``"left"`` / ``"right"``; ``None``: left, and a replay follows the eye
the recording was made with). ``disparity_offset_px``: a stereo model's
disparity offset (the right eye's window moved left, so nearer objects
come into range — and everything farther than that disparity's distance
goes out of it). The last two are the controls of the scope
``"stage:depth"``; the model's own are the scope ``"inference"``, the
filters' ``"filter:<slug>"``.

A monocular model's depth is metres or relative
(:attr:`~depz_camera_sdk.PipelineInfo.depth_scale_kind`);
:meth:`fit_depth_scale` sets its scale from a few known distances,
:meth:`reset_depth_scale` back.

**Runtime controls** — read via the attribute, set via the owner's `set_*` API:

| control | type | default | range / values | unit |
|---|---|---|---|---|
| `disparity_offset_px` |  | `0` | 0…1024 step 1 | px |
| `mono_eye` |  | `left` | `left`, `right` | — |

#### DepthStage.inference *(property)*

The model this stage runs. Read its properties freely; change its
controls through the pipeline's ``controls("inference")`` so the
change is applied between frames.

#### DepthStage.region *(property)*

The region of the rectified frame the model runs on; ``None``:
the whole frame.

#### DepthStage.filters *(property)*

Raises :class:`~depz_camera_sdk.DepzError` (``not_implemented``): the filter chain is not
given as objects. Its filters and their order: :attr:`PipelineInfo.filters
<depz_camera_sdk.PipelineInfo.filters>` (:meth:`Pipeline.info`); their controls:
``Pipeline.controls("filter:<slug>")``.

#### DepthStage.streams *(property)*

#### DepthStage.info

```python
info(self) -> dict
```

#### DepthStage.set_region

```python
set_region(self, region: Optional[depz_camera_sdk.InferenceRoi]) -> None
```

Run the model on a region of the rectified frame, or on the
whole frame again (``None``).

Moving a region is cheap (the rectification maps are rebuilt, the
model is not). Its SIZE in pixels is bounded by the model's input
size — a region that does not fit raises ``DepzError`` ``invalid_argument`` and leaves
the current one in place; to change the size build the inference
for it (``build_inference(..., input_size=...)``,
:func:`~depz_camera_sdk_depth.plan_region`) and a new
pipeline. Depth, disparity, the rectified images and the point
cloud of every later packet cover the region only; the cloud stays
in the camera's coordinates (:attr:`FramePacket.roi` tells which part
of the frame a packet covers). A running pipeline applies it between
frames.

#### DepthStage.depth_scale_kind *(property)*

What this stage's depth is now
(:attr:`~depz_camera_sdk.PipelineInfo.depth_scale_kind`):
``"metric"`` - metres (a stereo model; a metric monocular model,
Metric3D with the canvas's focal length) -, ``"relative"`` - right
order, no metres (Depth Anything at its defaults; Metric3D on a
canvas without a focal length) - or ``"user_scaled"``: a monocular
model whose ``depth_scale`` / ``depth_offset`` are not their defaults
(:meth:`fit_depth_scale`, or set by hand). A recording does not keep
them: a replay starts at the defaults.

#### DepthStage.fit_depth_scale

```python
fit_depth_scale(self, points: Sequence[tuple[float, float, float]]) -> dict[str, float]
```

Make a monocular model's depth metres from known distances:
``points`` ``[(x, y, distance_m), ...]``, pixels of the last result's
depth map (:attr:`~depz_camera_sdk.FramePacket.depth`) and the true
distance there. A relative model (``depth_output``
``"relative_inverse"``) gets ``depth_scale`` and ``depth_offset`` by
least squares in inverse depth (2 points or more, at different
depths); a metric one a trim of ``depth_scale`` (1 point or more; the
offset back to 0). Applied between frames like any control of the
scope ``"inference"`` (not recorded: a replay starts at the defaults);
:attr:`depth_scale_kind` becomes ``"user_scaled"``. Returns the
controls set, ``{"depth_scale": s, "depth_offset": o}``.

``DepzError`` ``invalid_argument`` with ``details["reason"]``:
``stereo_model`` (a stereo model: its depth is metres from the
calibration), ``too_few_points``, ``invalid_point``,
``point_outside``, ``no_depth_at_point``, ``fit_out_of_range``
(contracts/errors.json); ``invalid_state`` before the first result.
Nothing is changed when it refuses.

#### DepthStage.reset_depth_scale

```python
reset_depth_scale(self) -> dict[str, float]
```

The model's ``depth_scale`` / ``depth_offset`` back to their
defaults (:attr:`depth_scale_kind` back to ``"metric"`` /
``"relative"``); returns them. ``invalid_argument``
``stereo_model`` for a stereo model.

#### DepthStage.control_set

```python
control_set(self, name: str, value: Any) -> Any
```

#### DepthStage.requested_canvas

```python
requested_canvas(self) -> Optional[depz_camera_sdk.CanvasRequest]
```

#### DepthStage.process

```python
process(self, frame: depz_camera_sdk.StageFrame) -> None
```

#### DepthStage.warmup

```python
warmup(self) -> None
```

#### DepthStage.abort

```python
abort(self) -> None
```

#### DepthStage.shutdown

```python
shutdown(self, abandon: bool = False) -> None
```

#### DepthStage.pipeline *(property)*

The pipeline the stage belongs to (``None`` before it is given to
one).

#### DepthStage.prepare

```python
prepare(self, geometry: depz_camera_sdk.StageGeometry) -> None
```

Before the first frame and after every change of the geometry
(:class:`StageGeometry`), on the pipeline's worker (or the caller's
thread of a stopped pipeline). Frames in flight are gone by then.

#### DepthStage.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### DepthStage.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### DepthStage.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

### DepthInferenceBase

```python
class DepthInferenceBase()
```

A depth model: stereo disparity or monocular depth, neural or
classical — what :class:`~depz_camera_sdk_depth.DepthStage` runs.

Lifecycle (driven by the depth stage), on top of
:class:`~depz_camera_sdk_inference.InferenceBase`'s:
  - per frame: the stage calls :meth:`submit` with the rectified
    canvas pair, polls the returned :class:`InferenceFuture`, then
    calls :meth:`postprocess` on the raw output.

Controls:
  - :meth:`controls` returns the static descriptor list — drives UI
    introspection and the default :meth:`set` clamp logic (inherited
    from the base SDK's ``ControlOwner``).
  - :meth:`set(name, value)` mutates one control. Default impl
    coerces + clamps via the descriptor and stores via setattr.
    Subclasses override to add side effects (e.g. SGBM rebuilds
    its matcher when controls change) — call ``super().set(...)``
    first.

#### DepthInferenceBase.max_disparity_px *(property)*

The model's disparity ceiling in input pixels (the catalog's
``max_disparity_px``; :attr:`MAX_DISPARITY_PX` for a model outside
it); objects nearer than the matching distance come out wrong.

#### DepthInferenceBase.depth_output *(property)*

What the model's depth is: ``"metric"`` or ``"relative_inverse"``
(the catalog's ``depth_output``; :attr:`DEPTH_OUTPUT` for a model
outside it).

#### DepthInferenceBase.disparity_offset_verified *(property)*

Whether a disparity offset was measured to work with this model
(the catalog's ``disparity_offset_verified``;
:attr:`DISPARITY_OFFSET_VERIFIED` for a model outside it).

#### DepthInferenceBase.submit

```python
submit(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray) -> depz_camera_sdk_inference.engines.InferenceFuture
```

Submit one inference. Sync backends wrap the result in a
pre-completed :class:`EventFuture` so the worker's polling
loop is uniform.

#### DepthInferenceBase.postprocess

```python
postprocess(self, raw_output: numpy.ndarray, canvas_layout: depz_camera_sdk.CanvasLayout) -> numpy.ndarray
```

Raw inference output → 2D disparity in canvas pixels
(``valid_h × valid_w`` float32, sliced to the unpadded region
of the canvas).

#### DepthInferenceBase.set_intrinsics

```python
set_intrinsics(self, fx: float, fy: float, cx: float, cy: float) -> None
```

Push canvas-space intrinsics to the inference. Default
no-op — most backends don't need them (classical matchers,
relative-depth nets, stereo nets that already consume a
rectified pair).

Called by the stage whenever the canvas remap is rebuilt
(start, calibration update, fit-mode change). Focus-aware
monocular metric-depth networks (Metric3D) override to remember
them and scale their output to metric depth. On a
wide-angle camera's view window without a projection matrix
(cylinder, sphere, stereographic) ``fx`` / ``fy`` are its pixels per
radian at the centre (the focal length of a pinhole with the same
angular resolution there) and ``cx`` / ``cy`` its centre. All four are NaN when the canvas has no focal length at
all: forget the previous ones.

#### DepthInferenceBase.variants *(classmethod)*

```python
variants(cls) -> tuple
```

Catalog of every supported variant (:class:`InferenceVariant`),
each bound to this inference's :data:`SLUG` (the cache layout, the
download flow and :func:`build_inference` need that back-pointer).
Pure — no I/O, cheap to recompute.

Do not override: declare the variants in :meth:`_variants`.

#### DepthInferenceBase.get_variant *(classmethod)*

```python
get_variant(cls, slug: str)
```

Look up a single variant by slug. Convenience over
``next(v for v in cls.variants() if v.slug == slug)``. An
unknown slug raises ``DepzError`` with the code ``not_found``
(the known variant slugs in its details).

#### DepthInferenceBase.input_size *(property)*

``(H, W)`` of the model's input: a network's compiled input
size; a classical matcher's, what it was constructed with.

#### DepthInferenceBase.label *(property)*

Human-readable label for UI / logs (e.g. ``"lightstereo on
openvino-CPU"``).

#### DepthInferenceBase.parallel_runs *(property)*

How many submitted inputs the model computes at the same time:
1, or its engine's (a Rockchip NPU with several cores runs one per
core). A stage reports it in its ``info()`` and a pipeline keeps one
more frame than this in flight by default.

#### DepthInferenceBase.engine_info

```python
engine_info(self) -> Optional[depz_camera_sdk_inference.RunningEngineInfo]
```

The engine the model runs on, as it really runs
(:class:`~depz_camera_sdk_inference.RunningEngineInfo`: the precision a
TensorRT plan computes in, its layers kept in FP32, its optimization
level); None for a model without an engine (a classical matcher).

#### DepthInferenceBase.control_set

```python
control_set(self, name: str, value: Any) -> Any
```

Apply one control update: look up descriptor, coerce + clamp by
``type``/``min``/``max``/``step``/``enum_values``, ``setattr``
onto ``_control_<name>``. Returns the value actually stored.

Subclasses override to add side effects (e.g. SGBM rebuilds
its matcher when controls change) — call ``super().control_set(...)``
for the coerce/store, then act on the new value.

#### DepthInferenceBase.warmup

```python
warmup(self) -> None
```

Pre-compile / pre-allocate. Default no-op (classical
models usually have nothing to warm); networks compile their
engine here.

#### DepthInferenceBase.abort

```python
abort(self) -> None
```

Abort the in-flight inference NOW (stop/cancel path).
Default no-op — classical models run synchronously; networks
delegate to the engine (see
:class:`~depz_camera_sdk_inference.engines.base.AbortedInference`).

#### DepthInferenceBase.shutdown

```python
shutdown(self, abandon: bool = False) -> None
```

Release native resources. Default no-op; override only when
a model holds GPU/NPU contexts. ``abandon=True`` (stop path)
must not block on in-flight work.

#### DepthInferenceBase.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### DepthInferenceBase.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### DepthInferenceBase.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

### NeuralInferenceBase

```python
class NeuralInferenceBase(engine: depz_camera_sdk_inference.engines.InferenceEngine) -> None
```

Engine + the pre/post-processing every network shares. Subclassed
by :class:`NeuralStereoInferenceBase` (two eyes in, disparity out)
and :class:`NeuralMonoInferenceBase` (one eye in, depth out), which
supply default :meth:`preprocess` / :meth:`postprocess`. A concrete
network class (under ``models/``) normally only sets class
attributes — :attr:`BLOB_MEAN` / :attr:`BLOB_SCALE`,
:attr:`OUTPUT_CHANNEL`, :attr:`INPUT_SIZE`, :attr:`OUTPUT_NAME` —
and overrides a method only where its network really differs.

#### NeuralInferenceBase.make_blob_params *(classmethod)*

```python
make_blob_params(cls) -> cv2.dnn.Image2BlobParams
```

The network's input recipe as ``cv2.dnn.Image2BlobParams``:
BGR uint8 HxWx3 → RGB, ``(x - BLOB_MEAN) * BLOB_SCALE``, NCHW
float32, no resize. A classmethod so tools can preprocess for a
network without building an engine:
``cv2.dnn.blobFromImageWithParams(img, cls.make_blob_params())``.

#### NeuralInferenceBase.engine_slug *(property)*

Engine slug (e.g. ``"openvino-CPU"``). Read from the engine
instance, which :func:`make_engine` stamps at construction.

#### NeuralInferenceBase.model_path *(property)*

Resolved absolute path of the .onnx file.

#### NeuralInferenceBase.input_size *(property)*

#### NeuralInferenceBase.label *(property)*

#### NeuralInferenceBase.parallel_runs *(property)*

#### NeuralInferenceBase.engine_info

```python
engine_info(self) -> Optional[depz_camera_sdk_inference.RunningEngineInfo]
```

#### NeuralInferenceBase.warmup

```python
warmup(self) -> None
```

#### NeuralInferenceBase.abort

```python
abort(self) -> None
```

#### NeuralInferenceBase.shutdown

```python
shutdown(self, abandon: bool = False) -> None
```

#### NeuralInferenceBase.preprocess

```python
preprocess(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray | None) -> tuple[numpy.ndarray, ...]
```

BGR canvas pair (uint8 HxWx3) → engine input blobs.

Returns NCHW float32 blobs in the order the model declares
its inputs. The stereo / mono bases implement the usual
``(left, right)`` / ``(left,)``; multi-stage networks (CREStereo
combined: 4 blobs) override.

#### NeuralInferenceBase.postprocess

```python
postprocess(self, raw_output: numpy.ndarray, canvas_layout: depz_camera_sdk.CanvasLayout) -> numpy.ndarray
```

Raw engine output → 2D map in canvas pixels
(``valid_h × valid_w`` float32, sliced to the unpadded region
of the canvas). Stereo subclasses return disparity; mono
subclasses return depth (or relative depth).

#### NeuralInferenceBase.submit

```python
submit(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray | None) -> depz_camera_sdk_inference.engines.InferenceFuture
```

#### NeuralInferenceBase.max_disparity_px *(property)*

The model's disparity ceiling in input pixels (the catalog's
``max_disparity_px``; :attr:`MAX_DISPARITY_PX` for a model outside
it); objects nearer than the matching distance come out wrong.

#### NeuralInferenceBase.depth_output *(property)*

What the model's depth is: ``"metric"`` or ``"relative_inverse"``
(the catalog's ``depth_output``; :attr:`DEPTH_OUTPUT` for a model
outside it).

#### NeuralInferenceBase.disparity_offset_verified *(property)*

Whether a disparity offset was measured to work with this model
(the catalog's ``disparity_offset_verified``;
:attr:`DISPARITY_OFFSET_VERIFIED` for a model outside it).

#### NeuralInferenceBase.set_intrinsics

```python
set_intrinsics(self, fx: float, fy: float, cx: float, cy: float) -> None
```

Push canvas-space intrinsics to the inference. Default
no-op — most backends don't need them (classical matchers,
relative-depth nets, stereo nets that already consume a
rectified pair).

Called by the stage whenever the canvas remap is rebuilt
(start, calibration update, fit-mode change). Focus-aware
monocular metric-depth networks (Metric3D) override to remember
them and scale their output to metric depth. On a
wide-angle camera's view window without a projection matrix
(cylinder, sphere, stereographic) ``fx`` / ``fy`` are its pixels per
radian at the centre (the focal length of a pinhole with the same
angular resolution there) and ``cx`` / ``cy`` its centre. All four are NaN when the canvas has no focal length at
all: forget the previous ones.

#### NeuralInferenceBase.variants *(classmethod)*

```python
variants(cls) -> tuple
```

Catalog of every supported variant (:class:`InferenceVariant`),
each bound to this inference's :data:`SLUG` (the cache layout, the
download flow and :func:`build_inference` need that back-pointer).
Pure — no I/O, cheap to recompute.

Do not override: declare the variants in :meth:`_variants`.

#### NeuralInferenceBase.get_variant *(classmethod)*

```python
get_variant(cls, slug: str)
```

Look up a single variant by slug. Convenience over
``next(v for v in cls.variants() if v.slug == slug)``. An
unknown slug raises ``DepzError`` with the code ``not_found``
(the known variant slugs in its details).

#### NeuralInferenceBase.control_set

```python
control_set(self, name: str, value: Any) -> Any
```

Apply one control update: look up descriptor, coerce + clamp by
``type``/``min``/``max``/``step``/``enum_values``, ``setattr``
onto ``_control_<name>``. Returns the value actually stored.

Subclasses override to add side effects (e.g. SGBM rebuilds
its matcher when controls change) — call ``super().control_set(...)``
for the coerce/store, then act on the new value.

#### NeuralInferenceBase.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### NeuralInferenceBase.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### NeuralInferenceBase.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

### NeuralStereoInferenceBase

```python
class NeuralStereoInferenceBase(engine: depz_camera_sdk_inference.engines.InferenceEngine) -> None
```

Stereo (disparity) inference backed by an ONNX/OpenVINO engine.

Defaults: both eyes go through the class's blob recipe
(:attr:`BLOB_MEAN` / :attr:`BLOB_SCALE`) into a two-input network;
the output map, cropped to the valid canvas region, is the
disparity in canvas pixels. The catalog's networks (``lightstereo``,
``crestereo-initial``, …) set class attributes and override only what differs.

Controls: ``consistency_check`` — the left-right check. The network
runs a second time on the mirrored pair and every pixel the two
passes disagree on (by more than ``consistency_tolerance`` pixels)
is dropped. It costs a second inference per frame and removes most
wrong pixels together with everything one eye cannot see: on
Middlebury crops 77–95 % of the wrong pixels and 12–25 % of the
correct ones.

**Runtime controls** — read via the attribute, set via the owner's `set_*` API:

| control | type | default | range / values | unit |
|---|---|---|---|---|
| `consistency_check` |  | `False` | — | — |
| `consistency_tolerance` |  | `1.0` | 0.25…8.0 step 0.25 | px |

#### NeuralStereoInferenceBase.submit

```python
submit(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray | None) -> depz_camera_sdk_inference.engines.InferenceFuture
```

#### NeuralStereoInferenceBase.preprocess

```python
preprocess(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray | None) -> tuple[numpy.ndarray, ...]
```

#### NeuralStereoInferenceBase.postprocess

```python
postprocess(self, raw_output: numpy.ndarray, canvas_layout: depz_camera_sdk.CanvasLayout) -> numpy.ndarray
```

#### NeuralStereoInferenceBase.make_blob_params *(classmethod)*

```python
make_blob_params(cls) -> cv2.dnn.Image2BlobParams
```

The network's input recipe as ``cv2.dnn.Image2BlobParams``:
BGR uint8 HxWx3 → RGB, ``(x - BLOB_MEAN) * BLOB_SCALE``, NCHW
float32, no resize. A classmethod so tools can preprocess for a
network without building an engine:
``cv2.dnn.blobFromImageWithParams(img, cls.make_blob_params())``.

#### NeuralStereoInferenceBase.engine_slug *(property)*

Engine slug (e.g. ``"openvino-CPU"``). Read from the engine
instance, which :func:`make_engine` stamps at construction.

#### NeuralStereoInferenceBase.model_path *(property)*

Resolved absolute path of the .onnx file.

#### NeuralStereoInferenceBase.input_size *(property)*

#### NeuralStereoInferenceBase.label *(property)*

#### NeuralStereoInferenceBase.parallel_runs *(property)*

#### NeuralStereoInferenceBase.engine_info

```python
engine_info(self) -> Optional[depz_camera_sdk_inference.RunningEngineInfo]
```

#### NeuralStereoInferenceBase.warmup

```python
warmup(self) -> None
```

#### NeuralStereoInferenceBase.abort

```python
abort(self) -> None
```

#### NeuralStereoInferenceBase.shutdown

```python
shutdown(self, abandon: bool = False) -> None
```

#### NeuralStereoInferenceBase.max_disparity_px *(property)*

The model's disparity ceiling in input pixels (the catalog's
``max_disparity_px``; :attr:`MAX_DISPARITY_PX` for a model outside
it); objects nearer than the matching distance come out wrong.

#### NeuralStereoInferenceBase.depth_output *(property)*

What the model's depth is: ``"metric"`` or ``"relative_inverse"``
(the catalog's ``depth_output``; :attr:`DEPTH_OUTPUT` for a model
outside it).

#### NeuralStereoInferenceBase.disparity_offset_verified *(property)*

Whether a disparity offset was measured to work with this model
(the catalog's ``disparity_offset_verified``;
:attr:`DISPARITY_OFFSET_VERIFIED` for a model outside it).

#### NeuralStereoInferenceBase.set_intrinsics

```python
set_intrinsics(self, fx: float, fy: float, cx: float, cy: float) -> None
```

Push canvas-space intrinsics to the inference. Default
no-op — most backends don't need them (classical matchers,
relative-depth nets, stereo nets that already consume a
rectified pair).

Called by the stage whenever the canvas remap is rebuilt
(start, calibration update, fit-mode change). Focus-aware
monocular metric-depth networks (Metric3D) override to remember
them and scale their output to metric depth. On a
wide-angle camera's view window without a projection matrix
(cylinder, sphere, stereographic) ``fx`` / ``fy`` are its pixels per
radian at the centre (the focal length of a pinhole with the same
angular resolution there) and ``cx`` / ``cy`` its centre. All four are NaN when the canvas has no focal length at
all: forget the previous ones.

#### NeuralStereoInferenceBase.variants *(classmethod)*

```python
variants(cls) -> tuple
```

Catalog of every supported variant (:class:`InferenceVariant`),
each bound to this inference's :data:`SLUG` (the cache layout, the
download flow and :func:`build_inference` need that back-pointer).
Pure — no I/O, cheap to recompute.

Do not override: declare the variants in :meth:`_variants`.

#### NeuralStereoInferenceBase.get_variant *(classmethod)*

```python
get_variant(cls, slug: str)
```

Look up a single variant by slug. Convenience over
``next(v for v in cls.variants() if v.slug == slug)``. An
unknown slug raises ``DepzError`` with the code ``not_found``
(the known variant slugs in its details).

#### NeuralStereoInferenceBase.control_set

```python
control_set(self, name: str, value: Any) -> Any
```

Apply one control update: look up descriptor, coerce + clamp by
``type``/``min``/``max``/``step``/``enum_values``, ``setattr``
onto ``_control_<name>``. Returns the value actually stored.

Subclasses override to add side effects (e.g. SGBM rebuilds
its matcher when controls change) — call ``super().control_set(...)``
for the coerce/store, then act on the new value.

#### NeuralStereoInferenceBase.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### NeuralStereoInferenceBase.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### NeuralStereoInferenceBase.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

### NeuralMonoInferenceBase

```python
class NeuralMonoInferenceBase(engine: depz_camera_sdk_inference.engines.InferenceEngine) -> None
```

Monocular-depth base.

Defaults: the left eye goes through the class's blob recipe into a
single-input network (the right canvas is ignored — ``None`` on the
mono pipeline path); the output map, cropped to the valid canvas
region and passed through the depth affine, is the depth.

The two controls ``depth_scale`` and ``depth_offset`` apply
``scale·raw + offset`` (defaults 1.0 / 0.0 — a no-op). Tune them
once you know one reference distance.

**Runtime controls** — read via the attribute, set via the owner's `set_*` API:

| control | type | default | range / values | unit |
|---|---|---|---|---|
| `depth_scale` |  | `1.0` | 0.001…1000.0 | — |
| `depth_offset` |  | `0.0` | -100.0…100.0 | m |

#### NeuralMonoInferenceBase.preprocess

```python
preprocess(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray | None) -> tuple[numpy.ndarray, ...]
```

#### NeuralMonoInferenceBase.postprocess

```python
postprocess(self, raw_output: numpy.ndarray, canvas_layout: depz_camera_sdk.CanvasLayout) -> numpy.ndarray
```

#### NeuralMonoInferenceBase.make_blob_params *(classmethod)*

```python
make_blob_params(cls) -> cv2.dnn.Image2BlobParams
```

The network's input recipe as ``cv2.dnn.Image2BlobParams``:
BGR uint8 HxWx3 → RGB, ``(x - BLOB_MEAN) * BLOB_SCALE``, NCHW
float32, no resize. A classmethod so tools can preprocess for a
network without building an engine:
``cv2.dnn.blobFromImageWithParams(img, cls.make_blob_params())``.

#### NeuralMonoInferenceBase.engine_slug *(property)*

Engine slug (e.g. ``"openvino-CPU"``). Read from the engine
instance, which :func:`make_engine` stamps at construction.

#### NeuralMonoInferenceBase.model_path *(property)*

Resolved absolute path of the .onnx file.

#### NeuralMonoInferenceBase.input_size *(property)*

#### NeuralMonoInferenceBase.label *(property)*

#### NeuralMonoInferenceBase.parallel_runs *(property)*

#### NeuralMonoInferenceBase.engine_info

```python
engine_info(self) -> Optional[depz_camera_sdk_inference.RunningEngineInfo]
```

#### NeuralMonoInferenceBase.warmup

```python
warmup(self) -> None
```

#### NeuralMonoInferenceBase.abort

```python
abort(self) -> None
```

#### NeuralMonoInferenceBase.shutdown

```python
shutdown(self, abandon: bool = False) -> None
```

#### NeuralMonoInferenceBase.submit

```python
submit(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray | None) -> depz_camera_sdk_inference.engines.InferenceFuture
```

#### NeuralMonoInferenceBase.max_disparity_px *(property)*

The model's disparity ceiling in input pixels (the catalog's
``max_disparity_px``; :attr:`MAX_DISPARITY_PX` for a model outside
it); objects nearer than the matching distance come out wrong.

#### NeuralMonoInferenceBase.depth_output *(property)*

What the model's depth is: ``"metric"`` or ``"relative_inverse"``
(the catalog's ``depth_output``; :attr:`DEPTH_OUTPUT` for a model
outside it).

#### NeuralMonoInferenceBase.disparity_offset_verified *(property)*

Whether a disparity offset was measured to work with this model
(the catalog's ``disparity_offset_verified``;
:attr:`DISPARITY_OFFSET_VERIFIED` for a model outside it).

#### NeuralMonoInferenceBase.set_intrinsics

```python
set_intrinsics(self, fx: float, fy: float, cx: float, cy: float) -> None
```

Push canvas-space intrinsics to the inference. Default
no-op — most backends don't need them (classical matchers,
relative-depth nets, stereo nets that already consume a
rectified pair).

Called by the stage whenever the canvas remap is rebuilt
(start, calibration update, fit-mode change). Focus-aware
monocular metric-depth networks (Metric3D) override to remember
them and scale their output to metric depth. On a
wide-angle camera's view window without a projection matrix
(cylinder, sphere, stereographic) ``fx`` / ``fy`` are its pixels per
radian at the centre (the focal length of a pinhole with the same
angular resolution there) and ``cx`` / ``cy`` its centre. All four are NaN when the canvas has no focal length at
all: forget the previous ones.

#### NeuralMonoInferenceBase.variants *(classmethod)*

```python
variants(cls) -> tuple
```

Catalog of every supported variant (:class:`InferenceVariant`),
each bound to this inference's :data:`SLUG` (the cache layout, the
download flow and :func:`build_inference` need that back-pointer).
Pure — no I/O, cheap to recompute.

Do not override: declare the variants in :meth:`_variants`.

#### NeuralMonoInferenceBase.get_variant *(classmethod)*

```python
get_variant(cls, slug: str)
```

Look up a single variant by slug. Convenience over
``next(v for v in cls.variants() if v.slug == slug)``. An
unknown slug raises ``DepzError`` with the code ``not_found``
(the known variant slugs in its details).

#### NeuralMonoInferenceBase.control_set

```python
control_set(self, name: str, value: Any) -> Any
```

Apply one control update: look up descriptor, coerce + clamp by
``type``/``min``/``max``/``step``/``enum_values``, ``setattr``
onto ``_control_<name>``. Returns the value actually stored.

Subclasses override to add side effects (e.g. SGBM rebuilds
its matcher when controls change) — call ``super().control_set(...)``
for the coerce/store, then act on the new value.

#### NeuralMonoInferenceBase.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### NeuralMonoInferenceBase.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### NeuralMonoInferenceBase.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

### ClassicStereoInferenceBase

```python
class ClassicStereoInferenceBase(canvas_size: tuple[int, int]) -> None
```

Common scaffolding for OpenCV block matchers
(:class:`SgbmInference`, :class:`StereoBMInference`).

Subclasses implement :meth:`_rebuild_matcher` (build / re-build
the cv2 matcher from the current attribute values) and
:meth:`controls` (the runtime control descriptor list). Everything
else — fixed canvas size, grayscale conversion, sync future,
int16-to-pixel cast, postprocess crop, set() rebuild trigger —
is shared here.

#### ClassicStereoInferenceBase.input_size *(property)*

#### ClassicStereoInferenceBase.submit

```python
submit(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray) -> depz_camera_sdk_inference.engines.InferenceFuture
```

#### ClassicStereoInferenceBase.postprocess

```python
postprocess(self, raw_output: numpy.ndarray, canvas_layout: depz_camera_sdk.CanvasLayout) -> numpy.ndarray
```

#### ClassicStereoInferenceBase.control_set

```python
control_set(self, name: str, value: Any) -> Any
```

#### ClassicStereoInferenceBase.max_disparity_px *(property)*

The model's disparity ceiling in input pixels (the catalog's
``max_disparity_px``; :attr:`MAX_DISPARITY_PX` for a model outside
it); objects nearer than the matching distance come out wrong.

#### ClassicStereoInferenceBase.depth_output *(property)*

What the model's depth is: ``"metric"`` or ``"relative_inverse"``
(the catalog's ``depth_output``; :attr:`DEPTH_OUTPUT` for a model
outside it).

#### ClassicStereoInferenceBase.disparity_offset_verified *(property)*

Whether a disparity offset was measured to work with this model
(the catalog's ``disparity_offset_verified``;
:attr:`DISPARITY_OFFSET_VERIFIED` for a model outside it).

#### ClassicStereoInferenceBase.set_intrinsics

```python
set_intrinsics(self, fx: float, fy: float, cx: float, cy: float) -> None
```

Push canvas-space intrinsics to the inference. Default
no-op — most backends don't need them (classical matchers,
relative-depth nets, stereo nets that already consume a
rectified pair).

Called by the stage whenever the canvas remap is rebuilt
(start, calibration update, fit-mode change). Focus-aware
monocular metric-depth networks (Metric3D) override to remember
them and scale their output to metric depth. On a
wide-angle camera's view window without a projection matrix
(cylinder, sphere, stereographic) ``fx`` / ``fy`` are its pixels per
radian at the centre (the focal length of a pinhole with the same
angular resolution there) and ``cx`` / ``cy`` its centre. All four are NaN when the canvas has no focal length at
all: forget the previous ones.

#### ClassicStereoInferenceBase.variants *(classmethod)*

```python
variants(cls) -> tuple
```

Catalog of every supported variant (:class:`InferenceVariant`),
each bound to this inference's :data:`SLUG` (the cache layout, the
download flow and :func:`build_inference` need that back-pointer).
Pure — no I/O, cheap to recompute.

Do not override: declare the variants in :meth:`_variants`.

#### ClassicStereoInferenceBase.get_variant *(classmethod)*

```python
get_variant(cls, slug: str)
```

Look up a single variant by slug. Convenience over
``next(v for v in cls.variants() if v.slug == slug)``. An
unknown slug raises ``DepzError`` with the code ``not_found``
(the known variant slugs in its details).

#### ClassicStereoInferenceBase.label *(property)*

Human-readable label for UI / logs (e.g. ``"lightstereo on
openvino-CPU"``).

#### ClassicStereoInferenceBase.parallel_runs *(property)*

How many submitted inputs the model computes at the same time:
1, or its engine's (a Rockchip NPU with several cores runs one per
core). A stage reports it in its ``info()`` and a pipeline keeps one
more frame than this in flight by default.

#### ClassicStereoInferenceBase.engine_info

```python
engine_info(self) -> Optional[depz_camera_sdk_inference.RunningEngineInfo]
```

The engine the model runs on, as it really runs
(:class:`~depz_camera_sdk_inference.RunningEngineInfo`: the precision a
TensorRT plan computes in, its layers kept in FP32, its optimization
level); None for a model without an engine (a classical matcher).

#### ClassicStereoInferenceBase.warmup

```python
warmup(self) -> None
```

Pre-compile / pre-allocate. Default no-op (classical
models usually have nothing to warm); networks compile their
engine here.

#### ClassicStereoInferenceBase.abort

```python
abort(self) -> None
```

Abort the in-flight inference NOW (stop/cancel path).
Default no-op — classical models run synchronously; networks
delegate to the engine (see
:class:`~depz_camera_sdk_inference.engines.base.AbortedInference`).

#### ClassicStereoInferenceBase.shutdown

```python
shutdown(self, abandon: bool = False) -> None
```

Release native resources. Default no-op; override only when
a model holds GPU/NPU contexts. ``abandon=True`` (stop path)
must not block on in-flight work.

#### ClassicStereoInferenceBase.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### ClassicStereoInferenceBase.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### ClassicStereoInferenceBase.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

### StereoPairOutput

```python
class StereoPairOutput(left: numpy.ndarray, mirrored: numpy.ndarray, tolerance_px: float = 1.0) -> None
```

What a stereo network returns for one frame when the left-right
check is on: the ordinary output and the output for the mirrored
pair (right eye mirrored as "left", left eye mirrored as "right"),
which is the right eye's disparity map, mirrored. The pipeline
compares the two and drops the pixels they disagree on.

### IMAGENET_BLOB_MEAN

`tuple` constant.

### IMAGENET_BLOB_SCALE

`tuple` constant.

### plan_region

```python
plan_region(roi, *, inference: str, variant: str, eye_size: tuple[int, int], engine: Optional[str] = None, full_size: Optional[tuple[int, int]] = None) -> depz_camera_sdk_depth.RegionPlan
```

What a pipeline is built with to run the model on a region (a :class:`RegionPlan`):
the region, the model input that holds it, and what the plan made of the rectangle.

``roi``: ``{x, y, w, h}`` (or a 4-tuple, or an :class:`InferenceRoi`), fractions of the
rectified frame; ``None`` for the whole frame. ``inference`` / ``variant``: the model
(``models.json`` slug and variant); ``engine``: its engine slug (``None``: the engine
:func:`~depz_camera_sdk_inference.build_inference` would take for the variant on this host);
``eye_size``: ``(width, height)`` of one camera eye - only its aspect ratio matters.
``full_size``: the model input ``(H, W)`` the whole frame runs at (the density of the
region); ``None``: the whole frame's own (the variant's size, turned for portrait eyes).

``roi=None``: the whole frame - ``region`` ``None``, ``model_input`` the variant's own size
(``None``) or the portrait one for a portrait eye (one call gives the model input for the
whole frame and a region alike). A rectangle: ``region`` and the ``model_input`` that holds
it - ``DepthStage(model, region=plan.region)`` with a model built at ``plan.model_input``
(``build_inference(..., input_size=plan.model_input)``) runs the region - unless the plan
refuses it (``region`` ``None``, the whole frame):

* :attr:`RegionStatus.NO_SMALLER_SIZE`: the model runs only at listed sizes, none smaller
  than the whole frame's; ``model_input`` ``None``;
* :attr:`RegionStatus.NO_INPUT_SIZE`: the model declares no input size; ``model_input``
  ``None``.

### RegionPlan

```python
class RegionPlan(status: depz_camera_sdk_depth.RegionStatus, region: Optional[depz_camera_sdk.InferenceRoi], model_input: Optional[tuple[int, int]]) -> None
```

The result of :func:`plan_region`: what a pipeline is built with to run the model on a
region (C: ``depz_region_plan_t``).

### RegionStatus

```python
class RegionStatus(*values)
```

What a region plan made of the rectangle (:attr:`RegionPlan.status`). The ids are
frozen (``contracts/region/region_status.json``; C: ``depz_region_status``).

### input_size_for_eye

```python
input_size_for_eye(model: str, variant: str, eye_size: tuple[int, int], engine: Optional[str] = None) -> Optional[tuple[int, int]]
```

The model input ``(H, W)`` to build ``variant`` with for the whole frame of a camera whose
eye is ``eye_size`` ``(width, height)`` - pass it as ``input_size`` to
:func:`~depz_camera_sdk_inference.build_inference`; ``None`` = the variant's own size.

The catalog's sizes are landscape (wider than high), like the eyes of most cameras: for a
landscape (or square) eye the answer is ``None``. A portrait eye - a camera with turned
sensors, a Varius V, delivers 720x1280 eyes - gets a portrait input of the same pixel count:
the variant's size turned (640x384 -> 384x640) where the model takes any size
(``input_size_support`` ``"any"``: classical matchers, networks with a free-size file on an
engine that pins it). A model that runs only at listed sizes takes the nearest listed
portrait size; without one it keeps its own landscape size, into which the portrait frame is
fitted with bars on both sides (valid, at a lower pixel density).

### region_limits

```python
region_limits() -> dict
```

The region size limits (pixels at the model's density) and the margin rule.

### SgbmInference

```python
class SgbmInference(canvas_size: tuple[int, int])
```

Classical Semi-Global Block Matching (cv2.StereoSGBM).

Construction takes only the canvas size; every matcher parameter
is a runtime control seeded from its descriptor default::

    inf = SgbmInference(canvas_size=(360, 640))
    # Tune controls at runtime via the pipeline:
    pipe.controls("inference").set("num_disparities", 128)
    pipe.controls("inference").set("block_size", 7)

**Runtime controls** — read via the attribute, set via the owner's `set_*` API:

| control | type | default | range / values | unit |
|---|---|---|---|---|
| `min_disparity` |  | `0` | -128…128 step 1 | px |
| `num_disparities` |  | `128` | 16…512 step 16 | px |
| `block_size` |  | `5` | 3…21 step 2 | px |
| `P1` |  | `0` | 0…4096 step 1 | — |
| `P2` |  | `0` | 0…16384 step 1 | — |
| `disp12_max_diff` |  | `1` | -1…32 step 1 | — |
| `uniqueness_ratio` |  | `10` | 0…50 step 1 | % |
| `speckle_window_size` |  | `100` | 0…400 step 1 | — |
| `speckle_range` |  | `2` | 0…32 step 1 | — |
| `pre_filter_cap` |  | `63` | 0…63 step 1 | — |
| `mode` |  | `2` | `0`, `1`, `2`, `3` | — |

#### SgbmInference.label *(property)*

#### SgbmInference.input_size *(property)*

#### SgbmInference.submit

```python
submit(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray) -> depz_camera_sdk_inference.engines.InferenceFuture
```

#### SgbmInference.postprocess

```python
postprocess(self, raw_output: numpy.ndarray, canvas_layout: depz_camera_sdk.CanvasLayout) -> numpy.ndarray
```

#### SgbmInference.control_set

```python
control_set(self, name: str, value: Any) -> Any
```

#### SgbmInference.max_disparity_px *(property)*

The model's disparity ceiling in input pixels (the catalog's
``max_disparity_px``; :attr:`MAX_DISPARITY_PX` for a model outside
it); objects nearer than the matching distance come out wrong.

#### SgbmInference.depth_output *(property)*

What the model's depth is: ``"metric"`` or ``"relative_inverse"``
(the catalog's ``depth_output``; :attr:`DEPTH_OUTPUT` for a model
outside it).

#### SgbmInference.disparity_offset_verified *(property)*

Whether a disparity offset was measured to work with this model
(the catalog's ``disparity_offset_verified``;
:attr:`DISPARITY_OFFSET_VERIFIED` for a model outside it).

#### SgbmInference.set_intrinsics

```python
set_intrinsics(self, fx: float, fy: float, cx: float, cy: float) -> None
```

Push canvas-space intrinsics to the inference. Default
no-op — most backends don't need them (classical matchers,
relative-depth nets, stereo nets that already consume a
rectified pair).

Called by the stage whenever the canvas remap is rebuilt
(start, calibration update, fit-mode change). Focus-aware
monocular metric-depth networks (Metric3D) override to remember
them and scale their output to metric depth. On a
wide-angle camera's view window without a projection matrix
(cylinder, sphere, stereographic) ``fx`` / ``fy`` are its pixels per
radian at the centre (the focal length of a pinhole with the same
angular resolution there) and ``cx`` / ``cy`` its centre. All four are NaN when the canvas has no focal length at
all: forget the previous ones.

#### SgbmInference.variants *(classmethod)*

```python
variants(cls) -> tuple
```

Catalog of every supported variant (:class:`InferenceVariant`),
each bound to this inference's :data:`SLUG` (the cache layout, the
download flow and :func:`build_inference` need that back-pointer).
Pure — no I/O, cheap to recompute.

Do not override: declare the variants in :meth:`_variants`.

#### SgbmInference.get_variant *(classmethod)*

```python
get_variant(cls, slug: str)
```

Look up a single variant by slug. Convenience over
``next(v for v in cls.variants() if v.slug == slug)``. An
unknown slug raises ``DepzError`` with the code ``not_found``
(the known variant slugs in its details).

#### SgbmInference.parallel_runs *(property)*

How many submitted inputs the model computes at the same time:
1, or its engine's (a Rockchip NPU with several cores runs one per
core). A stage reports it in its ``info()`` and a pipeline keeps one
more frame than this in flight by default.

#### SgbmInference.engine_info

```python
engine_info(self) -> Optional[depz_camera_sdk_inference.RunningEngineInfo]
```

The engine the model runs on, as it really runs
(:class:`~depz_camera_sdk_inference.RunningEngineInfo`: the precision a
TensorRT plan computes in, its layers kept in FP32, its optimization
level); None for a model without an engine (a classical matcher).

#### SgbmInference.warmup

```python
warmup(self) -> None
```

Pre-compile / pre-allocate. Default no-op (classical
models usually have nothing to warm); networks compile their
engine here.

#### SgbmInference.abort

```python
abort(self) -> None
```

Abort the in-flight inference NOW (stop/cancel path).
Default no-op — classical models run synchronously; networks
delegate to the engine (see
:class:`~depz_camera_sdk_inference.engines.base.AbortedInference`).

#### SgbmInference.shutdown

```python
shutdown(self, abandon: bool = False) -> None
```

Release native resources. Default no-op; override only when
a model holds GPU/NPU contexts. ``abandon=True`` (stop path)
must not block on in-flight work.

#### SgbmInference.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### SgbmInference.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### SgbmInference.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

### StereoBMInference

```python
class StereoBMInference(canvas_size: tuple[int, int])
```

Classical block matching (cv2.StereoBM).

Construction takes only the canvas size; every matcher parameter
is a runtime control seeded from its descriptor default::

    inf = StereoBMInference(canvas_size=(360, 640))
    pipe.controls("inference").set("num_disparities", 96)
    pipe.controls("inference").set("block_size", 9)

**Runtime controls** — read via the attribute, set via the owner's `set_*` API:

| control | type | default | range / values | unit |
|---|---|---|---|---|
| `min_disparity` |  | `0` | -128…128 step 1 | px |
| `num_disparities` |  | `96` | 16…512 step 16 | px |
| `block_size` |  | `9` | 5…51 step 2 | px |
| `pre_filter_type` |  | `1` | `0`, `1` | — |
| `pre_filter_size` |  | `9` | 5…51 step 2 | px |
| `pre_filter_cap` |  | `31` | 1…63 step 1 | — |
| `texture_threshold` |  | `10` | 0…2000 step 1 | — |
| `uniqueness_ratio` |  | `15` | 0…50 step 1 | % |
| `speckle_window_size` |  | `100` | 0…400 step 1 | — |
| `speckle_range` |  | `2` | 0…32 step 1 | — |
| `disp12_max_diff` |  | `-1` | -1…32 step 1 | — |

#### StereoBMInference.label *(property)*

#### StereoBMInference.input_size *(property)*

#### StereoBMInference.submit

```python
submit(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray) -> depz_camera_sdk_inference.engines.InferenceFuture
```

#### StereoBMInference.postprocess

```python
postprocess(self, raw_output: numpy.ndarray, canvas_layout: depz_camera_sdk.CanvasLayout) -> numpy.ndarray
```

#### StereoBMInference.control_set

```python
control_set(self, name: str, value: Any) -> Any
```

#### StereoBMInference.max_disparity_px *(property)*

The model's disparity ceiling in input pixels (the catalog's
``max_disparity_px``; :attr:`MAX_DISPARITY_PX` for a model outside
it); objects nearer than the matching distance come out wrong.

#### StereoBMInference.depth_output *(property)*

What the model's depth is: ``"metric"`` or ``"relative_inverse"``
(the catalog's ``depth_output``; :attr:`DEPTH_OUTPUT` for a model
outside it).

#### StereoBMInference.disparity_offset_verified *(property)*

Whether a disparity offset was measured to work with this model
(the catalog's ``disparity_offset_verified``;
:attr:`DISPARITY_OFFSET_VERIFIED` for a model outside it).

#### StereoBMInference.set_intrinsics

```python
set_intrinsics(self, fx: float, fy: float, cx: float, cy: float) -> None
```

Push canvas-space intrinsics to the inference. Default
no-op — most backends don't need them (classical matchers,
relative-depth nets, stereo nets that already consume a
rectified pair).

Called by the stage whenever the canvas remap is rebuilt
(start, calibration update, fit-mode change). Focus-aware
monocular metric-depth networks (Metric3D) override to remember
them and scale their output to metric depth. On a
wide-angle camera's view window without a projection matrix
(cylinder, sphere, stereographic) ``fx`` / ``fy`` are its pixels per
radian at the centre (the focal length of a pinhole with the same
angular resolution there) and ``cx`` / ``cy`` its centre. All four are NaN when the canvas has no focal length at
all: forget the previous ones.

#### StereoBMInference.variants *(classmethod)*

```python
variants(cls) -> tuple
```

Catalog of every supported variant (:class:`InferenceVariant`),
each bound to this inference's :data:`SLUG` (the cache layout, the
download flow and :func:`build_inference` need that back-pointer).
Pure — no I/O, cheap to recompute.

Do not override: declare the variants in :meth:`_variants`.

#### StereoBMInference.get_variant *(classmethod)*

```python
get_variant(cls, slug: str)
```

Look up a single variant by slug. Convenience over
``next(v for v in cls.variants() if v.slug == slug)``. An
unknown slug raises ``DepzError`` with the code ``not_found``
(the known variant slugs in its details).

#### StereoBMInference.parallel_runs *(property)*

How many submitted inputs the model computes at the same time:
1, or its engine's (a Rockchip NPU with several cores runs one per
core). A stage reports it in its ``info()`` and a pipeline keeps one
more frame than this in flight by default.

#### StereoBMInference.engine_info

```python
engine_info(self) -> Optional[depz_camera_sdk_inference.RunningEngineInfo]
```

The engine the model runs on, as it really runs
(:class:`~depz_camera_sdk_inference.RunningEngineInfo`: the precision a
TensorRT plan computes in, its layers kept in FP32, its optimization
level); None for a model without an engine (a classical matcher).

#### StereoBMInference.warmup

```python
warmup(self) -> None
```

Pre-compile / pre-allocate. Default no-op (classical
models usually have nothing to warm); networks compile their
engine here.

#### StereoBMInference.abort

```python
abort(self) -> None
```

Abort the in-flight inference NOW (stop/cancel path).
Default no-op — classical models run synchronously; networks
delegate to the engine (see
:class:`~depz_camera_sdk_inference.engines.base.AbortedInference`).

#### StereoBMInference.shutdown

```python
shutdown(self, abandon: bool = False) -> None
```

Release native resources. Default no-op; override only when
a model holds GPU/NPU contexts. ``abandon=True`` (stop path)
must not block on in-flight work.

#### StereoBMInference.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### StereoBMInference.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### StereoBMInference.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

## Calibration

### Calibration

```python
class Calibration(*, canvas_fit_mode: str | None = None) -> None
```

Calibration: rectifier + canvas-fit remap + depth/cloud projection.

Supports both stereo (two-camera) and mono (single-camera) wire
payloads — see :attr:`is_stereo`. On the mono path the right-eye
fields and extrinsics stay ``None`` and the depth projection is
expected to come from a monocular depth inference rather than from
:meth:`disparity_to_depth`.

Concrete subclasses register a stable :attr:`POLYMORPHIC_NAME`
(the cereal lens-model identifier) and declare their own
lens-specific controls (``rectify_alpha``, FoVs, ...) as typed control
class attributes. The shared :attr:`canvas_fit_mode` control lives
here on the base, so every subclass inherits it.

Runtime params follow the same descriptor pattern as
:class:`~depz_camera_sdk_depth.filters.Filter` and
:class:`~depz_camera_sdk_depth.DepthInferenceBase` — each is a
:class:`~depz_camera_sdk._controls.Control` (with kind / min / max / step /
enum_values / unit / label). :meth:`control_set` (ControlOwner contract,
overridden here) coerces + stores via the descriptor and triggers
:meth:`_compute_rectification` (or canvas remap invalidation, for
``canvas_fit_mode``). Subclasses override only when they need
sentinel handling or other special semantics.

All subclasses share the persistence shape, dispatch, canvas-fit
math, and depth-projection math — that all lives on this base.

**Runtime controls** — read via the attribute, set via the owner's `set_*` API:

| control | type | default | range / values | unit |
|---|---|---|---|---|
| `canvas_fit_mode` |  | `fit-with-padding-middle` | `fit-with-padding-middle`, `fit-with-padding-upper-left`, `fill-with-cropping` | — |

#### Calibration.from_json *(classmethod)*

```python
from_json(cls, text: str | bytes) -> depz_camera_sdk.Calibration
```

Read a calibration from the SDK's calibration JSON
(``contracts/calibration/sdk_json.md``, schema ``sdk_json.schema.json``):
``{"cameras": [...], <controls>}`` with one camera (mono) or two
(stereo: left, then right), the lens model named by the first
camera's ``polymorphic_name``. Called on :class:`Calibration` it
picks the class of that lens model; on a lens model's class it reads
that model only.

Raises :class:`~depz_camera_sdk.DepzError` ``calibration_malformed``
for text that is not such a calibration.

#### Calibration.to_json

```python
to_json(self) -> str
```

This calibration as the SDK's calibration JSON (what
:meth:`from_json` reads back): the controls, then ``cameras``.

#### Calibration.rescaled

```python
rescaled(self, width: int, height: int) -> depz_camera_sdk.Calibration
```

A new calibration for frames of ``width`` x ``height`` per eye,
the same aspect ratio as :attr:`image_size`: fx, fy times
s = width / image width, cx' = (cx + 0.5) * s - 0.5 (cy alike: pixel
centres at whole coordinates); the distortion, the rotation and the
translation do not change. This calibration is not changed.

Raises :class:`~depz_camera_sdk.DepzError` ``invalid_argument`` when
the aspect ratio differs.

#### Calibration.lens_model *(property)*

The lens model of this calibration (:class:`LensModel`). An OpenCV
calibration whose k4, k5, k6 are exactly 0 in every eye is
:attr:`LensModel.OPENCV5` (the storage codec's rule), any other
:attr:`LensModel.OPENCV8`.

#### Calibration.is_stereo *(property)*

True when the calibration was built from two cameras (left +
right, baseline + transform). False for a single-camera (mono)
calibration — no right-eye intrinsics, no baseline. Mono
pipelines route depth from the inference instead of computing
it via :meth:`disparity_to_depth`.

#### Calibration.baseline_m *(property)*

The distance between the rectified eyes (m); 0 for a mono calibration.

#### Calibration.focal_native_px *(property)*

#### Calibration.eye_rectification

```python
eye_rectification(self, eye: str = 'left') -> depz_camera_sdk.EyeRectification
```

An eye of a pinhole calibration (OpenCV5 / OpenCV8) as OpenCV names its calibration,
at the calibration's image size: ``K`` the raw eye's camera matrix, ``D`` its
k1 k2 p1 p2 k3 k4 k5 k6, ``R`` the rotation that rectifies it and ``P`` its rectified
projection (cv2.stereoRectify's R1 / P1, R2 / P2; mono: identity and K | 0).
``cv2.initUndistortRectifyMap(K, D, R, P, size)`` rectifies the raw eye at the raw size;
the canvas's own projection (scaled, padded) replaces ``P`` for the canvas.
The canvas's remap of an OpenCV calibration repeats the eye's edge pixels where the canvas
reaches past them (``cv2.BORDER_REPLICATE``; C: ``depz_canvas_layout_t.is_border_replicate``):
remap with that border to get the packet's rectified images exactly.
A wide-angle lens has no such model: :class:`DepzError` UNAVAILABLE; the right eye of a
mono calibration: INVALID_ARGUMENT.

#### Calibration.range_factor_m

```python
range_factor_m(self, rectify_alpha: Optional[float] = None) -> Optional[float]
```

``focal · baseline / frame width`` in metres — the one number that turns a stereo
model's pixel limits into distances at any frame size (the focal length scales with the
frame): ``depth = range_factor_m · frame_width / disparity``; at a
model's largest and smallest usable disparity, the nearest and farthest usable distance.

The focal length is the RECTIFIED one, which depends on ``rectify_alpha``: given, the
factor a pipeline rectifying with that value will have (``-1``: automatic); ``None``: as
this calibration is set. This calibration is not changed. ``None`` for a mono
calibration or one without a usable geometry.

#### Calibration.control_set

```python
control_set(self, key: str, value: Any) -> Any
```

Update one named runtime control and rebuild geometry. Same
side-effect-on-control_set pattern as :class:`Filter` /
:class:`~depz_camera_sdk_depth.DepthInferenceBase` — base impl coerces and stores, this
override layers on the geometry rebuild.

Side-effect dispatch: :meth:`_compute_rectification` for numeric
controls, canvas-state invalidation for ``canvas_fit_mode`` (caller
rebuilds the remap separately, since canvas size also varies).

Subclasses override only when they need special semantics
(sentinels, cross-control constraints) — call ``super().control_set``
for the unaffected branches.

A packet's calibration (:attr:`FramePacket.calibration`) is read-only:
:class:`DepzError` INVALID_STATE.

#### Calibration.view_coverage

```python
view_coverage(self, h_fov_deg: float, width: int, height: int, *, azimuth_deg: float = 0.0, elevation_deg: float = 0.0) -> Optional[float]
```

The ``coverage`` (0 to 1) of the view window that is ``h_fov_deg`` degrees across
(through its centre, at ``azimuth_deg`` / ``elevation_deg``) on a canvas of
``width`` x ``height``: the largest window not wider than that, in the default
projection. 1.0 when even the lens's whole field is not wider; ``None`` for a
pinhole calibration, which has no view window. Raises ``INVALID_ARGUMENT`` for an
angle that is not a positive number or a canvas of no pixels.

#### Calibration.view_direction_of_raw

```python
view_direction_of_raw(self, x: float, y: float, *, eye: str = 'left') -> Optional[tuple[float, float]]
```

``(azimuth_deg, elevation_deg)`` of the view window pointed at what the raw
pixel ``(x, y)`` of ``eye`` (``"left"`` or ``"right"``) sees: the inverse of the lens
model (NaN, NaN where it sees nothing). What a click on the raw frame turns the
window to (:class:`~depz_camera_sdk.ViewRequest`'s ``azimuth_deg`` /
``elevation_deg``). ``None`` for a pinhole calibration, which has no view window.
Raises ``INVALID_ARGUMENT`` for a coordinate that is not a finite number, an eye
that is neither, or the right eye of a mono calibration.

#### Calibration.disparity_to_depth

```python
disparity_to_depth(self, disparity_canvas_px: numpy.ndarray) -> numpy.ndarray
```

Convert canvas-pixel disparity to metric depth.

Returns a fresh array each call (FramePacket.depth is held in
the output queue; reusing a buffer would alias multiple packets).
Default: pinhole formula `Z = baseline · focal / disparity`.
Override for non-pinhole models. Raises on mono calibrations
(depth comes from a monocular depth inference instead).

#### Calibration.depth_to_point_cloud

```python
depth_to_point_cloud(self, depth_m: numpy.ndarray) -> numpy.ndarray
```

Back-project depth to a 3D point cloud (h, w, 3) in meters,
in the rectified camera frame of the canvas eye — the left one,
or the right one for a canvas built with ``eye="right"`` (X right,
Y down, Z forward).

``depth_m`` is normally the VALID region of the canvas —
``valid_h × valid_w``, what every inference ``postprocess``
returns after cropping the letterbox padding away; its pixel
(0, 0) is canvas pixel (``pad_x``, ``pad_y``), and the
principal point is shifted accordingly. A full-canvas-sized map
is back-projected with the canvas intrinsics as they are.

Default: pinhole unprojection using the canvas eye's rectified
intrinsics (:attr:`P_eye_canvas`). Override for fisheye / omnidir.

#### Calibration.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### Calibration.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### Calibration.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

### CanvasLayout

```python
class CanvasLayout(scale: float, valid_w: int, valid_h: int, pad_x: int, pad_y: int, eye_h: int, eye_w: int, frame_x: int = 0, frame_y: int = 0, frame_w: int = 0, frame_h: int = 0, right_shift_px: int = 0, eye: str = 'left') -> None
```

Geometry of the rectified eye inside the model's fixed-size canvas.

Produced by :meth:`Calibration._compute_canvas_remap`. The model
sees a `canvas_w × canvas_h` image, but only ``valid_w × valid_h``
of it is real rectified content; the rest is letterbox padding (or,
in ``crop`` mode, off-canvas content the rectifier didn't draw).
Postprocess slices the disparity back to that valid region so
downstream stages don't see padding.

#### CanvasLayout.roi *(property)*

The region of the rectified frame the valid area covers, as
``(x, y, w, h)`` fractions of the frame; ``None`` when it is the
whole frame.

### EyeRectification

```python
class EyeRectification(K: numpy.ndarray, D: numpy.ndarray, R: numpy.ndarray, P: numpy.ndarray, width: int, height: int) -> None
```

A raw eye and its rectification (:meth:`Calibration.eye_rectification`): K, D, R, P as OpenCV
names them, row major; ``width`` x ``height``: the raw eye they hold for.

### LensModel

```python
class LensModel(*values)
```

The lens model of a calibration (:attr:`Calibration.lens_model`; a ``str``, so it
compares with its value). The same names as ``contracts/calibration/lens_models.json``,
the calibration programs' solver and the storage schemes.

### InferenceRoi

```python
class InferenceRoi(x: float, y: float, w: float, h: float, frame_width: int) -> None
```

A region of the rectified frame the depth model runs on instead
of the whole frame.

``x, y, w, h`` are fractions of the rectified frame (origin top
left). ``frame_width`` is the pixel density: the width in pixels the
WHOLE frame would have at the scale the region is fed to the model —
the same number as the width of a full-frame model size. A region
of ``w = 0.5`` at ``frame_width = 1280`` is 640 model pixels wide,
exactly as detailed as the same part of a 1280-wide full frame.

The model's input (the canvas) must be at least as large as the
region in pixels; what is left over is filled with the real scene
around the region — to its left first, where a stereo network finds
the matches for the region's left edge — and cut off again after
inference. :func:`depz_camera_sdk_depth.plan_region` gives
the canvas for a region.

#### InferenceRoi.pixel_rect

```python
pixel_rect(self, frame_h: int) -> tuple[int, int, int, int]
```

``(x, y, w, h)`` in pixels of a frame ``frame_width`` wide and
``frame_h`` high, clipped to it.

#### InferenceRoi.to_dict

```python
to_dict(self) -> dict
```

#### InferenceRoi.from_dict *(classmethod)*

```python
from_dict(cls, d: dict | depz_camera_sdk.InferenceRoi | None) -> Optional[depz_camera_sdk.InferenceRoi]
```

Build from :meth:`to_dict` output; ``None`` stays ``None``.

### ViewGeometry

```python
class ViewGeometry(projection: str, azimuth_deg: float, elevation_deg: float, coverage: float, width: int, height: int, h_fov_deg: float, v_fov_deg: float, d_fov_deg: float, px_per_deg: float, lens_px_per_deg: float, valid_fraction: float, edge_accuracy: Optional[float], depth_kind: str, is_stereo: bool, baseline_m: float, right_shift_px: int, mask: numpy.ndarray, window: depz_camera_sdk.calibration.view.Window, outline_left_px: numpy.ndarray, eye_size: tuple[int, int] = (0, 0), azimuth_range_deg: tuple[float, float] = (-180.0, 180.0), elevation_range_deg: tuple[float, float] = (-180.0, 180.0), model_reach_deg: Optional[float] = None, past_model_reach: bool = False) -> None
```

The view window of a packet (:attr:`~depz_camera_sdk.FramePacket.view`)
on a wide-angle camera: which part of the lens's field the rectified
images, the disparity, the depth and the point cloud cover, and how
their pixels map to directions. ``None`` on a pinhole calibration
(no window: its region of interest is a part of its rectified frame).

Directions are rays of the **camera frame**, which the window does not
move: for a stereo pair its rectified frame (the left camera's centre,
X along the baseline towards the right camera, Y down, Z forward), for a
mono camera the camera's own frame. The point cloud is in the same frame
(the right eye's centre for a mono model on the right eye).

#### ViewGeometry.edge_warning *(property)*

The edge accuracy is below ``edge_accuracy_warn`` of ``contracts/view/view.json``.

#### ViewGeometry.pixel_to_ray

```python
pixel_to_ray(self, u, v) -> numpy.ndarray
```

Unit rays ``(..., 3)`` of canvas pixels ``(u, v)`` (any shape,
broadcast; pixel centres at whole numbers), camera frame.

#### ViewGeometry.ray_to_pixel

```python
ray_to_pixel(self, rays) -> tuple[numpy.ndarray, numpy.ndarray]
```

Canvas pixels ``(u, v)`` of rays ``(..., 3)`` of the camera frame;
NaN where the window's projection does not reach them (they may lie
outside the canvas: check ``0 ≤ u < width``).

#### ViewGeometry.disparity_to_range

```python
disparity_to_range(self, disparity, u, v) -> numpy.ndarray
```

Range in metres from the left eye's centre along the ray of pixel
``(u, v)`` for a disparity in canvas pixels (the true one); NaN where
there is none. Stereo only.

#### ViewGeometry.to_dict

```python
to_dict(self) -> dict
```

Plain numbers (no mask): what a viewer gets.

## Filters

### Filter

```python
class Filter() -> None
```

One depth/disparity post-processing stage.

The program that wrote the filter drives it (a pipeline does not call it):
  - construction: the filter holds its controls' defaults.
  - per frame: ``apply(frame)`` on the packet's array (no-op when disabled).
  - after a seek or a change of the picture's size: ``reset()``.
  - ``control_set(name, value)`` changes a parameter, checked against
    its descriptor.

Subclass contract:
  - set ``SLUG`` (canonical id, e.g. ``"median"``) — the stable
    wire identifier for RPC routing + UI introspection. Same role
    as engine slugs (``"openvino-CPU"``).
  - inherit from one of :class:`DisparityFilter` /
    :class:`DepthFilter` / :class:`PointCloudFilter` to declare
    ``OPERATES_ON``; do not set ``OPERATES_ON`` directly.
  - optional ``LABEL`` (defaults to ``SLUG`` if empty).
  - declare the controls as class attributes — typed descriptors
    (:class:`BoolControl`, :class:`IntControl`, …); the first one
    MUST be the ``enabled`` boolean. Reading ``self.<name>`` gives
    the current value; defaults are seeded from the descriptors.
  - implement ``apply()``.

``control_get``/``control_set``/``controls_to_dict`` and the default
coerce-clamp-snap logic come from
``depz_camera_sdk._controls.ControlOwner``; subclasses override
``control_set`` only for custom snapping (discrete sets,
cross-parameter constraints).

#### Filter.apply

```python
apply(self, frame: numpy.ndarray) -> numpy.ndarray
```

Run the filter on `frame`. Return a new ndarray (callers
may retain it). Must early-return when ``self.enabled`` is
False.

#### Filter.reset

```python
reset(self) -> None
```

Clear frame-to-frame state. Default no-op (most filters
have nothing to reset). Stateful filters override.

#### Filter.set_context

```python
set_context(self, context: depz_camera_sdk_depth.filters.FilterContext) -> None
```

Facts about the frames this filter is about to see: call it
when the geometry or the model changes. Default no-op; filters
that need the geometry override.

#### Filter.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### Filter.control_set

```python
control_set(self, name: str, value: Any) -> Any
```

Apply one control update: look up descriptor, coerce + clamp by
``type``/``min``/``max``/``step``/``enum_values``, ``setattr``
onto ``_control_<name>``. Returns the value actually stored.

Subclasses override to add side effects (e.g. SGBM rebuilds
its matcher when controls change) — call ``super().control_set(...)``
for the coerce/store, then act on the new value.

#### Filter.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### Filter.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

### FilterContext

```python
class FilterContext(left_room_px: int = 0, disparity_floor_px: float = 0.0, disparity_ceiling_px: float | None = None) -> None
```

What a filter may need to know about the maps it is given.

``left_room_px`` — columns of real scene the model saw to the left
of the map's first column. A pixel in column ``x`` whose disparity is
larger than ``x + left_room_px`` had its match outside the picture.

``disparity_floor_px`` / ``disparity_ceiling_px`` — the range of
disparities the model can output for these maps (the floor is the
pipeline's ``disparity_offset_px``; the ceiling is ``None`` when the
model declares none).

### DisparityFilter

```python
class DisparityFilter() -> None
```

Runs on the raw disparity map (h1 × w1 float32 pixels) before
the calibration projects disparity → depth.

#### DisparityFilter.apply

```python
apply(self, frame: numpy.ndarray) -> numpy.ndarray
```

Run the filter on `frame`. Return a new ndarray (callers
may retain it). Must early-return when ``self.enabled`` is
False.

#### DisparityFilter.reset

```python
reset(self) -> None
```

Clear frame-to-frame state. Default no-op (most filters
have nothing to reset). Stateful filters override.

#### DisparityFilter.set_context

```python
set_context(self, context: depz_camera_sdk_depth.filters.FilterContext) -> None
```

Facts about the frames this filter is about to see: call it
when the geometry or the model changes. Default no-op; filters
that need the geometry override.

#### DisparityFilter.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### DisparityFilter.control_set

```python
control_set(self, name: str, value: Any) -> Any
```

Apply one control update: look up descriptor, coerce + clamp by
``type``/``min``/``max``/``step``/``enum_values``, ``setattr``
onto ``_control_<name>``. Returns the value actually stored.

Subclasses override to add side effects (e.g. SGBM rebuilds
its matcher when controls change) — call ``super().control_set(...)``
for the coerce/store, then act on the new value.

#### DisparityFilter.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### DisparityFilter.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

### DepthFilter

```python
class DepthFilter() -> None
```

Runs on the depth map (h1 × w1 float32 meters) after disparity
→ depth projection but before depth → cloud projection.

#### DepthFilter.apply

```python
apply(self, frame: numpy.ndarray) -> numpy.ndarray
```

Run the filter on `frame`. Return a new ndarray (callers
may retain it). Must early-return when ``self.enabled`` is
False.

#### DepthFilter.reset

```python
reset(self) -> None
```

Clear frame-to-frame state. Default no-op (most filters
have nothing to reset). Stateful filters override.

#### DepthFilter.set_context

```python
set_context(self, context: depz_camera_sdk_depth.filters.FilterContext) -> None
```

Facts about the frames this filter is about to see: call it
when the geometry or the model changes. Default no-op; filters
that need the geometry override.

#### DepthFilter.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### DepthFilter.control_set

```python
control_set(self, name: str, value: Any) -> Any
```

Apply one control update: look up descriptor, coerce + clamp by
``type``/``min``/``max``/``step``/``enum_values``, ``setattr``
onto ``_control_<name>``. Returns the value actually stored.

Subclasses override to add side effects (e.g. SGBM rebuilds
its matcher when controls change) — call ``super().control_set(...)``
for the coerce/store, then act on the new value.

#### DepthFilter.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### DepthFilter.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

### PointCloudFilter

```python
class PointCloudFilter() -> None
```

Runs on the organized point cloud (h1 × w1 × 3 float32 meters,
in the calibration's metric frame) after depth → cloud projection.

Filters here preserve the organized h×w×3 shape so the wire
protocol stays stable; out-of-region points are zeroed rather
than removed. Downstream consumers (renderer, recorder) skip
zero points.

#### PointCloudFilter.apply

```python
apply(self, frame: numpy.ndarray) -> numpy.ndarray
```

Run the filter on `frame`. Return a new ndarray (callers
may retain it). Must early-return when ``self.enabled`` is
False.

#### PointCloudFilter.reset

```python
reset(self) -> None
```

Clear frame-to-frame state. Default no-op (most filters
have nothing to reset). Stateful filters override.

#### PointCloudFilter.set_context

```python
set_context(self, context: depz_camera_sdk_depth.filters.FilterContext) -> None
```

Facts about the frames this filter is about to see: call it
when the geometry or the model changes. Default no-op; filters
that need the geometry override.

#### PointCloudFilter.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### PointCloudFilter.control_set

```python
control_set(self, name: str, value: Any) -> Any
```

Apply one control update: look up descriptor, coerce + clamp by
``type``/``min``/``max``/``step``/``enum_values``, ``setattr``
onto ``_control_<name>``. Returns the value actually stored.

Subclasses override to add side effects (e.g. SGBM rebuilds
its matcher when controls change) — call ``super().control_set(...)``
for the coerce/store, then act on the new value.

#### PointCloudFilter.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### PointCloudFilter.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

## Cameras

### scan_cameras

```python
scan_cameras(web: bool = True) -> list[depz_camera_sdk.CameraStatus]
```

Every attached DEPZ camera with what it can be used for, in the
order the system lists them, then the cameras the program added
(:func:`add_usb_device`) in the order they were added: usable ones carry their resolved
:class:`CameraInfo` (:attr:`CameraStatus.camera`), the others the
error code and text of the reason (an old camera:
:attr:`CameraState.NEEDS_UPDATE`). Reads every camera (its name, flash
record, and the web when ``web`` is not ``False``/``None``): call it
when the list is needed. It waits for the web at most
:attr:`Settings.calibration_web_timeout_s`, for all cameras together. Never raises for one
camera that cannot be used.

### find_camera

```python
find_camera(serial: Optional[str] = None, web: bool = True, *, usb_fd: Optional[int] = None) -> depz_camera_sdk.CameraInfo
```

The attached camera with this serial (letter case ignored), freshly
resolved — after a replug too: a camera is found by its serial, never
by where the system put it. Without a serial: the first usable camera.

Raises the reason when the camera is attached but cannot be used (a
:class:`DepzError`: ``legacy_camera``, ``unrecognised_camera``,
``invalid_serial``, ``no_calibration``, ``io_error`` with
``details["reason"]`` ``"flash_read_failed"`` (and ``os_error``) when
its flash could not be read and no other source gave the calibration,
...; without a serial an old camera's reason first), and
``camera_not_found`` when no such camera is attached. Where the system
lists a camera late or refuses its flash for a moment (the backend's
``find_settle_s``; Windows: 5 s, as for up to 3 s after another
process closed it DirectShow lists none and its flash cannot be read;
macOS: 5 s, IOUSBHost refusing the camera's USB device), a camera that is not found or whose
flash could not be read is looked for again for that long, the pauses
0.25, 0.5, 1, 1.25, 2 s; otherwise one look. A caller that rides
out a replug calls it again. It waits for the website at most
:attr:`Settings.calibration_web_timeout_s` in all, however often it
looks.

``usb_fd``: the camera behind a usbfs descriptor the program opened
(``/dev/bus/usb/BBB/DDD``; on Android the descriptor of a
``UsbDeviceConnection``), instead of a listed camera; Linux only
(``unsupported_platform`` elsewhere), without ``serial``. The SDK takes a
duplicate of it (``F_DUPFD_CLOEXEC``; the program may close its own at
once) and keeps it for as long as the camera and its sources live; the
camera streams through usbfs (the backend of
:attr:`Settings.linux_backend` ``"usbfs"``), read only: nothing is
written into it, no stored correction is read or written. Its name and
serial number are read from the device and classified as every
camera's (``legacy_camera``, ``invalid_serial``, ``unrecognised_camera``:
also a USB device that is not a DEPZ camera). ``invalid_argument`` for a
descriptor that is not an open usbfs node of a UVC camera;
``camera_permission_denied`` when it gives no access;
``camera_not_found`` when the device is gone.

### camera_calibration

```python
camera_calibration(serial: Optional[str] = None, corrected: bool = True) -> depz_camera_sdk.Calibration
```

The calibration of the attached camera with this serial (letter case
ignored; without a serial: the first usable camera), without starting a
pipeline.

``corrected=True`` (the default: ``camera_calibration()`` is the first
camera's base calibration with its stored correction applied): the
calibration a pipeline started on the camera rectifies with before its
first measurement - the base calibration with :func:`stored_correction`
put in force (online recalibration's correction: four angles kept in the
camera, with a copy on the web). A camera with no stored correction (see
:func:`stored_correction` for what counts as none) is no error: the base
calibration. Only reads: nothing is written into the camera or to the
web.

``corrected=False``: the base calibration
(:attr:`CameraInfo.base_calibration` of :func:`find_camera`).

Raises what :func:`find_camera` raises (``camera_not_found``,
``camera_busy`` while another program writes the camera,
``no_calibration``, ``legacy_camera``, ``invalid_serial``, ...);
``invalid_argument`` for a ``corrected`` that is not a bool.

### stored_correction

```python
stored_correction(serial: Optional[str] = None) -> Optional[depz_camera_sdk.Correction]
```

The correction of the calibration stored for the attached camera with
this serial (without a serial: the first usable camera), without
starting a pipeline: the :class:`Correction` (four angles, radians) that
:func:`camera_calibration` and a started pipeline put in force, or
``None`` when there is none.

Where it is read, as a pipeline reads it: the camera's storage controls
(pan, tilt, focus, zoom: layout 2, bound to this base calibration by a
check); the web copy only when they hold no valid correction for this
base. ``None`` ("no correction") is: controls never written (the state
after a flash), a stored zero correction (what :func:`clear_correction`
and ``Recalibration.reset_correction`` store), controls that hold no valid
correction for this base (unreadable, a check that fails, another
calibration's, an unknown layout) with no web copy of one either, and a
correction too large to be real (a pipeline does not restore it). Also
``None`` for a camera that has none: a mono camera, a lens model without
recalibration, a camera read through usbfs, :attr:`Settings.correction_store`
off. Only reads.

Raises what :func:`find_camera` raises.

### clear_correction

```python
clear_correction(serial: Optional[str] = None) -> None
```

Erase the correction stored for the attached camera with this serial
(without a serial: the first usable camera), without starting a pipeline:
store "no correction", exactly as ``Recalibration.reset_correction``
stores it - the zero correction written into the camera's storage
controls (during a short stream of its own: the camera saves them when a
stream closes) and its web copy (waited for a few seconds; a web failure
does not fail the call, the next pipeline start makes it up). Afterwards
:func:`stored_correction` is ``None`` and :func:`camera_calibration` the
base calibration. A camera that holds no correction is cleared all the
same (no error).

Raises what :func:`find_camera` raises; ``camera_busy`` when another
program streams the camera or holds its write lock; ``unavailable``
where nothing can be stored (``details["reason"]``: ``"mono"``,
``"lens_model"``, ``"no_store"`` - a camera read through usbfs or
:attr:`Settings.correction_store` off -, ``"no_place"``); ``io_error``
when the camera did not take the write (``"camera_refused"``,
``"camera_write_failed"``).

### CameraStatus

```python
class CameraStatus(serial: str, name: str, state: depz_camera_sdk.cameras.CameraState, code: Optional[depz_camera_sdk.ErrorCode] = None, message: Optional[str] = None, camera: Optional[depz_camera_sdk.CameraInfo] = None) -> None
```

One attached DEPZ camera and what it can be used for
(:func:`scan_cameras`).

### CameraInfo

```python
class CameraInfo(serial: str, camera_family: str, name: str, base_calibration: depz_camera_sdk.Calibration) -> None
```

One attached DEPZ camera, fully resolved: who it is, what it can
capture, its controls and its calibration.

The single source of truth for a camera's identity, capability and
calibration during a session. Made by :func:`find_camera` /
:func:`scan_cameras` (or, for the camera record a recording carries,
by :meth:`from_dict`); never mutate.

#### CameraInfo.modes *(property)*

The capture modes this camera offers (each eye the sensor's
whole picture at one scale; exactly one ``is_default``): its
family's, and those its firmware adds. Pass one
to :class:`CameraSource`; :meth:`mode` finds one by its slug.

#### CameraInfo.mode

```python
mode(self, slug: str) -> depz_camera_sdk.CaptureMode
```

The offered capture mode of this slug (``CaptureMode.slug``,
e.g. ``"640x360@30/MJPG/stereo"``). Raises :class:`DepzError`
``mode_not_offered`` for a mode the firmware advertises that the
SDK does not offer (a crop, an uneven squeeze) and ``not_found``
for a slug this camera has no mode of.

#### CameraInfo.camera_model *(property)*

The catalog's camera model the serial names (variant, sku, lens
class, mono, eye rotation, nominal baseline); of a camera opened by
its USB port (:func:`camera_on_usb_port`), the model the program
named; ``None`` for a serial that names none (a record of a
recording made by an unknown unit).

#### CameraInfo.controls *(property)*

The camera's controls on this system (exposure, gain, ...: name,
type, range or members, default; ``value`` is ``None`` here — an
open source reads them, :meth:`Pipeline.list_camera_controls`).
Windows reports some in other units than Linux and macOS
(``exposure`` in log2 seconds) and lacks ``power_line_frequency``.
The same as :func:`camera_family_controls` of its family.

#### CameraInfo.calibration_number *(property)*

The number of the camera's calibration (1 for the factory one,
then counting up with each new calibration written to it);
``None`` for a camera record that came from a recording.

#### CameraInfo.firmware *(property)*

The firmware's number the camera's name carries (``F`` of
``<serial>-<F>-<N>-<V>``); ``None`` for a camera record that came
from a recording, and for a camera opened by its USB port
(:func:`camera_on_usb_port`) whose name carries none.

#### CameraInfo.calibration_scheme *(property)*

The scheme (format) of the stored calibration (``V``: 5, 8, 51,
81, ...); ``None`` for a camera record that came from a recording.

#### CameraInfo.calibration_crc *(property)*

The camera's crc of its calibration (4 hexadecimal digits);
``None`` when nothing gave it, and for a camera record that came
from a recording.

#### CameraInfo.calibration_source *(property)*

Where the calibration was read from (:class:`CalibrationSource`:
the camera's name, its flash, the web); ``None`` for a camera
record that came from a recording.

#### CameraInfo.from_dict *(classmethod)*

```python
from_dict(cls, payload: dict, *, os_id: str) -> Optional[depz_camera_sdk.CameraInfo]
```

Build from the camera record a recording carries (the shape
:meth:`to_dict` writes) + an OS-side identifier.

Returns ``None`` if any required piece is missing or unrecognized:
no ``serial``, a serial that names no model (not a valid
DEPZ serial), the model not in the device registry, or a
calibration block that can't deserialize.

#### CameraInfo.to_dict

```python
to_dict(self) -> dict
```

The camera record a recording carries (its ``camera.json``,
contracts/recording/FORMAT.md, without the recalibration's
``stored_correction``): the serial, the name, the firmware, the
calibration's number, scheme, crc and source, and the decoded
calibration. No model: the serial names it. Round-trips through
:meth:`from_dict` (which keeps the identity and the calibration).

### CalibrationSource

```python
class CalibrationSource(*values)
```

Where a camera's calibration was read from (:attr:`CameraInfo.calibration_source`;
a ``str``, so it compares with its value).

### camera_on_usb_port

```python
camera_on_usb_port(usb_port: str, camera_model: depz_camera_sdk.CameraModel) -> depz_camera_sdk.CameraInfo
```

The camera on the USB port ``usb_port``, as a camera of the model
``camera_model`` (a :class:`CameraModel` of the catalog), whatever its
firmware calls it: a camera that has no DEPZ serial yet (a unit on its factory
firmware) or no calibration yet (a unit fresh from the flash), which
:func:`find_camera` refuses. For the programs that make cameras (the production
program): its frames only.

The port as the system names the USB device (Linux: its sysfs name, ``"3-3.3"``;
Windows: the first location path,
``"PCIROOT(0)#PCI(1400)#USBROOT(0)#USB(3)"``; macOS: the locationID ``"0x%08x"``).
Any capture device on the port is found (Linux: a UVC capture node of the USB
device; Windows: a DirectShow video input of it; macOS: an AVFoundation device
whose uniqueID carries the locationID), whatever its firmware calls it; Linux's
usbfs backend only finds a camera the SDK lists (a DEPZ camera, an old one). Nothing is read from or written
into the camera; the model gives its capture modes, controls and the turn of its
eyes (a Varius V's: with the firmware number its name carries, if any).

The :class:`CameraInfo` has no serial (``""``) and no calibration
(``base_calibration`` ``None``: a :class:`Pipeline` cannot run on it, a
:class:`CameraSource` can); its :attr:`~CameraInfo.camera_model` is the one named.
A :class:`CameraSource` of it finds its device again by the port at every open (the
system may have renumbered it). ``invalid_argument`` for a port that is not a
non-empty text or a model the catalog has not (details ``camera_model``: its id);
``camera_not_found`` (details
``usb_port``) when no capture device is on the port.

### camera_family_controls

```python
camera_family_controls(camera_family: str) -> tuple[depz_camera_sdk.Control, ...]
```

The controls of a camera family on this host (names, ranges,
defaults, automatic switches; ``value`` is ``None``) — what
:attr:`CameraInfo.controls` has, without a camera attached, and where the SDK runs the
automatic exposure its settings (``exposure_max_ms`` ...), with the exposures of its default
mode (an open camera's ``list_camera_controls`` has those of the mode it runs in). ``()`` for an unknown family.

### CameraModel

```python
class CameraModel(id: str, sku: str, former_skus: tuple, serial_prefix: str, camera_family: str, firmware_image: str, usb_pid: str, eye_rotations_deg: tuple, eyes_swapped: bool, mono: bool, lens_class: str, baseline_m: float | None, name: str, short_name: str) -> None
```

One camera model of the DEPZ product catalog (a catalog variant): what a valid serial names.

id               the catalog's variant id ("v_BC6C"; the site's `variant_id`)
sku              the sku of today; former_skus the ones it had before (read-only aliases)
serial_prefix    a serial is this prefix + exactly 8 of A-Z 0-9
camera_family    "varius", "minima", "clarity", "odin", "odin_mini" (CAMERA_FAMILIES)
firmware_image   what the flasher writes: the family's image (a Varius V gets "varius")
usb_pid          the model's own USB product id, 4 lower-case hex digits, frozen for ever
eye_rotations_deg (left eye, right eye): the turn of each eye (+ = counter-clockwise: 0, 90,
                 -90) that makes the pair horizontal - not (0, 0) for a Varius V
eyes_swapped     True when the left eye arrives in the right half of the frame and the right eye
                 in the left half (the Ultra Short Varius V); the SDK takes each eye from its
                 half, then turns it. Both are the layout of sensors that send the picture as
                 they are mounted; a firmware can turn one of them: eye_layout(model, firmware)
mono             True for a camera with one eye (an Odin)
lens_class       the lens option (LENS_CLASSES)
baseline_m       the catalog's nominal baseline in metres (None: mono, or none in the catalog)
name             the catalog's Full Model Name ("Stereo Camera Varius Regular Baseline Regular
                 Lenses Enclosed v2.1"): what a program calls the camera
short_name       the name without its kind words and version ("Varius Regular Baseline Regular
                 Lenses Enclosed"): where the place is small, the name on hover

#### CameraModel.to_dict

```python
to_dict(self)
```

### camera_model_of_serial

```python
camera_model_of_serial(serial) -> Optional[depz_camera_sdk.CameraModel]
```

The CameraModel a valid serial names ("VRX6L1PSJ4" -> prefix "VR", family "varius";
"GVX6L1PSJ4" -> family "varius", eye_rotations_deg (-90, 90)); None for a
serial that is not valid (the bare serial, not the serial word "VRX6L1PSJ4-1-4-9").

### camera_family_modes

```python
camera_family_modes(camera_family: str) -> tuple[depz_camera_sdk.CaptureMode, ...]
```

The capture modes the SDK offers for every camera of a family (width,
height, fps, fourcc, the default one, mono or stereo), without a camera
attached. A camera with a newer firmware may have more:
:attr:`CameraInfo.modes`. ``()`` for an unknown family.

### CaptureMode

```python
class CaptureMode(width: int, height: int, fps: float, fourcc: str, stereo: bool, is_default: bool = False, geometry: depz_camera_sdk.ModeGeometry | None = None) -> None
```

One capture configuration for a camera (a row in
:attr:`CameraSpec.modes`).

``width × height`` is the **raw frame** the driver delivers. For
mono modes that's the single eye; for stereo modes it's the SBS
composite (per-eye is ``width // 2 × height``). Use the
:attr:`eye_w` / :attr:`eye_h` properties when you want per-eye
dimensions regardless of family — that's also what the slug
encodes (so mono and stereo slugs read uniformly as the eye size
every user reasons about).

fps is float because V4L2 advertises fractional rates (7.5, 12.5,
...); integer values pass through unchanged.

Per-spec, exactly one mode should have ``is_default=True``. UI uses
this to preselect the dropdown entry on first load.

``geometry`` says which part of the sensor's picture an eye of the
mode shows (:class:`ModeGeometry`). A camera offers only the modes
whose eye is the WHOLE picture at ONE scale (:attr:`CameraSpec.modes`):
the camera's calibration maps onto them by the plain rescaling rule.
The firmware advertises more (cropped or unevenly squeezed pictures);
those are listed in :attr:`CameraSpec.removed_modes` and refused
(:class:`DepzError` (``mode_not_offered``)).

#### CaptureMode.mono *(property)*

Convenience inverse of :attr:`stereo`. Most code branches on
the mono case (the special path); the field stays ``stereo``
because that's how spec authors think about the common one.

#### CaptureMode.eye_w *(property)*

Per-eye width — :attr:`width` for mono modes (the whole
frame is one eye), ``width // 2`` for stereo SBS.

#### CaptureMode.eye_h *(property)*

Per-eye height — equals :attr:`height` (SBS doesn't split
vertically). Provided as a sibling of :attr:`eye_w` so callers
can write ``mode.eye_w, mode.eye_h`` symmetrically.

#### CaptureMode.slug *(property)*

Compact wire identifier: ``"{eye_w}x{eye_h}@{fps}/{FOURCC}"``,
with ``/stereo`` appended when :attr:`stereo` is ``True``.

**Per-eye semantics**: the W×H in the slug is the dimension a
user actually sees in the UI label and reasons about (the
rectified canvas / per-eye crop), not the raw SBS frame from
the driver. Mono and stereo slugs read uniformly:

    "1280x720@30/MJPG/stereo"   # stereo, eye 1280×720 (raw SBS 2560×720)
    "640x360@7.5/YUYV/stereo"   # stereo, eye 640×360  (raw SBS 1280×360)
    "1280x720@10/MJPG"          # mono,   eye 1280×720 (raw 1280×720)

The ``/stereo`` suffix disambiguates families with the same
eye size — `1280x720@10/MJPG` (mono single-eye) is a different
mode from `1280x720@10/MJPG/stereo` (SBS where each eye is
1280×720, raw frame 2560×720). Stable across SDK versions —
:meth:`CameraSpec.get_mode` parses it back, so UI dropdown
values double as round-trip keys without a separate id table.

### ModeGeometry

```python
class ModeGeometry(scale_x: float, scale_y: float, crop_x: float = 0.0, crop_y: float = 0.0, eye: str = '') -> None
```

Which part of the sensor's picture one eye of a capture mode shows,
and at what scale. The sensor's picture is the eye image the camera's
calibration is for (:attr:`CameraSpec.sensor_eye`). With pixel centres
at whole coordinates (``contracts/calibration-storage/FORMAT.md`` 2.4),
the eye's pixel ``(x, y)`` shows the sensor's point::

    X = crop_x + (x + 0.5) * scale_x - 0.5
    Y = crop_y + (y + 0.5) * scale_y - 0.5

A mode the camera offers has ``scale_x == scale_y`` and no crop: the
calibration maps onto it with ``f' = f / s``, ``c' = (c + 0.5) / s - 0.5``.
The crops and uneven squeezes the firmware also advertises are kept as
data (to about ±2 sensor pixels), not for use.

#### ModeGeometry.kind

```python
kind(self, eye_w: int, eye_h: int, sensor_w: int, sensor_h: int) -> str
```

One of :data:`MODE_KINDS` for an eye of ``eye_w × eye_h`` on a
sensor picture of ``sensor_w × sensor_h``: ``native`` (the whole
picture, 1:1), ``scale`` (the whole picture at one scale),
``anisotropic`` (the whole picture, squeezed more one way than the
other), ``crop`` (a part of it at one scale), ``crop_anisotropic``.

### add_usb_device

```python
add_usb_device(usb_fd: int) -> depz_camera_sdk.AttachedCamera
```

Hand the SDK a usbfs descriptor the program opened (Android:
``UsbDeviceConnection.getFileDescriptor()``; Linux:
``os.open("/dev/bus/usb/BBB/DDD", os.O_RDWR)``), so that
:func:`~depz_camera_sdk.scan_cameras`, :func:`~depz_camera_sdk.find_camera` and
:func:`~depz_camera_sdk.system_info` list the camera behind it (after the
system's cameras). The SDK keeps a duplicate (``F_DUPFD_CLOEXEC``); the caller
may close its own at once. It stays listed until it is removed or unplugged, also
after :func:`~depz_camera_sdk.configure`. The camera is read through usbfs, read only: nothing
is written into it, no stored correction is read or written.

Returns the camera as the listing shows it (its name and serial from its
descriptors; nothing else of it is read), with
:attr:`~depz_camera_sdk.AttachedCamera.app_provided` set. The same device added
again replaces the earlier duplicate (one entry, no second event); the same
serial at another node replaces the earlier entry (DETACHED, then ATTACHED). An
old camera (``legacy_camera``) is added: :func:`~depz_camera_sdk.scan_cameras`
says it needs an update.

Raises :class:`~depz_camera_sdk.DepzError`, each time keeping no descriptor:
``invalid_argument`` (not an open usbfs descriptor; ``details["usb_fd"]``),
``unrecognised_camera`` (a USB device that is not a DEPZ camera, or one whose
serial cannot be read), ``invalid_serial`` (a DEPZ camera whose serial is not
a valid one), ``camera_permission_denied`` (the descriptor gives no access),
``camera_not_found`` (the device is gone), ``unsupported_platform`` (not Linux
or Android).

### remove_usb_device

```python
remove_usb_device(camera: Union[str, depz_camera_sdk.AttachedCamera]) -> bool
```

Forget an app-provided camera: its serial (letter case ignored) or the
:class:`~depz_camera_sdk.AttachedCamera` :func:`add_usb_device` returned.
``False`` when no such camera was added. Gives a DETACHED event. Cameras
already resolved from it (:class:`~depz_camera_sdk.CameraInfo`, their sources)
keep the descriptor until they are released.

### wait_camera_event

```python
wait_camera_event(timeout: Optional[float] = None) -> Optional[depz_camera_sdk.CameraEvent]
```

The next camera event of this process (:class:`CameraEvent`), or ``None``
when none came within ``timeout`` seconds (``None``: wait without a limit).
Each event is given once, also across :func:`~depz_camera_sdk.configure`: one
consumer at a time. While it waits, the
app-provided cameras that are gone are noticed within 1 s. Events cover the
app-provided cameras (:func:`add_usb_device`); the system's cameras are polled
with :func:`~depz_camera_sdk.scan_cameras`.

### CameraEvent

```python
class CameraEvent(kind: depz_camera_sdk.CameraEventKind, camera: depz_camera_sdk.AttachedCamera) -> None
```

A camera that came or went (:func:`wait_camera_event`).

### CameraEventKind

```python
class CameraEventKind(*values)
```

What happened to a camera (:attr:`CameraEvent.kind`; a ``str``).

### CameraState

```python
class CameraState(*values)
```

What a program can do with an attached DEPZ camera
(:attr:`CameraStatus.state`; a ``str``, so it compares with its value).

## Controls

### Control

```python
class Control(type: str, default: Any = None, label: str = '', min: float | None = None, max: float | None = None, step: float | None = None, enum_values: tuple[tuple[int | float | str, str], ...] = (), unit: str = '', name: str = '', value: Any = None, writable: bool = True, auto_companion: Optional[str] = None, updatable_by_auto: bool = True) -> None
```

One control — pure data (fields + validation + :meth:`to_dict`).

The same record describes a parameter of a filter, a model, the
calibration or the pipeline, and a control of the camera. Declared on
a host through the typed subclasses (:class:`IntControl` etc.), which
add read-only descriptor behaviour; a camera's controls are plain
``Control`` rows (:attr:`CameraInfo.controls`).

#### Control.to_dict

```python
to_dict(self) -> dict
```

Every field by name (``enum_values`` as ``[value, label]`` pairs).

### IntControl

```python
class IntControl(type: str = 'int', default: Any = None, label: str = '', min: float | None = None, max: float | None = None, step: float | None = None, enum_values: tuple[tuple[int | float | str, str], ...] = (), unit: str = '', name: str = '', value: Any = None, writable: bool = True, auto_companion: Optional[str] = None, updatable_by_auto: bool = True) -> None
```

A control whose value is an ``int``: ``type="int"`` (a number in
``[min, max]``), or ``type="enum"`` with integer members.

#### IntControl.to_dict

```python
to_dict(self) -> dict
```

Every field by name (``enum_values`` as ``[value, label]`` pairs).

### FloatControl

```python
class FloatControl(type: str = 'float', default: Any = None, label: str = '', min: float | None = None, max: float | None = None, step: float | None = None, enum_values: tuple[tuple[int | float | str, str], ...] = (), unit: str = '', name: str = '', value: Any = None, writable: bool = True, auto_companion: Optional[str] = None, updatable_by_auto: bool = True) -> None
```

A control whose value is a ``float`` (``type="float"``: a number in
``[min, max]``).

#### FloatControl.to_dict

```python
to_dict(self) -> dict
```

Every field by name (``enum_values`` as ``[value, label]`` pairs).

### BoolControl

```python
class BoolControl(type: str = 'bool', default: Any = None, label: str = '', min: float | None = None, max: float | None = None, step: float | None = None, enum_values: tuple[tuple[int | float | str, str], ...] = (), unit: str = '', name: str = '', value: Any = None, writable: bool = True, auto_companion: Optional[str] = None, updatable_by_auto: bool = True) -> None
```

A control whose value is a ``bool`` (``type="bool"``).

#### BoolControl.to_dict

```python
to_dict(self) -> dict
```

Every field by name (``enum_values`` as ``[value, label]`` pairs).

### StrControl

```python
class StrControl(type: str = 'enum', default: Any = None, label: str = '', min: float | None = None, max: float | None = None, step: float | None = None, enum_values: tuple[tuple[int | float | str, str], ...] = (), unit: str = '', name: str = '', value: Any = None, writable: bool = True, auto_companion: Optional[str] = None, updatable_by_auto: bool = True) -> None
```

A control whose value is a ``str``: always one of a fixed set
(``type="enum"`` with string members).

#### StrControl.to_dict

```python
to_dict(self) -> dict
```

Every field by name (``enum_values`` as ``[value, label]`` pairs).

## Cache

### get_cache_dir

```python
get_cache_dir() -> pathlib.Path
```

Return the active SDK cache root (always an absolute path):
:attr:`Settings.cache_dir` of :func:`current_settings`, else
:func:`default_cache_dir`. The directory is not created here —
whoever writes into it creates it.

## Depz_Camera_Sdk

### __version__

`str` constant.

The client package's version.

### EXPOSURE_LOW_BLUR

`dict` constant.

Automatic exposure for motion - SLAM, robots, a camera in the hand: gain first, and no exposure
longer than one half period of the mains (10 ms at 50 Hz, 8.3 ms at 60 Hz), the shortest that has no
bands under lamps. Where there are no lamps, or bands do not matter, less blur still is one more
``set("exposure_max_ms", 5)``. It only sets these values: change any of them afterwards.

### EXPOSURE_LOW_LIGHT

`dict` constant.

Automatic exposure for dark rooms and a camera that stands still: as :data:`EXPOSURE_LOW_NOISE`,
with the longest exposure the camera has (about 60 ms at 50 Hz mains, 50 ms at 60 Hz). That is longer
than a frame: in the dark there are fewer frames per second.

### EXPOSURE_LOW_NOISE

`dict` constant.

Automatic exposure for the cleanest picture, the defaults: exposure first, as long as the frame
allows, then gain. ``pipeline.controls("camera").set_many(EXPOSURE_LOW_NOISE)``.

## System

### system_info

```python
system_info(*, list_cameras: bool = False) -> depz_camera_sdk.SystemInfo
```

The facts about this computer (:class:`SystemInfo`), read now; never raises (a fact
that cannot be read is None / ""). ``list_cameras``: also list the attached DEPZ cameras
(:attr:`SystemInfo.cameras`; none is opened).

### SystemInfo

```python
class SystemInfo(os: str, os_release: str, machine: str, board: Optional[str], recalibration_profile: str, cameras: Optional[tuple[depz_camera_sdk.AttachedCamera, ...]] = None) -> None
```

Facts about this computer (:func:`system_info`), read at the time of the call.

### AttachedCamera

```python
class AttachedCamera(name: str, serial: str, device: str, accessible: Optional[bool], app_provided: bool = False) -> None
```

A DEPZ camera the system lists (:func:`system_info` with ``list_cameras=True``), found
without opening it: whether the SDK can use it is :func:`scan_cameras`'s answer.

## Progress

### ProgressEvent

```python
class ProgressEvent(step: str, state: str, detail: str = '', name: str = '', item: int = 1, items: int = 1, done: Optional[int] = None, total: Optional[int] = None, bytes_per_s: Optional[float] = None, seconds_left: Optional[float] = None, quiet_s: Optional[float] = None, elapsed_s: float = 0.0, earlier_s: Optional[float] = None, earlier_other_model: bool = False) -> None
```

One event of what takes time. A number that is not known is ``None``; none is a guess:
``seconds_left`` is what is left of the bytes at the speed of the last seconds.

### set_progress

```python
set_progress(progress: Optional[Callable[[depz_camera_sdk.ProgressEvent], Optional[bool]]]) -> None
```

Tell ``progress(event)`` (a :class:`~depz_camera_sdk.ProgressEvent`) of every call that takes
time and is given no function of its own - a model's download, its preparation, a pipeline's
start, an engine pack's installation - and of the wait for a pipeline's first picture::

    set_progress(lambda e: print(e.step, e.state, e.done, e.total))

It is called on the thread of the call, inside it, at least once a second; a true return cancels
the call (``DepzError`` ``aborted``), an exception too, see :mod:`depz_camera_sdk.progress`. For the whole program,
whatever :func:`configure` changes later; a call under way is told from its next event. ``None``: the SDK's own line in a terminal again, as at the
start of the program; for silence set ``Settings(progress="off")`` or ``DEPZ_PROGRESS=off``.

## _Settings

### Settings

```python
class Settings(cache_dir: Optional[str] = None, data_dir: Optional[str] = None, calibration_web: bool = True, calibration_web_url: str = 'https://depz.ai', calibration_web_timeout_s: float = 2.0, calibration_cache: bool = True, correction_local_copy: bool = True, correction_store: bool = True, recalibration: Optional[depz_camera_sdk.RecalibrationMode] = None, recalibration_held_terms: frozenset = frozenset(), linux_backend: str = 'v4l2', camera_clock: Optional[bool] = None, progress: str = 'auto') -> None
```

Everything the SDK would otherwise take from its environment.

The SDK starts with :meth:`from_env` of the environment it was imported
in; :func:`configure` replaces the settings for the process (a pipeline
built earlier keeps what it started with). Each field names its
``DEPZ_*`` variable (``contracts/settings.json``).

#### Settings.from_env *(classmethod)*

```python
from_env(cls, environ: Optional[Mapping[str, str]] = None) -> depz_camera_sdk.Settings
```

The settings ``environ`` (default: this process's environment
now) gives; a variable that is not set leaves its field's default.
``DepzError`` ``invalid_argument``: a mode ``DEPZ_RECALIBRATION``
or ``DEPZ_PROGRESS`` does not name, an address or a time the fields refuse, and
``DEPZ_CALIBRATION_API`` (removed in 0.8) set to anything.

#### Settings.recalibration_config

```python
recalibration_config(self, *, live: bool, mode: depz_camera_sdk.RecalibrationMode | str | None = None) -> depz_camera_sdk.RecalibrationConfig
```

The :class:`RecalibrationConfig` a pipeline starts with when it is
given none: ``mode`` (default: :attr:`recalibration`; neither:
continuous for a ``live`` camera, off for a recording) with the
terms that are not :attr:`recalibration_held_terms`.

### configure

```python
configure(settings: depz_camera_sdk.Settings) -> None
```

Replace the SDK's settings for this process. A relative
:attr:`Settings.cache_dir` or :attr:`Settings.data_dir` is made absolute
now (a later ``chdir`` does not move it). Child processes do not inherit them: give a child
the record (it is picklable) and call ``configure`` there.
``invalid_argument`` while the environment the SDK was imported in sets
``DEPZ_CALIBRATION_API`` (removed in 0.8).

### current_settings

```python
current_settings() -> depz_camera_sdk.Settings
```

The settings in force: the last :func:`configure`'s, else
:meth:`Settings.from_env` of the environment the SDK was imported in.

## Logging_Setup

### configure_logging

```python
configure_logging(*, component: str, level: Union[str, int] = 'INFO', log_dir: Union[str, pathlib.Path, NoneType] = None, session: Optional[str] = None, console: bool = True) -> pathlib.Path
```

Configure root logging for this process. Idempotent — the first
call wins; later calls return the active session dir unchanged.

``component`` names this process's log file (pid-suffixed when it
joins another process's ``session``; ``"sdk"`` for a standalone run). ``level`` sets the
CONSOLE threshold; the file handler always records DEBUG. ``session``
lets a child process join its parent's session directory (see
:func:`get_child_log_config`).

Returns the session directory in use. If the log directory cannot be
created (read-only install, exotic sandbox), logging degrades to
console-only rather than failing startup — that failure itself is
logged.

### enable_default_logging

```python
enable_default_logging(level: Union[str, int] = 'INFO') -> pathlib.Path
```

Opt-in convenience for SDK-standalone users::

    import depz_camera_sdk
    depz_camera_sdk.enable_default_logging()

Console + ``<log_root>/<session>/sdk.log``. Returns the session dir.
Nothing is configured at import time — this call is the opt-in.

## Errors

### DepzError

```python
class DepzError(code: depz_camera_sdk.ErrorCode | str, message: str = '', details: Optional[dict] = None) -> None
```

The one exception of the SDK: ``code`` (an :class:`ErrorCode`), ``message``
(short English, for logs) and ``details`` (a dict: what the code needs said -
a serial, a path, a schema, an HTTP status...). Details are strict JSON: str
keys, JSON values, finite numbers (a value that is not known is None); they
are serialized by :func:`details_json`.

### ErrorCode

```python
class ErrorCode(*values)
```

A stable error code: the string (``ErrorCode.CAMERA_BUSY == "camera_busy"``),
its frozen integer ``number`` (the C value) and what it ``meaning``.

## Timing

### host_clock_ns

```python
host_clock_ns() -> int
```

Now on the host clock of :attr:`FrameTiming.clock_domain`
(``"linux_monotonic"``, ``"windows_qpc"``, ``"macos_mach"``): compare a
frame's times with this, never with ``time.monotonic_ns()`` on Windows.

## Recalibration

### MEASURE_EYE_WIDTH

`int` constant.

The size of one eye, in pixels, that recalibration measures on: the camera's frame is reduced
at decoding to the nearest size not below it, and a frame whose eyes are smaller (the longer
side counts: the width, or the height of a turned eye) is not measured on - the reason is
``RecalibrationReason.LOW_RESOLUTION``, the state ``not_enough_data``, and the correction in
force (the one the camera stores) stays. Public as
``depz_camera_sdk.recalibration.MEASURE_EYE_WIDTH``, for a program that says so about a capture
mode before it starts one.
