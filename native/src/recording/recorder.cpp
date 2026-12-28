// SPDX-License-Identifier: Apache-2.0
//
// The writer of DEPZ recordings: see recorder.hpp. Python:
// depz_camera_sdk.recording.recorder.
#include "recording/recorder.hpp"

#include <chrono>
#include <filesystem>

#include "common/abi.hpp"
#include "common/u8path.hpp"
#include "recording/replay.hpp"
#include "sources/decode.hpp"
#include "timing/timing_data.hpp"
#include "common/thread_name.hpp"

namespace depz::recording {

using depz::detail::DepzError;

namespace {
constexpr int64_t kMinStepUs = 1000;  // two frames of a file are never closer: its times are milliseconds
constexpr double kTickS = 1.0;  // the once-a-second packets (stats, recalibration while it runs)

ojson opt_u32(const std::optional<uint32_t> &v) { return v ? ojson(*v) : ojson(nullptr); }
ojson opt_i64(const std::optional<int64_t> &v) { return v ? ojson(*v) : ojson(nullptr); }
}  // namespace

std::string timing_model_tag() {
  return std::to_string(timing::kTimingVersion) + ":" + timing::kTimingSha256;
}

std::optional<ojson> timing_packet(const RecFrame &raw, const std::string &clock_domain) {
  if (!raw.timing) return std::nullopt;
  const timing::FrameTiming &t = *raw.timing;
  ojson out = ojson::object();
  out["sequence"] = raw.sequence;
  out["exposure_start_ns"] = t.exposure_start_ns;
  out["exposure_end_ns"] = t.exposure_end_ns;
  out["exposure_ns"] = t.exposure_ns;
  out["row_time_ns"] = t.row_time_ns;
  out["timestamp_uncertainty_ns"] = t.timestamp_uncertainty_ns;
  out["exposure_uncertainty_ns"] = t.exposure_uncertainty_ns;
  out["utc_offset_ns"] = opt_i64(t.utc_offset_ns);
  out["time_source"] = t.time_source;
  out["rows"] = t.rows;
  out["gain"] = t.gain ? ojson(*t.gain) : ojson(nullptr);
  if (t.clock_domain != clock_domain) out["clock_domain"] = t.clock_domain;
  if (raw.device) {
    const timing::UvcFrameTime &d = *raw.device;
    ojson dev = ojson::object();
    dev["sequence"] = d.sequence;
    dev["buffer_ns"] = d.buffer_ns;
    dev["headers"] = d.headers;
    dev["complete"] = d.complete;
    dev["pts"] = opt_u32(d.pts);
    dev["first_data_stc"] = opt_u32(d.first_data_stc);
    dev["eof_stc"] = opt_u32(d.eof_stc);
    dev["sync_stc"] = opt_u32(d.sync_stc);
    dev["sync_host_ns"] = opt_i64(d.sync_host_ns);
    out["device"] = std::move(dev);
  }
  if (raw.record) {
    const timing::CameraFrameRecord &r = *raw.record;
    out["frame_record"] = ojson{{"frame", r.frame},
                                {"counter", r.counter},
                                {"exposure_lines", r.exposure_lines},
                                {"frame_length_lines", r.frame_length_lines}};
  }
  return out;
}

Recorder::Recorder(RecorderOptions options) : o_(std::move(options)) {
  if (!o_.camera.is_object()) throw DepzError(DEPZ_E_INVALID_ARGUMENT, "the camera record must be an object");
  if (!o_.t0_host) throw DepzError(DEPZ_E_INVALID_ARGUMENT, "t0_host is required");
  if (!o_.initial_calibration) {
    auto it = o_.camera.find("base_calibration");
    if (it != o_.camera.end() && it->is_object()) {
      ojson corr = ojson::object();
      for (auto k : kCorrectionKeys) corr[std::string(k)] = 0.0;
      o_.initial_calibration = ojson{{"cause", "start"}, {"calibration", *it}, {"correction", corr}};
    }
  }
  timing_clock_domain_ = o_.timing_clock_domain.value_or(timing::host_clock(timing::this_platform()).clock_domain);
  sdk_version_ = o_.sdk_version.value_or(DEPZ_VERSION_STRING);
  for (auto &c : o_.source_fourcc) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  // NV12 (macOS: the MJPEG the system decoded) is always written as MJPEG: the
  // recording format has no NV12 track (FORMAT.md). YUYV is written as it came
  // (no mode delivers YUYV for MJPG any more: porting.md § "macOS: the capture format").
  transcode_ = o_.source_fourcc == "NV12";
  if (o_.source_fourcc != "MJPG" && o_.source_fourcc != "YUYV" && o_.source_fourcc != "NV12")
    throw DepzError(DEPZ_E_INVALID_ARGUMENT,
                    "unsupported source fourcc " + o_.source_fourcc + "; supported: MJPG, YUYV, NV12");
}

Recorder::~Recorder() {
  bool join = false;
  {
    std::lock_guard<std::mutex> lock(mu_);
    join = thread_.joinable();
  }
  if (join) {
    try {
      stop();
    } catch (...) {
    }
  }
}

double Recorder::monotonic() {
  if (o_.monotonic) return o_.monotonic();
  return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool Recorder::is_running() const {
  std::lock_guard<std::mutex> lock(mu_);
  return running_;
}
bool Recorder::is_paused() const {
  std::lock_guard<std::mutex> lock(mu_);
  return paused_;
}

bool Recorder::put(Item item, bool wait) {
  std::unique_lock<std::mutex> lock(mu_);
  if (queue_.size() >= o_.max_queue) {
    if (!wait || !cv_.wait_for(lock, std::chrono::seconds(1), [&] { return queue_.size() < o_.max_queue; }))
      return false;
  }
  queue_.push_back(std::move(item));
  unfinished_++;
  cv_.notify_all();
  return true;
}

void Recorder::start() {
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (running_) throw DepzError(DEPZ_E_INVALID_STATE, "recorder already running");
    if (thread_.joinable()) throw DepzError(DEPZ_E_INVALID_STATE, "a recorder records once");
  }
  // The file is created here (the reference's start()): a folder that cannot be
  // written fails now with io_error {"path", "errno"}, not frame by frame later.
  const std::filesystem::path parent = u8::path(o_.path).parent_path();
  if (!parent.empty()) {
    std::error_code ec;
    std::filesystem::create_directories(parent, ec);
    if (ec)
      throw DepzError(DEPZ_E_IO_ERROR, "cannot create the recording " + o_.path + ": " + ec.message(),
                      "{\"path\": " + depz::detail::json_string(o_.path) + ", \"errno\": " +
                          std::to_string(ec.value()) + "}");
  }
  open_container();
  mux_failures_ = 0;
  std::lock_guard<std::mutex> lock(mu_);
  error_.reset();
  running_ = true;
  thread_ = std::thread([this] { loop(); });
}

void Recorder::feed(RecFrame frame) {
  // One lock for the check and the queueing: a pause's mark comes after every frame let through.
  std::lock_guard<std::mutex> lock(mu_);
  if (!running_ || paused_) return;
  while (!late_.empty() && queue_.size() < o_.max_queue) {
    queue_.push_back(std::move(late_.front()));
    late_.pop_front();
    unfinished_++;
  }
  if (queue_.size() < o_.max_queue) {
    queue_.push_back(std::move(frame));
    unfinished_++;
  } else {
    dropped_++;
  }
  cv_.notify_all();
}

void Recorder::fail(depz_status code, std::string message) {
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (!running_) return;
  }
  put(Fail{code, std::move(message)}, true);
}

