// SPDX-License-Identifier: Apache-2.0
//
// A recording survives what stops it (R10 H-1, H-5; the reference's
// tests/test_recording_durability.py): start() creates the file and refuses a
// folder that cannot be written with io_error; a disk that stops taking writes
// fails the recording after 30 failed writes in a row (error set, the writer
// stops, stop() still gives the result); every cluster (about a second) is
// flushed, so a process killed without stop() leaves a file that reads up to
// about its last second.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <opencv2/imgcodecs.hpp>

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "common/abi.hpp"
#include "recording/mkv.hpp"
#include "recording/recorder.hpp"
#include "recording/replay.hpp"

#if !defined(_WIN32)
#include <csignal>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;
using namespace depz::recording;
using depz::detail::DepzError;

namespace {

constexpr int64_t kFrameUs = 33'333;

fs::path temp(const std::string &name) {
#if defined(_WIN32)
  const std::string pid = "w";
#else
  const std::string pid = std::to_string(::getpid());
#endif
  return fs::temp_directory_path() / ("depz-unit-recorder-" + pid + "-" + name);
}

RecorderOptions options(const fs::path &path) {
  RecorderOptions o;
  o.path = path.string();
  o.width = 640;
  o.height = 240;
  o.camera = ojson{{"serial", "RRX6L1PSJ4"}, {"name", "DEPZ Varius"}};
  o.t0_host = [] { return std::optional<int64_t>(1); };
  o.capture_mode = "320x240@30/MJPG/stereo";
  o.clock_domain = "linux_monotonic";
  return o;
}

// A JPEG of noise (about 60 kB: a second of frames is about 1.8 MB), as the reference's test.
std::string noise_jpeg() {
  cv::Mat img(240, 640, CV_8UC3);
  std::mt19937 gen(1);
  for (int y = 0; y < img.rows; y++)
    for (int x = 0; x < img.cols * 3; x++) img.ptr<uint8_t>(y)[x] = static_cast<uint8_t>(gen() & 0xFF);
  std::vector<unsigned char> buf;
  REQUIRE(cv::imencode(".jpg", img, buf, {cv::IMWRITE_JPEG_QUALITY, 95}));
  return std::string(buf.begin(), buf.end());
}

RecFrame frame(const std::string &jpeg, int64_t k) {
  RecFrame f;
  f.payload = jpeg;
  f.pts_us = k * kFrameUs;
  f.sequence = k + 1;
  return f;
}

}  // namespace

TEST_CASE("start creates the file before any frame") {
  const fs::path path = temp("made") / "sub" / "x.mkv";
  Recorder rec(options(path));
  rec.start();
  CHECK(fs::is_regular_file(path));
  CHECK(rec.stop().frames == 0);
  std::error_code ec;
  fs::remove_all(temp("made"), ec);
}

TEST_CASE("a source that goes back in time is written on by its usual step") {
  // A looping replay starts again at its first frame: the written time only
  // increases (the frame follows the last one by its step), as the reference's.
  const fs::path path = temp("jump.mkv");
  const std::string jpeg = noise_jpeg();
  Recorder rec(options(path));
  rec.start();
  for (int64_t k = 0; k < 5; k++) rec.feed(frame(jpeg, k));
  for (int64_t k = 0; k < 3; k++) rec.feed(frame(jpeg, k));  // the wrap
  rec.wait_idle();
  const RecordingResult r = rec.stop();
  CHECK_FALSE(r.error.has_value());
  CHECK(r.frames == 8);
  Replay src(path.string(), ReplayOptions{false, false, false});
  src.open();
  std::vector<int64_t> pts;
  while (auto f = src.grab(1000)) pts.push_back(f->pts_us);
  src.close();
  REQUIRE(pts.size() == 8);
  for (size_t k = 1; k < pts.size(); k++) CHECK(std::llabs(pts[k] - pts[k - 1] - kFrameUs) <= 1000);
  std::error_code ec;
  fs::remove(path, ec);
}

