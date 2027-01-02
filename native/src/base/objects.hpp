// SPDX-License-Identifier: Apache-2.0
//
// The objects behind the handles of libdepz. Internal to libdepz: the other
// libraries see them only through the C functions.
#pragma once

#include <depz/depz.h>

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "base/async_stage.hpp"
#include "common/abi.hpp"
#include "common/closed.hpp"
#include "common/context.hpp"
#include "common/controls.hpp"
#include "geometry/view.hpp"
#include "base/metrics_window.hpp"
#include "platform/camera_listing.hpp"
#include "sources/decode.hpp"
#include "sources/frame_pictures.hpp"
#include "timing/types.hpp"
#include "timing/uvc_meta.hpp"


// One image of a frame: owned by the frame, never written again once handed out.
namespace depz::geometry {
class Calibration;
}
namespace depz::base {
class Canvas;
struct ViewPrebuilt;
// The pinhole intrinsics of the images a pipeline delivers (Python: Intrinsics; C: the
// flattened intrinsics_* of depz_frame_info_t, canvas_intrinsics_* of depz_pipeline_info_t).
struct Intrinsics {
  double fx = 0, fy = 0, cx = 0, cy = 0;
};
}

struct DepzImage {
  depz_image_kind kind = 0;
  int32_t width = 0, height = 0, stride_bytes = 0;
  depz_pixel_format format = 0;
  std::vector<unsigned char> data;
};

namespace depz::recording {
struct ReplayEpoch;
}
namespace depz::timing {
class PictureRows;
struct PointTimeOffsets;
}

struct depz_frame : depz::detail::Object {
  // The images put into the frame: a pipeline's, a stage's, a decoded picture given as it is.
  std::vector<DepzImage> images;
  // A grabbed frame's DEPZ_IMAGE_RAW, LEFT and RIGHT, decoded from `payload` when first asked for
  // (picture(), below); none: a frame of another kind.
  std::unique_ptr<depz::sources::FramePictures> pictures;
  // The pixels of images a stage replaced (put of a kind already there): a
  // pointer depz_frame_image gave out stays valid while the frame lives.
  std::vector<std::vector<unsigned char>> retired;
  depz_frame_info_t info{};
  bool has_timing = false;
  depz_frame_timing_t timing{};
  std::string payload;  // never changed once the frame is made (`pictures` decodes it)
  bool has_payload = false;
  // A program's source whose payload failed for this frame (its status, the message and
  // details it gave): the frame is not recorded, the recording stops with it.
  depz_status payload_status = DEPZ_OK;
  std::string payload_message, payload_details;
  // What a recording keeps of the frame's time (the C timing has no device clock).
  std::optional<depz::timing::FrameTiming> timing_full;
  std::optional<depz::timing::UvcFrameTime> device;
  std::optional<depz::timing::CameraFrameRecord> record;
  int64_t source_sequence = 0;  // the source's own count (a recording's frame_timing sequence)
  // A recording's frame: the calibration, correction and pipeline settings recorded at it.
  std::shared_ptr<const depz::recording::ReplayEpoch> epoch;
  // Handed out: no image may be put any more (depz_frame_put_image).
  std::atomic<bool> sealed{false};
  // Inside the stages only (DEPZ_IMAGE_CANVAS_*): the pipeline's canvas buffers (or
  // the eyes as captured, without a calibration: the frame's own images); null outside
  // process. canvas_hold keeps the buffers the frame was rectified into allocated for the
  // frame's whole life (cleared views included), so a pointer a stage took inside process
  // never dangles while it holds a reference of the frame; their pixels are the
  // pipeline's, rectified again for the next frames.
  const unsigned char *canvas[2] = {nullptr, nullptr};
  std::shared_ptr<const std::vector<unsigned char>> canvas_hold[2];
  int32_t canvas_width = 0, canvas_height = 0, canvas_stride = 0;
  // The views as rectified, kept while they are cleared between a frame's stages (an
  // asynchronous stage's frame in flight): the later stages get them back (Canvas::restore_views).
  const unsigned char *canvas_rectified[2] = {nullptr, nullptr};
  int32_t canvas_rectified_width = 0, canvas_rectified_height = 0, canvas_rectified_stride = 0;
  // The canvas's calibration and the streams the frame wants, for the depth stage
  // (common/image_ops.h: depth and point cloud of the canvas).
  std::shared_ptr<const depz::geometry::Calibration> canvas_cal;
  // The view window the frame was rectified onto (depz_frame_view; Python: FramePacket.view):
  // none on a pinhole canvas or without a canvas. Kept on the output frame (canvas_cal is not).
  std::shared_ptr<const depz::view::Geometry> view;
  // The calibration the frame was rectified with, its canvas on it (depz_frame_calibration;
  // Python: FramePacket.calibration): kept on the output frame, as view.
  std::shared_ptr<const depz::geometry::Calibration> calibration;
  // From a pixel of this frame's pictures to its captured row (depz_frame_point_time): the
  // canvas's, shared by its frames; null: no pipeline made the frame.
  std::shared_ptr<const depz::timing::PictureRows> picture_rows;
  // The offsets depz_frame_point_time_offsets gave out: their memory stays while the frame lives.
  // disparity: what the other eye of the depth picture was made from (null: a shared one).
  struct LentOffsets {
    std::shared_ptr<const depz::timing::PointTimeOffsets> offsets;
    const void *disparity = nullptr;
    depz_eye eye = DEPZ_EYE_DEFAULT;
  };
  mutable std::mutex lent_mu;
  mutable std::vector<LentOffsets> lent_offsets;
  uint32_t wanted = 0;

  depz_frame();
  // An image put into the frame (`images` alone; a grabbed frame's pictures: picture()).
  const DepzImage *find(depz_image_kind kind) const noexcept;
  // DEPZ_IMAGE_RAW, LEFT or RIGHT: the one put in, else the grabbed frame's own, decoded now if nobody
  // asked before. False: none - no such picture, or the frame's bytes do not decode. Any thread; throws
  // what the decode refuses.
  bool picture(depz_image_kind kind, depz_image_t &out) const;
  // Decodes a grabbed frame: false, its bytes do not. True for a frame that is not decoded from bytes.
  bool decode() const;
  // The source's decode of this frame, us (0: given decoded, or not asked for yet).
  int64_t decode_us() const { return pictures ? pictures->decode_us() : 0; }
  // Copies an image in (replaces one of the same kind).
  depz_status put(depz_image_kind kind, const depz_image_t &img);
};

