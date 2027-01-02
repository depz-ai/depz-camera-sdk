// SPDX-License-Identifier: Apache-2.0
//
// A live camera's capture: the stream, a pump thread that reads every frame and
// keeps the latest (drop-to-latest), and each frame's timing - by the camera's
// own clock from the UVC metadata node where there is one, else by its arrival
// (FrameTimer, N2). Python: CameraSource's pump (_pump_frames, _time_frame).
// The stream and the camera clock are the system's (platform/capture_stream.hpp:
// Linux V4L2, macOS AVFoundation, Windows Media Foundation).
//
// The exposure is the timing model's: the controls a CameraSource reads back now
// and then (exposure_poll_s) and the camera's own frame records (an Odin's) are
// followed here (the frame records' reader is the closed camera part's).
//
// Internal: never installed.
#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <depz/depz.h>

#include "cameras/frame_block.hpp"
#include "common/abi.hpp"
#include "platform/usb_bus.hpp"
#include "recording/recorder.hpp"
#include "sources/command_clock.hpp"
#include "sources/frame_records.hpp"
#include "sources/right_eye_check.hpp"
#include "sources/start_pictures.hpp"
#include "timing/frame_timer.hpp"

namespace depz::platform {
class CaptureStream;
class FrameClock;
class CameraControls;
struct StreamRequest;
}  // namespace depz::platform
namespace depz::timing::tables {
struct AntiBandingData;
}

