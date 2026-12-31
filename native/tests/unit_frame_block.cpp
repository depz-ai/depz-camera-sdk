// SPDX-License-Identifier: Apache-2.0
//
// The frame block (cameras/frame_block.hpp) beyond its vectors: damaged headers of every kind (run under the sanitizers
// by make test-native-san), what the frame timer and a replay make of it, and its cost.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <nlohmann/json.hpp>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "cameras/frame_block.hpp"
#include "platform/capture_stream.hpp"
#include "recording/recorder.hpp"
#include "recording/replay.hpp"
#include "sources/camera_capture.hpp"
#include "timing/frame_timer.hpp"

namespace fs = std::filesystem;
namespace fb = depz::cameras::frame_block;
namespace timing = depz::timing;
using json = nlohmann::json;

namespace {

std::string unhex(const std::string &h) {
  std::string out;
  for (size_t i = 0; i + 1 < h.size(); i += 2) out.push_back(static_cast<char>(std::stoi(h.substr(i, 2), nullptr, 16)));
  return out;
}

const json &captures() {
  static const json j = [] {
    const char *dir = std::getenv("DEPZ_CONTRACTS_DIR");
    REQUIRE(dir != nullptr);
    std::ifstream in(fs::path(dir) / "frame-block" / "captures.json", std::ios::binary);
    return json::parse(in);
  }();
  return j;
}

// In a buffer of its own size: a read past the end is the sanitizer's.
std::optional<fb::FrameBlock> read(const std::string &picture) {
  const auto own = std::make_unique<char[]>(picture.size());
  std::memcpy(own.get(), picture.data(), picture.size());
  return fb::of_jpeg({own.get(), picture.size()});
}

bool same(const fb::FrameBlock &a, const fb::FrameBlock &b) {
  return a.stream == b.stream && a.number == b.number && a.stc == b.stc && a.eyes == b.eyes &&
         a.line_length == b.line_length && a.multiplier == b.multiplier;
}

// A whole JPEG by its marks (nothing here decodes it) with this frame's block.
struct Made {
  uint32_t number = 0;
  uint16_t lines = 120, gain = 100;
  bool with = true, right = true;  // with a block; its right eye known
};
std::string picture(const Made &m) {
  std::string head = "\xff\xd8";
  if (m.with) {
    uint8_t b[48] = {2, 48, 7, 4};
    const auto word = [&](size_t at, uint32_t v) {
      b[at] = static_cast<uint8_t>(v >> 8);
      b[at + 1] = static_cast<uint8_t>(v);
    };
    word(4, m.number >> 16);
    word(6, m.number & 0xFFFF);
    for (const size_t eye : {size_t{16}, size_t{22}}) {
      const bool known = eye == 16 || m.right;
      word(eye, known ? m.lines : 0xFFFF);
      word(eye + 2, known ? m.gain : 0xFFFF);
      word(eye + 4, known ? 802 : 0xFFFF);
    }
    word(28, 1496);
    b[30] = 60;
    b[31] = 1;
    uint32_t check = 0x5A5A;
    for (size_t i = 0; i < 46; i += 2) check = ((check << 1 | check >> 15) + (uint32_t{b[i]} << 8 | b[i + 1])) & 0xFFFF;
    word(46, check);
    head += std::string("\xff\xef\x00\x3e" "DEPZ\0", 9) + std::string(reinterpret_cast<char *>(b), 48) + std::string(7, '\0');
  }
  return head + std::string("\xff\xda\x00\x02", 4) + std::string(12, 'x') + "\xff\xd9";
}

struct Frames final : depz::platform::CaptureStream {
  explicit Frames(std::vector<std::string> p) : pictures(std::move(p)) {}
  std::optional<depz::platform::StreamFrame> next(int32_t) override {
    if (at == pictures.size()) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      return std::nullopt;
    }
    depz::platform::StreamFrame f;
    f.payload = pictures[at];
    f.ts_ns = INT64_C(5000000000) + static_cast<int64_t>(at++) * 33'333'333;
    return f;
  }
  void close() override {}
  int32_t width() const noexcept override { return 2560; }
  int32_t height() const noexcept override { return 720; }
  std::string fourcc() const override { return "MJPG"; }
  const char *clock_domain() const noexcept override { return "windows_dshow"; }
  std::string trim_payload(std::string p) const override { return p; }
  std::vector<std::string> pictures;
  size_t at = 0;
};