namespace depz::recording {
class Replay;
class Recorder;
struct RecorderOptions;
struct RecFrame;
struct ReplayFrame;
}
namespace depz::sources {
class CameraCapture;
struct ExposureSettings;
struct CaptureOptions;
struct ListedCamera;
struct OpenRetry;
}
namespace depz::platform {
class CameraControls;
}
namespace depz::cameras {
struct FamilyData;
struct ModeData;
}


struct depz_source : depz::detail::Object {
  enum class Kind { custom, recording, camera };
  depz::detail::Ref<depz_context> ctx;
  Kind kind = Kind::custom;
  depz_source_vtable_t vt{};
  std::mutex mutex;
  // An open or a close waiting for `mutex`: a grab lets it go first (std::mutex is not
  // fair, and a pipeline's worker that grabs in a loop could keep it from the lock).
  std::atomic<int> lock_waiters{0};
  std::atomic<bool> is_open{false};  // written under `mutex`; read by any thread
  bool was_opened = false;  // a camera closed after an open: its grab is the reference's reopen gap
  depz_source_info_t info{};  // written by an open, under `mutex` and capture_mu
  int64_t grabs = 0;
  // A camera whose stream has no JPEG headers (CameraCapture::take_headerless): started again by the
  // grab, under `mutex`, or by the pipeline that runs on the source (its reset: an open can hang).
  int headerless_restarts = 0;  // the grab's, in a row; a frame clears it
  bool take_headerless();       // any thread
  // Told before an open starts the stream again for its right eye (sources/right_eye_check.hpp), on the open's
  // thread; false: cancelled. Set by the pipeline's start, under `capture_mu`.
  std::function<bool()> starting_again;
  bool right_eye_given_up = false;  // the last open failed for it: trying once more is no help
  void note_headerless_restart(int number);  // says it
  std::atomic<bool> owned_by_pipeline{false};
  std::unique_ptr<depz::recording::Replay> replay;  // Kind::recording
  std::string replay_family;  // Kind::recording, once open: the recorded camera's family ("" none)
  depz_replay_mode replay_mode = DEPZ_REPLAY_REALTIME;
  std::string replay_path;                          // its file (the log's)
  // Kind::camera: the camera, its mode, the eye size delivered (0: the capture's)
  depz::detail::Ref<depz_camera> camera;
  const depz::cameras::ModeData *mode = nullptr;
  int32_t out_eye_w = 0, out_eye_h = 0;
  // Replaced by every open (a reopen: Pipeline.reset_camera_source, Windows' retry):
  // under `mutex` and capture_mu both, so a reader may hold either.
  std::unique_ptr<depz::sources::CameraCapture> capture;
  // Kind::camera: a recording's feed of every frame the capture reads (CameraSource's
  // add_fanout), kept on the source so that it outlives a reopen: open_camera gives it
  // to each new capture. Under capture_mu. Lock order: mutex, then capture_mu.
  // What feeds it: the recording's (capture_recorder) and the program's (user_fanouts).
  std::function<void(const depz::recording::RecFrame &)> capture_fanout;
  mutable std::mutex capture_mu;
  void set_capture_fanout(std::function<void(const depz::recording::RecFrame &)> fn);