namespace depz::sources {

// A camera as the system lists it now: its serial and its device handle.
struct ListedCamera {
  std::string serial, os_id;
  std::optional<std::string> usb_port = std::nullopt;
};

// The USB port of the camera with this serial (any case) in `listed`; none when it is not there.
std::optional<std::string> usb_port_of(const std::string &serial, const std::vector<ListedCamera> &listed);

// The device handle of the camera with this serial as the system lists it now
// (CameraSource._resolve_os_id; R10-20): a handle bound at discovery may name
// another device by now (Linux renumbers a replugged camera). Throws DepzError
// camera_not_found ({"serial": ...}) when it is not attached. The bound handle
// when the system cannot list its cameras (list throws) or there is no serial.
std::string resolve_camera_os_id(const std::string &serial, const std::string &bound,
                                 const std::function<std::vector<ListedCamera>()> &list);

// The device handle of a camera opened by its USB port (depz_camera_on_usb_port;
// CameraSource._resolve_os_id of such a camera): the capture device on the port now, as
// find gives it (platform::video_device_on_port), found again at every open. Throws
// DepzError camera_not_found ({"usb_port": ...}) when there is none.
std::string resolve_port_os_id(const std::string &usb_port,
                               const std::function<std::optional<std::string>()> &find);

struct CaptureOptions {
  std::string node;          // the camera's os_id ("/dev/videoN", macOS "<index>:none")
  std::string serial;        // the camera's serial (macOS binds its USB device by it)
  std::string mode_slug;     // the mode's slug, for messages
  std::string camera_family;  // the timing model's family ("" : none: arrival times)
  std::string fourcc = "MJPG";
  int32_t width = 0, height = 0;  // the capture mode's frame (both eyes)
  double fps = 30;
  bool stereo = true;
  bool sends_strip = false;  // its firmware is known to send the calibration in its first pictures (start_pictures.hpp)
  // A stream of this mode can start with a right eye that sends no row (right_eye_check.hpp): nobody gets a picture
  // before the verdict, and none of a dead one.
  bool check_right_eye = false;
  // The camera's firmware writes a frame block into its JPEG pictures (cameras/frame_block.hpp, family_of); null: no.
  const cameras::frame_block::Family *frame_block = nullptr;
  // The stream: the system's (platform::open_capture_stream) unless given (tests).
  std::function<std::unique_ptr<platform::CaptureStream>(const platform::StreamRequest &)> open_stream;
  bool camera_clock = true;  // read the camera clock (Linux: the metadata node), when the family has a model
  // The camera clock beside the stream: the system's (platform::open_frame_clock) unless given (tests).
  std::function<std::unique_ptr<platform::FrameClock>(const std::string &node)> open_frame_clock;
  // How often the pump reads the timing controls back (CameraSource's exposure_poll_s: a
  // camera's auto exposure changes them on its own); 0: once, when the controls come.
  int64_t exposure_poll_ns = 1000000000;
  // The camera's own frame records (an Odin's ring, contracts/frame-info), opened before
  // the stream starts when the family's timing model can use them in this mode: the
  // system's (the closed part's, Linux); throws or gives none when there are none. Empty:
  // no records (a stand-in, an open-only build).
  std::function<std::unique_ptr<FrameRecords>(const std::string &node)> open_frame_records;
  // The camera's clock read by command beside the stream (sources/command_clock.hpp), asked for
  // when there is no camera clock beside it and the family's timing model can use one
  // (next_pts); may give none. Empty: none.
  std::function<std::unique_ptr<CommandClockSource>(int64_t clock_hz, std::function<void(const std::string &)> gave_up)>
      open_command_clock;
  // true: it waits for release_command_clock (the open still reads and writes the controls after the stream started)
  bool hold_command_clock = false;
  // The pts_us origin of an earlier stream of the same source (its
  // t0_monotonic_ns): pts_us goes on across a reopen (CameraSource; R10-15).
  std::optional<int64_t> t0_monotonic_ns;
  // The counters of the earlier streams of the same source: frames read (the frames'
  // sequence goes on from it) and packets without time; CameraSource counts them since
  // the source was made (_sequence, _packets_without_time), across a reopen.
  int64_t frames_read_before = 0, without_time_before = 0;
  // Of the frames read before, those left out at a stream's start: they took no sequence.
  int64_t frames_skipped_before = 0;
  // The source's fan-out (a recording's feed) from the stream's first frame on; the
  // source sets it again once the capture is its own (set_fanout).
  std::function<void(const recording::RecFrame &)> fanout;
  // Where the capture's records go (common/log.hpp; the camera source's logger):
  // level, message. Empty: none. Called from open() and from the pump thread.
  std::function<void(depz_log_level, const std::string &)> log;
  // Who shares the camera's USB bus: the system's (platform::usb_bus_load) unless given (tests).
  std::function<std::optional<platform::BusLoad>(const std::string &node)> bus_load;
  // The clocks (tests: a stand-in camera's fixed ones): the host clock (ns) and UTC
  // minus it. Empty: the system's (host_clock_ns, utc_offset_ns below).
  std::function<int64_t()> host_clock_ns, utc_offset_ns;
};

// How an open is tried again (Windows). A camera that was just closed can stop its next stream right after
// it opened and then leave the USB
// bus for about 2 s (a real Varius on Windows 11: every other open; FFmpeg shows it as
// EIO, Media Foundation as a stream that stops before its first frame; the camera is
// surprise-removed from the bus, with any Media Foundation client): such an open, an open
// whose stream gives no frame within first_frame_ms (it can open on the camera while it
// re-enumerates and then stay silent for ever: F-win-09), and a camera not found, are
// tried again after each of pauses_ms. Empty pauses_ms: one try, the first frame not
// waited for (Linux, macOS).
struct OpenRetry {
  std::vector<int> pauses_ms;
  std::function<void(int ms)> pause;  // empty: the thread sleeps
  int32_t first_frame_ms = 5000;      // how long an open waits for its first frame
};

// The system's rule: Windows 0.25, 0.5, 1.0, 1.25 and 2.0 s (5.0 s in all); elsewhere none.
OpenRetry platform_open_retry();
// find_camera's and scan_cameras' settle: the same table on Windows and macOS; elsewhere none.
OpenRetry platform_find_retry();

// A refusal the camera may get over while it settles after a close: camera_not_found, or io_error whose
// details' reason is flash_read_failed.
bool settling_refusal(int code, const std::string &details_json);

// attempt() run again after each of retry.pauses_ms while settling(its result); the
// last result is given (find_camera; each camera of scan_cameras). Nothing is kept
// between tries.
template <class R, class Attempt, class Settling>
R settle(const OpenRetry &retry, Attempt &&attempt, Settling &&settling) {
  for (size_t i = 0;; i++) {
    R r = attempt();
    if (i >= retry.pauses_ms.size() || !settling(r)) return r;
    if (retry.pause) retry.pause(retry.pauses_ms[i]);
    else std::this_thread::sleep_for(std::chrono::milliseconds(retry.pauses_ms[i]));
  }
}

// A stream can start without the header in front of its JPEGs, for its whole length:
// so many frames in a row, the stream's first, without a JPEG's start mark say
// so (one alone is a damaged frame), and the stream is stopped and started again so many times
// before it is left as it is.
inline constexpr int kHeaderlessFrames = 3;
inline constexpr int kHeaderlessRestarts = 3;

// A stream whose every picture the system flags as damaged, for so many of them in a row and so long: the
// capture then looks who shares the USB bus, and looks again after as long.
inline constexpr int64_t kDamagedFrames = 10, kDamagedNs = 1000000000;

struct Damage {
  int64_t frames = 0;                         // damaged in a row
  std::optional<platform::BusLoad> bus;       // where the system tells it
  bool starved() const { return bus && bus->over(); }  // the bus is the reason, not perhaps the cable
  // What to tell of it, to follow "the camera ...": a clause without a full stop.
  std::string words() const;
  // starved: the error, usb_bandwidth.
  depz::detail::DepzError error(const std::string &serial, const std::string &node, const std::string &mode) const;
};

class CameraCapture;
struct ExposureControl;  // exposure_control.hpp
struct WhiteBalanceLock;  // white_balance.hpp

// A capture opened under retry: options() gives each try's options (the camera found
// again by its serial: it may throw camera_not_found), then the capture opens; with
// retry.pauses_ms, an open whose stream stops before its first frame is closed and
// counts as camera_not_found. after_open(cap) then runs on the open capture (the
// source's controls beside it): what it throws closes that capture and is the try's
// failure, so its camera_not_found is tried again like the open's (a camera that left
// the USB bus while it settles). camera_not_found is tried again after each pause;
// after the last, or any other failure, thrown. log: each try that is given up.
// With options().check_right_eye an open also waits for the verdict on the right eye: a dead one is closed and
// opened again at once, up to kRightEyeRestarts times, then no_frames ({"serial", "eye": "right", "restarts"}).
// again(number): before each such restart; false: the program cancelled, the open gives up (aborted).
std::unique_ptr<CameraCapture> open_capture(const std::function<CaptureOptions()> &options, const OpenRetry &retry,
                                            const std::function<void(depz_log_level, const std::string &)> &log = {},
                                            const std::function<void(CameraCapture &)> &after_open = {},
                                            const std::function<bool(int)> &again = {});

// The control handle beside a stream (CameraSource.open: open_controls): open()'s
// camera_not_found is raised (the camera is not the one asked for, or it is away: the
// open fails, or open_capture tries again); any other DepzError gives none (the stream
// runs without controls, the correction then not kept in the camera). failed: told of
// that failure's message.
template <class Open>
auto controls_or_none(Open &&open, const std::function<void(const std::string &)> &failed = {})
    -> decltype(open()) {
  try {
    return open();
  } catch (const depz::detail::DepzError &e) {
    if (e.code() == DEPZ_E_CAMERA_NOT_FOUND) throw;
    if (failed) failed(e.what());
    return {};
  }
}

// CameraCapture::grab as a status, for the C API's sources (grab_camera): a frame (status
// DEPZ_OK, out set), none within the time (DEPZ_E_TIMEOUT), or the pump's failure (the
// stream stopped: its code, message and details). Never throws: a DepzError out of the
// pipeline's worker thread would end the process (std::terminate).
struct GrabResult {
  depz_status status = DEPZ_OK;
  std::string message, details = "{}";
  std::optional<recording::RecFrame> frame;
};
GrabResult grab_status(CameraCapture &cap, int32_t timeout_ms) noexcept;

// A field only some platforms' pumps read: clang warns of it elsewhere (-Wunused-private-field) and takes
// [[maybe_unused]]; gcc before 12 does not take the attribute on a field (-Wattributes, an error with -Werror on
// Ubuntu 22.04) and does not warn of an unused one.
#if defined(__clang__)
#define DEPZ_PLATFORM_FIELD [[maybe_unused]]
#else
#define DEPZ_PLATFORM_FIELD
#endif

class CameraCapture {
 public:
  explicit CameraCapture(CaptureOptions o);
  ~CameraCapture();
  CameraCapture(const CameraCapture &) = delete;
  CameraCapture &operator=(const CameraCapture &) = delete;

