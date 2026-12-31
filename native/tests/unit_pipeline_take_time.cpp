// SPDX-License-Identifier: Apache-2.0
//
// When the pipeline takes a picture while the engine is busy (docs/architecture/fresh-depth-frame.md):
// the pipeline's real worker, with a stand-in camera, a stand-in engine and a clock that only they
// move, on the worker's own thread. So every number here is exact on any machine, however loaded.
// Part of the program unit_pipeline_in_flight, which has the main function.
#include <doctest/doctest.h>

#include <depz/depz.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <functional>
#include <memory>
#include <thread>
#include <vector>

#include "base/async_stage.hpp"
#include "base/objects.hpp"

namespace {

constexpr int64_t kMs = 1'000'000;

// The same numbers each time: 0 .. 1 of n.
double noise(int64_t n) {
  uint64_t x = uint64_t(n) * 0x9E3779B97F4A7C15ull + 0x1234567ull;
  x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
  x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
  return double((x ^ (x >> 31)) >> 11) / double(1ull << 53);
}

struct World {
  // The clock, moved on the worker's thread only (atomic: the test reads it at the end).
  std::atomic<int64_t> now{1000 * kMs};
  void advance(int64_t ns) { now += ns; }

  // The camera: picture k comes at t0 + k * period. It keeps the newest one only (slot), or gives a
  // program that asks the next one to come, never one that came before (a blocking capture).
  int64_t period = 33 * kMs;
  int64_t pictures = 300;
  bool slot = true;
  bool file = false;  // not live: every picture is there at once and none is left out
  int64_t t0 = 1000 * kMs, given = -1;
  int64_t arrival(int64_t k) const { return t0 + k * period; }

  // The engine: `runs` at once, run n (counted from 0) takes step(n); a frame is ready `prepare`
  // after its picture was taken.
  int32_t runs = 1;
  int64_t prepare = 10 * kMs;
  double uneven = 0;  // each preparation is up to this part of it shorter or longer
  int64_t late = 0;  // a wait whose time runs out comes back this much later; a run's end wakes it at once
  int64_t finish = 0;  // what the worker does with a frame after its run (depth, cloud, filters)
  std::function<int64_t(int64_t)> step = [](int64_t) { return 100 * kMs; };
  std::vector<int64_t> slot_free;
  std::vector<int64_t> age;      // of each run's picture when the engine begins it
  std::vector<int64_t> picture;  // which one
  int64_t last_end = 0;

  // The run never ends and its wait takes real time: the worker stays where it is (stop, commands).
  std::atomic<bool> stuck{false};
  std::atomic<int> stuck_waits{0};

  struct Pending final : depz::base::StagePending {
    World *w;
    int64_t began, ended;
    Pending(World *world, int64_t b, int64_t e) : w(world), began(b), ended(e) {}
    bool done() override { return !w->stuck && w->now >= ended; }
    bool wait(int64_t ms) override {
      if (w->stuck) {
        w->stuck_waits++;
        std::this_thread::sleep_for(std::chrono::milliseconds(std::min<int64_t>(ms, 5)));
        return false;
      }
      w->now = std::max<int64_t>(w->now, std::min(ended, w->now + ms * kMs + w->late));
      return done();
    }
    void cancel() override { w->stuck = false; }
    RunTimes run_times() override {
      return {w->now >= began ? began : 0, w->now >= ended ? ended : 0};
    }
    depz_status finish(depz_frame *) override {
      w->advance(w->finish);
      return DEPZ_OK;
    }
  };