  // ---- the source's pump, any kind (depz_source_stats / _pump_stats / _anchors /
  // _add_fanout: FrameSource.stats, get_pump_stats, t0_*, add_fanout / remove_fanout) ----
  // A program's fan-out callbacks, called on the pump's thread for every frame it reads
  // (a camera's, a realtime replay's), after the recording's feed. fanout_mu is held
  // while they are called, so that remove_fanout returns once its callback is done
  // (recursive: a callback may add or remove one).
  struct UserFanout {
    depz_source_fanout_fn fn;
    void *user;
  };
  std::vector<UserFanout> user_fanouts;  // under fanout_mu
  mutable std::recursive_mutex fanout_mu;
  std::atomic<bool> has_user_fanouts{false};
  std::atomic<bool> user_fanouts_ever{false};    // a program added one (sticky)
  std::atomic<bool> user_feed_installed{false};  // the composite given to the pump calls them
  // A recording's feed: a camera's (under capture_mu), a realtime replay's.
  std::function<void(const depz::recording::RecFrame &)> capture_recorder;
  std::function<void(const depz::recording::ReplayFrame &)> replay_recorder;  // under capture_mu
  // Sets a replay's recording feed; whether the replay feeds it (realtime).
  bool set_replay_recorder(std::function<void(const depz::recording::ReplayFrame &)> fn);
  // Gives the capture (camera) or the replay what feeds them now: none when nothing does.
  // Under capture_mu (the caller's); never on the pump's thread (it takes the pump's lock).
  void install_fanouts_locked();
  // Whether the source has a pump (PumpedSource._pump_runs): a camera, a realtime replay.
  bool has_pump() const;
  // get_pump_stats' last read (reset on read without touching the source's counters,
  // which the pipeline's metrics and the recorder read too), of the counts of `pump_of`.
  std::mutex pump_mu;
  const void *pump_of = nullptr;
  std::array<int64_t, 2> pump_seen{};
  // A recording's providers, through whichever capture is open now (none / zeros
  // without one): CameraSource.t0_monotonic_ns, t0_utc_ns, stats().
  std::optional<int64_t> capture_t0_monotonic_ns() const;
  std::optional<int64_t> capture_t0_utc_ns() const;
  std::array<int64_t, 3> capture_recording_stats() const;
  int64_t capture_skipped_at_start() const;  // the current stream's pictures with the calibration strip
  // Tests only (the parity's stand-in camera): set, the camera's capture is opened on
  // the device the camera was bound to with these options changed (its stream, its
  // clocks), and its control handle is stand_in_controls; none: the system's.
  std::function<void(depz::sources::CaptureOptions &)> stand_in;
  std::shared_ptr<depz::platform::CameraControls> stand_in_controls;
  // ... or, set, a new handle from this at every open (DEPZ_TEST_STAND_IN_CAMERA's camera: a
  // close closes the handle, a reopen opens one again); none: no control handle
  std::function<std::shared_ptr<depz::platform::CameraControls>()> stand_in_open_controls;
  // ... and, set, how its open is tried in place of the system's rule (platform_open_retry):
  // a test's stream that gives each frame only when the test lets it has no first frame for
  // Windows' open to wait for (F-lead-13); none: the system's.
  std::shared_ptr<const depz::sources::OpenRetry> stand_in_open_retry;
  // Kind::custom: a program's source that gives its camera bytes as well as the pictures
  // (Python: a FrameSource's RawFrame.payload, fourcc, t0_monotonic_ns / t0_utc_ns), so
  // that a pipeline on it can record it. Filled from the vtable by depz_source_create_custom
  // (a test sets them). own_payload: the bytes of the frame the last grab gave, called only
  // while a recording runs on the source (own_recording), right after a grab that gave
  // DEPZ_OK, on the grab's thread; none: pictures only (no recording). own_fourcc: the
  // payload's format, upper case ("MJPG", "YUYV"; "" none), known at open. own_t0: the
  // anchors of pts_us = 0 (monotonic, UTC; each none when not known), asked once a
  // recording starts, after its first frame's grab, on the grab's thread; none: a
  // recording is refused (the monotonic one is required).
  std::string own_fourcc;
  std::function<depz_status(std::string &)> own_payload;
  std::function<depz_status(std::array<std::optional<int64_t>, 2> &)> own_t0;
  std::atomic<bool> own_recording{false};
  // What own_t0 gave (taken on the grab's thread; read by a recorder's thread); asked:
  // own_t0 was called since the recording started.
  std::array<std::optional<int64_t>, 2> own_t0_known;  // under own_mu
  bool own_t0_asked = false;                            // under own_mu
  mutable std::mutex own_mu;
  // A recording starts / ends on this source (Kind::custom): own_payload called or not.
  void set_own_recording(bool on);
  // Kind::custom: the source's calibration (Python: FrameSource.active_calibration), asked
  // after every open that succeeded and after every grab that gave a frame, on that call's
  // thread (the reference's pipeline reads it per frame: _sync_calibration_to_source) (the
  // vtable's calibration): DEPZ_OK with a new one: in force from then on; DEPZ_OK with none
  // or DEPZ_E_NOT_FOUND: unchanged (none until one came); another status fails that open
  // or grab. Under own_mu: own_cal_base the first one it gave (the source's base, as a
  // camera's or a replay's: the reference's pipeline takes it at its making), own_cal_active
  // the latest (as a replay's active_calibration).
  std::function<depz_status(std::shared_ptr<const depz::geometry::Calibration> &)> own_calibration;
  std::shared_ptr<const depz::geometry::Calibration> own_cal_base, own_cal_active;
  // Asks own_calibration (the open's / the grab's thread, under the source's mutex: never
  // with its grab or close); its failure's status. at_grab: one of another eye layout than
  // the open's is calibration_malformed {"calibration": "is_stereo", "was", "now"}, not
  // adopted (the pipeline's worker stops on it).
  depz_status take_own_calibration(bool at_grab);
  // The source's base calibration: a replay's, a camera's (read from it), a program's own
  // source's (the first it gave); none without.
  std::shared_ptr<const depz::geometry::Calibration> base_calibration() const;
  // The one in force at the last frame: a replay's active calibration, a program's own
  // source's latest; else the base.
  std::shared_ptr<const depz::geometry::Calibration> active_calibration() const;
  std::optional<int64_t> own_t0_monotonic_ns() const;
  std::optional<int64_t> own_t0_utc_ns() const;
  // Kind::camera: the camera's control handle while the stream is open
  // (CameraSource.camera_controls: opened with the stream on a descriptor of its
  // own, closed with it; none where the system gives none). Read through
  // camera_controls() from any thread.
  std::shared_ptr<depz::platform::CameraControls> controls;  // under controls_mu
  // Kind::camera: CameraSource(initial_controls=...): a JSON object {name: value}, applied
  // at every open once the control handle is there ("" none)
  std::string initial_controls_json;
  // Kind::camera: the limits of the SDK's automatic exposure as set, kept across a reopen
  // (CameraSource._exposure_settings; none: an open-only build). Made at the first open.
  std::shared_ptr<depz::sources::ExposureSettings> exposure_settings;
  bool stand_in_sdk_exposure = false;  // TESTS ONLY: the stand-in's "sdk_exposure"
  // Kind::camera: CameraSource(exposure_poll_s=...): how often the capture reads the timing
  // controls back, ns (0: only at the open)
  int64_t exposure_poll_ns = 1000000000;
  // Kind::camera: depz_source_set_base_calibration's base in place of the camera's (none:
  // the camera's own), and whether the camera's correction store stays with it. Under base_mu.
  std::shared_ptr<const depz::geometry::Calibration> base_given;
  bool correction_store = true;
  mutable std::mutex base_mu;
  // The base calibration of a live camera source: the one given, else the camera's own
  // (nullptr: a build without the calibration part, or not a camera).
  std::shared_ptr<const depz::geometry::Calibration> camera_base() const;
  // Whether recalibration may store corrections to the camera (its base record's store).
  bool keeps_correction_store() const;
  // A live camera source's eyes: the mode's, and mono with a mono base calibration.
  bool camera_stereo() const;
  // One eye per frame and it is the camera's RIGHT one (a one-eye mode of a Minima: cameras::shows_right_eye):
  // its frames are right-eye frames - the pictures' names, the calibration's eye, the maps' eye. false with a
  // calibration of one eye (that eye is the left one, as a mono camera's) and for a program's own source.
  bool right_eye_alone() const;
  mutable std::mutex controls_mu;
  std::shared_ptr<depz::platform::CameraControls> camera_controls() const;
  void close_controls();
  // (frames read, frames dropped by drop-to-latest, packets without time) of a
  // source that counts its own (a replay, a camera); none for a program's.
  std::optional<std::array<int64_t, 3>> counts() const;
  // the eye layout its decode applies (a camera's or a recording's model; none for a program's)
  depz::sources::EyeLayout eye_layout() const;
  // the height of the payloads as the camera sent them (before scaling and turning); 0: not known
  // (a program's source)
  int32_t captured_rows() const;

  ~depz_source() override;
  void last_release() noexcept override;
  // Whether this thread is in one of the source's fan-out callbacks: what waits for its pump
  // (a close, a stop of the pipeline on it) would wait for itself.
  bool in_own_fanout() const noexcept;
  // One frame, sealed or not (a pipeline's frame goes through its stages first).
  depz_status grab_frame(int32_t timeout_ms, bool seal, depz_frame **out);
};

