// SPDX-License-Identifier: Apache-2.0
//
// The capture's pump over the system-independent stream interface
// (src/platform/capture_stream, src/sources/camera_capture) with a stand-in
// stream: every system's rules that the reference's CameraSource applies above
// its backend - the detected format followed, packets without a time skipped
// and counted, the payload trimmed, pts_us from the first frame, the UTC of
// pts_us = 0 from the frame time only on the host clock (linux_monotonic),
// else from the arrival, and a stream that stops ends in capture_stopped.
// No device is opened; runs on every system.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "common/abi.hpp"
#include "one_row_pictures.hpp"
#include "platform/camera_controls.hpp"
#include "platform/capture_stream.hpp"
#include "sources/camera_capture.hpp"
#include "sources/frame_records.hpp"
#include "timing/exposure_model.hpp"
#include "timing/host_clock.hpp"

using depz::detail::DepzError;
using depz::platform::StreamFrame;

namespace {

struct Script {
  std::mutex mu;
  std::deque<StreamFrame> frames;
  bool stop_after = false;  // capture_stopped once the frames are out
  bool closed = false;
  depz::platform::StreamRequest asked;
  int32_t width = 4, height = 2;  // the stream's (a timing model's mode: 720)
};

class FakeStream final : public depz::platform::CaptureStream {
 public:
  FakeStream(Script &s, std::string fourcc, const char *domain, bool trims)
      : s_(s), fourcc_(std::move(fourcc)), domain_(domain), trims_(trims) {}
  std::optional<StreamFrame> next(int32_t) override {
    std::lock_guard<std::mutex> lock(s_.mu);
    if (s_.frames.empty()) {
      if (s_.stop_after) throw DepzError(DEPZ_E_CAPTURE_STOPPED, "the camera's stream stopped (fake)");
      return std::nullopt;
    }
    StreamFrame f = std::move(s_.frames.front());
    s_.frames.pop_front();
    return f;
  }
  void close() override {
    std::lock_guard<std::mutex> lock(s_.mu);
    s_.closed = true;
  }
  int32_t width() const noexcept override { return s_.width; }
  int32_t height() const noexcept override { return s_.height; }
  std::string fourcc() const override { return fourcc_; }
  const char *clock_domain() const noexcept override { return domain_; }
  std::string trim_payload(std::string p) const override {
    return trims_ ? depz::platform::trim_to_yuyv_size(std::move(p), 4, 2) : p;
  }

 private:
  Script &s_;
  std::string fourcc_;
  const char *domain_;
  bool trims_;
};

// A payload an MJPG stream hands over: a whole JPEG by its marks (nothing here decodes it).
std::string jpeg(char fill) { return "\xff\xd8" + std::string(12, fill) + "\xff\xd9"; }

StreamFrame frame(std::string payload, std::optional<int64_t> ts_ns) {
  StreamFrame f;
  f.payload = std::move(payload);
  f.ts_ns = ts_ns;
  return f;
}

depz::sources::CaptureOptions stand_in_options(Script &s, const std::string &sends, const char *domain, bool trims) {
  depz::sources::CaptureOptions o;
  o.node = "0:none";
  o.serial = "RRX6L1PSJ4";
  o.fourcc = "MJPG";
  o.width = 4;
  o.height = 2;
  o.fps = 30;
  o.open_stream = [&s, sends, domain, trims](const depz::platform::StreamRequest &r) {
    s.asked = r;
    return std::make_unique<FakeStream>(s, sends, domain, trims);
  };
  return o;
}

// The same, then changed by `more` (the stream stays the stand-in's).
depz::sources::CaptureOptions stand_in_options(Script &s, const std::string &sends, const char *domain, bool trims,
                                               const std::function<void(depz::sources::CaptureOptions &)> &more) {
  depz::sources::CaptureOptions o = stand_in_options(s, sends, domain, trims);
  more(o);
  return o;
}

depz::sources::CaptureOptions with_log(depz::sources::CaptureOptions o,
                                       std::function<void(depz_log_level, const std::string &)> log) {
  o.log = std::move(log);
  return o;
}

}  // namespace

TEST_CASE("AVFoundation's trim: cut to width * height * 2 when longer, whatever the format") {
  CHECK(depz::platform::trim_to_yuyv_size(std::string(20, 'x'), 4, 2).size() == 16);
  CHECK(depz::platform::trim_to_yuyv_size(std::string(16, 'x'), 4, 2).size() == 16);
  CHECK(depz::platform::trim_to_yuyv_size(std::string(5, 'x'), 4, 2).size() == 5);
}

TEST_CASE("macOS: the detected format is followed, frames without a time skipped and counted, payload trimmed") {
  Script s;
  s.frames.push_back(frame(std::string(20, 'a'), std::nullopt));  // no time: skipped, counted
  s.frames.push_back(frame(std::string(20, 'b'), INT64_C(5000000000)));
  s.frames.push_back(frame(std::string(), INT64_C(5010000000)));  // empty: skipped, not counted
  s.frames.push_back(frame(std::string(16, 'c'), INT64_C(5033333000)));
  depz::sources::CameraCapture cap(stand_in_options(s, "YUYV", "macos_avfoundation", true));
  std::mutex gmu;
  std::vector<depz::recording::RecFrame> got;  // the fan-out sees every frame (grab drops to the latest)
  cap.set_fanout([&](const depz::recording::RecFrame &f) {
    std::lock_guard<std::mutex> lock(gmu);
    got.push_back(f);
  });
  const int64_t before = depz::sources::host_clock_ns() + depz::sources::utc_offset_ns();
  cap.open();
  CHECK(s.asked.os_id == "0:none");
  CHECK(s.asked.fourcc == "MJPG");
  CHECK(s.asked.serial == "RRX6L1PSJ4");
  CHECK(cap.fourcc() == "YUYV");  // the camera sent YUYV for an MJPG mode
  CHECK(cap.clock_domain() == "macos_avfoundation");
  CHECK_FALSE(cap.has_camera_clock());
  for (int i = 0; i < 100; i++) {
    (void)cap.grab(20);
    std::lock_guard<std::mutex> lock(gmu);
    if (got.size() >= 2) break;
  }
  const int64_t after = depz::sources::host_clock_ns() + depz::sources::utc_offset_ns();
  cap.close();
  CHECK(s.closed);
  REQUIRE(got.size() == 2);
  CHECK(got[0].payload == std::string(16, 'b'));  // trimmed from 20
  CHECK(got[0].pts_us == 0);
  CHECK(got[1].payload == std::string(16, 'c'));
  CHECK(got[1].pts_us == 33333);
  CHECK(got[1].sequence == got[0].sequence + 1);
  CHECK(cap.counts()[2] == 1);
  // The UTC of pts_us = 0: the arrival, not the capture library's time (5 s here).
  REQUIRE(cap.t0_utc_ns().has_value());
  CHECK(*cap.t0_utc_ns() >= before - INT64_C(50000000));
  CHECK(*cap.t0_utc_ns() <= after + INT64_C(50000000));
  REQUIRE(cap.t0_monotonic_ns().has_value());
  CHECK(*cap.t0_monotonic_ns() == INT64_C(5000000000));
}

TEST_CASE("the host clock's stream: the UTC of pts_us = 0 from the frame time") {
  Script s;
  s.frames.push_back(frame(jpeg('a'), INT64_C(7000000000)));
  depz::sources::CameraCapture cap(stand_in_options(s, "MJPG", "linux_monotonic", false));
  cap.open();
  auto f = cap.grab(1000);
  REQUIRE(f.has_value());
  CHECK(f->pts_us == 0);
  CHECK(cap.fourcc() == "MJPG");
  REQUIRE(cap.t0_utc_ns().has_value());
  const int64_t off = depz::sources::utc_offset_ns();
  CHECK(std::llabs(*cap.t0_utc_ns() - (INT64_C(7000000000) + off)) < INT64_C(50000000));
  cap.close();
}

TEST_CASE("a stream that stops: grab raises capture_stopped") {
  Script s;
  s.frames.push_back(frame(jpeg('a'), INT64_C(1000)));
  s.stop_after = true;
  depz::sources::CameraCapture cap(stand_in_options(s, "MJPG", "macos_avfoundation", true));
  cap.open();
  bool stopped = false;
  for (int i = 0; i < 50 && !stopped; i++) {
    try {
      (void)cap.grab(20);
    } catch (const DepzError &e) {
      CHECK(e.code() == DEPZ_E_CAPTURE_STOPPED);
      stopped = true;
    }
  }
  CHECK(stopped);
  cap.close();
}

TEST_CASE("a stream that stops mid-grab: grab_status gives capture_stopped, never an exception") {
  // (the C API's camera source reads frames through it on the pipeline's worker thread: a
  // DepzError out of that thread ended the process)
  Script s;
  s.frames.push_back(frame(jpeg('a'), INT64_C(1000)));
  s.stop_after = true;
  depz::sources::CameraCapture cap(stand_in_options(s, "MJPG", "macos_avfoundation", true));
  cap.open();
  bool stopped = false, framed = false;
  for (int i = 0; i < 50 && !stopped; i++) {
    depz::sources::GrabResult r;
    CHECK_NOTHROW(r = depz::sources::grab_status(cap, 20));
    if (r.status == DEPZ_OK) {
      CHECK(r.frame.has_value());
      framed = true;
    } else if (r.status == DEPZ_E_CAPTURE_STOPPED) {
      CHECK(r.message.find("stream stopped") != std::string::npos);
      CHECK_FALSE(r.frame.has_value());
      stopped = true;
    } else {
      CHECK(r.status == DEPZ_E_TIMEOUT);
    }
  }
  CHECK(framed);
  CHECK(stopped);
  cap.close();
}

// ---- the open tried again while the camera settles (Windows: OpenRetry) ------------------

namespace {

// tries[i]: the i-th open's stream; a try without frames stops before its first frame.
struct Tries {
  std::deque<Script> tries;
  size_t opened = 0;
  std::vector<int> paused;
  depz::sources::OpenRetry retry() {
    depz::sources::OpenRetry r;
    r.pauses_ms = {250, 500, 1000, 1250, 2000};  // Windows' table (platform_open_retry)
    r.pause = [this](int ms) { paused.push_back(ms); };
    r.first_frame_ms = 2000;
    return r;
  }
  depz::sources::CaptureOptions next() {
    Script &s = tries.at(opened++);
    return stand_in_options(s, "MJPG", "windows_dshow", false);
  }
  Script &add(bool frames) {
    Script &s = tries.emplace_back();
    if (frames) s.frames.push_back(frame(jpeg('a'), INT64_C(1000)));
    else s.stop_after = true;
    return s;
  }
};

}  // namespace

TEST_CASE("open under retry: a stream that stops before its first frame is opened again, then runs") {
  Tries t;
  t.add(false);
  t.add(false);
  t.add(true);
  std::vector<std::pair<depz_log_level, std::string>> logged;
  auto cap = depz::sources::open_capture([&] { return t.next(); }, t.retry(),
                                         [&](depz_log_level level, const std::string &m) { logged.emplace_back(level, m); });
  REQUIRE(cap);
  CHECK(t.opened == 3);
  CHECK(t.paused == std::vector<int>{250, 500});
  // each try given up: INFO, as the reference's "not found ...; looking again" (its warning is the
  // failed try's own: the pump's "stream stopped while it opened")
  REQUIRE(logged.size() == 2);
  for (const auto &[level, m] : logged) {
    CHECK(level == DEPZ_LOG_INFO);
    CHECK(m.find("tried again in") != std::string::npos);
  }
  CHECK(t.tries[0].closed);  // each given-up try's stream closed
  CHECK(t.tries[1].closed);
  CHECK_FALSE(t.tries[2].closed);
  const auto f = cap->grab(1000);  // the first frame, waited for in the open, is kept for grab
  REQUIRE(f.has_value());
  cap->close();
}

