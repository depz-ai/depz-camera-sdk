// SPDX-License-Identifier: Apache-2.0
//
// A live camera whose stream goes wrong, through the C ABI on a stand-in stream (the source's stand_in seam,
// base/objects.hpp; no device is opened): it stops sending (no_frames, contracts/sdk/porting.md), or starts
// without the header in front of its JPEGs.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <depz/depz.h>
#include <nlohmann/json.hpp>
#include <opencv2/imgcodecs.hpp>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "base/objects.hpp"
#include "cameras/camera_specs.hpp"
#include "heard.hpp"
#include "one_row_pictures.hpp"
#include "platform/capture_stream.hpp"
#include "sources/camera_capture.hpp"

using nlohmann::json;
using Clock = std::chrono::steady_clock;

namespace {

bool within(double seconds, const std::function<bool()> &condition) {
  const auto end = Clock::now() + std::chrono::duration<double>(seconds);
  while (!condition()) {
    if (Clock::now() > end) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  return true;
}

const std::string &whole() {  // a JPEG of both eyes, 16 x 8
  static const std::string jpeg = [] {
    std::vector<unsigned char> out;
    REQUIRE(cv::imencode(".jpg", cv::Mat(8, 16, CV_8UC3, cv::Scalar(90, 120, 150)), out));
    return std::string(out.begin(), out.end());
  }();
  return jpeg;
}
const std::string &headerless() {  // as long, its end as it was, other data in its header's place
  static const std::string bad = [] {
    std::string s = whole();
    std::fill(s.begin(), s.begin() + 20, '\x5a');
    return s;
  }();
  return bad;
}
const std::string &damaged() {  // a JPEG by its marks, which does not decode
  static const std::string bad = "\xff\xd8" + std::string(200, '\x11') + "\xff\xd9";
  return bad;
}

enum class Sends { pictures, nothing, damaged, flagged };  // flagged: damaged by the system's word, without bytes

// What the camera does, now and at its next opens.
struct Unit {
  std::mutex mu;
  std::condition_variable cv;
  std::atomic<Sends> sends{Sends::pictures};
  std::atomic<int> opens{0}, closes{0};
  int64_t hurry = 1;                           // how much faster the capture's clock goes
  std::atomic<int> asked{0};                   // how often a stream was asked for a picture
  std::atomic<int> headerless_starts{0};       // so many of its next streams have no headers
  std::atomic<bool> checks_right_eye{false};   // a mode whose right eye is checked; its pictures: 256 x 96
  std::atomic<int> dead_starts{0};             // so many of its next streams have a right eye without rows
  std::atomic<bool> cured_by_an_open{false};   // an open makes it send again
  std::atomic<bool> gone{false};               // every open is refused
  std::atomic<bool> full{false};               // every open is refused: no room on the USB bus
  std::optional<depz::platform::BusLoad> bus;  // who shares its USB bus (set before the open)
  std::atomic<bool> hangs{false}, hanging{false};  // an open waits for as long
};

class Stream final : public depz::platform::CaptureStream {
 public:
  Stream(Unit &u, bool no_headers, bool dead) : u_(u), no_headers_(no_headers), dead_(dead) {}
  std::optional<depz::platform::StreamFrame> next(int32_t timeout_ms) override {
    u_.asked++;
    const Sends sends = u_.sends;
    if (sends == Sends::nothing) {
      std::this_thread::sleep_for(std::chrono::milliseconds(std::min(timeout_ms, 5)));
      return std::nullopt;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    depz::platform::StreamFrame f;
    if (sends == Sends::flagged) {
      f.error = true;
      return f;
    }
    f.payload = no_headers_ ? headerless() : sends == Sends::damaged ? damaged() : whole();
    if (u_.checks_right_eye) f.payload = dead_ ? depz::testing::dead_pair(n_++, 128, 96) : depz::testing::good_pair(n_++, 128, 96);
    f.ts_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count();
    return f;
  }
  void close() override {
    if (!std::exchange(closed_, true)) u_.closes++;
  }
  int32_t width() const noexcept override { return u_.checks_right_eye ? 256 : 16; }
  int32_t height() const noexcept override { return u_.checks_right_eye ? 96 : 8; }
  std::string fourcc() const override { return "MJPG"; }
  const char *clock_domain() const noexcept override { return "linux_monotonic"; }

 private:
  Unit &u_;
  bool no_headers_, dead_, closed_ = false;
  int n_ = 0;
};

// A camera on `u`, its source and what the SDK says of it.
struct Rig {
  Unit u;
  std::mutex mu;
  std::vector<std::string> said;
  depz_context *ctx = nullptr;
  depz::detail::Ref<depz_camera> camera;
  depz_source *src = nullptr;
  depz_pipeline *p = nullptr;

  Rig() {
    depz_config_t cfg;
    depz_config_init(&cfg);
    cfg.correction_store = cfg.calibration_web = cfg.calibration_cache = cfg.correction_local_copy = DEPZ_SWITCH_OFF;
    cfg.recalibration = DEPZ_RECAL_OFF;
    cfg.log_level = DEPZ_LOG_INFO;
    cfg.log_user = this;
    cfg.log = [](void *user, depz_log_level, const char *, const char *msg) {
      auto &r = *static_cast<Rig *>(user);
      std::lock_guard<std::mutex> lock(r.mu);
      r.said.emplace_back(msg);
    };
    REQUIRE(depz_context_create(&cfg, &ctx) == DEPZ_OK);
    camera = depz::detail::Ref<depz_camera>::adopt(new depz_camera());
    camera->ctx = depz::detail::Ref<depz_context>::share(ctx);
    camera->serial = "CFAB12CD34";
    camera->name = "DEPZ Varius stand-in";
    camera->camera_family = "varius";
    camera->os_id = "/dev/video-depz-stand-in";
    camera->spec = depz::cameras::spec_by_camera_family("varius");
    REQUIRE(depz_source_create_camera(camera.get(), nullptr, 0, 0, &src) == DEPZ_OK);
    src->stand_in = [this](depz::sources::CaptureOptions &o) {
      o.camera_clock = false;
      o.check_right_eye = u.checks_right_eye;
      o.bus_load = [this](const std::string &) { return u.bus; };
      o.host_clock_ns = [this] {  // (damaged pictures are judged after seconds: they pass faster here)
        return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now().time_since_epoch()).count() * u.hurry;
      };
      o.open_stream = [this](const depz::platform::StreamRequest &) -> std::unique_ptr<depz::platform::CaptureStream> {
        u.opens++;
        for (u.hanging = true; u.hangs;) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        u.hanging = false;
        if (u.full) throw depz::detail::DepzError(DEPZ_E_USB_BANDWIDTH, "not enough USB bandwidth (No space left on device)");
        if (u.gone) throw depz::detail::DepzError(DEPZ_E_CAMERA_NOT_FOUND, "the camera is gone");
        if (u.cured_by_an_open) u.sends = Sends::pictures;
        return std::make_unique<Stream>(u, u.headerless_starts > 0 && u.headerless_starts-- > 0,
                                        u.dead_starts > 0 && u.dead_starts-- > 0);
      };
    };
    src->stand_in_open_retry = std::make_shared<const depz::sources::OpenRetry>();  // one try, on Windows too
  }
  ~Rig() {
    u.hangs = false;
    if (p != nullptr) {
      depz_pipeline_stop(p);
      depz_pipeline_release(p);
    }
    depz_source_release(src);
    camera = {};
    depz_context_release(ctx);
  }
  void start(double no_frames_after_s) {
    depz_pipeline_config_t pc;
    depz_pipeline_config_init(&pc);
    pc.output_drop_policy = DEPZ_DROP_OLDEST;
    pc.no_frames_after_s = no_frames_after_s;
    REQUIRE(depz_pipeline_create(src, nullptr, 0, &pc, &p) == DEPZ_OK);
    REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  }
  depz_status get(int32_t timeout_ms) {
    depz_frame *f = nullptr;
    const depz_status s = depz_pipeline_get(p, timeout_ms, &f);
    if (f != nullptr) depz_frame_release(f);
    return s;
  }
  depz_status grab(int32_t timeout_ms) {
    depz_frame *f = nullptr;
    const depz_status s = depz_source_grab(src, timeout_ms, &f);
    if (f != nullptr) depz_frame_release(f);
    return s;
  }
  depz_error_t last_error() {
    depz_error_t e{};
    e.struct_size = sizeof e;
    REQUIRE(depz_pipeline_last_error(p, &e) == DEPZ_OK);
    return e;
  }
  bool running() {
    depz_pipeline_info_t i{};
    i.struct_size = sizeof i;
    REQUIRE(depz_pipeline_info(p, &i) == DEPZ_OK);
    return i.is_running != 0;
  }
  int count(const char *text) {
    std::lock_guard<std::mutex> lock(mu);
    int n = 0;
    for (const std::string &s : said) n += s.find(text) != std::string::npos ? 1 : 0;
    return n;
  }
  // The camera stops sending: what is left is taken. How often it was opened until then.
  int stall(Sends how = Sends::nothing) {
    REQUIRE(get(10000) == DEPZ_OK);
    u.sends = how;
    const int opens = u.opens, asked = u.asked;
    // asked twice since: the last whole picture has left the camera; a loaded computer may bring it late
    REQUIRE(within(10, [&] { return u.asked >= asked + 2; }));
    while (get(100) == DEPZ_OK) {
    }
    return opens;
  }
};

json details_of(depz_status s) {
  CHECK(s == DEPZ_E_NO_FRAMES);
  char buf[512] = {};
  size_t needed = 0;
  depz_last_error_details(buf, sizeof buf, &needed);
  return json::parse(buf);
}

constexpr double kLimit = 0.25;  // (a limit in real time: long enough for a loaded machine's pauses)

}  // namespace

TEST_CASE("a camera that stops sending: opened again once; when that cures it nothing is left of the stall") {
  Rig r;
  r.start(kLimit);
  r.u.cured_by_an_open = true;
  const int before = r.stall();
  REQUIRE(within(10, [&] { return r.u.opens > before; }));
  CHECK(r.get(-1) == DEPZ_OK);
  CHECK(within(10, [&] { return r.last_error().code == DEPZ_OK; }));
  CHECK(r.running());
  CHECK(r.u.opens == before + 1);
  CHECK(r.count("reopening the camera (automatic reset 1 of 1)") == 1);
  CHECK(r.count("frames again after a stall") == 1);
}

TEST_CASE("a stall the reopen does not cure: a get without a limit says no_frames, until frames come again") {
  for (const Sends how : {Sends::nothing, Sends::damaged}) {  // only damaged pictures: as none
    CAPTURE(static_cast<int>(how));
    Rig r;
    r.start(kLimit);
    const int before = r.stall(how);
    const json want = {{"seconds", kLimit}, {"camera_resets", 1}};
    for (int i = 0; i < 2; i++) {  // again, at once
      CHECK(details_of(r.get(-1)) == want);
      CHECK(r.u.opens == before + 1);
    }
    const depz_error_t e = r.last_error();
    CHECK(e.code == DEPZ_E_NO_FRAMES);
    CHECK(std::string(e.message).find("also after the pipeline reopened it 1 time(s)") != std::string::npos);
    CHECK(r.running());
    CHECK(r.get(20) == DEPZ_E_TIMEOUT);  // a get with a limit as before
    r.u.sends = Sends::pictures;
    CHECK(within(10, [&] { return r.get(-1) == DEPZ_OK; }));
    CHECK(within(10, [&] { return r.last_error().code == DEPZ_OK; }));
    CHECK(r.u.opens == before + 1);
  }
}

TEST_CASE("a stall whose reopen is refused ends the pipeline with that error") {
  Rig r;
  r.start(kLimit);
  r.u.gone = true;
  const int before = r.stall();
  REQUIRE(within(10, [&] { return !r.running(); }));
  CHECK(r.last_error().code == DEPZ_E_CAMERA_NOT_FOUND);
  CHECK(r.u.opens == before + 2);  // the reopen and its one retry
  CHECK(r.get(-1) == DEPZ_E_CAMERA_NOT_FOUND);
}

TEST_CASE("a reopen that hangs: no_frames at the limit, and a stop does not wait for it") {
  Rig r;
  r.start(kLimit);
  r.u.hangs = true;
  const int before = r.stall();
  CHECK(details_of(r.get(-1)) == json{{"seconds", kLimit}, {"camera_resets", 1}});
  CHECK(std::string(r.last_error().message).find("has not finished") != std::string::npos);
  CHECK(r.u.hanging);
  CHECK(r.u.opens == before + 1);
  CHECK(r.running());
  const int closes = r.u.closes;
  REQUIRE(depz_pipeline_stop(r.p) == DEPZ_OK);
  CHECK(r.u.hanging);  // stopped while the open still waits
  CHECK_FALSE(r.running());
  r.u.hangs = false;  // it returns: what it opened is closed
  CHECK(within(10, [&] { return r.u.closes == closes + 1; }));
}

TEST_CASE("a limit below 0: a stall is not reported and nothing is opened again") {
  Rig r;
  r.start(-1);
  const int before = r.stall();
  // On a loaded computer a picture from before the stall can still come after stall(): none comes after those.
  CHECK(within(10, [&] { return r.get(200) == DEPZ_E_TIMEOUT; }));
  CHECK(r.last_error().code == DEPZ_OK);
  CHECK(r.u.opens == before);
}

TEST_CASE("a stream without JPEG headers is started again by the grab, three times at most") {
  Rig r;
  r.u.headerless_starts = 1;
  REQUIRE(depz_source_open(r.src) == DEPZ_OK);
  CHECK(r.grab(10000) == DEPZ_OK);
  CHECK(r.u.opens == 2);
  CHECK(r.u.closes == 1);
  CHECK(r.count("without JPEG headers") == 1);
  CHECK(r.count("(1 of 3)") == 1);
  REQUIRE(depz_source_close(r.src) == DEPZ_OK);

  for (int again = 0; again < 2; again++) {  // the program's own open begins again
    CAPTURE(again);
    r.u.opens = 0;
    r.u.headerless_starts = 100;
    REQUIRE(depz_source_open(r.src) == DEPZ_OK);
    CHECK(within(10, [&] {  // no grab has a picture, however long the starts take
      CHECK(r.grab(200) == DEPZ_E_TIMEOUT);
      return r.u.opens == 1 + depz::sources::kHeaderlessRestarts;
    }));
    CHECK(r.grab(300) == DEPZ_E_TIMEOUT);
    CHECK(r.u.opens == 1 + depz::sources::kHeaderlessRestarts);
    CHECK(r.src->is_open);
    REQUIRE(depz_source_close(r.src) == DEPZ_OK);
  }
}

TEST_CASE("a start again that is refused: the grab says why; a close meanwhile stays a close") {
  for (const bool refused : {true, false}) {
    CAPTURE(refused);
    Rig r;
    r.u.headerless_starts = 100;
    REQUIRE(depz_source_open(r.src) == DEPZ_OK);
    r.u.hangs = true;
    std::atomic<depz_status> got{DEPZ_OK};
    std::thread grabbing([&] { got = r.grab(10000); });
    REQUIRE(within(10, [&] { return r.u.opens == 2; }));
    CHECK(r.u.closes == 1);
    r.u.gone = refused;
    r.u.headerless_starts = 0;
    std::thread closing;
    if (!refused) {
      closing = std::thread([&] { depz_source_close(r.src); });
      REQUIRE(within(10, [&] { return r.src->lock_waiters > 0; }));  // it waits for the grab's open
    }
    r.u.hangs = false;
    grabbing.join();
    if (closing.joinable()) closing.join();
    if (refused) CHECK(got == DEPZ_E_CAMERA_NOT_FOUND);
    CHECK_FALSE(r.src->is_open);
    CHECK(r.u.closes == (refused ? 1 : 2));
    CHECK(r.u.opens == 2);
    CHECK(r.grab(1) == DEPZ_E_TIMEOUT);  // closed: no frame until it is opened again
    CHECK(r.u.opens == 2);
  }
}

TEST_CASE("a pipeline starts a stream without JPEG headers again at once, with a limit for stalls or without") {
  for (const double limit : {30.0, -1.0}) {
    CAPTURE(limit);
    Rig r;
    r.u.headerless_starts = 2;
    r.start(limit);
    CHECK(r.get(20000) == DEPZ_OK);
    CHECK(r.u.opens == 3);
    CHECK(r.last_error().code == DEPZ_OK);
  }
  // three at once, then the stall's own one after its wait, then given up
  Rig r;
  r.u.headerless_starts = 100;
  r.start(kLimit);
  (void)details_of(r.get(-1));
  CHECK(r.u.opens == 5);
  CHECK(depz_pipeline_stop(r.p) == DEPZ_OK);
  CHECK(r.u.closes == 5);
}

namespace {
depz_status started(Rig &r, depz::testing::Heard *heard) {
  depz_pipeline_config_t pc;
  depz_pipeline_config_init(&pc);
  pc.output_drop_policy = DEPZ_DROP_OLDEST;
  REQUIRE(depz_pipeline_create(r.src, nullptr, 0, &pc, &r.p) == DEPZ_OK);
  return depz_pipeline_start(r.p, heard != nullptr ? &depz::testing::Heard::fn : nullptr, heard);
}
}  // namespace

TEST_CASE("a right eye without rows: the start begins the stream again and says so, and no such picture goes out") {
  for (const bool listens : {true, false}) {
    CAPTURE(listens);
    Rig r;
    r.u.checks_right_eye = true;
    r.u.dead_starts = 2;
    depz::testing::Heard heard;
    REQUIRE(started(r, listens ? &heard : nullptr) == DEPZ_OK);
    CHECK(r.u.opens == 3);
    CHECK(r.u.closes == 2);
    CHECK(r.count("the right eye sent no picture, the stream is started again") == 2);
    CHECK(r.count("(2 of 5)") == 1);
    if (listens) {
      CHECK(heard.has("camera starting_again"));
      CHECK(heard.one_thread);
    }
    CHECK(r.get(10000) == DEPZ_OK);
  }
}

TEST_CASE("a good right eye, or none that can be judged: started once") {
  Rig r;
  r.u.checks_right_eye = true;
  depz::testing::Heard heard;
  REQUIRE(started(r, &heard) == DEPZ_OK);
  CHECK(r.get(10000) == DEPZ_OK);
  CHECK(r.u.opens == 1);
  CHECK_FALSE(heard.has("camera starting_again"));
}

TEST_CASE("a right eye that stays without rows: five more starts, then no_frames with what to do") {
  Rig r;
  r.u.checks_right_eye = true;
  r.u.dead_starts = 1000;
  const json d = details_of(started(r, nullptr));
  CHECK(d.at("eye") == "right");
  CHECK(d.at("restarts") == depz::sources::kRightEyeRestarts);
  CHECK(r.u.opens == 1 + depz::sources::kRightEyeRestarts);  // not once more, as after other failures
  CHECK(r.u.closes == r.u.opens);
  // the program's own next start, with a new pipeline as after any failed start, begins again
  r.u.dead_starts = 0;
  depz_pipeline_release(std::exchange(r.p, nullptr));
  CHECK(started(r, nullptr) == DEPZ_OK);
  CHECK(r.get(10000) == DEPZ_OK);
}

TEST_CASE("a cancel while the stream is started again: the start gives up") {
  Rig r;
  r.u.checks_right_eye = true;
  r.u.dead_starts = 1000;
  depz::testing::Heard heard;
  heard.cancel = [](const depz_progress_event_t &e) { return e.detail == DEPZ_PROGRESS_DETAIL_STARTING_AGAIN; };
  CHECK(started(r, &heard) == DEPZ_E_ABORTED);
  CHECK(r.u.opens <= 1 + depz::sources::kRightEyeRestarts);
  CHECK(r.u.closes == r.u.opens);
}

namespace {

// A camera at port 1-1.1 with its 3060 bytes, and a neighbour.
depz::platform::BusLoad shared_with(const char *port, const char *serial, int bytes, bool same_link) {
  depz::platform::BusLoad bus;
  bus.usb_port = "1-1.1";
  bus.own_bytes = 3060;
  bus.others.push_back({port, std::string("DEPZ Varius ") + serial, serial, bytes, same_link});
  return bus;
}

bool says(const char *text, const char *part) { return std::string(text).find(part) != std::string::npos; }

}  // namespace

TEST_CASE("only damaged pictures on a USB bus that is too full: usb_bandwidth at once, no reopen, until pictures come") {
  Rig r;
  r.u.hurry = 20;
  r.u.bus = shared_with("1-1.2", "RNIVBOJTEV", 3060, true);
  r.start(60);  // long before no_frames
  const int opens = r.stall(Sends::flagged);
  CHECK(r.get(-1) == DEPZ_E_USB_BANDWIDTH);
  const depz_error_t e = r.last_error();
  CHECK(e.code == DEPZ_E_USB_BANDWIDTH);
  CHECK(says(e.message, "camera CFAB12CD34 sends only damaged pictures"));
  CHECK(says(e.message, "shares its USB bus with camera RNIVBOJTEV, and together they need more"));
  CHECK(says(e.message, "6120 of 6000"));
  CHECK(r.get(-1) == DEPZ_E_USB_BANDWIDTH);
  CHECK(r.running());
  CHECK(r.u.opens == opens);
  r.u.sends = Sends::pictures;  // the other one stopped
  REQUIRE(within(10, [&] { return r.get(200) == DEPZ_OK; }));
  CHECK(within(10, [&] { return r.last_error().code == DEPZ_OK; }));
  CHECK(r.get(-1) == DEPZ_OK);
}

TEST_CASE("only damaged pictures and room enough on the USB bus: no_frames, and it names what can be the reason") {
  Rig r;
  r.u.hurry = 100;
  const char *expected = "try another cable, then another USB port";
  SUBCASE("nobody else on the bus") { r.u.bus = depz::platform::BusLoad{"1-1.1", 3060, {}}; }
  SUBCASE("the system does not tell") {}
  SUBCASE("a neighbour that leaves room") {
    r.u.bus = shared_with("1-1.2", "RNIVBOJTEV", 2880, true);
    expected = "which it shares with camera RNIVBOJTEV";
  }
  SUBCASE("a neighbour at another port of the computer: it may have a bus of its own") {
    r.u.bus = shared_with("1-2", "RNIVBOJTEV", 3060, false);
    expected = "which it shares with camera RNIVBOJTEV";
  }
  r.start(kLimit);
  const int opens = r.stall(Sends::flagged);
  CHECK(r.get(-1) == DEPZ_E_NO_FRAMES);
  const depz_error_t e = r.last_error();
  CHECK(e.code == DEPZ_E_NO_FRAMES);
  CHECK(says(e.message, "sends only damaged pictures"));
  CHECK(says(e.message, expected));
  CHECK(r.u.opens == opens + 1);
}

TEST_CASE("a source read without a pipeline says usb_bandwidth too") {
  Rig r;
  r.u.hurry = 20;
  r.u.bus = shared_with("1-1.2", "RNIVBOJTEV", 3060, true);
  REQUIRE(depz_source_open(r.src) == DEPZ_OK);
  REQUIRE(r.grab(10000) == DEPZ_OK);
  r.u.sends = Sends::flagged;
  CHECK(within(20, [&] { return r.grab(50) == DEPZ_E_USB_BANDWIDTH; }));
  char buf[1024] = {};
  size_t needed = 0;
  depz_last_error_details(buf, sizeof buf, &needed);
  const json details = json::parse(buf);
  CHECK(details["bytes_needed"] == 6120);
  CHECK(details["bytes_available"] == 6000);
  CHECK(details["shares_bus_with"][0]["serial"] == "RNIVBOJTEV");
  r.u.sends = Sends::pictures;
  CHECK(within(10, [&] { return r.grab(200) == DEPZ_OK; }));
}

TEST_CASE("an open the system refuses for want of USB bandwidth names who is on the bus") {
  Rig r;
  r.u.full = true;
  r.u.bus = shared_with("1-1.2", "RNIVBOJTEV", 3060, true);
  CHECK(depz_source_open(r.src) == DEPZ_E_USB_BANDWIDTH);
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  CHECK(says(e.message, "camera RNIVBOJTEV uses the same USB bus"));
}