  struct Engine final : depz::base::AsyncStage {
    World *w;
    explicit Engine(World *world) : w(world) {}
    int32_t parallel_runs() const override { return w->runs; }
    depz_status submit(depz_frame *f, std::unique_ptr<depz::base::StagePending> *out) override {
      w->advance(int64_t(double(w->prepare) * (1 + w->uneven * (2 * noise(~int64_t(w->age.size())) - 1))));
      if (w->slot_free.empty()) w->slot_free.assign(size_t(w->runs), 0);
      int64_t &free = *std::min_element(w->slot_free.begin(), w->slot_free.end());
      const int64_t began = std::max<int64_t>(w->now, free);
      free = began + w->step(int64_t(w->age.size()));
      w->last_end = std::max(w->last_end, free);
      const int64_t k = f->info.pts_us;  // the picture's number
      w->age.push_back(began - w->arrival(k));
      w->picture.push_back(k);
      *out = std::make_unique<Pending>(w, began, free);
      return DEPZ_OK;
    }
  };
  Engine engine{this};
  unsigned char pixels[4][16][3]{};

  static depz_status open(void *u, depz_source_info_t *info) {
    info->width = 16;
    info->height = 4;
    info->is_stereo = 1;
    info->is_live = static_cast<World *>(u)->file ? 0 : 1;
    std::strcpy(info->name, "stand-in");
    return DEPZ_OK;
  }
  static depz_status grab(void *u, int32_t timeout_ms, depz_image_t *img, int64_t *pts) {
    auto *w = static_cast<World *>(u);
    const int64_t came = (w->now - w->t0) / w->period;  // the last one that came
    int64_t k = std::max(came, w->given + 1);
    if (!w->slot && w->now > w->arrival(k)) k++;
    if (w->file) k = w->given + 1;
    if (k >= w->pictures) return DEPZ_E_END_OF_STREAM;
    if (const int64_t left = w->file ? 0 : w->arrival(k) - w->now; left > 0) {
      if (w->slot && left > timeout_ms * kMs) {
        w->advance(timeout_ms * kMs);
        return DEPZ_E_TIMEOUT;
      }
      w->advance(left);
    }
    w->given = k;
    img->data = w->pixels;
    img->width = 16;
    img->height = 4;
    img->stride_bytes = 16 * 3;
    img->format = DEPZ_PIX_BGR8;
    *pts = k;
    return DEPZ_OK;
  }
};

struct Running {
  depz_context *ctx = nullptr;
  depz_source *src = nullptr;
  depz_stage *stage = nullptr;
  depz_pipeline *p = nullptr;
  Running(World &w, int32_t pipeline_depth, bool photo = false) {
    REQUIRE(depz_context_create(nullptr, &ctx) == DEPZ_OK);
    depz_source_vtable_t sv{};
    sv.struct_size = sizeof sv;
    sv.user = &w;
    sv.open = World::open;
    sv.grab = World::grab;
    sv.close = [](void *) { return static_cast<depz_status>(DEPZ_OK); };
    REQUIRE(depz_source_create_custom(ctx, &sv, &src) == DEPZ_OK);
    depz_stage_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.name = "stand-in";
    vt.streams = DEPZ_STREAM_DEPTH;
    vt.process = [](void *, depz_frame *) { return static_cast<depz_status>(DEPZ_E_INTERNAL); };  // never: submit
    REQUIRE(depz_stage_create(&vt, &stage) == DEPZ_OK);
    stage->async = &w.engine;
    depz_pipeline_config_t c;
    depz_pipeline_config_init(&c);
    c.output_drop_policy = DEPZ_DROP_OLDEST;
    c.max_output_queue = 100000;
    c.pipeline_depth = pipeline_depth;
    if (photo) c.photo_mode = DEPZ_SWITCH_ON;
    REQUIRE(depz_pipeline_create(src, &stage, 1, &c, &p) == DEPZ_OK);
    p->take_clock = [&w] { return w.now.load(); };
    REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  }
  // Everything the pipeline put out until the source's end: the pictures' numbers, in order.
  std::vector<int64_t> all() {
    std::vector<int64_t> got;
    while (true) {
      depz_frame *f = nullptr;
      const depz_status s = depz_pipeline_get(p, 20000, &f);
      if (s == DEPZ_E_END_OF_STREAM) return got;
      REQUIRE(s == DEPZ_OK);
      got.push_back(f->info.pts_us);
      depz_frame_release(f);
    }
  }
  ~Running() {
    depz_pipeline_stop(p);
    depz_pipeline_release(p);
    depz_stage_release(stage);
    depz_source_release(src);
    depz_context_release(ctx);
  }
};

// A whole run of the world: what came out is what the engine computed, in order, no picture twice.
void run(World &w, int32_t pipeline_depth) {
  Running r(w, pipeline_depth);
  const std::vector<int64_t> got = r.all();
  REQUIRE(got == w.picture);
  REQUIRE(std::adjacent_find(got.begin(), got.end(), std::greater_equal<int64_t>()) == got.end());
  REQUIRE(got.size() > 20);
}

double rate(const World &w) { return double(w.age.size()) / (double(w.last_end - w.t0) / 1e9); }
int64_t oldest(const World &w, size_t from, size_t to) {
  return *std::max_element(w.age.begin() + std::ptrdiff_t(from), w.age.begin() + std::ptrdiff_t(to));
}
double mean_age(const World &w) {
  double sum = 0;
  for (const int64_t a : w.age) sum += double(a);
  return sum / double(w.age.size());
}

}  // namespace