namespace {

struct Written {
  std::vector<int64_t> frames, calibration;       // ms
  std::vector<std::pair<int64_t, bool>> marks;    // the recording track: (ms, paused)
};

constexpr int64_t kPause = -1, kResume = -2, kCalibration = -1000;  // (kCalibration - t: a change in force from t ms on)

// The file's times of what is fed: a frame's time (ms), kPause, kResume, kCalibration - t.
Written written(const char *name, const std::vector<int64_t> &fed) {
  const fs::path path = temp(name);
  const std::string jpeg = noise_jpeg();
  Recorder rec(options(path));
  rec.start();
  for (const int64_t e : fed) {
    if (e == kPause) {
      rec.pause();
    } else if (e == kResume) {
      rec.resume();
    } else if (e <= kCalibration) {
      rec.write_calibration(ojson{{"cause", "user"}}, (kCalibration - e) * 1000);
    } else {
      RecFrame f = frame(jpeg, 0);
      f.pts_us = e * 1000;
      rec.feed(std::move(f));
    }
    rec.wait_idle();
  }
  CHECK_FALSE(rec.stop().error.has_value());
  Written w;
  {
    const MkvReader mkv(path.string());
    for (const MkvBlock &b : mkv.blocks(*mkv.video_track())) w.frames.push_back(b.time_ms);
    for (size_t i = 0; i < mkv.tracks().size(); i++)
      for (const MkvBlock &b : mkv.tracks()[i].kind == TrackKind::subtitle ? mkv.blocks(i) : std::vector<MkvBlock>{}) {
        if (mkv.tracks()[i].title == "recording")
          w.marks.emplace_back(b.time_ms, ojson::parse(mkv.read(b)).at("paused").get<bool>());
        if (mkv.tracks()[i].title == "calibration") w.calibration.push_back(b.time_ms);
      }
  }
  std::error_code ec;
  fs::remove(path, ec);
  return w;
}

using Times = std::vector<int64_t>;
using Marks = std::vector<std::pair<int64_t, bool>>;

}  // namespace

TEST_CASE("a time given again is no jump back") {  // (the reference's tests/test_recording_order.py)
  const Written w = written("burst.mkv", {0, 10, 10, 10, 11, 43, 76});
  CHECK(w.frames == Times{0, 10, 11, 12, 13, 43, 76});  // and back at the source's own times
  CHECK(w.marks.empty());
}

TEST_CASE("a calibration change in a burst stays between its frames") {
  const Written w = written("burst-calibration.mkv", {0, 33, 33, 33, kCalibration - 34, 34, 66});
  CHECK(w.frames == Times{0, 33, 34, 35, 36, 66});
  CHECK(w.calibration == Times{36});
}

TEST_CASE("the usual step is not the length of a pause") {
  const Written again = written("resume-again.mkv", {0, 33, 66, kPause, kResume, 376, 376, 409});
  CHECK(again.frames == Times{0, 33, 66, 376, 377, 409});
  CHECK(again.marks == Marks{{66, true}, {376, false}});
  const Written back = written("resume-back.mkv", {0, 33, 66, kPause, kResume, 376, 0, 33});
  CHECK(back.frames == Times{0, 33, 66, 376, 409, 442});
  CHECK(back.marks == Marks{{66, true}, {376, false}, {376, true}, {409, false}});
}

namespace {

// A short MJPEG recording of a camera (a Clarity: serial prefix CF) of w x h frames, with its
// CAPTURE_MODE tag when `mode` is not empty (the reference's test_mode_geometry._mkv).
fs::path recording_of(const std::string &name, int w, int h, const std::string &mode,
                      const std::string &serial = "CFABCD2345") {
  const fs::path path = temp(name);
  RecorderOptions o = options(path);
  o.width = w;
  o.height = h;
  o.camera = ojson{{"serial", serial}};
  o.capture_mode = mode;
  std::vector<unsigned char> buf;
  REQUIRE(cv::imencode(".jpg", cv::Mat(h, w, CV_8UC3, cv::Scalar(0, 0, 0)), buf));
  const std::string jpeg(buf.begin(), buf.end());
  Recorder rec(o);
  rec.start();
  for (int64_t k = 0; k < 2; k++) rec.feed(frame(jpeg, k));
  rec.wait_idle();
  REQUIRE_FALSE(rec.stop().error.has_value());
  return path;
}

}  // namespace

