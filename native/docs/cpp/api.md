<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- GENERATED from the headers in include/depz/. Do not edit. -->
# API reference

Generated from the public header `depz/depz.hpp` (`include/depz/`), the
header-only C++17 wrapper over the C API: its declarations and doc-comments. Edit
the doc-comments in the header, not this file.

## Contents

- **Errors**: [`ErrorCode`](#errorcode), [`code_name`](#code_name), [`DepzError`](#depzerror)
- **The records: the C structs under the reference's names**: [`CaptureMode`](#capturemode), [`SourceInfo`](#sourceinfo), [`FrameTiming`](#frametiming), [`PipelineInfo`](#pipelineinfo), [`FilterInfo`](#filterinfo), [`PipelineMetrics`](#pipelinemetrics), [`Control`](#control), [`RecalibrationConfig`](#recalibrationconfig), [`RecalibrationStatus`](#recalibrationstatus), [`RecalibrationEvent`](#recalibrationevent), [`RecordingStatus`](#recordingstatus), [`RecordingResult`](#recordingresult), [`EngineInfo`](#engineinfo), [`ModelVariantInfo`](#modelvariantinfo), [`PipelineConfig`](#pipelineconfig), [`ReplayOptions`](#replayoptions), [`AttachedCamera`](#attachedcamera), [`SourceStats`](#sourcestats), [`RecalibrationSample`](#recalibrationsample), [`InferenceRoi`](#inferenceroi), [`pipeline_config`](#pipeline_config), [`replay_options`](#replay_options), [`recalibration_config`](#recalibration_config), [`Settings`](#settings), [`settings`](#settings-1), [`config_from_env`](#config_from_env)
- **Base: depz/depz.h**: [`version`](#version), [`host_clock_ns`](#host_clock_ns), [`Context`](#context), [`Calibration`](#calibration), [`CameraInfo`](#camerainfo), [`CameraStatus`](#camerastatus), [`scan_cameras`](#scan_cameras), [`find_camera`](#find_camera), [`camera_calibration`](#camera_calibration), [`stored_correction`](#stored_correction), [`clear_correction`](#clear_correction), [`camera_on_usb_port`](#camera_on_usb_port), [`list_cameras`](#list_cameras), [`camera_family_controls`](#camera_family_controls), [`camera_family_control_enum_values`](#camera_family_control_enum_values), [`camera_family_modes`](#camera_family_modes), [`camera_family_mode`](#camera_family_mode), [`UvcFrameTime`](#uvcframetime), [`CameraFrameRecord`](#cameraframerecord), [`PointTime`](#pointtime), [`PointTimes`](#pointtimes), [`Frame`](#frame), [`decode_bgr`](#decode_bgr), [`GrayImage`](#grayimage), [`board_info`](#board_info), [`Source`](#source), [`StageHandle`](#stagehandle), [`Recording`](#recording), [`CameraModel`](#cameramodel), [`camera_model_of_serial`](#camera_model_of_serial), [`camera_model_of_pid`](#camera_model_of_pid), [`camera_model_of_sku`](#camera_model_of_sku), [`ControlValue`](#controlvalue), [`EXPOSURE_LOW_NOISE`](#exposure_low_noise), [`EXPOSURE_LOW_BLUR`](#exposure_low_blur), [`EXPOSURE_LOW_LIGHT`](#exposure_low_light), [`ControlSet`](#controlset), [`Recalibration`](#recalibration), [`Pipeline`](#pipeline)
- **Inference: depz/inference.h**: [`RunningEngineInfo`](#runningengineinfo), [`EngineOptions`](#engineoptions), [`InferenceSettings`](#inferencesettings), [`engine_options`](#engine_options), [`inference_settings`](#inference_settings), [`configure_inference`](#configure_inference), [`Inference`](#inference), [`EngineOutputs`](#engineoutputs), [`EngineSession`](#enginesession), [`ModelInfo`](#modelinfo), [`list_models`](#list_models), [`is_model_cached`](#is_model_cached), [`download_model`](#download_model), [`describe_engines`](#describe_engines), [`add_engine_search_path`](#add_engine_search_path), [`probe_engine`](#probe_engine), [`EngineCacheStatus`](#enginecachestatus), [`engine_cache_status`](#engine_cache_status), [`clear_engine_caches`](#clear_engine_caches), [`ModelSupport`](#modelsupport), [`model_support`](#model_support), [`InputSizes`](#inputsizes), [`model_input_sizes`](#model_input_sizes), [`model_files`](#model_files), [`ModelDefault`](#modeldefault), [`model_default`](#model_default), [`EngineSlug`](#engineslug), [`parse_engine_slug`](#parse_engine_slug), [`PrepareOptions`](#prepareoptions), [`PreparedModel`](#preparedmodel), [`prepare_options`](#prepare_options), [`prepare_model`](#prepare_model), [`CheckItem`](#checkitem), [`CheckReport`](#checkreport), [`check_computer`](#check_computer)
- **Depth: depz/depth.h**: [`ScalePoint`](#scalepoint), [`DepthScale`](#depthscale), [`DepthStage`](#depthstage), [`make_depth_stage`](#make_depth_stage), [`RegionQuery`](#regionquery), [`RegionPlan`](#regionplan), [`region_query`](#region_query), [`plan_region`](#plan_region), [`FilterContext`](#filtercontext), [`Filter`](#filter), [`filter_slugs`](#filter_slugs)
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
  ENGINE_DEVICE_LOST = DEPZ_E_ENGINE_DEVICE_LOST,
  ENGINE_STALLED = DEPZ_E_ENGINE_STALLED,
  ENGINE_OUT_OF_MEMORY = DEPZ_E_ENGINE_OUT_OF_MEMORY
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

### FilterInfo

```cpp
using FilterInfo = depz_pipeline_filter_t;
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

### AttachedCamera

```cpp
using AttachedCamera = depz_attached_camera_t;
```

### SourceStats

```cpp
using SourceStats = depz_source_stats_t;
```

### RecalibrationSample

```cpp
using RecalibrationSample = depz_recal_sample_t;
```

### InferenceRoi

```cpp
using InferenceRoi = depz_roi_t;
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

### Settings

```cpp
using Settings = depz_config_t;
```

The settings of a context (depz_config_t: cache_dir, calibration_web, correction_store,
recalibration, recalibration_held_terms, linux_backend, the log), for Context::create.
Python: Settings.

### settings

```cpp
inline Settings settings();
```

Settings with every default (depz_config_init).

### config_from_env

```cpp
inline Settings config_from_env();
```

The defaults with the DEPZ\_\* variables that are set over them (depz_config_init, then
depz_config_from_env; contracts/settings.json), for Context::create. Its strings point into
the environment: valid until the context is created. Python: Settings.from_env().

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
static Context create(const Settings *cfg = nullptr);
```

cfg nullptr: the defaults (depz_config_init).

#### Context.set_progress

```cpp
void set_progress(depz_progress_event_fn fn, void *user = nullptr);
```

Who is told what this context's blocking calls do (depz_context_set_progress), e.g.
ctx.set_progress(depz_progress_print, ctx.get()); nullptr: nobody.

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

#### Calibration.focal_native_px

```cpp
double focal_native_px() const;
```

The rectified focal length at the image size, px (a wide-angle model: the lens's pixels
per radian on its axis). Python: focal_native_px.

#### Calibration.focal_canvas_px

```cpp
double focal_canvas_px() const;
```

The canvas's focal length (with_canvas), px; NaN without a canvas.

#### Calibration.range_factor_m

```cpp
double range_factor_m() const;
```

focal_native_px \* baseline_m / image width, m (depth = range_factor_m \* frame width /
disparity); NaN for a mono calibration or no usable geometry. With rectify_alpha: the
factor of a pipeline rectifying with it (-1: automatic); this calibration is not changed.
Python: range_factor_m(rectify_alpha=None) (None for NaN).

```cpp
double range_factor_m(double rectify_alpha) const;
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

The eye's canvas projection (3 x 4, row major); false for a view window.

#### Calibration.view_direction_of_raw

```cpp
std::optional<std::pair<double, double>> view_direction_of_raw(double x, double y, depz_eye eye = DEPZ_EYE_DEFAULT) const;
```

{azimuth_deg, elevation_deg} of the view window pointed at what the raw pixel (x, y) of eye
sees (both NaN where it sees nothing); nullopt for a pinhole calibration. Python:
Calibration.view_direction_of_raw.

#### Calibration.eye_rectification

```cpp
depz_eye_rectification_t eye_rectification(depz_eye eye = DEPZ_EYE_DEFAULT) const;
```

A raw eye's K, D and the R, P that rectify it, as OpenCV names them, at the calibration's image
size. Throws UNAVAILABLE for a wide-angle lens (checked first), INVALID_ARGUMENT for the right
eye of a mono calibration. Python: Calibration.eye_rectification.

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

#### CameraInfo.eye_rotations_deg

```cpp
std::array<int32_t, 2> eye_rotations_deg() const;
```

The left and the right eye's turn: 0, 90, -90 (a Varius V: the SDK turns its eyes), by the
camera's model and its firmware.

#### CameraInfo.eyes_swapped

```cpp
bool eyes_swapped() const;
```

The camera sends its left eye in the right half (the Ultra Short Varius V).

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

#### CameraInfo.corrected_calibration

```cpp
Calibration corrected_calibration() const;
```

The base calibration with the camera's stored correction in force: what a pipeline
started on it rectifies with before its first measurement; no stored correction: the
base calibration (depz_camera_corrected_calibration).

#### CameraInfo.stored_correction

```cpp
std::optional<std::array<double, 4>> stored_correction() const;
```

The camera's stored correction [pitch, roll, yaw, ty] radians; nullopt: none
(depz_camera_stored_correction).

#### CameraInfo.clear_correction

```cpp
void clear_correction() const;
```

Erases the camera's stored correction: "no correction" stored as a reset stores it
(depz_camera_clear_correction).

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
inline std::vector<CameraStatus> scan_cameras(const Context &ctx, bool web = true);
```

Every attached DEPZ camera, in the order the system lists them; each one resolved (with
the closed part: its flash read). web false: no network for this call, each calibration
from the camera alone (depz_scan_cameras_with_options). Python: scan_cameras(web=...).

### find_camera

```cpp
inline CameraInfo find_camera(const Context &ctx, const std::string &serial = "", bool web = true);
```

The attached camera with this serial (letter case ignored), freshly resolved; "" the
first usable one. None: DepzError(CAMERA_NOT_FOUND). web false: as scan_cameras's
(depz_find_camera_with_options). Python: find_camera(serial, web=...).

### camera_calibration

```cpp
inline Calibration camera_calibration(const Context &ctx, const std::string &serial = "", bool corrected = true);
```

The calibration of the attached camera with this serial ("" the first usable one), without
a pipeline: corrected (the default) the base calibration with the camera's stored
correction in force, as a started pipeline rectifies before its first measurement (none
stored: the base calibration); not corrected the base calibration. Python:
camera_calibration(serial, corrected).

### stored_correction

```cpp
inline std::optional<std::array<double, 4>> stored_correction(const Context &ctx, const std::string &serial = "");
```

The correction stored for the attached camera with this serial ("" the first usable one),
[pitch, roll, yaw, ty] radians, without a pipeline; nullopt: none. Python:
stored_correction(serial).

### clear_correction

```cpp
inline void clear_correction(const Context &ctx, const std::string &serial = "");
```

Erases the correction stored for the attached camera with this serial ("" the first usable
one), without a pipeline, as a reset stores "no correction". Python: clear_correction(serial).

### camera_on_usb_port

```cpp
inline CameraInfo camera_on_usb_port(const Context &ctx, const std::string &usb_port, const std::string &camera_model_id);
```

The camera on the USB port usb_port as a camera of the catalog's model camera_model_id
("v_BC6C"), whatever its firmware calls it: no serial, no calibration; a source of it finds
the device on the port again at every open (depz_camera_on_usb_port). Python:
camera_on_usb_port(usb_port, camera_model).

### list_cameras

```cpp
inline std::vector<AttachedCamera> list_cameras(const Context &ctx);
```

The attached DEPZ cameras as the system lists them, none opened or read (no flash, no
web): name, serial, device, os_id, accessible (1, 0; -1: the system does not tell).
Whether the SDK can use one is scan_cameras's answer. Python: system_info(list_cameras=
True).cameras (AttachedCamera).

### camera_family_controls

```cpp
inline std::vector<Control> camera_family_controls(const std::string &camera_family);
```

A camera family's controls on this system, without a camera ("varius", "minima",
"clarity", "odin", "odin_mini"; another family has none): names, ranges, defaults
(has_value 0). Python: camera_family_controls().

### camera_family_control_enum_values

```cpp
inline std::vector<depz_enum_member_t> camera_family_control_enum_values(const std::string &camera_family, const std::string &name);
```

The members of one enum control of a camera family (Python: the Control's enum_values);
a control the family has not: the C call's DepzError.

### camera_family_modes

```cpp
inline std::vector<CaptureMode> camera_family_modes(const std::string &camera_family);
```

A camera family's offered capture modes, without a camera; another family has none.
Python: camera_family_modes().

### camera_family_mode

```cpp
inline CaptureMode camera_family_mode(const std::string &camera_family, const std::string &slug);
```

A camera family's mode by its slug: an offered one; one the firmware advertises that the
SDK does not offer: DepzError(MODE_NOT_OFFERED) (the reference's message and details); a
slug or a family there is none of: DepzError(NOT_FOUND). Python: CameraSpec.get_mode.

### UvcFrameTime

```cpp
struct UvcFrameTime {
  int64_t sequence = 0;  /* the driver's buffer sequence (counts frames, gaps = lost) */
  int64_t buffer_ns = 0;  /* the driver's buffer timestamp (host clock) */
  int64_t headers = 0;  /* payload headers recorded for the frame */
  bool complete = false;  /* false: the metadata buffer overflowed (the EOF is missing) */
  std::optional<int64_t> pts;  /* the PTS the frame's data carries */
  std::optional<int64_t> first_data_stc;  /* STC of the first header carrying pts after another PTS */
  std::optional<int64_t> eof_stc;  /* STC of the header with the EOF flag */
  std::optional<int64_t> sync_stc;  /* STC of the least late header (the clock sync's sample) */
  std::optional<int64_t> sync_host_ns;  /* host time of that header */
};
```

What the UVC payload headers of one frame say about its time: raw camera clock values
(ticks, u32) and host times (ns); a value the frame does not carry (-1 in the C record):
std::nullopt. Python: timing.uvc_meta.UvcFrameTime (RawFrame.device_time).

### CameraFrameRecord

```cpp
struct CameraFrameRecord {
  int64_t frame = 0;  /* the stream's frame it belongs to (the driver's sequence) */
  int64_t counter = 0;  /* the camera's frame counter (unwrapped) */
  int64_t exposure_lines = 0;
  int64_t frame_length_lines = 0;  /* VTS */
};
```

What a camera recorded itself about one frame of its sensor (contracts/frame-info: a DEPZ
Odin with the firmware feature frame-info; contracts/frame-block: a Varius writes it into its
pictures): the exposure and the frame length in sensor lines. Python: CameraFrameRecord (RawFrame.frame_record).

### PointTime

```cpp
struct PointTime {
  static constexpr int64_t NO_TIME_NS = INT64_MIN;  /* What the times of a point without one hold (valid is false). */
  int64_t start_ns = NO_TIME_NS;  /* start of the point's exposure */
  int64_t middle_ns = NO_TIME_NS;  /* its middle: the one to use for a moving camera */
  int64_t end_ns = NO_TIME_NS;  /* its end, the readout of its row */
  bool valid = false;
  int64_t uncertainty_ns = 0;  /* How far middle_ns may be off: mostly common to all points of a frame. */
};
```

When a point of a picture was exposed (Frame::point_time_ns), on the host clock of the frame's
timing. Python: PointTime.

### PointTimes

```cpp
struct PointTimes {
  std::vector<int64_t> start_ns, middle_ns, end_ns;
  int64_t uncertainty_ns = 0;
};
```

The same for many points: one entry each; a point without a time holds PointTime::NO_TIME_NS.

#### PointTimes.size

```cpp
size_t size() const noexcept;
```

#### PointTimes.valid

```cpp
bool valid(size_t i) const;
```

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

#### Frame.calibration

```cpp
std::optional<Calibration> calibration() const;
```

The calibration the frame was rectified with, a snapshot (depz_frame_calibration);
std::nullopt for a frame not rectified (a source without a calibration). Python:
FramePacket.calibration.

#### Frame.timing

```cpp
FrameTiming timing() const;
```

#### Frame.point_time_ns

```cpp
PointTime point_time_ns(double x, double y, depz_picture picture, depz_eye eye = DEPZ_EYE_DEFAULT) const;
```

When the point (x, y) of a picture of this frame was exposed (depz_frame_point_time): the
picture is always said (depz_picture), DEPZ_EYE_DEFAULT is the left eye. Python:
FramePacket.point_time_ns.

```cpp
PointTimes point_time_ns(const std::vector<double> &x, const std::vector<double> &y, depz_picture picture, depz_eye eye = DEPZ_EYE_DEFAULT) const;
```

Many points at once: x and y of one length (else DepzError(INVALID_ARGUMENT)).

#### Frame.point_time_offsets_ns

```cpp
depz_image_t point_time_offsets_ns(depz_picture picture, depz_eye eye = DEPZ_EYE_DEFAULT) const;
```

The start of every pixel's exposure as float32 ns after timing().exposure_start_ns, NaN: no
time (depz_frame_point_time_offsets); valid while this frame (or a copy) lives. Python:
FramePacket.point_time_offsets_ns.

#### Frame.device_time

```cpp
std::optional<UvcFrameTime> device_time() const;
```

A grabbed (or fanned-out) frame's raw camera-clock record its timing was made from (the
frame's UVC payload headers summed up: Linux, a live camera with its metadata node, or a
recording of one); std::nullopt when the system gave none. Python: RawFrame.device_time.

#### Frame.frame_record

```cpp
std::optional<CameraFrameRecord> frame_record() const;
```

A grabbed (or fanned-out) frame's record by the camera its exposure was taken from (a
DEPZ Odin with frame records, a Varius that writes them into its pictures, live or recorded);
std::nullopt when the exposure came from the controls. Python: RawFrame.frame_record.

#### Frame.has_image

```cpp
bool has_image(depz_image_kind kind) const noexcept;
```

A grabbed frame's picture is decoded by the first question for it (depz_frame_image): false,
and image() DepzError(UNAVAILABLE), for a damaged frame.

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

#### Frame.payload

```cpp
void payload(const void *&data, size_t &size) const;
```

A grabbed (or fanned-out) frame's bytes as the camera sent them (MJPEG or YUYV, by the
mode's fourcc); valid while this frame (or a copy) lives. A frame without them (a
pipeline's, a decoded one): DepzError(UNAVAILABLE). Python: RawFrame.payload.

### decode_bgr

```cpp
inline Frame decode_bgr(const void *data, size_t size, const std::string &fourcc, int32_t width, int32_t height, std::array<int32_t, 2> eye_rotations_deg = {0, 0}, bool eyes_swapped = false, bool is_stereo = false);
```

A camera's bytes decoded as the SDK decodes a grabbed frame, for a program's own source:
"YUYV" (width x height its size), else MJPEG (its own size); each eye then put upright:
eye_rotations_deg (left, right: 0, 90, -90), eyes_swapped (the left eye is the right half),
is_stereo (both eyes side by side; else the left half's sensor). The frame
holds the picture as its DEPZ_IMAGE_RAW (BGR8), nothing else. Bytes that do not decode (a
dropped frame; Python None): an empty Frame. Python: FrameSource.decode_to_bgr's default.

### GrayImage

```cpp
struct GrayImage {
  int32_t width = 0, height = 0;
  std::vector<uint8_t> pixels;
};
```

A grayscale picture (rows packed: width bytes each). Python: decode_to_gray's array.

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

The camera's bytes at once; the picture is decoded when first asked for (Frame::image).

#### Source.close

```cpp
void close();
```

#### Source.info

```cpp
SourceInfo info() const;
```

#### Source.frame_records_active

```cpp
bool frame_records_active() const;
```

Whether a live camera's own frame records give its frames' exposure (a DEPZ Odin with frame
records; a Varius that writes them into its pictures. Python: CameraSource.frame_records_active); false for any other source.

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

#### Source.camera_control_enum_values

```cpp
std::vector<depz_enum_member_t> camera_control_enum_values(const std::string &name) const;
```

The members of one of its enum controls (Python: the Control's enum_values).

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

#### Source.stats

```cpp
SourceStats stats() const;
```

The source's counters now (all zero for a recording, a program's own source, a camera
never opened). Python: FrameSource.stats().

#### Source.get_pump_stats

```cpp
std::pair<int64_t, int64_t> get_pump_stats();
```

(frames grabbed, frames dropped) by the source's own capture thread since the last call;
both reset on read. A source without one: (1, 0) per call. Python: get_pump_stats().

#### Source.t0_monotonic_ns

```cpp
std::optional<int64_t> t0_monotonic_ns() const;
```

The anchors of pts_us = 0: on SourceInfo's clock_domain, and UTC (Unix epoch); none:
not known (yet). Python: FrameSource.t0_monotonic_ns, t0_utc_ns.

#### Source.t0_utc_ns

```cpp
std::optional<int64_t> t0_utc_ns() const;
```

#### Source.add_fanout

```cpp
bool add_fanout(depz_source_fanout_fn fn, void *user);
```

fn(user, frame) for every frame the source reads, on its capture thread, at the full
rate, before drop-to-latest (the frame borrowed for the call: Frame::borrow to keep it;
payload, info and timing work on it). It must be cheap. True when the source will really
call it (it has a pump: a camera, a realtime recording); registered either way. Python:
FrameSource.add_fanout.

#### Source.remove_fanout

```cpp
void remove_fanout(depz_source_fanout_fn fn, void *user);
```

One registration of (fn, user) away; when it returns fn is not running for it and will
not be called again. Python: FrameSource.remove_fanout.

#### Source.decode_to_bgr

```cpp
Frame decode_to_bgr(const void *data, size_t size) const;
```

A frame's bytes as this source gave them (Frame::payload) decoded with the source's own
geometry (fourcc, capture size, eye rotation; a camera's scaled to its output eye size):
a frame holding only DEPZ_IMAGE_RAW, BGR8. Bytes that do not decode, a program's own
source: an empty Frame (Python None). Python: FrameSource.decode_to_bgr.

#### Source.decode_to_gray

```cpp
std::optional<GrayImage> decode_to_gray(const void *data, size_t size, int32_t reduce = 1) const;
```

Grayscale of the whole frame at the capture size divided by reduce (1, 2, 4 or 8), then
turned; none when the bytes do not decode (Python None). Python: FrameSource.decode_to_gray.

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

### ControlValue

```cpp
class ControlValue {
  // (no public data members)
};
```

One value of ControlSet::set_many: a number, a bool or an enum's word.

#### ControlValue.ControlValue

```cpp
ControlValue(double v);
```

A number; NaN and the infinities are no JSON: DepzError(INVALID_ARGUMENT).

```cpp
ControlValue(float v);
```

```cpp
ControlValue(int v);
```

An integer: every standard type its own overload (int64_t is long or long long; a smaller
type is promoted to int), so no call is ambiguous.

```cpp
ControlValue(long v);
```

```cpp
ControlValue(long long v);
```

```cpp
ControlValue(unsigned v);
```

```cpp
ControlValue(unsigned long v);
```

```cpp
ControlValue(unsigned long long v);
```

```cpp
ControlValue(bool v);
```

```cpp
ControlValue(const char *v);
```

```cpp
ControlValue(const std::string &v);
```

#### ControlValue.json

```cpp
const std::string &json() const noexcept;
```

The value as JSON.

### EXPOSURE_LOW_NOISE

```cpp
inline const std::vector<std::pair<std::string, ControlValue>> EXPOSURE_LOW_NOISE = { {"auto_exposure", 3}, {"exposure_min_ms", 0}, {"exposure_max_ms", 0}, {"gain_min", 0}, {"gain_max", 95}, {"exposure_priority", 0}};
```

The three ready sets of the SDK's automatic exposure, for a camera's controls:
pipeline.controls(DEPZ_SCOPE_CAMERA).set_many(EXPOSURE_LOW_BLUR). They only set these values:
change any of them afterwards. The limits exist where the SDK runs the automatic (their rows are
in the camera's controls then); elsewhere set_many returns their names as not applied.
EXPOSURE_LOW_NOISE, the defaults: exposure first, as long as the frame allows, then gain.
EXPOSURE_LOW_BLUR, for motion (SLAM, robots, a camera in the hand): gain first, and no exposure
longer than one half period of the mains.
EXPOSURE_LOW_LIGHT, for dark rooms and a camera that stands still: as EXPOSURE_LOW_NOISE, with the
longest exposure the camera has, longer than a frame: in the dark fewer frames per second.
Python: the constants of the same names.

### EXPOSURE_LOW_BLUR

```cpp
inline const std::vector<std::pair<std::string, ControlValue>> EXPOSURE_LOW_BLUR = { {"auto_exposure", 3}, {"exposure_min_ms", 0}, {"exposure_max_ms", 10}, {"gain_min", 0}, {"gain_max", 95}, {"exposure_priority", 1}};
```

See [`EXPOSURE_LOW_NOISE`](#exposure_low_noise).

### EXPOSURE_LOW_LIGHT

```cpp
inline const std::vector<std::pair<std::string, ControlValue>> EXPOSURE_LOW_LIGHT = { {"auto_exposure", 3}, {"exposure_min_ms", 0}, {"exposure_max_ms", 80}, {"gain_min", 0}, {"gain_max", 95}, {"exposure_priority", 0}};
```

See [`EXPOSURE_LOW_NOISE`](#exposure_low_noise).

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

#### ControlSet.set_many

```cpp
std::vector<std::string> set_many(const std::vector<std::pair<std::string, ControlValue>> &values);
```

Several controls in one step (Python: set_many; depz_controls_set_many_json), in the order
given: a number, a bool or an enum's word each. The model's, the view's and a filter's are
applied in one step of a running pipeline (no frame shows some of them only); the camera's in
the camera's order, automatic switches first. The names not applied (unknown, refused, a bad
value); empty when all were. One call: an action, not a getter.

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

Reset correction: back to the camera's base calibration, in force at once, and "no correction"
stored in the camera (and its web copy when that is on) in every mode, whatever persist says; the
mode stays. A recording: DEPZ_E_UNAVAILABLE, details {"source": "recording"}.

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

#### Recalibration.samples

```cpp
std::vector<RecalibrationSample> samples(double since_s = 0.0) const;
```

This run's measurements at or after since_s (wall clock), oldest first (the last 1200).
Python: Recalibration.samples(since).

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
void start(depz_progress_event_fn progress = nullptr, void *user = nullptr);
```

#### Pipeline.next

```cpp
Frame next(int32_t timeout_ms);
```

The next frame; nothing within timeout_ms: DepzError(ErrorCode::TIMEOUT); the end of a
finite source: DepzError(ErrorCode::END_OF_STREAM); a live source the pipeline has given
up on (no frames, also after it reopened it) with timeout_ms -1:
DepzError(ErrorCode::NO_FRAMES).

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

#### Pipeline.filters

```cpp
std::vector<FilterInfo> filters();
```

The depth stage's filter chain, in its order (Python: PipelineInfo.filters).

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

#### Pipeline.set_region

```cpp
void set_region(const InferenceRoi &roi);
```

The depth stage's region (fractions of the rectified frame, frame_width the whole
frame's width at the model's scale), applied by a running pipeline between frames; a
stopped one keeps it for start. A region that is not one of the frame or does not fit the
model input: DepzError(INVALID_ARGUMENT), the region in force stays. std::nullopt: the
whole frame again. Python: DepthStage.set_region(roi or None).

```cpp
void set_region(std::nullopt_t);
```

## Inference: depz/inference.h

### RunningEngineInfo

```cpp
using RunningEngineInfo = depz_running_engine_info_t;
```

What a model's engine really runs as (precision, TensorRT layers and level, runs in
flight). Python: RunningEngineInfo.

### EngineOptions

```cpp
using EngineOptions = depz_engine_options_t;
```

The engine options of a model (cpus, num_threads, max_concurrent_runs and the engine's own
items: depz_engine_options_t). Python: build_inference(..., engine_options={...}).

### InferenceSettings

```cpp
using InferenceSettings = depz_inference_config_t;
```

The inference settings of a context (depz_inference_config_t). Python: InferenceSettings.

### engine_options

```cpp
inline EngineOptions engine_options();
```

EngineOptions with every default (zero-filled, struct_size set).

### inference_settings

```cpp
inline InferenceSettings inference_settings();
```

InferenceSettings with every default (depz_inference_config_init).

### configure_inference

```cpp
inline void configure_inference(const Context &ctx, const InferenceSettings *cfg = nullptr);
```

Puts a context's inference settings (copied; nullptr: the defaults); the models created
from then on use them. Python: configure_inference().

### Inference

```cpp
class Inference : public detail::Handle<depz_inference, depz_inference_release> {
  // (no public data members)
};
```

#### Inference.create

```cpp
static Inference create(const Context &ctx, const char *slug, const char *variant, const char *engine = nullptr, int32_t in_w = 0, int32_t in_h = 0, depz_progress_event_fn progress = nullptr, void *user = nullptr);
```

```cpp
static Inference create(const Context &ctx, const char *slug, const char *variant, const char *engine, int32_t in_w, int32_t in_h, const EngineOptions &options, depz_progress_event_fn progress = nullptr, void *user = nullptr);
```

The same with the engine's options (engine_options(); a wrong one: DepzError
INVALID_ARGUMENT naming it, before anything is loaded).

#### Inference.info

```cpp
depz_inference_info_t info() const;
```

#### Inference.engine_info

```cpp
std::optional<RunningEngineInfo> engine_info() const;
```

What its engine runs as; none for a model without an engine (a classical matcher, an
own model that reports none). Python: InferenceBase.engine_info().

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

#### Inference.control_get

```cpp
depz_control_t control_get(const char *name) const;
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

```cpp
static EngineSession open(const char *engine, const char *model_path, const char *options_json);
```

The same with the engine's options, a JSON object ({"num_threads": 2}; nullptr: none).

#### EngineSession.engine_info

```cpp
RunningEngineInfo engine_info() const;
```

What the session runs as. Python: InferenceEngine.engine_info().

#### EngineSession.parallel_runs

```cpp
int32_t parallel_runs() const;
```

The runs worth making at once (the engine's slots), at least 1.

#### EngineSession.bind

```cpp
void bind(int32_t slot, const std::vector<depz_tensor_t> &inputs, std::vector<depz_tensor_t> &outputs);
```

Binds the caller's tensors to a slot (0 .. parallel_runs() - 1) once; their data stays
the caller's and must outlive the binding (a later bind replaces it).

#### EngineSession.run_bound

```cpp
void run_bound(int32_t slot);
```

Runs a bound slot: no allocation in the library; thread-safe across slots.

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
  std::string licence;  /* the weights' licence: "MIT", "non-commercial"; "": none (Python: None) */
  std::string licence_url;  /* where the licence is written; "": none (Python: None) */
  std::string default_for;  /* "stereo" / "mono": the recommended model for a source with two eyes / one eye; "": not a recommended one (Python: None) */
  std::string default_variant;  /* with default_for: the recommended variant; "": none */
  std::string depth_output = "metric";  /* what its depth is: "metric" (metres; a stereo model, Metric3D) or "relative_inverse" (an affine function of the inverse depth: Depth Anything); "": a kind this header does not know */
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
whether Inference::create for a model, an engine and a size (0, 0: the variant's) starts from
the cache, without the network. Engine nullptr: the files of any engine the default rule would
try are enough (one whose file cannot be had gives way). Python: is_model_cached().

### download_model

```cpp
inline std::vector<std::string> download_model(const Context &ctx, const char *slug, const char *variant, const char *engine = nullptr, int32_t in_w = 0, int32_t in_h = 0, depz_progress_event_fn progress = nullptr, void *user = nullptr);
```

Offline preparation: downloads (and checks) those files; blocks. progress (nullptr:
the context's): DEPZ_PROGRESS_STEP_DOWNLOAD, a nonzero return cancels (ErrorCode::ABORTED). Returns the files' absolute paths
under the cache root, the entry point first (none for a classical matcher;
depz_model_files). Python: download_model().

### describe_engines

```cpp
inline std::vector<EngineInfo> describe_engines(const Context &ctx);
```

Every engine the SDK knows, in the manifest's order, and whether this host runs it: a
snapshot. Python: describe_engines().

### add_engine_search_path

```cpp
inline void add_engine_search_path(const std::string &dir);
```

One more directory where the SDK's engines look for their runtimes (searched first, in the
order added; the process's).

### probe_engine

```cpp
inline EngineInfo probe_engine(const char *slug);
```

Whether an engine runs here: loads its runtime and checks the device and driver (cached per
process); usable 0 or 1. describe_engines only looks at files.

### EngineCacheStatus

```cpp
using EngineCacheStatus = depz_engine_cache_status_t;
```

What the engine caches hold for one model variant (TensorRT plans, their bytes, the newest
one's optimization level; -1: no plan). An unknown family or variant: DepzError(NOT_FOUND).
Python: engine_cache_status().

### engine_cache_status

```cpp
inline EngineCacheStatus engine_cache_status(const Context &ctx, const char *family, const char *variant);
```

See [`EngineCacheStatus`](#enginecachestatus).

### clear_engine_caches

```cpp
inline std::vector<std::string> clear_engine_caches(const Context &ctx, const char *kinds = nullptr, const char *family = nullptr, const char *variant = nullptr);
```

Deletes engine caches under the context's cache root; downloaded models are kept. kinds:
comma-separated engine kinds ("openvino", "onnx", "tensorrt", "mnn", "coreml",
"migraphx"), nullptr: all; family and variant (both or neither): only that variant's
TensorRT plans. Returns what was deleted. Call it with no engine running. Python:
clear_engine_caches(). The C call clears BEFORE it writes the list, so the wrapper makes one
call with room for 1 MiB of paths; a longer list throws DepzError(INVALID_ARGUMENT) with the
caches ALREADY CLEARED (details {"cleared": true, "needed": &lt;bytes>}): the list is lost, the
clearing is not.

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
SDK never applies it): has_default 0 when there is none. mono true: the model for a depth
source of one eye (a mono camera, or a monocular model on one eye of a stereo camera),
whatever the engine: the catalog's default_for "mono" (depz_model_default_mono). Python:
default_model(engine_slug, mono=).

### model_default

```cpp
inline ModelDefault model_default(const Context &ctx, const char *engine, bool mono = false);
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

### PrepareOptions

```cpp
using PrepareOptions = depz_prepare_options_t;
```

What to prepare (depz_prepare_options_t) and what was (depz_prepared_t).

### PreparedModel

```cpp
using PreparedModel = depz_prepared_t;
```

See [`PrepareOptions`](#prepareoptions).

### prepare_options

```cpp
inline PrepareOptions prepare_options();
```

See [`PrepareOptions`](#prepareoptions).

### prepare_model

```cpp
inline PreparedModel prepare_model(const Context &ctx, const PrepareOptions *options = nullptr, depz_progress_event_fn progress = nullptr, void *user = nullptr);
```

Does now what the first start with a model would do: a missing engine pack, the model's download,
its preparation on the engine; blocks, up to minutes (depz_prepare_model). options nullptr: what is
recommended on this computer. A nonzero return of progress cancels (ErrorCode::ABORTED).

### CheckItem

```cpp
struct CheckItem {
  depz_check_status status = DEPZ_CHECK_OK;
  std::string id, code, message, fix;
};
```

One line of the self-check: status is DEPZ_CHECK_OK, \_INFO, \_WARN or \_FAIL.

### CheckReport

```cpp
class CheckReport : public detail::Handle<depz_check_report, depz_check_report_release> {
  // (no public data members)
};
```

The self-check's report.

#### CheckReport.items

```cpp
std::vector<CheckItem> items() const;
```

#### CheckReport.ok

```cpp
bool ok() const;
```

No item failed.

#### CheckReport.json

```cpp
std::string json() const;
```

The whole report as JSON (depz.check/1).

### check_computer

```cpp
inline CheckReport check_computer(const Context &ctx, const std::string &expect_engine = "", bool camera_scan = true);
```

Looks at this computer: what is installed for the SDK, what is missing and what repairs it; changes
nothing (depz_check). expect_engine "": any. camera_scan false: the cameras are listed only.

## Depth: depz/depth.h

### ScalePoint

```cpp
struct ScalePoint {
  double x = 0, y = 0, distance_m = 0;
};
```

A point of known distance for DepthStage::fit_depth_scale: x, y pixels of the last result's
depth map (the canvas's valid region; a point is in the pixel floor(x + 0.5),
floor(y + 0.5)), distance_m the true distance there, metres (> 0). Python: one
(x, y, distance_m) of fit_depth_scale's points. (The C depz_scale_point_t with its
struct_size set by the wrapper.)

### DepthScale

```cpp
using DepthScale = depz_depth_scale_t;
```

A monocular model's depth_scale and depth_offset (its controls of the scope inference) as a
fit or a reset set them. Python: fit_depth_scale's {"depth_scale": s, "depth_offset": o}.

### DepthStage

```cpp
class DepthStage : public StageHandle {
  // (no public data members)
};
```

The SDK's depth stage on an inference (a StageHandle for Pipeline::create). Python:
DepthStage. What its depth is now (Python: DepthStage.depth_scale_kind): the pipeline's
Pipeline::info().depth_scale_kind, DEPZ_DEPTH_SCALE_METRIC / \_RELATIVE / \_USER_SCALED.
A handle that is not a depth stage (made from another stage): every call
DepzError(INVALID_ARGUMENT).

#### DepthStage.DepthStage

```cpp
explicit DepthStage(depz_stage *s) noexcept;
```

#### DepthStage.fit_depth_scale

```cpp
DepthScale fit_depth_scale(const std::vector<ScalePoint> &points);
```

Makes a monocular model's depth metres from known distances on the stage's last result
(Python: fit_depth_scale): a relative model (ModelInfo::depth_output "relative_inverse")
gets depth_scale and depth_offset by least squares in inverse depth (2 points or more at
different depths), a metric one a trim of depth_scale (1 point or more; the offset back
to 0). Applied between frames like any control of the scope inference;
PipelineInfo::depth_scale_kind becomes DEPZ_DEPTH_SCALE_USER_SCALED. Returns the values
set. Refused, nothing changed: DepzError(INVALID_ARGUMENT) with details' reason
stereo_model, too_few_points, invalid_point, point_outside, no_depth_at_point or
fit_out_of_range; INVALID_STATE before the stage's first result; UNAVAILABLE for a model
without the two controls (a program's own model).

#### DepthStage.reset_depth_scale

```cpp
DepthScale reset_depth_scale();
```

depth_scale / depth_offset back to their defaults (depth_scale_kind back to metric /
relative); returns them. A stereo model: DepzError(INVALID_ARGUMENT), reason stereo_model.
Python: reset_depth_scale.

### make_depth_stage

```cpp
inline DepthStage make_depth_stage(const Inference &inf);
```

### RegionQuery

```cpp
using RegionQuery = depz_region_query_t;
```

What plan_region plans (model, variant, engine, the eye's size, the rectangle, the full
frame's input, the lens model) and its plan (status, the region, the model input). Start
from region_query(). Python: plan_region's arguments, RegionPlan.

### RegionPlan

```cpp
using RegionPlan = depz_region_plan_t;
```

See [`RegionQuery`](#regionquery).

### region_query

```cpp
inline RegionQuery region_query();
```

See [`RegionQuery`](#regionquery).

### plan_region

```cpp
inline RegionPlan plan_region(const Context &ctx, const RegionQuery &q);
```

The model input and the region that run a model on a rectangle of the frame, or on the
whole frame. Pure: no download, no pipeline. A refusal is a status (DEPZ_REGION\_\*), never
an error; an unknown model or variant: DepzError(NOT_FOUND); a bad size or rectangle:
DepzError(INVALID_ARGUMENT). Python: plan_region().

### FilterContext

```cpp
using FilterContext = depz_filter_context_t;
```

What a filter's maps are: the columns the model saw left of the map's first column, the
range of disparities it can give (ceiling NaN: none). Python: FilterContext.

### Filter

```cpp
class Filter : public detail::Handle<depz_filter, depz_filter_release> {
  // (no public data members)
};
```

One of the standard depth filters, standalone ("reliability", "speckle", "zclip", "edge",
"temporal_ema", "bbox", "stat_outlier"; filter_slugs()), its controls at their defaults
(enabled false). Works on the map of its domain, in place. One thread at a time. The
filters of a pipeline's depth stage are other objects: Pipeline::controls(DEPZ_SCOPE_FILTER,
slug). Python: Filter.

#### Filter.create

```cpp
static Filter create(const Context &ctx, const std::string &slug);
```

Another slug: DepzError(NOT_FOUND).

#### Filter.info

```cpp
std::string info() const;
```

{"slug", "label", "operates_on", "controls": [...]} as JSON. Python: the filter's SLUG,
LABEL, OPERATES_ON (FilterInfo) and its controls.

#### Filter.domain

```cpp
depz_filter_domain domain() const;
```

DEPZ_FILTER_DISPARITY, \_DEPTH or \_POINT_CLOUD: the map apply takes.

#### Filter.set_context

```cpp
void set_context(const FilterContext &context);
```

#### Filter.apply

```cpp
void apply(float *data, int32_t width, int32_t height, int64_t stride_bytes);
```

height rows of width values (the point cloud: width points of 3 floats), stride_bytes
apart, in place; a disabled filter leaves them.

#### Filter.reset

```cpp
void reset();
```

Forgets what it keeps between frames.

#### Filter.controls

```cpp
std::vector<Control> controls() const;
```

#### Filter.control_get

```cpp
Control control_get(const std::string &name) const;
```

#### Filter.control_set

```cpp
void control_set(const std::string &name, double value);
```

Coerced as a depth stage's filter's (clamped, snapped): control_get gives the value stored.

### filter_slugs

```cpp
inline std::vector<std::string> filter_slugs();
```

The slugs of the standard filter chain, in its order.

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

#### Stage.requested_canvas

```cpp
virtual bool requested_canvas(depz_canvas_request_t &);
```

The canvas it needs: fills request and returns true; false: no wish. Before prepare, in the
pipeline's start, and after each change of the stage's controls.

#### Stage.warmup

```cpp
virtual void warmup();
```

Once, in the pipeline's start, while the source opens (on another thread).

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

#### Stage.control_members

```cpp
virtual std::vector<depz_enum_member_t> control_members(const std::string &) const;
```

The members of its enum control name.

#### Stage.set_control

```cpp
virtual void set_control(const std::string &name, double);
```

#### Stage.set_control_text

```cpp
virtual void set_control_text(const std::string &name, const std::string &);
```

An enum control of words.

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

#### Model.depth_output

```cpp
virtual depz_depth_output depth_output() const;
```

With outputs_depth: metres, or DEPZ_DEPTH_OUTPUT_RELATIVE_INVERSE (an affine function of the
inverse depth). A slug of the catalog takes the catalog's.

#### Model.metric_needs_intrinsics

```cpp
virtual bool metric_needs_intrinsics() const;
```

Its depth is metres only with the canvas's focal length (set_intrinsics).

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

#### Model.engine_info

```cpp
virtual void engine_info(depz_running_engine_info_t &);
```

The engine it runs on (Python: engine_info): set has_engine and the rest; left as it comes:
none.

#### Model.controls

```cpp
virtual std::vector<depz_control_t> controls();
```

Its controls with their values now (the depth stage's DEPZ_SCOPE_INFERENCE; a monocular
model's depth_scale / depth_offset are what the depth stage's fit sets). Declared once, at
make_inference; inference.h has the rules.

#### Model.control_members

```cpp
virtual std::vector<depz_enum_member_t> control_members(const std::string &);
```

An enum control's members (enum_count of them).

#### Model.set_control

```cpp
virtual void set_control(const std::string &name, double);
```

#### Model.set_control_text

```cpp
virtual void set_control_text(const std::string &name, const std::string &);
```

An enum control of words.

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

#### Model.complete_with_scale

```cpp
virtual void complete_with_scale(Run &run, float *out, int32_t out_stride_bytes, double &, double &);
```

complete, for a model that applies its depth_scale / depth_offset there and not as they
were at the submit: also sets the two values this map was made with.

#### Model.cancel

```cpp
virtual void cancel(Run &) noexcept;
```

The run's frame was dropped, or its wait failed: no complete follows.

### make_inference

```cpp
inline Inference make_inference(const Context &ctx, std::unique_ptr<Model> impl);
```
