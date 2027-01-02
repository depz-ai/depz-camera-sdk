// SPDX-License-Identifier: Apache-2.0
//
// The realtime replay's pump and a pause that lands while it makes a frame. A pause() after the pump's
// pause check, while it turns the packet
// into a frame, must not let that frame into the slot pause() emptied: it is held until
// resume(), then it is the first frame out. The pause is made inside that window
// deterministically, through the Replay's unit-test seam (set_test_frame_made).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "recording/replay.hpp"

namespace fs = std::filesystem;
using namespace depz::recording;

namespace {

std::string recording(const char *name) {
  const char *env = std::getenv("DEPZ_CONTRACTS_DIR");
  REQUIRE(env != nullptr);
  return (fs::path(env) / "recording" / name).string();
}

bool within(int ms, const std::function<bool()> &condition) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
  while (!condition()) {
    if (std::chrono::steady_clock::now() > end) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
  }
  return true;
}

}  // namespace

TEST_CASE("a pause while the pump makes a frame holds that frame: after resume it is the first out") {
  ReplayOptions o;
  o.realtime = true;
  o.loop = false;
  o.pace = false;
  Replay r(recording("tiny_stereo.mkv"), o);
  std::mutex m;
  std::vector<int64_t> made, dispatched;
  size_t at_pause = 0;
  std::atomic<bool> paused_in_window{false};
  r.set_test_frame_made([&](int64_t idx) {  // the pump thread, in the window
    size_t n;
    {
      std::lock_guard<std::mutex> lock(m);
      made.push_back(idx);
      n = made.size();
    }
    if (n == 3) {
      r.pause();  // after the pump's pause check, before the slot
      {
        std::lock_guard<std::mutex> lock(m);
        at_pause = dispatched.size();
      }
      paused_in_window = true;
    }
  });
  REQUIRE(r.set_fanout([&](const ReplayFrame &f) {  // what reaches the slot
    std::lock_guard<std::mutex> lock(m);
    dispatched.push_back(f.source_frame_idx);
  }));
  r.open();
  REQUIRE(r.frame_count() > 3);
  REQUIRE(within(5000, [&] { return paused_in_window.load(); }));
  CHECK(r.is_paused());
  CHECK_FALSE(r.grab(300).has_value());  // nothing after the pause
  CHECK_FALSE(r.grab(300).has_value());
  {
    std::lock_guard<std::mutex> lock(m);
    CHECK(dispatched.size() == at_pause);  // the frame was held, not dispatched
  }
  r.resume();
  REQUIRE(within(5000, [&] {
    std::lock_guard<std::mutex> lock(m);
    return dispatched.size() > at_pause;
  }));
  {
    std::lock_guard<std::mutex> lock(m);
    CHECK(dispatched[at_pause] == made[2]);  // the held frame comes first
  }
  r.close();
}

TEST_CASE("the pump counts every frame and each one nobody took before the next came as dropped") {
  // The pump's counts (a full slot is a drop): a realtime replay nobody reads, to its end - every frame
  // read, all but the last dropped.
  ReplayOptions o;
  o.realtime = true;
  o.loop = false;
  o.pace = false;
  Replay r(recording("tiny_stereo.mkv"), o);
  r.open();
  const auto n = static_cast<int64_t>(r.frame_count());
  REQUIRE(n > 2);
  REQUIRE(within(5000, [&] { return r.at_eof(); }));
  const auto c = r.counts();
  CHECK(c[0] == n);
  CHECK(c[1] == n - 1);
  r.close();
}

TEST_CASE("a slot drained before each next frame drops none") {
  // No drops when the reader keeps up, without a clock: through the seam, the frame before each new one is
  // taken out of the slot (the pump has put it
  // there; the new one is made but not yet in it), so no frame finds the slot full.
  ReplayOptions o;
  o.realtime = true;
  o.loop = false;
  o.pace = false;
  Replay r(recording("tiny_stereo.mkv"), o);
  std::atomic<int64_t> taken{0}, made{0};
  r.set_test_frame_made([&](int64_t) {
    if (made++ > 0 && r.grab(0).has_value()) taken++;  // the previous frame, still in the slot
  });
  r.open();
  const auto n = static_cast<int64_t>(r.frame_count());
  REQUIRE(n > 2);
  REQUIRE(within(5000, [&] { return r.at_eof(); }));
  CHECK(taken.load() == n - 1);
  const auto c = r.counts();
  CHECK(c[0] == n);
  CHECK(c[1] == 0);
  r.close();
}

