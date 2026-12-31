// SPDX-License-Identifier: Apache-2.0
//
// The source's pump through the C ABI, generic over the kinds (sources.h: depz_source_stats,
// _pump_stats, _anchors, _add_fanout / _remove_fanout): a live camera (the source's stand_in
// seam), a recording replayed realtime and every frame, a program's own source. Each case
// mirrors the reference's FrameSource / PumpedSource / CameraSource / MkvSource behaviour.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <depz/depz.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// the source's stand_in seam (a live camera without a device): internal
#include "base/objects.hpp"
#include "cameras/camera_specs.hpp"
#include "platform/capture_stream.hpp"
#include "common/closed.hpp"
#include "sources/camera_capture.hpp"

namespace fs = std::filesystem;

namespace {

std::string recording(const char *name) {
  const char *env = std::getenv("DEPZ_CONTRACTS_DIR");
  REQUIRE(env != nullptr);
  return (fs::path(env) / "recording" / name).string();
}

struct Context {
  depz_context *ctx = nullptr;
  Context() { REQUIRE(depz_context_create(nullptr, &ctx) == DEPZ_OK); }
  ~Context() { depz_context_release(ctx); }
};

depz_source *replay(depz_context *ctx, const std::string &path, depz_replay_mode mode) {
  depz_replay_options_t o;
  depz_replay_options_init(&o);
  o.replay_mode = mode;
  o.pace_playback = DEPZ_SWITCH_OFF;
  depz_source *s = nullptr;
  REQUIRE(depz_source_create_recording(ctx, path.c_str(), &o, &s) == DEPZ_OK);
  return s;
}

template <typename F>
bool reached(F done, int deadline_ms = 30000) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(deadline_ms);
  while (!done()) {
    if (std::chrono::steady_clock::now() > end) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  return true;
}

depz_source_stats_t stats(const depz_source *s) {
  depz_source_stats_t v{};
  v.struct_size = sizeof v;
  REQUIRE(depz_source_stats(s, &v) == DEPZ_OK);
  return v;
}

depz_source_anchors_t anchors(const depz_source *s) {
  depz_source_anchors_t v{};
  v.struct_size = sizeof v;
  REQUIRE(depz_source_anchors(s, &v) == DEPZ_OK);
  return v;
}

std::pair<int64_t, int64_t> pump(depz_source *s) {
  int64_t g = -7, d = -7;
  REQUIRE(depz_source_pump_stats(s, &g, &d) == DEPZ_OK);
  return {g, d};
}

// What a fan-out saw: (tag, source_frame_index or pts_us), in call order.
struct Seen {
  std::mutex mu;
  std::vector<std::pair<std::string, int64_t>> calls;
  std::atomic<int> n{0};
  void add(const std::string &tag, int64_t v) {
    std::lock_guard<std::mutex> lock(mu);
    calls.emplace_back(tag, v);
    n++;
  }
  std::vector<int64_t> of(const std::string &tag) {
    std::lock_guard<std::mutex> lock(mu);
    std::vector<int64_t> out;
    for (const auto &c : calls)
      if (c.first == tag) out.push_back(c.second);
    return out;
  }
};

int64_t index_of(const depz_frame *f) {
  depz_frame_info_t fi{};
  fi.struct_size = sizeof fi;
  REQUIRE(depz_frame_info(f, &fi) == DEPZ_OK);
  return fi.source_frame_index;
}

depz_replay_info_t replay_info(const depz_source *s) {
  depz_replay_info_t r{};
  r.struct_size = sizeof r;
  REQUIRE(depz_source_replay_info(s, &r) == DEPZ_OK);
  return r;
}

}  // namespace