void Recorder::count_drop() {
  std::lock_guard<std::mutex> lock(mu_);
  dropped_++;
}

void Recorder::write_calibration(const ojson &packet, int64_t pts_us) {
  Packet item{"calibration", recording_json(packet), pts_us};
  std::lock_guard<std::mutex> lock(mu_);
  if (!running_) return;
  if (!late_.empty() || queue_.size() >= o_.max_queue) {  // never lost: the frames after it are in its force
    late_.push_back(std::move(item));
    return;
  }
  queue_.push_back(std::move(item));
  unfinished_++;
  cv_.notify_all();
}

void Recorder::note_controls() {
  std::lock_guard<std::mutex> lock(mu_);
  want_controls_ = true;
}
void Recorder::note_pipeline() {
  std::lock_guard<std::mutex> lock(mu_);
  want_pipeline_ = true;
}

void Recorder::pause() {
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (paused_) return;
    paused_ = true;
    if (!running_) return;
  }
  if (!put(Mark{true}, true)) {
    std::lock_guard<std::mutex> lock(mu_);
    metadata_dropped_++;
  }
}

void Recorder::resume() {
  {
    std::lock_guard<std::mutex> lock(mu_);
    if (!paused_) return;
    if (!running_) {
      paused_ = false;
      return;
    }
  }
  const bool marked = put(Mark{false}, true);  // before the first frame
  std::lock_guard<std::mutex> lock(mu_);
  if (!marked) metadata_dropped_++;
  paused_ = false;
}

