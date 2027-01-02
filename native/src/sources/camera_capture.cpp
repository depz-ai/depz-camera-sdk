// SPDX-License-Identifier: Apache-2.0
//
// A live camera's capture: see camera_capture.hpp. Python:
// sources/camera_source.py (_pump_frames, _time_frame, _next_frame_no).
#include "sources/camera_capture.hpp"

#include "sources/decode.hpp"
#include "sources/exposure_control.hpp"
#include "sources/white_balance.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <iterator>
#include <thread>

#include <nlohmann/json.hpp>

#include "common/abi.hpp"
#include "timing/exposure_model.hpp"
#include "timing/host_clock.hpp"
#include "platform/camera_controls.hpp"
#include "platform/avf_rules.hpp"
#include "platform/capture_stream.hpp"
#include "timing/exposure_model.hpp"
#include "timing/host_clock.hpp"
#include "timing/uvc_meta.hpp"
#include "common/thread_name.hpp"

namespace depz::sources {

using depz::detail::DepzError;

namespace {
// Consecutive frames without their camera-clock record after which the metadata
// stream is given up, once a record came; before the first one, a longer allowance.
// (read only where there is a camera clock: Linux's UVC metadata)
[[maybe_unused]] constexpr int64_t kClockMissesMax = 30;
[[maybe_unused]] constexpr int64_t kClockMissesBeforeFirst = 300;
constexpr int64_t kUtcRefreshNs = 5000000000;  // the host -> UTC offset is taken again this often
constexpr int64_t kCutLogNs = 10000000000;    // a line about cut JPEGs at most this often

}  // namespace

int64_t host_clock_ns() { return depz::timing::host_clock_ns(); }

int64_t utc_offset_ns() {
  std::optional<std::pair<int64_t, int64_t>> best;
  for (int i = 0; i < 3; i++) {
    const int64_t a = host_clock_ns();
    const int64_t u = std::chrono::duration_cast<std::chrono::nanoseconds>(
                          std::chrono::system_clock::now().time_since_epoch())
                          .count();
    const int64_t b = host_clock_ns();
    if (!best || b - a < best->first) best = std::make_pair(b - a, u - (a + b) / 2);
  }
  return best->second;
}

namespace {
const ListedCamera *listed_as(const std::string &serial, const std::vector<ListedCamera> &listed) {
  auto lower = [](std::string t) {
    for (char &ch : t)
      if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    return t;
  };
  const std::string want = lower(serial);
  for (const ListedCamera &d : listed)
    if (lower(d.serial) == want) return &d;
  return nullptr;
}
}  // namespace

std::optional<std::string> usb_port_of(const std::string &serial, const std::vector<ListedCamera> &listed) {
  const ListedCamera *d = listed_as(serial, listed);
  return d != nullptr ? d->usb_port : std::nullopt;
}

std::string resolve_camera_os_id(const std::string &serial, const std::string &bound,
                                 const std::function<std::vector<ListedCamera>()> &list) {
  if (serial.empty()) return bound;
  std::vector<ListedCamera> devices;
  try {
    devices = list();
  } catch (const std::exception &) {
    // no log here
    return bound;
  }
  if (const ListedCamera *d = listed_as(serial, devices)) return d->os_id;
  throw DepzError(DEPZ_E_CAMERA_NOT_FOUND, "camera " + serial + " is not attached",
                  "{\"serial\": " + depz::detail::json_string(serial) + "}");
}

std::string resolve_port_os_id(const std::string &usb_port,
                               const std::function<std::optional<std::string>()> &find) {
  if (std::optional<std::string> os_id = find()) return *os_id;
  throw DepzError(DEPZ_E_CAMERA_NOT_FOUND, "no capture device is on the USB port " + usb_port,
                  "{\"usb_port\": " + depz::detail::json_string(usb_port) + "}");
}

CameraCapture::CameraCapture(CaptureOptions o) : o_(std::move(o)), fanout_(o_.fanout) {}

CameraCapture::~CameraCapture() { close(); }

void CameraCapture::open() {
  if (is_open()) throw DepzError(DEPZ_E_INVALID_STATE, "the capture is open");
  platform::StreamRequest req;
  req.os_id = o_.node;
  req.fourcc = o_.fourcc;
  req.width = o_.width;
  req.height = o_.height;
  req.fps = o_.fps;
  req.serial = o_.serial;
  req.mode_slug = o_.mode_slug;
  // the camera's own frame records are read as they are BEFORE the stream starts: the first
  // poll then reads only the stream's (closed with this function's records if the open fails)
  std::unique_ptr<FrameRecords> records = open_records();
  timing_written_ = false;
  try {
    stream_ = o_.open_stream ? o_.open_stream(req) : platform::open_capture_stream(req);
  } catch (const DepzError &e) {
    // CameraSource._open_container: the stream's refusal names the camera (its serial, else
    // its os_id) before the system's words, and its details carry the serial
    nlohmann::ordered_json details = nlohmann::ordered_json::parse(e.details(), nullptr, false);
    if (!details.is_object()) details = nlohmann::ordered_json::object();
    details["serial"] = o_.serial;
    std::string why = e.what();
    if (e.code() == DEPZ_E_USB_BANDWIDTH)  // the system says it does not fit: who is there already
      if (const std::optional<platform::BusLoad> bus = bus_load(); bus && !bus->others.empty()) {
        why += ": " + bus->names(false) + (bus->others.size() == 1 ? " uses" : " use") + " the same USB bus";
        details["shares_bus_with"] = nlohmann::ordered_json::parse(bus->others_json());
      }
    throw DepzError(e.code(), "camera " + (o_.serial.empty() ? o_.node : o_.serial) + ": " + why, details.dump());
  }
  capture_w_ = stream_->width();
  capture_h_ = stream_->height();
  if (o_.log && (capture_w_ != o_.width || capture_h_ != o_.height))
    o_.log(DEPZ_LOG_WARNING, "camera " + (o_.serial.empty() ? o_.node : o_.serial) + ": asked for " +
                                 std::to_string(o_.width) + "x" + std::to_string(o_.height) + ", the system gives " +
                                 std::to_string(capture_w_) + "x" + std::to_string(capture_h_));
  // What the camera sends: the mode's fourcc, unless the system chose another
  // format of the same size and rate (macOS); the timing model follows it.
  fourcc_ = stream_->fourcc();
  clock_domain_ = stream_->clock_domain();
  host_clock_ts_ = clock_domain_ == "linux_monotonic";
  // the frame timer of the family and mode (rows: the captured frame's)
  const std::optional<int64_t> period =
      o_.fps > 0 ? std::optional<int64_t>(static_cast<int64_t>(1e9 / o_.fps)) : std::nullopt;
  // macOS's NV12 is the camera's MJPG decoded by the system: the timing model of what is on the wire
  timer_ = std::make_shared<timing::FrameTimer>(o_.camera_family, platform::avf::wire_fourcc(fourcc_), capture_h_,
                                                o_.stereo, period, timing::this_platform(),
                                                timing::host_clock(timing::this_platform()).clock_domain);
  clock_misses_ = 0;
  clock_matched_ = false;
  blocks_ = {};
  has_block_ = false;
  frame_no_ = -1;
  frame_no_pts_ns_.reset();
  // the camera clock beside the stream (the pairing needs the frames' times on the host clock)
  if (o_.camera_clock && timer_->model() && (host_clock_ts_ || clock_domain_ == "macos_mach")) {
    try {
      clock_ = o_.open_frame_clock ? o_.open_frame_clock(o_.node) : platform::open_frame_clock(o_.node);
    } catch (const DepzError &e) {
      clock_.reset();  // busy or not a metadata node: frames are timed by their arrival
      if (o_.log)
        o_.log(DEPZ_LOG_WARNING, "camera clock unavailable for " + o_.node +
                                     ": frames are timed by their arrival (" + e.what() + ")");
    }
  }
  // else the one read by command, from the first frame after the open is done: a request without an answer
  // would hold up the stream's start and the open's own controls (Windows sends them after it)
  command_clock_held_ = o_.hold_command_clock;
  command_clock_due_ = !clock_ && o_.open_command_clock && timer_->model() && timer_->model()->next_offset_ns;
  utc_offset_ns_ = o_.utc_offset_ns ? o_.utc_offset_ns() : utc_offset_ns();
  utc_taken_ns_ = now_ns();
  {
    std::shared_ptr<platform::CameraControls> c;
    {
      std::lock_guard<std::mutex> lock(mu_);
      c = controls_;
    }
    if (c) seed_controls(*c);  // the controls were given before the open
  }
  make_record_poller(std::move(records));
  {
    std::lock_guard<std::mutex> lock(mu_);
    latest_.reset();
    pump_error_.reset();
    // pts_us goes on across a reopen: its origin stays (R10-15); the UTC of
    // pts_us = 0 is taken again at this stream's first frame
    if (!t0_monotonic_ns_) t0_monotonic_ns_ = o_.t0_monotonic_ns;
    t0_utc_ns_.reset();
    clock_open_ = clock_ != nullptr;
    grabbed_ = dropped_ = without_time_ = 0;
    headerless_ = false;
    damage_.reset();
    damaged_in_a_row_ = damage_judged_ns_ = 0;
    right_eye_ = RightEyeCheck::Verdict::open;
  }
  sequence_ = o_.frames_read_before - o_.frames_skipped_before;  // the frames' sequence goes on across a reopen
  next_poll_ns_ = now_ns() + o_.exposure_poll_ns;
  stop_ = false;
  pump_ = std::thread([this] { pump(); });
}

std::optional<CameraCapture::NoFirstFrame> CameraCapture::no_first_frame(int32_t timeout_ms) {
  std::unique_lock<std::mutex> lock(mu_);
  cv_.wait_for(lock, std::chrono::milliseconds(timeout_ms),
               [&] { return latest_.has_value() || pump_error_.has_value() || stop_.load() || headerless_; });
  if (latest_ || grabbed_ > 0 || headerless_) return std::nullopt;  // (headerless: the camera sends)
  if (pump_error_) return NoFirstFrame{false, pump_error_->second};
  return NoFirstFrame{true, "no frame within " + std::to_string(timeout_ms) + " ms"};
}

RightEyeCheck::Verdict CameraCapture::right_eye(int32_t timeout_ms) {
  std::unique_lock<std::mutex> lock(mu_);
  cv_.wait_for(lock, std::chrono::milliseconds(timeout_ms), [&] {
    return right_eye_ != RightEyeCheck::Verdict::open || pump_error_.has_value() || stop_.load() || headerless_;
  });
  // nobody acts on a later verdict: the pictures go out without one
  if (right_eye_ == RightEyeCheck::Verdict::open) right_eye_ = RightEyeCheck::Verdict::unknown;
  return right_eye_;
}

namespace {
// The settle pauses of both stacks: 5.0 s in all.
// (Windows: the open and the find; macOS: the find; [[maybe_unused]] elsewhere, where Clang warns of an unused constant)
[[maybe_unused]] constexpr int kSettlePausesMs[] = {250, 500, 1000, 1250, 2000};
}  // namespace

OpenRetry platform_open_retry() {
  OpenRetry r;
#if defined(_WIN32)
  r.pauses_ms.assign(std::begin(kSettlePausesMs), std::end(kSettlePausesMs));
#endif
  return r;
}

bool settling_refusal(int code, const std::string &details_json) {
  if (code == DEPZ_E_CAMERA_NOT_FOUND) return true;
  if (code != DEPZ_E_IO_ERROR) return false;
  const nlohmann::json d = nlohmann::json::parse(details_json, nullptr, false);
  return d.is_object() && d.contains("reason") && d["reason"] == "flash_read_failed";
}

OpenRetry platform_find_retry() {
  OpenRetry r;
#if defined(_WIN32) || defined(__APPLE__)
  r.pauses_ms.assign(std::begin(kSettlePausesMs), std::end(kSettlePausesMs));
#endif
  return r;
}

namespace {
constexpr int32_t kRightEyeWaitMs = 3000;
}

std::unique_ptr<CameraCapture> open_capture(const std::function<CaptureOptions()> &options, const OpenRetry &retry,
                                            const std::function<void(depz_log_level, const std::string &)> &log,
                                            const std::function<void(CameraCapture &)> &after_open,
                                            const std::function<bool(int)> &again) {
  int right_eye_restarts = 0;
  auto finish = [&](std::unique_ptr<CameraCapture> cap) {
    if (after_open) {
      try {
        after_open(*cap);
      } catch (...) {
        cap->close();
        throw;
      }
    }
    cap->set_opening(false);  // the open returns: a stop from now on is the stream's end
    return cap;
  };
  for (size_t attempt = 0;; attempt++) {
    try {
      auto cap = std::make_unique<CameraCapture>(options());
      cap->set_opening(true);
      cap->open();
      if (cap->options().check_right_eye) {
        // (a start takes up to 0.9 s; without a verdict the stream is taken as any other)
        const RightEyeCheck::Verdict v = cap->right_eye(kRightEyeWaitMs);
        if (v == RightEyeCheck::Verdict::dead) {
          const std::string of = "camera " + cap->options().serial;
          cap->close();
          if (right_eye_restarts == kRightEyeRestarts)
            throw DepzError(DEPZ_E_NO_FRAMES,
                            of + ": its right eye sends no picture in " + cap->options().mode_slug + ", also after " +
                                std::to_string(right_eye_restarts) + " more starts: start again, or use 30 pictures a second",
                            "{\"serial\": " + depz::detail::json_string(cap->options().serial) +
                                ", \"eye\": \"right\", \"restarts\": " + std::to_string(right_eye_restarts) + "}");
          right_eye_restarts++;
          if (log)
            log(DEPZ_LOG_WARNING, of + ": the right eye sent no picture, the stream is started again (" +
                                      std::to_string(right_eye_restarts) + " of " + std::to_string(kRightEyeRestarts) + ")");
          if (again && !again(right_eye_restarts)) throw DepzError(DEPZ_E_ABORTED, "the start was cancelled");
          attempt--;  // no failed open: the tries stay (0 - 1 + 1 == 0)
          continue;
        }
        if (v == RightEyeCheck::Verdict::unknown && log)
          log(DEPZ_LOG_INFO, "the right eye could not be judged at this start: too dark, covered, or no picture in time");
      }
      if (retry.pauses_ms.empty()) return finish(std::move(cap));
      const std::optional<CameraCapture::NoFirstFrame> none = cap->no_first_frame(retry.first_frame_ms);
      if (!none) return finish(std::move(cap));
      const std::string serial = cap->options().serial;
      cap->close();
      const std::string details = "{\"serial\": " + depz::detail::json_string(serial) +
                                  ", \"os_error\": " + depz::detail::json_string(none->reason) + "}";
      // A silent stream is tried again as a stopped one; after the last try it is no_frames
      // (the camera is there, its stream gives nothing), not camera_not_found.
      if (none->silent && attempt >= retry.pauses_ms.size())
        throw DepzError(DEPZ_E_NO_FRAMES,
                        "camera " + serial + ": its stream opened but gave no frame (" + none->reason +
                            "), also after " + std::to_string(attempt) + " more tries",
                        details);
      throw DepzError(DEPZ_E_CAMERA_NOT_FOUND,
                      "camera " + serial +
                          (none->silent ? ": its stream gave no first frame (" : ": its stream stopped before its first frame (") +
                          none->reason + ")",
                      details);
    } catch (const DepzError &e) {
      if (e.code() != DEPZ_E_CAMERA_NOT_FOUND || attempt >= retry.pauses_ms.size()) throw;
      const int ms = retry.pauses_ms[attempt];
      // INFO, "camera ... not found (...); looking again in ... s" (CameraSource.open's
      // settle loop): a camera that settles after a close is looked for again; the failed try itself
      // was already a warning (the pump's "stream stopped while it opened").
      if (log)
        log(DEPZ_LOG_INFO, std::string("camera open: ") + e.what() + "; tried again in " + std::to_string(ms) + " ms");
      if (retry.pause) retry.pause(ms);
      else std::this_thread::sleep_for(std::chrono::milliseconds(ms));
    }
  }
}

void CameraCapture::close() {
  std::shared_ptr<ExposureControl> exposure;
  std::shared_ptr<WhiteBalanceLock> white_balance;
  {
    std::lock_guard<std::mutex> lock(mu_);
    exposure = std::exchange(exposure_, nullptr);
    white_balance = std::exchange(white_balance_, nullptr);
  }
  if (exposure) exposure->close();
  if (white_balance) white_balance->finish();
  stop_ = true;
  if (pump_.joinable()) pump_.join();
  std::unique_ptr<FrameRecordPoller> poller;
  {
    std::lock_guard<std::mutex> lock(mu_);
    poller = std::move(poller_);
    controls_.reset();  // the source closes the handle itself
  }
  poller.reset();  // its thread stopped, the records closed
  has_block_ = false;
  command_clock_.reset();  // its requests end before the device's handles do
  close_clock();
  if (stream_) stream_->close();
  stream_.reset();
  std::lock_guard<std::mutex> lock(mu_);
  cv_.notify_all();
}

void CameraCapture::close_clock() {
  clock_.reset();
  std::lock_guard<std::mutex> lock(mu_);
  clock_open_ = false;
}

bool CameraCapture::has_camera_clock() const {
  std::lock_guard<std::mutex> lock(mu_);
  return clock_open_;
}

std::optional<int64_t> CameraCapture::t0_monotonic_ns() const {
  std::lock_guard<std::mutex> lock(mu_);
  return t0_monotonic_ns_;
}

std::optional<int64_t> CameraCapture::t0_utc_ns() const {
  std::lock_guard<std::mutex> lock(mu_);
  return t0_utc_ns_;
}

std::array<int64_t, 3> CameraCapture::counts() const {
  std::lock_guard<std::mutex> lock(mu_);
  return {grabbed_, dropped_, without_time_};
}

int64_t CameraCapture::now_ns() const { return o_.host_clock_ns ? o_.host_clock_ns() : host_clock_ns(); }

std::array<int64_t, 3> CameraCapture::recording_stats() const {
  const int64_t lost = timer_ ? timer_->frames_lost() : 0;
  std::lock_guard<std::mutex> lock(mu_);
  return {o_.frames_read_before + grabbed_ + cut_ + skipped_, lost + cut_ + damaged_->load(),
          o_.without_time_before + without_time_};
}

std::array<int64_t, 2> CameraCapture::skipped_at_start() const {
  std::lock_guard<std::mutex> lock(mu_);
  return {skipped_, o_.frames_skipped_before + skipped_};
}

void CameraCapture::set_fanout(std::function<void(const recording::RecFrame &)> fn) {
  std::lock_guard<std::mutex> lock(mu_);
  fanout_ = std::move(fn);
}

int64_t CameraCapture::next_frame_no(int64_t pts_ns) {
  if (frame_no_ < 0) return 0;
  int64_t steps = 1;
  const std::optional<int64_t> period = timer_->clock_period_ns();
  // (elsewhere the times are the capture library's own: a late one would count frames for good)
  if (host_clock_ts_ && frame_no_pts_ns_ && period && *period > 0)
    steps = std::max<int64_t>(1, std::llround(static_cast<double>(pts_ns - *frame_no_pts_ns_) /
                                              static_cast<double>(*period)));
  return frame_no_.load() + steps;
}

recording::RecFrame CameraCapture::frame_of(std::string payload, int64_t &pts_ns, int64_t arrival_ns) {
  if (arrival_ns - utc_taken_ns_ > kUtcRefreshNs) {
    utc_offset_ns_ = o_.utc_offset_ns ? o_.utc_offset_ns() : utc_offset_ns();
    utc_taken_ns_ = arrival_ns;
  }
  recording::RecFrame raw;
  std::optional<int64_t> seq;
  const bool first = frame_no_.load() < 0 && host_clock_ts_;
  if (clock_) {
    std::optional<platform::MetaBuffer> got;
    try {
      got = clock_->buffer_for(pts_ns / 1000);
    } catch (const DepzError &) {
      close_clock();  // timed by their arrival from now on
    }
    if (clock_ && !got) {
      clock_misses_++;
      if (clock_misses_ >= (clock_matched_ ? kClockMissesMax : kClockMissesBeforeFirst)) close_clock();
    } else if (got) {
      clock_misses_ = 0;
      clock_matched_ = true;
      const auto headers = timing::parse_meta_buffer(reinterpret_cast<const uint8_t *>(got->data.data()),
                                                     got->data.size());
      raw.device = timing::frame_time(headers, got->sequence, pts_ns, timer_->model()->clock_hz, got->overflow);
      seq = got->sequence;
    }
  }
  const bool counted = seq.has_value();  // by the system
  if (!seq) seq = next_frame_no(pts_ns);
  std::optional<timing::OwnExposure> own;
  if (o_.frame_block != nullptr && fourcc_ == "MJPG") {
    const auto block = cameras::frame_block::of_jpeg(payload);
    has_block_ = block.has_value();
    const int64_t before = frame_no_.load();
    const auto taken = blocks_.take(before < 0 ? 1 : std::max<int64_t>(1, *seq - before), block);
    if (counted) timer_->note_missing(taken.missing);
    else *seq += taken.missing;  // the frame timer counts the gap
    if (taken.believed && timer_->model())
      own = cameras::frame_block::exposure_of(*block, *o_.frame_block, o_.stereo, *timer_->model(), *seq);
  }
  frame_no_ = *seq;
  if (command_clock_due_ && !command_clock_held_.load()) open_command_clock();
  poll_controls(arrival_ns, *seq);
  // the driver's stamp of the stream's first picture is long before it (contracts/camera-timing/FORMAT.md 2.1):
  // until the timing says more, by its arrival
  const int64_t stamp_ns = pts_ns;
  if (first) pts_ns = timing::first_picture_ns(stamp_ns, arrival_ns, timer_->period_ns());
  if (poller_) {
    poller_->note_frame(*seq, pts_ns);
    if (!poller_->running() && !poller_->gave_up()) poller_->start();
  }
  // Windows' time of a frame is the host clock when Media Foundation handed it over (platform/windows_mf.cpp):
  // this thread may wake later on a loaded computer. A MIDI camera's (platform/camera_link.hpp) is it when the
  // picture's last words came.
  const bool words_time = clock_domain_ == "macos_mach";
  const int64_t handed_over_ns =
      clock_domain_ == "windows_dshow" || words_time ? std::min(arrival_ns, pts_ns) : arrival_ns;
  const std::optional<timing::ReadoutEnd> end =
      command_clock_ ? command_clock_->frame(handed_over_ns, clock_domain_ == "macos_avfoundation"
                                                                 ? std::optional<int64_t>(stamp_ns)
                                                                 : std::nullopt)
                     : std::optional<timing::ReadoutEnd>();
  raw.timing = timer_->frame(*seq, words_time ? handed_over_ns : arrival_ns, raw.device ? &*raw.device : nullptr, utc_offset_ns_,
                             end ? &*end : nullptr, own ? &*own : nullptr);
  if (first && raw.timing->time_source == "device_clock")
    pts_ns = timing::first_picture_ns(stamp_ns, raw.timing->exposure_end_ns, timer_->period_ns());
  frame_no_pts_ns_ = pts_ns;
  raw.record = timer_->last_frame_record();
  raw.setting = timer_->last_setting();
  raw.payload = std::move(payload);
  return raw;
}

void CameraCapture::pump() {
  const depz::threads::Named thread_name(depz::threads::kCapture);
  StartPictures start(capture_w_, capture_h_, o_.sends_strip);  // the camera's calibration on this stream's first pictures
  int without_header = 0;  // the stream's first frames without a JPEG's start mark; -1: one had it
  RightEyeCheck right_eye;
  bool held = o_.check_right_eye;  // no picture goes out yet
  try {
    while (!stop_) {
      std::optional<platform::StreamFrame> f = stream_->next(100);
      if (!f) continue;
      const int64_t arrival_ns = now_ns();
      if (f->payload.empty()) {
        if (f->error) note_damaged(arrival_ns);
        continue;
      }
      if (std::exchange(damaged_in_a_row_, 0) > 0) {
        std::lock_guard<std::mutex> lock(mu_);
        damage_.reset();
      }
      if (!f->ts_ns) {
        // Nothing to place the frame in time: skipped, counted (packets_without_time).
        std::lock_guard<std::mutex> lock(mu_);
        without_time_++;
        continue;
      }
      int64_t pts_ns = *f->ts_ns;
      // (trimmed against the captured size: the wire payload is at capture size)
      recording::RecFrame raw = frame_of(stream_->trim_payload(std::move(f->payload)), pts_ns, arrival_ns);
      int64_t t0;
      {
        std::lock_guard<std::mutex> lock(mu_);
        if (!t0_monotonic_ns_) t0_monotonic_ns_ = pts_ns;
        t0 = *t0_monotonic_ns_;
      }
      raw.pts_us = (pts_ns - t0) / 1000;
      {
        std::shared_ptr<WhiteBalanceLock> white_balance;
        {
          std::lock_guard<std::mutex> lock(mu_);
          white_balance = white_balance_;
        }
        if (white_balance) white_balance->frame();
      }
      if (start.looking()) {
        // not lost and without a number: nobody gets it
        const bool left_out = start.leave_out(raw.payload, fourcc_);
        if (left_out) {
          std::lock_guard<std::mutex> lock(mu_);
          skipped_++;
        }
        if (start.gave_up() && o_.log)
          o_.log(DEPZ_LOG_WARNING, "the calibration strip is still on the pictures after " +
                                       std::to_string(start.skipped()) + " of them: given out from now on");
        else if (!start.looking() && start.skipped() > 0 && o_.log)
          o_.log(DEPZ_LOG_INFO, std::to_string(start.skipped()) +
                                    " pictures with the camera's calibration left out at the start "
                                    "(frames_skipped_at_start)");
        if (left_out) continue;
      }
      if (held && (fourcc_ != "MJPG" || jpeg_is_whole(raw.payload))) {
        const RightEyeCheck::Verdict v = right_eye.look(raw.payload, fourcc_, capture_w_, capture_h_);
        std::lock_guard<std::mutex> lock(mu_);
        if (right_eye_ == RightEyeCheck::Verdict::open && v != right_eye_) {  // (unknown: the open waits no more)
          right_eye_ = v;
          cv_.notify_all();
        }
        held = right_eye_ == RightEyeCheck::Verdict::open || right_eye_ == RightEyeCheck::Verdict::dead;
        if (held) {
          skipped_++;
          continue;
        }
      }
      raw.sequence = ++sequence_;
      if (fourcc_ == "MJPG" && without_header >= 0) {
        if (raw.payload.rfind("\xff\xd8", 0) == 0) {
          without_header = -1;
        } else {
          std::lock_guard<std::mutex> lock(mu_);
          cut_++;
          if (++without_header == kHeaderlessFrames) {
            headerless_ = true;
            cv_.notify_all();
          }
          continue;
        }
      }
      if (fourcc_ == "MJPG" && !jpeg_is_whole(raw.payload)) {
        note_cut(raw, arrival_ns);  // it goes to nobody (the pipeline, a recording): its sequence stays free
        continue;
      }
      if (raw.setting)
        if (const std::shared_ptr<ExposureControl> e = exposure())
          e->offer(raw.payload, raw.pts_us * 1000, ExposureUsed{raw.setting->first, raw.setting->second});
      std::lock_guard<std::mutex> lock(mu_);
      // The UTC of pts_us = 0, anchored at this stream's first frame: the kernel's
      // frame time is on the host clock on Linux, elsewhere the arrival; the frame's
      // own pts_us taken off (not 0 after a reopen: R10-15).
      if (!t0_utc_ns_ && utc_offset_ns_)
        t0_utc_ns_ = (host_clock_ts_ ? pts_ns : arrival_ns) + *utc_offset_ns_ - raw.pts_us * 1000;
      if (fanout_) fanout_(raw);
      grabbed_++;
      if (latest_) dropped_++;
      latest_ = std::move(raw);
      cv_.notify_all();
    }
  } catch (const DepzError &e) {
    log_stop(e.what());
    std::lock_guard<std::mutex> lock(mu_);
    pump_error_ = std::make_pair(e.code(), std::string(e.what()));
    cv_.notify_all();
  } catch (const std::exception &e) {
    log_stop(e.what());
    std::lock_guard<std::mutex> lock(mu_);
    pump_error_ = std::make_pair(static_cast<depz_status>(DEPZ_E_CAPTURE_STOPPED), std::string(e.what()));
    cv_.notify_all();
  }
}

void CameraCapture::note_cut(const recording::RecFrame &raw, int64_t arrival_ns) {
  {
    std::lock_guard<std::mutex> lock(mu_);
    cut_++;
  }
  // at most a line in 10 s
  if (!o_.log || (cut_logged_ns_ && arrival_ns - *cut_logged_ns_ < kCutLogNs)) return;
  cut_logged_ns_ = arrival_ns;
  o_.log(DEPZ_LOG_WARNING, "frame " + std::to_string(raw.sequence) + " dropped: a part of its JPEG is missing (" +
                               std::to_string(raw.payload.size()) + " bytes; frames_lost counts it)");
}

std::optional<platform::BusLoad> CameraCapture::bus_load() const {
  return o_.bus_load ? o_.bus_load(o_.node) : platform::usb_bus_load(o_.node);
}

std::optional<Damage> CameraCapture::damage() const {
  std::lock_guard<std::mutex> lock(mu_);
  return damage_;
}

void CameraCapture::note_damaged(int64_t arrival_ns) {
  if (damaged_in_a_row_++ == 0) damaged_since_ns_ = damage_judged_ns_ = arrival_ns;
  if (damaged_in_a_row_ < kDamagedFrames || arrival_ns - damage_judged_ns_ < kDamagedNs) return;
  damage_judged_ns_ = arrival_ns;
  Damage d{damaged_in_a_row_, bus_load()};
  bool first = false;
  {
    std::lock_guard<std::mutex> lock(mu_);
    first = !damage_;
    damage_ = d;
  }
  if (first && o_.log)
    o_.log(DEPZ_LOG_WARNING, "camera " + (o_.serial.empty() ? o_.node : o_.serial) + " " + d.words());
}

std::string Damage::words() const {
  const std::string what = "sends only damaged pictures (" + std::to_string(frames) + " in a row): ";
  if (starved())
    return what + "it shares its USB bus with " + bus->names(true) + ", and together they need more than the bus carries (" +
           std::to_string(bus->link_bytes()) + " of " + std::to_string(platform::kUsbBusCarries) +
           " bytes at a time). What helps: " + platform::usb_bus_advice();
  if (bus && !bus->others.empty())
    return what + "a bad cable or plug, or too little room on the USB bus, which it shares with " + bus->names(false) +
           ". Try another cable, and try without the other";
  return what + "try another cable, then another USB port";
}

DepzError Damage::error(const std::string &serial, const std::string &node, const std::string &mode) const {
  nlohmann::ordered_json details{{"os_id", node}, {"mode", mode}, {"serial", serial}};
  details["bytes_needed"] = bus->link_bytes();
  details["bytes_available"] = platform::kUsbBusCarries;
  details["shares_bus_with"] = nlohmann::ordered_json::parse(bus->others_json());
  return DepzError(DEPZ_E_USB_BANDWIDTH, "camera " + (serial.empty() ? node : serial) + " " + words(), details.dump());
}

void CameraCapture::log_stop(const char *what) {
  if (!o_.log) return;
  // during the open (set_opening): that try's failure, which open_capture tells (tried again
  // while the camera settles, or raised): a warning
  if (opening_.load()) o_.log(DEPZ_LOG_WARNING, std::string("camera stream stopped while it opened: ") + what);
  else o_.log(DEPZ_LOG_ERROR, std::string("camera pump thread crashed: ") + what);
}

bool CameraCapture::take_headerless() {
  std::lock_guard<std::mutex> lock(mu_);
  return std::exchange(headerless_, false);
}

std::optional<recording::RecFrame> CameraCapture::grab(int32_t timeout_ms) {
  std::unique_lock<std::mutex> lock(mu_);
  auto ready = [&] { return latest_.has_value() || pump_error_.has_value() || stop_.load() || headerless_; };
  if (timeout_ms < 0) cv_.wait(lock, ready);
  else cv_.wait_for(lock, std::chrono::milliseconds(timeout_ms), ready);
  if (latest_) {
    std::optional<recording::RecFrame> f = std::move(latest_);
    latest_.reset();
    return f;
  }
  if (pump_error_) throw DepzError(pump_error_->first, pump_error_->second);
  return std::nullopt;
}

GrabResult grab_status(CameraCapture &cap, int32_t timeout_ms) noexcept {
  GrabResult r;
  try {
    r.frame = cap.grab(timeout_ms);
    if (!r.frame) {
      r.status = DEPZ_E_TIMEOUT;
      r.message = "no frame within the time";
    }
  } catch (const DepzError &e) {
    r.status = static_cast<depz_status>(e.code());
    r.message = e.what();
    r.details = e.details();
  } catch (const std::exception &e) {
    r.status = DEPZ_E_CAPTURE_STOPPED;
    r.message = e.what();
  }
  return r;
}

namespace {
// The controls a source tells its frame timer of (frame_timer.py: TIMING_CONTROLS); the exposure
// last: at the stream's start its entry takes the filter read before it.
constexpr std::string_view kTimingControls[] = {"auto_exposure", "power_line_frequency", "gain", "exposure"};
}  // namespace

std::function<void()> CameraCapture::note_write(std::string_view name, double value, std::optional<double> filter) {
  if (std::find(std::begin(kTimingControls), std::end(kTimingControls), name) != std::end(kTimingControls))
    timing_written_ = true;
  const std::shared_ptr<timing::FrameTimer> timer = timer_;
  if (!timer) return [] {};
  // an exposure snaps to the mains filter in force at its write: in a mode of the family's anti-banding
  if (filter && name == "exposure" && timer->anti_banding() != nullptr)
    timer->note_control("power_line_frequency", filter, frame_no_.load() + 1);
  // the camera reads out the frame after the last one we have
  auto take_back = timer->note_write(name, value, frame_no_.load() + 1, now_ns());
  return [weak = std::weak_ptr<timing::FrameTimer>(timer), take_back = std::move(take_back)] {
    if (const std::shared_ptr<timing::FrameTimer> t = weak.lock()) take_back();
  };
}

namespace {
// One control as it reads now; none when it cannot be read.
std::optional<std::optional<double>> read_control(platform::CameraControls &c, std::string_view name) {
  try {
    const std::optional<int64_t> v = c.get(std::string(name));
    return v ? std::optional<double>(static_cast<double>(*v)) : std::optional<double>();
  } catch (const std::exception &) {
    return std::nullopt;  // not readable
  }
}
}  // namespace

std::unique_ptr<FrameRecords> CameraCapture::open_records() {
  if (!o_.open_frame_records) return nullptr;
  // the mode's model
  std::string fourcc = o_.fourcc;
  for (char &c : fourcc)
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
  const std::optional<timing::TimingModel> model =
      timing::timing_model(o_.camera_family, fourcc, o_.height, o_.stereo);
  if (!model || !model->frame_record) return nullptr;
  try {
    return o_.open_frame_records(o_.node);
  } catch (const std::exception &e) {
    if (o_.log)
      o_.log(DEPZ_LOG_WARNING,
             "frame records unavailable for " + o_.node + ": the exposure comes from the controls (" + e.what() + ")");
    return nullptr;
  }
}

void CameraCapture::make_record_poller(std::unique_ptr<FrameRecords> records) {
  // (before the pump starts; under mu_ for frame_records_active's readers)
  std::unique_ptr<FrameRecordPoller> previous;
  {
    std::lock_guard<std::mutex> lock(mu_);
    previous = std::move(poller_);
  }
  previous.reset();
  // the pairing needs the frames' kernel times on the host clock
  if (!records || !timer_ || !timer_->record_config() || !timer_->model() || !host_clock_ts_) return;
  const timing::TimingModel model = *timer_->model();
  timing::FrameTimer *timer = timer_.get();
  auto on_record = [timer, model](int64_t frame, int64_t counter, const cameras::frame_info::FrameRecord &rec) {
    const auto got = timing::record_exposure(model, rec.exposure_lines);
    if (!got) return;  // no line time (frame_record says there is one)
    timer->note_frame_record(frame, got->first, got->second,
                             timing::CameraFrameRecord{frame, counter, rec.exposure_lines, rec.frame_length_lines});
  };
  auto poller = std::make_unique<FrameRecordPoller>(
      std::move(records), *timer_->record_config(), std::move(on_record), [timer] { timer->clear_frame_records(); },
      [timer] { return timer->auto_exposure(); }, [this] { return now_ns(); }, o_.log);
  std::lock_guard<std::mutex> lock(mu_);
  poller_ = std::move(poller);
}

bool CameraCapture::frame_records_active() const {
  if (has_block_.load()) return true;
  std::lock_guard<std::mutex> lock(mu_);
  return poller_ && !poller_->gave_up();
}

void CameraCapture::set_controls(std::shared_ptr<platform::CameraControls> controls) {
  {
    std::lock_guard<std::mutex> lock(mu_);
    controls_ = controls;
  }
  if (controls && timer_) seed_controls(*controls);  // given to an open capture (else: at its open)
}

void CameraCapture::set_exposure(std::shared_ptr<ExposureControl> exposure) {
  std::lock_guard<std::mutex> lock(mu_);
  exposure_ = std::move(exposure);
}

void CameraCapture::set_white_balance(std::shared_ptr<WhiteBalanceLock> white_balance) {
  std::lock_guard<std::mutex> lock(mu_);
  white_balance_ = std::move(white_balance);
}

std::shared_ptr<ExposureControl> CameraCapture::exposure() const {
  std::lock_guard<std::mutex> lock(mu_);
  return exposure_;
}

void CameraCapture::seed_controls(platform::CameraControls &controls) {
  // CameraSource._open_frame_timing: the timing controls as they read at open, from frame 0. Linux:
  // the camera has one user and its stream started just now, so what it holds is what it wrote to
  // its sensors at the start, unless this source has written since. (macOS: another program may
  // have started the stream; Windows: the value read is rounded.)
  const bool at_start = host_clock_ts_ && !timing_written_;
  for (const std::string_view name : kTimingControls)
    if (const auto v = read_control(controls, name)) timer_->note_control(name, *v, 0, false, std::nullopt, at_start);
}

// The pump's, at the stream's first frame after the open is done (CameraSource._open_command_clock).
void CameraCapture::open_command_clock() {
  command_clock_due_ = false;
  try {
    command_clock_ = o_.open_command_clock(timer_->model()->clock_hz, [log = o_.log](const std::string &why) {
      if (log)
        log(DEPZ_LOG_WARNING,
            "the camera's clock is not read any more (" + why + "): frames are timed by their arrival");
    });
  } catch (const std::exception &e) {
    if (o_.log)
      o_.log(DEPZ_LOG_WARNING, "the camera's clock cannot be read for " + o_.node +
                                   ": frames are timed by their arrival (" + e.what() + ")");
  }
}

void CameraCapture::poll_controls(int64_t arrival_ns, int64_t seq) {
  if (o_.exposure_poll_ns <= 0 || arrival_ns < next_poll_ns_) return;
  if (command_clock_ && command_clock_->busy()) return;  // a control would wait for it: at the next frame
  std::shared_ptr<platform::CameraControls> c;
  {
    std::lock_guard<std::mutex> lock(mu_);
    c = controls_;
  }
  if (!c) return;
  if (const std::shared_ptr<ExposureControl> e = exposure(); e && e->running()) return;
  next_poll_ns_ = arrival_ns + o_.exposure_poll_ns;
  for (const std::string_view name : kTimingControls)
    if (const auto v = read_control(*c, name)) timer_->note_control(name, *v, seq + 1);
}

}  // namespace depz::sources