  // Opens the stream and starts the pump. Throws DepzError (see CaptureStream).
  void open();
  // After open: waits up to timeout_ms for the first frame (kept for grab). Why the stream
  // gave none: the pump's failure before any frame (its message), or no frame within the
  // time (silent); none when a frame came.
  struct NoFirstFrame {
    bool silent = false;  // neither a frame nor a failure within the time
    std::string reason;
  };
  std::optional<NoFirstFrame> no_first_frame(int32_t timeout_ms);
  // The verdict on this stream's right eye (check_right_eye), waited for; unknown also when none came within
  // the time, or the stream ended or has no JPEG headers: its pictures then go out without one.
  RightEyeCheck::Verdict right_eye(int32_t timeout_ms);
  void close();
  // This stream has no JPEG headers: a grab returns at once, once; take_headerless tells whoever
  // starts it again (the source's grab, the pipeline's worker), once.
  bool take_headerless();
  bool is_open() const noexcept { return pump_.joinable(); }
  // While open_capture still owns this capture's open (its first frame awaited, the
  // controls beside it opened): a stop of the stream then is that try's failure, told
  // by the open (tried again or raised), so the pump logs it as a warning;
  // once the open returned, a stop is an error.
  void set_opening(bool opening) noexcept { opening_.store(opening); }
  // The open is done with the controls (CaptureOptions::hold_command_clock): the clock from the next frame on.
  void release_command_clock() noexcept { command_clock_held_.store(false); }
  const CaptureOptions &options() const noexcept { return o_; }