void Recorder::wait_idle() {
  std::unique_lock<std::mutex> lock(mu_);
  idle_cv_.wait(lock, [&] { return unfinished_ == 0; });
}

RecordingResult Recorder::stop() {
  {
    std::unique_lock<std::mutex> lock(mu_);
    if (!thread_.joinable()) throw DepzError(DEPZ_E_INVALID_STATE, "recorder not running");
    queue_.push_back(Stop{});  // never lost: the writer must end
    unfinished_++;
    cv_.notify_all();
  }
  thread_.join();
  std::lock_guard<std::mutex> lock(mu_);
  running_ = false;
  RecordingResult r;
  r.path = o_.path;
  r.frames = frames_written_;
  r.bytes = bytes_written_;
  r.duration_s = static_cast<double>(duration_us_) / 1000000.0;
  r.dropped = dropped_;
  r.width = o_.width;
  r.height = o_.height;
  r.capture_mode = o_.capture_mode;
  r.error = error_;
  return r;
}

RecordingStatus Recorder::status() const {
  std::lock_guard<std::mutex> lock(mu_);
  RecordingStatus s;
  s.is_recording = running_;
  s.path = o_.path;
  s.frames_written = frames_written_;
  s.bytes_written = bytes_written_;
  s.dropped = dropped_;
  s.duration_s = static_cast<double>(duration_us_) / 1000000.0;
  s.is_paused = paused_;
  s.width = o_.width;
  s.height = o_.height;
  s.capture_mode = o_.capture_mode;
  s.error = error_;
  return s;
}

// ---- the writer thread -------------------------------------------------------------

void Recorder::loop() {
  const depz::threads::Named thread_name(depz::threads::kRecorder);
  try {
    loop_inner();
  } catch (const std::exception &e) {
    std::lock_guard<std::mutex> lock(mu_);
    error_ = std::string("DepzError: ") + e.what();
    running_ = false;
    // what is left: taken, so that wait_idle and stop return
    unfinished_ = 0;
    queue_.clear();
    idle_cv_.notify_all();
  }
  writer_.reset();
}

void Recorder::open_container() {
  MkvVideo v;
  if (o_.source_fourcc == "MJPG" || transcode_) {
    v.codec_id = "V_MJPEG";
  } else {
    v.codec_id = "V_UNCOMPRESSED";
    v.fourcc = "YUY2";
  }
  v.width = o_.width;
  v.height = o_.height;
  std::vector<std::string> titles(kTracks.begin(), kTracks.end());
  writer_ = std::make_unique<MkvWriter>(o_.path, v, titles, std::string("libdepz ") + DEPZ_VERSION_STRING);
  writer_->add_attachment(std::string(kCameraAttachment), "application/json", recording_json(o_.camera, 2));
}

// One more failed write in a row; at kMaxMuxFailures the recording fails (thrown out of
// the writer loop: error set, the writer stops; stop() still collects the result).
void Recorder::mux_failed(const std::exception &e) {
  if (++mux_failures_ >= kMaxMuxFailures)
    throw DepzError(DEPZ_E_IO_ERROR,
                    "the recording cannot be written (" + std::to_string(mux_failures_) +
                        " writes failed in a row): " + e.what(),
                    "{\"path\": " + depz::detail::json_string(o_.path) + "}");
}