TEST_CASE("a recording in a removed mode is refused at open: by its tag, and without one by its size") {
  // Both eyes 4:3 on a Clarity (a crop of each eye): mode_not_offered, as the reference's
  // test_mode_geometry.test_a_recording_in_a_removed_mode_is_refused.
  for (const std::string mode : {"640x480@30/MJPG/stereo", ""}) {
    CAPTURE(mode);
    const fs::path path = recording_of("crop.mkv", 1280, 480, mode);
    Replay src(path.string(), ReplayOptions{false, false, false});
    bool refused = false;
    try {
      src.open();
    } catch (const DepzError &e) {
      refused = true;
      CHECK(e.code() == DEPZ_E_MODE_NOT_OFFERED);
      CHECK(std::string(e.what()).find("no longer offers") != std::string::npos);
    }
    CHECK(refused);
    src.close();
    std::error_code ec;
    fs::remove(path, ec);
  }
}

TEST_CASE("a file the reader cannot open is made and refused at open, as the reference's constructor") {
  // Not there, its header cut off (libavformat reads no container from it): the Replay is
  // made (the reference's pre-load is quiet), open() and check_readable() say why.
  const fs::path whole = temp("whole.mkv");
  {
    const std::string jpeg = noise_jpeg();
    Recorder rec(options(whole));
    rec.start();
    for (int64_t k = 0; k < 3; k++) rec.feed(frame(jpeg, k));
    rec.wait_idle();
    REQUIRE_FALSE(rec.stop().error.has_value());
  }
  const fs::path cut = temp("header_cut.mkv");
  {
    std::ifstream in(whole, std::ios::binary);
    std::string head(200, '\0');
    in.read(head.data(), static_cast<std::streamsize>(head.size()));
    std::ofstream(cut, std::ios::binary).write(head.data(), in.gcount());
  }
  auto refused = [](auto &&call, depz_status code) {
    try {
      call();
    } catch (const DepzError &e) {
      return e.code() == code;
    }
    return false;
  };
  for (const auto &[path, code] : {std::pair{cut, DEPZ_E_RECORDING_UNSUPPORTED},
                                   std::pair{temp("absent.mkv"), DEPZ_E_NOT_FOUND}}) {
    CAPTURE(path.string());
    Replay src(path.string(), ReplayOptions{false, false, false});  // made
    CHECK(refused([&] { src.check_readable(); }, code));
    CHECK(refused([&] { src.open(); }, code));
    CHECK_FALSE(src.is_open());
  }
  Replay ok(whole.string(), ReplayOptions{false, false, false});
  ok.check_readable();
  ok.open();
  CHECK(ok.frame_count() == 3);
  ok.close();
  std::error_code ec;
  fs::remove(whole, ec);
  fs::remove(cut, ec);
}

TEST_CASE("a recording in a mode above 30 fps opens, a squeezed one is refused") {
  // Whatever the released cameras offer (the reference's test_mode_geometry
  // .test_a_recording_in_a_fast_mode_opens_with_its_exposures; the settings: abi.auto-exposure).
  for (const std::string serial : {"VR00000001", "AN00000001"}) {
    CAPTURE(serial);
    const fs::path path = recording_of("fast.mkv", 1280, 360, "640x360@90/MJPG/stereo", serial);
    Replay src(path.string(), ReplayOptions{false, false, false});
    src.open();
    CHECK(src.grab(1000).has_value());
    src.close();
    const fs::path squeezed = recording_of("squeezed.mkv", 640, 352, "640x352@90/MJPG", serial);
    Replay other(squeezed.string(), ReplayOptions{false, false, false});
    depz_status code = DEPZ_OK;
    try {
      other.open();
    } catch (const DepzError &e) {
      code = e.code();
    }
    CHECK(code == DEPZ_E_MODE_NOT_OFFERED);
    other.close();
    std::error_code ec;
    fs::remove(path, ec);
    fs::remove(squeezed, ec);
  }
}

TEST_CASE("a recording in an offered mode opens") {
  const fs::path path = recording_of("ok.mkv", 2560, 720, "1280x720@30/MJPG/stereo");
  Replay src(path.string(), ReplayOptions{false, false, false});
  src.open();
  CHECK(src.grab(1000).has_value());
  src.close();
  std::error_code ec;
  fs::remove(path, ec);
}