  // The latest frame, waiting up to timeout_ms; none within the time. The pump's
  // failure (the camera gone): DepzError capture_stopped.
  std::optional<recording::RecFrame> grab(int32_t timeout_ms);
  // Every frame the pump reads, before drop-to-latest (a recording's feed).
  void set_fanout(std::function<void(const recording::RecFrame &)> fn);

  int32_t capture_width() const noexcept { return capture_w_; }
  int32_t capture_height() const noexcept { return capture_h_; }
  // What the camera sends (the stream's detected format; the decoder and the
  // timing follow it) and the clock of pts_us (Python: clock_domain). Valid once open.
  const std::string &fourcc() const noexcept { return fourcc_; }
  const std::string &clock_domain() const noexcept { return clock_domain_; }
  // The frame timer's model (none: frames timed by their arrival). Valid once open.
  std::optional<timing::TimingModel> timing_model() const {
    return timer_ ? timer_->model() : std::optional<timing::TimingModel>();
  }
  // The mode's anti-banding (FrameTimer::anti_banding), or null. Valid once open.
  const timing::tables::AntiBandingData *anti_banding() const {
    return timer_ ? timer_->anti_banding() : nullptr;
  }
  // The host clock time of pts_us = 0: the first frame's of the first stream,
  // kept across a reopen (pts_us goes on).
  std::optional<int64_t> t0_monotonic_ns() const;
  // The UTC of pts_us = 0, taken again at each stream's first frame (the UTC
  // offset of the current stream): t0_utc_ns + pts_us * 1000 is a frame's UTC.
  std::optional<int64_t> t0_utc_ns() const;
  bool has_camera_clock() const;
  // (frames grabbed, frames dropped by drop-to-latest, packets without time)
  std::array<int64_t, 3> counts() const;
  // A recording's stats (Python: CameraSource.stats): frames read and packets without
  // time since the source was made (the options' counts before this stream added),
  // frames lost in this stream (the frame timer's gaps in the camera's sequence, and JPEGs
  // with a part missing: cut_, damaged_).
  std::array<int64_t, 3> recording_stats() const;
  // While the stream gives nothing but damaged pictures (kDamagedFrames, kDamagedNs), what is known of it; its
  // next whole picture ends it. The stream stays open: the neighbour may stop.
  std::optional<Damage> damage() const;
  // Pictures with the calibration strip left out at this stream's start (they count as read, not as
  // lost), and all since the source was made.
  std::array<int64_t, 2> skipped_at_start() const;
  // Counts a frame of this stream that did not decode as lost (CameraSource.decode_to_bgr). Any
  // thread, also when the stream or the capture is gone (it counts for the stream it was taken from).
  std::function<void()> damage_counter() const {
    return [damaged = damaged_] { damaged->fetch_add(1); };
  }
  // Whether this stream's exposures come from the camera's own record of each frame
  // (a DEPZ Odin with the firmware feature frame-info, on Linux) - while the thread that
  // reads them runs (Python: CameraSource.frame_records_active) - or the pictures carry it
  // (a frame block in the last one). Any thread.
  bool frame_records_active() const;
  // A write to the camera that starts now (CameraSource._on_control_set): the frame
  // timer hears of it for the frame after the last one read (a new exposure is
  // in force a few frames later). Returns what takes it back when the camera refuses it
  // (harmless once the stream is over). Any thread. `filter`: the mains filter
  // read before an exposure's write (FrameTimer: FORMAT.md section 5 step 3).
  std::function<void()> note_write(std::string_view name, double value, std::optional<double> filter);
  // The camera's control handle beside the stream (the source's, opened once the stream
  // runs; none: closed or not given). The frame timer is told the timing controls
  // (TIMING_CONTROLS) as they read now, for the stream's first frame on (CameraSource's
  // _open_frame_timing), and the pump reads them back every exposure_poll_ns of arrival.
  void set_controls(std::shared_ptr<platform::CameraControls> controls);
  // The SDK's automatic exposure on this stream (none: the camera's own). The capture offers it
  // every frame, and close() ends it first, while the stream still runs: closing the stream stores
  // the controls in the camera. While it runs the pump does not read the controls back: nobody
  // else changes them (CameraSource._time_frame).
  void set_exposure(std::shared_ptr<ExposureControl> exposure);
  std::shared_ptr<ExposureControl> exposure() const;
  // The white balance lock of this stream (none: the family needs none). Told of every frame; close()
  // finishes it while the stream still runs.
  void set_white_balance(std::shared_ptr<WhiteBalanceLock> lock);
  // The host clock (the options' or the system's): a control write's time (at_ns).
  int64_t now_ns() const;