TEST_CASE("a frame has the calibration and settings of its own time, whatever the pump has read since") {
  // tiny_stereo.mkv: a calibration packet at the first frame, the third and the last. The loop rewinds
  // as soon as the last frame is out: the replay is then at the first packet again.
  ReplayOptions o;
  o.realtime = true;
  o.loop = true;
  o.pace = false;
  Replay r(recording("tiny_stereo.mkv"), o);
  std::mutex m;
  std::vector<std::pair<int64_t, int64_t>> epochs;  // (frame, its packet), taken when the next is made
  r.set_test_frame_made([&](int64_t) {
    if (auto f = r.grab(0)) {
      std::lock_guard<std::mutex> lock(m);
      epochs.emplace_back(f->source_frame_idx, f->epoch.index);
    }
  });
  r.open();
  REQUIRE(within(5000, [&] {
    std::lock_guard<std::mutex> lock(m);
    return epochs.size() >= 13;
  }));
  r.close();
  REQUIRE(r.calibration_history().size() == 3);
  std::lock_guard<std::mutex> lock(m);
  for (const auto &[frame, index] : epochs) {
    INFO("frame ", frame);
    const int64_t packet = frame >= 5 ? 2 : frame >= 2 ? 1 : 0;
    // (a packet that repeats the base calibration is the base: -1)
    if (packet == 0) CHECK(index <= 0);
    else CHECK(index == packet);
  }
}

TEST_CASE("a realtime replay whose file is cut while it plays: grab gives the error, the process goes on") {
  const fs::path copy = fs::temp_directory_path() / ("depz_replay_cut_" + std::to_string(std::rand()) + ".mkv");
  fs::copy_file(recording("tiny_stereo.mkv"), copy, fs::copy_options::overwrite_existing);
  ReplayOptions o;
  o.realtime = true;
  o.loop = true;
  o.pace = false;
  Replay r(copy.string(), o);
  r.set_test_frame_made([&](int64_t idx) {
    if (idx == 0) fs::resize_file(copy, 1000);  // (what the reader has buffered may still come)
  });
  r.open();
  std::string error;
  REQUIRE(within(5000, [&] {
    try {
      r.grab(10);
    } catch (const std::exception &e) {
      error = e.what();
    }
    return !error.empty();
  }));
  CHECK(error.find("cannot read") != std::string::npos);
  r.close();
  fs::remove(copy);
}

TEST_CASE("a paced replay woken late keeps the recorded gap to the next frame") {
  // A paced replay woken late keeps the recorded gap to the next frame: pacing is a ceiling, never a burst -
  // a frame whose wait wakes late is the new anchor, so
  // the next frame still comes its recorded gap after it (on the old anchor it was due at
  // once, back to back with the late one, and drop-to-latest took the late one from a reader
  // that keeps up). On a fake clock through the Replay's seam: a sleep advances it at once,
  // the first one oversleeps 60 ms; no wall time involved.
  ReplayOptions o;
  o.realtime = true;
  o.loop = false;
  o.pace = true;
  Replay r(recording("tiny_stereo.mkv"), o);
  std::mutex m;
  int64_t now = 1000000000000;
  int64_t extra = 60000000;
  r.set_test_clock(
      [&] {
        std::lock_guard<std::mutex> lock(m);
        return now;
      },
      [&](int64_t ns) {
        std::lock_guard<std::mutex> lock(m);
        now += (extra != 0 ? 33000000 : ns) + extra;  // (macOS asks for the 33 ms by halves)
        extra = 0;
      });
  std::vector<std::pair<int64_t, int64_t>> out;  // (pts_us, the clock when it went out)
  REQUIRE(r.set_fanout([&](const ReplayFrame &f) {
    std::lock_guard<std::mutex> lock(m);
    out.emplace_back(f.pts_us, now);
  }));
  r.open();
  REQUIRE(within(30000, [&] { return r.at_eof(); }));
  r.close();
  std::lock_guard<std::mutex> lock(m);
  std::vector<int64_t> pts;
  for (const auto &e : out) pts.push_back(e.first);
  CHECK(pts == std::vector<int64_t>{0, 33000, 67000, 100000, 600000, 667000});
  REQUIRE(out.size() == 6);
  std::vector<int64_t> gaps;
  for (size_t i = 1; i < out.size(); i++) gaps.push_back(out[i].second - out[i - 1].second);
  CHECK(gaps[0] >= 33000000 + 59000000);            // the first paced frame overslept 60 ms
  CHECK(std::llabs(gaps[1] - 34000000) < 1000000);  // the next one its recorded 34 ms after it, not at once
  // every gap of this recording is at least 33 ms (the one across its recorded pause skips
  // the pause: 100000 -> 600000 plays 33 ms apart)
  for (int64_t g : gaps) CHECK(g >= 32000000);
}

