// SPDX-License-Identifier: Apache-2.0
//
// The closed entry points: where the open libraries call the closed part
// (depz-camera-sdk-native-private, docs/architecture/boundary.md). Each module
// has a table of hooks, one per closed C function, with that function's
// signature. The closed part's static library fills the table
// (depz_private_install_<module>); a build without it has no table, and each
// closed function returns DEPZ_E_UNAVAILABLE. A hook left NULL is unavailable
// too.
//
// The list is also the open-only test's (tests/abi_tests.cpp): every closed
// entry point is unavailable there.
#pragma once

#include <depz/depth.h>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "common/abi.hpp"
#include "common/controls.hpp"

namespace depz::platform {
class CameraControls;  // platform/camera_controls.hpp
}
namespace depz::timing {
struct TimingModel;  // timing/exposure_model.hpp
}
namespace depz::sources {
struct FrameRecords;  // sources/frame_records.hpp
struct ExposureSettings;  // sources/exposure_control.hpp, the next two too
struct ExposureControl;
struct ExposureOpen;
struct ObservedWrites;       // sources/observed_writes.hpp
struct CommandClockSource;  // sources/command_clock.hpp
struct WhiteBalanceLock;     // sources/white_balance.hpp
}

namespace depz::closed {

// A pipeline's recalibration (closed: its controller and thread). The pipeline
// creates it with itself (recal_session; none: unavailable), prepares it once the
// source is open and before the canvas is built (the stored correction goes straight
// into the calibration, so the canvas is built once, on it), starts it once the
// stages are prepared, offers it every frame the source gives (from the worker: never
// blocks) and stops it after the worker ended and before the source closes; it stays
// for the status until the pipeline goes.
struct RecalSession {
  virtual ~RecalSession() = default;
  // Python: Recalibration._prepare (Pipeline._open_and_spawn, between the source's open
  // and the first geometry). Throws nothing; start() prepares when this did not run.
  virtual void prepare() = 0;
  virtual void start() = 0;
  virtual void offer(const depz_frame &f) = 0;
  virtual void stop() = 0;
  // What the camera holds as last read or written: {pitch, roll, yaw, ty}; none when
  // nothing was read (a recording's stored_correction; Python: Recalibration._stored).
  virtual std::optional<std::array<double, 4>> stored_correction() const = 0;
  // A recording's recalibration track now (Python: DepthPipeline._recalibration_record):
  // the settings in force (RecalibrationConfig.to_dict) and the state of the last
  // measurement with px_basis, the canvas size [w, h], each a JSON object; none when
  // recalibration is unavailable (a mono camera). Any thread.
  virtual std::optional<std::pair<std::string, std::string>> recording_record() const = 0;
  // After every build of the canvas (the reference's _publish_model_geometry): the focal
  // length of the depth model's input, pixels (the canvas projection's fx; not called on a
  // wide-angle calibration's view window). Recalibration reports in its pixels.
  virtual void set_model_geometry(double focal_px) = 0;
  // Recalibration is on (available, its mode not off): it owns the stereo geometry, so a
  // replay's calibration packet is adopted without its cameras block (the reference's
  // _sync_calibration_to_source). Any thread.
  virtual bool owns_geometry() const = 0;
};

// Whether a stereo pipeline's two eyes see anything in common (closed: its measure and
// thread). When it wants one (once a second), the worker offers it the frame a stereo depth
// stage runs on, while the canvas views are there: it copies them, grey, and looks on a
// thread of its own. It has nothing but that copy: depth, calibration and
// recalibration do not know of it.
struct EyesWatch {
  virtual ~EyesWatch() = default;
  virtual bool wants() const noexcept = 0;  // the worker's thread, as offer
  // The pictures are the canvas views (BGR), valid during the call only; reach: the model's disparity
  // ceiling, canvas pixels (0: none, half the width); shift: the disparity offset.
  virtual void offer(const depz_frame &f, const depz_stage_geometry_t &g, double reach_px, int32_t shift_px) noexcept = 0;
  // The eyes as of the last looks: DEPZ_EYES_VIEW_*; unknown when they are old. Any thread.
  virtual depz_eyes_view view() const noexcept = 0;
  virtual int64_t looks() const noexcept = 0;  // how many pairs it has looked at. Any thread; the tests' clock
  virtual void stop() noexcept = 0;  // its thread ends; the pipeline's worker has ended
};

// What the closed part read a camera's base calibration as (its calibration
// storage's record): kept with the camera's calibration, opaque to the open part but
// for what CameraInfo shows of it (depz_camera_info; Python: CameraInfo.firmware,
// calibration_number, calibration_scheme, calibration_crc, calibration_source, each
// None when the record has none).
struct CameraRecord {
  virtual ~CameraRecord() = default;
  std::optional<int64_t> firmware, number, scheme;
  std::optional<std::string> crc, source;
  // The record's part of a recording's camera.json, a JSON object in this order:
  // firmware, calibration_number, calibration_scheme, calibration_crc,
  // calibration_source (each null when the record has none). Python: the
  // CameraInfo properties of the same names (to_dict).
  virtual std::string recording_fields_json() const = 0;
};

// libdepz: a camera's calibration storage (read as the open enumeration
// resolves a camera: src/base/cameras.cpp), calibration, recalibration.
struct BaseHooks {
  depz_status (*camera_calibration)(const depz_camera *, depz_calibration **);
  // A camera's stored correction without a pipeline (stored_correction.cpp; Python:
  // stored_correction, camera_calibration(corrected=True), clear_correction).
  depz_status (*camera_stored_correction)(const depz_camera *, int32_t *, double *);
  depz_status (*camera_corrected_calibration)(const depz_camera *, depz_calibration **);
  depz_status (*camera_clear_correction)(depz_camera *);
  // TESTS ONLY: the record of the stand-in camera's base calibration (its file's
  // "base_record", src/platform/stand_in_camera.hpp), as the closed part keeps one read
  // from a camera; throws std::invalid_argument for text that is not a JSON object.
  // No C function.
  std::shared_ptr<const CameraRecord> (*camera_record_of_json)(const std::string &json);
  RecalSession *(*recal_session)(depz_pipeline *);  // throws nothing; nullptr: none
  EyesWatch *(*eyes_watch)();  // throws nothing; nullptr: none. No C function
  depz_status (*recal_status)(depz_pipeline *, depz_recal_status_t *);
  depz_status (*recal_unverified_reason)(depz_pipeline *, uint32_t, char *, size_t);
  depz_status (*recal_configure)(depz_pipeline *, const depz_recal_config_t *);
  depz_status (*recal_trigger)(depz_pipeline *, int32_t, int32_t *);
  depz_status (*recal_reset)(depz_pipeline *, int32_t);
  depz_status (*recal_set_reference_distance)(depz_pipeline *, double, double, int32_t);
  depz_status (*recal_history_get)(depz_pipeline *, double, depz_recal_history **);
  depz_status (*recal_samples_get)(depz_pipeline *, double, depz_recal_samples **);
  // The calibration scope's controls (Python: the pipeline's Calibration, a ControlOwner):
  // their owner, which lives as long as the pipeline; nullptr: the pipeline has no
  // calibration. Called under the pipeline's ctlmu, and so are the owner's get and store.
  // No C function: depz_controls_* with DEPZ_SCOPE_CALIBRATION (base/control_scopes.cpp).
  ::depz::controls::Owner *(*calibration_controls)(depz_pipeline *);
  // The user's calibration and correction (Python: Pipeline.set_calibration /
  // apply_correction): the patch, the pipeline's state, recalibration's rebase.
  depz_status (*pipeline_set_calibration)(depz_pipeline *, const depz_calibration *);
  depz_status (*pipeline_apply_correction)(depz_pipeline *, double, double, double, double);
  // The frame records of the camera behind a video node (an Odin's ring, contracts/frame-info;
  // Python: the backend's open_frame_records): opened, probed and seeded before its stream
  // starts, or none (another camera, firmware or system). clock: the host clock of the head
  // reads. Throws nothing. NULL: none (an open-only build; not Linux). No C function.
  std::unique_ptr<::depz::sources::FrameRecords> (*frame_records)(const std::string &node,
                                                                  std::function<int64_t()> clock);
  // The SDK's automatic exposure (sources/exposure_control.hpp; Python: sources.exposure_driver,
  // timing.exposure_controls). NULL: the camera's own automatic runs, no limit rows. No C function.
  std::shared_ptr<::depz::sources::ExposureSettings> (*exposure_settings)();
  // sources::ObservedWrites::after_automatic of a family (none: null).
  const char *(*exposure_after_automatic)(const std::string &family);
  // At a camera's open: what a program that did not end normally left in it, put back.
  void (*exposure_repair)(::depz::platform::CameraControls &controls, const ::depz::sources::ObservedWrites &writes,
                          const std::string &serial, const std::string &cache_root,
                          const std::function<void(depz_log_level, const std::string &)> &log);
  // The driver, started unless the camera is in manual exposure; none where it is not offered.
  std::shared_ptr<::depz::sources::ExposureControl> (*exposure_open)(const ::depz::sources::ExposureOpen &open);
  // The rows of a family in a mode, without a camera: none where the automatic is not offered;
  // everywhere: of any family with data (what a recording has, whatever system reads it).
  std::vector<::depz::controls::ControlDef> (*exposure_family_rows)(const std::string &family,
                                                                    const ::depz::timing::TimingModel &model,
                                                                    int64_t period_ns, int64_t mains_filter,
                                                                    bool everywhere);
  // The camera's clock read by command beside the stream (Windows and macOS, asked for when
  // depz_config_t.camera_clock is on; Python: the backend's open_command_clock) of the camera on usb_port,
  // clock_hz its clock's rate, mode_period_ns the mode's nominal frame period: null without a port. gave_up: told once why the reading ended for good. NULL: none
  // (an open-only build; not these systems). No C function.
  std::unique_ptr<::depz::sources::CommandClockSource> (*command_clock)(
      const std::string &usb_port, int64_t clock_hz, int64_t mode_period_ns,
      std::function<void(const std::string &)> gave_up);
  // A locked white balance (sources/white_balance.hpp). unlock: the automatic on in a camera that is
  // locked, before its stream starts; whether it was. lock: in front of the handle of the stream that
  // started. NULL: a lock is written as it is asked. No C function.
  bool (*white_balance_unlock)(::depz::platform::CameraControls &controls);
  std::shared_ptr<::depz::sources::WhiteBalanceLock> (*white_balance_lock)(
      std::shared_ptr<::depz::platform::CameraControls> controls, int32_t settle_frames, bool locked, bool offered,
      std::function<void(depz_log_level, const std::string &)> log);
};

// libdepz_inference: the models of the catalog (their integration, the
// compatibility rule) and the engines' implementations.
struct InferenceHooks {
  depz_status (*model_support)(depz_context *, const char *, const char *, const char *, int32_t, int32_t,
                               depz_model_support_t *);
  depz_status (*inference_create)(depz_context *, const char *, const char *, const char *, int32_t, int32_t,
                                  depz_progress_event_fn, void *, depz_inference **);
  depz_status (*inference_create_with_options)(depz_context *, const char *, const char *, const char *, int32_t,
                                               int32_t, const depz_engine_options_t *, depz_progress_event_fn, void *,
                                               depz_inference **);
  // Which files a request runs is the model base's (closed); fetching them is the open
  // models/model_file.hpp.
  depz_status (*model_is_cached)(depz_context *, const char *, const char *, const char *, int32_t, int32_t,
                                 int32_t *);
  depz_status (*model_download)(depz_context *, const char *, const char *, const char *, int32_t, int32_t,
                                depz_progress_event_fn, void *);
  depz_status (*model_files)(depz_context *, const char *, const char *, const char *, int32_t, int32_t, char *,
                             size_t, size_t *);
  // The engine caches (engines/caches.py): the catalog's variants are the model base's.
  depz_status (*engine_cache_status)(depz_context *, const char *, const char *, depz_engine_cache_status_t *);
  depz_status (*engine_caches_clear)(depz_context *, const char *, const char *, const char *, char *, size_t,
                                     size_t *);
  // engines.model_policy.default_model on this host (its processor and board).
  depz_status (*model_default)(depz_context *, const char *, depz_model_default_t *);
  // factory.input_size_support(slug, engine) on this host: the JSON text.
  depz_status (*model_input_sizes)(depz_context *, const char *, const char *, depz_input_sizes_t *);
};

// libdepz_depth: the region (preprocessing) and depth from disparity
// (postprocessing).
struct DepthHooks {
  depz_status (*pipeline_set_roi)(depz_pipeline *, const depz_roi_t *);
  depz_status (*pipeline_clear_roi)(depz_pipeline *);
  depz_status (*pipeline_disparity_to_depth)(depz_pipeline *, const depz_image_t *, float *, int32_t);
  depz_status (*plan_region)(depz_context *, const depz_region_query_t *, depz_region_plan_t *);
};

// The module's table; nullptr when the build has no closed part.
const BaseHooks *base_hooks() noexcept;
const InferenceHooks *inference_hooks() noexcept;
const DepthHooks *depth_hooks() noexcept;

}  // namespace depz::closed

// Filled by the closed part (C++ linkage, hidden: inside the module library).
void depz_private_install_base(depz::closed::BaseHooks &hooks);
void depz_private_install_inference(depz::closed::InferenceHooks &hooks);
void depz_private_install_depth(depz::closed::DepthHooks &hooks);

// The body of a closed C function: its hook, or unavailable.
#define DEPZ_CLOSED_CALL(table, hook, ...)                                                   \
  do {                                                                                       \
    const auto *depz_table_ = (table);                                                       \
    if (depz_table_ == nullptr || depz_table_->hook == nullptr)                              \
      return ::depz::detail::closed_unavailable("depz_" #hook);                              \
    return ::depz::detail::guarded([&]() -> depz_status { return depz_table_->hook(__VA_ARGS__); }); \
  } while (0)

// The table of a module: in its library, once.
#if DEPZ_WITH_PRIVATE
#define DEPZ_CLOSED_TABLE(Type, name, install) \
  const Type *name() noexcept {                \
    static const Type table = [] {             \
      Type t{};                                \
      install(t);                              \
      return t;                                \
    }();                                       \
    return &table;                             \
  }
#else
#define DEPZ_CLOSED_TABLE(Type, name, install) \
  const Type *name() noexcept { return nullptr; }
#endif