namespace depz::controls {
class Owner;
// The control scopes an SDK stage owns besides its program-facing vtable (the depth stage:
// DEPZ_SCOPE_STAGE, DEPZ_SCOPE_INFERENCE, DEPZ_SCOPE_FILTER): the owner of scope sc (slug:
// the filter's) in pipeline p, or nullptr when the stage has no such scope. Called under
// p->ctlmu; the owner is used under it and only until it is released. Python: Stage._scopes().
class Scopes {
 public:
  virtual ~Scopes() = default;
  virtual Owner *owner(depz_pipeline *p, depz_scope sc, std::string_view slug) = 0;
  // depz_pipeline_filter_reset: forget that filter's frames before the stage's next frame
  // (any thread; the stage's worker does it). False: no such filter here.
  virtual bool reset_filter(std::string_view slug) {
    (void)slug;
    return false;
  }
  // What the depth the stage delivers is now (DEPZ_DEPTH_SCALE_*; Python:
  // DepthStage.depth_scale_kind), or -1: the stage says nothing of it (any thread).
  virtual int32_t depth_scale_kind() { return -1; }
  // The fields of depz_pipeline_info_t a depth stage gives besides its info JSON (Python:
  // DepthStage._pipeline_info: max_disparity_px, disparity_offset_verified, filters), or
  // false: the stage gives none (any thread; constant for the stage's life).
  struct FilterFacts {
    std::string slug, label, operates_on;
  };
  struct PipelineFields {
    double max_disparity_px = 0.0;  // 0: none
    bool disparity_offset_verified = false;
    std::vector<FilterFacts> filters;  // the chain, in its order
  };
  virtual bool pipeline_fields(PipelineFields &out) {
    (void)out;
    return false;
  }
};
}  // namespace depz::controls

struct depz_stage : depz::detail::Object {
  std::string name;
  depz_stage_vtable_t vt{};
  // An SDK stage's own scopes (its user, which the vtable's release frees); none: a
  // program's stage, whose controls go through the vtable.
  depz::controls::Scopes *scopes = nullptr;
  // An SDK stage that runs asynchronously (async_stage.hpp; its user owns it); none:
  // process, synchronous.
  depz::base::AsyncStage *async = nullptr;
  // A program's asynchronous stage (its vtable's submit / wait / complete / cancel):
  // the async above. Its pendings hold the stage, so every run ends before vt.release.
  std::unique_ptr<depz::base::AsyncStage> own_async;
  ~depz_stage() override;
};

// A failure kept for another thread: the C error of the call that failed.
struct StoredError {
  depz_status code = DEPZ_OK;
  std::string message, details = "{}";
  // The calling thread's last error (after a call returned code).
  static StoredError of_thread(depz_status code);
  depz_status raise() const noexcept;  // fail() with it on this thread
};

// The pipeline's figures (Python: PipelineMetrics), kept by the worker.
struct PipelineMetrics {
  // A paused replay's metrics hold still (the reference's MetricsCollector.set_frozen: the
  // values at the pause, no decay); playing again starts them from zero (its reset()).
  bool frozen = false;
  depz_pipeline_metrics_t snapshot{};
  int64_t camera_drops_base = 0;  // the source's drop count at the last reset (camera_drops from there)
  // the rates (the reference's _RollingCounter each): read lazily, a read rolls them on
  mutable depz::base::RateCounter camera_rate{depz::base::monotonic_s()},
      inference_rate{depz::base::monotonic_s()}, camera_drops_rate{depz::base::monotonic_s()},
      output_drops_rate{depz::base::monotonic_s()};
  depz::base::LatencyRing decode_us, rectify_us, stages_us, loop_us;  // the last 256 timings each
  depz::base::LatencyRing postprocess_us;  // an asynchronous stage's finish (the last 256)
  int32_t in_flight = 0;                   // the frames in flight after the worker's last step
  int64_t camera_drops = 0, output_drops = 0;
  int64_t source_grabbed = 0, source_dropped = 0;  // the source's counts when last looked at
};

struct depz_pipeline : depz::detail::Object {
  enum class State { created, running, stopped };
  depz::detail::Ref<depz_source> source;
  std::vector<depz::detail::Ref<depz_stage>> stages;
  depz_pipeline_config_t config{};
  depz_recal_config_t recal{};
  // The region (config.roi points at roi while has_roi): written under ctlmu and mmu
  // (depz_pipeline_set_roi: on the worker while it runs), read under either.
  depz_roi_t roi{};
  bool has_roi = false;
  std::mutex mutex;  // state, start and stop
  // The stages' controls and their process() exclude each other: a control a stage owns
  // changes between frames (the reference's worker applies them between frames).
  std::mutex ctlmu;
  // A control the canvas depends on changed (disparity_offset_px, mono_eye: the depth
  // stage's); the worker builds the canvas again before the next frame. Under ctlmu.
  bool canvas_dirty = false;
  // How many times the canvas was built (Canvas::build): what a test counts (a start builds
  // it once, also over a stored correction).
  std::atomic<uint64_t> canvas_builds{0};
  // the worker runs its commands (between two frames, run_commands): a calibration change
  // there rebuilds the canvas at once; one from inside a frame (a stage's call) at the next
  bool running_commands = false;
  // The depth stage's mono_eye was chosen by the caller (the configuration's, a set of the
  // control): a replay keeps it (Python: DepthStage._mono_eye_pinned). Under ctlmu.
  bool mono_eye_pinned = false;
  // A replay's recorded mono_eye (DEPZ_EYE_LEFT / _RIGHT; -1: none) as the worker saw it
  // last (seen_recorded_mono_eye: Python's _last_recorded_pipeline), and the one an unpinned
  // mono model on a stereo source follows (Python: Pipeline._sync_recorded_pipeline,
  // DepthStage._adopt_recorded): the seen one, unless the canvas refused it (the build's
  // revert puts the eye in force back). Under ctlmu.
  int32_t seen_recorded_mono_eye = -1;
  int32_t followed_mono_eye = -1;
  // The depth stage's canvas-shaping controls the canvas in force was built with (the last
  // build that succeeded): a build with other values that fails puts these back and builds
  // the canvas in force again (the reference's _change_stage undo). Under ctlmu.
  bool has_built_stage_controls = false;
  depz_eye built_mono_eye = DEPZ_EYE_DEFAULT;
  int32_t built_disparity_offset_px = 0;
  // The pipeline scope's replay_calibration_mode ("all", "exclude_controls", "none"): how
  // the worker adopts the source's calibration when it changes (sync_calibration_to_source;
  // Python: _sync_calibration_to_source). Under qmu.
  std::string replay_calibration_mode = "all";
  // The view scope's window (a wide-angle calibration's; Python: _ViewControls): kept
  // across calibration changes; the canvas is built with it. Under ctlmu.
  depz::view::Request view;
  // A window's maps built off the worker by a view set (controls.cpp; Python: Pipeline._set_view):
  // Canvas::build takes them instead of preparing the calibration when they are of what it
  // builds. Under ctlmu.
  std::shared_ptr<const depz::base::ViewPrebuilt> view_prebuilt;
  // View sets of a running pipeline: the values asked for and not yet built (merged, the
  // latest wins) and the calls' count, under view_ask_mu; one build at a time (view_build_mu).
  std::mutex view_ask_mu, view_build_mu;
  uint64_t view_seq = 0;
  std::vector<std::pair<std::string, depz::controls::Value>> view_wanted;
  State state = State::created;
  std::atomic<uint32_t> streams{0};

