// SPDX-License-Identifier: Apache-2.0
//
// A program's asynchronous stage over the C ABI (depz_stage_vtable_t's parallel_runs and
// submit / wait / complete / cancel): the reference's Stage.process returning a
// StagePending, kept in flight by the pipeline's worker. Public API only. Checked: N frames
// held open (pipeline_depth, the default from parallel_runs), complete in frame order, exactly
// one complete or cancel per run (a failed submit, wait or complete; stop with runs held), a
// partial set refused, an old struct_size and a stage without the four synchronous.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <depz/depz.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

// Frames of 16 x 4 BGR8 (side by side) every 2 ms, n of them, then none.
struct Source {
  std::atomic<int> frames{0};
  int n = 1000;
  unsigned char pixels[4][16][3]{};

  depz_source *make(depz_context *ctx) {
    depz_source_vtable_t vt{};
    vt.struct_size = sizeof vt;
    vt.user = this;
    vt.open = [](void *, depz_source_info_t *info) {
      info->width = 16;
      info->height = 4;
      info->is_stereo = 1;
      std::strcpy(info->name, "program-async");
      return static_cast<depz_status>(DEPZ_OK);
    };
    vt.grab = [](void *u, int32_t timeout_ms, depz_image_t *img, int64_t *pts) {
      auto *s = static_cast<Source *>(u);
      if (s->frames >= s->n) {
        std::this_thread::sleep_for(std::chrono::milliseconds(std::min(timeout_ms, 20)));
        return static_cast<depz_status>(DEPZ_E_TIMEOUT);
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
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

int64_t frame_number(depz_frame *f) {
  depz_frame_info_t info{};
  info.struct_size = sizeof info;
  REQUIRE(depz_frame_info(f, &info) == DEPZ_OK);
  return info.frame_number;
}

// The stand-in stage. Its runs are held until release() (or done at once when not held);
// every call is counted, under mu.
struct Stage {
  struct RunState {
    int64_t frame = -1;
    bool done = false;
    int ended = 0;  // complete + cancel calls: must end at exactly 1
    Clock::time_point submitted_at = Clock::now();
  };
  std::mutex mu;
  bool held = false;
  bool asynchronous = true;
  int32_t parallel_runs = 0;
  size_t struct_size = sizeof(depz_stage_vtable_t);
  int64_t fail_submit = -1, fail_wait = -1, fail_complete = -1;  // the frame whose call fails
  int64_t done_at_once = -1;                                     // the frame submit finishes itself
  // run_ms >= 0: a run is done that long after its submit (slow_frame's: slow_ms; -1 never)
  int run_ms = -1, slow_ms = -1;
  int64_t slow_frame = -1;
  depz_status complete_status = DEPZ_E_INTERNAL;  // what fail_complete's complete gives
  std::vector<RunState *> runs;
  std::vector<int64_t> submitted, completed, cancelled, processed;
  int open = 0, max_open = 0;
  std::atomic<int> releases{0};
  std::atomic<bool> released_stage{false};
  std::thread::id worker;
  bool other_thread = false;  // a call not on the worker's thread
  float depth[4][8]{};

  void note_thread() {
    if (worker == std::thread::id()) worker = std::this_thread::get_id();
    if (worker != std::this_thread::get_id()) other_thread = true;
  }

  void release() {
    std::lock_guard<std::mutex> lock(mu);
    held = false;
    for (RunState *r : runs) r->done = true;
  }

  depz_status put_depth(depz_frame *f) {
    depz_image_t img{};
    img.data = depth;
    img.width = 8;
    img.height = 4;
    img.stride_bytes = 8 * sizeof(float);
    img.format = DEPZ_PIX_F32;
    return depz_frame_put_image(f, DEPZ_IMAGE_DEPTH, &img);
  }

  depz_stage *make() {
    depz_stage_vtable_t vt{};
    vt.struct_size = static_cast<uint32_t>(struct_size);
    vt.name = "held";
    vt.streams = DEPZ_STREAM_DEPTH;
    vt.user = this;
    vt.process = [](void *u, depz_frame *f) {
      auto *s = static_cast<Stage *>(u);
      {
        std::lock_guard<std::mutex> lock(s->mu);
        s->processed.push_back(frame_number(f));
      }
      return s->put_depth(f);
    };
    vt.release = [](void *u) { static_cast<Stage *>(u)->released_stage = true; };
    vt.parallel_runs = parallel_runs;
    if (asynchronous) {
      vt.submit = [](void *u, depz_frame *f, void **run) {
        auto *s = static_cast<Stage *>(u);
        std::lock_guard<std::mutex> lock(s->mu);
        s->note_thread();
        const int64_t n = frame_number(f);
        if (n == s->fail_submit) {
          depz_error_set(DEPZ_E_INTERNAL, "submit failed", "{}");
          return static_cast<depz_status>(DEPZ_E_INTERNAL);
        }
        s->submitted.push_back(n);
        if (n == s->done_at_once) {
          *run = nullptr;
          return s->put_depth(f);
        }
        auto *r = new RunState{n, !s->held && s->run_ms < 0, 0};  // run_ms: done by the clock
        s->runs.push_back(r);
        s->open++;
        s->max_open = std::max(s->max_open, s->open);
        *run = r;
        return static_cast<depz_status>(DEPZ_OK);
      };
      vt.wait = [](void *u, void *run, int32_t timeout_ms) {
        auto *s = static_cast<Stage *>(u);
        auto *r = static_cast<RunState *>(run);
        const auto until = Clock::now() + std::chrono::milliseconds(timeout_ms);
        for (;;) {
          {
            std::lock_guard<std::mutex> lock(s->mu);
            s->note_thread();
            CHECK(r->ended == 0);
            if (r->frame == s->fail_wait) {
              depz_error_set(DEPZ_E_INTERNAL, "wait failed", "{}");
              return static_cast<depz_status>(DEPZ_E_INTERNAL);
            }
            if (r->done) return static_cast<depz_status>(DEPZ_OK);
            const int ms = r->frame == s->slow_frame ? s->slow_ms : s->run_ms;
            if (s->run_ms >= 0 && ms >= 0 && Clock::now() - r->submitted_at >= std::chrono::milliseconds(ms))
              return static_cast<depz_status>(DEPZ_OK);
          }
          if (Clock::now() >= until) return static_cast<depz_status>(DEPZ_E_TIMEOUT);
          std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
      };
      vt.complete = [](void *u, void *run, depz_frame *f) {
        auto *s = static_cast<Stage *>(u);
        auto *r = static_cast<RunState *>(run);
        std::lock_guard<std::mutex> lock(s->mu);
        s->note_thread();
        CHECK(frame_number(f) == r->frame);
        r->ended++;
        s->open--;
        s->completed.push_back(r->frame);
        if (r->frame == s->fail_complete) {
          depz_error_set(s->complete_status, "complete failed", "{}");
          return s->complete_status;
        }
        return s->put_depth(f);
      };
      vt.cancel = [](void *u, void *run) {
        auto *s = static_cast<Stage *>(u);
        auto *r = static_cast<RunState *>(run);
        std::lock_guard<std::mutex> lock(s->mu);
        r->ended++;
        s->open--;
        s->cancelled.push_back(r->frame);
      };
    }
    depz_stage *st = nullptr;
    REQUIRE(depz_stage_create(&vt, &st) == DEPZ_OK);
    return st;
  }

  // Every run ended exactly once (a complete or a cancel).
  void check_every_run_ended_once() {
    std::lock_guard<std::mutex> lock(mu);
    for (RunState *r : runs) CHECK_MESSAGE(r->ended == 1, "frame ", r->frame, " ended ", r->ended, " times");
    CHECK(open == 0);
  }

  ~Stage() {
    for (RunState *r : runs) delete r;
  }
};

struct Pipe {
  depz_context *ctx = nullptr;
  depz_source *src = nullptr;
  depz_stage *stage = nullptr;
  depz_pipeline *p = nullptr;
  Pipe(Source &source, Stage &st, int32_t depth, double engine_stall_after_s = 30.0) {
    REQUIRE(depz_context_create(nullptr, &ctx) == DEPZ_OK);
    src = source.make(ctx);
    stage = st.make();
    depz_pipeline_config_t c;
    depz_pipeline_config_init(&c);
    c.streams = DEPZ_STREAM_DEPTH;
    c.output_drop_policy = DEPZ_DROP_BLOCK;
    c.max_output_queue = 256;
    c.pipeline_depth = depth;
    c.engine_stall_after_s = engine_stall_after_s;
    c.recalibration = nullptr;
    REQUIRE(depz_pipeline_create(src, &stage, 1, &c, &p) == DEPZ_OK);
    REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  }
  std::vector<int64_t> take(size_t count, int32_t wait_ms) {
    std::vector<int64_t> got;
    const auto until = Clock::now() + std::chrono::milliseconds(wait_ms);
    while (got.size() < count && Clock::now() < until) {
      depz_frame *f = nullptr;
      if (depz_pipeline_get(p, 50, &f) != DEPZ_OK) continue;
      got.push_back(frame_number(f));
      depz_frame_release(f);
    }
    return got;
  }
  ~Pipe() {
    depz_pipeline_stop(p);
    depz_pipeline_release(p);
    depz_stage_release(stage);
    depz_source_release(src);
    depz_context_release(ctx);
  }
};

template <class F>
bool wait_for(F cond, int ms = 5000) {
  const auto until = Clock::now() + std::chrono::milliseconds(ms);
  while (Clock::now() < until) {
    if (cond()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  return cond();
}

int open_of(Stage &st) {
  std::lock_guard<std::mutex> lock(st.mu);
  return st.open;
}

size_t submitted_of(Stage &st) {
  std::lock_guard<std::mutex> lock(st.mu);
  return st.submitted.size();
}

}  // namespace

TEST_CASE("program async stage: held work keeps pipeline_depth frames open, no more") {
  Source source;
  Stage st;
  st.held = true;
  {
    Pipe pipe(source, st, 3);
    CHECK(wait_for([&] { return open_of(st) == 3; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    CHECK(submitted_of(st) == 3);
    CHECK(open_of(st) == 3);
    depz_pipeline_metrics_t m{};
    m.struct_size = sizeof m;
    REQUIRE(depz_pipeline_metrics(pipe.p, &m) == DEPZ_OK);
    CHECK(m.inference_in_flight == 3);
    st.release();
    const std::vector<int64_t> got = pipe.take(10, 10000);
    REQUIRE(got.size() == 10);
    for (size_t i = 0; i < got.size(); i++) CHECK(got[i] == static_cast<int64_t>(i));
  }
  CHECK(st.max_open == 3);
  CHECK_FALSE(st.other_thread);  // submit, wait and complete all on the worker
  st.check_every_run_ended_once();
  CHECK(st.released_stage);
}

TEST_CASE("program async stage: no pipeline_depth - parallel_runs + 1 frames open") {
  Source source;
  Stage st;
  st.held = true;
  st.parallel_runs = 4;
  {
    Pipe pipe(source, st, 0);
    CHECK(wait_for([&] { return open_of(st) == 5; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    CHECK(submitted_of(st) == 5);
    st.release();
    CHECK(pipe.take(8, 10000).size() == 8);
  }
  CHECK(st.max_open == 5);
  st.check_every_run_ended_once();
}

TEST_CASE("program async stage: complete in frame order, packets in frame order") {
  Source source;
  source.n = 40;
  Stage st;
  st.parallel_runs = 3;
  std::vector<int64_t> got;
  {
    Pipe pipe(source, st, 0);
    got = pipe.take(40, 10000);
  }
  std::vector<int64_t> want(40);
  for (int64_t i = 0; i < 40; i++) want[size_t(i)] = i;
  CHECK(got == want);
  CHECK(st.completed == want);
  CHECK(st.cancelled.empty());
  st.check_every_run_ended_once();
}

TEST_CASE("program async stage: a run submit finishes itself (NULL) goes out in order, no complete") {
  Source source;
  source.n = 10;
  Stage st;
  st.done_at_once = 4;
  std::vector<int64_t> got;
  {
    Pipe pipe(source, st, 3);
    got = pipe.take(10, 10000);
  }
  CHECK(got == std::vector<int64_t>{0, 1, 2, 3, 4, 5, 6, 7, 8, 9});
  CHECK(std::find(st.completed.begin(), st.completed.end(), 4) == st.completed.end());
  CHECK(st.runs.size() == 9);
  st.check_every_run_ended_once();
}

TEST_CASE("program async stage: an error in one frame drops that frame only") {
  for (const char *where : {"submit", "wait", "complete"}) {
    CAPTURE(where);
    Source source;
    source.n = 12;
    Stage st;
    if (std::string(where) == "submit") st.fail_submit = 5;
    if (std::string(where) == "wait") st.fail_wait = 5;
    if (std::string(where) == "complete") st.fail_complete = 5;
    std::vector<int64_t> got;
    {
      Pipe pipe(source, st, 3);
      got = pipe.take(11, 10000);
      depz_error_t e{};
      e.struct_size = sizeof e;
      REQUIRE(depz_pipeline_last_error(pipe.p, &e) == DEPZ_OK);
      CHECK(e.code == DEPZ_OK);  // a later frame went through: cleared (pipeline.md rule 8)
    }
    CHECK(got == std::vector<int64_t>{0, 1, 2, 3, 4, 6, 7, 8, 9, 10, 11});
    st.check_every_run_ended_once();
    if (std::string(where) == "wait") {
      CHECK(st.cancelled == std::vector<int64_t>{5});  // a failed wait: cancel, no complete
      CHECK(std::find(st.completed.begin(), st.completed.end(), 5) == st.completed.end());
    } else {
      CHECK(st.cancelled.empty());
    }
  }
}

TEST_CASE("program async stage: a failure's message is last_error's until a frame goes through") {
  Source source;
  source.n = 6;
  Stage st;
  st.fail_complete = 5;  // the last frame: nothing gets through after it
  {
    Pipe pipe(source, st, 2);
    CHECK(pipe.take(5, 10000).size() == 5);
    depz_error_t e{};
    e.struct_size = sizeof e;
    CHECK(wait_for([&] {
      REQUIRE(depz_pipeline_last_error(pipe.p, &e) == DEPZ_OK);
      return e.code == DEPZ_E_INTERNAL;
    }));
    CHECK(std::string(e.message).find("complete failed") != std::string::npos);
  }
  st.check_every_run_ended_once();
}

TEST_CASE("program async stage: stop with frames in flight cancels each run once, oldest first") {
  Source source;
  Stage st;
  st.held = true;
  {
    Pipe pipe(source, st, 4);
    REQUIRE(wait_for([&] { return open_of(st) == 4; }));
    const auto t0 = Clock::now();
    std::thread stopper([&] { CHECK(depz_pipeline_stop(pipe.p) == DEPZ_OK); });  // another thread
    stopper.join();
    CHECK(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count() < 2000);
    CHECK(open_of(st) == 0);
    std::lock_guard<std::mutex> lock(st.mu);
    CHECK(st.cancelled == std::vector<int64_t>{0, 1, 2, 3});
    CHECK(st.completed.empty());
  }
  st.check_every_run_ended_once();
  CHECK(st.released_stage);
}

TEST_CASE("program async stage: the stage's release comes after every run ended") {
  Source source;
  Stage st;
  st.held = true;
  {
    Pipe pipe(source, st, 3);
    REQUIRE(wait_for([&] { return open_of(st) == 3; }));
    // the program lets go of its stage while its runs are held: the pipeline holds it
    depz_stage_release(pipe.stage);
    pipe.stage = nullptr;
    CHECK_FALSE(st.released_stage);
  }
  CHECK(st.released_stage);
  st.check_every_run_ended_once();
}

TEST_CASE("program async stage: a partial set of the four is refused, naming what is missing") {
  depz_stage_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.name = "partial";
  vt.process = [](void *, depz_frame *) { return static_cast<depz_status>(DEPZ_OK); };
  vt.submit = [](void *, depz_frame *, void **) { return static_cast<depz_status>(DEPZ_OK); };
  vt.cancel = [](void *, void *) {};
  depz_stage *st = nullptr;
  CHECK(depz_stage_create(&vt, &st) == DEPZ_E_INVALID_ARGUMENT);
  CHECK(st == nullptr);
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  char details[256] = {};
  size_t needed = 0;
  REQUIRE(depz_last_error_details(details, sizeof details, &needed) == DEPZ_OK);
  CHECK(std::string(details) == R"({"vtable": "submit,wait,complete,cancel", "missing": ["wait", "complete"]})");

  depz_stage_vtable_t neg{};
  neg.struct_size = sizeof neg;
  neg.name = "negative";
  neg.process = vt.process;
  neg.parallel_runs = -1;
  CHECK(depz_stage_create(&neg, &st) == DEPZ_E_INVALID_ARGUMENT);
  REQUIRE(depz_last_error_details(details, sizeof details, &needed) == DEPZ_OK);
  CHECK(std::string(details) == R"({"parallel_runs": -1})");
}

TEST_CASE("program async stage: an old struct_size is synchronous, as before") {
  Source source;
  source.n = 8;
  Stage st;
  st.struct_size = offsetof(depz_stage_vtable_t, parallel_runs);  // a program built before the five
  st.parallel_runs = 5;                                           // beyond its struct_size: not read
  std::vector<int64_t> got;
  {
    Pipe pipe(source, st, 0);
    got = pipe.take(8, 10000);
  }
  CHECK(got == std::vector<int64_t>{0, 1, 2, 3, 4, 5, 6, 7});
  CHECK(st.processed == got);   // process, every frame
  CHECK(st.submitted.empty());  // submit beyond its struct_size: never called
  CHECK(st.runs.empty());
}

TEST_CASE("program async stage: without the four, synchronous; parallel_runs still sets the depth") {
  // The default depth counts a synchronous stage's parallel_runs (the reference reads every
  // stage's info()["parallel_runs"]); its frames never overlap: none is left in flight.
  Source source;
  source.n = 8;
  Stage st;
  st.asynchronous = false;
  st.parallel_runs = 3;
  std::vector<int64_t> got;
  {
    Pipe pipe(source, st, 0);
    got = pipe.take(8, 10000);
    depz_pipeline_metrics_t m{};
    m.struct_size = sizeof m;
    REQUIRE(depz_pipeline_metrics(pipe.p, &m) == DEPZ_OK);
    CHECK(m.inference_in_flight == 0);
  }
  CHECK(got == std::vector<int64_t>{0, 1, 2, 3, 4, 5, 6, 7});
  CHECK(st.processed == got);
}

#ifdef DEPZ_TEST_RECORDING
TEST_CASE("program async stage: a seek or a step with frames in flight cancels their runs oldest first, then frames go on") {
  bool step = false;
  SUBCASE("a seek") {}
  SUBCASE("a step") { step = true; }
  Stage st;
  st.held = true;
  depz_context *ctx = nullptr;
  REQUIRE(depz_context_create(nullptr, &ctx) == DEPZ_OK);
  depz_replay_options_t o;
  depz_replay_options_init(&o);
  o.replay_mode = DEPZ_REPLAY_EVERY_FRAME;
  o.pace_playback = DEPZ_SWITCH_OFF;
  o.loop = 1;
  depz_source *src = nullptr;
  REQUIRE(depz_source_create_recording(ctx, DEPZ_TEST_RECORDING, &o, &src) == DEPZ_OK);
  depz_stage *stage = st.make();
  depz_recal_config_t rc;
  depz_recal_config_init(&rc);
  rc.mode = DEPZ_RECAL_OFF;
  depz_pipeline_config_t c;
  depz_pipeline_config_init(&c);
  c.streams = DEPZ_STREAM_DEPTH;
  c.output_drop_policy = DEPZ_DROP_BLOCK;
  c.max_output_queue = 64;
  c.pipeline_depth = 3;
  c.recalibration = &rc;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, &stage, 1, &c, &p) == DEPZ_OK);
  REQUIRE(depz_control_set_text(p, DEPZ_SCOPE_PIPELINE, nullptr, "replay_calibration_mode", "none") == DEPZ_OK);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  REQUIRE(wait_for([&] { return open_of(st) == 3; }));
  std::vector<int64_t> held_frames;
  {
    std::lock_guard<std::mutex> lock(st.mu);
    held_frames = st.submitted;
  }
  REQUIRE(held_frames.size() == 3);
  // it drops the frames in flight (after the pipeline's 2 s budget for them): each run cancelled, none completed
  CHECK((step ? depz_replay_step(p, 1) : depz_replay_seek_frame(p, 0)) == DEPZ_OK);
  {
    std::lock_guard<std::mutex> lock(st.mu);
    CHECK(st.cancelled == held_frames);
    CHECK(st.completed.empty());
  }
  st.release();
  int got = 0;
  const auto until = Clock::now() + std::chrono::seconds(10);
  while (got < 5 && Clock::now() < until) {
    depz_frame *f = nullptr;
    if (depz_pipeline_get(p, 50, &f) != DEPZ_OK) continue;
    got++;
    depz_frame_release(f);
  }
  CHECK(got == 5);  // frames go on after it
  depz_pipeline_stop(p);
  depz_pipeline_release(p);
  depz_stage_release(stage);
  depz_source_release(src);
  depz_context_release(ctx);
  st.check_every_run_ended_once();
  CHECK(st.released_stage);
}
#endif

// pipeline.md stage rule 9 (F-x86-15): a run that never finishes ends the worker with
// engine_stalled instead of a pipeline that runs on with nothing coming.
TEST_CASE("program async stage: a run that never finishes ends the pipeline with engine_stalled") {
  Source source;
  Stage st;
  st.run_ms = 5;
  st.slow_frame = 3;
  st.slow_ms = -1;  // frame 3's run never finishes
  {
    Pipe pipe(source, st, 1, 0.5);
    const auto t0 = Clock::now();
    depz_frame *f = nullptr;
    depz_status got = DEPZ_OK;
    while (got == DEPZ_OK) {  // the frames before it, then the stall
      got = depz_pipeline_get(pipe.p, -1, &f);
      if (got == DEPZ_OK) depz_frame_release(f);
    }
    const double took = std::chrono::duration<double>(Clock::now() - t0).count();
    CHECK(got == DEPZ_E_ENGINE_STALLED);
    CHECK(took >= 0.5);
    CHECK(took < 5.0);
    depz_error_t e{};
    e.struct_size = sizeof e;
    REQUIRE(depz_pipeline_last_error(pipe.p, &e) == DEPZ_OK);
    CHECK(e.code == DEPZ_E_ENGINE_STALLED);
    CHECK(std::string(e.message).find("has not finished a run in") != std::string::npos);
    CHECK(std::string(e.message).find("the held engine") != std::string::npos);  // no engine: the stage's name
    depz_pipeline_info_t info{};
    info.struct_size = sizeof info;
    REQUIRE(depz_pipeline_info(pipe.p, &info) == DEPZ_OK);
    CHECK(info.is_running == 0);
    const auto s0 = Clock::now();
    CHECK(depz_pipeline_stop(pipe.p) == DEPZ_OK);  // not waiting for the run that never ends
    CHECK(std::chrono::duration<double>(Clock::now() - s0).count() < 3.0);
    std::lock_guard<std::mutex> lock(st.mu);
    CHECK(std::find(st.cancelled.begin(), st.cancelled.end(), 3) != st.cancelled.end());
  }
  st.check_every_run_ended_once();
}

TEST_CASE("program async stage: a slow engine is given 20 times its measured run") {
  // runs of 100 ms, then one of 1.2 s: within 20 x 100 ms, so no stall although it is more
  // than twice engine_stall_after_s (0.5 s)
  Source source;
  source.n = 16;
  Stage st;
  st.run_ms = 100;
  st.slow_frame = 8;
  st.slow_ms = 1200;
  {
    Pipe pipe(source, st, 1, 0.5);
    CHECK(pipe.take(16, 20000).size() == 16);
    depz_error_t e{};
    e.struct_size = sizeof e;
    REQUIRE(depz_pipeline_last_error(pipe.p, &e) == DEPZ_OK);
    CHECK(e.code == DEPZ_OK);
  }
  st.check_every_run_ended_once();
}

TEST_CASE("program async stage: engine_stall_after_s < 0 never stalls; 0 and NaN are refused") {
  Source source;
  Stage st;
  st.held = true;
  {
    Pipe pipe(source, st, 2, -1.0);
    REQUIRE(wait_for([&] { return open_of(st) == 2; }));
    std::this_thread::sleep_for(std::chrono::milliseconds(800));
    depz_pipeline_info_t info{};
    info.struct_size = sizeof info;
    REQUIRE(depz_pipeline_info(pipe.p, &info) == DEPZ_OK);
    CHECK(info.is_running == 1);
  }
  st.check_every_run_ended_once();
  depz_context *ctx = nullptr;
  REQUIRE(depz_context_create(nullptr, &ctx) == DEPZ_OK);
  for (const double bad : {0.0, -0.0, std::nan("")}) {
    Source s2;
    depz_source *src = s2.make(ctx);
    depz_pipeline_config_t c;
    depz_pipeline_config_init(&c);
    CHECK(c.engine_stall_after_s == 30.0);
    c.engine_stall_after_s = bad;
    depz_pipeline *p = nullptr;
    CHECK(depz_pipeline_create(src, nullptr, 0, &c, &p) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(p == nullptr);
    depz_source_release(src);
  }
  depz_context_release(ctx);
}

TEST_CASE("program async stage: a stage that gives up on its own run (engine_stalled) ends the worker") {
  Source source;
  Stage st;
  st.run_ms = 2;
  st.fail_complete = 4;
  st.complete_status = DEPZ_E_ENGINE_STALLED;
  {
    Pipe pipe(source, st, 1);
    depz_frame *f = nullptr;
    depz_status got = DEPZ_OK;
    while (got == DEPZ_OK) {
      got = depz_pipeline_get(pipe.p, 10000, &f);
      if (got == DEPZ_OK) depz_frame_release(f);
    }
    CHECK(got == DEPZ_E_ENGINE_STALLED);
    depz_pipeline_info_t info{};
    info.struct_size = sizeof info;
    REQUIRE(depz_pipeline_info(pipe.p, &info) == DEPZ_OK);
    CHECK(info.is_running == 0);
  }
  st.check_every_run_ended_once();
}

TEST_CASE("the last release from the pipeline's own worker ends it on another thread") {
  struct Last {
    std::atomic<depz_pipeline *> mine{nullptr};
    std::atomic<bool> returned{false}, stage_gone{false};
  } last;
  depz_context *ctx = nullptr;
  REQUIRE(depz_context_create(nullptr, &ctx) == DEPZ_OK);
  Source source;
  depz_source *src = source.make(ctx);
  depz_stage_vtable_t vt{};
  vt.struct_size = sizeof vt;
  vt.name = "last";
  vt.streams = DEPZ_STREAM_DEPTH;
  vt.user = &last;
  vt.process = [](void *u, depz_frame *) {
    auto *l = static_cast<Last *>(u);
    if (depz_pipeline *p = l->mine.exchange(nullptr)) {
      depz_pipeline_release(p);  // joined itself here once: the process was aborted
      l->returned = true;
    }
    return static_cast<depz_status>(DEPZ_OK);
  };
  vt.release = [](void *u) { static_cast<Last *>(u)->stage_gone = true; };
  depz_stage *st = nullptr;
  REQUIRE(depz_stage_create(&vt, &st) == DEPZ_OK);
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(src, &st, 1, nullptr, &p) == DEPZ_OK);
  depz_stage_release(st);
  depz_source_release(src);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  last.mine = p;
  const auto until = Clock::now() + std::chrono::seconds(10);
  while (!last.stage_gone && Clock::now() < until) std::this_thread::sleep_for(std::chrono::milliseconds(2));
  CHECK(last.returned);
  CHECK(last.stage_gone);  // the pipeline is gone, its stage with it
  depz_context_release(ctx);
}