// The file may come from anybody. nlohmann/json reads any depth, but copies, compares and writes
// a value by recursion: a value nested thousands deep would use up the stack.
TEST_CASE("a recording whose JSON is nested without end is read, that JSON left out") {
  constexpr size_t kDeep = 400'000;
  const std::string deep = std::string(kDeep, '[') + std::string(kDeep, ']');
  std::string objects;
  for (size_t i = 0; i < kDeep; i++) objects += "{\"a\":";
  objects += "1" + std::string(kDeep, '}');
  const std::string camera = R"({"serial": "RRX6L1PSJ4", "name": "DEPZ Varius"})";
  struct Row {
    const char *what;
    std::string camera, packet;
    bool camera_read;
  };
  const std::vector<Row> rows{
      {"the calibration", R"({"serial": "RRX6L1PSJ4", "base_calibration": )" + objects + "}", "{}", false},
      {"the serial", R"({"serial": )" + deep + "}", "{}", false},
      {"the whole attachment", deep, "{}", false},
      {"a packet of a track", camera, R"({"calibration": )" + objects + "}", true},
      {"a packet that is a list", camera, deep, true},
  };
  const fs::path path = temp("deep.mkv");
  const std::string jpeg = noise_jpeg();
  for (const Row &row : rows) {
    CAPTURE(std::string(row.what));
    {
      MkvWriter w(path.string(), {"V_MJPEG", "", 640, 240}, std::vector<std::string>(kTracks.begin(), kTracks.end()), "test");
      w.set_tag(std::string(kSchemaTag), std::to_string(kSchema));
      w.set_tag("CAPTURE_MODE", "320x240@30/MJPG/stereo");
      w.add_attachment("camera.json", "application/json", row.camera);
      for (size_t t = 0; t < kTracks.size(); t++) w.write_subtitle(t, 0, row.packet);
      w.write_video(0, jpeg);
      w.close();
    }
    const ReplayOptions o{false, false, false};
    Replay r(path.string(), o);
    r.open();
    CHECK(r.recording_info().camera.has_value() == row.camera_read);
    CHECK(r.grab(1000).has_value());
    r.close();
  }
  fs::remove(path);
}

TEST_CASE("a folder that cannot be written refuses start with io_error") {
  // a "folder" that is a file: nothing can be created under it (also as root)
  const fs::path blocker = temp("blocker");
  std::ofstream(blocker.string()) << "x";
  const fs::path path = blocker / "x.mkv";
  Recorder rec(options(path));
  try {
    rec.start();
    FAIL("start() did not refuse");
  } catch (const DepzError &e) {
    CHECK(e.code() == DEPZ_E_IO_ERROR);
    CHECK(nlohmann::json::parse(e.details())["path"] == path.string());
  }
  CHECK_FALSE(rec.is_running());
  std::error_code ec;
  CHECK_FALSE(fs::exists(path, ec));
  fs::remove(blocker, ec);
}

TEST_CASE("an unsupported fourcc is refused (at construction here, at start in the reference)") {
  RecorderOptions o = options(temp("h264.mkv"));
  o.capture_mode = "320x240@30/H264/stereo";
  o.source_fourcc = "H264";
  try {
    Recorder rec(o);
    FAIL("H264 was taken");
  } catch (const DepzError &e) {
    CHECK(e.code() == DEPZ_E_INVALID_ARGUMENT);
  }
}

TEST_CASE("NV12 (macOS: the MJPEG the system decoded) is written as MJPEG") {
  const fs::path path = temp("nv12.mkv");
  RecorderOptions o = options(path);
  o.source_fourcc = "NV12";
  o.clock_domain = "macos_avfoundation";
  // a mid-grey NV12 frame: Y 128, CbCr 128 (640 x 240 x 3/2 bytes)
  const std::string nv12(static_cast<size_t>(640 * 240 * 3 / 2), static_cast<char>(128));
  Recorder rec(o);
  rec.start();
  for (int64_t k = 0; k < 3; k++) rec.feed(frame(nv12, k));
  rec.feed(frame(nv12.substr(0, 1000), 3));  // short: dropped
  rec.wait_idle();
  const RecordingResult r = rec.stop();
  CHECK_FALSE(r.error.has_value());
  CHECK(r.frames == 3);
  Replay src(path.string(), ReplayOptions{false, false, false});
  src.open();
  int n = 0;
  while (auto f = src.grab(1000)) {
    n++;
    REQUIRE(f->payload.size() > 2);
    CHECK(static_cast<unsigned char>(f->payload[0]) == 0xFF);  // a JPEG
    CHECK(static_cast<unsigned char>(f->payload[1]) == 0xD8);
    const std::vector<unsigned char> buf(f->payload.begin(), f->payload.end());
    const cv::Mat img = cv::imdecode(buf, cv::IMREAD_COLOR);
    REQUIRE_FALSE(img.empty());
    CHECK(img.cols == 640);
    CHECK(std::abs(static_cast<int>(img.at<cv::Vec3b>(100, 100)[1]) - 128) <= 3);
  }
  src.close();
  CHECK(n == 3);
  std::error_code ec;
  fs::remove(path, ec);
}

