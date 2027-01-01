// SPDX-License-Identifier: Apache-2.0
//
// The pipeline's frames in flight (N5; base/async_stage.hpp): a stand-in asynchronous
// stage whose runs take a while, several at once. The reference's worker
// (_worker_loop_inner, _drain_completed, the backpressure of step 8): the runs overlap,
// at most pipeline_depth frames are in flight, the packets leave in frame order, a
// failed run drops only its frame, stop with runs in flight neither hangs nor leaks.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <depz/depth.h>
#include <depz/depz.h>
#include <depz/inference.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <nlohmann/json.hpp>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "heard.hpp"
#include "base/async_stage.hpp"
#include "base/awake_clock.hpp"
#include "base/objects.hpp"
#include "inference/objects.hpp"

namespace {

using Clock = std::chrono::steady_clock;

// n frames of 16 x 4 BGR8 (side by side), then none (a live source between frames).
struct Source {
  std::atomic<int> frames{0};
  int n = 12;
  int period_ms = 0;  // > 0: a frame this often, waited for as long as grab was told to
  Clock::time_point due{};
  std::vector<Clock::time_point> given;  // (read once the pipeline handed the frame out)
  unsigned char pixels[4][16][3]{};

  depz_source *make(depz_context *ctx) {
    depz_source_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.user = this;
    vt.open = [](void *, depz_source_info_t *info) {
      info->width = 16;
      info->height = 4;
      info->is_stereo = 1;
      std::strcpy(info->name, "in-flight");
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.grab = [](void *u, int32_t timeout_ms, depz_image_t *img, int64_t *pts) {
      auto *s = static_cast<Source *>(u);
      if (s->frames >= s->n) {
        std::this_thread::sleep_for(std::chrono::milliseconds(std::min(timeout_ms, 20)));
        return static_cast<depz_status>(DEPZ_E_TIMEOUT);
      }
      if (s->period_ms > 0) {
        const auto wait = std::chrono::milliseconds(timeout_ms);
        if (s->due - Clock::now() > wait) {
          std::this_thread::sleep_for(wait);
          return static_cast<depz_status>(DEPZ_E_TIMEOUT);
        }
        std::this_thread::sleep_until(s->due);
        s->due = Clock::now() + std::chrono::milliseconds(s->period_ms);
        s->given[static_cast<size_t>(s->frames.load())] = Clock::now();
      }
      img->data = s->pixels;
      img->width = 16;
      img->height = 4;
      img->stride_bytes = 16 * 3;
      img->format = DEPZ_PIX_BGR8;
      *pts = s->frames++ * 1000;
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.close = [](void *) { return static_cast<depz_status>(DEPZ_OK); };
    depz_source *s = nullptr;
    REQUIRE(depz_source_create_custom(ctx, &vt, &s) == DEPZ_OK);
    return s;
  }
};

// A stage whose frames run `runs` at a time, each `delay`; frame `fail_frame` fails.
struct SlowStage final : depz::base::AsyncStage {
  int32_t runs = 3;
  std::chrono::milliseconds delay{100};
  int64_t fail_frame = -1;

  std::mutex mu;
  std::condition_variable cv;
  int running = 0, max_running = 0;
  int outstanding = 0, max_outstanding = 0;  // pendings alive: the frames in flight
  std::set<int64_t> in_flight;               // their frame numbers
  std::atomic<int> finished{0};
  bool gate_open = true;  // closed: no run ends until it opens (or its frame is dropped)

  void open_gate() {
    {
      std::lock_guard<std::mutex> lock(mu);
      gate_open = true;
    }
    cv.notify_all();
  }

  struct Pending final : depz::base::StagePending {
    SlowStage *st;
    int64_t frame;
    std::mutex mu;
    std::condition_variable cv;
    bool is_done = false, dropped = false;
    std::thread runner;
    Pending(SlowStage *s, int64_t f) : st(s), frame(f) {
      runner = std::thread([this] {
        {
          // A slot of `runs`. The threads race for it, so a later frame's run may hold it while an
          // earlier one waits: a dropped run stops waiting (else dropping the earlier one first,
          // as the pipeline does, would wait for a slot the later one keeps at the closed gate).
          std::unique_lock<std::mutex> lock(st->mu);
          st->cv.wait(lock, [&] { return st->running < st->runs || dropped; });
          if (dropped) return;  // never ran: not done (its frame is gone unread)
          st->max_running = std::max(st->max_running, ++st->running);
        }
        std::this_thread::sleep_for(st->delay);
        {
          std::unique_lock<std::mutex> lock(st->mu);
          st->cv.wait(lock, [&] { return st->gate_open || dropped; });
          st->running--;
        }
        st->cv.notify_all();
        std::lock_guard<std::mutex> lock(mu);
        is_done = true;
        cv.notify_all();
      });
    }
    ~Pending() override {
      {
        std::lock_guard<std::mutex> lock(st->mu);
        dropped = true;  // a closed gate lets a dropped frame's run end
      }
      st->cv.notify_all();
      runner.join();
      std::lock_guard<std::mutex> lock(st->mu);
      st->outstanding--;
      st->in_flight.erase(frame);
    }
    bool done() override {
      std::lock_guard<std::mutex> lock(mu);
      return is_done;
    }
    bool wait(int64_t timeout_ms) override {
      std::unique_lock<std::mutex> lock(mu);
      return cv.wait_for(lock, std::chrono::milliseconds(timeout_ms), [&] { return is_done; });
    }
    depz_status finish(depz_frame *) override {
      st->finished++;
      if (frame == st->fail_frame) {
        depz_error_set(DEPZ_E_INTERNAL, "the stand-in run failed", nullptr);
        return DEPZ_E_INTERNAL;
      }
      return DEPZ_OK;
    }
  };

  depz_status submit(depz_frame *f, std::unique_ptr<depz::base::StagePending> *out) override {
    depz_frame_info_t info{};
    info.struct_size = sizeof info;
    REQUIRE(depz_frame_info(f, &info) == DEPZ_OK);
    {
      std::lock_guard<std::mutex> lock(mu);
      max_outstanding = std::max(max_outstanding, ++outstanding);
      in_flight.insert(info.frame_number);
    }
    *out = std::make_unique<Pending>(this, info.frame_number);
    return DEPZ_OK;
  }
  int32_t parallel_runs() const override { return runs; }

  depz_stage *make() {
    depz_stage_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.name = "slow";
    vt.streams = DEPZ_STREAM_DEPTH;
    vt.user = this;
    vt.process = [](void *, depz_frame *) { return static_cast<depz_status>(DEPZ_E_INTERNAL); };  // never: submit
    depz_stage *st = nullptr;
    REQUIRE(depz_stage_create(&vt, &st) == DEPZ_OK);
    st->async = this;
    return st;
  }
};

struct Run {
  depz_context *ctx = nullptr;
  depz_source *src = nullptr;
  depz_stage *stage = nullptr;
  depz_pipeline *p = nullptr;
  Run(Source &source, SlowStage &slow, int32_t drop_policy, int32_t queue) {
    REQUIRE(depz_context_create(nullptr, &ctx) == DEPZ_OK);
    src = source.make(ctx);
    stage = slow.make();
    depz_pipeline_config_t c;
    depz_pipeline_config_init(&c);
    c.output_drop_policy = drop_policy;
    c.max_output_queue = queue;
    REQUIRE(depz_pipeline_create(src, &stage, 1, &c, &p) == DEPZ_OK);
    REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  }
  // The frame numbers handed out until `count` came or `wait_ms` passed.
  std::vector<int64_t> take(size_t count, int32_t wait_ms) {
    std::vector<int64_t> got;
    const auto until = Clock::now() + std::chrono::milliseconds(wait_ms);
    while (got.size() < count && Clock::now() < until) {
      depz_frame *f = nullptr;
      if (depz_pipeline_get(p, 50, &f) != DEPZ_OK) continue;
      depz_frame_info_t info{};
      info.struct_size = sizeof info;
      REQUIRE(depz_frame_info(f, &info) == DEPZ_OK);
      got.push_back(info.frame_number);
      depz_frame_release(f);
    }
    return got;
  }
  ~Run() {
    depz_pipeline_stop(p);
    depz_pipeline_release(p);
    depz_stage_release(stage);
    depz_source_release(src);
    depz_context_release(ctx);
  }
};

}  // namespace

TEST_CASE("a finished frame does not wait for the next one") {
  Source source;
  source.period_ms = 90;
  source.given.resize(static_cast<size_t>(source.n));
  SlowStage slow;
  slow.delay = std::chrono::milliseconds(5);
  Run run(source, slow, DEPZ_DROP_BLOCK, 4);
  std::vector<double> ages;
  for (int k = 0; k < 9; k++) {
    const std::vector<int64_t> got = run.take(1, 5000);
    REQUIRE(got.size() == 1);
    ages.push_back(
        std::chrono::duration<double, std::milli>(Clock::now() - source.given[static_cast<size_t>(got[0])]).count());
  }
  std::sort(ages.begin(), ages.end());
  CHECK(ages[ages.size() / 2] < 50);
}

// The reference's test_pipeline_sleep.py: engine_stalled after 1069 s of a Mac's sleep.
TEST_CASE("the awake clock: a computer's sleep is not an engine's time (contracts/sdk/pipeline.md, rule 9)") {
  constexpr int64_t kTick = 100'000'000;  // the worker looks every 100 ms
  depz::base::AwakeClock clock;
  int64_t now = 5'000'000'000'000;
  const int64_t submitted = clock.read(now);
  for (int i = 0; i < 50; ++i) clock.read(now += kTick);
  CHECK(clock.read(now) - submitted == 50 * kTick);
  now += 1'069'000'000'000;
  const int64_t woken = clock.read(now) - submitted;
  CHECK(woken == 50 * kTick + depz::base::AwakeClock::kStepNs);
  // It goes on from there: an engine that hangs is found by the time awake.
  for (int i = 0; i < 300; ++i) clock.read(now += kTick);
  CHECK(clock.read(now) - submitted == woken + 300 * kTick);
}

// 12 runs of 100 ms, 3 at once: about 400 ms; one at a time takes the runs' own time together
// (at least 1200 ms), whatever the machine's load. A loaded machine can take longer for its own
// reasons (6 s seen beside eight other tests), hence several attempts: one at a time passes none.
TEST_CASE("frames in flight: the runs overlap, at most pipeline_depth in flight, packets in frame order") {
  long long ms = 0;
  for (int attempt = 0; attempt < 6; attempt++) {
    Source source;
    SlowStage slow;
    const auto t0 = Clock::now();
    {
      Run run(source, slow, DEPZ_DROP_BLOCK, 64);
      const std::vector<int64_t> got = run.take(12, 10000);
      ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count();
      std::vector<int64_t> want(12);
      for (int64_t i = 0; i < 12; i++) want[size_t(i)] = i;
      CHECK(got == want);
      depz_pipeline_metrics_t m{};
      m.struct_size = sizeof m;
      REQUIRE(depz_pipeline_metrics(run.p, &m) == DEPZ_OK);
      CHECK(m.inference_in_flight >= 0);
      CHECK(m.inference_in_flight <= 4);
    }
    CHECK(slow.max_running == 3);       // the stage's runs, all at once
    CHECK(slow.max_outstanding == 4);   // pipeline_depth: parallel_runs + 1
    CHECK(slow.outstanding == 0);       // every pending gone
    CHECK(slow.finished == 12);
    if (ms < 1000) break;
  }
  CHECK(ms < 1000);
}

TEST_CASE("frames in flight: a failed run drops its frame only; the others in order") {
  Source source;
  SlowStage slow;
  slow.delay = std::chrono::milliseconds(20);
  slow.fail_frame = 5;
  Run run(source, slow, DEPZ_DROP_BLOCK, 64);
  const std::vector<int64_t> got = run.take(11, 10000);
  CHECK(got == std::vector<int64_t>{0, 1, 2, 3, 4, 6, 7, 8, 9, 10, 11});
  depz_error_t e{};
  e.struct_size = sizeof e;
  REQUIRE(depz_pipeline_last_error(run.p, &e) == DEPZ_OK);
  CHECK(e.code == DEPZ_OK);  // a later frame went through: cleared (pipeline.md rule 8)
}

TEST_CASE("frames in flight: drop_oldest keeps the order of what it hands out") {
  Source source;
  source.n = 30;
  SlowStage slow;
  slow.delay = std::chrono::milliseconds(15);
  Run run(source, slow, DEPZ_DROP_OLDEST, 1);
  std::this_thread::sleep_for(std::chrono::milliseconds(400));  // the consumer late: drops
  const std::vector<int64_t> got = run.take(30, 1500);
  REQUIRE(!got.empty());
  CHECK(got.size() < 30);     // some were dropped
  CHECK(got.back() == 29);  // never the last one
  CHECK(std::is_sorted(got.begin(), got.end()));
  CHECK(std::adjacent_find(got.begin(), got.end()) == got.end());
}

TEST_CASE("frames in flight: stop with runs in flight neither hangs nor leaks") {
  Source source;
  source.n = 1000;
  SlowStage slow;
  slow.delay = std::chrono::milliseconds(200);
  {
    Run run(source, slow, DEPZ_DROP_OLDEST, 2);
    const auto until = Clock::now() + std::chrono::seconds(5);
    while (Clock::now() < until) {
      {
        std::lock_guard<std::mutex> lock(slow.mu);
        if (slow.outstanding == 4) break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    {
      std::lock_guard<std::mutex> lock(slow.mu);
      CHECK(slow.outstanding == 4);
    }
    const auto t0 = Clock::now();
    CHECK(depz_pipeline_stop(run.p) == DEPZ_OK);
    // the frames in flight dropped; their runs end (at most one run's time)
    CHECK(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count() < 2000);
  }
  CHECK(slow.outstanding == 0);
}

namespace {

// A program's own model on the asynchronous path (the vtable's submit / wait / complete /
// cancel): it gives depth in metres, every pixel of frame n's map n + 1, so a frame the
// temporal filter left alone shows n + 1 and a blended one does not. A run ends only when
// its number is below `released` (the gate: the frames after it stay in flight).
struct GatedDepthModel {
  std::mutex mu;
  std::condition_variable cv;
  int64_t released = 0;
  struct Run {
    int64_t id;
    int32_t w, h;
  };
  std::vector<std::unique_ptr<Run>> runs;
  int cancels = 0, completes = 0;
  // complete gives back this reference (a program's garbage collector freeing the
  // inference's last owner inside a callback of a run: on the run thread)
  std::atomic<depz_inference *> drop_in_complete{nullptr};
  // wait blocks until the gate opens, whatever its timeout (a binding whose model's wait needs
  // the thread that is calling stop: a main thread, a looper)
  bool wait_ignores_timeout = false;
  std::atomic<int> releases{0};

  void release_up_to(int64_t n) {
    {
      std::lock_guard<std::mutex> lock(mu);
      released = n;
    }
    cv.notify_all();
  }
  size_t submitted() {
    std::lock_guard<std::mutex> lock(mu);
    return runs.size();
  }

  depz_model_vtable_t vtable() {
    depz_model_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.slug = "gated";
    vt.user = this;
    vt.outputs_depth = 1;
    vt.max_concurrent_runs = 2;
    vt.infer = [](void *, const depz_image_t *, const depz_image_t *, float *, int32_t) {
      return static_cast<depz_status>(DEPZ_E_INTERNAL);  // never: the pipeline submits
    };
    vt.submit = [](void *u, const depz_image_t *left, const depz_image_t *, void **run) {
      auto *m = static_cast<GatedDepthModel *>(u);
      std::lock_guard<std::mutex> lock(m->mu);
      m->runs.push_back(std::make_unique<Run>(Run{int64_t(m->runs.size()), left->width, left->height}));
      *run = m->runs.back().get();
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.wait = [](void *u, void *run, int32_t timeout_ms) {
      auto *m = static_cast<GatedDepthModel *>(u);
      auto *r = static_cast<Run *>(run);
      std::unique_lock<std::mutex> lock(m->mu);
      if (m->wait_ignores_timeout) {
        m->cv.wait(lock, [&] { return r->id < m->released; });
        return static_cast<depz_status>(DEPZ_OK);
      }
      return m->cv.wait_for(lock, std::chrono::milliseconds(timeout_ms), [&] { return r->id < m->released; })
                 ? static_cast<depz_status>(DEPZ_OK)
                 : static_cast<depz_status>(DEPZ_E_TIMEOUT);
    };
    vt.complete = [](void *u, void *run, float *out, int32_t stride) {
      auto *m = static_cast<GatedDepthModel *>(u);
      auto *r = static_cast<Run *>(run);
      {
        std::lock_guard<std::mutex> lock(m->mu);
        m->completes++;
      }
      if (depz_inference *last = m->drop_in_complete.exchange(nullptr)) depz_inference_release(last);
      for (int32_t y = 0; y < r->h; y++)
        for (int32_t x = 0; x < r->w; x++)
          reinterpret_cast<float *>(reinterpret_cast<unsigned char *>(out) + y * stride)[x] = float(r->id + 1);
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.cancel = [](void *u, void *) {
      auto *m = static_cast<GatedDepthModel *>(u);
      std::lock_guard<std::mutex> lock(m->mu);
      m->cancels++;
    };
    vt.release = [](void *u) { static_cast<GatedDepthModel *>(u)->releases++; };
    return vt;
  }
};

}  // namespace

// depz_pipeline_filter_reset with frames in flight on the asynchronous path (the depth
// stage's post() through DepthPending::finish, in frame order): the reset is done once,
// between two frames: the first frame the filters see after the call is its own again,
// every other one is blended, no frame is lost.
TEST_CASE("frames in flight: a filter reset is done once, between two frames, in frame order") {
  depz_context *ctx = nullptr;
  REQUIRE(depz_context_create(nullptr, &ctx) == DEPZ_OK);
  {
    Source source;
    source.n = 10;
    GatedDepthModel model;
    const depz_model_vtable_t vt = model.vtable();
    depz_inference *inf = nullptr;
    REQUIRE(depz_inference_create_custom(ctx, &vt, &inf) == DEPZ_OK);
    depz_stage *depth = nullptr;
    REQUIRE(depz_depth_stage_create(inf, &depth) == DEPZ_OK);
    depz_inference_release(inf);
    depz_source *src = source.make(ctx);
    depz_pipeline_config_t c;
    depz_pipeline_config_init(&c);
    c.output_drop_policy = DEPZ_DROP_BLOCK;
    c.max_output_queue = 64;
    c.streams = DEPZ_STREAM_DEPTH;
    c.pipeline_depth = 3;
    depz_pipeline *p = nullptr;
    REQUIRE(depz_pipeline_create(src, &depth, 1, &c, &p) == DEPZ_OK);
    REQUIRE(depz_control_set_number(p, DEPZ_SCOPE_FILTER, "temporal_ema", "enabled", 1) == DEPZ_OK);
    REQUIRE(depz_control_set_number(p, DEPZ_SCOPE_FILTER, "temporal_ema", "alpha", 0.5) == DEPZ_OK);
    // the model's map steps by one metre a frame: motion for the gate, the test checks the reset
    REQUIRE(depz_control_set_number(p, DEPZ_SCOPE_FILTER, "temporal_ema", "motion_gate", 0) == DEPZ_OK);
    REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);

    // (frame number, the map's first value)
    std::vector<std::pair<int64_t, float>> got;
    const auto take = [&](size_t count) {
      const auto until = Clock::now() + std::chrono::seconds(10);
      while (got.size() < count && Clock::now() < until) {
        depz_frame *f = nullptr;
        if (depz_pipeline_get(p, 50, &f) != DEPZ_OK) continue;
        depz_frame_info_t info{};
        info.struct_size = sizeof info;
        REQUIRE(depz_frame_info(f, &info) == DEPZ_OK);
        depz_image_t z{};
        z.struct_size = sizeof z;
        REQUIRE(depz_frame_image(f, DEPZ_IMAGE_DEPTH, &z) == DEPZ_OK);
        got.emplace_back(info.frame_number, *static_cast<const float *>(z.data));
        depz_frame_release(f);
      }
    };
    // frames 0..2 through: 0 its own, 1 and 2 blended
    model.release_up_to(3);
    take(3);
    REQUIRE(got.size() == 3);
    // frames 3, 4, 5 in flight (pipeline_depth 3), held at the gate: the reset asked now
    {
      const auto until = Clock::now() + std::chrono::seconds(10);
      while (model.submitted() < 6 && Clock::now() < until) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    REQUIRE(model.submitted() == 6);
    REQUIRE(depz_pipeline_filter_reset(p, "temporal_ema") == DEPZ_OK);
    model.release_up_to(1000);
    take(size_t(source.n));

    std::vector<int64_t> numbers, own;
    for (const auto &[n, v] : got) {
      numbers.push_back(n);
      if (v == float(n + 1)) own.push_back(n);
    }
    std::vector<int64_t> want(size_t(source.n));
    for (int64_t i = 0; i < source.n; i++) want[size_t(i)] = i;
    CHECK(numbers == want);                         // in order, none lost
    CHECK(own == std::vector<int64_t>{0, 3});       // the first frame, and the first after the reset only
    CHECK(model.cancels == 0);                      // no frame in flight dropped for it
    depz_pipeline_stop(p);
    depz_pipeline_release(p);
    depz_stage_release(depth);
    depz_source_release(src);
  }
  depz_context_release(ctx);
}

// The inference's last reference given back on its own run thread (inside a run's
// complete: a program's garbage collector, as the Python binding's own model): it cannot
// wait for that thread; the runs still end (each completed or cancelled once), then
// release, on that thread - no std::terminate (a join of itself). A pipeline's stop ends
// its runs (B3), so the runs are the runner's own here, with no pipeline holding the model.
TEST_CASE("frames in flight: an own model's inference may end inside its own run's complete") {
  depz_context *ctx = nullptr;
  REQUIRE(depz_context_create(nullptr, &ctx) == DEPZ_OK);
  {
    GatedDepthModel model;
    const depz_model_vtable_t vt = model.vtable();
    depz_inference *inf = nullptr;
    REQUIRE(depz_inference_create_custom(ctx, &vt, &inf) == DEPZ_OK);
    REQUIRE(inf->runner != nullptr);
    std::vector<uint8_t> bgr(size_t(8) * 4 * 3, 0);
    depz_image_t img{};
    img.struct_size = sizeof img;
    img.width = 8;
    img.height = 4;
    img.stride_bytes = 8 * 3;
    img.format = DEPZ_PIX_BGR8;
    img.data = bgr.data();
    std::vector<std::shared_ptr<depz::inference_async::Job>> jobs;
    for (int i = 0; i < 3; i++) jobs.push_back(inf->runner->submit(&img, &img));
    REQUIRE(model.submitted() == 3);
    // the test's reference is the inference's last: given back inside the first run's complete
    model.drop_in_complete = inf;
    model.release_up_to(1000);
    const auto until = Clock::now() + std::chrono::seconds(10);
    while (model.releases == 0 && Clock::now() < until) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    CHECK(model.releases == 1);
    std::lock_guard<std::mutex> lock(model.mu);
    CHECK(model.completes + model.cancels == 3);  // every run ended once, before release
    CHECK(model.completes >= 1);
  }
  depz_context_release(ctx);
}

// stop with an own model's runs held at its gate (its wait keeps its timeout): each run is
// aborted (Job::abort; the runner cancels it at its next wait), none waited for by stop, none
// completed after it; every run ends once, then release.
TEST_CASE("frames in flight: stop cancels an own model's runs held at its gate, once each") {
  depz_context *ctx = nullptr;
  REQUIRE(depz_context_create(nullptr, &ctx) == DEPZ_OK);
  {
    Source source;
    source.n = 1000;
    GatedDepthModel model;
    const depz_model_vtable_t vt = model.vtable();
    depz_inference *inf = nullptr;
    REQUIRE(depz_inference_create_custom(ctx, &vt, &inf) == DEPZ_OK);
    depz_stage *depth = nullptr;
    REQUIRE(depz_depth_stage_create(inf, &depth) == DEPZ_OK);
    depz_source *src = source.make(ctx);
    depz_pipeline_config_t c;
    depz_pipeline_config_init(&c);
    c.streams = DEPZ_STREAM_DEPTH;
    c.pipeline_depth = 3;
    depz_pipeline *p = nullptr;
    REQUIRE(depz_pipeline_create(src, &depth, 1, &c, &p) == DEPZ_OK);
    REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
    {
      const auto until = Clock::now() + std::chrono::seconds(10);
      while (model.submitted() < 3 && Clock::now() < until) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    REQUIRE(model.submitted() == 3);
    const auto t0 = Clock::now();
    CHECK(depz_pipeline_stop(p) == DEPZ_OK);
    CHECK(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count() < 1000);
    {  // the runner cancels each at its next wait
      const auto until = Clock::now() + std::chrono::seconds(10);
      for (;;) {
        {
          std::lock_guard<std::mutex> lock(model.mu);
          if (model.cancels == 3 || Clock::now() >= until) break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
      }
    }
    model.release_up_to(1000);  // the gate opens after the stop: nothing completes now
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    {
      std::lock_guard<std::mutex> lock(model.mu);
      CHECK(model.cancels == 3);
      CHECK(model.completes == 0);
    }
    depz_pipeline_release(p);
    depz_stage_release(depth);
    depz_source_release(src);
    depz_inference_release(inf);
    CHECK(model.releases == 1);
    std::lock_guard<std::mutex> lock(model.mu);
    CHECK(model.completes + model.cancels == 3);
  }
  depz_context_release(ctx);
}

// An own model's runs are the program's: stop cancels them and does not wait for them. A
// binding serves the model's callbacks on one thread (Node's main thread, a sync context, the
// main actor, a looper); stop called there while a run waits for that thread must not wait for
// the run (it would hang until stop's grace ran out).
TEST_CASE("frames in flight: stop does not wait for an own model's run held by its program") {
  depz_context *ctx = nullptr;
  REQUIRE(depz_context_create(nullptr, &ctx) == DEPZ_OK);
  {
    Source source;
    source.n = 1000;
    GatedDepthModel model;
    model.wait_ignores_timeout = true;
    const depz_model_vtable_t vt = model.vtable();
    depz_inference *inf = nullptr;
    REQUIRE(depz_inference_create_custom(ctx, &vt, &inf) == DEPZ_OK);
    depz_stage *depth = nullptr;
    REQUIRE(depz_depth_stage_create(inf, &depth) == DEPZ_OK);
    depz_source *src = source.make(ctx);
    depz_pipeline_config_t c;
    depz_pipeline_config_init(&c);
    c.streams = DEPZ_STREAM_DEPTH;
    c.pipeline_depth = 3;
    depz_pipeline *p = nullptr;
    REQUIRE(depz_pipeline_create(src, &depth, 1, &c, &p) == DEPZ_OK);
    REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
    {
      const auto until = Clock::now() + std::chrono::seconds(10);
      while (model.submitted() < 3 && Clock::now() < until) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    REQUIRE(model.submitted() == 3);
    const auto t0 = Clock::now();
    CHECK(depz_pipeline_stop(p) == DEPZ_OK);  // the run thread is inside the model's wait
    CHECK(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count() < 1000);
    model.release_up_to(1000);  // the program's thread is free again: its run ends
    depz_pipeline_release(p);
    depz_stage_release(depth);
    depz_source_release(src);
    depz_inference_release(inf);
    const auto until = Clock::now() + std::chrono::seconds(10);
    while (model.releases == 0 && Clock::now() < until) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    CHECK(model.releases == 1);
    std::lock_guard<std::mutex> lock(model.mu);
    CHECK(model.cancels == 3);    // the run whose wait returned after the stop: cancelled too
    CHECK(model.completes == 0);  // nothing completes after the stop
  }
  depz_context_release(ctx);
}

// run_commands nests (a command's frames in flight finishing into a full block-policy
// queue serve the commands again while it waits): the inner run's end puts the outer's
// "between two frames" back, so a calibration change the outer command makes after it is
// still rebuilt at once (depz::base::rebuild_geometry), not left to the next frame.
TEST_CASE("frames in flight: nested runs of the commands keep the outer one's mark") {
  depz_context *ctx = nullptr;
  REQUIRE(depz_context_create(nullptr, &ctx) == DEPZ_OK);
  Source source;
  SlowStage slow;
  depz_source *src = source.make(ctx);
  depz_stage *stage = slow.make();
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, &stage, 1, nullptr, &p) == DEPZ_OK);  // not started: no worker
  CHECK_FALSE(p->running_commands);
  {
    const depz::base::RunningCommands outer(p);
    CHECK(p->running_commands);
    {
      const depz::base::RunningCommands inner(p);
      CHECK(p->running_commands);
    }
    CHECK(p->running_commands);  // the outer command is still running
  }
  CHECK_FALSE(p->running_commands);
  depz_pipeline_release(p);
  depz_stage_release(stage);
  depz_source_release(src);
  depz_context_release(ctx);
}

#ifdef DEPZ_TEST_RECORDING
namespace {

// A recording's pipeline (it has a calibration: corrections and regions apply) with the
// stand-in stage, its runs held at a closed gate until the frames in flight are known.
struct RecordingRun {
  depz_context *ctx = nullptr;
  depz_source *src = nullptr;
  depz_stage *stage = nullptr;
  depz_pipeline *p = nullptr;
  RecordingRun(SlowStage &slow, bool photo, int32_t canvas_side = 0, bool start = true) {
    REQUIRE(depz_context_create(nullptr, &ctx) == DEPZ_OK);
    const std::string path = DEPZ_TEST_RECORDING;
    depz_replay_options_t o;
    depz_replay_options_init(&o);
    o.replay_mode = DEPZ_REPLAY_EVERY_FRAME;
    o.pace_playback = DEPZ_SWITCH_OFF;
    o.loop = 1;  // unpaced, the short recording would end before a later request (a photo) is taken
    REQUIRE(depz_source_create_recording(ctx, path.c_str(), &o, &src) == DEPZ_OK);
    stage = slow.make();
    depz_recal_config_t rc;
    depz_recal_config_init(&rc);
    rc.mode = DEPZ_RECAL_OFF;
    depz_pipeline_config_t c;
    depz_pipeline_config_init(&c);
    c.output_drop_policy = DEPZ_DROP_BLOCK;
    c.max_output_queue = 64;
    c.recalibration = &rc;
    if (photo) c.photo_mode = DEPZ_SWITCH_ON;
    if (canvas_side > 0) c.canvas_width = c.canvas_height = canvas_side;  // another aspect than the eye's
    REQUIRE(depz_pipeline_create(src, &stage, 1, &c, &p) == DEPZ_OK);
    REQUIRE(depz_control_set_text(p, DEPZ_SCOPE_PIPELINE, nullptr, "replay_calibration_mode", "none") == DEPZ_OK);
    if (start) REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  }
  std::vector<int64_t> take(int32_t wait_ms) {
    std::vector<int64_t> got;
    const auto until = Clock::now() + std::chrono::milliseconds(wait_ms);
    while (Clock::now() < until) {
      depz_frame *f = nullptr;
      if (depz_pipeline_get(p, 50, &f) != DEPZ_OK) continue;
      depz_frame_info_t info{};
      info.struct_size = sizeof info;
      REQUIRE(depz_frame_info(f, &info) == DEPZ_OK);
      got.push_back(info.frame_number);
      depz_frame_release(f);
    }
    return got;
  }
  ~RecordingRun() {
    depz_pipeline_stop(p);
    depz_pipeline_release(p);
    depz_stage_release(stage);
    depz_source_release(src);
    depz_context_release(ctx);
  }
};

// Waits until `n` frames are in flight (the gate closed: none ends); their numbers.
std::set<int64_t> held(SlowStage &slow, int n) {
  const auto until = Clock::now() + std::chrono::seconds(10);
  while (Clock::now() < until) {
    {
      std::lock_guard<std::mutex> lock(slow.mu);
      if (slow.outstanding >= n) return slow.in_flight;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  FAIL("the frames did not come in flight");
  return {};
}

bool none_of(const std::vector<int64_t> &got, const std::set<int64_t> &dropped) {
  for (int64_t f : got)
    if (dropped.count(f) != 0) return false;
  return true;
}

}  // namespace

TEST_CASE("frames in flight: a correction drops them first (_patch_calibration's drain)") {
  SlowStage slow;
  slow.runs = 1;
  slow.delay = std::chrono::milliseconds(1);
  slow.gate_open = false;
  RecordingRun run(slow, false);
  const std::set<int64_t> before = held(slow, 2);  // pipeline_depth 2: 1 run + 1
  // a worker command between frames: the frames in flight were rectified with the old calibration
  REQUIRE(depz_pipeline_apply_correction(run.p, 0.001, 0.0, 0.0, 0.0) == DEPZ_OK);
  slow.open_gate();
  const std::vector<int64_t> got = run.take(1500);
  CHECK(!got.empty());
  CHECK(none_of(got, before));
}

TEST_CASE("frames in flight: a region change drops them first (_change_stage's drain)") {
  SlowStage slow;
  slow.runs = 1;
  slow.delay = std::chrono::milliseconds(1);
  slow.gate_open = false;
  RecordingRun run(slow, false);
  const std::set<int64_t> before = held(slow, 2);
  depz_roi_t roi{};
  roi.struct_size = sizeof roi;
  roi.x = 0.25;
  roi.y = 0.25;
  roi.w = 0.5;
  roi.h = 0.5;
  roi.frame_width = 64;  // the stand-in has no model input: any region of at least 32 px
  REQUIRE(depz_pipeline_set_roi(run.p, &roi) == DEPZ_OK);
  slow.open_gate();
  const std::vector<int64_t> got = run.take(1500);
  CHECK(!got.empty());
  CHECK(none_of(got, before));
}

TEST_CASE("frames in flight: a photo's frame in flight is counted for recalibration's deferral") {
  SlowStage slow;
  slow.runs = 1;
  slow.delay = std::chrono::milliseconds(1);
  slow.gate_open = false;
  RecordingRun run(slow, true);
  REQUIRE(depz_pipeline_request_photo(run.p) == DEPZ_OK);
  held(slow, 1);  // the photo's frame, at the closed gate
  {
    // the request is used up at submit (photo_pending false), its frame in flight: what
    // RecalSession::photo_in_progress reads besides photo_pending. The worker counts the frame
    // just after the stage took it (held sees the stage's count): a moment later.
    const auto until = Clock::now() + std::chrono::seconds(5);
    std::unique_lock<std::mutex> lock(run.p->qmu);
    while (run.p->snapshots_in_flight == 0 && Clock::now() < until) {
      lock.unlock();
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      lock.lock();
    }
    CHECK_FALSE(run.p->photo_pending);
    CHECK(run.p->snapshots_in_flight == 1);
  }
  slow.open_gate();
  depz_frame *photo = nullptr;
  REQUIRE(depz_pipeline_wait_photo(run.p, 5000, &photo) == DEPZ_OK);
  depz_frame_release(photo);
  std::lock_guard<std::mutex> lock(run.p->qmu);
  CHECK(run.p->snapshots_in_flight == 0);
}

TEST_CASE("frames in flight: a photo dropped by a change is taken again (_ask_photo_again)") {
  // depz_pipeline_wait_photo waited until the pipeline stopped: the request was used up at submit
  // and its frame was thrown away with the others.
  SlowStage slow;
  slow.runs = 1;
  slow.delay = std::chrono::milliseconds(1);
  slow.gate_open = false;
  RecordingRun run(slow, true);
  REQUIRE(depz_pipeline_request_photo(run.p) == DEPZ_OK);
  const std::set<int64_t> before = held(slow, 1);
  REQUIRE(depz_pipeline_apply_correction(run.p, 0.001, 0.0, 0.0, 0.0) == DEPZ_OK);
  slow.open_gate();
  depz_frame *photo = nullptr;
  REQUIRE(depz_pipeline_wait_photo(run.p, 5000, &photo) == DEPZ_OK);
  depz_frame_info_t info{};
  info.struct_size = sizeof info;
  REQUIRE(depz_frame_info(photo, &info) == DEPZ_OK);
  CHECK(info.is_snapshot == 1);
  CHECK(before.count(info.frame_number) == 0);  // a frame of the new calibration
  depz_frame_release(photo);
  std::lock_guard<std::mutex> lock(run.p->qmu);
  CHECK_FALSE(run.p->photo_pending);  // one photo, not one more
  CHECK(run.p->snapshots_in_flight == 0);
}

namespace {

// A program's own source (the vtable's calibration) whose active calibration moves at a
// frame: the recording's calibration at the open, a new one made of it at the grab of
// `move_at` (as a FrameSource whose active_calibration changes).
struct MovingCalibrationSource {
  int32_t w = 0, h = 0;
  std::vector<unsigned char> pixels;
  int64_t n = 16, move_at = 6;
  std::atomic<int64_t> frames{0};
  depz_calibration *first = nullptr;  // the test's own reference
  bool opened = false;
  std::atomic<int> given{0};

  explicit MovingCalibrationSource(depz_context *ctx) {
    depz_source *r = nullptr;
    depz_replay_options_t o;
    depz_replay_options_init(&o);
    REQUIRE(depz_source_create_recording(ctx, DEPZ_TEST_RECORDING, &o, &r) == DEPZ_OK);
    REQUIRE(depz_source_open(r) == DEPZ_OK);
    depz_source_info_t ri{};
    ri.struct_size = sizeof ri;
    REQUIRE(depz_source_info(r, &ri) == DEPZ_OK);
    w = ri.width;
    h = ri.height;
    REQUIRE(depz_source_base_calibration(r, &first) == DEPZ_OK);
    depz_source_release(r);
    pixels.assign(size_t(w) * size_t(h) * 3, 128);
  }
  // The pair of eyes of a case of contracts/calibration/sdk_json_vectors.json; it never moves.
  MovingCalibrationSource(const char *vectors, const std::string &name, int64_t count) : n(count), move_at(count + 1) {
    std::ifstream in(vectors);
    const nlohmann::json all = nlohmann::json::parse(in);
    for (const auto &c : all.at("cases"))
      if (c.at("case") == name)
        REQUIRE(depz_calibration_from_json(c.at("wire").dump().c_str(), &first) == DEPZ_OK);
    depz_calibration_info_t info{};
    info.struct_size = sizeof info;
    REQUIRE(depz_calibration_info(first, &info) == DEPZ_OK);
    w = 2 * info.image_width;
    h = info.image_height;
    pixels.assign(size_t(w) * size_t(h) * 3, 128);
  }
  ~MovingCalibrationSource() { depz_calibration_release(first); }

  static depz_status calibration(void *u, depz_calibration **out) {
    auto *s = static_cast<MovingCalibrationSource *>(u);
    *out = nullptr;
    const bool at_open = !s->opened;
    s->opened = true;
    if (!at_open && s->frames != s->move_at + 1) return DEPZ_OK;  // unchanged
    depz_calibration_info_t info{};
    info.struct_size = sizeof info;
    if (depz_status st = depz_calibration_info(s->first, &info)) return st;
    // another object each time, the second at twice the size (scaled to the frames again)
    const int32_t k = at_open ? 1 : 2;
    if (depz_status st = depz_calibration_rescaled(s->first, info.image_width * k, info.image_height * k, out))
      return st;
    s->given++;
    return DEPZ_OK;
  }

  depz_source *make(depz_context *ctx) {
    depz_source_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.user = this;
    vt.open = [](void *u, depz_source_info_t *info) {
      auto *s = static_cast<MovingCalibrationSource *>(u);
      info->width = s->w;
      info->height = s->h;
      info->is_stereo = 1;
      std::strcpy(info->name, "moving calibration");
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.grab = [](void *u, int32_t timeout_ms, depz_image_t *img, int64_t *pts) {
      auto *s = static_cast<MovingCalibrationSource *>(u);
      if (s->frames >= s->n) {
        std::this_thread::sleep_for(std::chrono::milliseconds(std::min(timeout_ms, 20)));
        return static_cast<depz_status>(DEPZ_E_TIMEOUT);
      }
      img->data = s->pixels.data();
      img->width = s->w;
      img->height = s->h;
      img->stride_bytes = s->w * 3;
      img->format = DEPZ_PIX_BGR8;
      *pts = s->frames++ * 33'000;
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.close = [](void *) { return static_cast<depz_status>(DEPZ_OK); };
    vt.calibration = calibration;
    depz_source *s = nullptr;
    REQUIRE(depz_source_create_custom(ctx, &vt, &s) == DEPZ_OK);
    return s;
  }
};

}  // namespace

// The reference's _sync_calibration_to_source runs for any source whose
// active_calibration changed, a program's own included: the frames in flight are finished
// with the canvas they were made on (_complete_inflight), none is lost. Only a correction,
// a calibration control or a stage's change of the canvas drops them (the cases above).
TEST_CASE("frames in flight: an own source's calibration change finishes them (_sync_calibration_to_source)") {
  depz_context *ctx = nullptr;
  REQUIRE(depz_context_create(nullptr, &ctx) == DEPZ_OK);
  {
    MovingCalibrationSource source(ctx);
    SlowStage slow;
    slow.runs = 2;  // pipeline_depth 3: frames in flight when the calibration moves
    slow.delay = std::chrono::milliseconds(40);
    depz_source *src = source.make(ctx);
    depz_stage *stage = slow.make();
    depz_recal_config_t rc;
    depz_recal_config_init(&rc);
    rc.mode = DEPZ_RECAL_OFF;
    depz_pipeline_config_t c;
    depz_pipeline_config_init(&c);
    c.output_drop_policy = DEPZ_DROP_BLOCK;
    c.max_output_queue = 64;
    c.recalibration = &rc;
    depz_pipeline *p = nullptr;
    REQUIRE(depz_pipeline_create(src, &stage, 1, &c, &p) == DEPZ_OK);
    REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
    std::vector<int64_t> got;
    const auto until = Clock::now() + std::chrono::seconds(10);
    while (got.size() < size_t(source.n) && Clock::now() < until) {
      depz_frame *f = nullptr;
      if (depz_pipeline_get(p, 50, &f) != DEPZ_OK) continue;
      depz_frame_info_t info{};
      info.struct_size = sizeof info;
      REQUIRE(depz_frame_info(f, &info) == DEPZ_OK);
      got.push_back(info.frame_number);
      depz_frame_release(f);
    }
    std::vector<int64_t> want(size_t(source.n));
    for (int64_t i = 0; i < source.n; i++) want[size_t(i)] = i;
    CHECK(source.given == 2);  // the open's and the moved one
    CHECK(got == want);         // no frame lost in flight
    CHECK(slow.finished == source.n);
    depz_pipeline_stop(p);
    depz_pipeline_release(p);
    depz_stage_release(stage);
    depz_source_release(src);
    CHECK(slow.outstanding == 0);
  }
  depz_context_release(ctx);
}

// Python: test_view_change_flow.py. DEPZ_DROP_BLOCK, a full queue, one thread that reads and turns
// the window: the window's command finishes the frames in flight. It does not wait for room that
// only its caller can make, and what it finished goes out behind the packet that waits. The same
// with a thread of its own that reads, slower than the source.
TEST_CASE("frames in flight: a window turned while a packet waits for room: no wait, all frames, in order") {
  bool own_reader = false;
  SUBCASE("by the one who reads") {}
  SUBCASE("by another thread") { own_reader = true; }
  depz_context *ctx = nullptr;
  REQUIRE(depz_context_create(nullptr, &ctx) == DEPZ_OK);
  {
    MovingCalibrationSource source(DEPZ_TEST_WIRES, "kb4_stereo", 24);
    SlowStage slow;
    slow.delay = std::chrono::milliseconds(20);
    depz_source *src = source.make(ctx);
    depz_stage *stage = slow.make();
    depz_recal_config_t rc;
    depz_recal_config_init(&rc);
    rc.mode = DEPZ_RECAL_OFF;
    depz_pipeline_config_t c;
    depz_pipeline_config_init(&c);
    c.output_drop_policy = DEPZ_DROP_BLOCK;
    c.max_output_queue = 1;
    c.recalibration = &rc;
    depz_pipeline *p = nullptr;
    REQUIRE(depz_pipeline_create(src, &stage, 1, &c, &p) == DEPZ_OK);
    REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
    std::vector<int64_t> got, want;
    const auto take = [&](size_t count, int pause_ms = 0) {
      const auto until = Clock::now() + std::chrono::seconds(10);
      for (const size_t end = got.size() + count; got.size() < end && Clock::now() < until;) {
        depz_frame *f = nullptr;
        if (depz_pipeline_get(p, 50, &f) != DEPZ_OK) continue;
        depz_frame_info_t info{};
        info.struct_size = sizeof info;
        REQUIRE(depz_frame_info(f, &info) == DEPZ_OK);
        got.push_back(info.frame_number);
        depz_frame_release(f);
        std::this_thread::sleep_for(std::chrono::milliseconds(pause_ms));
      }
    };
    std::thread reader;
    if (own_reader) reader = std::thread([&] { take(size_t(source.n), 100); });
    for (int i = 0; i < 4; i++) {
      std::this_thread::sleep_for(std::chrono::milliseconds(400));  // the queue is full: the worker waits for room
      const auto t0 = Clock::now();
      CHECK(depz_control_set_number(p, DEPZ_SCOPE_VIEW, nullptr, "azimuth_deg", 5.0 * (i + 1)) == DEPZ_OK);
      CHECK(Clock::now() - t0 < std::chrono::seconds(5));
      if (!own_reader) take(4);
    }
    if (own_reader) reader.join();
    else take(8);
    for (int64_t n = 0; n < source.n; n++) want.push_back(n);
    std::string order;
    for (const int64_t n : got) order += std::to_string(n) + " ";
    INFO(order);
    CHECK(got == want);
    depz_pipeline_stop(p);
    depz_pipeline_release(p);
    depz_stage_release(stage);
    depz_source_release(src);
    CHECK(slow.outstanding == 0);
  }
  depz_context_release(ctx);
}

namespace {

// The canvas the pipeline's calibration has now (depz_pipeline_calibration's layout):
// false when it has none.
bool layout_now(depz_pipeline *p, depz_canvas_layout_t &out) {
  depz_calibration *cal = nullptr;
  if (depz_pipeline_calibration(p, &cal) != DEPZ_OK) return false;
  out = depz_canvas_layout_t{};
  out.struct_size = sizeof out;
  const depz_status s = depz_calibration_canvas_layout(cal, &out);
  depz_calibration_release(cal);
  return s == DEPZ_OK;
}

bool same_layout(const depz_canvas_layout_t &a, const depz_canvas_layout_t &b) {
  return a.scale == b.scale && a.valid_w == b.valid_w && a.valid_h == b.valid_h && a.pad_x == b.pad_x &&
         a.pad_y == b.pad_y && a.canvas_width == b.canvas_width && a.canvas_height == b.canvas_height;
}

}  // namespace

// The reference's _handle_set_calibration_control drains the frames in flight, sets the
// control and rebuilds the geometry before set() returns: whoever reads the calibration
// right after the call (PipelineInfo.canvas_layout, the calibration getter, a frame's
// rectification) has the new canvas, also while the worker waits on a run in flight and
// takes no frame (here: the stand-in's runs held at a closed gate).
TEST_CASE("frames in flight: a calibration control's canvas is in force when set() returns") {
  SlowStage slow;
  slow.runs = 1;
  slow.delay = std::chrono::milliseconds(1);
  slow.gate_open = false;
  RecordingRun run(slow, false, 64);  // a square canvas: the eye (wider) padded or cropped
  const std::set<int64_t> before = held(slow, 2);  // the worker waits on them: no frame taken
  depz_canvas_layout_t padded{}, cropped{}, back{};
  REQUIRE(layout_now(run.p, padded));
  REQUIRE(depz_control_set_text(run.p, DEPZ_SCOPE_CALIBRATION, nullptr, "canvas_fit_mode", "fill-with-cropping") ==
          DEPZ_OK);
  REQUIRE(layout_now(run.p, cropped));  // before the next frame: the rebuild was the command's
  CHECK_FALSE(same_layout(padded, cropped));
  REQUIRE(depz_control_set_text(run.p, DEPZ_SCOPE_CALIBRATION, nullptr, "canvas_fit_mode",
                                "fit-with-padding-middle") == DEPZ_OK);
  REQUIRE(layout_now(run.p, back));
  CHECK(same_layout(padded, back));
  slow.open_gate();
  const std::vector<int64_t> got = run.take(1000);
  CHECK(!got.empty());          // frames go on
  CHECK(none_of(got, before));  // the frames made with the old canvas were dropped
}

// Polls cond until it holds or 10 s have passed (a loaded machine schedules late).
template <class F>
bool until_true(F cond) {
  const auto deadline = Clock::now() + std::chrono::seconds(10);
  while (!cond()) {
    if (Clock::now() > deadline) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  return true;
}

// A calibration control set racing stop(): either applied or refused (not running), never a
// hang or a use of what stop released (the sanitizer build runs it).
TEST_CASE("frames in flight: a calibration control set racing stop neither hangs nor crashes") {
  for (int round = 0; round < 5; round++) {
    SlowStage slow;
    slow.runs = 1;
    slow.delay = std::chrono::milliseconds(2);
    RecordingRun run(slow, false, 64);
    run.take(50);
    std::atomic<bool> go{true};
    std::atomic<int> sets{0};
    std::thread setter([&] {
      const char *modes[] = {"fill-with-cropping", "fit-with-padding-middle"};
      for (int i = 0; go; i++) {
        const depz_status s = depz_control_set_text(run.p, DEPZ_SCOPE_CALIBRATION, nullptr, "canvas_fit_mode", modes[i % 2]);
        CHECK((s == DEPZ_OK || s == DEPZ_E_INVALID_STATE));
        sets++;
      }
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(20 + 7 * round));
    const auto t0 = Clock::now();
    CHECK(depz_pipeline_stop(run.p) == DEPZ_OK);
    CHECK(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count() < 5000);
    // a few sets on the stopped pipeline too: waited for (a loaded machine may not have run
    // the setter yet), with a deadline
    const int at_stop = sets.load();
    CHECK(until_true([&] { return sets.load() > at_stop + 2; }));
    go = false;
    setter.join();
    CHECK(sets > 0);
    depz_canvas_layout_t after{};
    CHECK(layout_now(run.p, after));  // stopped: the last set's canvas, built in place
  }
}

// A calibration control set racing start() on a pipeline never started: applied (to the
// canvas start builds, or the worker's command once it runs) or refused, never a hang or a
// crash; once running, a set's canvas is in force when it returns.
TEST_CASE("frames in flight: a calibration control set racing start neither hangs nor crashes") {
  for (int round = 0; round < 5; round++) {
    SlowStage slow;
    slow.runs = 1;
    slow.delay = std::chrono::milliseconds(2);
    RecordingRun run(slow, false, 64, false);
    std::atomic<bool> go{true};
    std::atomic<int> sets{0};
    std::thread setter([&] {
      const char *modes[] = {"fill-with-cropping", "fit-with-padding-middle"};
      for (int i = 0; go; i++) {
        const depz_status s = depz_control_set_text(run.p, DEPZ_SCOPE_CALIBRATION, nullptr, "canvas_fit_mode", modes[i % 2]);
        CHECK((s == DEPZ_OK || s == DEPZ_E_INVALID_STATE || s == DEPZ_E_NOT_FOUND));
        sets++;
      }
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(3 * round));
    REQUIRE(depz_pipeline_start(run.p, nullptr, nullptr) == DEPZ_OK);
    // sets on the running pipeline: waited for, with a deadline (not a fixed 20 ms)
    const int at_start = sets.load();
    CHECK(until_true([&] { return sets.load() > at_start + 2; }));
    go = false;
    setter.join();
    CHECK(sets > 0);
    CHECK(until_true([&] { return !run.take(50).empty(); }));  // a frame, with a deadline (not a fixed 300 ms)
    depz_canvas_layout_t padded{}, cropped{};
    REQUIRE(depz_control_set_text(run.p, DEPZ_SCOPE_CALIBRATION, nullptr, "canvas_fit_mode",
                                  "fit-with-padding-middle") == DEPZ_OK);
    REQUIRE(layout_now(run.p, padded));
    REQUIRE(depz_control_set_text(run.p, DEPZ_SCOPE_CALIBRATION, nullptr, "canvas_fit_mode", "fill-with-cropping") ==
            DEPZ_OK);
    REQUIRE(layout_now(run.p, cropped));
    CHECK_FALSE(same_layout(padded, cropped));
  }
}
#endif

namespace {

// A stage whose runs behave as an engine's (depz::inference_async::Job): a run goes on in its
// own thread after its frame is dropped; a dropped frame's run that has not started never does
// (cancel). `runs` run at a time, each `delay`.
struct EngineLikeStage final : depz::base::AsyncStage {
  struct Job {
    std::mutex mu;
    std::condition_variable cv;
    bool started = false, finished = false, cancelled = false;
  };
  int32_t runs = 2;
  std::chrono::milliseconds delay{300};
  std::mutex mu;
  std::condition_variable cv;
  int slots_used = 0;
  std::atomic<int> started{0}, running{0}, ended{0}, threads{0};

  struct Pending final : depz::base::StagePending {
    std::shared_ptr<Job> job;
    explicit Pending(std::shared_ptr<Job> j) : job(std::move(j)) {}
    ~Pending() override { cancel(); }
    void cancel() override {
      std::lock_guard<std::mutex> lock(job->mu);
      if (!job->started) job->cancelled = true;
      job->cv.notify_all();
    }
    bool done() override {
      std::lock_guard<std::mutex> lock(job->mu);
      return job->finished;
    }
    bool wait(int64_t timeout_ms) override {
      std::unique_lock<std::mutex> lock(job->mu);
      return job->cv.wait_for(lock, std::chrono::milliseconds(timeout_ms), [&] { return job->finished; });
    }
    depz_status finish(depz_frame *) override { return DEPZ_OK; }
  };

  depz_status submit(depz_frame *, std::unique_ptr<depz::base::StagePending> *out) override {
    auto job = std::make_shared<Job>();
    threads++;
    std::thread([this, job] {
      {
        std::unique_lock<std::mutex> lock(mu);
        cv.wait(lock, [&] {
          std::lock_guard<std::mutex> jl(job->mu);
          return slots_used < runs || job->cancelled;
        });
        std::lock_guard<std::mutex> jl(job->mu);
        if (job->cancelled) {  // dropped before its run: finished, never run
          job->finished = true;
          job->cv.notify_all();
          threads--;
          return;
        }
        job->started = true;
        slots_used++;
      }
      started++;
      running++;
      std::this_thread::sleep_for(delay);  // the engine's run: not interrupted by a drop
      running--;
      ended++;
      {
        std::lock_guard<std::mutex> lock(mu);
        slots_used--;
      }
      cv.notify_all();
      std::lock_guard<std::mutex> jl(job->mu);
      job->finished = true;
      job->cv.notify_all();
      threads--;
    }).detach();
    *out = std::make_unique<Pending>(job);
    return DEPZ_OK;
  }
  int32_t parallel_runs() const override { return runs; }

  depz_stage *make() {
    depz_stage_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.name = "engine-like";
    vt.streams = DEPZ_STREAM_DEPTH;
    vt.user = this;
    vt.process = [](void *, depz_frame *) { return static_cast<depz_status>(DEPZ_E_INTERNAL); };  // never: submit
    depz_stage *st = nullptr;
    REQUIRE(depz_stage_create(&vt, &st) == DEPZ_OK);
    st->async = this;
    return st;
  }
};

}  // namespace

// B3 (live-camera matrix): depz_pipeline_stop returned while a stage's run was still going on
// its engine's thread, which then ended inside an engine the program released or tore down
// at exit (onnxruntime's "Non-zero status code returned while running Softmax node" at exit).
// The header's contract: after stop returns no SDK thread touches the pipeline, its source or
// its stages. The runs started are waited for; those not started are cancelled.
TEST_CASE("frames in flight: stop returns after the runs in flight ended; runs not started never start") {
  Source source;
  source.n = 1000;
  EngineLikeStage stage;
  depz_context *ctx = nullptr;
  REQUIRE(depz_context_create(nullptr, &ctx) == DEPZ_OK);
  depz_source *src = source.make(ctx);
  depz_stage *st = stage.make();
  depz_pipeline_config_t c;
  depz_pipeline_config_init(&c);
  c.pipeline_depth = 4;  // two running, two waiting for a slot
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, &st, 1, &c, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  const auto until = Clock::now() + std::chrono::seconds(5);
  while (Clock::now() < until && (stage.running.load() < 2 || stage.threads.load() < 4))
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  REQUIRE(stage.running.load() == 2);
  const auto t0 = Clock::now();
  CHECK(depz_pipeline_stop(p) == DEPZ_OK);
  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count();
  CHECK(stage.running.load() == 0);                   // no run going on after stop
  CHECK(stage.ended.load() == stage.started.load());  // every run started has ended
  CHECK(ms < 2000);                                   // one run's time, not the queue's
  const int started = stage.started.load();
  std::this_thread::sleep_for(std::chrono::milliseconds(400));
  CHECK(stage.started.load() == started);  // the cancelled ones never ran
  depz_pipeline_release(p);
  depz_stage_release(st);
  depz_source_release(src);
  depz_context_release(ctx);
  while (stage.threads.load() > 0) std::this_thread::sleep_for(std::chrono::milliseconds(2));
}

// A stop from a callback on the pipeline's own worker waited 5 s for that worker, then gave it up
// (a Swift pipeline let go inside its stage's call: its deinit stops it there).
TEST_CASE("frames in flight: a stop from the pipeline's own worker returns at once and ends it") {
  struct Own {
    std::atomic<depz_pipeline *> mine{nullptr};
    std::atomic<int64_t> stop_ms{-1};
    std::atomic<int> closes{0}, info_status{-1}, second_stop{-1};
    unsigned char pixels[4][16][3]{};
  } own;
  depz_context *ctx = nullptr;
  REQUIRE(depz_context_create(nullptr, &ctx) == DEPZ_OK);
  depz_source_vtable_t sv{};
  sv.struct_size = sizeof sv;
  sv.user = &own;
  sv.open = [](void *, depz_source_info_t *info) {
    info->width = 16;
    info->height = 4;
    info->is_stereo = 1;
    return static_cast<depz_status>(DEPZ_OK);
  };
  sv.grab = [](void *u, int32_t, depz_image_t *img, int64_t *pts) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
    img->data = static_cast<Own *>(u)->pixels;
    img->width = 16;
    img->height = 4;
    img->stride_bytes = 16 * 3;
    img->format = DEPZ_PIX_BGR8;
    *pts = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count();
    return static_cast<depz_status>(DEPZ_OK);
  };
  sv.close = [](void *u) {
    static_cast<Own *>(u)->closes++;
    return static_cast<depz_status>(DEPZ_OK);
  };
  depz_source *src = nullptr;
  REQUIRE(depz_source_create_custom(ctx, &sv, &src) == DEPZ_OK);
  depz_stage_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.name = "stops";
  vt.streams = DEPZ_STREAM_DEPTH;
  vt.user = &own;
  vt.process = [](void *u, depz_frame *) {
    auto *o = static_cast<Own *>(u);
    if (depz_pipeline *p = o->mine.exchange(nullptr)) {
      const auto t0 = Clock::now();
      const depz_status st = depz_pipeline_stop(p);
      // the callback goes on with its pipeline: no call of it waits for the stop either
      depz_pipeline_info_t info{};
      info.struct_size = sizeof info;
      o->info_status = depz_pipeline_info(p, &info);
      o->second_stop = depz_pipeline_stop(p);
      if (st == DEPZ_OK)
        o->stop_ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count();
    }
    return static_cast<depz_status>(DEPZ_OK);
  };
  depz_stage *st = nullptr;
  REQUIRE(depz_stage_create(&vt, &st) == DEPZ_OK);
  depz_pipeline_config_t c;
  depz_pipeline_config_init(&c);
  c.output_drop_policy = DEPZ_DROP_OLDEST;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, &st, 1, &c, &p) == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  own.mine = p;
  const auto t0 = Clock::now();
  while (own.closes == 0 && Clock::now() - t0 < std::chrono::seconds(20))
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  CHECK(Clock::now() - t0 < std::chrono::seconds(2));
  CHECK(own.stop_ms >= 0);
  CHECK(own.stop_ms < 1000);
  CHECK(own.info_status == DEPZ_OK);
  CHECK(own.second_stop == DEPZ_OK);
  depz_frame *f = nullptr;
  depz_status got = DEPZ_OK;
  while ((got = depz_pipeline_get(p, 1000, &f)) == DEPZ_OK) depz_frame_release(f);
  CHECK(got == DEPZ_E_INVALID_STATE);
  CHECK(depz_pipeline_stop(p) == DEPZ_OK);  // the program's own, after it: nothing left to do
  CHECK(own.closes == 1);
  depz_pipeline_info_t info{};
  info.struct_size = sizeof info;
  REQUIRE(depz_pipeline_info(p, &info) == DEPZ_OK);
  CHECK(info.is_running == 0);
  depz_pipeline_release(p);
  depz_stage_release(st);
  depz_source_release(src);
  depz_context_release(ctx);
}

// A stop from a callback inside depz_pipeline_start waited for the mutex that start holds: for
// ever on start's own thread, and start waited for the warmup's thread.
TEST_CASE("frames in flight: a stop from a callback of start ends that start with aborted") {
  struct Own {
    depz_pipeline *p = nullptr;
    std::string where;
    int closes = 0;
    int32_t stopped = -1;
    void at(const std::string &w) {
      if (w == where) stopped = depz_pipeline_stop(p);
    }
  };
  for (const char *where : {"camera begin", "camera end", "prepare begin warmup", "prepare end", "warmup", "prepare", "open"}) {
    CAPTURE(where);
    Own own;
    own.where = where;
    depz_context *ctx = nullptr;
    REQUIRE(depz_context_create(nullptr, &ctx) == DEPZ_OK);
    depz_source_vtable_t sv{};
    sv.struct_size = sizeof sv;
    sv.user = &own;
    sv.open = [](void *u, depz_source_info_t *info) {
      info->width = 16;
      info->height = 4;
      info->is_stereo = 1;
      static_cast<Own *>(u)->at("open");
      return static_cast<depz_status>(DEPZ_OK);
    };
    sv.grab = [](void *, int32_t, depz_image_t *, int64_t *) { return static_cast<depz_status>(DEPZ_E_TIMEOUT); };
    sv.close = [](void *u) {
      static_cast<Own *>(u)->closes++;
      return static_cast<depz_status>(DEPZ_OK);
    };
    depz_source *src = nullptr;
    REQUIRE(depz_source_create_custom(ctx, &sv, &src) == DEPZ_OK);
    depz_stage_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.name = "stops";
    vt.streams = DEPZ_STREAM_DEPTH;
    vt.user = &own;
    vt.process = [](void *, depz_frame *) { return static_cast<depz_status>(DEPZ_OK); };
    vt.prepare = [](void *u, const depz_stage_geometry_t *) {
      static_cast<Own *>(u)->at("prepare");
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.warmup = [](void *u) {
      static_cast<Own *>(u)->at("warmup");
      return static_cast<depz_status>(DEPZ_OK);
    };
    depz_stage *st = nullptr;
    REQUIRE(depz_stage_create(&vt, &st) == DEPZ_OK);
    REQUIRE(depz_pipeline_create(src, &st, 1, nullptr, &own.p) == DEPZ_OK);
    const depz_progress_event_fn progress = [](void *u, const depz_progress_event_t *e) -> int32_t {
      static_cast<Own *>(u)->at(depz::testing::Heard::word(*e));
      return 0;
    };
    CHECK(depz_pipeline_start(own.p, progress, &own) == DEPZ_E_ABORTED);
    CHECK(own.stopped == DEPZ_OK);
    CHECK(own.closes == 1);
    CHECK(depz_pipeline_stop(own.p) == DEPZ_OK);
    depz_pipeline_release(own.p);
    depz_stage_release(st);
    depz_source_release(src);
    depz_context_release(ctx);
  }
}

// A program's own source that closes itself inside its grab or its close waited for the lock its
// own call holds.
TEST_CASE("frames in flight: an own source closes itself from its own callbacks") {
  struct Own {
    depz_source *s = nullptr;
    int closes = 0;
    unsigned char pixels[4][16][3]{};
  } own;
  depz_context *ctx = nullptr;
  REQUIRE(depz_context_create(nullptr, &ctx) == DEPZ_OK);
  depz_source_vtable_t sv{};
  sv.struct_size = sizeof sv;
  sv.user = &own;
  sv.open = [](void *, depz_source_info_t *info) {
    info->width = 16;
    info->height = 4;
    info->is_stereo = 1;
    return static_cast<depz_status>(DEPZ_OK);
  };
  sv.grab = [](void *u, int32_t, depz_image_t *img, int64_t *) {
    auto *o = static_cast<Own *>(u);
    img->data = o->pixels;
    img->width = 16;
    img->height = 4;
    img->stride_bytes = 16 * 3;
    img->format = DEPZ_PIX_BGR8;
    return depz_source_close(o->s);
  };
  sv.close = [](void *u) {
    static_cast<Own *>(u)->closes++;
    return depz_source_close(static_cast<Own *>(u)->s);
  };
  REQUIRE(depz_source_create_custom(ctx, &sv, &own.s) == DEPZ_OK);
  REQUIRE(depz_source_open(own.s) == DEPZ_OK);
  depz_frame *f = nullptr;
  CHECK(depz_source_grab(own.s, 100, &f) == DEPZ_OK);  // the picture it was in the middle of
  depz_frame_release(f);
  CHECK(own.closes == 1);
  CHECK(depz_source_grab(own.s, 100, &f) == DEPZ_E_INVALID_STATE);
  REQUIRE(depz_source_open(own.s) == DEPZ_OK);  // it may be opened again
  CHECK(depz_source_close(own.s) == DEPZ_OK);
  CHECK(own.closes == 2);
  depz_source_release(own.s);
  depz_context_release(ctx);
}

namespace {

// A stage that stops its pipeline from its call, stays in that call 300 ms more (held: until let_go), and a source whose
// close takes 100 ms: whoever does not wait for the stop's end returns long before it.
struct StopsItself {
  depz_context *ctx = nullptr;
  depz_source *src = nullptr;
  depz_stage *stage = nullptr;
  depz_pipeline *p = nullptr;
  std::atomic<depz_pipeline *> mine{nullptr}, drop_in_close{nullptr}, stop_in_close{nullptr};
  std::atomic<bool> asked{false}, wait_first{false}, stage_gone{false}, held{false}, let_go{false};
  std::atomic<int> closes{0};
  unsigned char pixels[4][16][3]{};

  explicit StopsItself(bool fails = false) {
    REQUIRE(depz_context_create(nullptr, &ctx) == DEPZ_OK);
    depz_source_vtable_t sv{};
    sv.struct_size = sizeof sv;
    sv.user = this;
    sv.open = [](void *, depz_source_info_t *info) {
      info->width = 16;
      info->height = 4;
      info->is_stereo = 1;
      return static_cast<depz_status>(DEPZ_OK);
    };
    sv.grab = [](void *u, int32_t, depz_image_t *img, int64_t *pts) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      img->data = static_cast<StopsItself *>(u)->pixels;
      img->width = 16;
      img->height = 4;
      img->stride_bytes = 16 * 3;
      img->format = DEPZ_PIX_BGR8;
      *pts = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count();
      return static_cast<depz_status>(DEPZ_OK);
    };
    sv.close = [](void *u) {
      auto *o = static_cast<StopsItself *>(u);
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
      if (depz_pipeline *own = o->stop_in_close.exchange(nullptr)) CHECK(depz_pipeline_stop(own) == DEPZ_OK);
      if (depz_pipeline *last = o->drop_in_close.exchange(nullptr)) depz_pipeline_release(last);
      o->closes++;
      return static_cast<depz_status>(DEPZ_OK);
    };
    REQUIRE(depz_source_create_custom(ctx, &sv, &src) == DEPZ_OK);
    depz_stage_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.name = "stops-itself";
    vt.streams = DEPZ_STREAM_DEPTH;
    vt.user = this;
    vt.process = [](void *u, depz_frame *) {
      auto *o = static_cast<StopsItself *>(u);
      if (depz_pipeline *own = o->mine.exchange(nullptr)) {
        if (o->wait_first) {  // until the program is inside its last release
          o->asked = true;
          std::this_thread::sleep_for(std::chrono::milliseconds(300));
        }
        depz_pipeline_stop(own);
        o->asked = true;
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        while (o->held && !o->let_go) std::this_thread::sleep_for(std::chrono::milliseconds(1));
      }
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.release = [](void *u) { static_cast<StopsItself *>(u)->stage_gone = true; };
    if (fails) vt.warmup = [](void *) { return static_cast<depz_status>(DEPZ_E_NOT_FOUND); };
    REQUIRE(depz_stage_create(&vt, &stage) == DEPZ_OK);
    depz_pipeline_config_t c;
    depz_pipeline_config_init(&c);
    c.output_drop_policy = DEPZ_DROP_OLDEST;
    REQUIRE(depz_pipeline_create(src, &stage, 1, &c, &p) == DEPZ_OK);
    if (fails) stop_in_close = p;
    CHECK(depz_pipeline_start(p, nullptr, nullptr) == (fails ? DEPZ_E_NOT_FOUND : DEPZ_OK));
    depz_stage_release(stage);  // the pipeline holds it
  }
  void stop_in_the_stage() {
    mine = p;
    while (!asked) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  ~StopsItself() {
    depz_source_release(src);
    depz_context_release(ctx);
  }
};

}  // namespace

TEST_CASE("frames in flight: the last release waits for a stop asked for in a stage's call") {
  StopsItself t;
  t.stop_in_the_stage();
  depz_pipeline_release(t.p);
  CHECK(t.closes == 1);  // nothing of the pipeline runs any more: the program may end, or free its source
  CHECK(t.stage_gone);
}

// A stage's call that does not return: the program's stop and its last release give the worker up
// after their 5 s, and the worker keeps the pipeline until the call returns. (The stop asked for in
// the call once gave it up after 10 s with a reference taken when none was left: freed under it.)
TEST_CASE("frames in flight: a stop asked for in a stage's call that does not return") {
  StopsItself t;
  t.held = true;
  t.stop_in_the_stage();
  bool stops = false;
  SUBCASE("the program's stop, then its last release") { stops = true; }
  SUBCASE("its last release") {}
  SUBCASE("a get with no limit ends, then its last release") {
    depz_status got = DEPZ_OK;
    while (got == DEPZ_OK) {
      depz_frame *f = nullptr;
      got = depz_pipeline_get(t.p, -1, &f);
      depz_frame_release(f);
    }
    CHECK(got == DEPZ_E_INVALID_STATE);
    std::this_thread::sleep_for(std::chrono::seconds(1));
  }
  const auto t0 = Clock::now();
  if (stops) CHECK(depz_pipeline_stop(t.p) == DEPZ_OK);
  depz_pipeline_release(t.p);
  const auto took = Clock::now() - t0;
  CHECK(took > std::chrono::milliseconds(4900));
  CHECK(took < std::chrono::milliseconds(8000));
  std::this_thread::sleep_for(std::chrono::seconds(1));
  CHECK(t.closes == 0);
  CHECK(!t.stage_gone);  // the pipeline and its stage are there as long as the call
  t.let_go = true;
  while (!t.stage_gone && Clock::now() - t0 < std::chrono::seconds(30))
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  CHECK(t.stage_gone);
  CHECK(t.closes == 1);
}

TEST_CASE("frames in flight: a later stop waits for the one asked for in a stage's call") {
  StopsItself t;
  t.stop_in_the_stage();
  CHECK(depz_pipeline_stop(t.p) == DEPZ_OK);
  CHECK(t.closes == 1);
  depz_pipeline_release(t.p);
  CHECK(t.closes == 1);
}

TEST_CASE("frames in flight: a stage stops its pipeline while the program is in its last release") {
  StopsItself t;
  t.wait_first = true;
  t.stop_in_the_stage();
  depz_pipeline_release(t.p);  // no reference is left: the stage's stop must not make one
  CHECK(t.closes == 1);
  CHECK(t.stage_gone);
}

TEST_CASE("frames in flight: the last release inside the source's close of such a stop") {
  StopsItself t;
  t.drop_in_close = t.p;
  t.stop_in_the_stage();
  const auto t0 = Clock::now();
  while (!t.stage_gone && Clock::now() - t0 < std::chrono::seconds(20))
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  CHECK(t.stage_gone);  // that release did not join the thread it was made on
  CHECK(t.closes == 1);
}

// It waited for the pipeline's mutex, held by the stop (or the failed start) that closes the source.
TEST_CASE("frames in flight: a stop inside the source's close returns") {
  SUBCASE("of the program's stop") {
    StopsItself t;
    t.stop_in_close = t.p;
    CHECK(depz_pipeline_stop(t.p) == DEPZ_OK);
    CHECK(t.closes == 1);
    depz_pipeline_release(t.p);
  }
  SUBCASE("of a stop asked for in a stage's call") {
    StopsItself t;
    t.stop_in_close = t.p;
    t.stop_in_the_stage();
    depz_pipeline_release(t.p);
    CHECK(t.closes == 1);
  }
  SUBCASE("of a start that failed") {
    StopsItself t(true);
    CHECK(t.closes >= 1);
    CHECK(depz_pipeline_stop(t.p) == DEPZ_OK);
    depz_pipeline_release(t.p);
  }
}
