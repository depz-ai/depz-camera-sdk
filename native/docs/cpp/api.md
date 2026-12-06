<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- GENERATED from the headers in include/depz/. Do not edit. -->
# API reference

Generated from the public header `depz/depz.hpp` (`include/depz/`), the
header-only C++17 wrapper over the C API: its declarations and doc-comments. Edit
the doc-comments in the header, not this file.

## Contents

- **Errors**: [`ErrorCode`](#errorcode), [`code_name`](#code_name), [`DepzError`](#depzerror)
- **The records: the C structs under the reference's names**: [`CaptureMode`](#capturemode), [`SourceInfo`](#sourceinfo), [`FrameTiming`](#frametiming), [`PipelineInfo`](#pipelineinfo), [`PipelineMetrics`](#pipelinemetrics), [`Control`](#control), [`RecalibrationConfig`](#recalibrationconfig), [`RecalibrationStatus`](#recalibrationstatus), [`RecalibrationEvent`](#recalibrationevent), [`RecordingStatus`](#recordingstatus), [`RecordingResult`](#recordingresult), [`EngineInfo`](#engineinfo), [`ModelVariantInfo`](#modelvariantinfo), [`PipelineConfig`](#pipelineconfig), [`ReplayOptions`](#replayoptions), [`pipeline_config`](#pipeline_config), [`replay_options`](#replay_options), [`recalibration_config`](#recalibration_config)
- **Base: depz/depz.h**: [`version`](#version), [`host_clock_ns`](#host_clock_ns), [`Context`](#context), [`Calibration`](#calibration), [`CameraInfo`](#camerainfo), [`CameraStatus`](#camerastatus), [`scan_cameras`](#scan_cameras), [`find_camera`](#find_camera), [`Frame`](#frame), [`board_info`](#board_info), [`Source`](#source), [`StageHandle`](#stagehandle), [`Recording`](#recording), [`CameraModel`](#cameramodel), [`camera_model_of_serial`](#camera_model_of_serial), [`camera_model_of_pid`](#camera_model_of_pid), [`camera_model_of_sku`](#camera_model_of_sku), [`ControlSet`](#controlset), [`Recalibration`](#recalibration), [`Pipeline`](#pipeline)
- **Inference: depz/inference.h**: [`Inference`](#inference), [`EngineOutputs`](#engineoutputs), [`EngineSession`](#enginesession), [`ModelInfo`](#modelinfo), [`list_models`](#list_models), [`is_model_cached`](#is_model_cached), [`download_model`](#download_model), [`describe_engines`](#describe_engines), [`ModelSupport`](#modelsupport), [`model_support`](#model_support), [`InputSizes`](#inputsizes), [`model_input_sizes`](#model_input_sizes), [`model_files`](#model_files), [`ModelDefault`](#modeldefault), [`model_default`](#model_default), [`EngineSlug`](#engineslug), [`parse_engine_slug`](#parse_engine_slug)
- **Depth: depz/depth.h**: [`make_depth_stage`](#make_depth_stage)
- **Extensions**: [`FrameSource`](#framesource), [`make_source`](#make_source), [`mkv_source`](#mkv_source), [`StageGeometry`](#stagegeometry), [`Stage`](#stage), [`make_stage`](#make_stage), [`EngineModel`](#enginemodel), [`Engine`](#engine), [`register_engine`](#register_engine), [`unregister_engine`](#unregister_engine), [`Model`](#model), [`make_inference`](#make_inference)

## Conventions

DEPZ Camera SDK - the C++ wrapper of the C API (header only).

Over depz/depz.h, depz/inference.h and depz/depth.h: RAII handles (a handle
releases its reference when it goes), failures as one exception type,
DepzError(code, message, details), with ErrorCode - the reference's model
(Python depz_camera_sdk.DepzError, ErrorCode; c_api.md section 6) - and
base classes for the extensions (Python: FrameSource, Stage,
InferenceEngine, DepthInferenceBase; c_api.md section 12).

C++17 or later. Only what a program calls is linked: a program that uses
only the base needs only libdepz.

## Errors

### ErrorCode

```cpp
enum class ErrorCode : depz_status {
  OK = DEPZ_OK,
  /* BEGIN errors.json */
  ABORTED = DEPZ_E_ABORTED,
  DOWNLOAD_FAILED = DEPZ_E_DOWNLOAD_FAILED,
  LEGACY_CAMERA = DEPZ_E_LEGACY_CAMERA,
  INVALID_SERIAL = DEPZ_E_INVALID_SERIAL,
  UNRECOGNISED_CAMERA = DEPZ_E_UNRECOGNISED_CAMERA,
  CAMERA_NOT_FOUND = DEPZ_E_CAMERA_NOT_FOUND,
  CAMERA_BUSY = DEPZ_E_CAMERA_BUSY,
  CAMERA_PERMISSION_DENIED = DEPZ_E_CAMERA_PERMISSION_DENIED,
  NO_CALIBRATION = DEPZ_E_NO_CALIBRATION,
  UNSUPPORTED_SCHEME = DEPZ_E_UNSUPPORTED_SCHEME,
  UNKNOWN_CAMERA_FAMILY = DEPZ_E_UNKNOWN_CAMERA_FAMILY,
  USB_BANDWIDTH = DEPZ_E_USB_BANDWIDTH,
  NO_FRAMES = DEPZ_E_NO_FRAMES,
  CAPTURE_STOPPED = DEPZ_E_CAPTURE_STOPPED,
  RECORDING_NEEDS_MIGRATION = DEPZ_E_RECORDING_NEEDS_MIGRATION,
  RECALIBRATION_DEFERRED = DEPZ_E_RECALIBRATION_DEFERRED,
  MODEL_NEEDS_STEREO = DEPZ_E_MODEL_NEEDS_STEREO,
  RECORDING_UNSUPPORTED = DEPZ_E_RECORDING_UNSUPPORTED,
  MODEL_NOT_OFFERED = DEPZ_E_MODEL_NOT_OFFERED,
  MODE_NOT_OFFERED = DEPZ_E_MODE_NOT_OFFERED,
  CALIBRATION_MALFORMED = DEPZ_E_CALIBRATION_MALFORMED,
  CALIBRATION_WEB = DEPZ_E_CALIBRATION_WEB,
  FLASH_DEVICE = DEPZ_E_FLASH_DEVICE,
  FIRMWARE_IMAGE = DEPZ_E_FIRMWARE_IMAGE,
  FLASH_ABORTED = DEPZ_E_FLASH_ABORTED,
  UNAVAILABLE = DEPZ_E_UNAVAILABLE,
  UNSUPPORTED_PLATFORM = DEPZ_E_UNSUPPORTED_PLATFORM,
  INVALID_ARGUMENT = DEPZ_E_INVALID_ARGUMENT,
  NOT_FOUND = DEPZ_E_NOT_FOUND,
  IO_ERROR = DEPZ_E_IO_ERROR,
  TIMEOUT = DEPZ_E_TIMEOUT,
  INTERNAL = DEPZ_E_INTERNAL,
  INVALID_STATE = DEPZ_E_INVALID_STATE,
  BUSY = DEPZ_E_BUSY,
  NOT_IMPLEMENTED = DEPZ_E_NOT_IMPLEMENTED,
  UNSUPPORTED_VERSION = DEPZ_E_UNSUPPORTED_VERSION,
  END_OF_STREAM = DEPZ_E_END_OF_STREAM,
  ENGINE_BUILD_FAILED = DEPZ_E_ENGINE_BUILD_FAILED,
  INVALID_DATA = DEPZ_E_INVALID_DATA,
  CALIBRATION_FAILED = DEPZ_E_CALIBRATION_FAILED,
  ENGINE_WRONG_DEVICE = DEPZ_E_ENGINE_WRONG_DEVICE,
  ENGINE_DEVICE_LOST = DEPZ_E_ENGINE_DEVICE_LOST
  /* END errors.json */
};
```

The error codes: the C status values; the names of contracts/errors.json
upper-cased, as Python's ErrorCode members. GENERATED by
scripts/export_contracts.py (the block between the markers).

### code_name

```cpp
inline const char *code_name(ErrorCode c) noexcept;
```

The code's name as in errors.json ("camera_busy").

### DepzError

```cpp
class DepzError : public std::runtime_error {
  // (no public data members)
};
```

The one exception of the SDK: code, message (short English, for logs) and
details (a JSON object).

#### DepzError.DepzError

```cpp
DepzError(ErrorCode code, const std::string &message, std::string details = "{}");
```

#### DepzError.code

```cpp
ErrorCode code() const noexcept;
```

#### DepzError.message

```cpp
std::string message() const;
```

#### DepzError.details

```cpp
const std::string &details() const noexcept;
```

#### DepzError.last

```cpp
static DepzError last(depz_status s);
```

The failure of the last call on this thread that returned s.

## The records: the C structs under the reference's names

(contracts/sdk/bindings/cpp_map.json: each alias's Python class)

### CaptureMode

```cpp
using CaptureMode = depz_mode_t;
```

### SourceInfo

```cpp
using SourceInfo = depz_source_info_t;
```

### FrameTiming

```cpp
using FrameTiming = depz_frame_timing_t;
```

### PipelineInfo

```cpp
using PipelineInfo = depz_pipeline_info_t;
```

### PipelineMetrics

```cpp
using PipelineMetrics = depz_pipeline_metrics_t;
```

### Control

```cpp
using Control = depz_control_t;
```

### RecalibrationConfig

```cpp
using RecalibrationConfig = depz_recal_config_t;
```

### RecalibrationStatus

```cpp
using RecalibrationStatus = depz_recal_status_t;
```

### RecalibrationEvent

```cpp
using RecalibrationEvent = depz_recal_event_t;
```

### RecordingStatus

```cpp
using RecordingStatus = depz_recording_status_t;
```

### RecordingResult

```cpp
using RecordingResult = depz_recording_result_t;
```

### EngineInfo

```cpp
using EngineInfo = depz_engine_info_t;
```

### ModelVariantInfo

```cpp
using ModelVariantInfo = depz_model_variant_t;
```

### PipelineConfig

```cpp
using PipelineConfig = depz_pipeline_config_t;
```

### ReplayOptions

```cpp
using ReplayOptions = depz_replay_options_t;
```

### pipeline_config

```cpp
inline PipelineConfig pipeline_config();
```

The option records with every default set (their C \*\_init).

### replay_options

```cpp
inline ReplayOptions replay_options();
```

See [`pipeline_config`](#pipeline_config).

### recalibration_config

```cpp
inline RecalibrationConfig recalibration_config();
```

See [`pipeline_config`](#pipeline_config).

## Base: depz/depz.h

### version

```cpp
inline const char *version() noexcept;
```

### host_clock_ns

```cpp
inline int64_t host_clock_ns() noexcept;
```

### Context

```cpp
class Context : public detail::Handle<depz_context, depz_context_release> {
  // (no public data members)
};
```

#### Context.create

```cpp
static Context create(const depz_config_t *cfg = nullptr);
```

cfg nullptr: the defaults (depz_config_init).

### Calibration

```cpp
class Calibration : public detail::Handle<depz_calibration, depz_calibration_release> {
  // (no public data members)
};
```

A calibration: a value; every change makes a new one (Python: Calibration).

#### Calibration.from_json

```cpp
static Calibration from_json(const std::string &json);
```

#### Calibration.info

```cpp
depz_calibration_info_t info() const;
```

#### Calibration.is_stereo

```cpp
bool is_stereo() const;
```

#### Calibration.baseline_m

```cpp
double baseline_m() const;
```

0 for a mono calibration.

#### Calibration.lens_model

```cpp
std::string lens_model() const;
```

"opencv5", "opencv8", "kb4", "eucm", "splined" (Python: LensModel's value).

#### Calibration.image_width

```cpp
int32_t image_width() const;
```

#### Calibration.image_height

```cpp
int32_t image_height() const;
```

#### Calibration.to_json

```cpp
std::string to_json() const;
```

The SDK calibration JSON (contracts/calibration/sdk_json.md).

#### Calibration.rescaled

```cpp
Calibration rescaled(int32_t width, int32_t height) const;
```

#### Calibration.controls

```cpp
std::vector<depz_control_t> controls() const;
```

#### Calibration.control_enum_member

```cpp
depz_enum_member_t control_enum_member(const char *name, size_t i) const;
```

#### Calibration.with_control

```cpp
Calibration with_control(const char *name, double value) const;
```

```cpp
Calibration with_control(const char *name, const char *value) const;
```

#### Calibration.with_canvas

```cpp
Calibration with_canvas(const depz_canvas_options_t &opt) const;
```

#### Calibration.canvas_layout

```cpp
depz_canvas_layout_t canvas_layout() const;
```

#### Calibration.canvas_projection

```cpp
bool canvas_projection(depz_eye eye, double out[12]) const;
```

The eye's canvas projection (3 x 4, row major); false for a latitude-longitude canvas.

#### Calibration.canvas_map

```cpp
void canvas_map(depz_eye eye, std::vector<int16_t> &xy, std::vector<uint16_t> &index) const;
```

The fixed-point maps of an eye: xy (2 per pixel), index (1 per pixel).

#### Calibration.rectify

```cpp
void rectify(depz_eye eye, const depz_image_t &raw, void *out, int32_t out_stride_bytes) const;
```

#### Calibration.disparity_to_depth

```cpp
void disparity_to_depth(const float *disparity, int32_t width, int32_t height, float *depth) const;
```

#### Calibration.depth_to_point_cloud

```cpp
void depth_to_point_cloud(const float *depth, int32_t width, int32_t height, float *points) const;
```

### CameraInfo

```cpp
class CameraInfo : public detail::Handle<depz_camera, depz_camera_release> {
  // (no public data members)
};
```

A resolved camera: identity, capture modes, calibration; holds no device open.
Python: CameraInfo.

#### CameraInfo.info

```cpp
depz_camera_info_t info() const;
```

#### CameraInfo.serial

```cpp
std::string serial() const;
```

#### CameraInfo.name

```cpp
std::string name() const;
```

#### CameraInfo.camera_family

```cpp
std::string camera_family() const;
```

"varius", "minima", "clarity", "odin", "odin_mini".

#### CameraInfo.eye_rotation_deg

```cpp
int32_t eye_rotation_deg() const;
```

0, 90, -90 (a Varius V: the SDK turns its eyes).

#### CameraInfo.is_stereo

```cpp
bool is_stereo() const;
```

#### CameraInfo.modes

```cpp
std::vector<CaptureMode> modes() const;
```

The capture modes the SDK offers, the default one marked (is_default).

#### CameraInfo.mode

```cpp
CaptureMode mode() const;
```

The default capture mode.

#### CameraInfo.base_calibration

```cpp
Calibration base_calibration() const;
```

The calibration stored in the camera.

#### CameraInfo.source

```cpp
Source source(const char *mode_slug = nullptr, int32_t eye_w = 0, int32_t eye_h = 0) const;
```

Its live source (Python: CameraSource(camera_info, mode=...)). mode_slug nullptr: the
default mode; eye_w, eye_h 0, 0: the camera's rule. Opens nothing.

### CameraStatus

```cpp
struct CameraStatus {
  std::string serial;  /* "" for a unit that shows none */
  std::string name;
  depz_camera_state state = DEPZ_CAMERA_UNUSABLE;
  ErrorCode code = ErrorCode::OK;  /* OK for a usable camera, else why not */
  std::string message;  /* the code's name, for logs */
  std::optional<CameraInfo> camera;  /* the resolved camera when usable */
};
```

One attached camera and what it can be used for. Python: CameraStatus (camera, code,
message).

#### CameraStatus.usable

```cpp
bool usable() const noexcept;
```

### scan_cameras

```cpp
inline std::vector<CameraStatus> scan_cameras(const Context &ctx);
```

Every attached DEPZ camera, in the order the system lists them; each one resolved (with
the closed part: its flash read). Python: scan_cameras().

### find_camera

```cpp
inline CameraInfo find_camera(const Context &ctx, const std::string &serial = "");
```

The attached camera with this serial (letter case ignored), freshly resolved; "" the
first usable one. None: DepzError(CAMERA_NOT_FOUND). Python: find_camera().

### Frame

```cpp
class Frame {
  // (no public data members)
};
```

A frame: copying it takes one more reference.

#### Frame.Frame

```cpp
explicit Frame(depz_frame *f) noexcept;
```

takes the reference

#### Frame.borrow

```cpp
static Frame borrow(depz_frame *f) noexcept;
```

#### Frame.get

```cpp
depz_frame *get() const noexcept;
```

#### Frame.info

```cpp
depz_frame_info_t info() const;
```

#### Frame.timing

```cpp
FrameTiming timing() const;
```

#### Frame.has_image

```cpp
bool has_image(depz_image_kind kind) const noexcept;
```

#### Frame.image

```cpp
depz_image_t image(depz_image_kind kind) const;
```

Valid while this frame (or a copy) lives.

#### Frame.put_image

```cpp
void put_image(depz_image_kind kind, const depz_image_t &img);
```

Only inside a stage's process (depz_frame_put_image).

### board_info

```cpp
inline depz_board_info_t board_info();
```

### Source

```cpp
class Source : public detail::Handle<depz_source, depz_source_release> {
  // (no public data members)
};
```

#### Source.open

```cpp
void open();
```

#### Source.grab

```cpp
Frame grab(int32_t timeout_ms);
```

#### Source.close

```cpp
void close();
```

#### Source.info

```cpp
SourceInfo info() const;
```

#### Source.recording_tracks_json

```cpp
std::string recording_tracks_json() const;
```

A recording's tracks ({title: [[pts_us, packet], ...]}; "{}" before open) and the
camera.json it carries. Python: MkvSource.recording_tracks(), embedded_camera_info.

#### Source.embedded_camera_info_json

```cpp
std::string embedded_camera_info_json() const;
```

#### Source.recorded_camera_controls_json

```cpp
std::string recorded_camera_controls_json() const;
```

A recording's camera controls and pipeline settings at its position, as JSON
("{}" before the first packet). Python: MkvSource.recorded_camera_controls,
recorded_pipeline.

#### Source.recorded_pipeline_json

```cpp
std::string recorded_pipeline_json() const;
```

#### Source.replay_info

```cpp
depz_replay_info_t replay_info() const;
```

A recording's replay, asked without a grab (Python: MkvSource.frame_count, ...).

#### Source.base_calibration

```cpp
Calibration base_calibration() const;
```

None (an empty handle) when the source has none (DEPZ_E_UNAVAILABLE).

#### Source.active_calibration

```cpp
Calibration active_calibration() const;
```

#### Source.pause

```cpp
void pause();
```

Replay control (Python: MkvSource.pause, resume, seek_relative_us, step_one_forward / \_backward).

#### Source.resume

```cpp
void resume();
```

#### Source.seek_us

```cpp
void seek_us(int64_t pts_us);
```

#### Source.seek_frame

```cpp
void seek_frame(int64_t frame);
```

#### Source.step

```cpp
void step(int32_t direction);
```

#### Source.set_loop

```cpp
void set_loop(bool loop);
```

#### Source.list_camera_controls

```cpp
std::vector<Control> list_camera_controls() const;
```

Its camera controls (Python: CameraSource.list_camera_controls, camera_controls
get / set): depz_source_controls\_\*.

#### Source.camera_control

```cpp
Control camera_control(const std::string &name) const;
```

#### Source.set_camera_control

```cpp
void set_camera_control(const std::string &name, double value);
```

#### Source.set_initial_controls_json

```cpp
void set_initial_controls_json(const std::string &values_json);
```

values_json {name: value}: applied at every open (Python: CameraSource(initial_controls=...)).

#### Source.set_exposure_poll_ns

```cpp
void set_exposure_poll_ns(int64_t poll_ns);
```

How often the capture reads the timing controls back, ns; 0: only at the open
(Python: CameraSource(exposure_poll_s=...)).

#### Source.set_base_calibration

```cpp
void set_base_calibration(const Calibration &cal, bool has_correction_store);
```

A live camera's base calibration in place of the camera's own (an empty Calibration:
the camera's own again); has_correction_store only with the camera's own calibration.

### StageHandle

```cpp
class StageHandle : public detail::Handle<depz_stage, depz_stage_release> {
  // (no public data members)
};
```

#### StageHandle.info

```cpp
std::string info() const;
```

### Recording

```cpp
class Recording {
  // (no public data members)
};
```

A pipeline's recording (c_api.md section 9a). Python: pipeline.recording, the
Recording handle. A view: valid while its Pipeline is.

#### Recording.Recording

```cpp
explicit Recording(depz_pipeline *p);
```

#### Recording.start

```cpp
void start(const std::string &path, const char *camera_controls_json = nullptr);
```

camera_controls_json nullptr: as the camera reports them.

#### Recording.stop

```cpp
RecordingResult stop();
```

#### Recording.pause

```cpp
void pause();
```

#### Recording.resume

```cpp
void resume();
```

#### Recording.status

```cpp
RecordingStatus status();
```

Idle: all zero (Python: None).

#### Recording.capture_still

```cpp
RecordingResult capture_still(const std::string &path, int32_t timeout_ms = 2000);
```

### CameraModel

```cpp
struct CameraModel {
  depz_camera_model_t record{};
  std::vector<std::string> former_skus;
};
```

The catalog's camera models (Python: CameraModel, camera_model_of_serial / \_of_pid /
\_of_sku). Each lookup: false when the catalog has no such model.

### camera_model_of_serial

```cpp
inline bool camera_model_of_serial(const char *serial, CameraModel &out);
```

### camera_model_of_pid

```cpp
inline bool camera_model_of_pid(const char *pid, CameraModel &out);
```

### camera_model_of_sku

```cpp
inline bool camera_model_of_sku(const char *sku, CameraModel &out);
```

### ControlSet

```cpp
class ControlSet {
  // (no public data members)
};
```

The controls of one owner (a scope; a filter's slug or a stage's name with it). Python:
ControlSet. A view: valid while its Pipeline is.

#### ControlSet.ControlSet

```cpp
ControlSet(depz_pipeline *p, depz_scope scope, std::string owner = "");
```

#### ControlSet.scope

```cpp
depz_scope scope() const noexcept;
```

#### ControlSet.list

```cpp
std::vector<Control> list() const;
```

#### ControlSet.get

```cpp
Control get(const std::string &name) const;
```

#### ControlSet.enum_values

```cpp
std::vector<depz_enum_member_t> enum_values(const std::string &name) const;
```

The members of an enum control (Python: Control.enum_values).

#### ControlSet.set

```cpp
void set(const std::string &name, double value);
```

Coerced (clamped, snapped): get() gives the value in force.

```cpp
void set(const std::string &name, const std::string &value);
```

An enum of words ("continuous").

```cpp
void set(const std::string &name, const char *value);
```

#### ControlSet.reset

```cpp
std::vector<std::string> reset();
```

Every control of the set back to its default. The names not applied (Python:
reset() -> list[str]); empty when all were.

### Recalibration

```cpp
class Recalibration {
  // (no public data members)
};
```

A pipeline's recalibration (c_api.md; Python: pipeline.recalibration). A view: valid while
its Pipeline is.

#### Recalibration.Recalibration

```cpp
explicit Recalibration(depz_pipeline *p);
```

#### Recalibration.status

```cpp
RecalibrationStatus status() const;
```

#### Recalibration.unverified_reason

```cpp
std::string unverified_reason(uint32_t term) const;
```

Why one unverified term (a DEPZ_TERM\_\* bit) could not be vouched for; "" when checked.

#### Recalibration.configure

```cpp
void configure(const RecalibrationConfig &cfg);
```

Changes the settings while the pipeline runs.

#### Recalibration.trigger

```cpp
bool trigger(int32_t wait_ms = 0);
```

Recalibrates now; wait_ms 0: returns at once. True when a correction was applied.

#### Recalibration.reset_correction

```cpp
void reset_correction(int32_t wait_ms = 0);
```

Back to the camera's base calibration; forgets the stored correction.

#### Recalibration.set_reference_distance

```cpp
void set_reference_distance(double true_m, double measured_m, int32_t wait_ms = 0);
```

A point the pipeline gives at measured_m metres is true_m metres away.

#### Recalibration.history

```cpp
std::vector<RecalibrationEvent> history(double since_s = 0.0) const;
```

This run's changes at or after since_s (wall clock, seconds since the epoch).

### Pipeline

```cpp
class Pipeline : public detail::Handle<depz_pipeline, depz_pipeline_release> {
  // (no public data members)
};
```

#### Pipeline.create

```cpp
static Pipeline create(const Source &source, const std::vector<const StageHandle *> &stages, const depz_pipeline_config_t *cfg = nullptr);
```

cfg nullptr: the defaults (depz_pipeline_config_init).

#### Pipeline.start

```cpp
void start(depz_progress_fn progress = nullptr, void *user = nullptr);
```

#### Pipeline.next

```cpp
Frame next(int32_t timeout_ms);
```

The next frame; nothing within timeout_ms: DepzError(ErrorCode::TIMEOUT); the end of a
finite source: DepzError(ErrorCode::END_OF_STREAM).

#### Pipeline.request_photo

```cpp
void request_photo();
```

Photo mode: the stages run on the next frame, the photo (depz_pipeline_request_photo).

#### Pipeline.wait_photo

```cpp
Frame wait_photo(int32_t timeout_ms);
```

The photo, the previews before it dropped; nothing within timeout_ms:
DepzError(ErrorCode::TIMEOUT); the end of a finite source: DepzError(ErrorCode::END_OF_STREAM).

#### Pipeline.stop

```cpp
void stop();
```

#### Pipeline.reset_camera_source

```cpp
bool reset_camera_source(int32_t timeout_ms = -1);
```

The live source closed and opened again in place; false: nothing done (not running, not live).

#### Pipeline.info

```cpp
PipelineInfo info();
```

#### Pipeline.metrics

```cpp
PipelineMetrics metrics();
```

#### Pipeline.source_info

```cpp
SourceInfo source_info();
```

What its source is (Python: pipeline.source.info).

#### Pipeline.last_error

```cpp
std::optional<DepzError> last_error();
```

The last problem of the running pipeline (a stage that failed, no frames); none: empty.

#### Pipeline.active_calibration

```cpp
Calibration active_calibration();
```

The calibration in force now, with its correction: a snapshot.

#### Pipeline.set_calibration

```cpp
void set_calibration(const Calibration &cal);
```

Rectify with cal from now on; recalibration corrects it from then on (Python:
Pipeline.set_calibration).

#### Pipeline.apply_correction

```cpp
void apply_correction(double pitch, double roll, double yaw, double ty);
```

Correct the source's calibration by a correction, radians; absolute against it (Python:
Pipeline.apply_correction). Stereo only.

#### Pipeline.controls

```cpp
ControlSet controls(depz_scope scope, const std::string &owner = "");
```

The controls of one owner: DEPZ_SCOPE\_\*, with a filter's slug or a stage's name.

#### Pipeline.recalibration

```cpp
Recalibration recalibration();
```

#### Pipeline.set_stream_enabled

```cpp
void set_stream_enabled(uint32_t stream, bool enabled, bool cascade = false);
```

One stream on or off (Python: set_stream_enabled). On switches on what it needs;
off is refused while a stream that stays on needs it (DepzError INVALID_ARGUMENT)
unless cascade, which switches those off too.

#### Pipeline.recording

```cpp
Recording recording();
```

The pipeline's recording (Python: pipeline.recording).

#### Pipeline.replay_pause

```cpp
void replay_pause();
```

The pipeline's replay (Python: pipeline.replay); a live source: DepzError INVALID_ARGUMENT.

#### Pipeline.replay_resume

```cpp
void replay_resume();
```

#### Pipeline.replay_seek_us

```cpp
void replay_seek_us(int64_t pts_us);
```

#### Pipeline.replay_seek_frame

```cpp
void replay_seek_frame(int64_t frame);
```

#### Pipeline.replay_step

```cpp
void replay_step(int32_t direction);
```

#### Pipeline.replay_status

```cpp
depz_replay_status_t replay_status();
```

## Inference: depz/inference.h

### Inference

```cpp
class Inference : public detail::Handle<depz_inference, depz_inference_release> {
  // (no public data members)
};
```

#### Inference.create

```cpp
static Inference create(const Context &ctx, const char *slug, const char *variant, const char *engine = nullptr, int32_t in_w = 0, int32_t in_h = 0, depz_progress_fn progress = nullptr, void *user = nullptr);
```

#### Inference.info

```cpp
depz_inference_info_t info() const;
```

#### Inference.infer

```cpp
void infer(const depz_image_t &left, const depz_image_t *right, float *out, int32_t out_stride_bytes);
```

#### Inference.warmup

```cpp
void warmup();
```

#### Inference.set_intrinsics

```cpp
void set_intrinsics(double fx, double fy, double cx, double cy);
```

#### Inference.control_set

```cpp
void control_set(const char *name, double value);
```

```cpp
void control_set(const char *name, const char *value);
```

### EngineOutputs

```cpp
class EngineOutputs : public detail::Handle<depz_engine_outputs, depz_engine_outputs_release> {
  // (no public data members)
};
```

The outputs of one EngineSession::run_outputs, in the library's memory: each tensor's data is
valid while this lives.

#### EngineOutputs.size

```cpp
size_t size() const;
```

#### EngineOutputs.at

```cpp
depz_tensor_t at(size_t i) const;
```

### EngineSession

```cpp
class EngineSession : public detail::Handle<depz_engine_session, depz_engine_session_release> {
  // (no public data members)
};
```

#### EngineSession.open

```cpp
static EngineSession open(const char *engine, const char *model_path);
```

#### EngineSession.inputs

```cpp
std::vector<depz_tensor_t> inputs() const;
```

#### EngineSession.outputs

```cpp
std::vector<depz_tensor_t> outputs() const;
```

#### EngineSession.run

```cpp
void run(const std::vector<depz_tensor_t> &inputs, std::vector<depz_tensor_t> &outputs);
```

#### EngineSession.run_outputs

```cpp
EngineOutputs run_outputs(const std::vector<depz_tensor_t> &inputs);
```

One run whose outputs the library allocates, of the shapes the run gives.

### ModelInfo

```cpp
struct ModelInfo {
  std::string slug;
  std::string label;
  bool neural = false;
  bool mono = false;
  bool outputs_depth = false;
  double max_disparity_px = 0;  /* 0: no fixed ceiling, or not known */
  bool disparity_offset_verified = false;
  bool consistency_check = false;
  std::vector<ModelVariantInfo> variants;
};
```

One model family of the catalog with its variants. Python: ModelInfo.

### list_models

```cpp
inline std::vector<ModelInfo> list_models(const Context &ctx);
```

The catalog's models (contracts/models.json). Python: list_models().

### is_model_cached

```cpp
inline bool is_model_cached(const Context &ctx, const char *slug, const char *variant, const char *engine = nullptr, int32_t in_w = 0, int32_t in_h = 0);
```

Offline preparation (not needed before Inference::create, which downloads what it lacks):
whether the files Inference::create would use for a model, an engine (nullptr: the
default rule's) and a size (0, 0: the variant's) are in the cache. Python: is_model_cached().

### download_model

```cpp
inline std::vector<std::string> download_model(const Context &ctx, const char *slug, const char *variant, const char *engine = nullptr, int32_t in_w = 0, int32_t in_h = 0, depz_progress_fn progress = nullptr, void *user = nullptr);
```

Offline preparation: downloads (and checks) those files; blocks. progress: the "download"
bytes, a nonzero return cancels (ErrorCode::ABORTED). Returns the files' absolute paths
under the cache root, the entry point first (none for a classical matcher;
depz_model_files). Python: download_model().

### describe_engines

```cpp
inline std::vector<EngineInfo> describe_engines(const Context &ctx);
```

Every engine the SDK knows, in the manifest's order, and whether this host runs it: a
snapshot. Python: describe_engines().

### ModelSupport

```cpp
using ModelSupport = depz_model_support_t;
```

Whether an engine may run a model at a size (in_w, in_h; 0, 0: the variant's own), with the
precision and the region rules (Python: model_support()). variant nullptr: the family's rules.

### model_support

```cpp
inline ModelSupport model_support(const Context &ctx, const char *slug, const char *variant, const char *engine, int32_t in_w = 0, int32_t in_h = 0);
```

See [`ModelSupport`](#modelsupport).

### InputSizes

```cpp
using InputSizes = depz_input_sizes_t;
```

Which input sizes Inference::create takes for a model on an engine (nullptr: the default
rule's): kind DEPZ_INPUT_SIZE_ANY or \_LISTED and the sizes, (h, w). Python:
input_size_support().

### model_input_sizes

```cpp
inline InputSizes model_input_sizes(const Context &ctx, const char *slug, const char *engine = nullptr);
```

See [`InputSizes`](#inputsizes).

### model_files

```cpp
inline std::vector<std::string> model_files(const Context &ctx, const char *slug, const char *variant, const char *engine = nullptr, int32_t in_w = 0, int32_t in_h = 0);
```

The files download_model fetches (and Inference::create runs) for the same arguments,
without fetching anything: absolute paths under the cache root, the entry point first (none
for a classical matcher). Python: download_model()'s value.

### ModelDefault

```cpp
using ModelDefault = depz_model_default_t;
```

The model to run on an engine when nobody chooses one, on this host (a recommendation; the
SDK never applies it): has_default 0 when there is none. Python: default_model().

### model_default

```cpp
inline ModelDefault model_default(const Context &ctx, const char *engine);
```

See [`ModelDefault`](#modeldefault).

### EngineSlug

```cpp
struct EngineSlug {
  std::string kind, device_or_ep;
};
```

An engine slug's two parts ("openvino-GPU.0": "openvino", "GPU.0"); a malformed slug:
DepzError(INVALID_ARGUMENT). Python: parse_engine_slug().

### parse_engine_slug

```cpp
inline EngineSlug parse_engine_slug(const char *slug);
```

See [`EngineSlug`](#engineslug).

## Depth: depz/depth.h

### make_depth_stage

```cpp
inline StageHandle make_depth_stage(const Inference &inf);
```

## Extensions

### FrameSource

```cpp
class FrameSource {
  std::vector<Control> listed_camera_controls_;  /* The library's: the last camera_controls(), for the vtable's count / at. */
};
```

An own frame source. Python: FrameSource.

#### FrameSource.open

```cpp
virtual void open(depz_source_info_t &info) = 0;
```

Opens it and describes it (struct_size is set).

#### FrameSource.grab

```cpp
virtual bool grab(int32_t timeout_ms, depz_image_t &image, int64_t &pts_us) = 0;
```

One picture (BGR8, both eyes side by side for stereo) valid until the next
call; false: nothing within timeout_ms.

#### FrameSource.close

```cpp
virtual void close();
```

#### FrameSource.records

```cpp
virtual bool records() const;
```

A source that gives the camera's own bytes and its anchors, so that a pipeline on it
can record it (Python: RawFrame.payload, t0_monotonic_ns / t0_utc_ns): true, and
payload / t0 below are its vtable's. Asked once, by make_source.

#### FrameSource.payload

```cpp
virtual void payload(const void *&data, size_t &size);
```

The bytes of the frame the last grab gave, format info.fourcc; valid until the next
grab or close.

#### FrameSource.t0

```cpp
virtual void t0(depz_source_anchors_t &out);
```

The anchors of pts_us = 0: set has_t0_monotonic / has_t0_utc for what is known.

#### FrameSource.calibration

```cpp
virtual Calibration calibration();
```

The calibration in force (Python: FrameSource.active_calibration), asked after the
open and after every grab: a new one when it changed, else an empty Calibration
(unchanged).

#### FrameSource.lists_camera_controls

```cpp
virtual bool lists_camera_controls() const;
```

Its camera controls (Python: FrameSource.list_camera_controls): true, and
camera_controls / camera_control_members below are its vtable's list. Asked once, by
make_source.

#### FrameSource.camera_controls

```cpp
virtual std::vector<Control> camera_controls();
```

The controls with their values now (has_value 0: unknown; struct_size is set by the
library).

#### FrameSource.camera_control_members

```cpp
virtual std::vector<depz_enum_member_t> camera_control_members(const std::string &name);
```

An enum control's members (enum_count of them).

#### FrameSource.has_camera_control_handle

```cpp
virtual bool has_camera_control_handle() const;
```

A control handle (Python: FrameSource.camera_controls not None): true, and
camera_control_get / camera_control_set below are its vtable's. Asked once, by
make_source.

#### FrameSource.camera_control_get

```cpp
virtual std::optional<double> camera_control_get(const std::string &name);
```

The handle's read of one control; none: not readable.

#### FrameSource.camera_control_set

```cpp
virtual bool camera_control_set(const std::string &name, double value);
```

The value as given; false: the camera refused it.

### make_source

```cpp
inline Source make_source(const Context &ctx, std::unique_ptr<FrameSource> impl);
```

### mkv_source

```cpp
inline Source mkv_source(const Context &ctx, const std::string &path, const depz_replay_options_t *opt = nullptr);
```

A recording (schema 6) as a source; opt nullptr: the defaults (realtime, paced).
Python: MkvSource(path, ...).

### StageGeometry

```cpp
using StageGeometry = depz_stage_geometry_t;
```

### Stage

```cpp
class Stage {
  // (no public data members)
};
```

An own pipeline stage. Python: Stage (name, streams, prepare(geometry),
process(frame), controls(), info()).

#### Stage.name

```cpp
virtual std::string name() const = 0;
```

#### Stage.streams

```cpp
virtual uint32_t streams() const;
```

DEPZ_STREAM\_\* bits it adds.

#### Stage.prepare

```cpp
virtual void prepare(const StageGeometry &);
```

#### Stage.process

```cpp
virtual void process(Frame &frame) = 0;
```

Reads frame.image(...), adds with frame.put_image(...).

#### Stage.controls

```cpp
virtual std::vector<depz_control_t> controls() const;
```

#### Stage.set_control

```cpp
virtual void set_control(const std::string &name, double);
```

#### Stage.info

```cpp
virtual std::string info() const;
```

A JSON object.

#### Stage.reset

```cpp
virtual void reset();
```

The frames lost their continuity (a replay's seek): forget per-frame state.

### make_stage

```cpp
inline StageHandle make_stage(std::unique_ptr<Stage> impl);
```

### EngineModel

```cpp
class EngineModel {
  // (no public data members)
};
```

A model file loaded on an own engine. Python: InferenceEngine (one model).

#### EngineModel.inputs

```cpp
virtual std::vector<depz_tensor_t> inputs() const;
```

The inputs' types and shapes (data NULL), in declared order.

#### EngineModel.outputs

```cpp
virtual std::vector<depz_tensor_t> outputs() const;
```

The outputs' types and shapes (data NULL; -1: free until a run), in declared order.

#### EngineModel.run

```cpp
virtual void run(const depz_tensor_t *inputs, size_t n_inputs, depz_tensor_t *outputs, size_t n_outputs) = 0;
```

### Engine

```cpp
class Engine {
  // (no public data members)
};
```

An own engine. Python: InferenceEngine.

#### Engine.slug

```cpp
virtual std::string slug() const = 0;
```

#### Engine.kind

```cpp
virtual std::string kind() const;
```

#### Engine.precisions

```cpp
virtual std::string precisions() const;
```

#### Engine.available

```cpp
virtual bool available() const;
```

#### Engine.open

```cpp
virtual std::unique_ptr<EngineModel> open(const std::string &model_path) = 0;
```

### register_engine

```cpp
inline void register_engine(std::unique_ptr<Engine> impl);
```

### unregister_engine

```cpp
inline void unregister_engine(const std::string &slug);
```

### Model

```cpp
class Model {
  // (no public data members)
};
```

An own depth model. Python: DepthInferenceBase.

#### Model.slug

```cpp
virtual std::string slug() const = 0;
```

#### Model.variant

```cpp
virtual std::string variant() const;
```

#### Model.engine

```cpp
virtual std::string engine() const;
```

#### Model.label

```cpp
virtual std::string label() const;
```

Its display name; "": the default rule (depz_inference_info_t.label). Python: label.

#### Model.input_width

```cpp
virtual int32_t input_width() const;
```

0, 0: any size.

#### Model.input_height

```cpp
virtual int32_t input_height() const;
```

#### Model.mono

```cpp
virtual bool mono() const;
```

#### Model.outputs_depth

```cpp
virtual bool outputs_depth() const;
```

#### Model.max_disparity_px

```cpp
virtual double max_disparity_px() const;
```

The disparity ceiling, input pixels; 0: none or not known (a slug of the catalog takes the
catalog's).

#### Model.warmup

```cpp
virtual void warmup();
```

#### Model.set_intrinsics

```cpp
virtual void set_intrinsics(double, double, double, double);
```

#### Model.infer

```cpp
virtual void infer(const depz_image_t &left, const depz_image_t *right, float *out, int32_t out_stride_bytes) = 0;
```

right nullptr for a mono model; out: F32 of left's size.

#### Model.max_concurrent_runs

```cpp
virtual int32_t max_concurrent_runs() const;
```

The runs its engine computes at once (depz_model_vtable_t.max_concurrent_runs; 0: 1).
With asynchronous runs, the depth stage's parallel_runs (default pipeline_depth: + 1).

#### Model.asynchronous

```cpp
virtual bool asynchronous() const;
```

#### Model.submit

```cpp
virtual std::unique_ptr<Run> submit(const depz_image_t &, const depz_image_t *);
```

On the pipeline's worker: queue the run and return (left / right: the library's copies,
valid until the run ends).

#### Model.wait

```cpp
virtual bool wait(Run &, int32_t);
```

On the library's run thread: true when done, false not yet (within timeout_ms); an
exception fails the run (the library then cancels it).

#### Model.complete

```cpp
virtual void complete(Run &, float *, int32_t);
```

After wait gave true, on the same thread: the map as infer writes it.

#### Model.cancel

```cpp
virtual void cancel(Run &) noexcept;
```

The run's frame was dropped, or its wait failed: no complete follows.

### make_inference

```cpp
inline Inference make_inference(const Context &ctx, std::unique_ptr<Model> impl);
```