void Recorder::loop_inner() {
  while (true) {
    Item item;
    {
      std::unique_lock<std::mutex> lock(mu_);
      cv_.wait(lock, [&] { return !queue_.empty(); });
      item = std::move(queue_.front());
      queue_.pop_front();
      cv_.notify_all();  // room for a waiting put
    }
    const bool stop = std::holds_alternative<Stop>(item);
    if (!stop) dispatch(item);
    {
      std::lock_guard<std::mutex> lock(mu_);
      unfinished_--;
      if (unfinished_ == 0) idle_cv_.notify_all();
    }
    if (stop) break;
  }
  // what is left after the stop: written
  while (true) {
    Item item;
    {
      std::lock_guard<std::mutex> lock(mu_);
      if (queue_.empty()) break;
      item = std::move(queue_.front());
      queue_.pop_front();
    }
    if (!std::holds_alternative<Stop>(item)) dispatch(item);
    std::lock_guard<std::mutex> lock(mu_);
    unfinished_--;
    if (unfinished_ == 0) idle_cv_.notify_all();
  }
  std::deque<Item> late;
  {
    std::lock_guard<std::mutex> lock(mu_);
    late.swap(late_);
  }
  for (Item &item : late) dispatch(item);
  if (started_) write_stats();  // the counters at the end
  writer_->close();
  writer_.reset();
}

void Recorder::dispatch(Item &item) {
  if (auto *p = std::get_if<Packet>(&item)) {
    if (!started_) early_.push_back(std::move(*p));  // written at time 0 with the first frame
    else mux(p->track, packet_time(p->pts_us), p->payload);
    return;
  }
  if (auto *f = std::get_if<Fail>(&item)) throw DepzError(f->code, f->message);
  if (auto *m = std::get_if<Mark>(&item)) {
    if (!started_) return;  // nothing recorded yet: nothing paused
    if (m->paused) {
      resume_pending_ = false;
      mux("recording", last_rel_us_, recording_json(ojson{{"paused", true}}));
    } else {
      resume_pending_ = true;
    }
    return;
  }
  auto &raw = std::get<RecFrame>(item);
  // the counters' base at the first frame: read before the frame counts as written (a
  // caller that waits for it may let the source read the next one)
  if (!started_) stats_base_ = source_counts();
  if (!mux_frame(raw)) return;
  const int64_t rel = last_rel_us_;
  if (!started_) {  // the first frame written (one before it may have failed)
    write_start();
    started_ = true;
  }
  if (resume_pending_) {
    resume_pending_ = false;
    mux("recording", rel, recording_json(ojson{{"paused", false}}));
  }
  after_frame(rel);
}

void Recorder::write_tags(const RecFrame &raw) {
  const std::optional<int64_t> t0_host = o_.t0_host();
  if (!t0_host)  // a source that does not know its anchor: not the library's fault
    throw DepzError(DEPZ_E_UNAVAILABLE, "the source's clock anchor (t0_monotonic_ns) is not known at the first frame",
                    R"({"missing": "t0_monotonic_ns"})");
  const std::optional<int64_t> t0_utc = o_.t0_utc ? o_.t0_utc() : std::nullopt;
  writer_->set_tag("RECORDING_SCHEMA_VERSION", std::to_string(kSchema));
  if (!o_.capture_mode.empty()) writer_->set_tag("CAPTURE_MODE", o_.capture_mode);
  writer_->set_tag("CLOCK_DOMAIN", o_.clock_domain.empty() ? "unknown" : o_.clock_domain);
  timing_clock_domain_ = raw.timing ? raw.timing->clock_domain : timing_clock_domain_;
  writer_->set_tag("TIMING_CLOCK_DOMAIN", timing_clock_domain_);
  writer_->set_tag("T0_HOST_NS", std::to_string(*t0_host + raw.pts_us * 1000));
  int64_t utc;
  if (t0_utc) {
    utc = *t0_utc + raw.pts_us * 1000;
  } else if (o_.wall_ns) {
    utc = o_.wall_ns();
  } else {
    utc = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::system_clock::now().time_since_epoch())
              .count();
  }
  writer_->set_tag("T0_UTC_NS", std::to_string(utc));
  writer_->set_tag("SDK_VERSION", sdk_version_);
  writer_->set_tag("TIMING_MODEL", timing_model_tag());
}

