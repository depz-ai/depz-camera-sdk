// SPDX-License-Identifier: Apache-2.0
//
// The replay of a DEPZ recording (schema 6): Python's MkvSource. It reads the
// camera record and the tracks at open, then hands out the frames - every one in
// order ("every_frame"), or paced by a pump thread with drop-to-latest
// ("realtime") - with the calibration, the camera controls and the pipeline
// settings in force at each frame, its recorded timing, and the pauses of the
// recording skipped in pacing. contracts/recording/FORMAT.md sections 4 and 7.
//
// Pause, resume, seek, step and loop follow the rules R10-17/18 (depz/depz.h "Replay"): a pause lets no
// frame through but the one a seek or a
// step lands on; the end of a file that does not loop pauses the replay (a
// realtime one keeps its last frame in the slot); a loop's wrap is no seek.
//
// Internal: never installed. The C form is depz_source_create_recording.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#include "geometry/calibration.hpp"
#include "recording/mkv.hpp"
#include "recording/schema.hpp"
#include "sources/decode.hpp"
#include "cameras/frame_block.hpp"
#include "timing/types.hpp"
#include "timing/uvc_meta.hpp"

namespace depz::recording {

// Python's == of two JSON values (dicts by their keys, 1 == 1.0 == True).
bool py_equal(const ojson &a, const ojson &b);

struct ReplayOptions {
  bool realtime = true;  // false: every_frame
  bool loop = false;
  bool pace = true;
};

// The records logged while the file's header is read (its pre-load and its camera record): level as
// depz_log_level, the message.
using ReplayLog = std::function<void(int, const std::string &)>;

// What the recording says at one frame. A frame carries its own: a realtime replay's pump reads
// ahead (and rewinds at a loop's end as soon as the last frame is out), so the replay's state may
// already be another frame's when the reader looks at this one.
struct ReplayEpoch {
  std::shared_ptr<const geometry::Calibration> calibration;  // the base when none was built
  int64_t index = -1;                                        // active_calibration_index()
  std::optional<std::array<double, 4>> correction;
  ojson pipeline;                                            // recorded_pipeline()
};

// One recorded frame (Python: RawFrame of MkvSource).
struct ReplayFrame {
  std::string payload;
  int64_t pts_us = 0;
  int64_t sequence = 0;            // per grab
  int64_t source_frame_idx = -1;   // in the frame index
  std::optional<timing::FrameTiming> timing;
  std::optional<timing::UvcFrameTime> device;
  std::optional<timing::CameraFrameRecord> record;
  ReplayEpoch epoch;
};

// The source's description at open (Python: SourceInfo).
struct ReplayInfo {
  std::string name, serial;
  int32_t width = 0, height = 0;  // as delivered (eyes turned)
  double fps = 30.0;
  std::string clock_domain;
  std::optional<std::string> camera_family;
};

class Replay {
 public:
  // Checks the schema and reads the camera record (Python: the constructor's preload).
  // Throws DepzError (recording_needs_migration; recording_unsupported: another schema, no
  // schema tag). A file that is not there, cannot be read or holds no container (not
  // Matroska, its header cut off) is not refused here: open() and check_readable() say why.
  Replay(std::string path, ReplayOptions options, ReplayLog log = {});
  // Throws the DepzError open() would for a file it cannot open (not_found, io_error,
  // recording_unsupported, recording_needs_migration); opens nothing it keeps (Python:
  // MkvSource._check_readable, which a Pipeline without a calibration asks first).
  void check_readable() const;
  ~Replay();
  Replay(const Replay &) = delete;
  Replay &operator=(const Replay &) = delete;

  // Reads the tracks and the frame index; starts the pump of a realtime replay.
  // Throws DepzError (recording_unsupported: no video stream).
  ReplayInfo open();
  void close();
  bool is_open() const noexcept { return reader_ != nullptr; }