TEST_CASE("null arguments are refused") {
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"), DEPZ_REPLAY_REALTIME);
  depz_source_stats_t st{};
  st.struct_size = sizeof st;
  depz_source_anchors_t an{};
  an.struct_size = sizeof an;
  auto fn = [](void *, depz_frame *) -> depz_status { return DEPZ_OK; };
  CHECK(depz_source_stats(nullptr, &st) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_source_stats(s, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_source_anchors(nullptr, &an) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_source_anchors(s, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_source_pump_stats(nullptr, nullptr, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_source_add_fanout(nullptr, fn, nullptr, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_source_add_fanout(s, nullptr, nullptr, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_source_remove_fanout(nullptr, fn, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_source_remove_fanout(s, nullptr, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_source_remove_fanout(s, fn, nullptr) == DEPZ_OK);  // not registered: nothing
  depz_source_release(s);
}

// MkvSource: _pump_runs = realtime; get_pump_stats of PumpedSource; t0_* ints from the tags;
// stats() FrameSource's (no counters). test_mkv_source.py, test_pumped_source.py.
TEST_CASE("an every-frame recording: no pump (1, 0 per call), fans_out 0, its anchors, no counters") {
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"), DEPZ_REPLAY_EVERY_FRAME);
  depz_source_anchors_t a = anchors(s);  // before open: 0, as MkvSource's ints
  CHECK(a.has_t0_monotonic == 1);
  CHECK(a.t0_monotonic_ns == 0);
  CHECK(a.has_t0_utc == 1);
  CHECK(a.t0_utc_ns == 0);
  Seen seen;
  int32_t fans_out = -1;
  auto fn = [](void *u, depz_frame *f) -> depz_status {
    static_cast<Seen *>(u)->add("x", index_of(f));
    return DEPZ_OK;
  };
  REQUIRE(depz_source_add_fanout(s, fn, &seen, &fans_out) == DEPZ_OK);
  CHECK(fans_out == 0);  // registered, never called
  REQUIRE(depz_source_open(s) == DEPZ_OK);
  a = anchors(s);
  CHECK(a.t0_monotonic_ns == 1'500'000'000);           // T0_HOST_NS
  CHECK(a.t0_utc_ns == 1'796'256'000'450'000'000);     // T0_UTC_NS
  int frames = 0;
  for (;;) {
    depz_frame *f = nullptr;
    const depz_status st = depz_source_grab(s, 2000, &f);
    if (st != DEPZ_OK) break;
    depz_frame_release(f);
    frames++;
  }
  CHECK(frames == 6);
  CHECK(seen.n.load() == 0);
  CHECK(pump(s) == std::pair<int64_t, int64_t>{1, 0});
  CHECK(pump(s) == std::pair<int64_t, int64_t>{1, 0});  // per call, not per frame
  CHECK(depz_source_pump_stats(s, nullptr, nullptr) == DEPZ_OK);
  const depz_source_stats_t st = stats(s);
  CHECK(st.frames_captured == 0);
  CHECK(st.frames_lost == 0);
  CHECK(st.packets_without_time == 0);
  CHECK(st.frames_skipped_at_start == 0);
  REQUIRE(depz_source_remove_fanout(s, fn, &seen) == DEPZ_OK);
  depz_source_release(s);
}

// PumpedSource._fan_out: every frame the pump reads, before drop-to-latest, in the order
// added; one that raises is logged and skipped (test_pumped_source.py); add/remove while
// it runs: the reference copies the list per frame (the next frame sees the change).
TEST_CASE("a realtime recording fans out every frame in order; changes from inside a callback") {
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"), DEPZ_REPLAY_REALTIME);
  struct State {
    Seen seen;
    depz_source *s = nullptr;
    std::atomic<int> unavailable{0};
    std::atomic<int64_t> payload_bytes{-1};
  } st;
  st.s = s;
  static depz_source_fanout_fn later = [](void *u, depz_frame *f) -> depz_status {
    static_cast<State *>(u)->seen.add("later", index_of(f));
    return DEPZ_OK;
  };
  // "first": at frame 1 adds "later" and removes itself
  static depz_source_fanout_fn first = [](void *u, depz_frame *f) -> depz_status {
    auto *x = static_cast<State *>(u);
    const int64_t i = index_of(f);
    x->seen.add("first", i);
    depz_image_t img{};
    img.struct_size = sizeof img;
    if (depz_frame_image(f, DEPZ_IMAGE_RAW, &img) == DEPZ_E_UNAVAILABLE) x->unavailable++;
    const void *data = nullptr;
    size_t size = 0;
    if (depz_frame_payload(f, &data, &size) == DEPZ_OK && data != nullptr) x->payload_bytes = static_cast<int64_t>(size);
    if (i == 1) {
      int32_t fo = -1;
      CHECK(depz_source_add_fanout(x->s, later, x, &fo) == DEPZ_OK);
      CHECK(fo == 1);
      CHECK(depz_source_remove_fanout(x->s, first, x) == DEPZ_OK);
    }
    return DEPZ_OK;
  };
  static depz_source_fanout_fn failing = [](void *u, depz_frame *f) -> depz_status {
    static_cast<State *>(u)->seen.add("failing", index_of(f));
    return DEPZ_E_IO_ERROR;  // logged; the frame goes on
  };
  static depz_source_fanout_fn last = [](void *u, depz_frame *f) -> depz_status {
    static_cast<State *>(u)->seen.add("last", index_of(f));
    return DEPZ_OK;
  };
  int32_t fans_out = -1;
  REQUIRE(depz_source_add_fanout(s, first, &st, &fans_out) == DEPZ_OK);
  CHECK(fans_out == 1);  // a realtime replay has a pump, open or not
  REQUIRE(depz_source_add_fanout(s, failing, &st, nullptr) == DEPZ_OK);
  REQUIRE(depz_source_add_fanout(s, last, &st, nullptr) == DEPZ_OK);
  CHECK(pump(s) == std::pair<int64_t, int64_t>{0, 0});  // a pump, none read yet
  REQUIRE(depz_source_open(s) == DEPZ_OK);
  REQUIRE(reached([&] { return replay_info(s).at_eof == 1 && st.seen.of("last").size() == 6; }));
  const std::vector<int64_t> all = {0, 1, 2, 3, 4, 5};
  CHECK(st.seen.of("first") == std::vector<int64_t>{0, 1});
  CHECK(st.seen.of("failing") == all);
  CHECK(st.seen.of("last") == all);
  CHECK(st.seen.of("later") == std::vector<int64_t>{2, 3, 4, 5});  // from the next frame
  {
    // per frame, in the order added (the added one after those there before)
    std::lock_guard<std::mutex> lock(st.seen.mu);
    std::vector<std::string> frame2;
    for (const auto &cl : st.seen.calls)
      if (cl.second == 2) frame2.push_back(cl.first);
    CHECK(frame2 == std::vector<std::string>{"failing", "last", "later"});
  }
  CHECK(st.unavailable.load() == 2);    // no pictures in a fanned-out frame
  CHECK(st.payload_bytes.load() > 0);   // its bytes
  // the pump read every frame; nobody grabbed: all but the last one dropped. Reset on read.
  CHECK(pump(s) == std::pair<int64_t, int64_t>{6, 5});
  CHECK(pump(s) == std::pair<int64_t, int64_t>{0, 0});
  REQUIRE(depz_source_remove_fanout(s, failing, &st) == DEPZ_OK);
  REQUIRE(depz_source_remove_fanout(s, last, &st) == DEPZ_OK);
  REQUIRE(depz_source_remove_fanout(s, later, &st) == DEPZ_OK);
  // the same (fn, user) twice: called twice; removing one leaves one
  REQUIRE(depz_source_add_fanout(s, last, &st, nullptr) == DEPZ_OK);
  REQUIRE(depz_source_add_fanout(s, last, &st, nullptr) == DEPZ_OK);
  REQUIRE(depz_source_replay_seek_frame(s, 0) == DEPZ_OK);
  REQUIRE(reached([&] { return st.seen.of("last").size() >= 8; }));
  REQUIRE(depz_source_remove_fanout(s, last, &st) == DEPZ_OK);
  const size_t before = st.seen.of("last").size();
  REQUIRE(depz_source_replay_seek_frame(s, 1) == DEPZ_OK);
  REQUIRE(reached([&] { return st.seen.of("last").size() >= before + 1; }));
  std::this_thread::sleep_for(std::chrono::milliseconds(50));  // (nothing more may come)
  CHECK(st.seen.of("last").size() == before + 1);
  REQUIRE(depz_source_remove_fanout(s, last, &st) == DEPZ_OK);
  depz_source_release(s);
}

// FrameSource.decode_to_bgr / decode_to_gray of MkvSource: a grabbed frame's bytes decode to
// the picture the grab gave; gray at the capture size / reduce (test_frame_source_decode.py).
TEST_CASE("a recording decodes its own bytes as its grab does; gray at the capture size divided by reduce") {
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"), DEPZ_REPLAY_EVERY_FRAME);
  REQUIRE(depz_source_open(s) == DEPZ_OK);
  depz_frame *f = nullptr;
  REQUIRE(depz_source_grab(s, 2000, &f) == DEPZ_OK);
  const void *data = nullptr;
  size_t size = 0;
  REQUIRE(depz_frame_payload(f, &data, &size) == DEPZ_OK);
  depz_image_t grabbed{};
  grabbed.struct_size = sizeof grabbed;
  REQUIRE(depz_frame_image(f, DEPZ_IMAGE_RAW, &grabbed) == DEPZ_OK);
  depz_frame *d = nullptr;
  REQUIRE(depz_source_decode_bgr(s, data, size, &d) == DEPZ_OK);
  depz_image_t decoded{};
  decoded.struct_size = sizeof decoded;
  REQUIRE(depz_frame_image(d, DEPZ_IMAGE_RAW, &decoded) == DEPZ_OK);
  REQUIRE(decoded.width == grabbed.width);
  REQUIRE(decoded.height == grabbed.height);
  CHECK(decoded.format == DEPZ_PIX_BGR8);
  bool same = true;
  for (int32_t y = 0; y < decoded.height; y++)
    same = same && std::memcmp(static_cast<const uint8_t *>(decoded.data) + y * decoded.stride_bytes,
                               static_cast<const uint8_t *>(grabbed.data) + y * grabbed.stride_bytes,
                               static_cast<size_t>(decoded.width) * 3) == 0;
  CHECK(same);
  depz_frame_release(d);
  for (int32_t reduce : {1, 2, 4, 8}) {
    int32_t w = 0, h = 0;
    CHECK(depz_source_decode_gray(s, data, size, reduce, nullptr, 0, &w, &h) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(w == (grabbed.width + reduce - 1) / reduce);   // the JPEG's reduced decode rounds up
    CHECK(h == (grabbed.height + reduce - 1) / reduce);
    std::vector<uint8_t> buf(static_cast<size_t>(w) * static_cast<size_t>(h));
    CHECK(depz_source_decode_gray(s, data, size, reduce, buf.data(), buf.size() - 1, &w, &h) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(depz_source_decode_gray(s, data, size, reduce, buf.data(), buf.size(), &w, &h) == DEPZ_OK);
  }
  std::vector<uint8_t> buf(1 << 20);
  int32_t w = 0, h = 0;
  CHECK(depz_source_decode_gray(s, data, size, 3, buf.data(), buf.size(), &w, &h) == DEPZ_E_INVALID_ARGUMENT);
  const char junk[] = "not a picture";
  d = nullptr;
  CHECK(depz_source_decode_bgr(s, junk, sizeof junk, &d) == DEPZ_E_UNAVAILABLE);  // the reference's None
  CHECK(d == nullptr);
  CHECK(depz_source_decode_gray(s, junk, sizeof junk, 1, buf.data(), buf.size(), &w, &h) == DEPZ_E_UNAVAILABLE);
  CHECK(depz_source_decode_bgr(nullptr, data, size, &d) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_source_decode_bgr(s, data, size, nullptr) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(depz_source_decode_bgr(s, nullptr, 4, &d) == DEPZ_E_INVALID_ARGUMENT);
  depz_frame_release(f);
  depz_source_release(s);
}

// FrameSource defaults for a program's own source: stats() zeros, t0_* None, no pump.
TEST_CASE("a program's own source: no counters, no anchors, no pump") {
  Context c;
  depz_source_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.open = [](void *, depz_source_info_t *) -> depz_status { return DEPZ_OK; };
  vt.grab = [](void *, int32_t, depz_image_t *, int64_t *) -> depz_status { return DEPZ_E_END_OF_STREAM; };
  depz_source *s = nullptr;
  REQUIRE(depz_source_create_custom(c.ctx, &vt, &s) == DEPZ_OK);
  REQUIRE(depz_source_open(s) == DEPZ_OK);
  const depz_source_stats_t st = stats(s);
  CHECK(st.frames_captured == 0);
  const depz_source_anchors_t a = anchors(s);
  CHECK(a.has_t0_monotonic == 0);
  CHECK(a.has_t0_utc == 0);
  CHECK(pump(s) == std::pair<int64_t, int64_t>{1, 0});
  int32_t fans_out = -1;
  auto fn = [](void *, depz_frame *) -> depz_status { return DEPZ_OK; };
  REQUIRE(depz_source_add_fanout(s, fn, nullptr, &fans_out) == DEPZ_OK);
  CHECK(fans_out == 0);
  REQUIRE(depz_source_remove_fanout(s, fn, nullptr) == DEPZ_OK);
  depz_frame *d = nullptr;
  const char bytes[] = "x";
  CHECK(depz_source_decode_bgr(s, bytes, 1, &d) == DEPZ_E_UNAVAILABLE);  // no bytes of its own
  depz_source_release(s);
}

namespace {

struct LiveGate {
  std::mutex mu;
  std::condition_variable cv;
  std::vector<std::pair<int64_t, int64_t>> frames;  // (kernel time, arrival), ns
  int released = -1;
  size_t next = 0;
  std::atomic<int64_t> now_ns{0};
  std::string payload;  // every frame's bytes; "": ramp()
  std::string format = "YUYV";
  void release(int k) {
    std::lock_guard<std::mutex> lock(mu);
    released = k;
    cv.notify_all();
  }
};

// YUYV, both eyes 4 x 2 (Y U Y V per 2 pixels): brighter to the right, so that a scaling shows.
std::string ramp() {
  std::string yuyv(8 * 2 * 2, '\x80');
  for (int y = 0; y < 2; y++)
    for (int x = 0; x < 8; x++) yuyv[static_cast<size_t>((y * 8 + x) * 2)] = static_cast<char>(16 + 28 * x);
  return yuyv;
}

class LiveStream final : public depz::platform::CaptureStream {
 public:
  explicit LiveStream(std::shared_ptr<LiveGate> g) : g_(std::move(g)) {}
  std::optional<depz::platform::StreamFrame> next(int32_t timeout_ms) override {
    std::unique_lock<std::mutex> lock(g_->mu);
    if (!g_->cv.wait_for(lock, std::chrono::milliseconds(timeout_ms), [&] {
          return g_->next < g_->frames.size() && static_cast<int>(g_->next) <= g_->released;
        }))
      return std::nullopt;
    const auto [ts, arrival] = g_->frames[g_->next++];
    g_->now_ns = arrival;
    depz::platform::StreamFrame f;
    f.payload = g_->payload.empty() ? ramp() : g_->payload;
    f.ts_ns = ts;
    return f;
  }
  void close() override {}
  int32_t width() const noexcept override { return 8; }
  int32_t height() const noexcept override { return 2; }
  std::string fourcc() const override { return g_->format; }
  const char *clock_domain() const noexcept override { return "linux_monotonic"; }

 private:
  std::shared_ptr<LiveGate> g_;
};

}  // namespace

// CameraSource: stats() from the capture's counters (frames read across a reopen); t0_*
// None until the first frame; _pump_runs True; get_pump_stats (read, dropped) since the last
// call; add_fanout gets every frame before drop-to-latest (test_camera_source.py,
// test_pumped_source.py). The fan-out is kept across a reopen (R10-15).
TEST_CASE("a camera: its counters, anchors at the first frame, the pump's counts, fan-out across a reopen") {
  auto gate = std::make_shared<LiveGate>();
  const int64_t t0 = 1'000'000'000'000;
  for (int k = 0; k < 6; k++) gate->frames.emplace_back(t0 + k * 33'000'000, t0 + k * 33'000'000 + 5'000'000);
  gate->now_ns = t0;
  depz_config_t cfg;
  depz_config_init(&cfg);
  cfg.correction_store = DEPZ_SWITCH_OFF;
  cfg.calibration_web = cfg.calibration_cache = cfg.correction_local_copy = DEPZ_SWITCH_OFF;
  cfg.recalibration = DEPZ_RECAL_OFF;
  depz_context *ctx = nullptr;
  REQUIRE(depz_context_create(&cfg, &ctx) == DEPZ_OK);
  auto camera = depz::detail::Ref<depz_camera>::adopt(new depz_camera());
  camera->ctx = depz::detail::Ref<depz_context>::share(ctx);
  camera->serial = "CFAB12CD34";
  camera->name = "DEPZ Varius stand-in";
  camera->camera_family = "varius";
  camera->os_id = "/dev/video-depz-stand-in";
  camera->spec = depz::cameras::spec_by_camera_family("varius");
  REQUIRE(camera->spec != nullptr);
  depz_source *s = nullptr;
  REQUIRE(depz_source_create_camera(camera.get(), nullptr, 0, 0, &s) == DEPZ_OK);
  {
    // never opened: a raw fourcc has no size (the reference's decode_raw at 0 x 0: None)
    const std::string yuyv(8 * 2 * 2, '\x80');
    depz_frame *d = nullptr;
    CHECK(depz_source_decode_bgr(s, yuyv.data(), yuyv.size(), &d) == DEPZ_E_UNAVAILABLE);
  }
  s->stand_in = [gate](depz::sources::CaptureOptions &o) {
    o.open_stream = [gate](const depz::platform::StreamRequest &) -> std::unique_ptr<depz::platform::CaptureStream> {
      return std::make_unique<LiveStream>(gate);
    };
    o.camera_clock = false;
    o.host_clock_ns = [gate] { return gate->now_ns.load(); };
    o.utc_offset_ns = [] { return int64_t{1'700'000'000'000'000'000}; };
  };
  // the test gives each frame when it wants: an open that waits for none on every system
  // (Windows' waits for a first frame, F-win-09; F-lead-13)
  s->stand_in_open_retry = std::make_shared<const depz::sources::OpenRetry>();

  Seen seen;
  auto fn = [](void *u, depz_frame *f) -> depz_status {
    depz_frame_info_t fi{};
    fi.struct_size = sizeof fi;
    REQUIRE(depz_frame_info(f, &fi) == DEPZ_OK);
    static_cast<Seen *>(u)->add("pts", fi.pts_us);
    return DEPZ_OK;
  };
  int32_t fans_out = -1;
  REQUIRE(depz_source_add_fanout(s, fn, &seen, &fans_out) == DEPZ_OK);  // before open: kept
  CHECK(fans_out == 1);
  CHECK(stats(s).frames_captured == 0);   // never opened
  CHECK(pump(s) == std::pair<int64_t, int64_t>{0, 0});
  REQUIRE(depz_source_open(s) == DEPZ_OK);
  depz_source_anchors_t a = anchors(s);
  CHECK(a.has_t0_monotonic == 0);  // none until the first frame
  // CameraSource.decode_to_bgr / _gray: YUYV at the capture size (8 x 2, both eyes)
  const std::string yuyv(8 * 2 * 2, '\x80');
  depz_frame *d = nullptr;
  REQUIRE(depz_source_decode_bgr(s, yuyv.data(), yuyv.size(), &d) == DEPZ_OK);
  depz_image_t im{};
  im.struct_size = sizeof im;
  REQUIRE(depz_frame_image(d, DEPZ_IMAGE_RAW, &im) == DEPZ_OK);
  CHECK(im.width == 8);
  CHECK(im.height == 2);
  depz_frame_release(d);
  uint8_t gray[16] = {};
  int32_t gw = 0, gh = 0;
  REQUIRE(depz_source_decode_gray(s, yuyv.data(), yuyv.size(), 1, gray, sizeof gray, &gw, &gh) == DEPZ_OK);
  CHECK(gw == 8);
  CHECK(gh == 2);
  CHECK(gray[0] == 0x80);  // the luma
  REQUIRE(depz_source_decode_gray(s, yuyv.data(), yuyv.size(), 2, gray, sizeof gray, &gw, &gh) == DEPZ_OK);
  CHECK(gw == 4);
  CHECK(gh == 1);
  CHECK(depz_source_decode_bgr(s, yuyv.data(), yuyv.size() - 2, &d) == DEPZ_E_UNAVAILABLE);  // short: None
  CHECK(a.has_t0_utc == 0);
  for (int k = 0; k < 3; k++) gate->release(k);
  REQUIRE(reached([&] { return seen.n.load() == 3; }));
  CHECK(seen.of("pts") == std::vector<int64_t>{0, 33'000, 66'000});
  a = anchors(s);
  CHECK(a.has_t0_monotonic == 1);
  CHECK(a.t0_monotonic_ns == t0);
  CHECK(a.has_t0_utc == 1);
  CHECK(a.t0_utc_ns != 0);
  REQUIRE(reached([&] { return stats(s).frames_captured == 3; }));
  CHECK(stats(s).packets_without_time == 0);
  // read 3, nobody grabbed: 2 dropped; reset on read, NULLs too
  CHECK(pump(s) == std::pair<int64_t, int64_t>{3, 2});
  CHECK(pump(s) == std::pair<int64_t, int64_t>{0, 0});

  // a reopen: the fan-out goes on, the counters of frames read too
  REQUIRE(depz_source_close(s) == DEPZ_OK);
  REQUIRE(depz_source_open(s) == DEPZ_OK);
  gate->release(3);
  REQUIRE(reached([&] { return seen.n.load() == 4; }));
  REQUIRE(reached([&] { return stats(s).frames_captured == 4; }));
  REQUIRE(depz_source_pump_stats(s, nullptr, nullptr) == DEPZ_OK);  // reset, nothing given back
  CHECK(pump(s) == std::pair<int64_t, int64_t>{0, 0});

  // removed: not called again
  REQUIRE(depz_source_remove_fanout(s, fn, &seen) == DEPZ_OK);
  gate->release(4);
  REQUIRE(reached([&] { return stats(s).frames_captured == 5; }));
  CHECK(seen.n.load() == 4);

  // the release with one registered: none is called once it began
  REQUIRE(depz_source_add_fanout(s, fn, &seen, nullptr) == DEPZ_OK);
  depz_source_release(s);
  const int after = seen.n.load();
  gate->release(5);
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  CHECK(seen.n.load() == after);
  camera = {};
  depz_context_release(ctx);
}

// depz_config_t.camera_clock (CameraSource._open_frame_timing, _plan_command_clock): the clock beside the
// stream unless it is off, the one read by command (Windows, macOS) when it is on or by default there.
TEST_CASE("the context's camera_clock is what a camera's capture gets") {
#if defined(_WIN32)
  for (const char *family : {"clarity", "minima", "varius"}) CHECK(depz::sources::command_clock_by_default(family, false));
  CHECK_FALSE(depz::sources::command_clock_by_default("varius", true));  // a Varius V was not tried
#elif defined(__APPLE__)
  CHECK(depz::sources::command_clock_by_default("clarity", false));
  CHECK_FALSE(depz::sources::command_clock_by_default("clarity", true));
  for (const char *family : {"minima", "varius"})  // not tried on a Mac yet (FORMAT.md section 6.1)
    CHECK_FALSE(depz::sources::command_clock_by_default(family, false));
#else
  for (const char *family : {"clarity", "minima", "varius"}) CHECK_FALSE(depz::sources::command_clock_by_default(family, false));
#endif
  for (const std::string kind : {"minima", "varius", "clarity", "varius v"}) {
    const bool turned = kind == "varius v";
    const std::string family = turned ? "varius" : kind;
    for (const depz_switch clock : {DEPZ_SWITCH_DEFAULT, DEPZ_SWITCH_ON, DEPZ_SWITCH_OFF}) {
      CAPTURE(clock);
      CAPTURE(kind);
      depz_config_t cfg;
      depz_config_init(&cfg);
      CHECK(cfg.camera_clock == DEPZ_SWITCH_DEFAULT);
      cfg.camera_clock = clock;
      cfg.calibration_web = cfg.calibration_cache = cfg.correction_local_copy = DEPZ_SWITCH_OFF;
      cfg.correction_store = DEPZ_SWITCH_OFF;
      depz_context *ctx = nullptr;
      REQUIRE(depz_context_create(&cfg, &ctx) == DEPZ_OK);
      auto camera = depz::detail::Ref<depz_camera>::adopt(new depz_camera());
      camera->ctx = depz::detail::Ref<depz_context>::share(ctx);
      camera->serial = turned ? "VVAB12CD34" : "CFAB12CD34";
      camera->camera_family = family;
      if (turned) camera->eyes.rotations = {90, -90};
      camera->os_id = "/dev/video-depz-stand-in";
      camera->usb_port = "1-2";
      camera->spec = depz::cameras::spec_by_camera_family(family);
      depz_source *s = nullptr;
      REQUIRE(depz_source_create_camera(camera.get(), nullptr, 0, 0, &s) == DEPZ_OK);
      bool beside = false, by_command = false;
      s->stand_in = [&](depz::sources::CaptureOptions &o) {
        beside = o.camera_clock;
        by_command = o.open_command_clock != nullptr;
        o.open_stream = [](const depz::platform::StreamRequest &) -> std::unique_ptr<depz::platform::CaptureStream> {
          throw depz::detail::DepzError(DEPZ_E_CAMERA_BUSY, "a stand-in that never opens");
        };
      };
      s->stand_in_open_retry = std::make_shared<const depz::sources::OpenRetry>();
      CHECK(depz_source_open(s) == DEPZ_E_CAMERA_BUSY);
      CHECK(beside == (clock != DEPZ_SWITCH_OFF));
#if !defined(_WIN32) && !defined(__APPLE__)
      CHECK_FALSE(by_command);
#else
      // on: the closed part's, none in an open-only build (its hooks are not exported by depz.dll: the build says it)
      if (clock == DEPZ_SWITCH_OFF || (clock == DEPZ_SWITCH_DEFAULT && !depz::sources::command_clock_by_default(family, turned)))
        CHECK_FALSE(by_command);
      else
        CHECK(by_command == (DEPZ_TEST_WITH_PRIVATE != 0));
#endif
      depz_source_release(s);
      camera = {};
      depz_context_release(ctx);
    }
  }
}

// CameraSource.decode_to_bgr with output_eye: decoded at the CAPTURED size, scaled to the
// delivered size (INTER_AREA), the same pixels as the grab gave; decode_to_gray stays at the
// captured size (camera_source.py decode_to_bgr / decode_to_gray).
TEST_CASE("a camera with an output eye size: decode_bgr scales as its grab does, gray stays at the capture size") {
  auto gate = std::make_shared<LiveGate>();
  const int64_t t0 = 1'000'000'000'000;
  gate->frames.emplace_back(t0, t0 + 5'000'000);
  gate->now_ns = t0;
  depz_config_t cfg;
  depz_config_init(&cfg);
  cfg.correction_store = DEPZ_SWITCH_OFF;
  cfg.calibration_web = cfg.calibration_cache = cfg.correction_local_copy = DEPZ_SWITCH_OFF;
  cfg.recalibration = DEPZ_RECAL_OFF;
  depz_context *ctx = nullptr;
  REQUIRE(depz_context_create(&cfg, &ctx) == DEPZ_OK);
  auto camera = depz::detail::Ref<depz_camera>::adopt(new depz_camera());
  camera->ctx = depz::detail::Ref<depz_context>::share(ctx);
  camera->serial = "CFAB12CD34";
  camera->name = "DEPZ Varius stand-in";
  camera->camera_family = "varius";
  camera->os_id = "/dev/video-depz-stand-in";
  camera->spec = depz::cameras::spec_by_camera_family("varius");
  REQUIRE(camera->spec != nullptr);
  depz_source *s = nullptr;
  REQUIRE(depz_source_create_camera(camera.get(), nullptr, 2, 1, &s) == DEPZ_OK);  // eyes 4 x 2 -> 2 x 1
  s->stand_in = [gate](depz::sources::CaptureOptions &o) {
    o.open_stream = [gate](const depz::platform::StreamRequest &) -> std::unique_ptr<depz::platform::CaptureStream> {
      return std::make_unique<LiveStream>(gate);
    };
    o.camera_clock = false;
    o.host_clock_ns = [gate] { return gate->now_ns.load(); };
    o.utc_offset_ns = [] { return int64_t{1'700'000'000'000'000'000}; };
  };
  // the test gives each frame when it wants: an open that waits for none on every system
  // (Windows' waits for a first frame, F-win-09; F-lead-13)
  s->stand_in_open_retry = std::make_shared<const depz::sources::OpenRetry>();
  REQUIRE(depz_source_open(s) == DEPZ_OK);
  const std::string yuyv = ramp();
  {
    // what the grab gave and the decode of its bytes: the same pixels
    gate->release(0);
    depz_frame *g = nullptr;
    REQUIRE(depz_source_grab(s, 5000, &g) == DEPZ_OK);
    const void *data = nullptr;
    size_t size = 0;
    REQUIRE(depz_frame_payload(g, &data, &size) == DEPZ_OK);
    depz_image_t grabbed{};
    grabbed.struct_size = sizeof grabbed;
    REQUIRE(depz_frame_image(g, DEPZ_IMAGE_RAW, &grabbed) == DEPZ_OK);
    depz_frame *d = nullptr;
    REQUIRE(depz_source_decode_bgr(s, data, size, &d) == DEPZ_OK);
    depz_image_t decoded{};
    decoded.struct_size = sizeof decoded;
    REQUIRE(depz_frame_image(d, DEPZ_IMAGE_RAW, &decoded) == DEPZ_OK);
    CHECK(decoded.width == grabbed.width);
    CHECK(decoded.height == grabbed.height);
    CHECK(std::memcmp(decoded.data, grabbed.data, static_cast<size_t>(decoded.width) * 3) == 0);
    depz_frame_release(d);
    depz_frame_release(g);
  }
  depz_source_info_t info{};
  info.struct_size = sizeof info;
  REQUIRE(depz_source_info(s, &info) == DEPZ_OK);
  const bool stereo = info.is_stereo != 0;
  depz_frame *d = nullptr;
  REQUIRE(depz_source_decode_bgr(s, yuyv.data(), yuyv.size(), &d) == DEPZ_OK);
  depz_image_t im{};
  im.struct_size = sizeof im;
  REQUIRE(depz_frame_image(d, DEPZ_IMAGE_RAW, &im) == DEPZ_OK);
  CHECK(im.width == (stereo ? 4 : 2));  // the output eye size, both eyes
  CHECK(im.height == 1);
  const auto *px = static_cast<const uint8_t *>(im.data);
  CHECK(px[0] < px[(im.width - 1) * 3]);  // the ramp kept, scaled down
  depz_frame_info_t fi{};
  fi.struct_size = sizeof fi;
  REQUIRE(depz_frame_info(d, &fi) == DEPZ_OK);
  CHECK(fi.pts_us == 0);
  depz_frame_timing_t ft{};
  ft.struct_size = sizeof ft;
  CHECK(depz_frame_timing(d, &ft) == DEPZ_E_UNAVAILABLE);  // not a pipeline frame
  depz_frame_release(d);
  // gray: the capture size (8 x 2), not the output eye's; the size query first
  int32_t w = 0, h = 0;
  CHECK(depz_source_decode_gray(s, yuyv.data(), yuyv.size(), 1, nullptr, 0, &w, &h) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(w == 8);
  CHECK(h == 2);
  uint8_t gray[16] = {};
  REQUIRE(depz_source_decode_gray(s, yuyv.data(), yuyv.size(), 1, gray, sizeof gray, &w, &h) == DEPZ_OK);
  CHECK(gray[0] == 16);
  CHECK(gray[7] == 16 + 28 * 7);
  // closed: no capture size, raw bytes do not decode (the reference's None)
  REQUIRE(depz_source_close(s) == DEPZ_OK);
  CHECK(depz_source_decode_bgr(s, yuyv.data(), yuyv.size(), &d) == DEPZ_E_UNAVAILABLE);
  depz_source_release(s);
  camera = {};
  depz_context_release(ctx);
}

namespace {

// A live camera (Varius, the mode's default) on a LiveGate, open.
struct LiveCamera {
  std::shared_ptr<LiveGate> gate = std::make_shared<LiveGate>();
  depz_context *ctx = nullptr;
  depz::detail::Ref<depz_camera> camera;
  depz_source *s = nullptr;
  LiveCamera(int frames, std::string payload, std::string format) {
    for (int64_t k = 0; k < frames; k++) gate->frames.emplace_back(1'000'000'000 + k * 33'000'000, 1'005'000'000 + k * 33'000'000);
    gate->payload = std::move(payload);
    gate->format = std::move(format);
    depz_config_t cfg;
    depz_config_init(&cfg);
    cfg.correction_store = DEPZ_SWITCH_OFF;
    cfg.calibration_web = DEPZ_SWITCH_OFF;
    cfg.recalibration = DEPZ_RECAL_OFF;
    REQUIRE(depz_context_create(&cfg, &ctx) == DEPZ_OK);
    camera = depz::detail::Ref<depz_camera>::adopt(new depz_camera());
    camera->ctx = depz::detail::Ref<depz_context>::share(ctx);
    camera->serial = "CFAB12CD34";
    camera->name = "DEPZ Varius stand-in";
    camera->camera_family = "varius";
    camera->os_id = "/dev/video-depz-stand-in";
    camera->spec = depz::cameras::spec_by_camera_family("varius");
    REQUIRE(depz_source_create_camera(camera.get(), nullptr, 0, 0, &s) == DEPZ_OK);
    s->stand_in = [g = gate](depz::sources::CaptureOptions &o) {
      o.open_stream = [g](const depz::platform::StreamRequest &) -> std::unique_ptr<depz::platform::CaptureStream> {
        return std::make_unique<LiveStream>(g);
      };
      o.camera_clock = false;
      o.host_clock_ns = [g] { return g->now_ns.load(); };
      o.utc_offset_ns = [] { return int64_t{0}; };
    };
    s->stand_in_open_retry = std::make_shared<const depz::sources::OpenRetry>();
    REQUIRE(depz_source_open(s) == DEPZ_OK);
  }
  depz_frame *grab(int k) {
    gate->release(k);
    depz_frame *f = nullptr;
    REQUIRE(depz_source_grab(s, 5000, &f) == DEPZ_OK);
    return f;
  }
  ~LiveCamera() {
    depz_source_release(s);
    camera = {};
    depz_context_release(ctx);
  }
};

depz_image_t image(const depz_frame *f, depz_image_kind kind, depz_status want = DEPZ_OK) {
  depz_image_t im{};
  im.struct_size = sizeof im;
  CHECK(depz_frame_image(f, kind, &im) == want);
  return im;
}

}  // namespace

TEST_CASE("a camera's grab decodes nothing: the bytes, the facts; a picture when asked, also after the source is gone") {
  auto live = std::make_unique<LiveCamera>(4, "", "YUYV");
  depz_frame *kept = nullptr;
  for (int k = 0; k < 4; k++) {  // a program that records: bytes and facts only
    depz_frame *f = live->grab(k);
    const void *data = nullptr;
    size_t size = 0;
    REQUIRE(depz_frame_payload(f, &data, &size) == DEPZ_OK);
    CHECK(std::string(static_cast<const char *>(data), size) == ramp());
    depz_frame_info_t fi{};
    fi.struct_size = sizeof fi;
    REQUIRE(depz_frame_info(f, &fi) == DEPZ_OK);
    CHECK(fi.sequence == k + 1);
    CHECK(fi.pts_us == k * 33'000);
    CHECK(f->pictures->work().decodes == 0);
    CHECK(f->images.empty());
    if (k == 3) kept = f;
    else depz_frame_release(f);
  }
  live.reset();  // closed and released, with its camera and context
  const depz_image_t raw = image(kept, DEPZ_IMAGE_RAW);
  const depz_image_t left = image(kept, DEPZ_IMAGE_LEFT), right = image(kept, DEPZ_IMAGE_RIGHT);
  CHECK(raw.width == 8);
  CHECK(left.width == 4);
  CHECK(right.stride_bytes == 12);
  CHECK(std::memcmp(right.data, static_cast<const uint8_t *>(raw.data) + 12, 12) == 0);
  CHECK(image(kept, DEPZ_IMAGE_RAW).data == raw.data);
  CHECK(kept->pictures->work().decodes == 1);
  CHECK(kept->pictures->work().eye_copies == 2);
  depz_frame_release(kept);
}

TEST_CASE("a camera's damaged JPEG: the grab gives its bytes, no picture ever, lost once") {
  // start mark, end mark, no picture between: whole to the look at its marks, damaged to the decoder
  const std::string bad("\xff\xd8\xff\xd9", 4);
  LiveCamera live(2, bad, "MJPG");
  depz_frame *f = live.grab(0);
  const void *data = nullptr;
  size_t size = 0;
  REQUIRE(depz_frame_payload(f, &data, &size) == DEPZ_OK);
  CHECK(size == bad.size());
  CHECK(stats(live.s).frames_lost == 0);  // nobody looked
  for (const depz_image_kind kind : {DEPZ_IMAGE_RAW, DEPZ_IMAGE_LEFT, DEPZ_IMAGE_RIGHT, DEPZ_IMAGE_RAW}) {
    const depz_image_t im = image(f, kind, DEPZ_E_UNAVAILABLE);
    CHECK(im.data == nullptr);
    char message[128] = {};
    REQUIRE(depz_last_error_message(message, sizeof message, nullptr) == DEPZ_OK);
    CHECK(std::string(message) == "the frame did not decode (a damaged frame: dropped)");
  }
  CHECK(f->pictures->work().decodes == 1);
  CHECK(stats(live.s).frames_lost == 1);
  depz_frame_release(f);
}

TEST_CASE("a pipeline decodes a frame once and copies an eye only for who asks") {
  Context c;
  depz_source *s = replay(c.ctx, recording("tiny_stereo.mkv"), DEPZ_REPLAY_EVERY_FRAME);
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, nullptr, 0, &cfg, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  depz_frame *f = nullptr;
  REQUIRE(depz_pipeline_get(p, 30000, &f) == DEPZ_OK);
  CHECK(f->pictures->work().decodes == 1);
  const int before = f->pictures->work().eye_copies;
  CHECK(before == (f->calibration ? 0 : 2));  // rectified from the picture itself; without a calibration: as captured
  image(f, DEPZ_IMAGE_LEFT);
  image(f, DEPZ_IMAGE_LEFT);
  CHECK(f->pictures->work().decodes == 1);
  CHECK(f->pictures->work().eye_copies == (before == 0 ? 1 : 2));
  depz_frame_release(f);
  REQUIRE(depz_pipeline_stop(p) == DEPZ_OK);
  depz_pipeline_release(p);
  depz_source_release(s);
}

// The last reference to a source released inside its own fan-out callback, on the source's pump:
// the release returns, nothing more is called, and the source ends once the callback has returned.
// Each its own ctest entry (skip(): `--no-skip -tc=...`): it ended the process before 0.8.2.
namespace {

struct ReleaseInside {
  depz_source *s = nullptr;            // the one reference
  depz_pipeline *p = nullptr;          // or: a pipeline never started, which holds it
  std::atomic<int> calls{0}, others{0};
  std::atomic<bool> go{false};         // the test is done with its handles
  std::atomic<bool> returned{false};
};

depz_status release_at_second(void *u, depz_frame *f) {
  auto *x = static_cast<ReleaseInside *>(u);
  while (!x->go) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  if (++x->calls != 2) return DEPZ_OK;
  depz_source_release(std::exchange(x->s, nullptr));
  depz_pipeline_release(std::exchange(x->p, nullptr));
  // the frame of this call is still the callback's
  const void *data = nullptr;
  size_t size = 0;
  CHECK(depz_frame_payload(f, &data, &size) == DEPZ_OK);
  CHECK(size > 0);
  x->returned = true;
  return DEPZ_OK;
}

depz_status count_other(void *u, depz_frame *) {
  static_cast<ReleaseInside *>(u)->others++;
  return DEPZ_OK;
}

// The source is gone when nothing but the test holds the context.
void check_source_ended(ReleaseInside &x, depz_context *ctx, int before) {
  REQUIRE(reached([&] { return x.returned.load(); }));
  REQUIRE(reached([&] { return ctx->refs.load() == 1; }));
  CHECK(x.calls.load() == 2);
  // registered before it: called for both frames; after it: not once the release began
  CHECK(x.others.load() == 2 * before + 1);
}

}  // namespace

TEST_CASE("released in its fan-out: a realtime recording" * doctest::skip()) {
  for (const bool by_pipeline : {false, true}) {
    CAPTURE(by_pipeline);
    Context c;
    ReleaseInside x;
    x.s = replay(c.ctx, recording("tiny_stereo.mkv"), DEPZ_REPLAY_REALTIME);
    REQUIRE(depz_source_add_fanout(x.s, count_other, &x, nullptr) == DEPZ_OK);
    REQUIRE(depz_source_add_fanout(x.s, release_at_second, &x, nullptr) == DEPZ_OK);
    REQUIRE(depz_source_add_fanout(x.s, count_other, &x, nullptr) == DEPZ_OK);
    REQUIRE(depz_source_open(x.s) == DEPZ_OK);
    if (by_pipeline) {
      depz_pipeline_config_t pc;
      depz_pipeline_config_init(&pc);
      REQUIRE(depz_pipeline_create(x.s, nullptr, 0, &pc, &x.p) == DEPZ_OK);
      depz_source_release(std::exchange(x.s, nullptr));
    }
    x.go = true;
    check_source_ended(x, c.ctx, 1);
  }
}

TEST_CASE("released in its fan-out: a camera" * doctest::skip()) {
  auto gate = std::make_shared<LiveGate>();
  const int64_t t0 = 1'000'000'000'000;
  for (int k = 0; k < 6; k++) gate->frames.emplace_back(t0 + k * 33'000'000, t0 + k * 33'000'000 + 5'000'000);
  gate->now_ns = t0;
  Context c;
  auto camera = depz::detail::Ref<depz_camera>::adopt(new depz_camera());
  camera->ctx = depz::detail::Ref<depz_context>::share(c.ctx);
  camera->serial = "CFAB12CD34";
  camera->name = "DEPZ Varius stand-in";
  camera->camera_family = "varius";
  camera->os_id = "/dev/video-depz-stand-in";
  camera->spec = depz::cameras::spec_by_camera_family("varius");
  REQUIRE(camera->spec != nullptr);
  ReleaseInside x;
  REQUIRE(depz_source_create_camera(camera.get(), nullptr, 0, 0, &x.s) == DEPZ_OK);
  x.s->stand_in = [gate](depz::sources::CaptureOptions &o) {
    o.open_stream = [gate](const depz::platform::StreamRequest &) -> std::unique_ptr<depz::platform::CaptureStream> {
      return std::make_unique<LiveStream>(gate);
    };
    o.camera_clock = false;
    o.host_clock_ns = [gate] { return gate->now_ns.load(); };
    o.utc_offset_ns = [] { return int64_t{1'700'000'000'000'000'000}; };
  };
  x.s->stand_in_open_retry = std::make_shared<const depz::sources::OpenRetry>();
  camera = {};  // the source holds it
  REQUIRE(depz_source_add_fanout(x.s, count_other, &x, nullptr) == DEPZ_OK);
  REQUIRE(depz_source_add_fanout(x.s, release_at_second, &x, nullptr) == DEPZ_OK);
  REQUIRE(depz_source_add_fanout(x.s, count_other, &x, nullptr) == DEPZ_OK);
  REQUIRE(depz_source_open(x.s) == DEPZ_OK);
  gate->release(5);  // every frame at once
  x.go = true;
  check_source_ended(x, c.ctx, 1);
}

// What would wait for the callback it is called from is refused there (invalid_state): closing the
// source, stopping a pipeline that runs on it. A release of that pipeline returns, and it ends on
// another thread. Its own ctest entry: each of the three hung before 0.8.3.
TEST_CASE("refused in its fan-out: the source's close, its pipeline's stop" * doctest::skip()) {
  struct State {
    depz_source *s = nullptr;
    depz_pipeline *p = nullptr;
    std::atomic<bool> go{false}, returned{false};
    depz_status close = DEPZ_OK, stop = DEPZ_OK;
  } x;
  auto fn = [](void *u, depz_frame *) -> depz_status {
    auto *st = static_cast<State *>(u);
    while (!st->go) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    if (st->returned) return DEPZ_OK;
    st->close = depz_source_close(st->s);
    st->stop = depz_pipeline_stop(st->p);
    depz_pipeline_release(std::exchange(st->p, nullptr));
    st->returned = true;
    return DEPZ_OK;
  };
  Context c;
  x.s = replay(c.ctx, recording("tiny_stereo.mkv"), DEPZ_REPLAY_REALTIME);
  REQUIRE(depz_source_add_fanout(x.s, fn, &x, nullptr) == DEPZ_OK);
  REQUIRE(depz_pipeline_create(x.s, nullptr, 0, nullptr, &x.p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(x.p, nullptr, nullptr) == DEPZ_OK);
  x.go = true;
  REQUIRE(reached([&] { return x.returned.load(); }));
  CHECK(x.close == DEPZ_E_INVALID_STATE);
  CHECK(x.stop == DEPZ_E_INVALID_STATE);
  // the pipeline has ended: the source is the test's alone, closed, and opens again
  REQUIRE(reached([&] { return x.s->refs.load() == 1; }));
  CHECK_FALSE(x.s->is_open.load());
  REQUIRE(depz_source_open(x.s) == DEPZ_OK);
  CHECK(depz_source_close(x.s) == DEPZ_OK);
  depz_source_release(x.s);
}