void Recorder::write_start() {
  if (o_.initial_calibration) mux("calibration", 0, recording_json(*o_.initial_calibration));
  for (const Packet &p : early_) mux(p.track, 0, p.payload);
  early_.clear();
  const ojson controls = o_.initial_controls ? *o_.initial_controls : (o_.controls ? o_.controls() : ojson::object());
  write_changed("camera_controls", 0, controls);
  write_changed("pipeline", 0, o_.pipeline ? o_.pipeline() : ojson::object());
  {
    std::lock_guard<std::mutex> lock(mu_);
    want_controls_ = want_pipeline_ = false;
  }
  write_recalibration(0);
  last_tick_ = last_recal_tick_ = monotonic();
}

void Recorder::after_frame(int64_t rel) {
  bool controls = false, pipeline = false;
  {
    std::lock_guard<std::mutex> lock(mu_);
    std::swap(controls, want_controls_);
    std::swap(pipeline, want_pipeline_);
  }
  if (controls) write_changed("camera_controls", rel, o_.controls ? o_.controls() : ojson::object());
  if (pipeline) write_changed("pipeline", rel, o_.pipeline ? o_.pipeline() : ojson::object());
  write_recalibration(rel);
  const double now = monotonic();
  if (now - last_tick_ >= kTickS) {
    last_tick_ = now;
    write_stats();
  }
}

void Recorder::write_changed(const std::string &track, int64_t rel, const ojson &value) {
  if (value.is_null() || value.empty()) return;
  const std::string payload = recording_json(value);
  auto it = last_.find(track);
  if (it != last_.end() && it->second == payload) return;
  last_[track] = payload;
  mux(track, rel, payload);
}

void Recorder::write_recalibration(int64_t rel) {
  if (!o_.recalibration) return;
  std::optional<std::pair<ojson, ojson>> got;
  try {
    got = o_.recalibration();
  } catch (const std::exception &) {
    return;  // the reference logs it
  }
  if (!got) return;
  const ojson &config = got->first;
  const ojson &state = got->second;
  const double now = monotonic();
  const bool changed = !last_recal_config_ || !py_equal(config, *last_recal_config_);
  auto mode = config.find("mode");
  const bool off = mode != config.end() && mode->is_string() && mode->get<std::string>() == "off";
  if (off && !last_recal_config_) return;  // off from the start: no track
  const std::string state_json = recording_json(state);
  auto last = last_.find("recalibration");
  if (!changed && (off || now - last_recal_tick_ < kTickS || (last != last_.end() && last->second == state_json)))
    return;
  last_["recalibration"] = state_json;
  last_recal_config_ = config;
  last_recal_tick_ = now;
  ojson packet = ojson::object();
  if (changed) packet["config"] = config;
  for (auto it = state.begin(); it != state.end(); ++it) packet[it.key()] = it.value();
  mux("recalibration", rel, recording_json(packet));
}

std::array<int64_t, 3> Recorder::source_counts() {
  if (!o_.stats) return {0, 0, 0};
  try {
    return o_.stats();
  } catch (const std::exception &) {
    return stats_base_.value_or(std::array<int64_t, 3>{0, 0, 0});
  }
}

void Recorder::write_stats() {
  const std::array<int64_t, 3> base = stats_base_.value_or(std::array<int64_t, 3>{0, 0, 0});
  const std::array<int64_t, 3> now = source_counts();
  ojson value = ojson::object();
  for (size_t k = 0; k < 3; k++) value[std::string(kStatsFields[k])] = std::max<int64_t>(0, now[k] - base[k]);
  {
    std::lock_guard<std::mutex> lock(mu_);
    value["writer_dropped"] = dropped_;
    value["metadata_dropped"] = metadata_dropped_;
  }
  const std::string payload = recording_json(value);
  auto it = last_.find("stats");
  if (it == last_.end() || it->second != payload) {
    last_["stats"] = payload;
    mux("stats", last_rel_us_, payload);
  }
}