  // the worker and its output queue
  std::thread worker;
  std::atomic<bool> stopping{false};
  std::mutex qmu;
  std::condition_variable qcv;
  std::deque<depz::detail::Ref<depz_frame>> queue;
  bool worker_done = false;  // under qmu
  // The worker's own end (under qmu; worker_done is also set by a stop). stop() waits for it
  // at most kWorkerStopGraceS (Python: _WORKER_STOP_GRACE_S) and then leaves a wedged worker
  // detached: it holds a reference to the pipeline and closes the source when it ends.
  bool worker_exited = false;
  // Under qmu: start made the worker (it runs while worker_exited is not set): another
  // thread's change of the calibration goes to it as a command (recalibration's patches).
  bool worker_started = false;
  bool worker_detached = false;
  static constexpr double kWorkerStopGraceS = 5.0;
  // The worker's end waits this long at most for the stages' runs in flight (a model's run on
  // its engine's threads): after stop no SDK thread touches the stages (depz_pipeline_stop's
  // contract), and a run left going would end inside an engine its program then releases or
  // tears down at exit. A run that outlasts kWorkerStopGraceS leaves the worker detached (stop
  // returns); a wedged engine's beyond this bound is left to it.
  static constexpr double kStopRunsDrainS = 60.0;
  // A finite source at its end and every frame taken out (under qmu): get gives
  // DEPZ_E_END_OF_STREAM while it holds; the worker stays and waits for frames
  // again (the reference's worker: a seek or a step brings them back).
  bool at_eof = false;
  // A live source the pipeline has given up on (under qmu): no frame for no_frames_after_s,
  // also after the worker reopened it (kNoFramesCameraResets). A get with no limit gives
  // DEPZ_E_NO_FRAMES while it holds; the next frame clears it (Python: _stall_given_up).
  bool stall_given_up = false;
  StoredError stall_error;   // what that get gives (under qmu)
  // How often the worker reopens a live source that delivers no frames before it gives up
  // (Python: NO_FRAMES_CAMERA_RESETS).
  static constexpr int kNoFramesCameraResets = 1;
  StoredError end;           // why the worker ended (under qmu); DEPZ_OK: stopped
  // Photo mode: a photo asked for (depz_pipeline_request_photo) and not taken yet; the next
  // frame the stages run on is the photo. Cleared by it and by leaving photo mode (the
  // reference's _snapshot_pending). Under qmu, as config.photo_mode.
  bool photo_pending = false;
  int64_t frames = 0;        // the worker's counter
  // DEPZ_PROGRESS_STEP_PICTURE, told by the gets until the first frame: `first_picture` is false from then
  // on, and a get looks at nothing else. One get at a time tells; picture_* are its.
  std::atomic<bool> first_picture{true}, picture_telling{false};
  bool picture_begun = false, picture_over = false;
  double picture_began = 0, picture_told = 0;
  // Commands the worker runs between two frames (Python's _submit: a replay's seek and
  // step, ...). Under qmu; the caller waits for done, at most its timeout (the reference's
  // _CMD_TIMEOUT_FAST_S / _SLOW_S: kCommandTimeoutFastS / SlowS), then withdraws it.
  struct Command {
    std::function<void()> run;  // throws DepzError on failure
    bool drops_queue = false;   // a seek: the frame in hand and the queue are from before it
    bool done = false;
    StoredError result;
  };
  static constexpr double kCommandTimeoutFastS = 2.0;   // a filter toggle, a stream's switch
  static constexpr double kCommandTimeoutSlowS = 10.0;  // a calibration's rebuild, a seek, a step
  std::deque<std::shared_ptr<Command>> commands;
  // The frames in flight (Python _inflight; the worker's only): each waits for the
  // pending of the stage it is at; finished and put out in frame order. At most
  // pipeline_depth (config, or the stages' largest parallel_runs + 1; resolved in start).
  struct InFlight {
    depz::detail::Ref<depz_frame> frame;
    size_t stage = 0;  // the stage whose pending it waits for
    std::unique_ptr<depz::base::StagePending> pending;
    int64_t submit_ns = 0;
    int64_t pending_ns = 0;  // when the stage of `pending` was handed the frame (Worker::awake_ns)
    bool stalled = false;    // its run never finished (engine_stalled): cancelled, never waited for
  };
  std::deque<InFlight> in_flight;
  // The worker's (Worker::push_out): a frame waits for room, and the frames that a command served
  // meanwhile finished: they go out behind it (Python: _pushing, _behind).
  struct Finished {
    depz::detail::Ref<depz_frame> frame;
    bool inferred = false;
  };
  bool pushing = false;
  std::deque<Finished> behind;
  int32_t pipeline_depth = 1;
  // How many frames in flight are a photo's snapshot (under qmu; the worker keeps it):
  // for another thread's question (recalibration's deferral while a photo is in flight).
  int32_t snapshots_in_flight = 0;
  int64_t started_ns = 0;   // when start began (the log's milliseconds)
  // How long the stages' warmup took (seconds; -1: none ran): the measured time of a run until
  // a frame's run has finished (the engine stall's limit; set by start before the worker runs).
  double warmup_s = -1;

  std::mutex emu;
  StoredError last;  // the last problem of the running pipeline

  std::mutex mmu;
  PipelineMetrics metrics;