TEST_CASE("a paced replay whose frame is made late keeps the recorded gap to the next frame") {
  // A paced replay late in making a frame keeps the recorded gap to the next one:
  // the wait ends on time, then making the frame takes long (reading it, the fan-out's
  // callback waiting for the GIL, a descheduled thread). The frame that goes out late is the
  // new anchor (Replay::paced_out_locked); anchored when the wait ended, the next frame was
  // due at once, back to back with it. On a fake clock through the Replay's seams: a sleep
  // advances it exactly, the second frame's making 60 ms; no wall time involved.
  ReplayOptions o;
  o.realtime = true;
  o.loop = false;
  o.pace = true;
  Replay r(recording("tiny_stereo.mkv"), o);
  std::mutex m;
  int64_t now = 1000000000000;
  int made = 0;
  r.set_test_clock(
      [&] {
        std::lock_guard<std::mutex> lock(m);
        return now;
      },
      [&](int64_t ns) {
        std::lock_guard<std::mutex> lock(m);
        now += ns;
      });
  r.set_test_frame_made([&](int64_t) {
    std::lock_guard<std::mutex> lock(m);
    if (++made == 2) now += 60000000;
  });
  std::vector<std::pair<int64_t, int64_t>> out;  // (pts_us, the clock when it went out)
  REQUIRE(r.set_fanout([&](const ReplayFrame &f) {
    std::lock_guard<std::mutex> lock(m);
    out.emplace_back(f.pts_us, now);
  }));
  r.open();
  REQUIRE(within(30000, [&] { return r.at_eof(); }));
  r.close();
  std::lock_guard<std::mutex> lock(m);
  std::vector<int64_t> pts;
  for (const auto &e : out) pts.push_back(e.first);
  CHECK(pts == std::vector<int64_t>{0, 33000, 67000, 100000, 600000, 667000});
  REQUIRE(out.size() == 6);
  std::vector<int64_t> gaps;
  for (size_t i = 1; i < out.size(); i++) gaps.push_back(out[i].second - out[i - 1].second);
  CHECK(gaps[0] >= 33000000 + 59000000);            // the second frame went out 60 ms late
  CHECK(std::llabs(gaps[1] - 34000000) < 1000000);  // the next one its recorded 34 ms after it, not at once
  for (int64_t g : gaps) CHECK(g >= 32000000);
}

TEST_CASE("sleeps that end late do not slow a paced replay down") {
  // Every sleep 10 ms too long, as on macOS and (up to 15.6 ms) Windows: each frame goes out at
  // most that late, the lateness never adds up, over the loop's wrap neither. On a fake clock.
  ReplayOptions o;
  o.realtime = true;
  o.loop = true;
  o.pace = true;
  Replay r(recording("tiny_stereo.mkv"), o);
  std::mutex m;
  int64_t now = 1000000000000;
  r.set_test_clock(
      [&] {
        std::lock_guard<std::mutex> lock(m);
        return now;
      },
      [&](int64_t ns) {
        std::lock_guard<std::mutex> lock(m);
        now += ns + 10000000;
      });
  std::vector<int64_t> out;  // the clock when each frame went out
  REQUIRE(r.set_fanout([&](const ReplayFrame &) {
    std::lock_guard<std::mutex> lock(m);
    out.push_back(now);
  }));
  r.open();
  REQUIRE(within(30000, [&] {
    std::lock_guard<std::mutex> lock(m);
    return out.size() >= 60;
  }));
  const std::vector<int64_t> pts = r.frame_pts();
  r.close();
  std::lock_guard<std::mutex> lock(m);
  REQUIRE(pts.size() == 6);
  // One pass: 33 + 34 + 33 + 33.333 (one frame across the recorded pause) + 67 ms, then the mean interval.
  const int64_t pass = 200333000 + (pts.back() - pts.front()) / 5 * 1000;
  for (size_t i = 6; i < 60; i++) {
    CAPTURE(i);
    CHECK(std::llabs(out[i] - out[i % 6] - static_cast<int64_t>(i / 6) * pass) <= 11000000);
  }
  for (size_t i = 1; i < 60; i++) CHECK(out[i] - out[i - 1] >= 16000000);  // never two at once
}