TEST_CASE("open under retry: a stream that always stops is camera_not_found after 5.0 s of pauses") {
  Tries t;
  for (int i = 0; i < 6; i++) t.add(false);
  try {
    (void)depz::sources::open_capture([&] { return t.next(); }, t.retry());
    FAIL("no failure");
  } catch (const DepzError &e) {
    CHECK(e.code() == DEPZ_E_CAMERA_NOT_FOUND);
    CHECK(std::string(e.what()).find("stopped before its first frame") != std::string::npos);
    CHECK(e.details().find("\"os_error\"") != std::string::npos);
  }
  CHECK(t.opened == 6);
  CHECK(t.paused == std::vector<int>{250, 500, 1000, 1250, 2000});
}

TEST_CASE("open under retry: a stream that opens silent (no frame, no failure) is opened again, then runs (F-win-09)") {
  // A real Varius on Windows: the first open stops (the camera leaves the bus), the next one
  // opens on the camera while it re-enumerates and its stream stays silent for ever; taken as
  // open, the pipeline got no frame at all (no_frames "although its stream is open").
  Tries t;
  t.add(false);
  t.add(false);
  t.tries.emplace_back();  // silent: no frame, no failure
  t.add(true);
  auto retry = t.retry();
  retry.first_frame_ms = 200;
  std::vector<std::string> logged;
  auto cap = depz::sources::open_capture([&] { return t.next(); }, retry,
                                         [&](depz_log_level, const std::string &m) { logged.push_back(m); });
  REQUIRE(cap);
  CHECK(t.opened == 4);
  CHECK(t.paused == std::vector<int>{250, 500, 1000});
  CHECK(t.tries[2].closed);  // the silent try's stream closed
  CHECK_FALSE(t.tries[3].closed);
  REQUIRE(logged.size() == 3);
  CHECK(logged[2].find("no first frame (no frame within 200 ms)") != std::string::npos);
  const auto f = cap->grab(1000);
  REQUIRE(f.has_value());
  cap->close();
}

TEST_CASE("open under retry: a stream silent to the last try is no_frames, every stream closed") {
  Tries t;
  for (int i = 0; i < 6; i++) t.tries.emplace_back();
  auto retry = t.retry();
  retry.first_frame_ms = 50;
  try {
    (void)depz::sources::open_capture([&] { return t.next(); }, retry);
    FAIL("no failure");
  } catch (const DepzError &e) {
    CHECK(e.code() == DEPZ_E_NO_FRAMES);
    CHECK(std::string(e.what()).find("gave no frame (no frame within 50 ms), also after 5 more tries") !=
          std::string::npos);
    CHECK(e.details().find("\"serial\"") != std::string::npos);
  }
  CHECK(t.opened == 6);
  CHECK(t.paused == std::vector<int>{250, 500, 1000, 1250, 2000});
  for (const auto &s : t.tries) CHECK(s.closed);
}

TEST_CASE("open under retry: a camera not found for a moment is looked for again; other failures at once") {
  {
    Tries t;
    t.add(true);
    int asked = 0;
    auto cap = depz::sources::open_capture(
        [&] {
          if (asked++ < 2) throw DepzError(DEPZ_E_CAMERA_NOT_FOUND, "camera RRX6L1PSJ4 is not attached");
          return t.next();
        },
        t.retry());
    CHECK(asked == 3);
    CHECK(t.paused == std::vector<int>{250, 500});
    cap->close();
  }
  {
    Tries t;
    int asked = 0;
    CHECK_THROWS_AS(depz::sources::open_capture(
                        [&]() -> depz::sources::CaptureOptions {
                          asked++;
                          throw DepzError(DEPZ_E_CAMERA_BUSY, "busy");
                        },
                        t.retry()),
                    DepzError);
    CHECK(asked == 1);
    CHECK(t.paused.empty());
  }
}

TEST_CASE("open without retry (Linux, macOS): one try, the first frame not waited for") {
  Tries t;
  t.add(false);
  depz::sources::OpenRetry none;
  auto cap = depz::sources::open_capture([&] { return t.next(); }, none);
  CHECK(t.opened == 1);
  cap->close();
  const std::vector<int> table{250, 500, 1000, 1250, 2000};
  (void)table;
#if defined(_WIN32) || defined(__APPLE__)
  CHECK(depz::sources::platform_find_retry().pauses_ms == table);
#else
  CHECK(depz::sources::platform_find_retry().pauses_ms.empty());
#endif
#if !defined(_WIN32)
  CHECK(depz::sources::platform_open_retry().pauses_ms.empty());
#else
  CHECK(depz::sources::platform_open_retry().pauses_ms == std::vector<int>{250, 500, 1000, 1250, 2000});
#endif
}

TEST_CASE("settle: tried again while settling, at most after each pause; the settling refusals") {
  using depz::sources::settling_refusal;
  CHECK(settling_refusal(DEPZ_E_CAMERA_NOT_FOUND, "{}"));
  CHECK(settling_refusal(DEPZ_E_IO_ERROR, R"({"reason": "flash_read_failed", "os_error": "x"})"));
  CHECK_FALSE(settling_refusal(DEPZ_E_IO_ERROR, R"({"reason": "other"})"));
  CHECK_FALSE(settling_refusal(DEPZ_E_IO_ERROR, "not json"));
  CHECK_FALSE(settling_refusal(DEPZ_E_NO_CALIBRATION, "{}"));
  CHECK_FALSE(settling_refusal(DEPZ_E_CAMERA_PERMISSION_DENIED, "{}"));
  Tries t;
  int n = 0;
  CHECK(depz::sources::settle<int>(t.retry(), [&] { return ++n; }, [](int r) { return r < 3; }) == 3);
  CHECK(t.paused == std::vector<int>{250, 500});
  Tries u;
  n = 0;
  CHECK(depz::sources::settle<int>(u.retry(), [&] { return ++n; }, [](int) { return true; }) == 6);
  CHECK(u.paused == std::vector<int>{250, 500, 1000, 1250, 2000});
}

// ---- the controls opened beside the stream (CameraSource.open: open_controls) -----------
//
// after_open stands for sources.cpp's controls open: its camera_not_found closes the
// just-opened stream and is the try's failure (tried again while the camera settles, a
// camera that left the USB bus at its stream start; else raised at once); any other
// failure is raised at once, the stream closed. controls_or_none: what the open keeps.

TEST_CASE("controls open under retry: camera_not_found while the camera re-enumerates is tried again with the stream") {
  Tries t;
  t.add(true);
  t.add(true);
  int asked = 0;
  auto cap = depz::sources::open_capture([&] { return t.next(); }, t.retry(), {},
                                         [&](depz::sources::CameraCapture &) {
                                           if (asked++ == 0)
                                             throw DepzError(DEPZ_E_CAMERA_NOT_FOUND, "camera RRX6L1PSJ4: no controls");
                                         });
  REQUIRE(cap);
  CHECK(asked == 2);
  CHECK(t.opened == 2);
  CHECK(t.paused == std::vector<int>{250});
  CHECK(t.tries[0].closed);  // the stream whose controls were not found, closed
  CHECK_FALSE(t.tries[1].closed);
  cap->close();
}

TEST_CASE("controls open under retry: camera_not_found to the end fails the open after 5.0 s, every stream closed") {
  Tries t;
  for (int i = 0; i < 6; i++) t.add(true);
  try {
    (void)depz::sources::open_capture([&] { return t.next(); }, t.retry(), {}, [](depz::sources::CameraCapture &) {
      throw DepzError(DEPZ_E_CAMERA_NOT_FOUND, "camera RRX6L1PSJ4: no controls");
    });
    FAIL("no failure");
  } catch (const DepzError &e) {
    CHECK(e.code() == DEPZ_E_CAMERA_NOT_FOUND);
  }
  CHECK(t.opened == 6);
  CHECK(t.paused == std::vector<int>{250, 500, 1000, 1250, 2000});
  for (auto &s : t.tries) CHECK(s.closed);
}

TEST_CASE("controls open: another failure is raised at once, the stream closed (with and without retry)") {
  for (const bool retry : {true, false}) {
    Tries t;
    t.add(true);
    t.add(true);
    const depz::sources::OpenRetry r = retry ? t.retry() : depz::sources::OpenRetry{};
    CHECK_THROWS_AS(depz::sources::open_capture([&] { return t.next(); }, r, {},
                                                [](depz::sources::CameraCapture &) {
                                                  throw DepzError(DEPZ_E_IO_ERROR, "controls: transfer failed");
                                                }),
                    DepzError);
    CHECK(t.opened == 1);
    CHECK(t.paused.empty());
    CHECK(t.tries[0].closed);
  }
}

TEST_CASE("controls open without retry (Linux, macOS): camera_not_found fails the open at once, the stream closed") {
  Tries t;
  t.add(true);
  t.add(true);
  try {
    (void)depz::sources::open_capture([&] { return t.next(); }, depz::sources::OpenRetry{}, {},
                                      [](depz::sources::CameraCapture &) {
                                        throw DepzError(DEPZ_E_CAMERA_NOT_FOUND, "camera RRX6L1PSJ4: other unit");
                                      });
    FAIL("no failure");
  } catch (const DepzError &e) {
    CHECK(e.code() == DEPZ_E_CAMERA_NOT_FOUND);
  }
  CHECK(t.opened == 1);
  CHECK(t.tries[0].closed);
}

TEST_CASE("controls_or_none: camera_not_found raised, any other DepzError gives none") {
  using depz::sources::controls_or_none;
  auto ok = controls_or_none([]() -> std::shared_ptr<int> { return std::make_shared<int>(7); });
  REQUIRE(ok);
  CHECK(*ok == 7);
  for (const depz_status code : {DEPZ_E_IO_ERROR, DEPZ_E_CAMERA_BUSY, DEPZ_E_CAMERA_PERMISSION_DENIED}) {
    std::string told;
    auto none = controls_or_none([code]() -> std::shared_ptr<int> { throw DepzError(code, "no controls"); },
                                 [&told](const std::string &why) { told = why; });
    CHECK_FALSE(none);
    CHECK(told == "no controls");  // warned of (the reference's camera-controls open failed)
  }
  try {
    (void)controls_or_none(
        []() -> std::shared_ptr<int> { throw DepzError(DEPZ_E_CAMERA_NOT_FOUND, "camera RRX6L1PSJ4 is away"); });
    FAIL("no failure");
  } catch (const DepzError &e) {
    CHECK(e.code() == DEPZ_E_CAMERA_NOT_FOUND);
  }
}