  // The next frame. none: the end of the file (at_eof()), paused, or nothing
  // within timeout_ms (realtime; every_frame paused: at most 50 ms).
  std::optional<ReplayFrame> grab(int32_t timeout_ms);
  bool at_eof() const noexcept { return at_eof_; }
  bool is_paused() const noexcept { return paused_; }
  // A hold beside the user's pause, which it is not (is_paused): while there is one, a realtime replay
  // hands out nothing after the frame it is at, but for the one a seek or a step lands on; the last
  // release plays on from there, at the recorded pace. Counted: one release for each. A hold that is
  // not released within its limit holds no longer (one warning in the log); its release still has to
  // come. hold is for a fan-out callback, under the pump's lock, release for any other thread.
  // Inline: libdepz_slam calls them on the source's replay, and libdepz exports neither.
  void hold(std::chrono::steady_clock::duration limit) noexcept {
    hold_ends_ = std::max(hold_ends_, std::chrono::steady_clock::now() + limit);
    holds_++;
  }
  void release() {
    std::lock_guard<std::mutex> lock(slot_mu_);
    if (--holds_ == 0) hold_ends_ = {};
    slot_cv_.notify_all();
  }
  bool loop() const noexcept { return loop_; }
  void set_loop(bool on) noexcept { loop_ = on; }

  // Every frame the pump reads, before drop-to-latest (Python: add_fanout): the
  // recorder of a pipeline on a realtime replay. Returns false for an every_frame
  // replay (no pump: the consumer feeds). An empty function removes it.
  bool set_fanout(std::function<void(const ReplayFrame &)> fn);
  // (frames read, frames dropped by drop-to-latest, frames without timing)
  std::array<int64_t, 3> counts() const;

  // Unit-test seam (tests/unit_replay_pump.cpp; nothing else sets it): the pump calls it
  // with the frame's index after it made the frame from its packet and before the frame
  // goes to the slot - the window a pause() can land in after the pump's pause check.
  // Set before open(); unset, the pump only tests it for empty.
  void set_test_frame_made(std::function<void(int64_t)> fn) { test_frame_made_ = std::move(fn); }
  // Unit-test seam (tests/unit_replay_pump.cpp): the pacing's clock - now (ns) and a sleep
  // of ns - on a test's timeline (a sleep that oversleeps). Set before open(); unset, the
  // steady clock and sleep_ns.
  void set_test_clock(std::function<int64_t()> now, std::function<void(int64_t)> sleep) {
    test_now_ = std::move(now);
    test_sleep_ = std::move(sleep);
  }

  static void sleep_ns(int64_t ns);  // the pacing's sleep

  // Python: pause(), resume().
  void pause();
  void resume();
  // To the frame at or before pts_us (Python: seek_relative_us); a paused replay
  // shows the frame it lands on. Throws DepzError invalid_state when not open.
  void seek_relative_us(int64_t pts_us);
  // To frame idx of the index exactly (Python: _seek_to_frame_idx; Replay.seek(frame=)).
  // Throws invalid_state (not open, no index), invalid_argument (outside the index).
  void seek_frame(int64_t idx);
  // One frame forward (+1) or back (-1) from the position; nothing at either end
  // (Python: step_one_forward / step_one_backward). Throws invalid_state.
  void step(int32_t direction);