TEST_CASE("take time: a picture reaches the engine within one camera period and its preparation, at the old rate") {
  for (const int32_t runs : {1, 2, 3, 4})
    for (const int64_t step : {8, 20, 33, 40, 67, 100, 290, 1200})
      for (const int64_t prepare : {2, 10, 25, 45}) {
        CAPTURE(runs);
        CAPTURE(step);
        CAPTURE(prepare);
        World now, before;
        for (World *w : {&now, &before}) {
          w->runs = runs;
          w->prepare = prepare * kMs;
          w->step = [step](int64_t) { return step * kMs; };
          if (step > 200) w->pictures = 1500;  // runs that began together part once: a picture each
        }
        run(now, 0);
        run(before, runs + 1);  // asked for: the pipeline as it was
        CHECK(now.age.size() + 1 >= before.age.size());
        CHECK(rate(now) >= 0.995 * rate(before));
        // once the first frames, taken at once and waiting for the camera, are none of the last
        // eight; 1 ms: the waits' step
        CHECK(oldest(now, size_t(2 * runs + 9), now.age.size()) <= now.period + now.prepare + kMs);
        CHECK(mean_age(now) <= mean_age(before) + double(kMs));
      }
}

TEST_CASE("take time: the old rule let the picture age a whole step") {
  World now, before;
  run(now, 0);
  run(before, 2);
  CHECK(mean_age(before) > 90e6);
  CHECK(mean_age(now) < 35e6);
}

TEST_CASE("take time: steps and preparations of changing length cost no rate") {
  for (const int32_t runs : {1, 3}) {
    CAPTURE(runs);
    World now, before;
    for (World *w : {&now, &before}) {
      w->runs = runs;
      w->pictures = 3000;
      w->uneven = 0.5;
      w->step = [runs](int64_t n) { return int64_t((80 + 40 * noise(n)) * double(kMs)) * runs; };
    }
    run(now, 0);
    run(before, runs + 1);
    CHECK(rate(now) >= 0.99 * rate(before));
    CHECK(mean_age(now) < 0.75 * mean_age(before));
  }
}

TEST_CASE("take time: a worker as busy as the engine keeps the rate") {
  // a large model on a Jetson: a run of 53.5 ms; 33 ms of finishing and 18.5 of preparing beside it
  for (const double uneven : {0.0, 0.1, 0.3}) {
    CAPTURE(uneven);
    World now, before;
    for (World *w : {&now, &before}) {
      w->pictures = 5000;
      w->step = [uneven](int64_t n) { return int64_t((53.5 + 2 * uneven * noise(n)) * double(kMs)); };
      w->prepare = 18'500'000;
      w->uneven = uneven;
      w->finish = 33 * kMs;
    }
    run(now, 0);
    run(before, 2);
    CHECK(rate(now) >= 0.99 * rate(before));
    CHECK(mean_age(now) <= mean_age(before) + double(kMs));
  }
}

