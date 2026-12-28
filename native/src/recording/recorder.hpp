// SPDX-License-Identifier: Apache-2.0
//
// The writer of DEPZ recordings (schema 6, contracts/recording/FORMAT.md):
// Python's MkvRecorder, a straight port. feed() and the write_* / note_*
// calls only enqueue; one writer thread muxes everything in order. When the
// queue is full a frame is dropped and counted (stats writer_dropped). The
// providers (controls, pipeline, recalibration, the source's counters) are asked
// on the writer thread.
//
// Internal: never installed. The C form is depz_recording_* (the pipeline drives it).
#pragma once

#include <array>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <variant>

#include <depz/depz.h>

#include "recording/mkv.hpp"
#include "recording/schema.hpp"
#include "timing/types.hpp"
#include "timing/uvc_meta.hpp"

namespace depz::recording {

// One frame as fed (Python: RawFrame).
struct RecFrame {
  std::string payload;
  int64_t pts_us = 0;  // source-local
  int64_t sequence = 0;
  std::optional<timing::FrameTiming> timing;
  std::optional<timing::UvcFrameTime> device;
  std::optional<timing::CameraFrameRecord> record;
  std::optional<std::pair<int64_t, double>> setting;  // FrameTimer::last_setting: for the meter, not recorded
};

struct RecorderOptions {
  std::string path;
  int32_t width = 0, height = 0;
  ojson camera = ojson::object();                    // the camera.json record
  std::function<std::optional<int64_t>()> t0_host;   // the source's host clock at its pts 0
  std::function<std::optional<int64_t>()> t0_utc;    // its UTC at pts 0; empty / none: the wall clock
  std::string capture_mode;
  std::string clock_domain = "unknown";
  std::optional<std::string> timing_clock_domain;    // none: this host's
  std::optional<ojson> initial_calibration;          // none: the record's base_calibration, uncorrected
  std::function<ojson()> controls;                   // {name: value}
  std::function<ojson()> pipeline;                   // {"mono_eye"} or {}
  // (config, state) or none when unavailable; an empty function: no recalibration
  std::function<std::optional<std::pair<ojson, ojson>>()> recalibration;
  std::function<std::array<int64_t, 3>()> stats;     // frames_captured, frames_lost, packets_without_time
  std::optional<ojson> initial_controls;
  std::string source_fourcc = "MJPG";                // "MJPG", "YUYV" or "NV12" (written as MJPEG)
  int jpeg_quality = 90;
  size_t max_queue = 64;
  std::optional<std::string> sdk_version;            // none: the library's
  // the clocks (tests fix them): monotonic seconds, wall clock ns
  std::function<double()> monotonic;
  std::function<int64_t()> wall_ns;
};

struct RecordingResult {
  std::string path;
  int64_t frames = 0, bytes = 0, dropped = 0;
  double duration_s = 0;
  int32_t width = 0, height = 0;
  std::string capture_mode;
  std::optional<std::string> error;
};

struct RecordingStatus {
  bool is_recording = false, is_paused = false;
  std::string path;
  int64_t frames_written = 0, bytes_written = 0, dropped = 0;
  double duration_s = 0;
  int32_t width = 0, height = 0;
  std::string capture_mode;
  std::optional<std::string> error;
};

// The frame_timing packet of a frame (none without timing); clock_domain: the file's.
std::optional<ojson> timing_packet(const RecFrame &raw, const std::string &clock_domain);
// The TIMING_MODEL tag: "<version>:<sha256>" of contracts/camera-timing/timing.json.
std::string timing_model_tag();

class Recorder {
 public:
  explicit Recorder(RecorderOptions options);
  ~Recorder();
  Recorder(const Recorder &) = delete;
  Recorder &operator=(const Recorder &) = delete;

  void start();  // invalid_state when running
  void feed(RecFrame frame);
  void write_calibration(const ojson &packet, int64_t pts_us);
  void note_controls();
  void note_pipeline();
  void pause();
  void resume();
  RecordingResult stop();  // invalid_state when not started
  RecordingStatus status() const;
  bool is_running() const;
  bool is_paused() const;
  // Until the writer has taken and muxed everything queued (Python: queue.join()).
  void wait_idle();
  // A frame the writer could not keep up with (what feed counts on a full queue).
  void count_drop();
  // The recording fails with this (a program's source that gave no bytes for a frame):
  // its writer stops as on a write failure, the result's error says it.
  void fail(depz_status code, std::string message);

 private:
  struct Packet {
    std::string track, payload;
    int64_t pts_us;
  };
  struct Mark {
    bool paused;
  };
  struct Stop {};
  struct Fail {
    depz_status code;
    std::string message;
  };
  using Item = std::variant<RecFrame, Packet, Mark, Stop, Fail>;

  bool put(Item item, bool wait);
  void loop();
  void loop_inner();
  void dispatch(Item &item);
  void open_container();
  void mux_failed(const std::exception &e);
  // Failed writes in a row (frames or packets; the writer's thread) after which the
  // recording fails: the disk is full or gone (the reference's _MAX_MUX_FAILURES).
  static constexpr int kMaxMuxFailures = 30;
  int mux_failures_ = 0;
  void write_tags(const RecFrame &raw);
  void write_start();
  void after_frame(int64_t rel);
  void write_changed(const std::string &track, int64_t rel, const ojson &value);
  void write_recalibration(int64_t rel);
  std::array<int64_t, 3> source_counts();
  void write_stats();
  void mux(const std::string &track, int64_t rel_us, const std::string &payload);
  int64_t packet_time(int64_t pts_us) const;
  bool mux_frame(const RecFrame &raw);
  double monotonic();

  RecorderOptions o_;
  std::string timing_clock_domain_, sdk_version_;
  bool transcode_ = false;

  mutable std::mutex mu_;
  std::condition_variable cv_, idle_cv_;
  std::deque<Item> queue_;
  std::deque<Item> late_;  // calibration packets a full queue had no room for: before the next frame
  size_t unfinished_ = 0;
  std::thread thread_;
  bool running_ = false, paused_ = false;
  std::optional<std::string> error_;
  bool want_controls_ = false, want_pipeline_ = false;
  int64_t frames_written_ = 0, bytes_written_ = 0, dropped_ = 0, metadata_dropped_ = 0, duration_us_ = 0;

  // writer thread
  std::unique_ptr<MkvWriter> writer_;
  std::optional<int64_t> first_pts_us_;  // the recording's time 0 (in the tags)
  bool started_ = false;                 // a frame is written, and the start packets with it
  int64_t last_rel_us_ = 0, last_source_us_ = 0;  // the last frame's time in the file, and the source's own
  // A source that goes back in time (a looping or seeked replay) is moved on by this
  // much: written time only increases; the jump is marked as a pause.
  int64_t pts_offset_us_ = 0, last_step_us_ = 0;  // (the source's last step, < 1 s, not over a pause)
  bool resume_pending_ = false;
  double last_tick_ = 0, last_recal_tick_ = 0;
  std::map<std::string, std::string> last_;
  std::optional<ojson> last_recal_config_;
  std::optional<std::array<int64_t, 3>> stats_base_;
  std::vector<Packet> early_;
};

}  // namespace depz::recording