void Recorder::mux(const std::string &track, int64_t rel_us, const std::string &payload) {
  for (size_t k = 0; k < kTracks.size(); k++) {
    if (kTracks[k] != track) continue;
    try {
      writer_->write_subtitle(k, rel_us, payload);
      mux_failures_ = 0;
    } catch (const DepzError &e) {
      {
        std::lock_guard<std::mutex> lock(mu_);
        metadata_dropped_++;
      }
      mux_failed(e);
    }
    return;
  }
}

// The time in the file of a packet in force from the source's pts_us on: never before a frame
// written later than its own time (mux_frame) that came before the packet.
int64_t Recorder::packet_time(int64_t pts_us) const {
  int64_t rel_us = pts_us - *first_pts_us_ + pts_offset_us_;
  if (pts_us > last_source_us_) rel_us = std::max(rel_us, last_rel_us_ + kMinStepUs);
  else if (pts_us == last_source_us_) rel_us = last_rel_us_;
  return std::max<int64_t>(0, rel_us);
}

bool Recorder::mux_frame(const RecFrame &raw) {
  if (!first_pts_us_) {
    write_tags(raw);
    first_pts_us_ = raw.pts_us;
  }
  int64_t offset_us = pts_offset_us_;
  const bool jumped = frames_written_ > 0 && raw.pts_us < last_source_us_;
  if (jumped) {
    // The source went back in time (a looping or seeked replay): the frame follows
    // the last one by its usual step, and the jump is marked as a pause (FORMAT.md
    // 4.7: a replay's pacing skips it).
    const int64_t step = std::max(last_step_us_, kMinStepUs);
    offset_us = last_rel_us_ + step - (raw.pts_us - *first_pts_us_);
  }
  int64_t rel_us = raw.pts_us - *first_pts_us_ + offset_us;
  // A time given again (a coarse clock, a burst) is no jump: 1 ms after the last frame,
  // until the source's own times are later.
  if (frames_written_ > 0) rel_us = std::max(rel_us, last_rel_us_ + kMinStepUs);
  std::string encoded;
  const std::string *payload = &raw.payload;
  if (transcode_) {
    // NV12: a W x H*3/2 single-channel picture (Y, then CbCr); odd sizes have none
    encoded = depz::sources::nv12_to_jpeg(raw.payload, o_.width, o_.height, o_.jpeg_quality);
    const bool ok = !encoded.empty();
    if (!ok) {
      std::lock_guard<std::mutex> lock(mu_);
      dropped_++;
      return false;
    }
    payload = &encoded;
  }
  try {
    writer_->write_video(rel_us, *payload);
    mux_failures_ = 0;
  } catch (const DepzError &e) {
    {
      std::lock_guard<std::mutex> lock(mu_);
      dropped_++;
    }
    mux_failed(e);
    return false;
  }
  {
    std::lock_guard<std::mutex> lock(mu_);
    frames_written_++;
    bytes_written_ += static_cast<int64_t>(payload->size());
    duration_us_ = std::max(duration_us_, rel_us);
  }
  if (jumped) {
    if (!resume_pending_) mux("recording", last_rel_us_, recording_json(ojson{{"paused", true}}));  // (a pause of the user's is noted already)
    resume_pending_ = true;  // written by dispatch at this frame
    pts_offset_us_ = offset_us;
  } else if (const int64_t step = raw.pts_us - last_source_us_;
             frames_written_ > 1 && !resume_pending_ && step > 0 && step < 1000000) {  // (a pause is no step)
    last_step_us_ = step;
  }
  last_rel_us_ = rel_us;
  last_source_us_ = raw.pts_us;
  if (auto rec = timing_packet(raw, timing_clock_domain_)) mux("frame_timing", rel_us, recording_json(*rec));
  return true;
}

}  // namespace depz::recording