TEST_CASE("take time: a system that brings a wait back late costs no rate") {
  // macOS: 10 ms late (measured on an M1); Windows: up to its timer's step of 15.6 ms
  for (const int64_t late : {1, 10, 16})
    for (const int64_t step : {57, 75, 100, 290}) {
      CAPTURE(late);
      CAPTURE(step);
      World now, before;
      for (World *w : {&now, &before}) {
        w->pictures = 3000;
        w->prepare = 4 * kMs;
        w->late = late * kMs;
        w->step = [step](int64_t) { return step * kMs; };
      }
      run(now, 0);
      run(before, 2);
      CHECK(rate(now) >= 0.995 * rate(before));
      CHECK(oldest(now, 12, now.age.size()) <= now.period + now.prepare + now.late + kMs);
      CHECK(mean_age(now) < mean_age(before));
    }
}

TEST_CASE("take time: a step that jumps is followed within eight runs") {
  World w;
  w.pictures = 1000;
  w.step = [](int64_t n) { return (n < 60 ? 60 : n < 120 ? 180 : 60) * kMs; };
  run(w, 0);
  const int64_t bound = w.period + w.prepare + kMs;
  REQUIRE(w.age.size() > 180);
  CHECK(oldest(w, 11, 60) <= bound);
  CHECK(oldest(w, 60, 70) <= 180 * kMs);  // too early for a while: as the old rule
  CHECK(oldest(w, 70, 120) <= bound);
  CHECK(oldest(w, 122, w.age.size()) <= bound);
}

TEST_CASE("take time: a source that makes the program wait for its next picture keeps the rate") {
  World now, before;
  for (World *w : {&now, &before}) w->slot = false;
  run(now, 0);
  run(before, 2);
  CHECK(rate(now) >= 0.97 * rate(before));
  CHECK(mean_age(now) < mean_age(before));
}

TEST_CASE("take time: a source that is not live is read as before, every picture in order") {
  World now, before;
  for (World *w : {&now, &before}) w->file = true;
  run(now, 0);
  run(before, 2);
  CHECK(now.picture.size() == size_t(now.pictures));
  CHECK(now.picture == before.picture);
  CHECK(now.last_end == before.last_end);  // at the same times too
}

TEST_CASE("take time: photo mode's previews go on beside a run") {
  World w;
  w.pictures = 60;
  w.step = [](int64_t) { return 1000 * kMs; };
  Running r(w, 0, true);
  REQUIRE(depz_pipeline_request_photo(r.p) == DEPZ_OK);
  const std::vector<int64_t> got = r.all();
  CHECK(got.size() >= 58);  // every picture, the photo among them
  CHECK(w.age.size() <= 1);
}

TEST_CASE("take time: a command and a stop do not wait for the run") {
  World w;
  w.pictures = 1'000'000;
  Running r(w, 0);
  for (int i = 0; i < 20; i++) {  // the times are known: the worker holds back
    depz_frame *f = nullptr;
    REQUIRE(depz_pipeline_get(r.p, 20000, &f) == DEPZ_OK);
    depz_frame_release(f);
  }
  w.stuck = true;
  while (w.stuck_waits < 3) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  CHECK(depz_pipeline_set_streams(r.p, DEPZ_STREAM_DEPTH | DEPZ_STREAM_RECTIFIED, 0) == DEPZ_OK);
  CHECK(depz_pipeline_stop(r.p) == DEPZ_OK);  // a deadlock ends in the test's time limit
  CHECK_FALSE(w.stuck);                       // by its cancel
}