struct Captured {
  std::vector<depz::recording::RecFrame> frames;
  int64_t lost = 0;
  bool active = false;
};
// A Varius of this firmware that sends these pictures (a stand-in stream).
depz::sources::CaptureOptions stand_in_options(const std::vector<Made> &made, std::optional<int64_t> firmware,
                                               std::function<void(const depz::recording::RecFrame &)> fanout) {
  depz::sources::CaptureOptions o;
  o.node = "0:none";
  o.camera_family = "varius";
  o.width = 2560;
  o.height = 720;
  o.frame_block = fb::family_of("varius", false, firmware);
  std::vector<std::string> pictures;
  for (const Made &m : made) pictures.push_back(picture(m));
  o.open_stream = [pictures](const depz::platform::StreamRequest &) { return std::make_unique<Frames>(pictures); };
  o.fanout = std::move(fanout);
  return o;
}

}  // namespace

TEST_CASE("a damaged header gives no block, or the block itself where the damage is elsewhere") {
  const std::string good = unhex(captures()["pictures"][1]["hex"].get<std::string>());
  const std::optional<fb::FrameBlock> truth = read(good);
  REQUIRE(truth);
  const size_t at = good.find(std::string("DEPZ\0", 5)) + 5;
  for (size_t n = 0; n <= good.size(); n++) {  // cut anywhere
    const auto got = read(good.substr(0, n));
    CHECK(got.has_value() == (n >= at + 48 + 7));  // whole segments only
  }
  for (size_t bit = 0; bit < 48 * 8; bit++) {  // each bit of the block
    std::string p = good;
    p[at + bit / 8] = static_cast<char>(p[at + bit / 8] ^ (1 << (bit % 8)));
    CHECK_FALSE(read(p));
  }
  std::mt19937 rng(20261231);
  const auto below = [&](size_t n) { return static_cast<size_t>(rng() % n); };
  int read_ok = 0, wrong = 0;
  for (int k = 0; k < 300000; k++) {
    std::string p = good;
    const size_t changes = 1 + below(8);
    for (size_t i = 0; i < changes; i++) {
      switch (below(5)) {
        case 0: p[below(p.size())] = static_cast<char>(rng()); break;
        case 1: p[below(std::min<size_t>(p.size(), 200))] = static_cast<char>(rng()); break;  // the segments' heads
        case 2: p.resize(1 + below(p.size())); break;
        case 3: p.erase(below(p.size()), below(64)); if (p.empty()) p = "\xff"; break;
        default: p.insert(below(p.size()), std::string(below(64), static_cast<char>(rng()))); break;
      }
    }
    const auto got = read(p);
    if (!got) continue;
    read_ok++;
    if (!same(*got, *truth)) wrong++;
  }
  CHECK(read_ok > 1000);
  CHECK(wrong <= 10);  // a check of 16 bits: one in 65536 of the blocks damaged at random has a right one
  for (int k = 0; k < 100000; k++) {  // noise
    std::string p(below(256), '\0');
    for (char &c : p) c = static_cast<char>(rng());
    if (p.size() > 2) p.replace(0, 2, "\xff\xd8");
    CHECK_FALSE(read(p));
  }
}