  // the recording (recording.cpp)
  std::mutex rmu;
  std::unique_ptr<depz::recording::Recorder> recorder;
  bool fans_out = false;                  // the source feeds the recorder itself
  // The pipeline track's mono_eye (DEPZ_EYE_LEFT / _RIGHT) while an SDK stage runs a mono
  // model on a stereo source, else -1 (Python: Stage._recorded_settings). Set by the
  // canvas's build; read by the recorder's writer thread.
  std::atomic<int32_t> recorded_mono_eye{-1};
  // PipelineInfo.mono_eye_applies as the last canvas build found it (1: an SDK stage runs a
  // mono model on this stereo source; 0: not; -1: no canvas built yet).
  std::atomic<int32_t> built_mono_eye_applies{-1};
  // The canvas's size, (width << 32) | height, as the canvas's build made it last (Python:
  // _canvas_size): the recalibration track's px_basis. 0 before the first build.
  std::atomic<int64_t> recorded_canvas_size{0};
  // Under rmu (base::take_frame, base::calibration_changed): the pts of the frame the
  // worker took last (Python: _last_pts_us; a seek's target), the calibration it was
  // rectified with, and from which pts on that calibration is in force (the frame before
  // the first one rectified with it, + 1000).
  int64_t last_pts_us = 0;
  std::shared_ptr<const depz::geometry::Calibration> taken_cal;
  int64_t taken_cal_from_us = 0;
  std::shared_ptr<std::atomic<int>> still;  // capture_still: 0 armed, 1 taken
  // Tests only (the parity's fixed clocks): each recording's options changed by it.
  std::function<void(depz::recording::RecorderOptions &)> recorder_options;
  // Tests only: the clock of the worker's take time (base/take_time.hpp) and of the stand-in
  // stage's run_times; empty: the steady clock. Set before start.
  std::function<int64_t()> take_clock;
  // Tests only (the closed parity's recording-live, which reaches no internal function of
  // the library): a correction applied as the recalibration thread applies one
  // (closed_base::recal_apply_recorded), set by the closed base with the session.
  std::function<depz_status(const std::array<double, 4> &, depz_recal_event_kind, std::optional<double>,
                            std::optional<double>)>
      recal_apply_recorded;

  // recalibration (closed: common/closed.hpp); none without the closed part
  bool recal_given = false;  // config.recalibration was given (else the context's settings)
  std::unique_ptr<depz::closed::RecalSession> recal_session;
  std::unique_ptr<depz::closed::EyesWatch> eyes_watch;  // with a depth stage only
  std::mutex calmu;
  // Under calmu: the pipeline's own calibration (Python: _calibration_override): the
  // base's copy with every change since (recalibration's corrections, the user's
  // calibration, a replay's or a program's source's calibration adopted); none: the base.
  std::shared_ptr<const depz::geometry::Calibration> in_force;
  // Under calmu: in_force as the worker's adoption of the source's calibration made it, from
  // the adoption until the canvas is built on it in the same step (none otherwise). Meanwhile
  // the active calibration is still the one the canvas was built from, so that a calibration
  // and its canvas layout are put out together (pipeline_active_calibration): a frame got
  // before the adoption never finds the pipeline without a layout.
  std::shared_ptr<const depz::geometry::Calibration> adopting;
  // Under calmu: the source's calibration last adopted (Python: _last_source_cal),
  // compared by identity; the source's active one when the pipeline was made (none: its
  // base, once it has one).
  std::shared_ptr<const depz::geometry::Calibration> last_source_cal;
  // Under calmu: in_force as the last adoption made it when that took the source's
  // calibration whole ("all", recalibration off): a recording started on it writes the
  // replay's packet as it was read (the reference's _to_dict() gives that back).
  std::shared_ptr<const depz::geometry::Calibration> adopted_whole;
  int64_t adopted_index = -1;  // under calmu: that packet's index in the replay's track (-1: the base)
  // Under calmu: in_force's correction against the source's calibration ({pitch, roll,
  // yaw, ty}; none: not known), what a recording's calibration packets say (Python:
  // DepthPipeline._calibration_correction). Set with in_force by recalibration.
  std::optional<std::array<double, 4>> correction = std::array<double, 4>{0, 0, 0, 0};  // Python: Correction()
  // The pipeline's own base calibration (pipeline_base_calibration): the source's
  // through its JSON, made again when the source's changes. Under calmu.
  struct {
    std::shared_ptr<const depz::geometry::Calibration> from, out;
  } base_view;
  // Under calmu: the user put a calibration in place of the source's (set_calibration,
  // apply_correction; Python: _calibration_replaced): recalibration's corrections are
  // then of that one (correction: none). cal_generation counts those replacements; a
  // recalibration patch built on an earlier one is refused (Python: Recalibration._generation).
  bool calibration_replaced = false;
  uint64_t cal_generation = 0;
  // The calibration's controls set on the pipeline (scope calibration; closed owner:
  // BaseHooks.calibration_controls), in the order set, applied on top of whatever
  // calibration is in force (pipeline_calibration). Under calmu.
  std::vector<std::pair<std::string, depz::controls::Value>> cal_controls;
  uint64_t cal_controls_version = 0;
  struct {
    std::shared_ptr<const depz::geometry::Calibration> from;
    uint64_t version = 0;
    std::shared_ptr<const depz::geometry::Calibration> out;
  } cal_view;  // the last calibration with the controls applied
  std::unique_ptr<depz::controls::Owner> cal_owner;  // made by the closed hook on first use