 private:
  void pump();
  // pts_ns: the stream's time of the frame, put right for its first picture
  recording::RecFrame frame_of(std::string payload, int64_t &pts_ns, int64_t arrival_ns);
  int64_t next_frame_no(int64_t pts_ns);
  void close_clock();
  // the pump's poll of the timing controls (CameraSource._time_frame)
  void open_command_clock();
  void poll_controls(int64_t arrival_ns, int64_t seq);
  void seed_controls(platform::CameraControls &controls);  // the timing controls, from frame 0
  // CameraSource._open_frame_records (before the stream) and _make_record_poller (after the timer)
  std::unique_ptr<FrameRecords> open_records();
  void make_record_poller(std::unique_ptr<FrameRecords> records);

  CaptureOptions o_;
  std::unique_ptr<platform::CaptureStream> stream_;
  std::unique_ptr<platform::FrameClock> clock_;
  std::unique_ptr<CommandClockSource> command_clock_;  // the pump's, while the stream runs
  bool command_clock_due_ = false;                     // to open at the first frame after the open
  std::shared_ptr<timing::FrameTimer> timer_;  // (shared: a write under way may outlive the stream)
  cameras::frame_block::PictureBlocks blocks_;  // this stream's; the pump's
  std::atomic<bool> has_block_{false};          // the last picture carried its frame block
  std::unique_ptr<FrameRecordPoller> poller_;  // this stream's, while the records are read
  int32_t capture_w_ = 0, capture_h_ = 0;
  std::string fourcc_, clock_domain_;
  bool host_clock_ts_ = false;  // the stream's times are on the host clock (linux_monotonic)