  // ---- what the file says
  bool is_mono() const;
  // A one-eye mode's recording that shows the camera's right eye (cameras::shows_right_eye, by the recorded
  // camera and mode; whatever SDK made it). false before open, and with a calibration of one eye.
  bool right_eye_alone() const;
  const std::string &fourcc() const noexcept { return fourcc_; }
  const std::string &mode_slug() const noexcept { return mode_slug_; }
  double fps_target() const noexcept { return fps_target_; }
  std::optional<double> fps_measured() const noexcept { return fps_measured_; }
  size_t frame_count() const noexcept { return frame_pts_.size(); }
  const std::vector<int64_t> &frame_pts() const noexcept { return frame_pts_; }
  int64_t duration_us() const noexcept { return duration_us_; }
  // The frame index of the position: the frame handed out last or a frame seek's target; -1 before.
  int64_t current_frame() const;
  int64_t t0_monotonic_ns() const noexcept { return t0_host_ns_; }
  int64_t t0_utc_ns() const noexcept { return t0_utc_ns_; }
  const std::string &clock_domain() const noexcept { return clock_domain_; }
  // The recorded camera model's eye layout (by the recorded serial); none before open.
  const sources::EyeLayout &eye_layout() const noexcept { return eyes_; }
  // The frames as stored (before the eyes are turned).
  std::pair<int32_t, int32_t> stream_size() const noexcept { return {stream_w_, stream_h_}; }
  const std::optional<ojson> &camera_record() const noexcept { return camera_; }
  RecordingInfo recording_info() const;
  // Every track: {title: [[pts_us, packet], ...]} (Python: recording_tracks()).
  ojson tracks_json() const;
  const std::vector<std::tuple<int64_t, int64_t, int64_t>> &pauses() const noexcept { return pauses_; }
  const std::vector<std::pair<int64_t, ojson>> &calibration_history() const noexcept { return cal_history_; }

  // ---- the state at the last frame handed out (under the lock)
  // The calibration packet in force: its index in calibration_history(), -1 for the
  // base calibration (before the first packet, or a packet of the base itself).
  int64_t active_calibration_index() const;
  std::optional<std::array<double, 4>> active_correction() const;
  std::shared_ptr<const geometry::Calibration> base_calibration() const;
  std::shared_ptr<const geometry::Calibration> active_calibration() const;
  // The state now, in one step: after a seek (a frame has its own: ReplayFrame::epoch).
  using Epoch = ReplayEpoch;
  Epoch active_epoch() const;
  ojson recorded_camera_controls() const;
  ojson recorded_pipeline() const;

 private:
  struct Due {
    size_t index;
    std::optional<int64_t> at_ns;  // when it is due (paced); none: now
    uint64_t generation;           // pace_generation_ when it was picked
    int64_t pts_us;                // its packet's time
  };
  // The next packet; none at the end (under mu_). A loop rewinds while may_rewind,
  // which a rewind clears (a file without frames ends instead of spinning).
  std::optional<Due> pick_locked(bool &may_rewind);
  std::optional<ReplayFrame> next_every_frame(int32_t timeout_ms);  // every_frame's grab
  void reposition_locked(size_t block);      // under mu_: the position moved (no pause bypass)
  void moved(bool bypass);                   // not under mu_: drop the slot, wake the pump (+ the bypass)
  void seek_frame_locked(size_t idx);        // under mu_
  bool wait_due(const Due &due);
  void paced_out_locked(const Due &due);  // under mu_: the frame went out; after a stall it re-anchors
  int64_t clock_now() const;
  void clock_sleep(int64_t ns) const;
  ReplayFrame to_frame(size_t index);
  // The frame block in the picture (cameras/frame_block.hpp), where the recorded timing was made without it: under mu_
  void read_block(size_t index, ReplayFrame &f);
  std::optional<int64_t> camera_sequence(size_t index) const;  // the driver's count of the frame, when recorded
  void advance_to(int64_t pts_us);
  std::optional<int64_t> pace_deadline(int64_t pts_us);
  int64_t pace_due_ns(int64_t pts_us) const;
  int64_t pace_gap_ns(int64_t pts_us) const;
  void pace_reset();
  int64_t paused_between(int64_t a, int64_t b) const;
  void pump();
  void pump_frames();
  void read_record(const MkvReader &r);      // the camera record and its base calibration