namespace {

// A gate the writer thread waits at (in a provider it asks at the first frame): a slow disk.
struct Gate {
  std::mutex mu;
  std::condition_variable cv;
  bool reached = false, open = false;
  void pass() {
    std::unique_lock<std::mutex> lock(mu);
    reached = true;
    cv.notify_all();
    cv.wait_for(lock, std::chrono::seconds(20), [&] { return open; });
  }
  void wait_reached() {
    std::unique_lock<std::mutex> lock(mu);
    REQUIRE(cv.wait_for(lock, std::chrono::seconds(20), [&] { return reached; }));
  }
  void release() {
    std::lock_guard<std::mutex> lock(mu);
    open = true;
    cv.notify_all();
  }
};

// The packets of a track by its title: (ms, JSON).
std::vector<std::pair<int64_t, ojson>> packets(const fs::path &path, const std::string &title) {
  MkvReader r(path.string());
  std::vector<std::pair<int64_t, ojson>> out;
  for (size_t i = 0; i < r.tracks().size(); i++) {
    if (r.tracks()[i].title != title) continue;
    for (const MkvBlock &b : r.blocks(i)) out.emplace_back(b.time_ms, ojson::parse(r.read(b)));
  }
  return out;
}

ojson calibration_packet(const char *cause, int k) { return ojson{{"cause", cause}, {"calibration", {{"K", k}}}}; }

}  // namespace

TEST_CASE("a first frame that cannot be written does not cost the calibration") {
  // (the reference's tests/test_recording_order.py)
  const fs::path path = temp("first.mkv");
  RecorderOptions o = options(path);
  o.width = 64;
  o.height = 16;
  o.source_fourcc = "NV12";
  o.initial_calibration = calibration_packet("start", 1);
  o.controls = [] { return ojson{{"exposure", 7}}; };
  Recorder rec(o);
  rec.start();
  rec.feed(frame("short", 0));  // not a whole picture: not written
  rec.write_calibration(calibration_packet("user", 2), 0);
  for (int64_t k = 1; k < 3; k++) rec.feed(frame(std::string(64 * 16 * 3 / 2, '\x80'), k));
  const RecordingResult r = rec.stop();
  CHECK_FALSE(r.error.has_value());
  CHECK(r.frames == 2);
  CHECK(r.dropped == 1);
  const auto got = packets(path, "calibration");
  REQUIRE(got.size() == 2);
  CHECK(got[0].first == 0);
  CHECK(got[0].second == calibration_packet("start", 1));
  CHECK(got[1].second == calibration_packet("user", 2));
  CHECK(got[1].first == 0);  // in force from the first frame that was written on
  CHECK(packets(path, "camera_controls") == std::vector<std::pair<int64_t, ojson>>{{0, ojson{{"exposure", 7}}}});
  std::error_code ec;
  fs::remove(path, ec);
}

TEST_CASE("a jump back whose frame is not written is marked at the next one") {
  // FORMAT.md 4.7: the jump is a pause from the last frame written to the next one written.
  // Frames of 33.333 ms: 0, 1, 2, back to 0 (not a whole picture: lost), 1, 2.
  const fs::path path = temp("jump-lost.mkv");
  RecorderOptions o = options(path);
  o.width = 64;
  o.height = 16;
  o.source_fourcc = "NV12";
  Recorder rec(o);
  rec.start();
  const std::string whole(64 * 16 * 3 / 2, '\x80');
  for (const int64_t k : {0, 1, 2}) rec.feed(frame(whole, k));
  rec.feed(frame("short", 0));
  for (const int64_t k : {1, 2}) rec.feed(frame(whole, k));
  const RecordingResult r = rec.stop();
  CHECK_FALSE(r.error.has_value());
  CHECK(r.frames == 5);
  CHECK(r.dropped == 1);
  std::vector<int64_t> times;
  {
    const MkvReader mkv(path.string());
    for (const MkvBlock &b : mkv.blocks(*mkv.video_track())) times.push_back(b.time_ms);
  }
  CHECK(times == Times{0, 33, 67, 100, 133});
  CHECK(packets(path, "recording") ==
        std::vector<std::pair<int64_t, ojson>>{{67, ojson{{"paused", true}}}, {100, ojson{{"paused", false}}}});
  std::error_code ec;
  fs::remove(path, ec);
}