TEST_CASE("the block takes the place of the estimate; what the SDK's automatic compares stays") {
  const auto timer = [] {
    timing::FrameTimer t("varius", "MJPG", 720, true, int64_t{33333333}, timing::Platform::linux, "linux_monotonic");
    t.note_control("auto_exposure", 1, 0);
    t.note_control("power_line_frequency", 1, 0);
    t.note_control("exposure", 156, 0, true);
    t.note_control("gain", 20, 0, true);
    return t.frame(0, 1'000'000'000);
  };
  const timing::FrameTiming plain = timer();
  timing::FrameTimer t("varius", "MJPG", 720, true, int64_t{33333333}, timing::Platform::linux, "linux_monotonic");
  t.note_control("auto_exposure", 1, 0);
  t.note_control("power_line_frequency", 1, 0);
  t.note_control("exposure", 156, 0, true);
  t.note_control("gain", 20, 0, true);
  timing::OwnExposure own{2'000'000, 30'000, 7.0, timing::CameraFrameRecord{0, 99, 48, 802}};
  const timing::FrameTiming got = t.frame(0, 1'000'000'000, nullptr, std::nullopt, nullptr, &own);
  CHECK(got.exposure_ns == 2'000'000);
  CHECK(got.exposure_uncertainty_ns == 30'000);
  CHECK(got.gain == std::optional<double>(7.0));
  CHECK(got.exposure_end_ns == plain.exposure_end_ns);
  CHECK(got.exposure_start_ns + got.exposure_ns == plain.exposure_start_ns + plain.exposure_ns);
  CHECK(got.timestamp_uncertainty_ns == plain.timestamp_uncertainty_ns);
  REQUIRE(t.last_frame_record());
  CHECK(t.last_frame_record()->counter == 99);
  const auto setting = t.last_setting();
  REQUIRE(setting);
  CHECK(setting->first == plain.exposure_ns);
  CHECK(setting->second == 20.0);
  const timing::FrameTiming next = t.frame(1, 1'033'333'333);  // no block: as ever
  CHECK(next.exposure_ns == plain.exposure_ns);
  CHECK_FALSE(t.last_frame_record());
  t.note_missing(2);
  CHECK(t.frames_lost() == 2);
}

TEST_CASE("reading it costs nothing that can be measured in a frame") {
  std::string picture = unhex(captures()["pictures"][1]["hex"].get<std::string>());
  picture.resize(200000);
  const auto t0 = std::chrono::steady_clock::now();
  int64_t sum = 0;
  for (int k = 0; k < 2000; k++) sum += fb::of_jpeg(picture)->number & 1;
  const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / 2000;
  MESSAGE("one picture: " << ns << " ns (" << sum << ")");
  CHECK(sum >= 0);
#ifdef NDEBUG  // (a sanitizer's debug build takes its own time)
  CHECK(ns < 20000);
#endif
}

TEST_CASE("a live stream: exposure, gain and lost pictures by the blocks, only of a firmware that writes them") {
  const std::vector<Made> made = {{10}, {11}, {12, 240, 16}, {15}, {16, 120, 100, false}, {17, 120, 100, true, false}, {18}};
  const auto capture = [&](int64_t firmware) {
    std::mutex mu;
    std::condition_variable cv;
    Captured got;
    depz::sources::CameraCapture cap(stand_in_options(made, firmware, [&](const depz::recording::RecFrame &f) {
      const std::lock_guard<std::mutex> lock(mu);
      got.frames.push_back(f);
      cv.notify_all();
    }));
    cap.open();
    {
      std::unique_lock<std::mutex> lock(mu);
      REQUIRE(cv.wait_for(lock, std::chrono::seconds(20), [&] { return got.frames.size() == made.size(); }));
    }
    got.lost = cap.recording_stats()[1];
    got.active = cap.frame_records_active();
    cap.close();
    CHECK_FALSE(cap.frame_records_active());
    return got;
  };
  const Captured with = capture(6);
  const Captured without = capture(5);
  CHECK(with.active);
  CHECK_FALSE(without.active);
  CHECK(with.lost == 2);  // 13 and 14: this system does not count the camera's pictures
  CHECK(without.lost == 0);
  const std::vector<std::optional<int64_t>> lines = {120, 120, 240, 120, std::nullopt, std::nullopt, 120};
  for (size_t k = 0; k < made.size(); k++) {
    CAPTURE(k);
    const auto &a = with.frames[k], &b = without.frames[k];
    REQUIRE(a.timing);
    REQUIRE(b.timing);
    CHECK(a.payload == b.payload);
    CHECK(a.sequence == b.sequence);
    CHECK_FALSE(b.record);
    CHECK_FALSE(b.timing->gain);
    CHECK(a.record.has_value() == lines[k].has_value());
    if (lines[k]) {
      CHECK(a.timing->exposure_ns == (*lines[k] == 120 ? 4'986'667 : 9'973'333));
      CHECK(a.timing->gain == std::optional<double>(*lines[k] == 120 ? 40.0 : 0.0));
      CHECK(a.record->exposure_lines == *lines[k]);
      CHECK(a.record->counter == made[k].number);
    } else {  // as without the block
      CHECK(a.timing->exposure_ns == b.timing->exposure_ns);
      CHECK(a.timing->exposure_uncertainty_ns == b.timing->exposure_uncertainty_ns);
      CHECK_FALSE(a.timing->gain);
    }
  }
}

TEST_CASE("a replay reads the blocks of a recording made without them; what a recording says itself stays") {
  using namespace depz::recording;
  const fs::path path = fs::temp_directory_path() /
                        ("depz-unit-frame-block-" + std::to_string(std::random_device{}()) + ".mkv");
  // the number stands still at picture 4: its event was missed, this picture and the next four are not believed
  std::vector<Made> made;
  for (uint32_t k = 0; k < 14; k++) made.push_back({k == 4 ? 103 : 100 + k, static_cast<uint16_t>(k < 12 ? 120 : 240)});
  made[1].with = false;
  const auto play = [&](std::optional<int> firmware, bool record_at_2, const std::vector<int64_t> &order) {
    RecorderOptions o;
    o.path = path.string();
    o.width = 2560;
    o.height = 720;
    o.camera = ojson{{"serial", "RRX6L1PSJ4"}, {"name", "DEPZ Varius"}};
    if (firmware) o.camera["firmware"] = *firmware;
    o.t0_host = [] { return std::optional<int64_t>(1); };
    o.capture_mode = "1280x720@30/MJPG/stereo";
    Recorder rec(o);
    rec.start();
    for (size_t k = 0; k < made.size(); k++) {
      RecFrame f;
      f.payload = picture(made[k]);
      f.pts_us = static_cast<int64_t>(k) * 33'333;
      f.sequence = static_cast<int64_t>(k) + 1;
      timing::FrameTiming t;
      t.exposure_start_ns = 1'000'000'000 + static_cast<int64_t>(k) * 33'333'333;
      t.exposure_ns = 16'000'000;
      t.exposure_uncertainty_ns = 16'000'000;
      t.exposure_end_ns = t.exposure_start_ns + 46'000'000;
      t.clock_domain = "linux_monotonic";
      t.time_source = "device_clock";
      t.rows = 720;
      f.timing = t;
      if (record_at_2 && k == 2) f.record = timing::CameraFrameRecord{2, 102, 385, 802};
      rec.feed(f);
    }
    rec.wait_idle();
    REQUIRE_FALSE(rec.stop().error);
    ReplayOptions ro;
    ro.realtime = ro.loop = ro.pace = false;
    Replay r(path.string(), ro);
    r.open();
    std::vector<ReplayFrame> out;
    for (const int64_t at : order) {
      if (at >= 0) r.seek_frame(at);
      auto f = r.grab(1000);
      REQUIRE(f);
      REQUIRE(f->timing);
      out.push_back(std::move(*f));
    }
    r.close();
    std::error_code ec;
    fs::remove(path, ec);
    return out;
  };
  const std::vector<int64_t> straight(14, -1);
  const auto frames = play(8, true, straight);
  for (size_t k = 0; k < frames.size(); k++) {
    CAPTURE(k);
    const timing::FrameTiming &t = *frames[k].timing;
    CHECK(t.exposure_end_ns == 1'046'000'000 + static_cast<int64_t>(k) * 33'333'333);
    CHECK(t.exposure_start_ns + t.exposure_ns == 1'016'000'000 + static_cast<int64_t>(k) * 33'333'333);
    if (k == 1 || k == 2 || (k >= 4 && k <= 8)) {
      CHECK(t.exposure_ns == 16'000'000);
      CHECK_FALSE(t.gain);
      CHECK(frames[k].record.has_value() == (k == 2));
    } else {
      CHECK(t.exposure_ns == (k < 12 ? 4'986'667 : 9'973'333));
      CHECK(t.gain == std::optional<double>(40.0));
      REQUIRE(frames[k].record);
      CHECK(frames[k].record->counter == 100 + static_cast<int64_t>(k));
    }
  }
  std::vector<int64_t> jumps;  // each picture by a seek: the same answers
  for (const int64_t k : {13, 6, 4, 9, 8, 0, 5, 3, 12}) jumps.push_back(k);
  const auto sought = play(8, true, jumps);
  for (size_t i = 0; i < jumps.size(); i++) {
    CAPTURE(jumps[i]);
    CHECK(sought[i].timing->exposure_ns == frames[static_cast<size_t>(jumps[i])].timing->exposure_ns);
  }
  for (const auto firmware : {std::optional<int>(5), std::optional<int>()})
    for (const auto &f : play(firmware, false, straight)) {
      CHECK(f.timing->exposure_ns == 16'000'000);
      CHECK_FALSE(f.record);
    }
}