  // the canvas (canvas.hpp): built in start, rebuilt by the worker when the calibration changes
  std::unique_ptr<depz::base::Canvas> canvas;
  bool has_intrinsics = false;  // under mmu: the canvas's, for depz_pipeline_info
  depz::base::Intrinsics intrinsics{};
  double depth_px_m = 0.0;  // under mmu: the canvas's focal length times the baseline (0: not known)
  int32_t canvas_width = 0, canvas_height = 0;  // under mmu: the canvas built last (0: none yet)
  // under mmu: the calibration the canvas was built last from, and its copy with the canvas
  // placed (depz_pipeline_calibration gives that copy while the first is the one in force)
  std::shared_ptr<const depz::geometry::Calibration> canvas_from, canvas_cal;
#if DEPZ_BASE_TEST_SEAMS
  // A test seam (abi_recording.cpp), in a build of the tests only: called on the worker right
  // after it adopted the source's calibration, before the canvas is built on it; set before
  // start. None: nothing.
  std::function<void()> after_adoption;
#endif
  // depz_pipeline_stop called while start runs (start holds mutex and joins its
  // warmup thread itself): start then fails with aborted, as the reference's _join_warmup
  std::atomic<bool> stop_requested{false};
  // depz_pipeline_reset_camera_source closed the source and has not opened it again
  // yet (or could not): the worker's grab then gives nothing, not a failure.
  std::atomic<bool> source_reset{false};
  // Counts the resets begun: a grab that started before one and found the source closed
  // (its turn came between the reset's close and open) is the reopen gap too, even when
  // the reset finished (source_reset false again) before the worker looked.
  std::atomic<uint64_t> source_resets{0};
  // The reset under way (depz_pipeline_reset_camera_source): a second call while it runs
  // waits for its end and gives its result, never a second close and reopen.
  struct ResetJob {
    std::mutex m;
    std::condition_variable cv;
    bool done = false, reopened = false;  // under m
    // a stop that came while the open hung: it returned at once and left the stop to the
    // reopen, which stops the pipeline when its open returns (under m)
    bool stop_pending = false;
    StoredError result;  // under m
  };
  std::mutex reset_mu;
  std::shared_ptr<ResetJob> reset_job;  // under reset_mu
  // a reset's open under way: it runs without the pipeline's mutex (an open can hang: a camera
  // that sends nothing), so the pipeline answers meanwhile; a stop then leaves the stop to the
  // reset (ResetJob::stop_pending). Under mutex.
  bool reopening = false;
  // The thread of a reset with a time limit (it goes on past the limit: an open cannot be
  // interrupted); joined by the next reset and by the pipeline's end, so no thread of the
  // pipeline outlives its release. Under reset_mu.
  std::thread reset_thread;
  // The stop asked for in a callback (depz_pipeline_stop, t_worker_of), made there once; joined by
  // the pipeline's end. It holds no reference (release_pipeline).
  std::thread stop_thread;

  ~depz_pipeline() override;
};

namespace depz::detail {
// The pipeline's calibration as the reference's active_calibration: its own (in_force:
// recalibration's corrections, the user's, the source's adopted), else the source's base,
// with the pipeline's calibration controls applied. None: the source has none.
std::shared_ptr<const depz::geometry::Calibration> pipeline_calibration(depz_pipeline *p);
// The reference's active_calibration: pipeline_calibration with the canvas on it once a frame
// was placed from that one (what depz_pipeline_calibration gives); none: no calibration.
std::shared_ptr<const depz::geometry::Calibration> pipeline_active_calibration(depz_pipeline *p);
// depz_pipeline_info's calibration fields, the active calibration's: its control
// canvas_fit_mode ("" without a calibration) and its canvas layout (none: no canvas yet).
// Throws what the calibration throws.
void pipeline_active_calibration_fields(depz_pipeline *p, std::string &fit_mode,
                                        std::optional<depz_canvas_layout_t> &layout);
// Python: _sync_calibration_to_source. On the worker after every frame the source gave and
// after a seek: the source's calibration in force (a replay's calibration packet, a
// program's source's latest) when another than the one last adopted goes onto the
// pipeline's own, as replay_calibration_mode says ("none": never; "exclude_controls":
// without the calibration's controls), without its cameras block while recalibration is
// on; the frames in flight are put out first. Throws what the calibration's update throws.
// placing: the worker's step that builds the canvas on it next (p->adopting until then).
// at: the frame's own state of the recording (depz_frame::epoch); none: the source's now (a seek).
// true: nothing adopted, a seek or a step ran meanwhile and the frame is from before it.
bool sync_calibration_to_source(depz_pipeline *p, bool placing = false,
                                const depz::recording::ReplayEpoch *at = nullptr);
// The reference's Pipeline._base_calibration: the source's base calibration through its
// JSON (a copy of the pipeline's own); none: the source has none.
std::shared_ptr<const depz::geometry::Calibration> pipeline_base_calibration(depz_pipeline *p);
// Changes the calibration between two frames: on the worker of a running pipeline (and waits
// for it), at once on the caller's thread otherwise (the reference's _submit without
// needs_worker). All or nothing (Python: _change_calibration): `change` throws DepzError on
// failure; then the geometry is rebuilt, and one it refuses is followed by `undo` and the old
// geometry, its error returned; `done` runs once the change stands.
depz_status run_between_frames(depz_pipeline *p, const std::function<void()> &change,
                               const std::function<void()> &undo, const std::function<void()> &done);
}  // namespace depz::detail

// DEPZ_PROFILE_DEFAULT resolved: this computer's recalibration profile (depz_board_info).
depz_recal_profile depz_default_recal_profile();

// A snapshot of a pipeline's recalibration history (filled by the closed part; read here).
struct depz_recal_history : depz::detail::Object {
  std::vector<depz_recal_event_t> events;  // oldest first
};

// A snapshot of a pipeline's recalibration measurements (filled by the closed part; read here).
struct depz_recal_samples : depz::detail::Object {
  std::vector<depz_recal_sample_t> samples;  // oldest first
};

// A calibration: a value around the geometry's object (closed: N2), shared, never changed.
struct depz_calibration : depz::detail::Object {
  std::shared_ptr<const depz::geometry::Calibration> cal;
  // A camera's base calibration: what the closed part read it as (the
  // reference's CameraInfo._base_record; the correction store is built on it);
  // none for any other calibration.
  std::shared_ptr<const depz::closed::CameraRecord> record;
};

namespace depz::detail {
// A calibration the library holds, handed out as a new reference: an immutable value shared with
// its holder, a snapshot. None: DEPZ_E_UNAVAILABLE with `why`.
inline depz_status give_snapshot(std::shared_ptr<const depz::geometry::Calibration> cal, const char *why,
                                 depz_calibration **out) {
  if (!cal) return fail(DEPZ_E_UNAVAILABLE, why);
  auto *h = new depz_calibration();
  h->cal = std::move(cal);
  *out = h;
  return DEPZ_OK;
}

// A source vtable's calibration callback as the source's own_calibration: on DEPZ_OK the
// new calibration the callback made is taken (the library releases it), NULL is none
// (DEPZ_E_NOT_FOUND); on another status *out is ignored.
inline std::function<depz_status(std::shared_ptr<const depz::geometry::Calibration> &)> own_calibration_of(
    depz_status (*fn)(void *user, depz_calibration **out), void *user) {
  return [fn, user](std::shared_ptr<const depz::geometry::Calibration> &out) -> depz_status {
    depz_calibration *c = nullptr;
    const depz_status s = call_extension("source.calibration", [&] { return fn(user, &c); });
    if (s != DEPZ_OK) return s;  // (*out ignored: the source must not set it)
    if (c == nullptr) return DEPZ_E_NOT_FOUND;  // none
    out = c->cal;
    release(c);  // the library's from the call on
    return DEPZ_OK;
  };
}
}  // namespace depz::detail

