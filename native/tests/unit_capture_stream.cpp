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
    std::optional<depz::timing::ReadoutEnd> frame(int64_t arrival_ns) override {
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
    std::optional<depz::timing::ReadoutEnd> frame(int64_t arrival_ns) override {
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
    std::optional<depz::timing::ReadoutEnd> frame(int64_t arrival_ns) override {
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