TEST_CASE("the declared rate is the capture mode's, a fraction too") {
  const fs::path path = temp("rate.mkv");
  RecorderOptions o = options(path);
  o.camera = ojson{{"serial", "PUMP-0001"}};
  o.capture_mode = "320x240@7.5/MJPG/stereo";
  Recorder rec(o);
  rec.start();
  rec.feed(frame(noise_jpeg(), 0));
  CHECK_FALSE(rec.stop().error.has_value());
  Replay src(path.string(), ReplayOptions{false, false, false});
  src.open();
  CHECK(src.mode_slug() == "320x240@7.5/MJPG/stereo");
  CHECK(src.fps_target() == 7.5);
  src.close();
  std::error_code ec;
  fs::remove(path, ec);
}

TEST_CASE("a frame_timing packet without rows reads as 0 rows, one whose rows is no integer is skipped") {
  // FORMAT.md, frame_timing: `rows` came later than the track; 0 when not known.
  const fs::path path = temp("rows.mkv");
  const std::string jpeg = noise_jpeg();
  const ojson base{{"exposure_start_ns", 1000},      {"exposure_end_ns", 9000},   {"exposure_ns", 5000},
                   {"row_time_ns", 10},              {"timestamp_uncertainty_ns", 7}, {"exposure_uncertainty_ns", 3},
                   {"utc_offset_ns", nullptr},       {"time_source", "device_clock"}, {"clock_domain", "linux_monotonic"}};
  ojson with = base, bad = base;
  with["rows"] = 240;
  bad["rows"] = "240";
  size_t track = 0;
  while (track < kTracks.size() && kTracks[track] != "frame_timing") track++;
  REQUIRE(track < kTracks.size());
  {
    MkvWriter w(path.string(), {"V_MJPEG", "", 640, 240}, std::vector<std::string>(kTracks.begin(), kTracks.end()), "test");
    w.set_tag(std::string(kSchemaTag), std::to_string(kSchema));
    w.set_tag("CAPTURE_MODE", "320x240@30/MJPG/stereo");
    w.add_attachment("camera.json", "application/json", R"({"serial": "RRX6L1PSJ4"})");
    int64_t t = 0;
    for (const ojson &packet : {base, with, bad}) {
      w.write_video(t, jpeg);
      w.write_subtitle(track, t, packet.dump());
      t += 33'000;
    }
    w.close();
  }
  Replay r(path.string(), ReplayOptions{false, false, false});
  r.open();
  const auto first = r.grab(1000), second = r.grab(1000), third = r.grab(1000);
  REQUIRE((first && second && third));
  REQUIRE(first->timing.has_value());
  CHECK(first->timing->rows == 0);
  CHECK(first->timing->exposure_ns == 5000);
  REQUIRE(second->timing.has_value());
  CHECK(second->timing->rows == 240);
  CHECK_FALSE(third->timing.has_value());
  r.close();
  std::error_code ec;
  fs::remove(path, ec);
}

