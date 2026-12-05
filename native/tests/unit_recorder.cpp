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
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "common/abi.hpp"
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

// A short MJPEG recording of a Clarity (serial prefix CF) of w x h frames, with its CAPTURE_MODE
// tag when `mode` is not empty (the reference's test_mode_geometry._mkv).
fs::path clarity_recording(const std::string &name, int w, int h, const std::string &mode) {
  const fs::path path = temp(name);
  RecorderOptions o = options(path);
  o.width = w;
  o.height = h;
  o.camera = ojson{{"serial", "CFABCD2345"}};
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
    const fs::path path = clarity_recording("crop.mkv", 1280, 480, mode);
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

TEST_CASE("a recording in an offered mode opens") {
  const fs::path path = clarity_recording("ok.mkv", 2560, 720, "1280x720@30/MJPG/stereo");
  Replay src(path.string(), ReplayOptions{false, false, false});
  src.open();
  CHECK(src.grab(1000).has_value());
  src.close();
  std::error_code ec;
  fs::remove(path, ec);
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

#if defined(__linux__)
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