  // the pump's state (the clock and the sequence: Linux's pump only)
  DEPZ_PLATFORM_FIELD int64_t clock_misses_ = 0;
  DEPZ_PLATFORM_FIELD bool clock_matched_ = false;
  std::atomic<int64_t> frame_no_{-1};  // also read by note_control
  std::atomic<bool> timing_written_{false};  // a write of a timing control started since this stream's start
  std::optional<int64_t> frame_no_pts_ns_;
  std::optional<int64_t> utc_offset_ns_;
  int64_t utc_taken_ns_ = 0;
  DEPZ_PLATFORM_FIELD int64_t sequence_ = 0;

  mutable std::mutex mu_;
  std::condition_variable cv_;
  std::optional<recording::RecFrame> latest_;
  std::optional<int64_t> t0_monotonic_ns_, t0_utc_ns_;
  std::function<void(const recording::RecFrame &)> fanout_;
  std::shared_ptr<platform::CameraControls> controls_;  // under mu_
  std::shared_ptr<ExposureControl> exposure_;           // under mu_
  std::shared_ptr<WhiteBalanceLock> white_balance_;     // under mu_
  int64_t next_poll_ns_ = 0;                            // the pump's
  bool clock_open_ = false;
  std::optional<std::pair<depz_status, std::string>> pump_error_;
  int64_t grabbed_ = 0, dropped_ = 0, without_time_ = 0;
  int64_t skipped_ = 0;  // left out at this stream's start (start_)
  RightEyeCheck::Verdict right_eye_ = RightEyeCheck::Verdict::open;  // the pump's
  int64_t cut_ = 0;  // JPEGs with a part missing, in this stream: dropped before anyone gets them
  bool headerless_ = false;  // under mu_: found, and nobody told yet
  // and those found so by their decode (damage_counter)
  const std::shared_ptr<std::atomic<int64_t>> damaged_ = std::make_shared<std::atomic<int64_t>>(0);
  DEPZ_PLATFORM_FIELD std::optional<int64_t> cut_logged_ns_;  // the pump's
  std::atomic<bool> stop_{false};
  std::atomic<bool> opening_{false};  // set_opening
  std::atomic<bool> command_clock_held_{false};
  void log_stop(const char *what);
  void note_cut(const recording::RecFrame &raw, int64_t arrival_ns);
  void note_damaged(int64_t arrival_ns);
  std::optional<platform::BusLoad> bus_load() const;
  int64_t damaged_in_a_row_ = 0, damaged_since_ns_ = 0, damage_judged_ns_ = 0;  // the pump's
  std::optional<Damage> damage_;                                                // under mu_
  std::thread pump_;
};
#undef DEPZ_PLATFORM_FIELD

// UTC (Unix epoch ns) minus the host clock now: the tightest of 3 tries
// (Python: timing.host_clock.utc_offset_ns).
int64_t utc_offset_ns();
// The host clock, ns (timing/host_clock.hpp).
int64_t host_clock_ns();

}  // namespace depz::sources