TEST_CASE("a calibration change is kept when the queue is full, and a resume's mark comes before its frames") {
  const fs::path path = temp("full.mkv");
  const std::string jpeg = noise_jpeg();
  Gate gate;
  RecorderOptions o = options(path);
  o.max_queue = 2;
  o.initial_calibration = calibration_packet("start", 1);
  o.controls = [&] {
    gate.pass();
    return ojson{{"exposure", 7}};
  };
  Recorder rec(o);
  rec.start();
  rec.feed(frame(jpeg, 0));
  gate.wait_reached();
  rec.feed(frame(jpeg, 1));
  rec.pause();  // its mark fills the queue
  rec.write_calibration(calibration_packet("user", 2), 2 * kFrameUs);
  std::thread resuming([&] { rec.resume(); });  // waits for room for its mark: still paused
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  CHECK(rec.is_paused());
  rec.feed(frame(jpeg, 80));
  CHECK(rec.status().dropped == 0);  // paused time, not a frame lost
  gate.release();
  resuming.join();
  CHECK_FALSE(rec.is_paused());
  rec.wait_idle();
  rec.feed(frame(jpeg, 90));
  const RecordingResult r = rec.stop();
  CHECK_FALSE(r.error.has_value());
  const auto got = packets(path, "calibration");
  REQUIRE(got.size() == 2);
  CHECK(got[1].second == calibration_packet("user", 2));
  const auto marks = packets(path, "recording");
  REQUIRE(marks.size() == 2);
  CHECK(marks[0].second == ojson{{"paused", true}});
  CHECK(marks[1].second == ojson{{"paused", false}});
  CHECK(marks[1].first == (90 * kFrameUs + 500) / 1000);
  const auto stats = packets(path, "stats");
  REQUIRE_FALSE(stats.empty());
  CHECK(stats.back().second.at("metadata_dropped") == 0);
  std::error_code ec;
  fs::remove(path, ec);
}

TEST_CASE("a calibration change that found the queue full, with no frame after it, is written at the stop") {
  const fs::path path = temp("late.mkv");
  const std::string jpeg = noise_jpeg();
  Gate gate;
  RecorderOptions o = options(path);
  o.max_queue = 2;
  o.initial_calibration = calibration_packet("start", 1);
  o.controls = [&] {
    gate.pass();
    return ojson{{"exposure", 7}};
  };
  Recorder rec(o);
  rec.start();
  rec.feed(frame(jpeg, 0));
  gate.wait_reached();
  for (int64_t k = 1; k < 5; k++) rec.feed(frame(jpeg, k));  // 2 queued, 2 dropped
  rec.write_calibration(calibration_packet("user", 2), 5 * kFrameUs);
  gate.release();
  const RecordingResult r = rec.stop();
  CHECK_FALSE(r.error.has_value());
  CHECK(r.dropped == 2);
  const auto got = packets(path, "calibration");
  REQUIRE(got.size() == 2);
  CHECK(got[1].second == calibration_packet("user", 2));
  std::error_code ec;
  fs::remove(path, ec);
}

#if defined(__linux__)
namespace {

// No file of this process grows beyond a size (a full disk), until the end of the scope.
struct Limit {
  rlimit was{};
  Limit() {
    ::signal(SIGXFSZ, SIG_IGN);
    ::getrlimit(RLIMIT_FSIZE, &was);
  }
  void set(rlim_t bytes) const {
    rlimit now = was;
    now.rlim_cur = bytes;
    REQUIRE(::setrlimit(RLIMIT_FSIZE, &now) == 0);
  }
  ~Limit() {
    ::setrlimit(RLIMIT_FSIZE, &was);
    ::signal(SIGXFSZ, SIG_DFL);
  }
};

}  // namespace

TEST_CASE("a file that cannot be closed is an error of the recording") {
  // The last data, the index and the duration are written at the stop: it says the file lacks them.
  const fs::path path = temp("unclosed.mkv");
  RecordingResult r;
  {
    const Limit limit;
    Recorder rec(options(path));
    rec.start();
    rec.feed(frame(noise_jpeg(), 0));
    rec.wait_idle();
    CHECK_FALSE(rec.status().error.has_value());
    limit.set(static_cast<rlim_t>(fs::file_size(path)));
    r = rec.stop();
  }
  CHECK(r.frames == 1);
  REQUIRE(r.error.has_value());
  CAPTURE(*r.error);
  CHECK(r.error->find(path.string()) != std::string::npos);
  CHECK(r.error->find("write") != std::string::npos);
  std::error_code ec;
  fs::remove(path, ec);
}

