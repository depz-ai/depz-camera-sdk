# API reference

The Python SDK as `pip install depz-camera-sdk` installs it: the modules
`depz_camera_sdk` (package depz-camera-sdk-base), `depz_camera_sdk_inference`
(depz-camera-sdk-inference) and `depz_camera_sdk_depth` (depz-camera-sdk-depth), the
union of their `__all__`. Generated from the docstrings in the source: never edit
this file.

Each camera family has its own pages next to this one:
[DEPZ Varius](varius/introduction.md) · [DEPZ Varius V](varius-v/introduction.md) · [DEPZ Minima](minima/introduction.md) · [DEPZ Clarity](clarity/introduction.md) · [DEPZ Odin](odin/introduction.md) · [DEPZ Odin Mini](odin-mini/introduction.md).

## Contents

- **Pipeline**: [`Pipeline`](#pipeline), [`Stage`](#stage), [`CanvasRequest`](#canvasrequest), [`StageGeometry`](#stagegeometry), [`StageBuildContext`](#stagebuildcontext), [`StageFrame`](#stageframe), [`StagePending`](#stagepending), [`build_pipeline`](#build_pipeline), [`register_stage_kind`](#register_stage_kind), [`PipelineConfig`](#pipelineconfig), [`PipelineInfo`](#pipelineinfo), [`FilterInfo`](#filterinfo), [`ErrorInfo`](#errorinfo), [`Stream`](#stream), [`ControlSet`](#controlset), [`Replay`](#replay), [`Recording`](#recording), [`RecordingOptions`](#recordingoptions), [`FramePacket`](#framepacket), [`Intrinsics`](#intrinsics), [`RecordingStatus`](#recordingstatus), [`RecordingResult`](#recordingresult), [`RecalibrationConfig`](#recalibrationconfig), [`RecalibrationMode`](#recalibrationmode), [`RecalibrationProfile`](#recalibrationprofile), [`RecalibrationStatus`](#recalibrationstatus), [`RecalibrationEvent`](#recalibrationevent), [`Correction`](#correction), [`PipelineMetrics`](#pipelinemetrics), [`RecalibrationState`](#recalibrationstate), [`RecalibrationGrade`](#recalibrationgrade), [`RecalibrationReason`](#recalibrationreason), [`RecalibrationUnavailable`](#recalibrationunavailable), [`RecalibrationSample`](#recalibrationsample)
- **Sources**: [`FrameSource`](#framesource), [`CameraSource`](#camerasource), [`MkvSource`](#mkvsource), [`SourceInfo`](#sourceinfo), [`SourceStats`](#sourcestats), [`RawFrame`](#rawframe), [`FrameTiming`](#frametiming), [`RECORDING_SCHEMA`](#recording_schema), [`RecordingTrack`](#recordingtrack), [`RecordingAttachment`](#recordingattachment), [`RecordedCamera`](#recordedcamera), [`RecordingInfo`](#recordinginfo), [`read_recording_info`](#read_recording_info), [`recording_json`](#recording_json)
- **Inference**: [`__version__`](#__version__), [`InferenceSettings`](#inferencesettings), [`configure_inference`](#configure_inference), [`current_inference_settings`](#current_inference_settings), [`build_inference`](#build_inference), [`download_model`](#download_model), [`is_model_cached`](#is_model_cached), [`stderr_progress`](#stderr_progress), [`input_size_support`](#input_size_support), [`list_models`](#list_models), [`ModelInfo`](#modelinfo), [`ModelVariantInfo`](#modelvariantinfo), [`get_inference`](#get_inference), [`register_inference`](#register_inference), [`cache_root`](#cache_root), [`InferenceVariant`](#inferencevariant), [`ModelFile`](#modelfile), [`onnx_variant`](#onnx_variant), [`InferenceBase`](#inferencebase), [`host_info`](#host_info), [`HostInfo`](#hostinfo), [`GpuInfo`](#gpuinfo)
- **Engines**: [`describe_engines`](#describe_engines), [`list_engines`](#list_engines), [`EngineInfo`](#engineinfo), [`model_support`](#model_support), [`ModelSupport`](#modelsupport), [`RegionLimits`](#regionlimits), [`RunningEngineInfo`](#runningengineinfo), [`default_model`](#default_model), [`engine_cache_status`](#engine_cache_status), [`EngineCacheStatus`](#enginecachestatus), [`clear_engine_caches`](#clear_engine_caches), [`InferenceEngine`](#inferenceengine), [`InferenceFuture`](#inferencefuture), [`EventFuture`](#eventfuture), [`make_engine`](#make_engine), [`parse_engine_slug`](#parse_engine_slug), [`tensorrt_precision`](#tensorrt_precision)
- **Depth**: [`__version__`](#__version__), [`DepthStage`](#depthstage), [`DepthInferenceBase`](#depthinferencebase), [`NeuralInferenceBase`](#neuralinferencebase), [`NeuralStereoInferenceBase`](#neuralstereoinferencebase), [`NeuralMonoInferenceBase`](#neuralmonoinferencebase), [`ClassicStereoInferenceBase`](#classicstereoinferencebase), [`StereoPairOutput`](#stereopairoutput), [`IMAGENET_BLOB_MEAN`](#imagenet_blob_mean), [`IMAGENET_BLOB_SCALE`](#imagenet_blob_scale), [`LiteAnyStereoInference`](#liteanystereoinference), [`LiteAnyStereoMInference`](#liteanystereominference), [`LightStereoInference`](#lightstereoinference), [`CREStereoInitialInference`](#crestereoinitialinference), [`CREStereoCombinedInference`](#crestereocombinedinference), [`CFastFoundationStereoInference`](#cfastfoundationstereoinference), [`DepthAnythingV2SmallInference`](#depthanythingv2smallinference), [`Metric3DV2VitSmallInference`](#metric3dv2vitsmallinference), [`SgbmInference`](#sgbminference), [`StereoBMInference`](#stereobminference), [`plan_region`](#plan_region), [`input_size_for_eye`](#input_size_for_eye), [`region_limits`](#region_limits), [`calibration_supports_region`](#calibration_supports_region), [`RegionPlan`](#regionplan), [`RegionStatus`](#regionstatus)
- **Calibration**: [`Calibration`](#calibration), [`CanvasLayout`](#canvaslayout), [`LensModel`](#lensmodel), [`InferenceRoi`](#inferenceroi), [`OpenCVBasicCalibration`](#opencvbasiccalibration), [`OpenCVFisheyeCalibration`](#opencvfisheyecalibration), [`EUCMCalibration`](#eucmcalibration), [`MrcalSplinedCalibration`](#mrcalsplinedcalibration)
- **Filters**: [`Filter`](#filter), [`FilterContext`](#filtercontext), [`DisparityFilter`](#disparityfilter), [`DepthFilter`](#depthfilter), [`PointCloudFilter`](#pointcloudfilter)
- **Cameras**: [`scan_cameras`](#scan_cameras), [`find_camera`](#find_camera), [`CameraStatus`](#camerastatus), [`CameraInfo`](#camerainfo), [`CalibrationSource`](#calibrationsource), [`camera_family_controls`](#camera_family_controls), [`camera_family_modes`](#camera_family_modes), [`CaptureMode`](#capturemode), [`ModeGeometry`](#modegeometry), [`CameraState`](#camerastate)
- **Controls**: [`Control`](#control), [`IntControl`](#intcontrol), [`FloatControl`](#floatcontrol), [`BoolControl`](#boolcontrol), [`StrControl`](#strcontrol)
- **Cache**: [`get_cache_dir`](#get_cache_dir)
- **Depz_Camera_Sdk**: [`__version__`](#__version__), [`CameraModel`](#cameramodel), [`camera_model_of_serial`](#camera_model_of_serial)
- **System**: [`system_info`](#system_info), [`SystemInfo`](#systeminfo), [`AttachedCamera`](#attachedcamera)
- **_Settings**: [`Settings`](#settings), [`configure`](#configure), [`current_settings`](#current_settings)
- **Logging_Setup**: [`configure_logging`](#configure_logging), [`enable_default_logging`](#enable_default_logging)
- **Errors**: [`DepzError`](#depzerror), [`ErrorCode`](#errorcode)
- **Timing**: [`host_clock_ns`](#host_clock_ns)
- **Recalibration**: [`Recalibration`](#recalibration), [`MEASURE_EYE_WIDTH`](#measure_eye_width)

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

#### Pipeline.is_running *(property)*

True while the worker thread is alive. False after a worker
crash (see :attr:`last_error`) — :meth:`stop` must still be
called then to release the source and the engine.

#### Pipeline.last_error *(property)*

What went wrong (:class:`ErrorInfo`), or ``None`` while healthy.
Set when the worker dies on an unhandled exception (:attr:`is_running`
then False; :attr:`ErrorInfo.detail` has the traceback); while it
runs, when a stage raises in ``process`` or in its pending's
``finish`` (that frame is dropped; the code is the exception's
``DepzError`` code, ``internal`` for any other exception (a bug), the
message ``"Type: message"``; cleared when a
later frame gets through its stages), or with the code ``no_frames`` when a live source has delivered no
frame for :attr:`PipelineConfig.no_frames_after_s` seconds (cleared
when frames come again); cleared by :meth:`start`. Poll together
with :attr:`is_running` to tell "stopped on request", "stalled" and
"crashed" apart.

#### Pipeline.source *(property)*

The frame source this pipeline reads from — for querying it
(``duration_us``, ``is_mono``, …). The pipeline owns its lifecycle
once started: do not ``open()`` / ``close()`` it or call ``grab()``
on it while the pipeline is running.

#### Pipeline.active_calibration *(property)*

The calibration in effect right now: the source's, with every
change made since (controls, :meth:`set_calibration`,
:meth:`apply_correction`, recalibration's corrections, a replay's
recorded history). What the worker rectifies each frame with, and
what to use for any geometry question.

#### Pipeline.metrics *(property)*

The live performance counters (a snapshot).

#### Pipeline.recalibration *(property)*

Online recalibration of the stereo calibration: its settings
(``config`` / ``configure``), ``status()``, ``history()``,
``samples()``, ``trigger()``, ``reset_correction()`` and
``set_reference_distance()``. Always present;
``recalibration.status().available`` is False for a mono camera.

#### Pipeline.replay *(property)*

Pause, seek and step a recording (:class:`Replay`); ``None`` for
a live camera.

#### Pipeline.recording *(property)*

Record the camera to an MKV file (:class:`Recording`).

#### Pipeline.stages *(property)*

The stages, in the order they run on every frame.

#### Pipeline.stage

```python
stage(self, name: str) -> depz_camera_sdk.Stage
```

The stage named ``name``; ``DepzError`` ``not_found`` when there is none.

#### Pipeline.info

```python
info(self) -> depz_camera_sdk.PipelineInfo
```

What the pipeline runs, as of now (:class:`PipelineInfo`): the
source, the stages (each one's :meth:`Stage.info`), the streams, the
canvas fit; the model, its engine and input, the region and the
filters of a depth stage.

#### Pipeline.controls

```python
controls(self, scope: str) -> depz_camera_sdk.ControlSet
```

The controls of one ``scope`` (:class:`ControlSet`):
``"pipeline"``, ``"calibration"``, ``"camera"``, ``"stage:<name>"``
(a stage's own) and the scopes a stage adds (the depth stage:
``"inference"``, ``"filter:<slug>"``, :attr:`PipelineInfo.filters`).
An unknown scope raises ``DepzError`` ``not_found``.

#### Pipeline.start

```python
start(self, progress: Optional[Callable[[str, int, int], Optional[bool]]] = None) -> None
```

Open source, warm the stages up, spawn worker.

``progress(stage, done, total)`` is told the ``"warmup"`` of the
stages (their engines) (``(0, 1)`` / ``(1, 1)``: a first compile on some engines
takes a minute) on the caller's thread; a true return at its start
cancels the start (``DepzError`` ``aborted``) —
:mod:`depz_camera_sdk.progress`.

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
the device and the engine stay held until this runs.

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

#### Pipeline.get

```python
get(self, timeout: Optional[float] = None) -> Optional[depz_camera_sdk.FramePacket]
```

Pop the next :class:`FramePacket` from the output queue.

Default ``timeout=None`` blocks until a packet arrives; it
returns ``None`` only when there is nothing more to wait for —
the pipeline is not running, or a replay reached end-of-file
(:attr:`Replay.at_eof`). Pass an explicit ``timeout=<seconds>`` to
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

#### Pipeline.set_stream_enabled

```python
set_stream_enabled(self, stream: depz_camera_sdk.Stream, enabled: bool, *, cascade: bool = False) -> tuple[bool, str]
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

### CanvasRequest

```python
class CanvasRequest(width: int, height: int, eyes: 'tuple[str, ...]' = ('left', 'right'), region: 'Optional[InferenceRoi]' = None, right_shift_px: int = 0) -> None
```

What a stage asks the pipeline to rectify onto
(:meth:`Stage.requested_canvas`). The stages of one pipeline must agree on
size, region and shift; the eyes are their union.

#### CanvasRequest.eye *(property)*

The eye the canvas's intrinsics, depth and cloud are in.

### StageGeometry

```python
class StageGeometry(canvas_width: int, canvas_height: int, fx: float, fy: float, cx: float, cy: float, baseline_m: float, eye_rotation_deg: int, is_stereo: bool, is_rectified: bool, eye: str, layout: 'Optional[CanvasLayout]' = None) -> None
```

What the pipeline tells its stages (:meth:`Stage.prepare`) before the
first frame and after every change of calibration, capture size or
request: the canvas the stage's images are on. The C form is
``depz_stage_geometry_t``.

#### StageGeometry.has_intrinsics *(property)*

The canvas has a projection matrix (:attr:`fx` is a number).

### StageBuildContext

```python
class StageBuildContext(source: 'FrameSource', progress: 'Optional[_progress.Progress]' = None) -> None
```

What a stage's builder (:func:`register_stage_kind`) gets besides its
part of the description.

### StageFrame

```python
class StageFrame(packet: depz_camera_sdk.FramePacket, left: Optional[numpy.ndarray], right: Optional[numpy.ndarray], wanted: frozenset[depz_camera_sdk.Stream]) -> None
```

The frame a stage gets in :meth:`Stage.process`: the packet being made
(the stage writes its streams into it), the canvases and the streams the
frame wants. The canvases are the pipeline's own buffers, valid until
``process`` returns (an asynchronous stage copies them into its input
then).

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

### build_pipeline

```python
build_pipeline(source: 'FrameSource', description: dict, config: 'Optional[PipelineConfig]' = None, *, progress: 'Optional[_progress.Progress]' = None) -> 'Pipeline'
```

THE factory: a :class:`Pipeline` on ``source`` running the stages
``description`` lists (``contracts/sdk/pipeline_description.schema.json``)
with ``config``. A description the schema refuses raises ``DepzError``
``invalid_argument`` (details ``path``: where); a kind no installed
module provides, ``unavailable``. The description's ``canvas`` is
:attr:`PipelineConfig.canvas_size` (a config naming another size:
``invalid_argument``, path ``/canvas``). Building a stage may download and
load its model (the depth stage: ``build_inference``), reported to
``progress`` (``progress(stage, done, total)``,
:mod:`depz_camera_sdk.progress`; a cancel raises ``aborted``). Does no
other I/O: :meth:`Pipeline.start` opens the source.

### register_stage_kind

```python
register_stage_kind(kind: str, build: 'Callable[[dict, StageBuildContext], Stage]', schema: 'Optional[dict]' = None) -> None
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

### PipelineConfig

```python
class PipelineConfig(streams: Optional[frozenset[depz_camera_sdk.Stream]] = None, max_output_queue: int = 4, pipeline_depth: Optional[int] = None, output_drop_policy: Optional[str] = None, photo_mode: bool = False, recalibration: Optional[depz_camera_sdk.RecalibrationConfig] = None, no_frames_after_s: Optional[float] = 10.0, canvas_size: Optional[tuple[int, int]] = None) -> None
```

How a :class:`Pipeline` runs: ``Pipeline(source, stages,
PipelineConfig(...))``. Every field has a default; the ones that are
also ``pipeline`` controls (``photo_mode``, ``output_drop_policy``) can
be changed while it runs (``pipeline.controls("pipeline").set(...)``).
What belongs to a stage is its own (the depth stage's region, disparity
offset and mono eye: :class:`~depz_camera_sdk_depth.DepthStage`).

### PipelineInfo

```python
class PipelineInfo(source: 'Optional[SourceInfo]', model: str, model_label: str, engine: Optional[str], input_size: 'tuple[int, int]', max_disparity_px: Optional[float], disparity_offset_verified: bool, roi: 'Optional[InferenceRoi]', streams: 'frozenset[Stream]', filters: 'tuple[FilterInfo, ...]', canvas_fit_mode: str, mono_eye_applies: bool, canvas_layout: 'Optional[CanvasLayout]' = None, canvas_intrinsics: 'Optional[Intrinsics]' = None, stages: 'tuple[dict, ...]' = ()) -> None
```

What a :class:`Pipeline` runs, as of the call
(:meth:`Pipeline.info`). The model's fields are its depth stage's (empty
without one; step 3 of the SDK split moves them to the stage's
``info()``).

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

### ControlSet

```python
class ControlSet(pipeline: 'Pipeline', scope: str) -> None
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
for is not written again.

#### ControlSet.reset

```python
reset(self) -> list[str]
```

Every control of the scope back to its default. Returns the
names not applied (``[]``: all were). For the camera (UVC cameras
keep their settings across a replug): the automatic switches off
first, so what they gate is writable, then every other control to
its default, then the switches to theirs.

### Replay

```python
class Replay(pipeline: 'Pipeline') -> None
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
class Recording(pipeline: 'Pipeline') -> None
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

### FramePacket

```python
class FramePacket(frame_number: int, pts_us: int, source_frame_idx: Optional[int] = None, timing: 'Optional[FrameTiming]' = None, left: Optional[numpy.ndarray] = None, right: Optional[numpy.ndarray] = None, rectified_left: Optional[numpy.ndarray] = None, rectified_right: Optional[numpy.ndarray] = None, disparity: Optional[numpy.ndarray] = None, depth: Optional[numpy.ndarray] = None, point_cloud: Optional[numpy.ndarray] = None, roi: 'Optional[tuple[float, float, float, float]]' = None, right_shift_px: int = 0, is_snapshot: bool = False, eye: str = 'left', intrinsics: 'Optional[Intrinsics]' = None) -> None
```

One processed stereo frame — what `pipeline.get()` returns.

All array fields are optional and may be None when their stream has
been disabled via `set_stream_enabled`. Shapes/dtypes are documented
on each field.

#### FramePacket.rectified_eye *(property)*

The rectified picture :attr:`depth` and :attr:`point_cloud` line
up with — the one to show next to them: :attr:`rectified_right`
when :attr:`eye` is ``"right"``, else :attr:`rectified_left`.

### Intrinsics

```python
class Intrinsics(fx: float, fy: float, cx: float, cy: float) -> None
```

The pinhole intrinsics of the images a pipeline delivers
(:attr:`FramePacket.rectified_left` / ``rectified_right``, and the
disparity, depth and point cloud on the same grid), in their pixels: a
point ``(X, Y, Z)`` of :attr:`FramePacket.point_cloud` is at column
``fx * X / Z + cx``, row ``fy * Y / Z + cy``. The padding and the region
of the canvas are already taken into account. All NaN for a
latitude-longitude canvas (a wide-angle lens), which has no projection
matrix. In C the four fields are flattened into ``depz_frame_info_t``
(``intrinsics_fx`` ...) and ``depz_pipeline_info_t``
(``canvas_intrinsics_fx`` ...).

### RecordingStatus

```python
class RecordingStatus(is_recording: bool, path: Optional[str], frames_written: int, bytes_written: int, dropped: int, duration_s: float, is_paused: bool = False, width: int = 0, height: int = 0, capture_mode: str = '', error: Optional[str] = None) -> None
```

### RecordingResult

```python
class RecordingResult(path: str, frames: int, bytes: int, duration_s: float, dropped: int, width: int = 0, height: int = 0, capture_mode: str = '', error: Optional[str] = None) -> None
```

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
class RecalibrationStatus(available: bool, code: Optional[depz_camera_sdk.pipeline.RecalibrationUnavailable], mode: depz_camera_sdk.RecalibrationMode, profile: depz_camera_sdk.RecalibrationProfile, state: depz_camera_sdk.pipeline.RecalibrationState, grade: depz_camera_sdk.pipeline.RecalibrationGrade, reason: Optional[depz_camera_sdk.pipeline.RecalibrationReason], misalignment_px: Optional[float], uncertainty_px: Optional[float], points: int, coverage: float, vertical_px: float, roll_deg: float, offset_px: float, correction: depz_camera_sdk.Correction, scale_verified: bool, measurements: int, corrections_applied: int, busy: bool, measure_ms: float, interval_s: float, last_event: Optional[depz_camera_sdk.RecalibrationEvent] = None, error: Optional[str] = None, unverified_terms: dict = <factory>, storage: str = 'none') -> None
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

### PipelineMetrics

```python
class PipelineMetrics(camera_fps: float, inference_fps: float, camera_drops: int, output_drops: int, camera_drops_per_s: float, output_drops_per_s: float, decode_p50_us: int, rectify_p50_us: int, inference_p50_us: int, inference_p95_us: int, postprocess_p50_us: int, worker_loop_p50_us: int, worker_loop_p95_us: int, inference_in_flight: int) -> None
```

Snapshot of pipeline performance — produced by `pipeline.metrics`.

### RecalibrationState

```python
class RecalibrationState(*values)
```

One word for what recalibration is doing (:attr:`RecalibrationStatus.state`).

### RecalibrationGrade

```python
class RecalibrationGrade(*values)
```

Quality of the calibration in use, against what the active depth
model tolerates (:attr:`RecalibrationStatus.grade`).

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
class RecalibrationSample(time: float, misalignment_px: float, uncertainty_px: float, grade: depz_camera_sdk.pipeline.RecalibrationGrade, points: int, coverage: float) -> None
```

One measurement of the alignment (:meth:`Recalibration.samples`).

#### RecalibrationSample.to_dict

```python
to_dict(self) -> dict
```

JSON-safe dict of the fields.

## Sources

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

#### FrameSource.eye_rotation_deg *(property)*

The turn of each eye (degrees, + = counter-clockwise; 0, 90 or
-90) every decode applies (:func:`rotate_eyes`): not 0 for a
camera whose sensors are mounted turned (a Varius V), whose
calibration is for the turned eyes. Taken from the camera model
the serial names, at ``open()``; 0 before.

#### FrameSource.capture_size *(property)*

``(width, height)`` of the frames in :attr:`RawFrame.payload`
— what a recorder must declare for the stream — or ``None`` when
it is the same as the delivered size reported by ``open()``.
Differs only for sources that rescale after decoding
(:class:`CameraSource` with ``output_eye``) or turn the eyes
(:attr:`eye_rotation_deg`).

#### FrameSource.decode_to_bgr

```python
decode_to_bgr(self, raw: depz_camera_sdk.RawFrame) -> Optional[numpy.ndarray]
```

Decode the wire bytes into a BGR HxWx3 uint8 array.

Default implementation handles MJPG (cv2.imdecode reads dims
from the JPEG header), YUYV and NV12 (raw layouts — frame size taken
from the ``_info`` attribute the source sets in ``open()``).
Sources with other byte layouts, or whose payload size differs
from the size they report, override.

With turned sensors (:attr:`eye_rotation_deg`) each eye comes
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
turned by :attr:`eye_rotation_deg`.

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

### CameraSource

```python
class CameraSource(camera_info: 'CameraInfo', mode: 'CaptureMode | None' = None, initial_controls: 'dict[str, float] | None' = None, output_eye: 'tuple[int, int] | None' = None, exposure_poll_s: float = 1.0) -> None
```

Live camera capture. Constructor parameters describe the desired
capture mode; `open()` actually grabs the device.

#### CameraSource.mode *(property)*

#### CameraSource.mode_slug *(property)*

Round-trip identifier for the capture mode (see
:attr:`CaptureMode.slug`). Live source returns its bound mode's
slug; recorder embeds it as a Matroska tag so replay can pick
the same :class:`CaptureMode` from the matched
:class:`CameraSpec`.

#### CameraSource.camera_controls *(property)*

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
one; Linux only), packets without a timestamp (skipped).

#### CameraSource.camera_info *(property)*

The resolved camera identity bound to this source. Always
non-None: :meth:`__init__` rejects raw paths so this is
guaranteed to carry path + sku + spec + calibration. Read by
:meth:`Pipeline.start_recording` to embed the camera-info
payload as an MKV attachment without the caller having to
plumb anything separately.

#### CameraSource.base_calibration *(property)*

Bound calibration — same object as
:attr:`camera_info.base_calibration`. Live cameras have no
playback timeline so :attr:`active_calibration` returns the
same instance.

#### CameraSource.active_calibration *(property)*

Same as :attr:`base_calibration` for live sources — no
replay timeline, no history catch-up.

#### CameraSource.list_camera_controls

```python
list_camera_controls(self) -> list[depz_camera_sdk.Control]
```

Snapshot of every camera control on this device: the camera's
:attr:`CameraInfo.controls` (what controls exist, their type, range
or members, default, automatic switch) with ``value`` read from the
device now (``None`` for one that could not be read).

Returns ``[]`` when the source isn't open or gave no control
handle.

#### CameraSource.is_live *(property)*

#### CameraSource.is_seekable *(property)*

#### CameraSource.t0_monotonic_ns *(property)*

CLOCK_MONOTONIC anchor of the first emitted frame, or None
until the pump has produced its first packet. Once set, stays
constant for the lifetime of the source. `pts_us=0` corresponds
to this anchor.

#### CameraSource.fourcc *(property)*

#### CameraSource.capture_size *(property)*

``(width, height)`` the device actually streams — the size of
every :attr:`RawFrame.payload`, and therefore of a recording.
With ``output_eye`` the delivered frames (and the
:class:`SourceInfo` from :meth:`open`) are smaller. ``None``
until the source has been opened.

#### CameraSource.open

```python
open(self) -> depz_camera_sdk.SourceInfo
```

#### CameraSource.frame_records_active *(property)*

Whether this stream's exposures come from the camera's own record
of each frame (a DEPZ Odin with the firmware feature frame-info, on
Linux) - while the thread that reads them runs.

#### CameraSource.decode_to_bgr

```python
decode_to_bgr(self, raw: depz_camera_sdk.RawFrame) -> Optional[numpy.ndarray]
```

Decode wire bytes to BGR, then resize to the delivered size
when an ``output_eye`` target is set, then turn each eye by
:attr:`eye_rotation_deg`. Overrides the base impl
because a raw (YUYV / NV12) reshape must use the CAPTURED dims (``_info`` may
already report the scaled size).

#### CameraSource.decode_to_gray

```python
decode_to_gray(self, raw: depz_camera_sdk.RawFrame, reduce: int = 1) -> Optional[numpy.ndarray]
```

Grayscale frame at the CAPTURED size divided by ``reduce`` —
never the ``output_eye`` size. See :meth:`FrameSource.decode_to_gray`.

#### CameraSource.grab

```python
grab(self, timeout: float = 1.0) -> Optional[depz_camera_sdk.RawFrame]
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

#### CameraSource.close

```python
close(self) -> None
```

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

#### CameraSource.eye_rotation_deg *(property)*

The turn of each eye (degrees, + = counter-clockwise; 0, 90 or
-90) every decode applies (:func:`rotate_eyes`): not 0 for a
camera whose sensors are mounted turned (a Varius V), whose
calibration is for the turned eyes. Taken from the camera model
the serial names, at ``open()``; 0 before.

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

#### CameraSource.is_pausable *(property)*

True iff `pause()` / `resume()` are meaningful for this source.
Live cameras hardware-pace and can't be paused without dropping
frames; only replay sources implement pause.

#### CameraSource.is_paused *(property)*

Current pause state. Always False for non-pausable sources.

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

#### MkvSource.is_live *(property)*

#### MkvSource.is_seekable *(property)*

#### MkvSource.at_eof *(property)*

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

#### MkvSource.duration_us *(property)*

#### MkvSource.frame_count *(property)*

Number of video frames in the recording — exact, from the
packet index built by :meth:`open`. 0 before ``open()`` and when
the source was created with ``build_frame_index=False``.

#### MkvSource.replay_mode *(property)*

``"realtime"`` or ``"every_frame"`` — fixed at construction.

#### MkvSource.loop *(property)*

Whether playback rewinds to the first frame at end-of-file
instead of stopping there. May be switched while playing; it is
read each time the end is reached.

#### MkvSource.embedded_camera_info *(property)*

A copy of the recording's camera record (``camera.json``: the
serial, the name, the firmware, the calibration's number, scheme,
crc and source, ``base_calibration``, ``stored_correction``), or
``None`` when the file carries none.

#### MkvSource.fps_target *(property)*

The rate the recorded capture mode declares (its ``CAPTURE_MODE``
slug; 30 without one). Not the rate delivered (:attr:`fps_measured`);
playback does not use it.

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

#### MkvSource.fps_measured *(property)*

Rate the file actually plays at, derived from the frame-pts
index. ``None`` when the index was not built.

#### MkvSource.t0_monotonic_ns *(property)*

#### MkvSource.t0_utc_ns *(property)*

#### MkvSource.clock_domain *(property)*

#### MkvSource.recorded_camera_controls *(property)*

The camera controls recorded at the current frame (advanced
with every grab, step and seek); ``{}`` before the first packet.

#### MkvSource.recorded_pipeline *(property)*

The pipeline settings recorded at the current frame
(``mono_eye``); ``{}`` before the first packet.

#### MkvSource.list_camera_controls

```python
list_camera_controls(self) -> list
```

Replay-time camera-control snapshot — exactly the same shape
:class:`CameraSource.list_camera_controls` returns for live
cameras, so consumer UIs (web-viewer's camera panel) get live-
updating values during playback without special-casing replay.

Built from the matched :class:`CameraSpec`'s control literals
plus the ``camera_controls`` packet in force (advanced per frame). Empty list
when no SKU / spec match (recordings from cameras the SDK
doesn't know).

#### MkvSource.open

```python
open(self) -> depz_camera_sdk.SourceInfo
```

#### MkvSource.is_pausable *(property)*

#### MkvSource.pause

```python
pause(self) -> None
```

#### MkvSource.resume

```python
resume(self) -> None
```

#### MkvSource.is_paused *(property)*

#### MkvSource.grab

```python
grab(self, timeout: float = 1.0) -> Optional[depz_camera_sdk.RawFrame]
```

#### MkvSource.seek_relative_us

```python
seek_relative_us(self, pts_us: int) -> None
```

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

#### MkvSource.close

```python
close(self) -> None
```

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

#### MkvSource.is_mono *(property)*

True when the source delivers a single-eye frame (no SBS
split). Live cameras read this from the active
:class:`CaptureMode`; replay sources read it from the embedded
calibration's :attr:`Calibration.is_stereo` (inverted). Default
False keeps existing stereo sources unaffected.

#### MkvSource.eye_rotation_deg *(property)*

The turn of each eye (degrees, + = counter-clockwise; 0, 90 or
-90) every decode applies (:func:`rotate_eyes`): not 0 for a
camera whose sensors are mounted turned (a Varius V), whose
calibration is for the turned eyes. Taken from the camera model
the serial names, at ``open()``; 0 before.

#### MkvSource.decode_to_bgr

```python
decode_to_bgr(self, raw: depz_camera_sdk.RawFrame) -> Optional[numpy.ndarray]
```

Decode the wire bytes into a BGR HxWx3 uint8 array.

Default implementation handles MJPG (cv2.imdecode reads dims
from the JPEG header), YUYV and NV12 (raw layouts — frame size taken
from the ``_info`` attribute the source sets in ``open()``).
Sources with other byte layouts, or whose payload size differs
from the size they report, override.

With turned sensors (:attr:`eye_rotation_deg`) each eye comes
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
turned by :attr:`eye_rotation_deg`.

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

### SourceInfo

```python
class SourceInfo(name: str, serial: str, width: int, height: int, fps: float, is_live: bool, clock_domain: str, camera_family: Optional[str] = None) -> None
```

Geometry + identity descriptor for a live or replayed source (a
frame source's; the attached camera itself is
:class:`~depz_camera_sdk.cameras.CameraInfo`).

### SourceStats

```python
class SourceStats(frames_captured: int = 0, frames_lost: int = 0, packets_without_time: int = 0) -> None
```

A frame source's counters (:meth:`FrameSource.stats`), read at one
moment. All zero for a source that counts nothing (a recording, a
mock).

### RawFrame

```python
class RawFrame(payload: bytes, pts_us: int, sequence: int, source_frame_idx: Optional[int] = None, timing: 'Optional[FrameTiming]' = None, device_time: 'Optional[UvcFrameTime]' = None, frame_record: 'Optional[CameraFrameRecord]' = None) -> None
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
class FrameTiming(exposure_start_ns: int, exposure_end_ns: int, exposure_ns: int, row_time_ns: int, timestamp_uncertainty_ns: int, exposure_uncertainty_ns: int, clock_domain: str, utc_offset_ns: Optional[int], time_source: str, rows: int = 0) -> None
```

When a frame was exposed, row by row, on the host clock.

A DEPZ camera has a rolling shutter: row ``y`` of the frame (``y`` = 0
at the top of the captured frame, before any turn of a Varius V's eyes)
was exposed from ``exposure_start_ns + y * row_time_ns`` for
``exposure_ns``; it ended at ``exposure_start_ns + exposure_ns +
y * row_time_ns``. :attr:`exposure_end_ns` is the end of the last row's.

The rows are those of the CAPTURED frame (:attr:`rows` of them, per eye):
a source that delivers a smaller frame (``output_eye``: Clarity and Odin
capture 720 rows and deliver 360 by default) delivers rows that span
several - give :meth:`row_exposure_ns` the delivered frame's height
(``rows=``). A Varius V's delivered eyes are turned: the captured rows are
their columns.

Times are integer nanoseconds on the host clock :attr:`clock_domain`
(:func:`depz_camera_sdk.host_clock_ns` reads it now); UTC is
``t + utc_offset_ns``. How good they are says
:attr:`timestamp_uncertainty_ns` (when rows were read out) and
:attr:`exposure_uncertainty_ns` (how long they were exposed), honestly:
a camera clock read through the Linux metadata node gives tens of
microseconds, a frame timed by its arrival (Windows, macOS) milliseconds.
The model and its constants: ``contracts/camera-timing/``.

#### FrameTiming.mid_exposure_ns *(property)*

The middle of the frame's exposure (middle row, middle of its
exposure): one number for those who need one.

#### FrameTiming.row_exposure_ns

```python
row_exposure_ns(self, row: int, rows: Optional[int] = None) -> tuple[int, int]
```

``(start, end)`` of the exposure of row ``row`` (host clock, ns): a
row of the captured frame, or - with ``rows`` - of a frame of ``rows``
rows showing the same picture (the delivered frame of a source with
``output_eye``): its centre on the captured rows (the rows it averages).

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
class RecordedCamera(serial: 'str', name: 'str', firmware: 'Optional[int]', calibration_number: 'Optional[int]', calibration_scheme: 'Optional[int]', calibration_crc: 'Optional[str]', calibration_source: 'Optional[str]', base_calibration: 'Optional[dict]', stored_correction: 'Optional[Correction]') -> None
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
read_recording_info(path: 'str | Path') -> depz_camera_sdk.sources.recording_schema.RecordingInfo
```

The tags and the camera record of the recording at ``path`` (its header:
no frame is read). Refuses a file of another schema as
:class:`~depz_camera_sdk.MkvSource` does: ``DepzError``
``recording_needs_migration`` (schema 3) or ``recording_unsupported``; ``not_found`` /
``io_error`` for a file that is not there or cannot be read.

### recording_json

```python
recording_json(value, *, indent: 'int | None' = None) -> bytes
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
class InferenceSettings(tensorrt_opt_level: int = 1, rknn_runtime: Optional[str] = None, model_index: Optional[str] = None) -> None
```

Everything the engines would otherwise take from the environment.

The package starts with :meth:`from_env` of the environment it was
imported in; :func:`configure_inference` replaces the settings for the
process. Each field names its ``DEPZ_*`` variable
(``contracts/settings.json`` ``inference_settings``).

#### InferenceSettings.from_env *(classmethod)*

```python
from_env(cls, environ: Optional[Mapping[str, str]] = None) -> 'InferenceSettings'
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
build_inference(inference_slug: str, inference_variant_slug: str, *, engine: Optional[str] = None, input_size: Optional[tuple[int, int]] = None, progress: Optional[Callable[[str, int, int], Optional[bool]]] = None, engine_options: Optional[dict] = None) -> depz_camera_sdk_inference.InferenceBase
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

``progress(stage, done, total)`` — told, on the caller's thread, the
``"download"`` bytes, ``"prepare"`` (the engine is created for the
model) and ``"build"`` (TensorRT builds a plan: minutes, once); a true
return cancels the call (``aborted``) —
:mod:`depz_camera_sdk.progress`. Silent without one;
:func:`stderr_progress` draws a console line.

``input_size`` — ``(H, W)`` of the model input when it should differ
from the variant's own, e.g. the canvas of a region of interest
(``depz_camera_sdk_depth.roi_canvas_size``). A classical matcher takes any size. A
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
``do_models_cache``, TensorRT ``builder_optimization_level``. An option
that engine does not take, or a wrong value, is ``DepzError``
``invalid_argument`` (before anything is downloaded). What
``build_inference`` sets itself (``engines.json`` ``make_engine_options``
of the kind: the input shape, the output, the precision,
the board's processor, ``cache_dir``) is not an option here: build the
engine yourself for those: ``cls(engine=make_engine(slug, path, **options))``.

### download_model

```python
download_model(inference_slug: str, inference_variant_slug: str, *, engine: Optional[str] = None, input_size: Optional[tuple[int, int]] = None, progress: Optional[Callable[[str, int, int], Optional[bool]]] = None) -> list[pathlib.Path]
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
``download_failed``. ``progress(stage, done, total)`` is told the
``"download"`` bytes on the caller's thread; a true return cancels
(``aborted``) — :mod:`depz_camera_sdk.progress`.

### is_model_cached

```python
is_model_cached(inference_slug: str, variant_slug: str, *, engine: Optional[str] = None, input_size: Optional[tuple[int, int]] = None) -> bool
```

Whether the file :func:`build_inference` would run for the same
arguments is in the cache already (a start then downloads nothing):
on the Rockchip NPU the file DEPZ built for this board and size, at
a size that is not the variant's own the family's free-size file or
the catalog file of that size, else the variant's files. With no
``engine`` the engine :func:`build_inference` would choose.
Read-only: ``stat()`` calls, no download, no hashing. A model that
cannot run on the engine (or at the size) is ``False``.

### stderr_progress

```python
stderr_progress() -> Callable[[str, int, int], Optional[bool]]
```

A ``progress`` function (:mod:`depz_camera_sdk.progress`)
that draws a one-line display on stderr — for scripts and CLIs; the
library itself never prints. A download shows its bytes (throttled to
~10 Hz, the line ends when it completes); the other stages print their
name when they start. Make a fresh one per call::

    build_inference(slug, variant, progress=stderr_progress())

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
(without the sizes whose files were measured on a board of this
processor outside the tolerance). Pure — no downloads.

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
class ModelInfo(slug: str, label: str, neural: bool, mono: bool, outputs_depth: bool, licence: Optional[str], licence_url: Optional[str], default_for: Optional[str], default_variant: Optional[str], variants: tuple[depz_camera_sdk_inference.ModelVariantInfo, ...], max_disparity_px: Optional[float] = None, disparity_offset_verified: bool = False, consistency_check: bool = False) -> None
```

One model of the catalog (:func:`list_models`).

### ModelVariantInfo

```python
class ModelVariantInfo(slug: str, label: str, input_size: Optional[tuple[int, int]], disparity_error_px: Optional[float] = None) -> None
```

One variant of a model (:attr:`ModelInfo.variants`).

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

### cache_root

```python
cache_root() -> pathlib.Path
```

Root directory of the downloaded-model cache: ``models/`` under
the SDK-wide cache root (:func:`depz_camera_sdk.get_cache_dir`), so
one :attr:`depz_camera_sdk.Settings.cache_dir` call moves everything.
Created lazily by :meth:`InferenceVariant.resolve_files` when the
first variant lands.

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
``<cache_root>/<inference_slug>/<slug>/``.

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
(never on a cache hit); pass :func:`stderr_progress` for a
ready-made console progress line.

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

Ensure the file is on disk at ``target``: no-op if
:meth:`is_cached`, otherwise download it. Safe to call from
several processes at once — one downloads, the others wait and
then find the file cached.

#### ModelFile.download

```python
download(self, target: pathlib.Path, download_progress_cb: Optional[Callable[[int, int], NoneType]] = None, *, timeout: float = 30.0) -> None
```

Fetch the file and land it at ``target`` atomically, replacing
whatever is there. Direct download by default; archive-extract
flow when :attr:`archive_member` is set.

The stored file is verified against :attr:`size_bytes` and
:attr:`sha256` (when declared) and, for direct downloads,
against the server's Content-Length; on any mismatch nothing is
cached and :class:`DownloadError` (a ``RuntimeError``, code
``download_failed``) is raised — as for a slug that does not
resolve or a failed transfer. ``timeout`` bounds each
connect / read, not the whole transfer. Concurrent downloads of
the same target — other threads or other processes — are
serialized by a lock file next to it.

### onnx_variant

```python
onnx_variant(*, slug: str, label: str, input_size: tuple[int, int], model_slug: str, selector_meta: dict, archive_member: Optional[str] = None, sha256: Optional[str] = None, size_bytes: Optional[int] = None) -> depz_camera_sdk_inference.InferenceVariant
```

The common catalog entry: one ONNX file, stored as ``model.onnx``
in the variant's cache directory, running at a fixed ``input_size``
``(H, W)``. ``model_slug`` is the model-registry identifier of the
download (see :class:`ModelFile`); ``archive_member`` names the
``.onnx`` inside it when the download is a zip. ``selector_meta``
lands in ``configurations["selector_meta"]``.

A slug of ``contracts/models/catalog.json`` takes its SHA-256, size
and ZIP member from there (the one place they are written); the
arguments are for a model outside the catalog.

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
model_support(family: str, variant: Optional[str], engine: str, input_size: Optional[tuple[int, int]] = None) -> depz_camera_sdk_inference.ModelSupport
```

Whether ``engine`` may run ``family`` / ``variant`` (at
``input_size`` ``(H, W)``, else the variant's own size), from
``contracts/models/compat.json`` and the size data. Not ok: a
``never`` entry (C-Fast-FoundationStereo on the Rockchip NPU and the
Intel NPU, Depth Anything on TensorRT, Metric3D on the Intel NPU), a
TensorRT precision below the verified one (Metric3D on
``tensorrt-fp16``), a size below the engine's ``min_input`` (the Intel
NPU on small Lite Any Stereo inputs) or at one of its ``refused_from``
sizes (C-FFS on TensorRT at 1920x1088, on ``tensorrt-fp16`` from 960
px), or — on the Rockchip NPU — a size DEPZ did not build for this
board, or whose file was measured on such a board outside the
tolerance (``contracts/models/artifacts.json``). OpenVINO device suffixes
(``NPU.0``) are ignored; the slug is taken in any case (``openvino-npu``
is ``openvino-NPU``), and one that is not an engine of the SDK is not
ok (``unknown_engine``). Says nothing about whether this host has the
engine (:func:`~depz_camera_sdk_inference.describe_engines`). Pure — no download.

``build_inference(..., engine=engine)`` raises
``DepzError`` (``model_not_offered``) with :attr:`ModelSupport.reason` exactly
when this is not ok. A ``family`` that is not a ``str`` is ``DepzError``
``invalid_argument`` (details: ``family``, its repr).

### ModelSupport

```python
class ModelSupport(family: str, variant: Optional[str], engine: str, input_size: Optional[tuple[int, int]], ok: bool, code: Optional[str], reason: Optional[str], precision: Optional[str], verified: bool = True, region_kind: str = 'any', region_sizes: tuple[tuple[int, int], ...] = (), region_limits: depz_camera_sdk_inference.RegionLimits = <factory>, min_input: Optional[tuple[int, int]] = None) -> None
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
default_model(engine_slug: Optional[str]) -> Optional[tuple[str, str]]
```

The model ``(family, variant)`` to run on ``engine_slug`` when
nobody chooses one, or None when the engine has no default of its own
(the caller's applies: the catalog's recommended model,
:attr:`ModelInfo.default_for <depz_camera_sdk_inference.ModelInfo.default_for>`,
the viewer's preset order). On the Rockchip NPU it is the board's
``default`` of ``contracts/models/prebuilt_sizes.json``: a whole frame
at the PC size - Lite Any Stereo M on the strong NPUs (RK3588 / RK3576),
S on the weak ones - never a strip or a region. On a CPU board of
``devices.json`` ``boards`` (Raspberry Pi 4) it is the board's
``default`` on the engines it names: a whole frame at the size the
board runs at a usable frame rate.

Pure data, a recommendation for a program to show or offer: the SDK
never applies it. A pipeline, :func:`~depz_camera_sdk_inference.build_inference`
and :class:`~depz_camera_sdk_depth.DepthStage` always take the model
the program names (there is no default model); a program (the viewer)
decides whether to use this one.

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
clear_engine_caches(kinds: 'tuple[str, ...] | list[str] | None' = None, *, family: Optional[str] = None, variant: Optional[str] = None) -> 'list[str]'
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

The precision ``inference_slug`` is verified for on TensorRT
(``"fp16"`` / ``"fp32"``), or None: not verified, stay on CUDA.
Families missing from the table (a user's own model) are None.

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

The filter chain, in its order (scopes ``"filter:<slug>"``).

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
:func:`~depz_camera_sdk_depth.roi_canvas_size`) and a new
pipeline. Depth, disparity, the rectified images and the point
cloud of every later packet cover the region only; the cloud stays
in the camera's coordinates (:attr:`FramePacket.roi` tells which part
of the frame a packet covers). A running pipeline applies it between
frames.

#### DepthStage.control_set

```python
control_set(self, name: str, value: Any) -> Any
```

#### DepthStage.requested_canvas

```python
requested_canvas(self) -> Optional[depz_camera_sdk.CanvasRequest]
```

#### DepthStage.prepare

```python
prepare(self, geometry: depz_camera_sdk.StageGeometry) -> None
```

#### DepthStage.process

```python
process(self, frame: depz_camera_sdk.StageFrame) -> depz_camera_sdk_depth.stage._DepthPending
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
them and scale their output to metric depth.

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
them and scale their output to metric depth.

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

#### NeuralInferenceBase.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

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
disparity in canvas pixels. Per-network classes
(:class:`LightStereoInference`, :class:`CREStereoInitialInference`,
…) set class attributes and override only what differs.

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
them and scale their output to metric depth.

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

#### NeuralStereoInferenceBase.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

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
| `depth_scale` |  | `1.0` | 0.001…1000.0 step 0.001 | — |
| `depth_offset` |  | `0.0` | -100.0…100.0 step 0.01 | m |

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
them and scale their output to metric depth.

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

#### NeuralMonoInferenceBase.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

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
control_set(self, name, value)
```

#### ClassicStereoInferenceBase.max_disparity_px *(property)*

The model's disparity ceiling in input pixels (the catalog's
``max_disparity_px``; :attr:`MAX_DISPARITY_PX` for a model outside
it); objects nearer than the matching distance come out wrong.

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
them and scale their output to metric depth.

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

### LiteAnyStereoInference

```python
class LiteAnyStereoInference(engine: depz_camera_sdk_inference.engines.InferenceEngine) -> None
```

LiteAnyStereo V2 S — fast disparity stereo. Takes RGB 0..255 (the
network normalises internally). Its variants - one per camera feed
width, the height padded to /32 - and their measured facts are
``contracts/models.json``.

The M size is :class:`LiteAnyStereoMInference` — a separate family,
because the viewer keys the active preset card, its resolution list
and the chosen resolution by family.

**Runtime controls** — read via the attribute, set via the owner's `set_*` API:

| control | type | default | range / values | unit |
|---|---|---|---|---|
| `consistency_check` |  | `False` | — | — |
| `consistency_tolerance` |  | `1.0` | 0.25…8.0 step 0.25 | px |

#### LiteAnyStereoInference.submit

```python
submit(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray | None) -> depz_camera_sdk_inference.engines.InferenceFuture
```

#### LiteAnyStereoInference.preprocess

```python
preprocess(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray | None) -> tuple[numpy.ndarray, ...]
```

#### LiteAnyStereoInference.postprocess

```python
postprocess(self, raw_output: numpy.ndarray, canvas_layout: depz_camera_sdk.CanvasLayout) -> numpy.ndarray
```

#### LiteAnyStereoInference.make_blob_params *(classmethod)*

```python
make_blob_params(cls) -> cv2.dnn.Image2BlobParams
```

The network's input recipe as ``cv2.dnn.Image2BlobParams``:
BGR uint8 HxWx3 → RGB, ``(x - BLOB_MEAN) * BLOB_SCALE``, NCHW
float32, no resize. A classmethod so tools can preprocess for a
network without building an engine:
``cv2.dnn.blobFromImageWithParams(img, cls.make_blob_params())``.

#### LiteAnyStereoInference.engine_slug *(property)*

Engine slug (e.g. ``"openvino-CPU"``). Read from the engine
instance, which :func:`make_engine` stamps at construction.

#### LiteAnyStereoInference.model_path *(property)*

Resolved absolute path of the .onnx file.

#### LiteAnyStereoInference.input_size *(property)*

#### LiteAnyStereoInference.label *(property)*

#### LiteAnyStereoInference.parallel_runs *(property)*

#### LiteAnyStereoInference.engine_info

```python
engine_info(self) -> Optional[depz_camera_sdk_inference.RunningEngineInfo]
```

#### LiteAnyStereoInference.warmup

```python
warmup(self) -> None
```

#### LiteAnyStereoInference.abort

```python
abort(self) -> None
```

#### LiteAnyStereoInference.shutdown

```python
shutdown(self, abandon: bool = False) -> None
```

#### LiteAnyStereoInference.max_disparity_px *(property)*

The model's disparity ceiling in input pixels (the catalog's
``max_disparity_px``; :attr:`MAX_DISPARITY_PX` for a model outside
it); objects nearer than the matching distance come out wrong.

#### LiteAnyStereoInference.disparity_offset_verified *(property)*

Whether a disparity offset was measured to work with this model
(the catalog's ``disparity_offset_verified``;
:attr:`DISPARITY_OFFSET_VERIFIED` for a model outside it).

#### LiteAnyStereoInference.set_intrinsics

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
them and scale their output to metric depth.

#### LiteAnyStereoInference.variants *(classmethod)*

```python
variants(cls) -> tuple
```

Catalog of every supported variant (:class:`InferenceVariant`),
each bound to this inference's :data:`SLUG` (the cache layout, the
download flow and :func:`build_inference` need that back-pointer).
Pure — no I/O, cheap to recompute.

Do not override: declare the variants in :meth:`_variants`.

#### LiteAnyStereoInference.get_variant *(classmethod)*

```python
get_variant(cls, slug: str)
```

Look up a single variant by slug. Convenience over
``next(v for v in cls.variants() if v.slug == slug)``. An
unknown slug raises ``DepzError`` with the code ``not_found``
(the known variant slugs in its details).

#### LiteAnyStereoInference.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### LiteAnyStereoInference.control_set

```python
control_set(self, name: str, value: Any) -> Any
```

Apply one control update: look up descriptor, coerce + clamp by
``type``/``min``/``max``/``step``/``enum_values``, ``setattr``
onto ``_control_<name>``. Returns the value actually stored.

Subclasses override to add side effects (e.g. SGBM rebuilds
its matcher when controls change) — call ``super().control_set(...)``
for the coerce/store, then act on the new value.

#### LiteAnyStereoInference.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### LiteAnyStereoInference.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

### LiteAnyStereoMInference

```python
class LiteAnyStereoMInference(engine: depz_camera_sdk_inference.engines.InferenceEngine) -> None
```

LiteAnyStereo V2 M — the same network with a deeper cost
aggregation: about a third slower than S and clearly more accurate
(Middlebury zero-shot Bad2.0 5.47 vs 8.87 in the paper). Same input
and output contract as S.

**Runtime controls** — read via the attribute, set via the owner's `set_*` API:

| control | type | default | range / values | unit |
|---|---|---|---|---|
| `consistency_check` |  | `False` | — | — |
| `consistency_tolerance` |  | `1.0` | 0.25…8.0 step 0.25 | px |

#### LiteAnyStereoMInference.submit

```python
submit(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray | None) -> depz_camera_sdk_inference.engines.InferenceFuture
```

#### LiteAnyStereoMInference.preprocess

```python
preprocess(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray | None) -> tuple[numpy.ndarray, ...]
```

#### LiteAnyStereoMInference.postprocess

```python
postprocess(self, raw_output: numpy.ndarray, canvas_layout: depz_camera_sdk.CanvasLayout) -> numpy.ndarray
```

#### LiteAnyStereoMInference.make_blob_params *(classmethod)*

```python
make_blob_params(cls) -> cv2.dnn.Image2BlobParams
```

The network's input recipe as ``cv2.dnn.Image2BlobParams``:
BGR uint8 HxWx3 → RGB, ``(x - BLOB_MEAN) * BLOB_SCALE``, NCHW
float32, no resize. A classmethod so tools can preprocess for a
network without building an engine:
``cv2.dnn.blobFromImageWithParams(img, cls.make_blob_params())``.

#### LiteAnyStereoMInference.engine_slug *(property)*

Engine slug (e.g. ``"openvino-CPU"``). Read from the engine
instance, which :func:`make_engine` stamps at construction.

#### LiteAnyStereoMInference.model_path *(property)*

Resolved absolute path of the .onnx file.

#### LiteAnyStereoMInference.input_size *(property)*

#### LiteAnyStereoMInference.label *(property)*

#### LiteAnyStereoMInference.parallel_runs *(property)*

#### LiteAnyStereoMInference.engine_info

```python
engine_info(self) -> Optional[depz_camera_sdk_inference.RunningEngineInfo]
```

#### LiteAnyStereoMInference.warmup

```python
warmup(self) -> None
```

#### LiteAnyStereoMInference.abort

```python
abort(self) -> None
```

#### LiteAnyStereoMInference.shutdown

```python
shutdown(self, abandon: bool = False) -> None
```

#### LiteAnyStereoMInference.max_disparity_px *(property)*

The model's disparity ceiling in input pixels (the catalog's
``max_disparity_px``; :attr:`MAX_DISPARITY_PX` for a model outside
it); objects nearer than the matching distance come out wrong.

#### LiteAnyStereoMInference.disparity_offset_verified *(property)*

Whether a disparity offset was measured to work with this model
(the catalog's ``disparity_offset_verified``;
:attr:`DISPARITY_OFFSET_VERIFIED` for a model outside it).

#### LiteAnyStereoMInference.set_intrinsics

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
them and scale their output to metric depth.

#### LiteAnyStereoMInference.variants *(classmethod)*

```python
variants(cls) -> tuple
```

Catalog of every supported variant (:class:`InferenceVariant`),
each bound to this inference's :data:`SLUG` (the cache layout, the
download flow and :func:`build_inference` need that back-pointer).
Pure — no I/O, cheap to recompute.

Do not override: declare the variants in :meth:`_variants`.

#### LiteAnyStereoMInference.get_variant *(classmethod)*

```python
get_variant(cls, slug: str)
```

Look up a single variant by slug. Convenience over
``next(v for v in cls.variants() if v.slug == slug)``. An
unknown slug raises ``DepzError`` with the code ``not_found``
(the known variant slugs in its details).

#### LiteAnyStereoMInference.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### LiteAnyStereoMInference.control_set

```python
control_set(self, name: str, value: Any) -> Any
```

Apply one control update: look up descriptor, coerce + clamp by
``type``/``min``/``max``/``step``/``enum_values``, ``setattr``
onto ``_control_<name>``. Returns the value actually stored.

Subclasses override to add side effects (e.g. SGBM rebuilds
its matcher when controls change) — call ``super().control_set(...)``
for the coerce/store, then act on the new value.

#### LiteAnyStereoMInference.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### LiteAnyStereoMInference.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

### LightStereoInference

```python
class LightStereoInference(engine: depz_camera_sdk_inference.engines.InferenceEngine) -> None
```

LightStereo — fast disparity stereo. ImageNet-normalised input;
the ONNX exports pin (H, W) in the graph.

**Runtime controls** — read via the attribute, set via the owner's `set_*` API:

| control | type | default | range / values | unit |
|---|---|---|---|---|
| `consistency_check` |  | `False` | — | — |
| `consistency_tolerance` |  | `1.0` | 0.25…8.0 step 0.25 | px |

#### LightStereoInference.submit

```python
submit(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray | None) -> depz_camera_sdk_inference.engines.InferenceFuture
```

#### LightStereoInference.preprocess

```python
preprocess(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray | None) -> tuple[numpy.ndarray, ...]
```

#### LightStereoInference.postprocess

```python
postprocess(self, raw_output: numpy.ndarray, canvas_layout: depz_camera_sdk.CanvasLayout) -> numpy.ndarray
```

#### LightStereoInference.make_blob_params *(classmethod)*

```python
make_blob_params(cls) -> cv2.dnn.Image2BlobParams
```

The network's input recipe as ``cv2.dnn.Image2BlobParams``:
BGR uint8 HxWx3 → RGB, ``(x - BLOB_MEAN) * BLOB_SCALE``, NCHW
float32, no resize. A classmethod so tools can preprocess for a
network without building an engine:
``cv2.dnn.blobFromImageWithParams(img, cls.make_blob_params())``.

#### LightStereoInference.engine_slug *(property)*

Engine slug (e.g. ``"openvino-CPU"``). Read from the engine
instance, which :func:`make_engine` stamps at construction.

#### LightStereoInference.model_path *(property)*

Resolved absolute path of the .onnx file.

#### LightStereoInference.input_size *(property)*

#### LightStereoInference.label *(property)*

#### LightStereoInference.parallel_runs *(property)*

#### LightStereoInference.engine_info

```python
engine_info(self) -> Optional[depz_camera_sdk_inference.RunningEngineInfo]
```

#### LightStereoInference.warmup

```python
warmup(self) -> None
```

#### LightStereoInference.abort

```python
abort(self) -> None
```

#### LightStereoInference.shutdown

```python
shutdown(self, abandon: bool = False) -> None
```

#### LightStereoInference.max_disparity_px *(property)*

The model's disparity ceiling in input pixels (the catalog's
``max_disparity_px``; :attr:`MAX_DISPARITY_PX` for a model outside
it); objects nearer than the matching distance come out wrong.

#### LightStereoInference.disparity_offset_verified *(property)*

Whether a disparity offset was measured to work with this model
(the catalog's ``disparity_offset_verified``;
:attr:`DISPARITY_OFFSET_VERIFIED` for a model outside it).

#### LightStereoInference.set_intrinsics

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
them and scale their output to metric depth.

#### LightStereoInference.variants *(classmethod)*

```python
variants(cls) -> tuple
```

Catalog of every supported variant (:class:`InferenceVariant`),
each bound to this inference's :data:`SLUG` (the cache layout, the
download flow and :func:`build_inference` need that back-pointer).
Pure — no I/O, cheap to recompute.

Do not override: declare the variants in :meth:`_variants`.

#### LightStereoInference.get_variant *(classmethod)*

```python
get_variant(cls, slug: str)
```

Look up a single variant by slug. Convenience over
``next(v for v in cls.variants() if v.slug == slug)``. An
unknown slug raises ``DepzError`` with the code ``not_found``
(the known variant slugs in its details).

#### LightStereoInference.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### LightStereoInference.control_set

```python
control_set(self, name: str, value: Any) -> Any
```

Apply one control update: look up descriptor, coerce + clamp by
``type``/``min``/``max``/``step``/``enum_values``, ``setattr``
onto ``_control_<name>``. Returns the value actually stored.

Subclasses override to add side effects (e.g. SGBM rebuilds
its matcher when controls change) — call ``super().control_set(...)``
for the coerce/store, then act on the new value.

#### LightStereoInference.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### LightStereoInference.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

### CREStereoInitialInference

```python
class CREStereoInitialInference(engine: depz_camera_sdk_inference.engines.InferenceEngine) -> None
```

High-accuracy stereo (CREStereo iter2 init export).

**Runtime controls** — read via the attribute, set via the owner's `set_*` API:

| control | type | default | range / values | unit |
|---|---|---|---|---|
| `consistency_check` |  | `False` | — | — |
| `consistency_tolerance` |  | `1.0` | 0.25…8.0 step 0.25 | px |

#### CREStereoInitialInference.submit

```python
submit(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray | None) -> depz_camera_sdk_inference.engines.InferenceFuture
```

#### CREStereoInitialInference.preprocess

```python
preprocess(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray | None) -> tuple[numpy.ndarray, ...]
```

#### CREStereoInitialInference.postprocess

```python
postprocess(self, raw_output: numpy.ndarray, canvas_layout: depz_camera_sdk.CanvasLayout) -> numpy.ndarray
```

#### CREStereoInitialInference.make_blob_params *(classmethod)*

```python
make_blob_params(cls) -> cv2.dnn.Image2BlobParams
```

The network's input recipe as ``cv2.dnn.Image2BlobParams``:
BGR uint8 HxWx3 → RGB, ``(x - BLOB_MEAN) * BLOB_SCALE``, NCHW
float32, no resize. A classmethod so tools can preprocess for a
network without building an engine:
``cv2.dnn.blobFromImageWithParams(img, cls.make_blob_params())``.

#### CREStereoInitialInference.engine_slug *(property)*

Engine slug (e.g. ``"openvino-CPU"``). Read from the engine
instance, which :func:`make_engine` stamps at construction.

#### CREStereoInitialInference.model_path *(property)*

Resolved absolute path of the .onnx file.

#### CREStereoInitialInference.input_size *(property)*

#### CREStereoInitialInference.label *(property)*

#### CREStereoInitialInference.parallel_runs *(property)*

#### CREStereoInitialInference.engine_info

```python
engine_info(self) -> Optional[depz_camera_sdk_inference.RunningEngineInfo]
```

#### CREStereoInitialInference.warmup

```python
warmup(self) -> None
```

#### CREStereoInitialInference.abort

```python
abort(self) -> None
```

#### CREStereoInitialInference.shutdown

```python
shutdown(self, abandon: bool = False) -> None
```

#### CREStereoInitialInference.max_disparity_px *(property)*

The model's disparity ceiling in input pixels (the catalog's
``max_disparity_px``; :attr:`MAX_DISPARITY_PX` for a model outside
it); objects nearer than the matching distance come out wrong.

#### CREStereoInitialInference.disparity_offset_verified *(property)*

Whether a disparity offset was measured to work with this model
(the catalog's ``disparity_offset_verified``;
:attr:`DISPARITY_OFFSET_VERIFIED` for a model outside it).

#### CREStereoInitialInference.set_intrinsics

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
them and scale their output to metric depth.

#### CREStereoInitialInference.variants *(classmethod)*

```python
variants(cls) -> tuple
```

Catalog of every supported variant (:class:`InferenceVariant`),
each bound to this inference's :data:`SLUG` (the cache layout, the
download flow and :func:`build_inference` need that back-pointer).
Pure — no I/O, cheap to recompute.

Do not override: declare the variants in :meth:`_variants`.

#### CREStereoInitialInference.get_variant *(classmethod)*

```python
get_variant(cls, slug: str)
```

Look up a single variant by slug. Convenience over
``next(v for v in cls.variants() if v.slug == slug)``. An
unknown slug raises ``DepzError`` with the code ``not_found``
(the known variant slugs in its details).

#### CREStereoInitialInference.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### CREStereoInitialInference.control_set

```python
control_set(self, name: str, value: Any) -> Any
```

Apply one control update: look up descriptor, coerce + clamp by
``type``/``min``/``max``/``step``/``enum_values``, ``setattr``
onto ``_control_<name>``. Returns the value actually stored.

Subclasses override to add side effects (e.g. SGBM rebuilds
its matcher when controls change) — call ``super().control_set(...)``
for the coerce/store, then act on the new value.

#### CREStereoInitialInference.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### CREStereoInitialInference.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

### CREStereoCombinedInference

```python
class CREStereoCombinedInference(engine: depz_camera_sdk_inference.engines.InferenceEngine) -> None
```

CREStereo combined-stage stereo (init + next, single graph).

**Runtime controls** — read via the attribute, set via the owner's `set_*` API:

| control | type | default | range / values | unit |
|---|---|---|---|---|
| `consistency_check` |  | `False` | — | — |
| `consistency_tolerance` |  | `1.0` | 0.25…8.0 step 0.25 | px |

#### CREStereoCombinedInference.preprocess

```python
preprocess(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray) -> tuple[numpy.ndarray, ...]
```

Four blobs: the pair at half resolution for the init stage,
then at full resolution for the refinement stage.

#### CREStereoCombinedInference.submit

```python
submit(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray | None) -> depz_camera_sdk_inference.engines.InferenceFuture
```

#### CREStereoCombinedInference.postprocess

```python
postprocess(self, raw_output: numpy.ndarray, canvas_layout: depz_camera_sdk.CanvasLayout) -> numpy.ndarray
```

#### CREStereoCombinedInference.make_blob_params *(classmethod)*

```python
make_blob_params(cls) -> cv2.dnn.Image2BlobParams
```

The network's input recipe as ``cv2.dnn.Image2BlobParams``:
BGR uint8 HxWx3 → RGB, ``(x - BLOB_MEAN) * BLOB_SCALE``, NCHW
float32, no resize. A classmethod so tools can preprocess for a
network without building an engine:
``cv2.dnn.blobFromImageWithParams(img, cls.make_blob_params())``.

#### CREStereoCombinedInference.engine_slug *(property)*

Engine slug (e.g. ``"openvino-CPU"``). Read from the engine
instance, which :func:`make_engine` stamps at construction.

#### CREStereoCombinedInference.model_path *(property)*

Resolved absolute path of the .onnx file.

#### CREStereoCombinedInference.input_size *(property)*

#### CREStereoCombinedInference.label *(property)*

#### CREStereoCombinedInference.parallel_runs *(property)*

#### CREStereoCombinedInference.engine_info

```python
engine_info(self) -> Optional[depz_camera_sdk_inference.RunningEngineInfo]
```

#### CREStereoCombinedInference.warmup

```python
warmup(self) -> None
```

#### CREStereoCombinedInference.abort

```python
abort(self) -> None
```

#### CREStereoCombinedInference.shutdown

```python
shutdown(self, abandon: bool = False) -> None
```

#### CREStereoCombinedInference.max_disparity_px *(property)*

The model's disparity ceiling in input pixels (the catalog's
``max_disparity_px``; :attr:`MAX_DISPARITY_PX` for a model outside
it); objects nearer than the matching distance come out wrong.

#### CREStereoCombinedInference.disparity_offset_verified *(property)*

Whether a disparity offset was measured to work with this model
(the catalog's ``disparity_offset_verified``;
:attr:`DISPARITY_OFFSET_VERIFIED` for a model outside it).

#### CREStereoCombinedInference.set_intrinsics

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
them and scale their output to metric depth.

#### CREStereoCombinedInference.variants *(classmethod)*

```python
variants(cls) -> tuple
```

Catalog of every supported variant (:class:`InferenceVariant`),
each bound to this inference's :data:`SLUG` (the cache layout, the
download flow and :func:`build_inference` need that back-pointer).
Pure — no I/O, cheap to recompute.

Do not override: declare the variants in :meth:`_variants`.

#### CREStereoCombinedInference.get_variant *(classmethod)*

```python
get_variant(cls, slug: str)
```

Look up a single variant by slug. Convenience over
``next(v for v in cls.variants() if v.slug == slug)``. An
unknown slug raises ``DepzError`` with the code ``not_found``
(the known variant slugs in its details).

#### CREStereoCombinedInference.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### CREStereoCombinedInference.control_set

```python
control_set(self, name: str, value: Any) -> Any
```

Apply one control update: look up descriptor, coerce + clamp by
``type``/``min``/``max``/``step``/``enum_values``, ``setattr``
onto ``_control_<name>``. Returns the value actually stored.

Subclasses override to add side effects (e.g. SGBM rebuilds
its matcher when controls change) — call ``super().control_set(...)``
for the coerce/store, then act on the new value.

#### CREStereoCombinedInference.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### CREStereoCombinedInference.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

### CFastFoundationStereoInference

```python
class CFastFoundationStereoInference(engine: depz_camera_sdk_inference.engines.InferenceEngine) -> None
```

C-Fast-FoundationStereo — real-time zero-shot stereo disparity.
ImageNet-normalised input (the export strips in-graph
normalisation). The ONNX exports pin (H, W) in the graph and emit a
single ``disparity`` output.

**Runtime controls** — read via the attribute, set via the owner's `set_*` API:

| control | type | default | range / values | unit |
|---|---|---|---|---|
| `consistency_check` |  | `False` | — | — |
| `consistency_tolerance` |  | `1.0` | 0.25…8.0 step 0.25 | px |

#### CFastFoundationStereoInference.submit

```python
submit(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray | None) -> depz_camera_sdk_inference.engines.InferenceFuture
```

#### CFastFoundationStereoInference.preprocess

```python
preprocess(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray | None) -> tuple[numpy.ndarray, ...]
```

#### CFastFoundationStereoInference.postprocess

```python
postprocess(self, raw_output: numpy.ndarray, canvas_layout: depz_camera_sdk.CanvasLayout) -> numpy.ndarray
```

#### CFastFoundationStereoInference.make_blob_params *(classmethod)*

```python
make_blob_params(cls) -> cv2.dnn.Image2BlobParams
```

The network's input recipe as ``cv2.dnn.Image2BlobParams``:
BGR uint8 HxWx3 → RGB, ``(x - BLOB_MEAN) * BLOB_SCALE``, NCHW
float32, no resize. A classmethod so tools can preprocess for a
network without building an engine:
``cv2.dnn.blobFromImageWithParams(img, cls.make_blob_params())``.

#### CFastFoundationStereoInference.engine_slug *(property)*

Engine slug (e.g. ``"openvino-CPU"``). Read from the engine
instance, which :func:`make_engine` stamps at construction.

#### CFastFoundationStereoInference.model_path *(property)*

Resolved absolute path of the .onnx file.

#### CFastFoundationStereoInference.input_size *(property)*

#### CFastFoundationStereoInference.label *(property)*

#### CFastFoundationStereoInference.parallel_runs *(property)*

#### CFastFoundationStereoInference.engine_info

```python
engine_info(self) -> Optional[depz_camera_sdk_inference.RunningEngineInfo]
```

#### CFastFoundationStereoInference.warmup

```python
warmup(self) -> None
```

#### CFastFoundationStereoInference.abort

```python
abort(self) -> None
```

#### CFastFoundationStereoInference.shutdown

```python
shutdown(self, abandon: bool = False) -> None
```

#### CFastFoundationStereoInference.max_disparity_px *(property)*

The model's disparity ceiling in input pixels (the catalog's
``max_disparity_px``; :attr:`MAX_DISPARITY_PX` for a model outside
it); objects nearer than the matching distance come out wrong.

#### CFastFoundationStereoInference.disparity_offset_verified *(property)*

Whether a disparity offset was measured to work with this model
(the catalog's ``disparity_offset_verified``;
:attr:`DISPARITY_OFFSET_VERIFIED` for a model outside it).

#### CFastFoundationStereoInference.set_intrinsics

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
them and scale their output to metric depth.

#### CFastFoundationStereoInference.variants *(classmethod)*

```python
variants(cls) -> tuple
```

Catalog of every supported variant (:class:`InferenceVariant`),
each bound to this inference's :data:`SLUG` (the cache layout, the
download flow and :func:`build_inference` need that back-pointer).
Pure — no I/O, cheap to recompute.

Do not override: declare the variants in :meth:`_variants`.

#### CFastFoundationStereoInference.get_variant *(classmethod)*

```python
get_variant(cls, slug: str)
```

Look up a single variant by slug. Convenience over
``next(v for v in cls.variants() if v.slug == slug)``. An
unknown slug raises ``DepzError`` with the code ``not_found``
(the known variant slugs in its details).

#### CFastFoundationStereoInference.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### CFastFoundationStereoInference.control_set

```python
control_set(self, name: str, value: Any) -> Any
```

Apply one control update: look up descriptor, coerce + clamp by
``type``/``min``/``max``/``step``/``enum_values``, ``setattr``
onto ``_control_<name>``. Returns the value actually stored.

Subclasses override to add side effects (e.g. SGBM rebuilds
its matcher when controls change) — call ``super().control_set(...)``
for the coerce/store, then act on the new value.

#### CFastFoundationStereoInference.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### CFastFoundationStereoInference.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

### DepthAnythingV2SmallInference

```python
class DepthAnythingV2SmallInference(engine: depz_camera_sdk_inference.engines.InferenceEngine) -> None
```

Monocular relative depth via a DPT-S backbone. ImageNet-normalised
input; the network's relative inverse depth becomes depth through
``1 / (depth_scale · raw + depth_offset)``, 0 beyond ``max_range``.

**Runtime controls** — read via the attribute, set via the owner's `set_*` API:

| control | type | default | range / values | unit |
|---|---|---|---|---|
| `depth_scale` |  | `1.0` | 0.001…1000.0 step 0.001 | 1/m |
| `depth_offset` |  | `0.0` | -100.0…100.0 step 0.001 | 1/m |
| `max_range` |  | `20.0` | 0.1…1000.0 step 0.1 | m |

#### DepthAnythingV2SmallInference.postprocess

```python
postprocess(self, raw_output: numpy.ndarray, canvas_layout: depz_camera_sdk.CanvasLayout) -> numpy.ndarray
```

#### DepthAnythingV2SmallInference.preprocess

```python
preprocess(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray | None) -> tuple[numpy.ndarray, ...]
```

#### DepthAnythingV2SmallInference.make_blob_params *(classmethod)*

```python
make_blob_params(cls) -> cv2.dnn.Image2BlobParams
```

The network's input recipe as ``cv2.dnn.Image2BlobParams``:
BGR uint8 HxWx3 → RGB, ``(x - BLOB_MEAN) * BLOB_SCALE``, NCHW
float32, no resize. A classmethod so tools can preprocess for a
network without building an engine:
``cv2.dnn.blobFromImageWithParams(img, cls.make_blob_params())``.

#### DepthAnythingV2SmallInference.engine_slug *(property)*

Engine slug (e.g. ``"openvino-CPU"``). Read from the engine
instance, which :func:`make_engine` stamps at construction.

#### DepthAnythingV2SmallInference.model_path *(property)*

Resolved absolute path of the .onnx file.

#### DepthAnythingV2SmallInference.input_size *(property)*

#### DepthAnythingV2SmallInference.label *(property)*

#### DepthAnythingV2SmallInference.parallel_runs *(property)*

#### DepthAnythingV2SmallInference.engine_info

```python
engine_info(self) -> Optional[depz_camera_sdk_inference.RunningEngineInfo]
```

#### DepthAnythingV2SmallInference.warmup

```python
warmup(self) -> None
```

#### DepthAnythingV2SmallInference.abort

```python
abort(self) -> None
```

#### DepthAnythingV2SmallInference.shutdown

```python
shutdown(self, abandon: bool = False) -> None
```

#### DepthAnythingV2SmallInference.submit

```python
submit(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray | None) -> depz_camera_sdk_inference.engines.InferenceFuture
```

#### DepthAnythingV2SmallInference.max_disparity_px *(property)*

The model's disparity ceiling in input pixels (the catalog's
``max_disparity_px``; :attr:`MAX_DISPARITY_PX` for a model outside
it); objects nearer than the matching distance come out wrong.

#### DepthAnythingV2SmallInference.disparity_offset_verified *(property)*

Whether a disparity offset was measured to work with this model
(the catalog's ``disparity_offset_verified``;
:attr:`DISPARITY_OFFSET_VERIFIED` for a model outside it).

#### DepthAnythingV2SmallInference.set_intrinsics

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
them and scale their output to metric depth.

#### DepthAnythingV2SmallInference.variants *(classmethod)*

```python
variants(cls) -> tuple
```

Catalog of every supported variant (:class:`InferenceVariant`),
each bound to this inference's :data:`SLUG` (the cache layout, the
download flow and :func:`build_inference` need that back-pointer).
Pure — no I/O, cheap to recompute.

Do not override: declare the variants in :meth:`_variants`.

#### DepthAnythingV2SmallInference.get_variant *(classmethod)*

```python
get_variant(cls, slug: str)
```

Look up a single variant by slug. Convenience over
``next(v for v in cls.variants() if v.slug == slug)``. An
unknown slug raises ``DepzError`` with the code ``not_found``
(the known variant slugs in its details).

#### DepthAnythingV2SmallInference.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### DepthAnythingV2SmallInference.control_set

```python
control_set(self, name: str, value: Any) -> Any
```

Apply one control update: look up descriptor, coerce + clamp by
``type``/``min``/``max``/``step``/``enum_values``, ``setattr``
onto ``_control_<name>``. Returns the value actually stored.

Subclasses override to add side effects (e.g. SGBM rebuilds
its matcher when controls change) — call ``super().control_set(...)``
for the coerce/store, then act on the new value.

#### DepthAnythingV2SmallInference.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### DepthAnythingV2SmallInference.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

### Metric3DV2VitSmallInference

```python
class Metric3DV2VitSmallInference(engine: depz_camera_sdk_inference.engines.InferenceEngine) -> None
```

Monocular metric depth with focal-length awareness (Metric3D V2,
ViT-S/14 backbone).

**Runtime controls** — read via the attribute, set via the owner's `set_*` API:

| control | type | default | range / values | unit |
|---|---|---|---|---|
| `depth_scale` |  | `1.0` | 0.001…1000.0 step 0.001 | — |
| `depth_offset` |  | `0.0` | -100.0…100.0 step 0.01 | m |

#### Metric3DV2VitSmallInference.set_intrinsics

```python
set_intrinsics(self, fx: float, fy: float, cx: float, cy: float) -> None
```

#### Metric3DV2VitSmallInference.postprocess

```python
postprocess(self, raw_output: numpy.ndarray, canvas_layout: depz_camera_sdk.CanvasLayout) -> numpy.ndarray
```

#### Metric3DV2VitSmallInference.preprocess

```python
preprocess(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray | None) -> tuple[numpy.ndarray, ...]
```

#### Metric3DV2VitSmallInference.make_blob_params *(classmethod)*

```python
make_blob_params(cls) -> cv2.dnn.Image2BlobParams
```

The network's input recipe as ``cv2.dnn.Image2BlobParams``:
BGR uint8 HxWx3 → RGB, ``(x - BLOB_MEAN) * BLOB_SCALE``, NCHW
float32, no resize. A classmethod so tools can preprocess for a
network without building an engine:
``cv2.dnn.blobFromImageWithParams(img, cls.make_blob_params())``.

#### Metric3DV2VitSmallInference.engine_slug *(property)*

Engine slug (e.g. ``"openvino-CPU"``). Read from the engine
instance, which :func:`make_engine` stamps at construction.

#### Metric3DV2VitSmallInference.model_path *(property)*

Resolved absolute path of the .onnx file.

#### Metric3DV2VitSmallInference.input_size *(property)*

#### Metric3DV2VitSmallInference.label *(property)*

#### Metric3DV2VitSmallInference.parallel_runs *(property)*

#### Metric3DV2VitSmallInference.engine_info

```python
engine_info(self) -> Optional[depz_camera_sdk_inference.RunningEngineInfo]
```

#### Metric3DV2VitSmallInference.warmup

```python
warmup(self) -> None
```

#### Metric3DV2VitSmallInference.abort

```python
abort(self) -> None
```

#### Metric3DV2VitSmallInference.shutdown

```python
shutdown(self, abandon: bool = False) -> None
```

#### Metric3DV2VitSmallInference.submit

```python
submit(self, canvas_l: numpy.ndarray, canvas_r: numpy.ndarray | None) -> depz_camera_sdk_inference.engines.InferenceFuture
```

#### Metric3DV2VitSmallInference.max_disparity_px *(property)*

The model's disparity ceiling in input pixels (the catalog's
``max_disparity_px``; :attr:`MAX_DISPARITY_PX` for a model outside
it); objects nearer than the matching distance come out wrong.

#### Metric3DV2VitSmallInference.disparity_offset_verified *(property)*

Whether a disparity offset was measured to work with this model
(the catalog's ``disparity_offset_verified``;
:attr:`DISPARITY_OFFSET_VERIFIED` for a model outside it).

#### Metric3DV2VitSmallInference.variants *(classmethod)*

```python
variants(cls) -> tuple
```

Catalog of every supported variant (:class:`InferenceVariant`),
each bound to this inference's :data:`SLUG` (the cache layout, the
download flow and :func:`build_inference` need that back-pointer).
Pure — no I/O, cheap to recompute.

Do not override: declare the variants in :meth:`_variants`.

#### Metric3DV2VitSmallInference.get_variant *(classmethod)*

```python
get_variant(cls, slug: str)
```

Look up a single variant by slug. Convenience over
``next(v for v in cls.variants() if v.slug == slug)``. An
unknown slug raises ``DepzError`` with the code ``not_found``
(the known variant slugs in its details).

#### Metric3DV2VitSmallInference.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### Metric3DV2VitSmallInference.control_set

```python
control_set(self, name: str, value: Any) -> Any
```

Apply one control update: look up descriptor, coerce + clamp by
``type``/``min``/``max``/``step``/``enum_values``, ``setattr``
onto ``_control_<name>``. Returns the value actually stored.

Subclasses override to add side effects (e.g. SGBM rebuilds
its matcher when controls change) — call ``super().control_set(...)``
for the coerce/store, then act on the new value.

#### Metric3DV2VitSmallInference.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### Metric3DV2VitSmallInference.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

### SgbmInference

```python
class SgbmInference(canvas_size: tuple[int, int]) -> None
```

Classical Semi-Global Block Matching (cv2.StereoSGBM).

Construction takes only the canvas size; every matcher parameter
is a runtime control seeded from its descriptor default::

    inf = SgbmInference(canvas_size=(360, 640))
    # Tune controls at runtime via the pipeline:
    pipe.set_inference_control("num_disparities", 128)
    pipe.set_inference_control("block_size", 7)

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
control_set(self, name, value)
```

#### SgbmInference.max_disparity_px *(property)*

The model's disparity ceiling in input pixels (the catalog's
``max_disparity_px``; :attr:`MAX_DISPARITY_PX` for a model outside
it); objects nearer than the matching distance come out wrong.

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
them and scale their output to metric depth.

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
class StereoBMInference(canvas_size: tuple[int, int]) -> None
```

Classical block matching (cv2.StereoBM).

Construction takes only the canvas size; every matcher parameter
is a runtime control seeded from its descriptor default::

    inf = StereoBMInference(canvas_size=(360, 640))
    pipe.set_inference_control("num_disparities", 96)
    pipe.set_inference_control("block_size", 9)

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
control_set(self, name, value)
```

#### StereoBMInference.max_disparity_px *(property)*

The model's disparity ceiling in input pixels (the catalog's
``max_disparity_px``; :attr:`MAX_DISPARITY_PX` for a model outside
it); objects nearer than the matching distance come out wrong.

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
them and scale their output to metric depth.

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

### plan_region

```python
plan_region(roi, *, inference: str, variant: str, eye_size: 'tuple[int, int]', engine: Optional[str] = None, full_size: 'Optional[tuple[int, int]]' = None, calibration=None) -> depz_camera_sdk_depth.RegionPlan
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
``calibration``: the camera's; ``None``: not checked (pass it whenever there is one).

``roi=None``: the whole frame - ``region`` ``None``, ``model_input`` the variant's own size
(``None``) or the portrait one for a portrait eye (one call gives the model input for the
whole frame and a region alike). A rectangle: ``region`` and the ``model_input`` that holds
it - ``DepthStage(model, region=plan.region)`` with a model built at ``plan.model_input``
(``build_inference(..., input_size=plan.model_input)``) runs the region - unless the plan
refuses it (``region`` ``None``, the whole frame):

* :attr:`RegionStatus.REFUSED_WIDE_ANGLE`: the calibration shows no region
  (:func:`calibration_supports_region`: a wide-angle lens model); ``model_input`` the whole
  frame's;
* :attr:`RegionStatus.NO_SMALLER_SIZE`: the model runs only at listed sizes, none smaller
  than the whole frame's; ``model_input`` ``None``;
* :attr:`RegionStatus.NO_INPUT_SIZE`: the model declares no input size; ``model_input``
  ``None``.

### input_size_for_eye

```python
input_size_for_eye(model: str, variant: str, eye_size: 'tuple[int, int]', engine: Optional[str] = None) -> 'Optional[tuple[int, int]]'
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

### calibration_supports_region

```python
calibration_supports_region(calibration) -> bool
```

Whether a calibration can show a region of the frame (and shift the right eye for a
disparity offset): the pinhole ones can, the wide-angle ones (latitude-longitude canvas:
fisheye, EUCM, splined) cannot.

### RegionPlan

```python
class RegionPlan(status: depz_camera_sdk_depth.RegionStatus, region: 'Optional[InferenceRoi]', model_input: 'Optional[tuple[int, int]]') -> None
```

The result of :func:`plan_region`: what a pipeline is built with to run the model on a
region (C: ``depz_region_plan_t``).

### RegionStatus

```python
class RegionStatus(*values)
```

What a region plan made of the rectangle (:attr:`RegionPlan.status`). The ids are
frozen (``contracts/region/region_status.json``; C: ``depz_region_status``).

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

#### Calibration.baseline_m *(property)*

#### Calibration.focal_native_px *(property)*

#### Calibration.range_factor_m

```python
range_factor_m(self, rectify_alpha: Optional[float] = None) -> Optional[float]
```

``focal · baseline / frame width`` in metres — the one number that turns a stereo
model's pixel limits into distances at any frame size (the focal length scales with the
frame): ``depth = range_factor_m · frame_width / disparity``; with
``inference.resolution_meta.working_range_m`` the nearest and farthest usable distance.

The focal length is the RECTIFIED one, which depends on ``rectify_alpha``: given, the
factor a pipeline rectifying with that value will have (``-1``: automatic); ``None``: as
this calibration is set. This calibration is not changed. ``None`` for a mono
calibration or one without a usable geometry.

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
inference. :func:`depz_camera_sdk_depth.roi_canvas_size` gives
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

### OpenCVBasicCalibration

```python
class OpenCVBasicCalibration(*, rectify_alpha: float | None = None, canvas_fit_mode: str | None = None) -> None
```

Pinhole + 8-coefficient radtan distortion.

Intrinsics: K = [[f, 0, cx], [0, f·ar, cy], [0, 0, 1]]
            D = [k1, k2, p1, p2, k3, k4, k5, k6]   (cv2 ordering)
Extrinsics: rotation as Rodrigues vector (rx, ry, rz), translation
            in meters (x, y, z), measured for the RIGHT camera in
            the LEFT camera's frame.
Rectification: ``cv2.stereoRectify`` + ``cv2.initUndistortRectifyMap``.

**Runtime controls** — read via the attribute, set via the owner's `set_*` API:

| control | type | default | range / values | unit |
|---|---|---|---|---|
| `canvas_fit_mode` |  | `fit-with-padding-middle` | `fit-with-padding-middle`, `fit-with-padding-upper-left`, `fill-with-cropping` | — |
| `rectify_alpha` |  | `0.0` | 0.0…1.0 step 0.01 | — |

#### OpenCVBasicCalibration.lens_model *(property)*

:attr:`LensModel.OPENCV5` when k4, k5, k6 are exactly 0 in every
eye (how the codec stores it), else :attr:`LensModel.OPENCV8`.

#### OpenCVBasicCalibration.control_set

```python
control_set(self, key: str, value: Any) -> Any
```

#### OpenCVBasicCalibration.baseline_m *(property)*

#### OpenCVBasicCalibration.focal_native_px *(property)*

#### OpenCVBasicCalibration.range_factor_m

```python
range_factor_m(self, rectify_alpha: Optional[float] = None) -> Optional[float]
```

``focal · baseline / frame width`` in metres — the one number that turns a stereo
model's pixel limits into distances at any frame size (the focal length scales with the
frame): ``depth = range_factor_m · frame_width / disparity``; with
``inference.resolution_meta.working_range_m`` the nearest and farthest usable distance.

The focal length is the RECTIFIED one, which depends on ``rectify_alpha``: given, the
factor a pipeline rectifying with that value will have (``-1``: automatic); ``None``: as
this calibration is set. This calibration is not changed. ``None`` for a mono
calibration or one without a usable geometry.

#### OpenCVBasicCalibration.is_stereo *(property)*

True when the calibration was built from two cameras (left +
right, baseline + transform). False for a single-camera (mono)
calibration — no right-eye intrinsics, no baseline. Mono
pipelines route depth from the inference instead of computing
it via :meth:`disparity_to_depth`.

#### OpenCVBasicCalibration.from_json *(classmethod)*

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

#### OpenCVBasicCalibration.to_json

```python
to_json(self) -> str
```

This calibration as the SDK's calibration JSON (what
:meth:`from_json` reads back): the controls, then ``cameras``.

#### OpenCVBasicCalibration.rescaled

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

#### OpenCVBasicCalibration.disparity_to_depth

```python
disparity_to_depth(self, disparity_canvas_px: numpy.ndarray) -> numpy.ndarray
```

Convert canvas-pixel disparity to metric depth.

Returns a fresh array each call (FramePacket.depth is held in
the output queue; reusing a buffer would alias multiple packets).
Default: pinhole formula `Z = baseline · focal / disparity`.
Override for non-pinhole models. Raises on mono calibrations
(depth comes from a monocular depth inference instead).

#### OpenCVBasicCalibration.depth_to_point_cloud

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

#### OpenCVBasicCalibration.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### OpenCVBasicCalibration.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### OpenCVBasicCalibration.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

### OpenCVFisheyeCalibration

```python
class OpenCVFisheyeCalibration(*, horizontal_fov_rad: float | None = None, vertical_fov_rad: float | None = None, canvas_fit_mode: str | None = None) -> None
```

Kannala–Brandt fisheye, lon/lat-rectified.

Intrinsics: K = [[f, 0, cx], [0, f·ar, cy], [0, 0, 1]]
            D = [k1, k2, k3, k4]   (cv2.fisheye)
Extrinsics: OpenCV's, ``X_right = R · X_left + T`` (Rodrigues vector,
            metres).

**Runtime controls** — read via the attribute, set via the owner's `set_*` API:

| control | type | default | range / values | unit |
|---|---|---|---|---|
| `canvas_fit_mode` |  | `fit-with-padding-middle` | `fit-with-padding-middle`, `fit-with-padding-upper-left`, `fill-with-cropping` | — |
| `horizontal_fov_rad` |  | `3.141592653589793` | 0.0001…6.283185307179586 step 0.001 | rad |
| `vertical_fov_rad` |  | `3.141592653589793` | 0.0001…6.283185307179586 step 0.001 | rad |
| `mono_projection` |  | `pinhole` | `pinhole`, `latlon` | — |

#### OpenCVFisheyeCalibration.disparity_to_depth

```python
disparity_to_depth(self, disparity_canvas_px: numpy.ndarray) -> numpy.ndarray
```

Canvas disparity (pixels of longitude) → slant range in metres:
``r_L = b · cos θ_R / sin Δθ`` with ``Δθ`` the disparity in radians
and ``θ_R = θ_L − Δθ``. The distance from the left camera's centre,
NOT z-forward depth (``r · cos φ · cos θ`` gives that).

#### OpenCVFisheyeCalibration.depth_to_point_cloud

```python
depth_to_point_cloud(self, range_m: numpy.ndarray) -> numpy.ndarray
```

Slant range → points ``(H, W, 3)`` of the rectified frame of the
canvas eye - the left camera's, or the right's for ``eye="right"``:
both share the rectified basis (X along the baseline, Y down, Z
forward) - along each pixel's ray. A mono calibration: the same
on its ``"latlon"`` canvas; on its ``"pinhole"`` canvas the base
class's z-forward pinhole back-projection.

#### OpenCVFisheyeCalibration.baseline_m *(property)*

#### OpenCVFisheyeCalibration.focal_native_px *(property)*

#### OpenCVFisheyeCalibration.range_factor_m

```python
range_factor_m(self, rectify_alpha: Optional[float] = None) -> Optional[float]
```

``focal · baseline / frame width`` in metres — the one number that turns a stereo
model's pixel limits into distances at any frame size (the focal length scales with the
frame): ``depth = range_factor_m · frame_width / disparity``; with
``inference.resolution_meta.working_range_m`` the nearest and farthest usable distance.

The focal length is the RECTIFIED one, which depends on ``rectify_alpha``: given, the
factor a pipeline rectifying with that value will have (``-1``: automatic); ``None``: as
this calibration is set. This calibration is not changed. ``None`` for a mono
calibration or one without a usable geometry.

#### OpenCVFisheyeCalibration.lens_model *(property)*

The lens model of this calibration (:class:`LensModel`). An OpenCV
calibration whose k4, k5, k6 are exactly 0 in every eye is
:attr:`LensModel.OPENCV5` (the storage codec's rule), any other
:attr:`LensModel.OPENCV8`.

#### OpenCVFisheyeCalibration.is_stereo *(property)*

True when the calibration was built from two cameras (left +
right, baseline + transform). False for a single-camera (mono)
calibration — no right-eye intrinsics, no baseline. Mono
pipelines route depth from the inference instead of computing
it via :meth:`disparity_to_depth`.

#### OpenCVFisheyeCalibration.from_json *(classmethod)*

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

#### OpenCVFisheyeCalibration.to_json

```python
to_json(self) -> str
```

This calibration as the SDK's calibration JSON (what
:meth:`from_json` reads back): the controls, then ``cameras``.

#### OpenCVFisheyeCalibration.rescaled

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

#### OpenCVFisheyeCalibration.control_set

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

#### OpenCVFisheyeCalibration.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### OpenCVFisheyeCalibration.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### OpenCVFisheyeCalibration.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

### EUCMCalibration

```python
class EUCMCalibration(*, horizontal_fov_rad: float | None = None, vertical_fov_rad: float | None = None, canvas_fit_mode: str | None = None) -> None
```

EUCM, stereo (lon/lat-rectified) or mono (pinhole or lon/lat).

**Runtime controls** — read via the attribute, set via the owner's `set_*` API:

| control | type | default | range / values | unit |
|---|---|---|---|---|
| `canvas_fit_mode` |  | `fit-with-padding-middle` | `fit-with-padding-middle`, `fit-with-padding-upper-left`, `fill-with-cropping` | — |
| `horizontal_fov_rad` |  | `3.141592653589793` | 0.0001…6.283185307179586 step 0.001 | rad |
| `vertical_fov_rad` |  | `3.141592653589793` | 0.0001…6.283185307179586 step 0.001 | rad |
| `mono_projection` |  | `pinhole` | `pinhole`, `latlon` | — |

#### EUCMCalibration.disparity_to_depth

```python
disparity_to_depth(self, disparity_canvas_px: numpy.ndarray) -> numpy.ndarray
```

Canvas disparity (pixels of longitude) → slant range in metres:
``r_L = b · cos θ_R / sin Δθ`` with ``Δθ`` the disparity in radians
and ``θ_R = θ_L − Δθ``. The distance from the left camera's centre,
NOT z-forward depth (``r · cos φ · cos θ`` gives that).

#### EUCMCalibration.depth_to_point_cloud

```python
depth_to_point_cloud(self, range_m: numpy.ndarray) -> numpy.ndarray
```

Slant range → points ``(H, W, 3)`` of the rectified frame of the
canvas eye - the left camera's, or the right's for ``eye="right"``:
both share the rectified basis (X along the baseline, Y down, Z
forward) - along each pixel's ray. A mono calibration: the same
on its ``"latlon"`` canvas; on its ``"pinhole"`` canvas the base
class's z-forward pinhole back-projection.

#### EUCMCalibration.baseline_m *(property)*

#### EUCMCalibration.focal_native_px *(property)*

#### EUCMCalibration.range_factor_m

```python
range_factor_m(self, rectify_alpha: Optional[float] = None) -> Optional[float]
```

``focal · baseline / frame width`` in metres — the one number that turns a stereo
model's pixel limits into distances at any frame size (the focal length scales with the
frame): ``depth = range_factor_m · frame_width / disparity``; with
``inference.resolution_meta.working_range_m`` the nearest and farthest usable distance.

The focal length is the RECTIFIED one, which depends on ``rectify_alpha``: given, the
factor a pipeline rectifying with that value will have (``-1``: automatic); ``None``: as
this calibration is set. This calibration is not changed. ``None`` for a mono
calibration or one without a usable geometry.

#### EUCMCalibration.lens_model *(property)*

The lens model of this calibration (:class:`LensModel`). An OpenCV
calibration whose k4, k5, k6 are exactly 0 in every eye is
:attr:`LensModel.OPENCV5` (the storage codec's rule), any other
:attr:`LensModel.OPENCV8`.

#### EUCMCalibration.is_stereo *(property)*

True when the calibration was built from two cameras (left +
right, baseline + transform). False for a single-camera (mono)
calibration — no right-eye intrinsics, no baseline. Mono
pipelines route depth from the inference instead of computing
it via :meth:`disparity_to_depth`.

#### EUCMCalibration.from_json *(classmethod)*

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

#### EUCMCalibration.to_json

```python
to_json(self) -> str
```

This calibration as the SDK's calibration JSON (what
:meth:`from_json` reads back): the controls, then ``cameras``.

#### EUCMCalibration.rescaled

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

#### EUCMCalibration.control_set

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

#### EUCMCalibration.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### EUCMCalibration.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### EUCMCalibration.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

### MrcalSplinedCalibration

```python
class MrcalSplinedCalibration(*, horizontal_fov_rad: float | None = None, vertical_fov_rad: float | None = None, canvas_fit_mode: str | None = None) -> None
```

mrcal splined stereographic stereo pair, lon/lat-rectified.

**Runtime controls** — read via the attribute, set via the owner's `set_*` API:

| control | type | default | range / values | unit |
|---|---|---|---|---|
| `canvas_fit_mode` |  | `fit-with-padding-middle` | `fit-with-padding-middle`, `fit-with-padding-upper-left`, `fill-with-cropping` | — |
| `horizontal_fov_rad` |  | `3.141592653589793` | 0.0001…6.283185307179586 step 0.001 | rad |
| `vertical_fov_rad` |  | `3.141592653589793` | 0.0001…6.283185307179586 step 0.001 | rad |
| `mono_projection` |  | `pinhole` | `pinhole`, `latlon` | — |

#### MrcalSplinedCalibration.disparity_to_depth

```python
disparity_to_depth(self, disparity_canvas_px: numpy.ndarray) -> numpy.ndarray
```

Canvas disparity (pixels of longitude) → slant range in metres:
``r_L = b · cos θ_R / sin Δθ`` with ``Δθ`` the disparity in radians
and ``θ_R = θ_L − Δθ``. The distance from the left camera's centre,
NOT z-forward depth (``r · cos φ · cos θ`` gives that).

#### MrcalSplinedCalibration.depth_to_point_cloud

```python
depth_to_point_cloud(self, range_m: numpy.ndarray) -> numpy.ndarray
```

Slant range → points ``(H, W, 3)`` of the rectified frame of the
canvas eye - the left camera's, or the right's for ``eye="right"``:
both share the rectified basis (X along the baseline, Y down, Z
forward) - along each pixel's ray. A mono calibration: the same
on its ``"latlon"`` canvas; on its ``"pinhole"`` canvas the base
class's z-forward pinhole back-projection.

#### MrcalSplinedCalibration.baseline_m *(property)*

#### MrcalSplinedCalibration.focal_native_px *(property)*

#### MrcalSplinedCalibration.range_factor_m

```python
range_factor_m(self, rectify_alpha: Optional[float] = None) -> Optional[float]
```

``focal · baseline / frame width`` in metres — the one number that turns a stereo
model's pixel limits into distances at any frame size (the focal length scales with the
frame): ``depth = range_factor_m · frame_width / disparity``; with
``inference.resolution_meta.working_range_m`` the nearest and farthest usable distance.

The focal length is the RECTIFIED one, which depends on ``rectify_alpha``: given, the
factor a pipeline rectifying with that value will have (``-1``: automatic); ``None``: as
this calibration is set. This calibration is not changed. ``None`` for a mono
calibration or one without a usable geometry.

#### MrcalSplinedCalibration.lens_model *(property)*

The lens model of this calibration (:class:`LensModel`). An OpenCV
calibration whose k4, k5, k6 are exactly 0 in every eye is
:attr:`LensModel.OPENCV5` (the storage codec's rule), any other
:attr:`LensModel.OPENCV8`.

#### MrcalSplinedCalibration.is_stereo *(property)*

True when the calibration was built from two cameras (left +
right, baseline + transform). False for a single-camera (mono)
calibration — no right-eye intrinsics, no baseline. Mono
pipelines route depth from the inference instead of computing
it via :meth:`disparity_to_depth`.

#### MrcalSplinedCalibration.from_json *(classmethod)*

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

#### MrcalSplinedCalibration.to_json

```python
to_json(self) -> str
```

This calibration as the SDK's calibration JSON (what
:meth:`from_json` reads back): the controls, then ``cameras``.

#### MrcalSplinedCalibration.rescaled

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

#### MrcalSplinedCalibration.control_set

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

#### MrcalSplinedCalibration.control_get

```python
control_get(self, name: str) -> Any
```

Return the current value of one control by name — reads its
``_control_<name>`` backing attribute. Equivalent to ``host.<name>``
(the descriptor) but takes the name as a string.

#### MrcalSplinedCalibration.controls_to_dict

```python
controls_to_dict(self) -> dict
```

Snapshot every current control value — for the UI live-state
pane, recorder sidecar, etc.

#### MrcalSplinedCalibration.controls

```python
controls(self) -> tuple[depz_camera_sdk.Control, ...]
```

This host's control descriptors — the class-level
:data:`_CONTROL_SPECS` tuple (same object every call, no per-call
allocation). The single public accessor shared by every
ControlOwner: filters, inference, calibration, pipeline.

## Filters

### Filter

```python
class Filter() -> None
```

One depth/disparity post-processing stage.

Lifecycle (per pipeline):
  - construction: filter holds default param values, ``enabled=False``.
  - per-frame: pipeline calls ``apply(frame)`` (no-op when disabled).
  - on seek / canvas resize / disable→enable flip: pipeline calls
    ``reset()``.
  - param change: caller goes through the pipeline
    (``set_filter_control``), which calls
    ``control_set(name, value)`` on the filter from the worker
    thread.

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

Facts about the frames this filter is about to see — the
pipeline calls it whenever the canvas geometry or the model
changes. Default no-op; filters that need the geometry (e.g.
the ``reliability`` filter) override.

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

Facts about the frames this filter is about to see — the
pipeline calls it whenever the canvas geometry or the model
changes. Default no-op; filters that need the geometry (e.g.
the ``reliability`` filter) override.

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

Facts about the frames this filter is about to see — the
pipeline calls it whenever the canvas geometry or the model
changes. Default no-op; filters that need the geometry (e.g.
the ``reliability`` filter) override.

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

Facts about the frames this filter is about to see — the
pipeline calls it whenever the canvas geometry or the model
changes. Default no-op; filters that need the geometry (e.g.
the ``reliability`` filter) override.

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
scan_cameras(web: Union[depzcal.io.WebClient, NoneType, bool] = True) -> list[depz_camera_sdk.CameraStatus]
```

Every attached DEPZ camera with what it can be used for, in the
order the system lists them: usable ones carry their resolved
:class:`CameraInfo` (:attr:`CameraStatus.camera`), the others the
error code and text of the reason (an old camera:
:attr:`CameraState.NEEDS_UPDATE`). Reads every camera (its name, flash
record, and the web when ``web`` is not ``False``/``None``): call it
when the list is needed, it caches nothing. Never raises for one
camera that cannot be used.

### find_camera

```python
find_camera(serial: Optional[str] = None, web: Union[depzcal.io.WebClient, NoneType, bool] = True) -> depz_camera_sdk.CameraInfo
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
out a replug calls it again.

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

#### CameraInfo.camera_model *(property)*

The catalog's camera model the serial names (variant, sku, lens
class, mono, eye rotation, nominal baseline); ``None`` for a serial
that names none (a record of a recording made by an unknown unit).

#### CameraInfo.modes *(property)*

The capture modes this camera offers (each eye the sensor's
whole picture at one scale; exactly one ``is_default``). Pass one
to :class:`CameraSource`; :meth:`mode` finds one by its slug.

#### CameraInfo.controls *(property)*

The camera's controls on this system (exposure, gain, ...: name,
type, range or members, default; ``value`` is ``None`` here — an
open source reads them, :meth:`Pipeline.list_camera_controls`).
Windows reports some in other units than Linux and macOS
(``exposure`` in log2 seconds) and lacks ``power_line_frequency``.

#### CameraInfo.calibration_number *(property)*

The number of the camera's calibration (1 for the factory one,
then counting up with each new calibration written to it);
``None`` for a camera record that came from a recording.

#### CameraInfo.firmware *(property)*

The firmware's number the camera's name carries (``F`` of
``<serial>-<F>-<N>-<V>``); ``None`` for a camera record that came
from a recording.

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

#### CameraInfo.mode

```python
mode(self, slug: str) -> depz_camera_sdk.CaptureMode
```

The offered capture mode of this slug (``CaptureMode.slug``,
e.g. ``"640x360@30/MJPG/stereo"``). Raises :class:`DepzError`
``mode_not_offered`` for a mode the firmware advertises that the
SDK does not offer (a crop, an uneven squeeze) and ``not_found``
for a slug this camera has no mode of.

#### CameraInfo.from_dict *(classmethod)*

```python
from_dict(cls, payload: dict, *, os_id: str) -> Optional[ForwardRef('CameraInfo')]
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

### camera_family_controls

```python
camera_family_controls(camera_family: str) -> tuple[depz_camera_sdk.Control, ...]
```

The controls of a camera family on this host (names, ranges,
defaults, automatic switches; ``value`` is ``None``) — what
:attr:`CameraInfo.controls` has, without a camera attached. ``()``
for an unknown family.

### camera_family_modes

```python
camera_family_modes(camera_family: str) -> tuple[depz_camera_sdk.CaptureMode, ...]
```

The capture modes the SDK offers for a camera family (width, height,
fps, fourcc, the default one, mono or stereo) — what
:attr:`CameraInfo.modes` has, without a camera attached. ``()`` for an
unknown family.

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
The crops and uneven squeezes the firmware also advertises were
measured on the cameras (image registration against the native mode,
2026-12-03, to about ±2 sensor pixels); they are kept as data for a
later firmware change, not for use.

#### ModeGeometry.kind

```python
kind(self, eye_w: int, eye_h: int, sensor_w: int, sensor_h: int) -> str
```

One of :data:`MODE_KINDS` for an eye of ``eye_w × eye_h`` on a
sensor picture of ``sensor_w × sensor_h``: ``native`` (the whole
picture, 1:1), ``scale`` (the whole picture at one scale),
``anisotropic`` (the whole picture, squeezed more one way than the
other), ``crop`` (a part of it at one scale), ``crop_anisotropic``.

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

### CameraModel

```python
class CameraModel(id: str, sku: str, former_skus: tuple, serial_prefix: str, camera_family: str, firmware_image: str, usb_pid: str, eye_rotation_deg: int, mono: bool, lens_class: str, baseline_m: float | None, name: str, short_name: str) -> None
```

One camera model of the DEPZ product catalog (a catalog variant): what a valid serial names.

id               the catalog's variant id ("v_BC6C"; the site's `variant_id`)
sku              the sku of today; former_skus the ones it had before (read-only aliases)
serial_prefix    a serial is this prefix + exactly 8 of A-Z 0-9
camera_family    "varius", "minima", "clarity", "odin", "odin_mini" (CAMERA_FAMILIES)
firmware_image   what the flasher writes: the family's image, or "varius_v" for a Varius V
usb_pid          the model's own USB product id, 4 lower-case hex digits, frozen for ever
eye_rotation_deg the turn of each eye (+ = counter-clockwise: 0, 90, -90) that makes the pair
                 horizontal - not 0 for a Varius V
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
camera_model_of_serial(serial)
```

The CameraModel a valid serial names ("VRX6L1PSJ4" -> prefix "VR", family "varius";
"GVX6L1PSJ4" -> family "varius", eye_rotation_deg 90, firmware_image "varius_v"); None for a
serial that is not valid (the bare serial, not the serial word "VRX6L1PSJ4-1-4-9").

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
class SystemInfo(os: str, os_release: str, machine: str, board: Optional[str], recalibration_profile: str, cameras: 'Optional[tuple[AttachedCamera, ...]]' = None) -> None
```

Facts about this computer (:func:`system_info`), read at the time of the call.

### AttachedCamera

```python
class AttachedCamera(name: str, serial: str, device: str, accessible: Optional[bool]) -> None
```

A DEPZ camera the system lists (:func:`system_info` with ``list_cameras=True``), found
without opening it: whether the SDK can use it is :func:`scan_cameras`'s answer.

## _Settings

### Settings

```python
class Settings(cache_dir: Optional[str] = None, calibration_web: str = 'https://depz.ai', correction_store: bool = True, recalibration: 'Optional[RecalibrationMode]' = None, recalibration_held_terms: frozenset = frozenset()) -> None
```

Everything the SDK would otherwise take from its environment.

The SDK starts with :meth:`from_env` of the environment it was imported
in; :func:`configure` replaces the settings for the process (a pipeline
built earlier keeps what it started with). Each field names its
``DEPZ_*`` variable (``contracts/settings.json``).

#### Settings.from_env *(classmethod)*

```python
from_env(cls, environ: Optional[Mapping[str, str]] = None) -> 'Settings'
```

The settings ``environ`` (default: this process's environment
now) gives; a variable that is not set leaves its field's default.
A mode ``DEPZ_RECALIBRATION`` does not name raises ``DepzError`` ``invalid_argument``.

#### Settings.recalibration_config

```python
recalibration_config(self, *, live: bool, mode: 'RecalibrationMode | str | None' = None) -> 'RecalibrationConfig'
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
:attr:`Settings.cache_dir` is made absolute now (a later ``chdir``
does not move it). Child processes do not inherit them: give a child
the record (it is picklable) and call ``configure`` there.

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
class DepzError(code: 'ErrorCode | str', message: str = '', details: Optional[dict] = None) -> None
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

### Recalibration

```python
class Recalibration(pipeline, config: depz_camera_sdk.RecalibrationConfig)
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

Switching ``persist`` on stores the correction already in force too;
leaving ``off`` starts a fresh acquisition phase.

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
reset_correction(self, *, timeout: float = 10.0) -> depz_camera_sdk.RecalibrationEvent
```

Return to the factory calibration and forget the saved
correction. In ``continuous`` mode the tracker then starts over and
will correct again; switch to ``manual`` or ``off`` first to stay on
the factory calibration.

#### Recalibration.set_reference_distance

```python
set_reference_distance(self, true_m: float, measured_m: float, *, timeout: float = 10.0) -> depz_camera_sdk.RecalibrationEvent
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

#### Recalibration.status

```python
status(self) -> depz_camera_sdk.RecalibrationStatus
```

Current state — cheap, callable from any thread.

#### Recalibration.history

```python
history(self, since: float = 0.0) -> list
```

This run's calibration changes at or after wall-clock time
``since``, oldest first (:class:`RecalibrationEvent`). A run is one
pipeline: the history is kept in memory only (the last 200).

#### Recalibration.samples

```python
samples(self, since: float = 0.0) -> list
```

This run's measurements at or after wall-clock time ``since``,
oldest first (:class:`RecalibrationSample`; the last 1200, only
those with an estimate).

### MEASURE_EYE_WIDTH

`int` constant.

The width of one eye, in pixels, that recalibration measures on (the camera's frame, reduced
at decoding to the nearest width not below it). A camera mode with narrower eyes recalibrates
less precisely: half this width is about twice as coarse, a quarter does not work. Public as
``depz_camera_sdk.recalibration.MEASURE_EYE_WIDTH``, for a program that warns about a capture
mode before it starts one.