TEST_CASE("a paced replay wakes on time for its frames") {
  // On the real clock: how late the last sleep before each frame ended (the making of the frame comes after it).
  // macOS woke the pump up to 10 ms late (common/wake_on_time.hpp).
  ReplayOptions o;
  o.realtime = true;
  o.loop = false;
  o.pace = true;
  std::vector<int64_t> late;  // us
  for (int pass = 0; pass < 4; pass++) {
    Replay r(recording("tiny_stereo.mkv"), o);
    std::mutex m;
    std::optional<int64_t> woken;
    r.set_test_clock(
        [] {
          return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
              .count();
        },
        [&](int64_t ns) {
          const auto t = std::chrono::steady_clock::now();
          Replay::sleep_ns(ns);
          const auto took = std::chrono::steady_clock::now() - t;
          std::lock_guard<std::mutex> lock(m);
          woken = std::chrono::duration_cast<std::chrono::microseconds>(took).count() - ns / 1000;
        });
    REQUIRE(r.set_fanout([&](const ReplayFrame &) {
      std::lock_guard<std::mutex> lock(m);
      if (woken) late.push_back(*woken);
      woken.reset();
    }));
    r.open();
    REQUIRE(within(30000, [&] { return r.at_eof(); }));
    r.close();
  }
  REQUIRE(late.size() >= 16);  // 5 of a pass's 6 frames are waited for
  std::sort(late.begin(), late.end());
  MESSAGE("late by " << late[late.size() / 2] << " us (median), " << late.back() << " at most");
  CHECK(late[late.size() / 4] < 3000);  // the best quarter: the machine may be busy
}

#ifdef _WIN32
TEST_CASE("the pacing's sleep on Windows does not wait for the timer tick") {
  std::vector<int64_t> took;
  for (int i = 0; i < 41; i++) {
    const auto t = std::chrono::steady_clock::now();
    Replay::sleep_ns(5000000);
    took.push_back(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - t).count());
  }
  std::sort(took.begin(), took.end());
  CHECK(took[20] >= 4900);
  CHECK(took[20] < 8000);  // std::this_thread::sleep_for: about 15000
}
#endif

TEST_CASE("a seek at the moment a replay ends is not lost") {
  // a seek while the end is noticed is not lost
  ReplayOptions o;
  o.realtime = true;
  o.loop = false;
  o.pace = false;
  Replay r(recording("tiny_stereo.mkv"), o);
  std::atomic<bool> at_the_last{false};
  std::atomic<int64_t> last{-1};
  r.set_test_frame_made([&](int64_t idx) {  // the pump, with the last frame in its hands
    if (idx == last && at_the_last.exchange(false)) r.seek_relative_us(0);
  });
  r.open();
  last = static_cast<int64_t>(r.frame_count()) - 1;
  std::vector<int64_t> pts = r.frame_pts();
  for (int64_t &t : pts) t -= r.frame_pts().front();
  auto soon = [](const std::function<bool()> &condition) {  // looked at without a pause: the moment matters
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (!condition()) {
      if (std::chrono::steady_clock::now() > end) return false;
      std::this_thread::yield();
    }
    return true;
  };
  auto next = [&]() -> int64_t {
    std::optional<ReplayFrame> f;
    const bool came = within(5000, [&] { return (f = r.grab(50)).has_value(); });
    return came ? f->source_frame_idx : -1;
  };
  r.pause();  // every round begins paused: the pump waits behind the frame of its seek
  for (int i = 0; i < 300; i++) {
    CAPTURE(i);
    r.seek_relative_us(pts[pts.size() - 2]);
    at_the_last = i % 3 == 0;
    r.resume();
    if (i % 3 == 0) {
      REQUIRE(soon([&] { return !at_the_last; }));  // (a grab here could take the frame looked for)
    } else if (i % 3 == 1) {  // as soon as it says so
      REQUIRE(soon([&] { return r.at_eof(); }));
      r.seek_relative_us(0);
    } else {  // about then
      for (int k = 0; k < i; k++) std::this_thread::yield();
      r.seek_relative_us(0);
    }
    REQUIRE(next() >= 0);
    r.pause();
    r.seek_relative_us(0);  // paused: the frame it lands on
    REQUIRE(next() == 0);
    CHECK_FALSE(r.at_eof());
  }
  // to the last frame while it plays: that frame comes, then the end
  int lost = 0;
  for (int i = 0; i < 2000; i++) {
    r.pause();
    r.seek_relative_us(0);
    REQUIRE(next() == 0);
    r.resume();
    r.seek_relative_us(pts.back());
    int64_t seen = -1;
    while (seen != last) {
      const auto f = r.grab(100);
      if (!f) break;
      seen = f->source_frame_idx;
    }
    if (seen != last) lost++;
  }
  CHECK(lost == 0);
  r.close();
}