TEST_CASE("a disk full for a moment leaves a whole file") {
  // A write that failed part way moved the file on: the next one landed after the torn piece and
  // every offset was wrong; a header that failed was never written again.
  const std::string jpeg = noise_jpeg();
  for (const rlim_t room : {rlim_t{100}, rlim_t{3'000'000}}) {  // within the header; within the second cluster
    CAPTURE(room);
    const fs::path path = temp("moment.mkv");
    int64_t k = 0;
    RecordingResult r;
    {
      const Limit limit;
      limit.set(room);
      Recorder rec(options(path));
      rec.start();
      while (rec.status().dropped == 0 && k < 200) {
        rec.feed(frame(jpeg, k++));
        rec.wait_idle();
      }
      REQUIRE(rec.status().dropped > 0);
      limit.set(limit.was.rlim_cur);
      for (int i = 0; i < 60; i++) {
        rec.feed(frame(jpeg, k++));
        rec.wait_idle();
      }
      r = rec.stop();
    }
    CHECK_FALSE(r.error.has_value());
    CHECK(r.frames == k - r.dropped);
    MkvReader reader(path.string());
    CHECK_FALSE(reader.header_cut());
    REQUIRE(reader.video_track().has_value());
    const auto &blocks = reader.blocks(*reader.video_track());
    CHECK(static_cast<int64_t>(blocks.size()) == r.frames);
    for (const MkvBlock &b : blocks) CHECK(reader.read(b) == jpeg);
    std::error_code ec;
    fs::remove(path, ec);
  }
}

TEST_CASE("a disk that stops taking writes fails the recording") {
  // /dev/full: every write fails with ENOSPC (the reference's test: RLIMIT_FSIZE).
  const std::string jpeg = noise_jpeg();
  Recorder rec(options("/dev/full"));
  rec.start();
  int64_t fed = 0;
  while (rec.is_running() && fed < 600) {  // 20 s of frames
    rec.feed(frame(jpeg, fed++));
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  for (int i = 0; i < 500 && rec.is_running(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(20));
  const RecordingStatus st = rec.status();
  CHECK_FALSE(st.is_recording);
  REQUIRE(st.error.has_value());
  CAPTURE(*st.error);
  CHECK(st.error->find("cannot be written") != std::string::npos);
  CHECK(st.error->find("in a row") != std::string::npos);
  CHECK(st.error->find("No space left") != std::string::npos);
  CHECK(fed < 600);
  const RecordingResult r = rec.stop();  // still collects the result
  CHECK(r.error.has_value());
}

TEST_CASE("a killed recording loses at most about its last second") {
  const fs::path out = temp("killed.mkv");
  constexpr int64_t n = 120;  // 4 s at 30 fps
  const std::string jpeg = noise_jpeg();
  const pid_t child = fork();
  REQUIRE(child >= 0);
  if (child == 0) {
    try {
      Recorder rec(options(out));
      rec.start();
      // each frame muxed before the next: none dropped by the recorder's queue (a slow
      // machine, a sanitizer), so what is missing is only what the kill lost
      for (int64_t k = 0; k < n; k++) {
        rec.feed(frame(jpeg, k));
        rec.wait_idle();
      }
      // every frame was written before the kill: a drop or a short count would be
      // another failure than the one this test is about (exit 4 tells it)
      const RecordingStatus st = rec.status();
      if (st.dropped != 0 || st.frames_written != n) _exit(4);
    } catch (...) {
      _exit(3);
    }
    raise(SIGKILL);
  }
  int wstatus = 0;
  REQUIRE(waitpid(child, &wstatus, 0) == child);
  CAPTURE(WIFEXITED(wstatus) ? WEXITSTATUS(wstatus) : -1);  // 3: threw, 4: not every frame written
  REQUIRE(WIFSIGNALED(wstatus));
  CHECK(WTERMSIG(wstatus) == SIGKILL);
  Replay src(out.string(), ReplayOptions{false, false, false});
  src.open();
  std::vector<int64_t> pts;
  while (auto f = src.grab(1000)) pts.push_back(f->pts_us);
  src.close();
  CAPTURE(pts.size());
  // At most the open cluster (one second) is lost; the packets are flushed as they
  // are written, so a reader usually finds that cluster's frames too.
  CHECK(static_cast<int64_t>(pts.size()) >= n - 31 - 3);
  CHECK(static_cast<int64_t>(pts.size()) <= n);
  REQUIRE_FALSE(pts.empty());
  // the frames that survive are the first ones, in order: frame k at k * kFrameUs (Matroska
  // keeps milliseconds)
  for (size_t k = 0; k < pts.size(); k++) CHECK(std::llabs(pts[k] - static_cast<int64_t>(k) * kFrameUs) <= 1000);
  std::error_code ec;
  fs::remove(out, ec);
}
#endif