namespace {

// Every frame the fan-out sees, until n came.
struct Fanned {
  std::mutex mu;
  std::vector<depz::recording::RecFrame> got;
  void operator()(const depz::recording::RecFrame &f) {
    std::lock_guard<std::mutex> lock(mu);
    got.push_back(f);
  }
  size_t wait(size_t n) {
    for (int i = 0; i < 500; i++) {
      {
        std::lock_guard<std::mutex> lock(mu);
        if (got.size() >= n) return got.size();
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    std::lock_guard<std::mutex> lock(mu);
    return got.size();
  }
};

// A control handle that is a table, counting the reads (the stand-in camera's).
class TableControls final : public depz::platform::CameraControls {
 public:
  std::map<std::string, int64_t> values;
  std::map<std::string, int> reads;
  std::mutex mu;
  std::optional<int64_t> get(const std::string &name) override {
    std::lock_guard<std::mutex> lock(mu);
    reads[name]++;
    auto it = values.find(name);
    return it == values.end() ? std::nullopt : std::optional<int64_t>(it->second);
  }
  bool set(const std::string &, int64_t) override { return false; }
  void close() override {}
  int read(const std::string &name) {
    std::lock_guard<std::mutex> lock(mu);
    return reads[name];
  }
};

}  // namespace

// ---- the level of a stream's stop: during the open a warning (the open tells it), after an error ----

namespace {

struct Logged {
  std::mutex mu;
  std::vector<std::pair<depz_log_level, std::string>> lines;
  std::function<void(depz_log_level, const std::string &)> fn() {
    return [this](depz_log_level l, const std::string &m) {
      std::lock_guard<std::mutex> lock(mu);
      lines.emplace_back(l, m);
    };
  }
  int count(depz_log_level level, const char *text) {
    std::lock_guard<std::mutex> lock(mu);
    int n = 0;
    for (const auto &[l, m] : lines)
      if (l == level && m.find(text) != std::string::npos) n++;
    return n;
  }
};

}  // namespace

TEST_CASE("a reopen goes on: the frames' sequence, the stats, the fan-out from the stream's first frame") {
  // CameraSource keeps its fan-out, _sequence and _packets_without_time across a reopen; the
  // native source gives a new capture the earlier one's counts and its fan-out (open_camera).
  Script s;
  s.frames.push_back(frame(jpeg('a'), std::nullopt));  // no time: counted
  s.frames.push_back(frame(jpeg('b'), INT64_C(1000000000)));
  s.frames.push_back(frame(jpeg('c'), INT64_C(1033000000)));
  Fanned first;
  auto fan_first = [&](depz::sources::CaptureOptions &o) { o.fanout = std::ref(first); };
  depz::sources::CameraCapture a(stand_in_options(s, "MJPG", "linux_monotonic", false, fan_first));
  a.open();
  REQUIRE(first.wait(2) == 2);
  a.close();
  const auto before = a.recording_stats();
  CHECK(before[0] == 2);
  CHECK(before[2] == 1);

  s.frames.push_back(frame(jpeg('d'), INT64_C(3000000000)));
  Fanned second;
  auto carried = [&](depz::sources::CaptureOptions &o) {
    o.t0_monotonic_ns = a.t0_monotonic_ns();
    o.frames_read_before = before[0];
    o.without_time_before = before[2];
    o.fanout = std::ref(second);
  };
  depz::sources::CameraCapture b(stand_in_options(s, "MJPG", "linux_monotonic", false, carried));
  b.open();
  REQUIRE(second.wait(1) == 1);  // the first frame of the new stream reached the fan-out
  b.close();
  CHECK(second.got[0].sequence == 3);  // the sequence goes on
  CHECK(second.got[0].pts_us == 2000000);  // from the first stream's origin
  const auto after = b.recording_stats();
  CHECK(after[0] == 3);
  CHECK(after[2] == 1);
}

TEST_CASE("a stream without JPEG headers: three frames in a row, its first, tell it, once; damaged ones do not") {
  // the reference: test_headerless_start.py
  const std::string whole = jpeg('a'), bad = "zz" + whole.substr(2);  // FF D9 at its end, no FF D8
  struct Got {
    bool frame = false, headerless = false, again = false;
    int64_t read = 0, lost = 0;
  };
  auto run = [&](const std::string &fourcc, const std::vector<std::string> &payloads) {
    Script s;
    for (size_t k = 0; k < payloads.size(); k++)
      s.frames.push_back(frame(payloads[k], INT64_C(1000000000) + static_cast<int64_t>(k) * INT64_C(33000000)));
    depz::sources::CameraCapture cap(stand_in_options(s, fourcc, "linux_monotonic", false));
    cap.open();
    for (int i = 0; i < 500 && cap.recording_stats()[0] < static_cast<int64_t>(payloads.size()); i++)
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    Got g;
    g.frame = cap.grab(0).has_value();  // (returns at once for a stream without headers)
    g.headerless = cap.take_headerless();
    g.again = cap.take_headerless();
    g.read = cap.recording_stats()[0];
    g.lost = cap.recording_stats()[1];
    cap.close();
    return g;
  };
  const Got none = run("MJPG", {bad, bad, bad, bad});
  CHECK_FALSE(none.frame);
  CHECK(none.headerless);
  CHECK_FALSE(none.again);
  CHECK(none.read == 4);
  CHECK(none.lost == 4);
  for (const auto &payloads : std::vector<std::vector<std::string>>{
           {bad, whole}, {bad, bad, whole}, {whole, bad, bad, bad, bad, whole}, {whole.substr(0, 15), bad, bad, bad, whole}}) {
    CAPTURE(payloads.size());
    const Got g = run("MJPG", payloads);
    CHECK(g.frame);
    CHECK_FALSE(g.headerless);
  }
  const Got raw = run("YUYV", {std::string(16, 'a'), std::string(16, 'b'), std::string(16, 'c')});
  CHECK(raw.frame);
  CHECK_FALSE(raw.headerless);
}

TEST_CASE("a JPEG that came without its end goes to nobody, is counted in frames_lost and said once in 10 s") {
  // contracts/imaging/jpeg_end.json; the reference: test_jpeg_end.py
  const std::string whole = jpeg('a');
  auto run = [&](const std::string &fourcc, const std::vector<std::string> &payloads, size_t reach, auto &&check) {
    Script s;
    for (size_t k = 0; k < payloads.size(); k++)
      s.frames.push_back(frame(payloads[k], INT64_C(1000000000) + static_cast<int64_t>(k) * INT64_C(33000000)));
    Fanned fanned;
    Logged log;
    depz::sources::CameraCapture cap(stand_in_options(s, fourcc, "linux_monotonic", false,
                                                      [&](depz::sources::CaptureOptions &o) {
                                                        o.fanout = std::ref(fanned);
                                                        o.log = log.fn();
                                                      }));
    cap.open();
    REQUIRE(fanned.wait(reach) == reach);
    cap.close();
    check(fanned, cap, log.count(DEPZ_LOG_WARNING, "a part of its JPEG is missing"));
  };
  run("MJPG", {whole, whole.substr(0, 15), whole, whole.substr(0, 8) + "\xd9", whole + std::string(4, '\0')}, 3,
      [&](const Fanned &fanned, const depz::sources::CameraCapture &cap, int said) {
        CHECK(fanned.got[0].sequence == 1);  // the gaps stay visible
        CHECK(fanned.got[1].sequence == 3);
        CHECK(fanned.got[2].sequence == 5);
        CHECK(fanned.got[2].pts_us == 4 * 33000);
        const auto stats = cap.recording_stats();
        CHECK(stats[0] == 5);
        CHECK(stats[1] == 2);
        CHECK(stats[2] == 0);
        CHECK(cap.counts()[0] == 3);
        CHECK(said == 1);
      });
  // another format has no such mark
  run("YUYV", {std::string(16, 'a'), std::string(16, 'b')}, 2,
      [&](const Fanned &, const depz::sources::CameraCapture &cap, int said) {
        CHECK(cap.recording_stats()[1] == 0);
        CHECK(said == 0);
      });
}

TEST_CASE("a picture with the calibration strip goes to nobody, is not lost and takes no sequence") {
  // contracts/first-frames; the reference: test_start_pictures.py
  auto picture = [](bool strip) {  // YUYV, 320 x 64
    std::string p(320 * 64 * 2, '\x5a');
    for (size_t y = 0; strip && y < 4; y++)
      for (size_t x = 0; x < 64; x++) p[(y * 320 + x) * 2] = (0xD52C >> (15 - x / 4) & 1) ? '\xeb' : '\x10';
    return p;
  };
  const std::string seen = "s.s.s.......";
  Script s;
  s.width = 320;
  s.height = 64;
  for (size_t k = 0; k < seen.size(); k++)
    s.frames.push_back(frame(picture(seen[k] == 's'), INT64_C(1000000000) + static_cast<int64_t>(k) * INT64_C(33000000)));
  Fanned fanned;
  Logged log;
  depz::sources::CameraCapture cap(stand_in_options(s, "YUYV", "linux_monotonic", false,
                                                    [&](depz::sources::CaptureOptions &o) {
                                                      o.width = 320;
                                                      o.height = 64;
                                                      o.fanout = std::ref(fanned);
                                                      o.log = log.fn();
                                                      o.frames_read_before = 10;  // an earlier stream: 2 of them left out
                                                      o.frames_skipped_before = 2;
                                                    }));
  cap.open();
  REQUIRE(fanned.wait(9) == 9);
  cap.close();
  size_t k = 0;
  for (size_t i = 0; i < seen.size(); i++) {
    if (seen[i] == 's') continue;
    CHECK(fanned.got[k].payload == picture(false));
    CHECK(fanned.got[k].sequence == 9 + static_cast<int64_t>(k));       // no gap
    CHECK(fanned.got[k].pts_us == static_cast<int64_t>(i) * 33000);  // its own time
    k++;
  }
  const auto stats = cap.recording_stats();
  CHECK(stats[0] == 10 + 12);
  CHECK(stats[1] == 0);
  CHECK(cap.skipped_at_start()[0] == 3);
  CHECK(cap.skipped_at_start()[1] == 5);
  CHECK(log.count(DEPZ_LOG_WARNING, "strip") == 0);
}

TEST_CASE("strips after many clean pictures go to nobody either") {
  // a Clarity's start with two changes of the exposure while its strip was hidden; its firmware not known to send one
  const std::string strip = [] {  // YUYV, 320 x 64
    std::string p(320 * 64 * 2, '\x5a');
    for (size_t y = 0; y < 4; y++)
      for (size_t x = 0; x < 64; x++) p[(y * 320 + x) * 2] = (0xD52C >> (15 - x / 4) & 1) ? '\xeb' : '\x10';
    return p;
  }();
  const std::string clean(320 * 64 * 2, '\x5a'), seen = "ss.s......s.s.s.s........";
  Script s;
  s.width = 320;
  s.height = 64;
  for (size_t k = 0; k < seen.size(); k++)
    s.frames.push_back(frame(seen[k] == 's' ? strip : clean, INT64_C(1000000000) + static_cast<int64_t>(k) * INT64_C(33000000)));
  Fanned fanned;
  depz::sources::CameraCapture cap(stand_in_options(s, "YUYV", "linux_monotonic", false, [&](depz::sources::CaptureOptions &o) {
    o.width = 320;
    o.height = 64;
    o.fanout = std::ref(fanned);
  }));
  cap.open();
  REQUIRE(fanned.wait(18) == 18);
  cap.close();
  for (const auto &f : fanned.got) CHECK(f.payload == clean);
  CHECK(cap.skipped_at_start()[0] == 7);
}

TEST_CASE("a scene that looks like a strip: nothing is left out unless the camera's firmware is known to send one") {
  std::string scene;  // YUYV, 1280 x 40, a sharp edge where a strip would end (line 24)
  for (int y = 0; y < 40; y++)
    for (int x = 0; x < 1280; x++) scene += {static_cast<char>((y < 24 ? 60 : 110) + x % 7), '\x80'};
  for (const bool sends : {false, true}) {
    CAPTURE(sends);
    Script s;
    s.width = 1280;
    s.height = 40;
    for (int i = 0; i < 20; i++) s.frames.push_back(frame(scene, INT64_C(1000000000) + i * INT64_C(33333333)));
    std::atomic<int> given{0};
    auto small = [&](depz::sources::CaptureOptions &o) {
      o.fourcc = "YUYV";
      o.width = 1280;
      o.height = 40;
      o.sends_strip = sends;
      o.fanout = [&](const depz::recording::RecFrame &) { given++; };
    };
    depz::sources::CameraCapture cap(stand_in_options(s, "YUYV", "linux_monotonic", false, small));
    cap.open();
    const int want = sends ? 17 : 20;
    for (int i = 0; i < 500 && given < want; i++) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    CHECK(given == want);
    CHECK(cap.skipped_at_start()[0] == 20 - want);
    cap.close();
  }
}

TEST_CASE("the timing controls: read when the controls come, read back every exposure_poll_ns of arrival") {
  Script s;  // its frames come after the open's reads are checked: the pump would poll at the 4th
  auto controls = std::make_shared<TableControls>();
  controls->values = {{"auto_exposure", 1}, {"exposure", 100}, {"power_line_frequency", 1}};
  // the arrival is the frame's own time (a fixed host clock): polls at 0 + 1 s
  auto now = std::make_shared<std::atomic<int64_t>>(INT64_C(1000000000));
  Fanned fanned;
  auto timed = [&](depz::sources::CaptureOptions &o) {
    o.camera_family = "varius";
    o.host_clock_ns = [now] { return now->load(); };
    o.fanout = [&fanned, now](const depz::recording::RecFrame &f) {
      now->fetch_add(400000000);
      fanned(f);
    };
  };
  depz::sources::CameraCapture cap(stand_in_options(s, "MJPG", "linux_monotonic", false, timed));
  cap.set_controls(controls);  // given before the open: read at it
  CHECK(controls->read("exposure") == 0);
  cap.open();
  CHECK(controls->read("auto_exposure") == 1);  // at open
  CHECK(controls->read("exposure") == 1);
  CHECK(controls->read("power_line_frequency") == 1);
  {
    std::lock_guard<std::mutex> lock(s.mu);
    for (int k = 0; k < 4; k++) s.frames.push_back(frame(jpeg('a'), INT64_C(1000000000) + k * 400000000));
  }
  REQUIRE(fanned.wait(4) == 4);
  cap.close();
  // arrivals 1.0, 1.4, 1.8, 2.2 s; the poll is due at 2.0 s: once, at the fourth frame
  CHECK(controls->read("exposure") == 2);
  CHECK(controls->read("gain") == 2);
  CHECK(controls->read("brightness") == 0);  // only the timing controls
}

TEST_CASE("the exposure of the frames: from the controls read at open and read back (the reference's frame timer)") {
  // a Varius 640x360@10 stereo MJPG under auto exposure (aperture priority, as a dim scene leaves
  // it): the control's value is not its exposure (readback_under_auto false), it is at most the
  // auto exposure's longest; then another program sets a manual exposure, which the first
  // read-back finds and the frames take the latency after it: a value the source did not write
  // (no filter known) is somewhere in the unstretched frame. Without the controls read (rc1) the
  // exposure was unknown: exposure = uncertainty = half the period.
  Script s;
  s.height = 360;
  constexpr int kFrames = 12;
  constexpr int64_t kPeriod = 100000000;
  for (int k = 0; k < kFrames; k++) s.frames.push_back(frame(jpeg('a'), INT64_C(1000000000) + k * kPeriod));
  // DirectShow's log2 seconds on Windows, the UVC value elsewhere
  const bool dshow = depz::timing::this_platform() == depz::timing::Platform::win32;
  const int64_t at_open = dshow ? -4 : 9984, set_later = dshow ? -7 : 500;
  auto controls = std::make_shared<TableControls>();
  controls->values = {{"auto_exposure", 3}, {"exposure", at_open}, {"power_line_frequency", 1}};
  auto now = std::make_shared<std::atomic<int64_t>>(INT64_C(1000000000));
  Fanned fanned;
  std::atomic<int> seen{0};
  auto timed = [&](depz::sources::CaptureOptions &o) {
    o.camera_family = "varius";
    o.height = 360;
    o.fps = 10;
    o.stereo = true;
    o.exposure_poll_ns = 150000000;  // CameraSource(exposure_poll_s=0.15)
    o.host_clock_ns = [now] { return now->load(); };
    o.fanout = [&, now](const depz::recording::RecFrame &f) {
      now->fetch_add(kPeriod);
      if (++seen == 3) {  // after frame 2: the camera changes, no write of the SDK
        std::lock_guard<std::mutex> lock(controls->mu);
        controls->values["auto_exposure"] = 1;
        controls->values["exposure"] = set_later;
      }
      fanned(f);
    };
  };
  depz::sources::CameraCapture cap(stand_in_options(s, "MJPG", "linux_monotonic", false, timed));
  cap.set_controls(controls);
  cap.open();
  REQUIRE(fanned.wait(kFrames) == kFrames);
  cap.close();

  using namespace depz::timing;
  const std::optional<TimingModel> model = timing_model("varius", "MJPG", 360, true, kPeriod);
  REQUIRE(model);
  const auto in_auto = exposure_estimate(&*model, true, std::nullopt, kPeriod, kPeriod, std::nullopt,
                                         auto_longest_exposure(&*model, 1));
  const auto unknown = exposure_estimate(&*model, std::nullopt, std::nullopt, kPeriod, kPeriod);
  const auto manual = exposure_estimate(&*model, false, std::nullopt, kPeriod, kPeriod);
  CHECK(in_auto != unknown);
  CHECK(manual != in_auto);
  CHECK(manual != unknown);
  // frame k arrives at open + k periods; read back at arrivals >= the last read + 150 ms: frame 2
  // (before the change, made once frame 2 is out), then frame 4: in force from frame 4 + 1 + latency
  const int64_t from = 4 + 1 + exposure_latency(&*model, true, kPeriod).frames;
  REQUIRE(from < kFrames);
  std::lock_guard<std::mutex> lock(fanned.mu);
  for (size_t i = 0; i < fanned.got.size(); i++) {
    const depz::recording::RecFrame &f = fanned.got[i];
    REQUIRE(f.timing);
    const int64_t n = static_cast<int64_t>(i);  // the stream's frame number (every frame is fanned out)
    const auto want = n < from ? in_auto : manual;
    INFO("frame " << n);
    CHECK(f.timing->exposure_ns == want.first);
    CHECK(f.timing->exposure_uncertainty_ns == want.second);
  }
}

TEST_CASE("the manual exposure another program left is known from the first frame, unless the source wrote first") {
  // the reference: test_camera_source_timing.py test_the_manual_exposure_another_program_left
  if (depz::timing::this_platform() != depz::timing::Platform::linux) return;
  constexpr int64_t kPeriod = 33333333;
  for (const std::string written : {"", "brightness", "power_line_frequency", "gain", "exposure", "auto_exposure"}) {
    CAPTURE(written);
    Script s;
    s.height = 720;
    auto controls = std::make_shared<TableControls>();
    controls->values = {{"auto_exposure", 1}, {"exposure", 32}, {"power_line_frequency", 1}, {"gain", 0}};
    Fanned fanned;
    depz::sources::CameraCapture cap(stand_in_options(s, "MJPG", "linux_monotonic", false,
                                                      [&](depz::sources::CaptureOptions &o) {
                                                        o.camera_family = "varius";
                                                        o.height = 720;
                                                        o.fps = 30;
                                                        o.stereo = true;
                                                        o.fanout = [&](const depz::recording::RecFrame &f) {
                                                          fanned(f);
                                                        };
                                                      }));
    cap.note_write("exposure", 32, 1.0);  // before the stream: the camera takes it at the start
    cap.open();
    if (!written.empty()) cap.note_write(written, static_cast<double>(controls->values.at(written == "brightness" ? "gain" : written)), 1.0)();
    cap.set_controls(controls);
    {
      std::lock_guard<std::mutex> lock(s.mu);
      for (int k = 0; k < 4; k++) s.frames.push_back(frame(jpeg('a'), INT64_C(1000000000) + k * kPeriod));
    }
    REQUIRE(fanned.wait(4) == 4);
    cap.close();
    for (const depz::recording::RecFrame &f : fanned.got) {
      REQUIRE(f.timing);
      if (written.empty() || written == "brightness") {
        CHECK(std::llabs(f.timing->exposure_ns - 1247000) < 5000);
        CHECK(f.timing->exposure_uncertainty_ns < 250000);
      } else {
        CHECK(f.timing->exposure_uncertainty_ns > 10000000);
      }
    }
  }
}

TEST_CASE("a write before the first frame is in doubt a frame either way: no frame is sure of a value it may not have") {
  // the reference: test_camera_source_timing.py test_a_write_before_the_first_frame_is_in_doubt_a_frame_either_way
  if (depz::timing::this_platform() != depz::timing::Platform::linux) return;
  constexpr int64_t kPeriod = 33333333, kHeld = 1247000, kNew = 4987000;
  Script s;
  s.height = 720;
  auto controls = std::make_shared<TableControls>();
  controls->values = {{"auto_exposure", 1}, {"exposure", 32}, {"power_line_frequency", 1}, {"gain", 0}};
  Fanned fanned;
  depz::sources::CameraCapture cap(stand_in_options(s, "MJPG", "linux_monotonic", false,
                                                    [&](depz::sources::CaptureOptions &o) {
                                                      o.camera_family = "varius";
                                                      o.height = 720;
                                                      o.fps = 30;
                                                      o.stereo = true;
                                                      o.fanout = [&](const depz::recording::RecFrame &f) { fanned(f); };
                                                    }));
  cap.open();
  cap.set_controls(controls);
  cap.note_write("exposure", 128, 1.0);
  {
    std::lock_guard<std::mutex> lock(s.mu);
    for (int k = 0; k < 8; k++) s.frames.push_back(frame(jpeg('a'), INT64_C(1000000000) + k * kPeriod));
  }
  REQUIRE(fanned.wait(8) == 8);
  cap.close();
  for (size_t k = 0; k < fanned.got.size(); k++) {
    CAPTURE(k);
    const auto &t = fanned.got[k].timing;
    REQUIRE(t);
    if (k < 5) CHECK(std::llabs(t->exposure_ns - kHeld) <= t->exposure_uncertainty_ns);
    if (k >= 3) CHECK(std::llabs(t->exposure_ns - kNew) <= t->exposure_uncertainty_ns);
    CHECK((t->exposure_uncertainty_ns < 250000) == (k < 3 || k >= 5));
  }
}

TEST_CASE("the camera's clock read by command: its frames are timed by it, the others by their arrival") {
  // open_command_clock (Windows: the closed part's), asked for only for a family with a model that uses it
  struct Clock final : depz::sources::CommandClockSource {
    std::shared_ptr<std::atomic<int>> alive;
    int asked = 0;
    explicit Clock(std::shared_ptr<std::atomic<int>> a) : alive(std::move(a)) { ++*alive; }
    ~Clock() override { --*alive; }
    std::optional<depz::timing::ReadoutEnd> frame(int64_t arrival_ns, std::optional<int64_t>) override {
      if (asked++ % 2) return std::nullopt;
      return depz::timing::ReadoutEnd{arrival_ns - 5000000, 400000, 33333000};
    }
  };
  for (const std::string family : {"varius", "odin", ""}) {
    INFO("family " << family);
    Script s;
    s.height = 720;
    for (int k = 0; k < 4; k++) s.frames.push_back(frame(jpeg('a'), INT64_C(1000000000) + k * INT64_C(33333000)));
    auto alive = std::make_shared<std::atomic<int>>(0);
    std::vector<int64_t> hz;
    Fanned fanned;
    auto with_clock = [&](depz::sources::CaptureOptions &o) {
      o.camera_family = family;
      o.height = 720;
      o.fanout = std::ref(fanned);
      o.host_clock_ns = [] { return INT64_C(1100000000); };
      o.open_command_clock = [&hz, alive](int64_t clock_hz, std::function<void(const std::string &)>) {
        hz.push_back(clock_hz);
        return std::make_unique<Clock>(alive);
      };
    };
    depz::sources::CameraCapture cap(stand_in_options(s, "MJPG", "linux_monotonic", false, with_clock));
    cap.open();
    REQUIRE(fanned.wait(4) == 4);
    CHECK(alive->load() == (family == "varius" ? 1 : 0));
    const auto model = cap.timing_model();
    cap.close();
    CHECK(alive->load() == 0);
    CHECK(hz == (family == "varius" ? std::vector<int64_t>{48000000} : std::vector<int64_t>{}));
    std::lock_guard<std::mutex> lock(fanned.mu);
    for (size_t i = 0; i < 4; i++) {
      REQUIRE(fanned.got[i].timing);
      const auto &t = *fanned.got[i].timing;
      const bool by_clock = family == "varius" && i % 2 == 0;
      CHECK((t.time_source == "device_clock") == by_clock);
      if (by_clock)
        CHECK(t.exposure_end_ns == INT64_C(1100000000) - 5000000 + *model->next_offset_ns);  // the arrival: the pump's clock
      CHECK((t.timestamp_uncertainty_ns >= 400000) == true);
      if (by_clock) CHECK(t.timestamp_uncertainty_ns < 1500000);
    }
  }
}

TEST_CASE("the clock read by command is not opened while the open still sets the controls") {
  Script s;
  s.height = 720;
  for (int k = 0; k < 4; k++) s.frames.push_back(frame(jpeg('a'), INT64_C(1000000000) + k * INT64_C(33333000)));
  std::atomic<int> opened{0}, frames{0};
  std::atomic<bool> released{false};
  std::vector<int> at_frame;
  depz::sources::CameraCapture cap(stand_in_options(s, "MJPG", "windows_dshow", false, [&](depz::sources::CaptureOptions &o) {
    o.camera_family = "varius";
    o.height = 720;
    o.hold_command_clock = true;
    o.fanout = [&](const depz::recording::RecFrame &) {  // the pump's thread: it waits for the release at the third
      at_frame.push_back(opened);
      if (++frames == 3)
        for (int i = 0; i < 2000 && !released; i++) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    };
    o.open_command_clock = [&opened](int64_t, std::function<void(const std::string &)>) {
      ++opened;
      return std::unique_ptr<depz::sources::CommandClockSource>();
    };
  }));
  cap.open();
  for (int i = 0; i < 2000 && frames < 3; i++) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  CHECK(opened == 0);
  cap.release_command_clock();
  released = true;
  for (int i = 0; i < 2000 && frames < 4; i++) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  cap.close();
  CHECK(at_frame == std::vector<int>{0, 0, 0, 1});
}

TEST_CASE("a frame that comes late counts as lost on the host clock's times only") {
  // 6 frames, the fourth handed over 2 periods late, the next ones on time again; every frame timed
  // by the clock read by command, so that the camera's period is known
  struct Clock final : depz::sources::CommandClockSource {
    int64_t &asked;
    explicit Clock(int64_t &a) : asked(a) {}
    std::optional<depz::timing::ReadoutEnd> frame(int64_t arrival_ns, std::optional<int64_t>) override {
      asked = arrival_ns;
      return depz::timing::ReadoutEnd{arrival_ns - 5000000, 400000, 33333000};
    }
  };
  for (const char *domain : {"linux_monotonic", "windows_dshow", "macos_avfoundation"}) {
    CAPTURE(std::string(domain));
    Script s;
    s.height = 720;
    for (int k = 0; k < 6; k++)
      s.frames.push_back(frame(jpeg('a'), INT64_C(1000000000) + (k == 3 ? 5 : k) * INT64_C(33333000) + (k > 3 ? k - 3 : 0)));
    Fanned fanned;
    const int64_t last = s.frames.back().ts_ns.value();  // the stand-in camera takes them out
    int64_t asked = 0;
    depz::sources::CameraCapture cap(stand_in_options(s, "MJPG", domain, false, [&](depz::sources::CaptureOptions &o) {
      o.camera_family = "varius";
      o.height = 720;
      o.fanout = std::ref(fanned);
      o.open_command_clock = [&asked](int64_t, std::function<void(const std::string &)>) {
        return std::make_unique<Clock>(asked);
      };
    }));
    cap.open();
    REQUIRE(fanned.wait(6) == 6);
    const int64_t lost = cap.recording_stats()[1];
    cap.close();
    CHECK(lost == (std::string(domain) == "linux_monotonic" ? 2 : 0));
    // Windows' time of a frame is when it was handed over: the clock is asked with it, not with the arrival here
    CHECK((asked == last) == (std::string(domain) == "windows_dshow"));
  }
}

TEST_CASE("the driver's stamp of a stream's first picture is long before it: put right on the host clock") {
  // measured on RN198NKBJR (contracts/camera-timing/FORMAT.md 2.1): 0.54 to 1.86 s before the second stamp
  struct Clock final : depz::sources::CommandClockSource {
    std::optional<depz::timing::ReadoutEnd> frame(int64_t arrival_ns, std::optional<int64_t>) override {
      return depz::timing::ReadoutEnd{arrival_ns - 5000000, 400000, 33333000};
    }
  };
  constexpr int64_t kPeriod = 33333333, kEarly = 576000000;
  for (const char *domain : {"linux_monotonic", "windows_dshow", "macos_avfoundation"})
    for (const bool by_clock : {false, true}) {
      CAPTURE(std::string(domain));
      CAPTURE(by_clock);
      const bool linux_stamp = std::string(domain) == "linux_monotonic";
      Script s;
      s.height = 720;
      const int64_t before = depz::timing::host_clock_ns();
      const int64_t second = before / 1000 * 1000;  // the second picture's stamp: when the first one was complete
      s.frames.push_back(frame(jpeg('a'), second - kEarly));
      for (int k = 0; k < 4; k++) s.frames.push_back(frame(jpeg('b'), second + k * kPeriod));
      Fanned fanned;
      depz::sources::CameraCapture cap(stand_in_options(s, "MJPG", domain, false, [&](depz::sources::CaptureOptions &o) {
        o.camera_family = "varius";
        o.height = 720;
        o.fanout = std::ref(fanned);
        if (by_clock)
          o.open_command_clock = [](int64_t, std::function<void(const std::string &)>) { return std::make_unique<Clock>(); };
      }));
      cap.open();
      REQUIRE(fanned.wait(5) == 5);
      const int64_t after = depz::timing::host_clock_ns();
      const int64_t t0 = cap.t0_monotonic_ns().value();
      const int64_t lost = cap.recording_stats()[1];
      cap.close();
      if (linux_stamp) {
        CHECK(t0 >= before - kPeriod - 10000000);  // its arrival (its readout's end by the clock) less one period
        CHECK(t0 <= after - kPeriod);
        CHECK(lost == 0);
      } else {
        CHECK(t0 == second - kEarly);
      }
    }
}

TEST_CASE("frame records: a ring that cannot be read gives up after max_failures polls, the thread ends") {
  struct Ring final : depz::sources::FrameRecords {
    depz::cameras::frame_info::FrameRingReader r{
        [](int32_t) -> int32_t { throw std::runtime_error("[Errno 5] Input/output error"); }, {},
        [] { return int64_t{0}; }};
    depz::cameras::frame_info::FrameRingReader &reader() override { return r; }
  };
  depz::timing::FrameRecordConfig cfg;
  cfg.poll_ns = cfg.manual_poll_ns = 1000000;  // 1 ms
  cfg.interrupt_before_frame_ns = 1000000;
  cfg.interrupt_after_frame_ns = 1000000;
  int handed = 0;
  depz::sources::FrameRecordPoller p(
      std::make_unique<Ring>(), cfg, [&](int64_t, int64_t, const depz::cameras::frame_info::FrameRecord &) { handed++; },
      {}, [] { return std::optional<bool>(false); }, [] { return int64_t{0}; }, {}, 5);
  CHECK(p.poll_once() == 0);
  CHECK(p.failures == 1);
  p.start();
  for (int i = 0; i < 1000 && !p.gave_up(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(2));
  CHECK(p.gave_up());
  for (int i = 0; i < 1000 && p.running(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(2));
  CHECK_FALSE(p.running());
  CHECK(handed == 0);
  CHECK(p.interval_ns() == 1000000);
}

TEST_CASE("frame records of a camera on a clock of its own: missed polls, a slipped counter, a new stream") {
  // the reference: test_frame_records.py. The firmware writes one entry per frame interrupt, two
  // frames late, and counted some interrupts before the first frame the host gets; the exposure
  // written for frame f is 700 + f, so a record handed to another frame shows.
  namespace fi = depz::cameras::frame_info;
  constexpr int64_t kMs = 1000000, kPeriodNs = 34 * kMs;
  const auto model = depz::timing::timing_model("odin", "MJPG", 720, true);
  REQUIRE(model.has_value());
  REQUIRE(model->frame_record.has_value());
  const depz::timing::FrameRecordConfig cfg = *model->frame_record;
  REQUIRE(cfg.record_lag_frames == 2);
  struct Odin {
    int64_t t = 10000 * kMs, counter = 4000, irqs = 0, next_irq = 0, missed = -1, skip;
    bool streaming = false, busy = false;
    int32_t head = 0;
    std::map<int32_t, uint8_t> mem;
    explicit Odin(int64_t before_the_first) : skip(before_the_first) {
      for (int i = 0; i < 70; i++) write(300);  // an earlier stream's
    }
    void write(int64_t exposure) {
      counter++;
      const auto e = fi::entry_bytes({counter & 0xFFFF, (counter * 26) & 0xFFFFFF, exposure, exposure + 500});
      for (size_t i = 0; i < e.size(); i++)
        mem[fi::kRing + head * fi::kEntry + static_cast<int32_t>(i)] = e[i];
      head = (head + 1) % fi::kSlots;
    }
    void advance(int64_t to) {
      for (; streaming && next_irq <= to; next_irq += kPeriodNs, irqs++)
        if (irqs != missed) write(700 + irqs - skip - 2);
      t = std::max(t, to);
    }
    int32_t read(int32_t addr) {
      advance(t + kMs / 2);
      if (addr == fi::kHead) return head;
      const auto it = mem.find(addr);
      return it == mem.end() ? 0xFF : it->second;
    }
  };
  struct Ring final : depz::sources::FrameRecords {
    fi::FrameRingReader r;
    explicit Ring(Odin &cam)
        : r([&cam](int32_t addr) { return cam.read(addr); },
            [&cam]() -> std::function<void()> {
              if (cam.busy) throw DepzError(DEPZ_E_CAMERA_BUSY, "taken");
              return [] {};
            },
            [&cam] { return cam.t; }) {
      const auto at = r.probe();
      REQUIRE(at.has_value());
      r.seed(at->first, at->second);
    }
    fi::FrameRingReader &reader() override { return r; }
  };
  struct Row {
    int64_t skip, missed;
  };
  std::vector<int64_t> offsets;
  for (const Row &row : {Row{12, -1}, Row{10, -1}, Row{12, 120}}) {
    CAPTURE(row.skip);
    CAPTURE(row.missed);
    Odin cam(row.skip);
    cam.missed = row.missed;
    std::map<int64_t, int64_t> handed;
    int resets = 0;
    depz::sources::FrameRecordPoller p(
        std::make_unique<Ring>(cam), cfg,
        [&](int64_t frame, int64_t, const fi::FrameRecord &rec) { handed[frame] = rec.exposure_lines; },
        [&] {
          resets++;
          handed.clear();
        },
        [] { return std::optional<bool>(); }, [&] { return cam.t; });
    const int64_t t0 = cam.t, first = t0 + (row.skip + 1) * kPeriodNs + 2 * kMs;  // the kernel's stamp of frame 0
    cam.streaming = true;
    cam.next_irq = t0 + kPeriodNs;
    int64_t frame = 0, next_poll = t0 + p.interval_ns();
    for (int polls = 0; cam.t < t0 + 10000 * kMs;) {
      const int64_t arrives = first + frame * kPeriodNs + 30 * kMs;
      cam.advance(std::min(next_poll, arrives));
      if (arrives <= cam.t) {
        p.note_frame(frame, first + frame * kPeriodNs);
        frame++;
      }
      if (cam.t >= next_poll) {
        polls++;
        cam.busy = polls >= 5 && polls <= 7;  // another program has the lock
        const int64_t got = p.poll_once();
        if (cam.busy) CHECK(got == 0);
        CHECK(p.failures == (cam.busy ? polls - 4 : 0));
        next_poll = cam.t + p.interval_ns();
      }
    }
    REQUIRE(p.offset().has_value());
    offsets.push_back(*p.offset() - (4000 + 70));
    CHECK(resets == (row.missed < 0 ? 0 : 1));
    CHECK(handed.size() >= 20);  // a poll hands over the newest entry
    CHECK(handed.rbegin()->first > 250);  // to the end of the 10 s
    for (const auto &[f, exposure] : handed) {
      CAPTURE(f);
      // (between the missed interrupt and the new pairing the reset took what was handed over)
      CHECK(exposure == 700 + f);
    }
  }
  CHECK(offsets[0] - offsets[1] == 2);  // each stream its own count
  CHECK(offsets[0] - offsets[2] == 1);  // one interrupt missed
}

TEST_CASE("frame_records_active: an Odin's stream with its records on the host clock, until it closes") {
  struct Ring final : depz::sources::FrameRecords {
    depz::cameras::frame_info::FrameRingReader r{
        [](int32_t) -> int32_t { throw std::runtime_error("[Errno 5] Input/output error"); }, {},
        [] { return int64_t{0}; }};
    depz::cameras::frame_info::FrameRingReader &reader() override { return r; }
  };
  int opened = 0;
  auto odin = [&](const std::string &family, bool records) {
    return [&opened, family, records](depz::sources::CaptureOptions &o) {
      o.camera_family = family;
      o.height = 720;
      if (records)
        o.open_frame_records = [&opened](const std::string &) -> std::unique_ptr<depz::sources::FrameRecords> {
          opened++;
          return std::make_unique<Ring>();
        };
    };
  };
  Script s;
  s.height = 720;
  {
    depz::sources::CameraCapture cap(stand_in_options(s, "MJPG", "linux_monotonic", false, odin("odin", true)));
    CHECK_FALSE(cap.frame_records_active());
    cap.open();
    CHECK(opened == 1);
    CHECK(cap.frame_records_active());  // the poller made (started at the first frame)
    cap.close();
    CHECK_FALSE(cap.frame_records_active());
  }
  {  // the pairing needs the frames' times on the host clock
    depz::sources::CameraCapture cap(stand_in_options(s, "MJPG", "windows_qpc", false, odin("odin", true)));
    cap.open();
    CHECK_FALSE(cap.frame_records_active());
    cap.close();
  }
  {  // a family without records: never opened
    depz::sources::CameraCapture cap(stand_in_options(s, "MJPG", "linux_monotonic", false, odin("varius", true)));
    cap.open();
    CHECK(opened == 2);  // (the Odin on windows_qpc above opened them: the clock is known after)
    CHECK_FALSE(cap.frame_records_active());
    cap.close();
  }
  {  // no records opener (another system)
    depz::sources::CameraCapture cap(stand_in_options(s, "MJPG", "linux_monotonic", false, odin("odin", false)));
    cap.open();
    CHECK_FALSE(cap.frame_records_active());
    cap.close();
  }
}

TEST_CASE("a stream that stops while it opens (a sample, then the camera re-enumerates): a warning, tried again") {
  Tries t;
  Script &first = t.tries.emplace_back();
  first.frames.push_back(frame(jpeg('a'), std::nullopt));  // a sample the camera hands over first
  first.stop_after = true;
  t.add(true);
  Logged log;
  auto cap = depz::sources::open_capture(
      [&] { return with_log(stand_in_options(t.tries.at(t.opened++), "MJPG", "windows_dshow", false), log.fn()); },
      t.retry());
  REQUIRE(cap);
  CHECK(t.opened == 2);
  CHECK(log.count(DEPZ_LOG_WARNING, "camera stream stopped while it opened") == 1);
  CHECK(log.count(DEPZ_LOG_ERROR, "pump thread crashed") == 0);
  cap->close();
}

TEST_CASE("a stream that stops after its open returned: an error") {
  for (const bool retry : {true, false}) {
    CAPTURE(retry);
    Tries t;
    Script &s = t.add(true);
    Logged log;
    auto cap = depz::sources::open_capture(
        [&] { return with_log(stand_in_options(t.tries.at(t.opened++), "MJPG", "windows_dshow", false), log.fn()); },
        retry ? t.retry() : depz::sources::OpenRetry{});
    REQUIRE(cap);
    {
      std::lock_guard<std::mutex> lock(s.mu);
      s.stop_after = true;  // the camera goes away once the open has returned
    }
    bool stopped = false;
    for (int i = 0; i < 100 && !stopped; i++) stopped = depz::sources::grab_status(*cap, 20).status == DEPZ_E_CAPTURE_STOPPED;
    CHECK(stopped);
    cap->close();
    CHECK(log.count(DEPZ_LOG_ERROR, "camera pump thread crashed") == 1);
    CHECK(log.count(DEPZ_LOG_WARNING, "stopped while it opened") == 0);
  }
}

TEST_CASE("the stream is asked for the mode's own rate") {
  // the same frame size at 30, 60 and 90: the system's backend finds the frame by its rate
  // (usbfs: contracts/usbfs/vectors.json fast_modes, its find_mode and its negotiation)
  for (const double fps : {30.0, 60.0, 90.0}) {
    Script s;
    s.frames.push_back(frame(jpeg('a'), INT64_C(5000000000)));
    const auto cap = depz::sources::open_capture(
        [&] {
          return stand_in_options(s, "MJPG", "linux_monotonic", false,
                                  [fps](depz::sources::CaptureOptions &o) { o.fps = fps; });
        },
        depz::sources::OpenRetry{});
    CHECK(s.asked.fps == fps);
    cap->close();
  }
}

// CameraSource._open_container (camera_source.py): a refusal of the stream's open names the
// camera - "camera <serial>: " before the system's words - and its details carry the serial
// (the reference's test_a_camera_that_does_not_open_is_busy_not_internal); the code is the
// system's, so the retries of a camera that is not found still see camera_not_found.
TEST_CASE("a refused stream open names the camera by its serial, as the reference's") {
  Script s;
  depz::sources::CaptureOptions o = stand_in_options(s, "MJPG", "linux_monotonic", false);
  o.open_stream = [](const depz::platform::StreamRequest &r) -> std::unique_ptr<depz::platform::CaptureStream> {
    throw depz::platform::errno_open_refusal(r, 16, 1, "[Errno 16] Device or resource busy");
  };
  try {
    (void)depz::sources::open_capture([&] { return o; }, depz::sources::OpenRetry{});
    FAIL("opened");
  } catch (const DepzError &e) {
    CHECK(e.code() == DEPZ_E_CAMERA_BUSY);
    CHECK(std::string(e.what()) ==
          "camera RRX6L1PSJ4: the camera '0:none' did not open after 1 attempt(s) ([Errno 16] Device or resource busy)");
    CHECK(nlohmann::json::parse(e.details()) ==
          nlohmann::json{{"os_id", "0:none"}, {"errno", 16}, {"attempts", 1}, {"serial", "RRX6L1PSJ4"}});
  }
  o.serial.clear();  // no serial: the os_id names it (the reference's `serial or self._os_id`)
  try {
    (void)depz::sources::open_capture([&] { return o; }, depz::sources::OpenRetry{});
    FAIL("opened");
  } catch (const DepzError &e) {
    CHECK(std::string(e.what()).rfind("camera 0:none: ", 0) == 0);
    CHECK(nlohmann::json::parse(e.details()) ==
          nlohmann::json{{"os_id", "0:none"}, {"errno", 16}, {"attempts", 1}, {"serial", ""}});
  }
}

// ---- frames timed by the camera's clock beside the stream (Linux: the UVC metadata node) -----------
// The expected numbers are the reference's (test_camera_source_timing.py), written by hand from the
// camera's own: a 48 MHz clock, 8 headers of a frame 125 us apart, the first data in the fifth.

namespace {

constexpr int64_t kPeriodUs = 33333;

// Frame k of a Sunplus camera, its buffer stamped ts_us: 4 blanking headers with the PTS of the frame before,
// then 4 with its own (the kernel's struct uvc_meta_buf: ns, sof, length, flags, then PTS, STC, SOF).
std::string meta_of(int64_t k, int64_t ts_us) {
  std::string out;
  auto put = [&](uint64_t v, int bytes) {
    for (int i = 0; i < bytes; i++) out += static_cast<char>((v >> (8 * i)) & 0xFF);
  };
  for (int i = 0; i < 8; i++) {
    put(static_cast<uint64_t>(ts_us * 1000 + i * 125000 + 20000), 8);
    put(0, 2);
    put(12, 1);
    put(static_cast<uint64_t>(0x8C | (k & 1) | (i == 7 ? 2 : 0)), 1);  // EOH, SCR, PTS, FID; the last: EOF
    put(static_cast<uint64_t>((i < 4 ? k - 1 : k) * kPeriodUs * 48) & 0xFFFFFFFFu, 4);
    put(static_cast<uint64_t>(k * kPeriodUs * 48 + i * 6000) & 0xFFFFFFFFu, 4);
    put(0, 2);
  }
  return out;
}

struct NodeClock {  // the records the node has, by the frames' stamps (us)
  std::map<int64_t, depz::platform::MetaBuffer> records;
  std::optional<DepzError> broken;  // what every request answers instead
  std::atomic<int> opened{0}, asked{0}, closed{0};
  void add(int64_t sequence, int64_t k, int64_t ts_us) { records[ts_us] = {sequence, meta_of(k, ts_us), false}; }
  std::function<std::unique_ptr<depz::platform::FrameClock>(const std::string &)> open() {
    struct Clock final : depz::platform::FrameClock {
      NodeClock &n;
      explicit Clock(NodeClock &node) : n(node) { n.opened++; }
      ~Clock() override { n.closed++; }
      std::optional<depz::platform::MetaBuffer> buffer_for(int64_t ts_us, int32_t) override {
        n.asked++;
        if (n.broken) throw *n.broken;
        const auto it = n.records.find(ts_us);
        return it == n.records.end() ? std::nullopt : std::optional<depz::platform::MetaBuffer>(it->second);
      }
      void close() override {}
    };
    return [this](const std::string &node) {
      CHECK(node == "0:none");
      return std::make_unique<Clock>(*this);
    };
  }
};

// A Varius' 640x360@30/MJPG/stereo, its frames to `fanned`.
std::function<void(depz::sources::CaptureOptions &)> varius_360(Script &s, Fanned &fanned) {
  s.width = 1280;
  s.height = 360;
  return [&fanned](depz::sources::CaptureOptions &o) {
    o.camera_family = "varius";
    o.width = 1280;
    o.height = 360;
    o.fanout = std::ref(fanned);
  };
}

void send(Script &s, int64_t ts_us) {
  std::lock_guard<std::mutex> lock(s.mu);
  s.frames.push_back(frame(jpeg('a'), ts_us * 1000));
}

int by_device_clock(const Fanned &fanned) {
  return static_cast<int>(std::count_if(fanned.got.begin(), fanned.got.end(), [](const depz::recording::RecFrame &f) {
    return f.timing && f.timing->time_source == "device_clock";
  }));
}

}  // namespace

TEST_CASE("the camera's clock beside the stream: every frame of a capture timed by it, unless it is switched off") {
  // the reference: test_frames_timed_by_the_camera_clock, test_the_switch_camera_clock ("beside")
  if (depz::timing::this_platform() != depz::timing::Platform::linux) return;
  struct Case {
    bool on;
    const char *domain;
  };
  for (const Case c : {Case{true, "linux_monotonic"}, Case{false, "linux_monotonic"}, Case{true, "windows_dshow"},
                       Case{true, "macos_mach"}}) {  // (an iPhone's MIDI camera: platform/camera_link.hpp, open_clock)
    CAPTURE(c.on);
    CAPTURE(std::string(c.domain));
    // the pairing needs the host clock's times
    const bool timed = c.on && std::string(c.domain) != "windows_dshow", linux_times = std::string(c.domain) == "linux_monotonic";
    Script s;
    Fanned fanned;
    NodeClock node;
    s.frames.push_back(frame(jpeg('a'), std::nullopt));  // no time: nobody's
    std::vector<int64_t> ts;
    for (int64_t k = 1; k <= 8; k++) {
      ts.push_back(1000000000 + k * kPeriodUs);
      node.add(k, k, ts.back());
      send(s, ts.back());
    }
    auto controls = std::make_shared<TableControls>();
    controls->values = {{"auto_exposure", 1}, {"exposure", 156}};
    depz::sources::CameraCapture cap(stand_in_options(s, "MJPG", c.domain, false, [&](depz::sources::CaptureOptions &o) {
      varius_360(s, fanned)(o);
      o.camera_clock = c.on;
      o.open_frame_clock = node.open();
      o.utc_offset_ns = [] { return INT64_C(1700000000000000000); };
    }));
    cap.open();
    CHECK(cap.has_camera_clock() == timed);
    REQUIRE(fanned.wait(8) == 8);
    cap.set_controls(controls);
    const auto t0_utc = cap.t0_utc_ns();
    cap.close();
    CHECK(node.opened == (timed ? 1 : 0));
    CHECK(node.closed == node.opened);
    CHECK_FALSE(cap.has_camera_clock());
    CHECK(cap.counts()[2] == 1);
    CHECK(cap.recording_stats() == std::array<int64_t, 3>{8, 0, 1});
    CHECK(by_device_clock(fanned) == (timed ? 8 : 0));
    for (size_t i = 0; i < 8; i++) {
      const auto &f = fanned.got[i];
      REQUIRE(f.timing);
      CHECK(f.device.has_value() == timed);
      if (!timed) {
        CHECK(f.timing->timestamp_uncertainty_ns >= 3500000);
        continue;
      }
      CHECK(f.device->sequence == static_cast<int64_t>(i) + 1);
      CHECK(f.device->buffer_ns == ts[i] * 1000);
      CHECK(f.device->first_data_stc == static_cast<uint32_t>((static_cast<int64_t>(i) + 1) * kPeriodUs * 48 + 4 * 6000));
    }
    if (!timed) continue;
    // Row 0 is read out 8 rows (of 360, 2 x 41556 ns each) before the first data, which is there 4 headers
    // (0.5 ms) and 20 us after the buffer's stamp, 150 us of which are the transfer's delay.
    const auto &t = *fanned.got.back().timing;
    const int64_t row0 = ts.back() * 1000 + 4 * 125000 + 20000 - 150000 - 8 * 2 * 41556;
    CHECK(std::llabs(t.exposure_start_ns + t.exposure_ns - row0) < 20000);
    CHECK(t.row_time_ns == 2 * 41556);
    CHECK(t.clock_domain == depz::timing::host_clock(depz::timing::this_platform()).clock_domain);
    REQUIRE(t0_utc);
    if (linux_times) CHECK(*t0_utc == ts.front() * 1000 + INT64_C(1700000000000000000));
  }
}

TEST_CASE("the camera's clock beside the stream is given up when its records stay away, not while it starts") {
  // the reference: test_a_camera_clock_that_stops_is_given_up, test_misses_before_the_first_record_...
  if (depz::timing::this_platform() != depz::timing::Platform::linux) return;
  struct Case {
    const char *what;
    int frames, from, to;  // the frames with a record: [from, to)
    bool open_at_the_end;
    int asked, timed;
    int again = -1;  // one more frame with a record
  };
  const Case cases[] = {
      {"records stop: 30 in a row without one end it", 37, 0, 2, false, 2 + 30, -1},
      {"29 in a row do not", 31, 0, 2, true, 31, -1},
      {"29, one record, 29 again do not", 61, 0, 2, true, 61, 3, 31},
      {"the node starts after the stream: 35 queued frames without a record", 45, 35, 45, true, 45, 10},
      {"none ever: 300 frames end it", 303, 0, 0, false, 300, 0},
      {"it breaks: ended at once", 5, 0, 0, false, 1, 0},
  };
  for (const Case &c : cases) {
    CAPTURE(std::string(c.what));
    Script s;
    Fanned fanned;
    NodeClock node;
    if (c.frames == 5) node.broken = DepzError(DEPZ_E_IO_ERROR, "[Errno 19] No such device");
    for (int64_t k = 0; k < c.frames; k++) {
      const int64_t ts = 3000000000 + k * kPeriodUs;
      if ((k >= c.from && k < c.to) || k == c.again) node.add(k, k + 1, ts);
      send(s, ts);
    }
    depz::sources::CameraCapture cap(stand_in_options(s, "MJPG", "linux_monotonic", false, [&](depz::sources::CaptureOptions &o) {
      varius_360(s, fanned)(o);
      o.open_frame_clock = node.open();
    }));
    cap.open();
    REQUIRE(fanned.wait(static_cast<size_t>(c.frames)) == static_cast<size_t>(c.frames));
    CHECK(cap.has_camera_clock() == c.open_at_the_end);  // while it streams
    CHECK(node.closed == (c.open_at_the_end ? 0 : 1));
    cap.close();
    CHECK(node.closed == 1);
    CHECK(node.asked == c.asked);
    for (int k = 0; k < c.frames; k++) {
      CAPTURE(k);
      const auto &f = fanned.got[static_cast<size_t>(k)];
      const bool record = (k >= c.from && k < c.to) || k == c.again;
      CHECK(f.device.has_value() == record);
      if (!record) CHECK(f.timing->time_source == "arrival");
    }
    if (c.timed >= 0) CHECK(by_device_clock(fanned) == c.timed);
  }
}

TEST_CASE("one numbering per stream, the driver's: a write counts from the frame being read out, a reopen starts again") {
  // the reference: test_one_frame_numbering_per_stream, test_a_written_exposure_counts_from_the_frame_being_read_out
  // (in force from frame N + 4, N the one after the last frame the host has)
  if (depz::timing::this_platform() != depz::timing::Platform::linux) return;
  constexpr int64_t kHeld = 1247000, kNew = 4987000;
  Script s;
  Fanned fanned;
  NodeClock node;
  auto controls = std::make_shared<TableControls>();
  controls->values = {{"auto_exposure", 1}, {"exposure", 32}, {"power_line_frequency", 1}, {"gain", 0}};
  const int64_t base = 4000000000;
  for (int64_t k = 0; k < 20; k++)  // numbered from 100; frame 5 has no record, frames 15 and 16 never came
    if (k != 5) node.add(100 + k, k + 1, base + k * kPeriodUs);
  depz::sources::CameraCapture cap(stand_in_options(s, "MJPG", "linux_monotonic", false, [&](depz::sources::CaptureOptions &o) {
    varius_360(s, fanned)(o);
    o.exposure_poll_ns = 0;
    o.open_frame_clock = node.open();
  }));
  cap.open();
  cap.set_controls(controls);
  for (int64_t k = 0; k < 10; k++) send(s, base + k * kPeriodUs);
  REQUIRE(fanned.wait(10) == 10);
  CHECK(cap.recording_stats()[1] == 0);  // the frame without a record goes on in the driver's numbers
  cap.note_write("exposure", 128, 1.0);  // after frame 109: 110 is being read out, in force from 114
  for (int64_t k = 10; k < 20; k++)
    if (k != 15 && k != 16) send(s, base + k * kPeriodUs);
  REQUIRE(fanned.wait(18) == 18);
  CHECK(cap.recording_stats()[1] == 2);
  cap.close();
  for (size_t i = 0; i < 18; i++) {
    const int64_t k = static_cast<int64_t>(i) + (i >= 15 ? 2 : 0);
    CAPTURE(k);
    CHECK(fanned.got[i].device.has_value() == (k != 5));
    CHECK(std::llabs(fanned.got[i].timing->exposure_ns - (k < 14 ? kHeld : kNew)) < 5000);
    CHECK(fanned.got[i].timing->exposure_uncertainty_ns < 250000);
  }

  // Opened again: a write before the first frame is in force from frame 5, may be from 3 - of this stream.
  fanned.got.clear();
  node.records.clear();
  cap.open();
  cap.set_controls(controls);
  cap.note_write("exposure", 128, 1.0);
  const int64_t again = base + 60000000;
  for (int64_t k = 0; k < 8; k++) {
    node.records[again + k * kPeriodUs] = {k, meta_of(k + 1, again + k * kPeriodUs), false};
  }
  for (int64_t k = 0; k < 8; k++) send(s, again + k * kPeriodUs);
  REQUIRE(fanned.wait(8) == 8);
  CHECK(cap.recording_stats()[1] == 0);  // nothing of the stream before counts
  cap.close();
  CHECK(node.opened == 2);
  CHECK(node.closed == 2);
  for (size_t k = 0; k < 8; k++) {
    CAPTURE(k);
    CHECK((fanned.got[k].timing->exposure_uncertainty_ns < 250000) == (k < 3 || k >= 5));
  }
}

TEST_CASE("without a camera clock a camera slower than its mode loses no frames") {
  // the reference: test_a_slower_camera_without_a_camera_clock_loses_no_frames (16.7 fps in a 30 fps mode)
  Script s;
  Fanned fanned;
  for (int64_t k = 0; k < 20; k++) send(s, 7000000000 + k * 60000);
  depz::sources::CameraCapture cap(stand_in_options(s, "MJPG", "linux_monotonic", false, varius_360(s, fanned)));
  cap.open();
  REQUIRE(fanned.wait(20) == 20);
  cap.close();
  CHECK(cap.recording_stats()[1] == 0);
  CHECK(by_device_clock(fanned) == 0);
}

TEST_CASE("the timing model is of what the camera sends") {
  for (const auto &[sends, first_data] : {std::pair<const char *, bool>{"MJPG", true}, {"YUYV", false}}) {
    CAPTURE(std::string(sends));
    Script s;
    Fanned fanned;
    depz::sources::CameraCapture cap(stand_in_options(s, sends, "linux_monotonic", false, varius_360(s, fanned)));
    cap.open();
    REQUIRE(cap.timing_model());
    CHECK((cap.timing_model()->ref == depz::timing::RefEvent::first_data) == first_data);
    cap.close();
  }
}

TEST_CASE("the clock read by command beside the other one, refused, or none: which frames it times") {
  // the reference: test_the_camera_clock_read_by_command ("both", "refused", "neither")
  if (depz::timing::this_platform() != depz::timing::Platform::linux) return;
  for (const std::string has : {"both", "refused", "neither"}) {
    CAPTURE(has);
    Script s;
    Fanned fanned;
    Logged log;
    NodeClock node;
    for (int64_t k = 0; k < 4; k++) {
      const int64_t ts = 2000000000 + k * kPeriodUs;
      if (has == "both") node.add(k + 1, k + 1, ts);
      send(s, ts);
    }
    std::vector<int64_t> asked_for;
    depz::sources::CameraCapture cap(stand_in_options(s, "MJPG", "linux_monotonic", false, [&](depz::sources::CaptureOptions &o) {
      varius_360(s, fanned)(o);
      o.log = log.fn();
      if (has == "both") o.open_frame_clock = node.open();
      else o.open_frame_clock = [](const std::string &) { return std::unique_ptr<depz::platform::FrameClock>(); };
      o.open_command_clock = [&](int64_t hz, std::function<void(const std::string &)>)
          -> std::unique_ptr<depz::sources::CommandClockSource> {
        asked_for.push_back(hz);
        if (has == "refused") throw DepzError(DEPZ_E_CAMERA_NOT_FOUND, "no such device");
        return nullptr;
      };
    }));
    cap.open();
    REQUIRE(fanned.wait(4) == 4);
    cap.close();
    CHECK(asked_for == (has == "both" ? std::vector<int64_t>{} : std::vector<int64_t>{48000000}));
    CHECK(by_device_clock(fanned) == (has == "both" ? 4 : 0));
    CHECK(log.count(DEPZ_LOG_WARNING, "the camera's clock cannot be read") == (has == "refused" ? 1 : 0));
  }
}

TEST_CASE("the controls are not polled while a request of the clock read by command is under way") {
  // the reference: test_a_request_of_the_clocks_holds_up_neither_the_start_nor_a_frame
  if (depz::timing::this_platform() != depz::timing::Platform::linux) return;
  auto waits = std::make_shared<std::atomic<bool>>(true);
  struct Clock final : depz::sources::CommandClockSource {
    std::shared_ptr<std::atomic<bool>> waits;
    explicit Clock(std::shared_ptr<std::atomic<bool>> w) : waits(std::move(w)) {}
    std::optional<depz::timing::ReadoutEnd> frame(int64_t, std::optional<int64_t>) override { return std::nullopt; }
    bool busy() const override { return *waits; }
  };
  Script s;
  auto controls = std::make_shared<TableControls>();
  controls->values = {{"auto_exposure", 1}, {"exposure", 156}};
  Fanned fanned;
  std::vector<int> reads;  // the exposure's, as each frame is given out
  int opened_at = -1;
  depz::sources::CameraCapture cap(stand_in_options(s, "MJPG", "linux_monotonic", false, [&](depz::sources::CaptureOptions &o) {
    varius_360(s, fanned)(o);
    o.exposure_poll_ns = 1;
    o.fanout = [&](const depz::recording::RecFrame &f) {
      reads.push_back(controls->read("exposure"));
      if (reads.size() == 3) *waits = false;
      fanned(f);
    };
    o.open_command_clock = [&](int64_t, std::function<void(const std::string &)>) {
      opened_at = static_cast<int>(reads.size());
      return std::make_unique<Clock>(waits);
    };
  }));
  cap.open();
  cap.set_controls(controls);
  CHECK(opened_at == -1);  // not before the stream runs
  for (int64_t k = 0; k < 6; k++) send(s, 2000000000 + k * kPeriodUs);
  REQUIRE(fanned.wait(6) == 6);
  cap.close();
  CHECK(opened_at == 0);
  CHECK(reads == std::vector<int>{1, 1, 1, 2, 3, 4});
}

namespace {

// Pictures handed over every period on a simulated host clock, as measured on RN198NKBJR (Raspberry Pi 5):
// the kernel's stamp of a picture lies one period before it is handed over, that of picture 0 `early` before the
// second one's. (The reference's "picture 0 waits for the pump" is FFmpeg's: its open returns with that picture.
// A native open returns when the stream is on, half a second before the camera's first picture.)
struct MeasuredStream {
  int64_t period, start;
  std::vector<int64_t> arrivals, stamps;
  std::shared_ptr<std::atomic<int64_t>> now;
  MeasuredStream(int fps, int64_t early, int64_t start_ns = 50000000000)
      : period(1000000000 / fps), start(start_ns), now(std::make_shared<std::atomic<int64_t>>(start_ns)) {
    for (int k = 0; k < 6; k++) {
      arrivals.push_back(start + k * period);
      stamps.push_back(arrivals.back() - period);
    }
    stamps[0] = stamps[1] - early;
  }
  // The options of its capture: the host clock moves to each picture's arrival as the stream hands it over.
  void apply(Script &s, depz::sources::CaptureOptions &o) const {
    struct Stream final : depz::platform::CaptureStream {
      FakeStream of;
      std::vector<int64_t> arrivals;
      std::shared_ptr<std::atomic<int64_t>> now;
      size_t k = 0;
      Stream(Script &script, const MeasuredStream &m)
          : of(script, "MJPG", "linux_monotonic", false), arrivals(m.arrivals), now(m.now) {}
      std::optional<StreamFrame> next(int32_t ms) override {
        auto f = of.next(ms);
        if (f) *now = std::max(now->load(), arrivals.at(k++));
        return f;
      }
      void close() override { of.close(); }
      int32_t width() const noexcept override { return of.width(); }
      int32_t height() const noexcept override { return of.height(); }
      std::string fourcc() const override { return of.fourcc(); }
      const char *clock_domain() const noexcept override { return of.clock_domain(); }
      std::string trim_payload(std::string p) const override { return p; }
    };
    for (const int64_t t : stamps) send(s, t / 1000);
    o.host_clock_ns = [at = now] { return at->load(); };
    o.utc_offset_ns = [] { return INT64_C(1700000000000000000); };
    o.open_stream = [&s, m = *this](const depz::platform::StreamRequest &) { return std::make_unique<Stream>(s, m); };
  }
};

}  // namespace

TEST_CASE("a stream's first picture is put right at every rate, after a reopen too; a stamp that is right stays") {
  // the reference: test_the_first_picture_is_not_as_early_as_the_kernels_stamp, ..._after_a_reopen_too,
  // test_a_first_stamp_that_is_right_stays (contracts/camera-timing/FORMAT.md 2.1)
  constexpr int64_t kMs = 1000000;
  struct Case {
    int fps;
    int64_t early;
    bool right;
  };
  for (const Case c : {Case{30, 576 * kMs, false}, {15, 804 * kMs, false}, {5, 1856 * kMs, false},
                       {30, 33333333, true}, {30, 60 * kMs, true}, {30, 30000 * kMs, true}}) {
    CAPTURE(c.fps);
    CAPTURE(c.early);
    std::optional<int64_t> origin;
    for (const bool reopened : {false, true}) {
      if (reopened && c.right) continue;
      CAPTURE(reopened);
      const MeasuredStream m(c.fps, c.early, reopened ? INT64_C(90000000000) : INT64_C(50000000000));
      Script s;
      Fanned fanned;
      depz::sources::CameraCapture cap(stand_in_options(s, "MJPG", "linux_monotonic", false, [&](depz::sources::CaptureOptions &o) {
        varius_360(s, fanned)(o);
        o.fps = c.fps;
        o.t0_monotonic_ns = origin;
        m.apply(s, o);
      }));
      cap.open();
      REQUIRE(fanned.wait(6) == 6);
      const int64_t t0 = cap.t0_monotonic_ns().value(), utc = cap.t0_utc_ns().value();
      cap.close();
      if (c.right) {
        CHECK(t0 == m.stamps[0] / 1000 * 1000);
        continue;
      }
      if (!reopened) origin = t0;
      CHECK(t0 == *origin);
      CHECK(std::llabs(utc - t0 - INT64_C(1700000000000000000)) < 1000 * 1000);
      CHECK(cap.recording_stats()[1] == 0);
      const int64_t first = t0 + fanned.got[0].pts_us * 1000;
      CHECK(std::llabs(first - (m.stamps[1] - m.period)) < 10000);
      for (size_t k = 1; k < 6; k++) CHECK(std::llabs(fanned.got[k].pts_us - fanned.got[k - 1].pts_us - m.period / 1000) <= 10);
    }
  }
}

TEST_CASE("the first picture's record is found by the kernel's own stamp, its time is the clock's") {
  // the reference: test_the_first_pictures_record_is_found_by_the_kernels_stamp
  if (depz::timing::this_platform() != depz::timing::Platform::linux) return;
  const MeasuredStream m(30, 576000000);
  Script s;
  Fanned fanned;
  NodeClock node;
  for (size_t k = 0; k < 6; k++)
    node.records[m.stamps[k] / 1000] = {static_cast<int64_t>(k),
                                        meta_of(static_cast<int64_t>(k) + 1, (m.arrivals[k] - m.period) / 1000), false};
  depz::sources::CameraCapture cap(stand_in_options(s, "MJPG", "linux_monotonic", false, [&](depz::sources::CaptureOptions &o) {
    varius_360(s, fanned)(o);
    m.apply(s, o);
    o.open_frame_clock = node.open();
  }));
  cap.open();
  REQUIRE(fanned.wait(6) == 6);
  const int64_t t0 = cap.t0_monotonic_ns().value();
  cap.close();
  for (size_t k = 0; k < 6; k++) {
    REQUIRE(fanned.got[k].device);
    CHECK(fanned.got[k].device->sequence == static_cast<int64_t>(k));
  }
  CHECK(fanned.got[0].device->buffer_ns == m.stamps[0] / 1000 * 1000);
  CHECK(fanned.got[0].timing->time_source == "device_clock");
  CHECK(t0 == fanned.got[0].timing->exposure_end_ns - 33333333);
  CHECK(cap.recording_stats()[1] == 0);
}

TEST_CASE("the right eye's check: recording and grab get no picture before the verdict, and none of a bad start") {
  using depz::testing::dead_pair;
  using depz::testing::good_pair;
  std::deque<Script> tries;
  for (int i = 0; i < 2; i++) {
    Script &s = tries.emplace_back();
    s.width = 256;
    s.height = 96;
    for (int n = 0; n < 6; n++) s.frames.push_back(frame(i == 0 ? dead_pair(n, 128, 96) : good_pair(n, 128, 96), 1000 + n));
  }
  std::mutex mu;
  std::vector<std::string> recorded;
  size_t opened = 0;
  std::vector<int> told;
  auto cap = depz::sources::open_capture(
      [&] {
        return stand_in_options(tries.at(opened++), "MJPG", "windows_dshow", false, [&](depz::sources::CaptureOptions &o) {
          o.width = 256;
          o.height = 96;
          o.check_right_eye = true;
          o.fanout = [&](const depz::recording::RecFrame &f) {
            std::lock_guard<std::mutex> lock(mu);
            recorded.push_back(f.payload);
          };
        });
      },
      {}, {}, {}, [&](int n) {
        told.push_back(n);
        return true;
      });
  CHECK(opened == 2);
  CHECK(told == std::vector<int>{1});
  REQUIRE(cap->grab(2000).has_value());
  for (int i = 0; i < 200; i++) {
    {
      std::lock_guard<std::mutex> lock(mu);
      if (recorded.size() == 6) break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  cap->close();
  REQUIRE(recorded.size() == 6);  // the good start's first picture already is given: one is enough to tell
  for (int n = 0; n < 6; n++) CHECK(recorded[static_cast<size_t>(n)] == good_pair(n, 128, 96));
}