namespace {

// A paced replay that is held at its first frame, by the fan-out callback as a SLAM session does it.
struct Held {
  static constexpr int64_t kSecond = 1000000000;
  std::mutex m;
  int64_t now = 1000 * kSecond;             // the pacing clock: a sleep advances it at once
  std::vector<std::pair<int64_t, int64_t>> out;  // (source_frame_idx, the clock when it went out)
  std::vector<std::string> said;
  int first_holds = 1;
  std::chrono::milliseconds limit{60000};
  Replay r;

  Held() : r(recording("tiny_stereo.mkv"), options(), [this](int, const std::string &what) {
    std::lock_guard<std::mutex> lock(m);
    said.push_back(what);
  }) {
    r.set_test_clock(
        [this] {
          std::lock_guard<std::mutex> lock(m);
          return now;
        },
        [this](int64_t ns) {
          std::lock_guard<std::mutex> lock(m);
          now += ns;
        });
    REQUIRE(r.set_fanout([this](const ReplayFrame &f) {
      std::lock_guard<std::mutex> lock(m);
      if (out.empty())
        for (int k = 0; k < first_holds; k++) r.hold(limit);
      out.emplace_back(f.source_frame_idx, now);
    }));
  }
  static ReplayOptions options() {
    ReplayOptions o;
    o.realtime = true;
    o.loop = false;
    o.pace = true;
    return o;
  }
  size_t count() {
    std::lock_guard<std::mutex> lock(m);
    return out.size();
  }
  void stays(size_t n) {  // nothing more comes
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    CHECK(count() == n);
  }
};

}  // namespace

TEST_CASE("a held replay stands at the frame it is at, and goes on at the recorded pace") {
  Held h;
  h.first_holds = 2;
  h.r.open();
  REQUIRE(within(5000, [&] { return h.count() == 1; }));
  h.stays(1);
  CHECK_FALSE(h.r.is_paused());  // it is no pause
  CHECK_FALSE(h.r.at_eof());
  {
    std::lock_guard<std::mutex> lock(h.m);
    h.now += 5 * Held::kSecond;  // five seconds held
  }
  h.r.release();
  h.stays(1);  // the other one still holds it
  h.r.release();
  REQUIRE(within(10000, [&] { return h.r.at_eof(); }));
  const size_t all = h.r.frame_pts().size();
  h.r.close();
  REQUIRE(h.out.size() == all);
  for (size_t k = 0; k < all; k++) CHECK(h.out[k].first == int64_t(k));
  for (size_t k = 2; k < all; k++) CHECK(h.out[k].second - h.out[k - 1].second >= 32000000);  // no burst
  CHECK(h.said.empty());
}

TEST_CASE("a pause and a hold do not end each other") {
  Held h;
  h.r.open();
  REQUIRE(within(5000, [&] { return h.count() == 1; }));
  h.r.pause();
  h.r.resume();
  h.stays(1);  // a resume ends the pause only
  h.r.pause();
  h.r.release();
  h.stays(1);  // a release ends the hold only
  CHECK(h.r.is_paused());
  h.r.resume();
  CHECK(within(10000, [&] { return h.r.at_eof(); }));
  h.r.close();
}

TEST_CASE("a held replay shows the frame a seek lands on, and closes") {
  Held h;
  h.r.open();
  REQUIRE(within(5000, [&] { return h.count() == 1; }));
  h.r.seek_relative_us(100000);
  REQUIRE(within(5000, [&] { return h.count() == 2; }));
  CHECK(h.out[1].first == 3);
  h.stays(2);
  h.r.close();
  h.r.release();  // late: nothing to hold any more
}

TEST_CASE("a hold that nobody releases ends at its limit, and the log says so once") {
  Held h;
  h.limit = std::chrono::milliseconds(300);
  h.r.open();
  REQUIRE(within(10000, [&] { return h.r.at_eof(); }));
  h.r.close();
  CHECK(h.out.size() == h.r.frame_pts().size());
  REQUIRE(h.said.size() == 1);
  CHECK(h.said[0].find("plays on") != std::string::npos);
  h.r.release();
}