  std::string path_;
  ReplayOptions opt_;
  ReplayLog log_;  // the header records (none: unset)
  bool record_read_ = false;                 // the record was read (by the constructor or an open)
  std::string recorded_mode_;                // the CAPTURE_MODE tag, read with the record ("": none)
  std::optional<ojson> camera_;
  std::shared_ptr<const geometry::Calibration> base_;
  std::unique_ptr<MkvReader> reader_;
  size_t video_ = 0;
  std::string fourcc_ = "MJPG", mode_slug_, clock_domain_ = "unknown";
  std::optional<std::string> timing_clock_domain_;
  double fps_target_ = 30.0;
  std::optional<double> fps_measured_;
  int64_t t0_host_ns_ = 0, t0_utc_ns_ = 0;
  sources::EyeLayout eyes_;
  bool shows_right_eye_ = false;  // the recorded mode's one eye (right_eye_alone)
  int32_t stream_w_ = 0, stream_h_ = 0;
  std::map<std::string, std::string> tags_;

  // the tracks
  std::vector<std::pair<std::string, std::vector<std::pair<int64_t, ojson>>>> tracks_;
  std::vector<std::pair<int64_t, ojson>> cal_history_, controls_history_, pipeline_history_;
  std::vector<bool> base_packets_;
  std::vector<std::shared_ptr<const geometry::Calibration>> built_;  // per calibration packet (null: not built)
  std::vector<bool> unbuildable_;
  const cameras::frame_block::Family *block_family_ = nullptr;  // the recorded camera's firmware writes blocks
  std::optional<timing::TimingModel> block_model_;
  bool block_stereo_ = true;
  cameras::frame_block::PictureBlocks blocks_;
  std::optional<size_t> blocks_at_;  // the frame blocks_ was given last
  std::map<int64_t, std::tuple<timing::FrameTiming, std::optional<timing::UvcFrameTime>,
                               std::optional<timing::CameraFrameRecord>>> frame_timing_;
  std::vector<std::tuple<int64_t, int64_t, int64_t>> pauses_;
  std::vector<int64_t> frame_pts_;
  std::vector<size_t> frame_block_;          // frame index -> its block
  int64_t duration_us_ = 0;

  // the position
  mutable std::mutex mu_;
  size_t next_ = 0;
  int64_t sequence_ = 0;
  int64_t current_idx_ = -1;
  int64_t active_index_ = -1;
  std::shared_ptr<const geometry::Calibration> active_;
  std::optional<std::array<double, 4>> active_correction_;
  ojson current_controls_ = ojson::object(), current_pipeline_ = ojson::object();
  std::atomic<bool> at_eof_{false};
  std::atomic<bool> paused_{false};
  int holds_ = 0;                            // hold / release (slot_mu_)
  std::chrono::steady_clock::time_point hold_ends_{};  // the latest limit of them (slot_mu_)
  std::atomic<bool> bypass_{false};          // one frame through a pause or a hold (a seek, a step)
  std::atomic<bool> loop_{false};
  // pacing
  std::optional<int64_t> pace_t0_wall_ns_, pace_t0_pts_us_;    // the pacing clock's start
  std::optional<int64_t> pace_out_wall_ns_, pace_out_pts_us_;  // the frame that went out last
  std::atomic<uint64_t> pace_generation_{0};
  // the pump (realtime)
  std::thread pump_;
  std::atomic<bool> stop_{false};
  std::mutex slot_mu_;
  std::condition_variable slot_cv_;
  std::optional<ReplayFrame> latest_;
  std::optional<uint64_t> slot_generation_;  // pace_generation_ of the last frame put in the slot (slot_mu_)
  bool pump_exited_ = false;
  std::exception_ptr pump_error_;  // what ended the pump (slot_mu_); given by grab
  std::function<void(const ReplayFrame &)> fanout_;  // under slot_mu_
  std::function<void(int64_t)> test_frame_made_;     // the unit-test seam (set before open)
  std::function<int64_t()> test_now_;                // the pacing clock's seam (set before open)
  std::function<void(int64_t)> test_sleep_;
  std::atomic<int64_t> read_{0}, dropped_{0}, untimed_{0};
};

}  // namespace depz::recording