// A resolved camera (cameras.cpp): its identity, where the system put it, its
// family's spec, and its base calibration when the closed part read one. A value:
// holds no device open.
struct depz_camera : depz::detail::Object {
  depz::detail::Ref<depz_context> ctx;
  std::string serial, name, camera_family, os_id, label;
  std::optional<std::string> usb_port;  // the write lock's key (platform/camera_lock.hpp)
  std::optional<std::string> usb_serial, vid, pid;
  depz::sources::EyeLayout eyes;  // the model's eye layout on this firmware: every decode puts the eyes upright
  const depz::cameras::FamilyData *spec = nullptr;
  depz::detail::Ref<depz_calibration> base;  // none: the build has no calibration part
  // The resolving call's depz_scan_options_t.web: 0 = no network at all while it is resolved
  // (the calibration from the camera alone); the closed calibration hook reads it.
  bool web_allowed = true;
  // The seconds the resolving call may still wait for the website: one limit for all the cameras
  // of a scan and every repeat of a find (depz_config_t.calibration_web_timeout_s). Null: one
  // request's own limit. Used by the call's own thread only.
  std::shared_ptr<double> web_left_s;
  // A camera from a usbfs descriptor (depz_camera_from_usb_fd): the handle that keeps the
  // descriptor's duplicate (platform/usbfs's UsbCamera) - its streams and controls reach the
  // camera through it, by os_id, for as long as it is held; none for any other camera.
  std::shared_ptr<void> usb_hold;
  // Reached through usbfs (os_id a /dev/bus/usb node: a descriptor's, or listed by the
  // usbfs backend, depz_config_t.linux_backend): found again by that backend's listing.
  bool usbfs = false;
  // Nothing is written into the camera (a usbfs camera: design 5a): no correction store.
  bool read_only = false;
  // Opened by its USB port as a model the program named (depz_camera_on_usb_port): no serial,
  // no calibration; its sources find the device on usb_port again at every open.
  bool by_port = false;
  // The firmware number in the name of such a camera (a unit fresh from the flash), if any;
  // every other camera's is its calibration record's.
  std::optional<int32_t> port_firmware;
};

// What depz_scan_cameras found: one entry per attached DEPZ camera.
// Each entry's text is kept whole: depz_attached_list_at copies it into the
// caller's struct, or refuses one that does not fit (never a cut value).
struct depz_attached_list : depz::detail::Object {
  std::vector<depz::platform::ListedCamera> entries;
};

struct depz_camera_list : depz::detail::Object {
  struct Entry {
    std::string serial, name;               // whole: copied (or refused) by depz_camera_list_status
    depz_camera_status_t status{};          // state and code
    std::string message, details = "{}";   // why it is not usable
    depz::detail::Ref<depz_camera> camera;  // a usable one's
  };
  std::vector<Entry> entries;
};

// The DEPZ cameras attached now, as the system lists them (serial, device
// handle): src/base/cameras.cpp. Throws when the system cannot list them.
// usbfs: as the usbfs backend lists them (a camera of that backend: depz_camera.usbfs).
std::vector<depz::sources::ListedCamera> attached_camera_handles(bool usbfs);

// A control handle of the camera's own, no stream (the reference's backend.open_controls(
// info._os_id, info.serial): stored_correction's read): the camera found again by its serial
// as a source's open finds it; the stand-in camera's own handle. Throws DepzError
// camera_not_found when the camera is gone, and the platform's open_camera_controls errors;
// nullptr: a camera without controls (the stand-in's "controls": false). src/base/sources.cpp.
std::shared_ptr<depz::platform::CameraControls> open_own_camera_controls(const depz_camera &c);

namespace depz::base {
// Runs fn on p's worker between two frames as Python's Pipeline._submit (pipeline.cpp):
// command is the reference's command class (SeekCommand, SetScopedControlCommand, ...),
// timeout_s its timeout (depz_pipeline::kCommandTimeoutFastS / SlowS). A pipeline that
// does not run: DEPZ_E_INVALID_STATE "pipeline is not running" (the caller decides whether
// to apply on its own thread instead). On the worker itself: fn at once.
depz_status run_on_worker(depz_pipeline *p, const char *command, double timeout_s, std::function<void()> fn);
// The same from a thread the pipeline runs and a stop joins (the recalibration's): never waits
// for the pipeline's lock (a stop holds it while it joins that thread); a worker that has not
// started or has ended (also while the command waits): DEPZ_E_INVALID_STATE, withdrawn.
depz_status run_on_worker_from_own_thread(depz_pipeline *p, const char *command, double timeout_s,
                                          std::function<void()> fn);
// A calibration change made between frames (a calibration control, a correction,
// set_calibration): the frames in flight dropped and the canvas rebuilt at once, as the
// reference's handlers (_handle_set_calibration_control, _patch_calibration:
// _drain_inflight_for_rebuild, then _rebuild_calibration_geometry), so the calibration and
// depz_pipeline_info read right after the call have its layout. On the worker, or on a
// pipeline whose worker does not run; nothing before the canvas's first build.
depz_status rebuild_geometry(depz_pipeline *p);
// run_commands' mark of "between two frames" (depz_pipeline::running_commands), for its
// time: the value before it is put back at its end, as run_commands nests (a command whose
// frames in flight finish into a full block-policy queue serves the commands again while it
// waits: the inner one's end must not unmark the outer command still running).
struct RunningCommands {
  depz_pipeline *p;
  bool before;
  explicit RunningCommands(depz_pipeline *q) : p(q), before(q->running_commands) { p->running_commands = true; }
  ~RunningCommands() { p->running_commands = before; }
  RunningCommands(const RunningCommands &) = delete;
  RunningCommands &operator=(const RunningCommands &) = delete;
};
}  // namespace depz::base
