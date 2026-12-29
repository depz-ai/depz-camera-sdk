// SPDX-License-Identifier: Apache-2.0
//
// Online recalibration through the C ABI when something around it fails, as the reference's
// tests/test_recalibration_controller_failures.py runs it: a store that refuses or breaks, a
// stored correction that cannot be read or put in force, a busy pipeline, a measurement that
// crashes. The scene is abi_recalibration's (a program's own live camera); what the reference
// stages with its fakes and monkeypatches (a camera's storage controls, _apply, _KEEP_RETRY_S,
// _measure, _apply_recalibration_patch) is staged here through the closed part's test seams
// (native-private/tests/recal_test_hooks.hpp), which a test build alone has: this program
// links libdepz's code itself. Everything else is depz_* calls. The web, where a test asks for
// it (Rig(with_web)), is a fake (the reference's WEB): nothing here reaches a site.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "abi_recalibration_scene.hpp"

#include <array>
#include <filesystem>
#include <random>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <future>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <vector>

#include "calibration/codec.hpp"
#include "calibration/internal.hpp"
#include "calibration/io.hpp"
#include "recal_test_hooks.hpp"
#include "recalibration/correction_store.hpp"

namespace {

namespace recal = depz::recal;
namespace cal = depz::cal;
using cal::Value;

constexpr double STORED_PITCH = 0.001;  // the reference's STORED = {"pitch": 0.001, ...}

// A base calibration of a camera as read_base answers it (its serial and number: the key
// the correction is bound to; the reference's fake_base_record).
Value fake_base() {
  Value calib = Value::object();
  calib.set("type", Value::text("opencv8-stereo"));
  return cal::with(Value::object(), {{"status", Value::text("ok")},
                                     {"serial", Value::text("VRX6L1PSJ4-1")},
                                     {"serial_base", Value::text("VRX6L1PSJ4")},
                                     {"number", Value::integer(1)},
                                     {"calibration", calib}});
}

// The camera's storage controls (its "flash": the reference's FakeStorageControls over FLASH).
struct Flash final : recal::ControlHandle {
  std::mutex mu;
  std::map<std::string, int64_t> values{
      {"pan_absolute", 0}, {"tilt_absolute", 0}, {"focus_absolute", 0}, {"zoom_absolute", 0}};
  std::atomic<bool> refuse{false};  // the camera refuses every write
  std::optional<int64_t> get(const std::string &name) override {
    std::lock_guard<std::mutex> lock(mu);
    const auto it = values.find(name);
    if (it == values.end()) return std::nullopt;
    return it->second;
  }
  bool set(const std::string &name, int64_t v) override {
    if (refuse) return false;
    std::lock_guard<std::mutex> lock(mu);
    values[name] = v;
    return true;
  }
};

// The calibration site's corrections of the camera (the reference's FakeWeb.corrections): the
// newest one is the web copy.
struct Web final : cal::WebClient {
  std::mutex mu;
  std::vector<Value> corrections;
  Value get_calibration(const std::string &, int64_t) override { return Value(); }
  Value get_correction(const std::string &, int64_t) override {
    std::lock_guard<std::mutex> lock(mu);
    return corrections.empty() ? Value() : corrections.back();
  }
  int post_correction(const std::string &, int64_t, const Value &body) override {
    std::lock_guard<std::mutex> lock(mu);
    corrections.push_back(body);
    return 201;
  }
  std::optional<double> newest_pitch() {
    std::lock_guard<std::mutex> lock(mu);
    if (corrections.empty()) return std::nullopt;
    return cal::get(corrections.back(), "pitch").num();
  }
};

// A camera with its flash, and the seams in force for the test (none after it). with_web: the
// store has a web copy on a fake site (otherwise none).
struct Rig {
  std::shared_ptr<Flash> flash = std::make_shared<Flash>();
  std::shared_ptr<Web> web = std::make_shared<Web>();
  std::shared_ptr<recal::testing::Hooks> hooks = std::make_shared<recal::testing::Hooks>();
  std::atomic<int> saves{0};
  std::mutex mu;
  std::vector<double> periods;
  explicit Rig(bool with_web = false) {
    hooks->store = [f = flash, w = with_web ? web : nullptr] {
      return std::make_unique<recal::CorrectionStore>(fake_base(), [f] { return f; }, w);
    };
    hooks->before_save = [this](const std::array<double, 4> &) { saves++; };
    hooks->on_keep_period = [this](double s) {
      std::lock_guard<std::mutex> lock(mu);
      periods.push_back(s);
    };
    recal::testing::set_hooks(hooks);
  }
  ~Rig() { recal::testing::set_hooks(nullptr); }

  // The camera holds pitch as its correction (written by an earlier run: _preload).
  void preload(double pitch = STORED_PITCH) {
    recal::CorrectionStore s(fake_base(), [f = flash] { return f; }, nullptr);
    REQUIRE(s.save({pitch, 0.0, 0.0, 0.0}) == "camera");
  }
  // Only the web holds pitch for the camera (its controls hold nothing: _preload_web).
  void preload_web(double pitch = STORED_PITCH) {
    Value four = Value::object();
    for (const char *k : {"pitch", "roll", "yaw", "ty"}) four.set(k, Value::real(0.0));
    four.set("pitch", Value::real(pitch));
    std::lock_guard<std::mutex> lock(web->mu);
    web->corrections.push_back(cal::web_correction_body(four));
  }
  // What the camera's controls hold as a valid correction, zero included (none: nothing valid).
  std::optional<recal::StoredCorrection> held() {
    recal::CorrectionStore s(fake_base(), [f = flash] { return f; }, nullptr);
    return s.load(false);
  }
  // The camera lost its controls' contents (the all-zero state after a flash): the web answers.
  void wipe() {
    std::lock_guard<std::mutex> lock(flash->mu);
    for (auto &kv : flash->values) kv.second = 0;
  }
  // What the camera holds (_stored): none when nothing valid.
  std::optional<recal::StoredCorrection> stored() {
    recal::CorrectionStore s(fake_base(), [f = flash] { return f; }, nullptr);
    std::optional<recal::StoredCorrection> got = s.load(false);
    if (got && got->pitch == 0.0 && got->roll == 0.0 && got->yaw == 0.0 && got->ty == 0.0) return std::nullopt;
    return got;
  }
};

std::string storage(depz_pipeline *p) { return status(p).storage; }

void set_persist(depz_pipeline *p, bool on) {
  depz_recal_config_t rc;
  depz_recal_config_init(&rc);
  rc.mode = status(p).mode;
  rc.persist = on ? DEPZ_SWITCH_ON : DEPZ_SWITCH_OFF;
  REQUIRE(depz_recal_configure(p, &rc) == DEPZ_OK);
}

struct Running {
  depz_pipeline *p;
  explicit Running(depz_pipeline *pp) : p(pp) { REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK); }
  ~Running() {
    depz_pipeline_stop(p);
    depz_pipeline_release(p);
  }
};

}  // namespace

// ---- storing: what the camera did not take -------------------------------------------------

// test_a_correction_beyond_the_storage_is_in_force_but_never_retried
TEST_CASE("a correction beyond the storage is in force but never retried") {
  Context c;
  Rig rig;
  rig.hooks->keep_retry_s = std::make_pair(0.2, 1.0);
  Running r(pipeline(c.ctx, DEPZ_RECAL_MANUAL));
  REQUIRE(recal::testing::apply_now(r.p, 0.25, 0, 0, 0) == DEPZ_OK);
  CHECK(storage(r.p) == "not stored: out_of_range");
  CHECK(status(r.p).correction_pitch == doctest::Approx(0.25));
  std::this_thread::sleep_for(std::chrono::milliseconds(1500));  // several retry periods
  CHECK(rig.saves == 1);
  CHECK(!rig.stored());
}

// test_a_store_that_breaks_is_tried_again_until_it_takes_the_correction
TEST_CASE("a store that breaks is tried again until it takes the correction") {
  Context c;
  Rig rig;
  rig.hooks->keep_retry_s = std::make_pair(0.3, 1.0);
  std::atomic<int> left{1};
  rig.hooks->before_save = [&](const std::array<double, 4> &) {
    rig.saves++;
    if (left-- > 0) throw std::runtime_error("the store broke");
  };
  Running r(pipeline(c.ctx, DEPZ_RECAL_MANUAL));
  REQUIRE(recal::testing::apply_now(r.p, STORED_PITCH, 0, 0, 0) == DEPZ_OK);
  CHECK(storage(r.p) == "not stored: error");
  CHECK(!rig.stored());
  CHECK(reached([&] { return storage(r.p) == "camera"; }, 60000));
  CHECK(rig.saves >= 2);
  REQUIRE(rig.stored());
  CHECK(rig.stored()->pitch == doctest::Approx(STORED_PITCH).epsilon(0.03));
}

// test_a_correction_not_taken_is_never_written_after_persist_is_switched_off
TEST_CASE("a correction not taken is never written after persist is switched off") {
  Context c;
  Rig rig;
  rig.hooks->keep_retry_s = std::make_pair(0.2, 1.0);
  rig.flash->refuse = true;
  Running r(pipeline(c.ctx, DEPZ_RECAL_MANUAL));
  REQUIRE(recal::testing::apply_now(r.p, STORED_PITCH, 0, 0, 0) == DEPZ_OK);
  CHECK(storage(r.p) == "not stored: camera_refused");
  set_persist(r.p, false);
  rig.flash->refuse = false;  // the camera would take it now
  const int n = rig.saves;
  std::this_thread::sleep_for(std::chrono::milliseconds(1500));
  CHECK(rig.saves == n);
  CHECK(!rig.stored());
  CHECK(storage(r.p) == "none");
  CHECK(status(r.p).correction_pitch == doctest::Approx(STORED_PITCH));  // still in force
}

// test_the_retry_of_a_refused_correction_backs_off_to_its_limit: the retry period doubles
// from _KEEP_RETRY_S[0] up to _KEEP_RETRY_S[1] (here 0.05 s and 0.4 s).
TEST_CASE("the retry of a refused correction backs off to its limit") {
  Context c;
  Rig rig;
  rig.hooks->keep_retry_s = std::make_pair(0.05, 0.4);
  rig.flash->refuse = true;
  Running r(pipeline(c.ctx, DEPZ_RECAL_MANUAL));
  REQUIRE(recal::testing::apply_now(r.p, STORED_PITCH, 0, 0, 0) == DEPZ_OK);
  CHECK(reached([&] {
    std::lock_guard<std::mutex> lock(rig.mu);
    return rig.periods.size() >= 6;
  }, 60000));
  CHECK(storage(r.p) == "not stored: camera_refused");
  std::lock_guard<std::mutex> lock(rig.mu);
  const std::vector<double> want{0.05, 0.1, 0.2, 0.4, 0.4, 0.4};
  for (size_t i = 0; i < want.size(); i++) CHECK(rig.periods[i] == doctest::Approx(want[i]));
}

// ---- the stored correction at start ----------------------------------------------------------

// test_a_stored_correction_that_cannot_be_read_does_not_stop_recalibration
TEST_CASE("a stored correction that cannot be read does not stop recalibration") {
  Context c;
  Rig rig;
  rig.preload();
  rig.hooks->throw_loads = 1;
  Running r(pipeline(c.ctx, DEPZ_RECAL_MANUAL));
  const depz_recal_status_t st = status(r.p);
  CHECK(st.available == 1);
  CHECK(st.correction_pitch == 0.0);
  REQUIRE(recal::testing::apply_now(r.p, 0.002, 0, 0, 0) == DEPZ_OK);
  CHECK(storage(r.p) == "camera");
  REQUIRE(rig.stored());
  CHECK(rig.stored()->pitch == doctest::Approx(0.002).epsilon(0.02));
}

// test_a_web_sync_that_breaks_at_start_still_restores_the_stored_correction
TEST_CASE("a web sync that breaks at start still restores the stored correction") {
  Context c;
  Rig rig;
  rig.preload();
  rig.hooks->throw_sync_web = true;
  Running r(pipeline(c.ctx, DEPZ_RECAL_MANUAL));
  CHECK(status(r.p).correction_pitch == doctest::Approx(STORED_PITCH).epsilon(0.03));
  CHECK(storage(r.p) == "camera");
}

// Python: Pipeline._open_and_spawn puts the stored correction into the calibration (_recal._prepare)
// before its first geometry: the canvas is built once, on the corrected calibration (the native
// start built it, then the restore built it again: ~0.1-0.2 s of a camera's start).
TEST_CASE("a stored correction is in force before the first canvas: a start builds the canvas once") {
  Context c;
  Rig rig;
  rig.preload();
  depz_pipeline *p = pipeline(c.ctx, DEPZ_RECAL_OFF);
  CHECK(p->canvas_builds.load() == 0);
  Running r(p);
  CHECK(p->canvas_builds.load() == 1);
  CHECK(status(r.p).correction_pitch == doctest::Approx(STORED_PITCH).epsilon(0.03));
  CHECK(right_rotation(active_calibration(r.p)) != right_rotation(calib_dict()));
}

// test_a_restore_deferred_by_a_busy_pipeline_is_tried_again: the web copy arrives while the
// pipeline cannot take a patch (a photo being taken): it is put in force at a later round, not
// lost. Mode "off" restores it too (it keeps the stored correction in force) but does not write
// it into the camera: "off" stores nothing.
TEST_CASE("a restore deferred by a busy pipeline is tried again") {
  Context c;
  Rig rig(true);
  rig.preload_web();
  rig.hooks->defer_patches = 1;
  Running r(pipeline(c.ctx, DEPZ_RECAL_OFF));
  CHECK(reached([&] { return status(r.p).correction_pitch != 0.0; }, 60000));
  CHECK(rig.hooks->defer_patches == 0);  // the first one was deferred
  CHECK(status(r.p).correction_pitch == doctest::Approx(STORED_PITCH).epsilon(0.03));
  const auto h = history(r.p);
  REQUIRE(!h.empty());
  CHECK(h.back().kind == DEPZ_RECAL_EVENT_RESTORE);
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  CHECK(!rig.stored());
  CHECK(rig.saves == 0);
}

// test_a_trigger_that_cannot_start_from_the_stored_correction_is_refused: a trigger first
// brings the stored correction (here the web copy) into force; the pipeline cannot take it:
// BUSY (measured from the factory calibration, it would store a correction without the stored
// one over it).
TEST_CASE("a trigger that cannot start from the stored correction is refused") {
  Context c;
  Rig rig(true);
  rig.preload_web();
  rig.hooks->defer_patches = 1000000;
  Running r(pipeline(c.ctx, DEPZ_RECAL_MANUAL));
  int32_t applied = 7;
  CHECK(depz_recal_trigger(r.p, 60000, &applied) == DEPZ_E_BUSY);
  CHECK(status(r.p).correction_pitch == 0.0);
  CHECK(!rig.stored());
  REQUIRE(rig.web->newest_pitch());
  CHECK(*rig.web->newest_pitch() == doctest::Approx(STORED_PITCH).epsilon(0.03));
  rig.hooks->defer_patches = 0;
}

// F-m2-hang-01: a stop while the recalibration's thread is about to put a correction in force
// on the worker. The stop holds the pipeline's lock while it joins that thread; the thread's
// worker command used to wait for the same lock (a deadlock: depz_pipeline_stop never
// returned). Here the web copy's restore is held in its worker command (worker_command_delay_ms)
// until the stop has the lock; the stop must return, and the correction is still put in force (on the stopped
// pipeline, as before the worker command).
TEST_CASE("a stop while recalibration puts a correction in force returns") {
  Context c;
  Rig rig(true);
  rig.preload_web();
  rig.hooks->worker_command_delay_ms = 1500;
  depz_pipeline *p = pipeline(c.ctx, DEPZ_RECAL_MANUAL);
  REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
  std::this_thread::sleep_for(std::chrono::milliseconds(300));  // the restore is held in its worker command
  auto stopped = std::async(std::launch::async, [p] { return depz_pipeline_stop(p); });
  if (stopped.wait_for(std::chrono::seconds(60)) != std::future_status::ready) {
    // deadlocked: no way to unwind the threads; end the process so that the run fails, not hangs
    std::fprintf(stderr, "a stop while recalibration puts a correction in force: depz_pipeline_stop did not return in 60 s\n");
    std::fflush(stderr);
    std::_Exit(3);
  }
  CHECK(stopped.get() == DEPZ_OK);
  rig.hooks->worker_command_delay_ms = 0;
  CHECK(status(p).correction_pitch == doctest::Approx(STORED_PITCH).epsilon(0.03));
  depz_pipeline_release(p);
}

// ---- mode "off": the stored correction stays in force; nothing is changed or stored -----------

// test_off_keeps_the_saved_correction_in_force: "off" means "do not change the correction",
// not "drop it": the camera's correction is in force from the start, is not changed or stored
// again while the eyes are watched, and is where a later mode starts from.
TEST_CASE("off keeps the saved correction in force") {
  Context c;
  Rig rig;
  rig.preload();
  Running r(pipeline(c.ctx, DEPZ_RECAL_OFF));
  CHECK(status(r.p).correction_pitch == doctest::Approx(STORED_PITCH).epsilon(0.03));  // from the start
  CHECK(right_rotation(active_calibration(r.p)) != right_rotation(calib_dict()));
  CHECK(reached([&] { return status(r.p).measurements >= 1; }, 60000));
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  const depz_recal_status_t st = status(r.p);
  CHECK(st.state == DEPZ_RECAL_STATE_OFF);
  CHECK(st.corrections_applied == 0);
  // the eyes are ROWS_OFF rows apart: watched, not corrected - in their rows, the shape, and nothing against
  // the distance
  CHECK(st.row_misalignment_px > 1.5);
  CHECK(std::isfinite(st.row_uncertainty_px));
  CHECK(st.distance == DEPZ_DISTANCE_UNVERIFIED);
  CHECK(st.correction_pitch == doctest::Approx(STORED_PITCH).epsilon(0.03));
  CHECK(rig.saves == 0);  // nothing stored
  set_mode(r.p, DEPZ_RECAL_MANUAL);
  CHECK(status(r.p).correction_pitch == doctest::Approx(STORED_PITCH).epsilon(0.03));
  REQUIRE(rig.stored());
  CHECK(rig.stored()->pitch == doctest::Approx(STORED_PITCH).epsilon(0.03));
}

// test_off_puts_the_web_copy_in_force_but_not_into_the_camera: the camera lost its correction;
// the web still has it. "off" restores it for the run but writes nothing into the camera;
// leaving "off" writes it (the next start needs no network).
TEST_CASE("off puts the web copy in force but not into the camera") {
  Context c;
  Rig rig(true);
  rig.preload_web();
  Running r(pipeline(c.ctx, DEPZ_RECAL_OFF));
  CHECK(reached([&] { return !history(r.p).empty(); }, 60000));
  CHECK(history(r.p).front().kind == DEPZ_RECAL_EVENT_RESTORE);
  CHECK(status(r.p).correction_pitch == doctest::Approx(STORED_PITCH).epsilon(0.03));
  std::this_thread::sleep_for(std::chrono::milliseconds(500));
  CHECK(!rig.stored());
  CHECK(rig.saves == 0);
  set_mode(r.p, DEPZ_RECAL_MANUAL);
  CHECK(reached([&] { return rig.stored().has_value(); }, 60000));
  REQUIRE(rig.stored());
  CHECK(rig.stored()->pitch == doctest::Approx(STORED_PITCH).epsilon(0.03));
  CHECK(status(r.p).correction_pitch == doctest::Approx(STORED_PITCH).epsilon(0.03));
}

// ---- the thread ----------------------------------------------------------------------------

// test_a_measurement_that_crashes_does_not_end_recalibration
TEST_CASE("a measurement that crashes does not end recalibration") {
  Context c;
  Rig rig;
  Running r(pipeline(c.ctx, DEPZ_RECAL_MANUAL));
  CHECK(reached([&] { return status(r.p).measurements >= 1; }, 60000));
  rig.hooks->throw_measurements = 1;
  CHECK(reached([&] { return rig.hooks->throw_measurements == 0; }, 60000));
  const int64_t n = status(r.p).measurements;
  CHECK(reached([&] { return status(r.p).measurements >= n + 2; }, 60000));
}

// test_a_trigger_on_a_slow_host_is_not_taken_for_one_without_frames (F-swift-02): the
// trigger's deadline is a wait for the next measured pair, not for all of them. Each
// measurement takes 1.6 s more and the deadline is 3 s: the three pairs a trigger with nothing
// to fix needs take 4.8 s and more, which ended it with TIMEOUT "recalibration got no frames to
// measure" when the deadline ran from the trigger; now each pair moves it forward.
TEST_CASE("a trigger on a slow host is not taken for one without frames") {
  Context c;
  Rig rig;
  rig.hooks->trigger_timeout_s = 3.0;
  Running r(pipeline(c.ctx, DEPZ_RECAL_MANUAL, 0));
  REQUIRE(reached([&] { return status(r.p).measurements >= 1; }, 60000));
  rig.hooks->measure_delay_ms = 1600;
  const auto t0 = std::chrono::steady_clock::now();
  int32_t applied = 7;
  CHECK(depz_recal_trigger(r.p, 120000, &applied) == DEPZ_OK);
  const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  CHECK(applied == 0);  // nothing to correct
  CHECK(took > 3.0);    // it outlasted the deadline counted from the start
  rig.hooks->measure_delay_ms = 0;
  CHECK(status(r.p).corrections_applied == 0);
  CHECK(reached([&] { return !status(r.p).busy; }, 30000));
}

// test_a_reset_that_cannot_be_applied_changes_nothing: BUSY, the correction in force and the
// stored one unchanged; once the pipeline is free the reset works.
TEST_CASE("a reset that cannot be applied changes nothing") {
  Context c;
  Rig rig;
  Running r(pipeline(c.ctx, DEPZ_RECAL_MANUAL));
  int32_t applied = 0;
  REQUIRE(depz_recal_trigger(r.p, 120000, &applied) == DEPZ_OK);
  REQUIRE(applied == 1);
  CHECK(reached([&] { return storage(r.p) == "camera"; }));  // held up: stored
  const double before = status(r.p).correction_pitch;
  CHECK(before != 0.0);
  rig.hooks->defer_patches = 1000000;
  CHECK(depz_recal_reset(r.p, 0) == DEPZ_E_BUSY);
  rig.hooks->defer_patches = 0;
  CHECK(status(r.p).correction_pitch == before);
  REQUIRE(rig.stored());
  CHECK(rig.stored()->pitch != 0.0);
  REQUIRE(depz_recal_reset(r.p, 0) == DEPZ_OK);  // and it works when the pipeline is free
  const auto h = history(r.p);
  REQUIRE(!h.empty());
  CHECK(h.back().kind == DEPZ_RECAL_EVENT_RESET);
}

// test_reset_in_every_mode_stores_zero_and_the_old_correction_never_comes_back: Reset correction
// puts the factory calibration in force and stores "no correction" in the camera and its web copy
// in every mode; the mode stays; a restart - also of a camera that lost its controls' contents,
// which then asks the web - finds zero, never the old correction.
TEST_CASE("reset correction in every mode stores zero in the camera and the web copy; the old one never comes back") {
  for (const depz_recal_mode mode : {DEPZ_RECAL_OFF, DEPZ_RECAL_MANUAL, DEPZ_RECAL_CONTINUOUS}) {
    CAPTURE(static_cast<int>(mode));
    Context c;
    Rig rig(true);
    rig.preload();
    rig.preload_web();
    {
      Running r(pipeline(c.ctx, mode));
      CHECK(status(r.p).correction_pitch == doctest::Approx(STORED_PITCH).epsilon(0.03));  // restored
      REQUIRE(depz_recal_reset(r.p, 5000) == DEPZ_OK);
      const auto h = history(r.p);
      REQUIRE(!h.empty());
      CHECK(h.back().kind == DEPZ_RECAL_EVENT_RESET);
      CHECK(status(r.p).mode == mode);  // the mode stays
      if (mode != DEPZ_RECAL_CONTINUOUS) {
        CHECK(status(r.p).correction_pitch == 0.0);
        CHECK(right_rotation(active_calibration(r.p)) == right_rotation(calib_dict()));
      }
      const auto held = rig.held();  // the camera: a valid "no correction"
      REQUIRE(held);
      CHECK((held->pitch == 0.0 && held->roll == 0.0 && held->yaw == 0.0 && held->ty == 0.0));
      CHECK(reached([&] { return rig.web->newest_pitch() == std::optional<double>(0.0); }, 30000));
      if (mode == DEPZ_RECAL_CONTINUOUS)  // starts over from the factory calibration and corrects again
        CHECK(reached([&] {
          const auto after = history(r.p);
          return after.size() > h.size() && after.back().kind == DEPZ_RECAL_EVENT_AUTO;
        }, 120000));
    }
    if (mode == DEPZ_RECAL_CONTINUOUS) continue;
    for (const bool lost_controls : {false, true}) {
      CAPTURE(lost_controls);
      if (lost_controls) rig.wipe();
      Running r(pipeline(c.ctx, mode));
      std::this_thread::sleep_for(std::chrono::milliseconds(1000));  // the web read is the thread's
      CHECK(status(r.p).correction_pitch == 0.0);
      CHECK(right_rotation(active_calibration(r.p)) == right_rotation(calib_dict()));
      for (const auto &e : history(r.p)) CHECK(e.kind != DEPZ_RECAL_EVENT_RESTORE);
    }
  }
}

// test_reset_stores_zero_also_with_persist_off: an explicit reset is stored whatever persist
// says, or the camera's old correction would come back once persist is on again.
TEST_CASE("reset correction stores zero also with persist off") {
  Context c;
  Rig rig;
  rig.preload();
  {
    Running r(pipeline(c.ctx, DEPZ_RECAL_OFF));
    set_persist(r.p, false);
    REQUIRE(depz_recal_reset(r.p, 5000) == DEPZ_OK);
    const auto held = rig.held();
    REQUIRE(held);
    CHECK(held->pitch == 0.0);
    CHECK(storage(r.p) == "none");  // what persist off shows
  }
  Running r(pipeline(c.ctx, DEPZ_RECAL_MANUAL));
  CHECK(status(r.p).correction_pitch == 0.0);
}

// ---- the reference's vectors: contracts/recalibration/reset_vectors.json ------------------------

namespace {

// The vectors' camera: the scene's fake live camera, its eyes aligned and untextured (the
// reference's FakeStereoSource: continuous mode finds nothing to correct in a case's time),
// recalibration in `mode` with persist and web_copy as given.
depz_pipeline *vector_pipeline(depz_context *ctx, depz_recal_mode mode, bool persist, bool web_copy) {
  Camera *cam = nullptr;
  depz_source *s = camera_source(ctx, 0, &cam);
  std::fill(cam->pixels.begin(), cam->pixels.end(), uint8_t{128});
  depz_recal_config_t rc;
  depz_recal_config_init(&rc);
  rc.mode = mode;
  rc.persist = persist ? DEPZ_SWITCH_ON : DEPZ_SWITCH_OFF;
  rc.web_copy = web_copy ? DEPZ_SWITCH_ON : DEPZ_SWITCH_OFF;
  depz_pipeline_config_t cfg;
  depz_pipeline_config_init(&cfg);
  cfg.recalibration = &rc;
  cfg.canvas_width = EYE_W;
  cfg.canvas_height = EYE_H;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, nullptr, 0, &cfg, &p) == DEPZ_OK);
  depz_source_release(s);
  return p;
}

depz_recal_mode mode_of(const std::string &name) {
  if (name == "off") return DEPZ_RECAL_OFF;
  if (name == "manual") return DEPZ_RECAL_MANUAL;
  REQUIRE(name == "continuous");
  return DEPZ_RECAL_CONTINUOUS;
}

std::string kind_name(depz_recal_event_kind k) {
  switch (k) {
    case DEPZ_RECAL_EVENT_AUTO: return "auto";
    case DEPZ_RECAL_EVENT_MANUAL: return "manual";
    case DEPZ_RECAL_EVENT_RESTORE: return "restore";
    case DEPZ_RECAL_EVENT_REFERENCE: return "reference";
    case DEPZ_RECAL_EVENT_RESET: return "reset";
    case DEPZ_RECAL_EVENT_ROLLBACK: return "rollback";
  }
  return "unknown";
}

// [pitch, roll, yaw, ty] against the vector's, within tol (0: exact).
template <class T>
void check_four(const T &got, const json &want, double tol) {
  REQUIRE(want.size() == 4);
  const std::array<double, 4> g{got.correction_pitch, got.correction_roll, got.correction_yaw, got.correction_ty};
  for (size_t i = 0; i < 4; ++i) {
    CAPTURE(i);
    if (tol == 0.0) CHECK(g[i] == want[i].get<double>());
    else CHECK(std::abs(g[i] - want[i].get<double>()) <= tol);
  }
}

size_t web_count(Web &w) {
  std::lock_guard<std::mutex> lock(w.mu);
  return w.corrections.size();
}

// The web copy's newest [pitch, roll, yaw, ty] (none: the web holds nothing).
std::optional<std::array<double, 4>> web_newest(Web &w) {
  std::lock_guard<std::mutex> lock(w.mu);
  if (w.corrections.empty()) return std::nullopt;
  std::array<double, 4> out{};
  const char *terms[4] = {"pitch", "roll", "yaw", "ty"};
  for (size_t i = 0; i < 4; ++i) out[i] = cal::get(w.corrections.back(), terms[i]).num();
  return out;
}

bool same_four(const std::optional<std::array<double, 4>> &got, const json &want, double tol) {
  if (!got) return false;
  for (size_t i = 0; i < 4; ++i)
    if (std::abs((*got)[i] - want[i].get<double>()) > tol) return false;
  return true;
}

}  // namespace

// What the reference's Recalibration.reset_correction() does (make_reset_vectors.py), case by case:
// a camera and web copy that hold "stored"; per mode / persist / web_copy the correction in force
// at start, after the reset (its event, the correction, the mode stays, the camera's four storage
// controls exactly, the web copy's newest or nothing sent), after a restart, and after one more with
// the camera's controls wiped (the web is asked): never the old correction, no restore. Each case a
// new process as far as the web copy goes (the generator clears _WEB_COPY per case).
TEST_CASE("reset correction does what the reference's vectors say (reset_vectors.json)") {
  const char *dir = std::getenv("DEPZ_CONTRACTS_DIR");
  REQUIRE(dir != nullptr);
  std::ifstream f(std::string(dir) + "/recalibration/reset_vectors.json");
  REQUIRE(f.good());
  const json v = json::parse(f);
  const double tol = v["tolerance"]["restored_correction_abs"].get<double>();
  const json &stored = v["stored"];
  REQUIRE(stored.size() == 4);
  REQUIRE(stored[1].get<double>() == 0.0);  // the rig stores a pitch alone
  REQUIRE(stored[2].get<double>() == 0.0);
  REQUIRE(stored[3].get<double>() == 0.0);
  REQUIRE(v["base"]["serial"].get<std::string>() == "VRX6L1PSJ4");  // the rig's fake_base
  REQUIRE(v["base"]["number"].get<int64_t>() == 1);
  REQUIRE(v["live"].size() == 12);  // 3 modes x persist x web_copy
  for (const json &k : v["live"]) {
    const std::string name = k["case"].get<std::string>();
    CAPTURE(name);
    const depz_recal_mode mode = mode_of(k["mode"].get<std::string>());
    const bool persist = k["persist"].get<bool>(), web_copy = k["web_copy"].get<bool>();
    Context c;
    recal::testing::forget_web_copies();
    Rig rig(true);
    rig.preload(stored[0].get<double>());
    rig.preload_web(stored[0].get<double>());
    const size_t sent_before = web_count(*rig.web);
    {
      Running r(vector_pipeline(c.ctx, mode, persist, web_copy));
      check_four(status(r.p), k["start"]["correction"], tol);
      REQUIRE(depz_recal_reset(r.p, 5000) == DEPZ_OK);
      const json &reset = k["reset"];
      const auto h = history(r.p);
      REQUIRE(!h.empty());
      CHECK(kind_name(h.back().kind) == reset["event"]["kind"].get<std::string>());
      check_four(h.back(), reset["event"]["correction"], 0.0);
      check_four(status(r.p), reset["correction"], 0.0);
      CHECK(status(r.p).mode == mode_of(reset["mode"].get<std::string>()));
      for (const auto &[control, want] : reset["controls"].items()) {
        CAPTURE(control);
        CHECK(rig.flash->get(control) == std::optional<int64_t>(want.get<int64_t>()));
      }
      const json &web = reset["web"];
      if (web["sent"].get<bool>()) {
        CHECK(reached([&] { return web_count(*rig.web) > sent_before && same_four(web_newest(*rig.web), web["newest"], 1e-12); },
                      30000));
      } else {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        CHECK(web_count(*rig.web) == sent_before);
        CHECK(same_four(web_newest(*rig.web), web["newest"], 1e-12));
      }
    }
    for (const json &restart : k["restarts"]) {
      const bool wiped = restart["controls_wiped"].get<bool>();
      CAPTURE(wiped);
      if (wiped) rig.wipe();
      Running r(vector_pipeline(c.ctx, mode, persist, web_copy));
      std::this_thread::sleep_for(std::chrono::milliseconds(1000));  // the web read is the thread's
      check_four(status(r.p), restart["correction"], tol);
      bool restored = false;
      for (const auto &e : history(r.p)) restored = restored || e.kind == DEPZ_RECAL_EVENT_RESTORE;
      CHECK(restored == restart["restored"].get<bool>());
    }
  }
}

// test_a_change_the_caller_was_told_timed_out_never_lands: a slow pipeline takes the patch
// longer than the caller waits; the caller hears TIMEOUT (or BUSY) and the known distance is
// then neither applied nor stored.
TEST_CASE("a change the caller was told timed out never lands") {
  Context c;
  Rig rig;
  Running r(pipeline(c.ctx, DEPZ_RECAL_MANUAL, 0));
  CHECK(reached([&] { return status(r.p).measurements > 0; }));
  rig.hooks->patch_delay_ms = 600;
  const depz_status got = depz_recal_set_reference_distance(r.p, 2.0, 2.2, 200);
  CHECK((got == DEPZ_E_TIMEOUT || got == DEPZ_E_BUSY));
  std::this_thread::sleep_for(std::chrono::milliseconds(800));
  rig.hooks->patch_delay_ms = 0;
  CHECK(status(r.p).correction_yaw == 0.0);
  CHECK((!rig.stored() || rig.stored()->yaw == 0.0));
  // RecalibrationStatus.error: why that correction was not put in force, until one is
  // (the request was taken within the caller's 200 ms: its patch ran and timed out)
  REQUIRE(reached([&] { return status(r.p).error[0] != '\0'; }, 10000));
  CHECK(std::string(status(r.p).error) == "DepzError: the pipeline did not take the patch in time");
  REQUIRE(depz_recal_reset(r.p, 5000) == DEPZ_OK);
  CHECK(std::string(status(r.p).error).empty());
}

// ---- a correction and the canvas: in force together ------------------------------------------

// The reference puts recalibration's correction in force in a worker command that rebuilds the
// canvas on it (_handle_apply_recalibration: _patch_calibration), so that the calibration and its
// layout change together. On a paused replay no frame follows: the layout must be there at once
// (depz_pipeline_info, depz_pipeline_calibration), not at a next frame that never comes.
TEST_CASE("a correction on a paused replay: the active calibration and its layout change together") {
  const char *dir = std::getenv("DEPZ_CONTRACTS_DIR");
  REQUIRE(dir != nullptr);
  Context c;
  depz_replay_options_t o;
  depz_replay_options_init(&o);
  o.replay_mode = DEPZ_REPLAY_EVERY_FRAME;
  o.pace_playback = DEPZ_SWITCH_OFF;
  depz_source *s = nullptr;
  REQUIRE(depz_source_create_recording(c.ctx, (std::string(dir) + "/recording/tiny_stereo.mkv").c_str(), &o, &s) ==
          DEPZ_OK);
  depz_recal_config_t rc;
  depz_recal_config_init(&rc);
  rc.mode = DEPZ_RECAL_MANUAL;
  rc.persist = DEPZ_SWITCH_OFF;
  rc.web_copy = DEPZ_SWITCH_OFF;
  depz_pipeline_config_t pc;
  depz_pipeline_config_init(&pc);
  pc.recalibration = &rc;
  depz_pipeline *p = nullptr;
  REQUIRE(depz_pipeline_create(s, nullptr, 0, &pc, &p) == DEPZ_OK);
  depz_source_release(s);
  Running r(p);
  depz_frame *fr = nullptr;
  REQUIRE(depz_pipeline_get(p, 5000, &fr) == DEPZ_OK);
  depz_frame_release(fr);
  REQUIRE(depz_replay_pause(p) == DEPZ_OK);
  // The replay paused at a frame, as the bindings' twins put it (pause, then seek): a pause
  // keeps a frame the worker was already reading (the replay's grab looks at the pause once,
  // at its start, as the reference's _grab_synchronous); its step, after the correction's
  // command, could adopt that frame's calibration packet, and the checks below would then
  // read in_force in the middle of that adoption (the canvas still the one before it). The
  // seek is a worker command: it drops that frame and adopts its target's packet with the
  // canvas built on it before it returns; nothing is adopted after it.
  REQUIRE(depz_replay_seek_frame(p, 0) == DEPZ_OK);
  auto active = [p](depz_pipeline_info_t &i) {
    i = depz_pipeline_info_t{};
    i.struct_size = sizeof i;
    i.has_canvas_layout = -1;
    REQUIRE(depz_pipeline_info(p, &i) == DEPZ_OK);
    depz_calibration *cal = nullptr;
    REQUIRE(depz_pipeline_calibration(p, &cal) == DEPZ_OK);
    const std::shared_ptr<const depz::geometry::Calibration> held = cal->cal;
    depz_canvas_layout_t l{};
    l.struct_size = sizeof l;
    CHECK(depz_calibration_canvas_layout(cal, &l) == DEPZ_OK);
    depz_calibration_release(cal);
    CHECK(i.canvas_layout_eye_w == l.eye_w);
    CHECK(i.canvas_layout_canvas_width == l.canvas_width);
    return held;
  };
  depz_pipeline_info_t i{};
  const auto before = active(i);
  REQUIRE(i.has_canvas_layout == 1);
  REQUIRE(recal::testing::apply_now(p, 0.002, 0, 0, 0) == DEPZ_OK);
  // at once: the corrected calibration is the active one, with the canvas built on it
  const auto after = active(i);
  CHECK(i.has_canvas_layout == 1);
  CHECK(after != before);
  CHECK(status(p).correction_pitch == doctest::Approx(0.002).epsilon(1e-6));
  std::shared_ptr<const depz::geometry::Calibration> in_force;
  {
    std::lock_guard<std::mutex> lock(p->calmu);
    in_force = p->in_force;
  }
  std::lock_guard<std::mutex> lock(p->mmu);
  CHECK(p->canvas_cal == after);
  CHECK(in_force != nullptr);
  CHECK(p->canvas_from == in_force);
}

// ---- a camera's stored correction without a pipeline: stored_correction_vectors.json -----------

namespace {

// The test-only stand-in camera of DEPZ_TEST_STAND_IN_CAMERA (src/platform/stand_in_camera.hpp)
// with this file's text, in a file of its own; unset again at the end.
struct StandIn {
  std::filesystem::path path;
  explicit StandIn(const json &doc) {
    std::random_device rd;  // a name of this run's own (other builds run this test at the same time)
    path = std::filesystem::temp_directory_path() /
           ("depz-stored-correction-" + std::to_string(rd()) + "-" + std::to_string(rd()) + ".json");
    std::ofstream(path) << doc.dump();
    // the stand-in alone, under the library's block of real devices (the hardware gate)
    const char *was = std::getenv("DEPZ_TEST_NO_DEVICES");
    blocked_before = was != nullptr ? std::optional<std::string>(was) : std::nullopt;
    setenv("DEPZ_TEST_NO_DEVICES", "1", 1);
    const std::filesystem::path file = path;
    setenv("DEPZ_TEST_STAND_IN_CAMERA", file.string().c_str(), 1);
  }
  std::optional<std::string> blocked_before;
  ~StandIn() {
    setenv("DEPZ_TEST_STAND_IN_CAMERA", "", 1);
    if (blocked_before) setenv("DEPZ_TEST_NO_DEVICES", blocked_before->c_str(), 1);
    else unsetenv("DEPZ_TEST_NO_DEVICES");
    std::error_code ec;
    std::filesystem::remove(path, ec);
  }
};

depz_camera *stand_in_camera(depz_context *ctx, const std::string &serial) {
  depz_camera *cam = nullptr;
  REQUIRE(depz_find_camera(ctx, serial.c_str(), &cam) == DEPZ_OK);
  return cam;
}

json calibration_json(const depz_calibration *c) { return json::parse(c->cal->to_json()); }

std::string last_details() {
  char buf[1024];
  size_t needed = 0;
  REQUIRE(depz_last_error_details(buf, sizeof buf, &needed) == DEPZ_OK);
  return buf;
}

// Two JSON values equal, numbers within tol (a JSON round trip of doubles).
bool same_json(const json &a, const json &b, double tol) {
  if (a.is_number() && b.is_number()) return std::abs(a.get<double>() - b.get<double>()) <= tol;
  if (a.type() != b.type() || a.size() != b.size()) return false;
  if (a.is_object()) {
    for (const auto &[k, v] : a.items())
      if (!b.contains(k) || !same_json(v, b.at(k), tol)) return false;
    return true;
  }
  if (a.is_array()) {
    for (size_t i = 0; i < a.size(); ++i)
      if (!same_json(a[i], b[i], tol)) return false;
    return true;
  }
  return a == b;
}

json stored_vectors() {
  const char *dir = std::getenv("DEPZ_CONTRACTS_DIR");
  REQUIRE(dir != nullptr);
  std::ifstream f(std::string(dir) + "/recalibration/stored_correction_vectors.json");
  REQUIRE(f.good());
  return json::parse(f);
}

// A rig whose camera holds `controls` (the vector's) and whose web copy holds `web` (null: none).
void hold(Rig &rig, const json &controls, const json &web) {
  {
    std::lock_guard<std::mutex> lock(rig.flash->mu);
    for (auto &[k, v] : rig.flash->values) v = 0;
    for (const auto &[k, v] : controls.items()) rig.flash->values[k] = v.get<int64_t>();
  }
  std::lock_guard<std::mutex> lock(rig.web->mu);
  rig.web->corrections.clear();
  if (web.is_null()) return;
  Value four = Value::object();
  const char *terms[4] = {"pitch", "roll", "yaw", "ty"};
  for (size_t i = 0; i < 4; ++i) four.set(terms[i], Value::real(web[i].get<double>()));
  rig.web->corrections.push_back(cal::web_correction_body(four));
}

}  // namespace

// What the reference's stored_correction / camera_calibration(corrected=True) give
// (make_stored_correction_vectors.py), case by case, on the stand-in camera with the vectors'
// calibration and the rig's store (its flash holds the case's controls, its web the case's copy);
// and the corrected calibration is the one a pipeline on the same camera has in force at start.
TEST_CASE("a camera's stored correction without a pipeline (stored_correction_vectors.json)") {
  const json v = stored_vectors();
  REQUIRE(v["serial"].get<std::string>() == "VRX6L1PSJ4");  // the rig's fake_base
  REQUIRE(v["number"].get<int64_t>() == 1);
  REQUIRE(same_json(v["calibration"], recal_scene::calib_dict(), 0.0));  // the scene's camera
  const double tol = v["tolerance"].get<double>();
  Context c;
  StandIn stand_in(json{{"calibration", v["calibration"]}, {"serial", "VRX6L1PSJ4"}});
  REQUIRE(v["cases"].size() >= 10);
  for (const json &k : v["cases"]) {
    const std::string name = k["name"].get<std::string>();
    CAPTURE(name);
    recal::testing::forget_web_copies();
    Rig rig(true);
    hold(rig, k["controls"], k["web"]);
    depz_camera *cam = stand_in_camera(c.ctx, "VRX6L1PSJ4");
    int32_t stored = -1;
    double terms[4] = {9, 9, 9, 9};
    REQUIRE(depz_camera_stored_correction(cam, &stored, terms) == DEPZ_OK);
    if (k["stored"].is_null()) {
      CHECK(stored == 0);
      for (double t : terms) CHECK(t == 0.0);
    } else {
      CHECK(stored == 1);
      for (size_t i = 0; i < 4; ++i) CHECK(terms[i] == k["stored"][i].get<double>());
    }
    depz_calibration *base = nullptr, *corrected = nullptr;
    REQUIRE(depz_camera_calibration(cam, &base) == DEPZ_OK);
    REQUIRE(depz_camera_corrected_calibration(cam, &corrected) == DEPZ_OK);
    if (k["corrected_calibration"].is_null()) {
      CHECK(corrected == base);  // the base calibration itself
    } else {
      CHECK(corrected != base);
      CHECK(same_json(calibration_json(corrected), k["corrected_calibration"], tol));
      // the calibration a pipeline on the same camera puts in force at start (the restore)
      // (a web copy is put in force by the recalibration thread's one web read, soon after the start)
      Running r(vector_pipeline(c.ctx, DEPZ_RECAL_MANUAL, true, true));
      const json want = calibration_json(corrected);
      json got;
      CHECK(reached([&] {
        depz_calibration *in_force = nullptr;
        if (depz_pipeline_calibration(r.p, &in_force) != DEPZ_OK) return false;
        got = calibration_json(in_force);
        depz_calibration_release(in_force);
        return got == want;  // exact
      }, 30000));
      CHECK(got == want);
    }
    depz_calibration_release(corrected);
    depz_calibration_release(base);
    depz_camera_release(cam);
  }
}

// clear_correction stores "no correction" as reset_correction stores it: the camera's controls
// and the web copy as the reference's vectors say; afterwards none is stored and the corrected
// calibration is the base one.
TEST_CASE("clearing a camera's stored correction without a pipeline (stored_correction_vectors.json)") {
  const json v = stored_vectors();
  const json &clear = v["clear"];
  Context c;
  StandIn stand_in(json{{"calibration", v["calibration"]}, {"serial", "VRX6L1PSJ4"}});
  recal::testing::forget_web_copies();
  Rig rig(true);
  hold(rig, clear["before"], json::array({0.0021, -0.0013, 0.0007, 0.0004}));
  depz_camera *cam = stand_in_camera(c.ctx, "VRX6L1PSJ4");
  int32_t stored = 0;
  double terms[4];
  REQUIRE(depz_camera_stored_correction(cam, &stored, terms) == DEPZ_OK);
  REQUIRE(stored == 1);
  REQUIRE(depz_camera_clear_correction(cam) == DEPZ_OK);
  for (const auto &[control, want] : clear["controls"].items()) {
    CAPTURE(control);
    CHECK(rig.flash->get(control) == std::optional<int64_t>(want.get<int64_t>()));
  }
  CHECK(same_four(web_newest(*rig.web), clear["web"], 0.0));  // waited for: sent when the call returns
  REQUIRE(depz_camera_stored_correction(cam, &stored, terms) == DEPZ_OK);
  CHECK(stored == 0);
  CHECK(clear["stored_after"].is_null());
  depz_calibration *base = nullptr, *corrected = nullptr;
  REQUIRE(depz_camera_calibration(cam, &base) == DEPZ_OK);
  REQUIRE(depz_camera_corrected_calibration(cam, &corrected) == DEPZ_OK);
  CHECK(corrected == base);
  CHECK(clear["corrected_is_base"].get<bool>());
  depz_calibration_release(corrected);
  depz_calibration_release(base);
  // a camera that holds none is cleared all the same
  CHECK(depz_camera_clear_correction(cam) == DEPZ_OK);
  // the camera refuses the write: io_error (camera_refused), the web copy not sent
  rig.flash->refuse = true;
  CHECK(depz_camera_clear_correction(cam) == DEPZ_E_IO_ERROR);
  CHECK(last_details().find("\"camera_refused\"") != std::string::npos);
  rig.flash->refuse = false;
  depz_camera_release(cam);
}

// Without the seams: the stand-in camera's own storage controls ("ptz": true) and its base record,
// as a real camera's (no web copy: the stand-in's never has one). Refusals as the reference's.
TEST_CASE("a stand-in camera's stored correction: read, clear, refusals") {
  const json v = stored_vectors();
  // the correction store on, no calibration site (the stand-in's store never has a web copy anyway)
  depz_config_t ccfg;
  depz_config_init(&ccfg);
  ccfg.correction_store = DEPZ_SWITCH_ON;
  ccfg.calibration_web = ccfg.calibration_cache = ccfg.correction_local_copy = DEPZ_SWITCH_OFF;
  depz_context *ctx = nullptr;
  REQUIRE(depz_context_create(&ccfg, &ctx) == DEPZ_OK);
  int32_t stored = -1;
  double terms[4];
  SUBCASE("ptz and a base record: a pipeline's correction is read back, then cleared") {
    StandIn stand_in(json{{"calibration", v["calibration"]}, {"serial", "VRX6L1PSJ4"}, {"ptz", true},
                          {"base_record", v["base_record"]}});
    depz_camera *cam = stand_in_camera(ctx, "VRX6L1PSJ4");
    REQUIRE(depz_camera_stored_correction(cam, &stored, terms) == DEPZ_OK);
    CHECK(stored == 0);  // never written
    {  // a pipeline on the camera applies a correction and stores it (MANUAL, persist)
      depz_source *s = nullptr;
      REQUIRE(depz_source_create_camera(cam, nullptr, 0, 0, &s) == DEPZ_OK);
      depz_recal_config_t rc;
      depz_recal_config_init(&rc);
      rc.mode = DEPZ_RECAL_MANUAL;
      depz_pipeline_config_t cfg;
      depz_pipeline_config_init(&cfg);
      cfg.recalibration = &rc;
      depz_pipeline *p = nullptr;
      REQUIRE(depz_pipeline_create(s, nullptr, 0, &cfg, &p) == DEPZ_OK);
      depz_source_release(s);
      Running r(p);
      // once the stream runs (its control handle there), the correction goes into the camera
      CHECK(reached([&] {
        return recal::testing::apply_now(p, 0.002, 0, 0, 0) == DEPZ_OK && storage(p) == "camera";
      }, 30000));
    }
    REQUIRE(depz_camera_stored_correction(cam, &stored, terms) == DEPZ_OK);
    CHECK(stored == 1);
    CHECK(terms[0] == doctest::Approx(0.002).epsilon(1e-3));
    REQUIRE(depz_camera_clear_correction(cam) == DEPZ_OK);
    REQUIRE(depz_camera_stored_correction(cam, &stored, terms) == DEPZ_OK);
    CHECK(stored == 0);
    depz_camera_release(cam);
  }
  SUBCASE("a given base calibration without the camera's store: a correction never reaches the camera") {
    StandIn stand_in(json{{"calibration", v["calibration"]}, {"serial", "VRX6L1PSJ4"}, {"ptz", true},
                          {"base_record", v["base_record"]}});
    depz_camera *cam = stand_in_camera(ctx, "VRX6L1PSJ4");
    depz_calibration *base = nullptr;
    REQUIRE(depz_camera_calibration(cam, &base) == DEPZ_OK);
    for (const int32_t has_store : {0, 1}) {
      CAPTURE(has_store);
      depz_source *s = nullptr;
      REQUIRE(depz_source_create_camera(cam, nullptr, 0, 0, &s) == DEPZ_OK);
      REQUIRE(depz_source_set_base_calibration(s, base, has_store) == DEPZ_OK);
      depz_recal_config_t rc;
      depz_recal_config_init(&rc);
      rc.mode = DEPZ_RECAL_MANUAL;
      depz_pipeline_config_t cfg;
      depz_pipeline_config_init(&cfg);
      cfg.recalibration = &rc;
      depz_pipeline *p = nullptr;
      REQUIRE(depz_pipeline_create(s, nullptr, 0, &cfg, &p) == DEPZ_OK);
      depz_source_release(s);
      {
        Running r(p);
        // a frame: the stream runs, its control handle is there
        depz_frame *f = nullptr;
        REQUIRE(depz_pipeline_get(p, 30000, &f) == DEPZ_OK);
        depz_frame_release(f);
        CHECK(reached([&] {
          return recal::testing::apply_now(p, 0.002, 0, 0, 0) == DEPZ_OK &&
                 storage(p) == (has_store ? "camera" : "none");
        }, 30000));
      }
      REQUIRE(depz_camera_stored_correction(cam, &stored, terms) == DEPZ_OK);
      CHECK(stored == has_store);
    }
    depz_calibration_release(base);
    depz_camera_release(cam);
  }
  SUBCASE("its flash holds a correction (\"storage\"): the vectors' one, then cleared") {
    const json *one = nullptr;
    for (const json &k : v["cases"])
      if (k["name"] == "one_stored") one = &k;
    REQUIRE(one != nullptr);
    StandIn stand_in(json{{"calibration", v["calibration"]}, {"serial", "VRX6L1PSJ4"}, {"ptz", true},
                          {"base_record", v["base_record"]}, {"storage", (*one)["controls"]}});
    depz_camera *cam = stand_in_camera(ctx, "VRX6L1PSJ4");
    REQUIRE(depz_camera_stored_correction(cam, &stored, terms) == DEPZ_OK);
    CHECK(stored == 1);
    for (size_t i = 0; i < 4; ++i) CHECK(terms[i] == (*one)["stored"][i].get<double>());
    depz_calibration *corrected = nullptr;
    REQUIRE(depz_camera_corrected_calibration(cam, &corrected) == DEPZ_OK);
    CHECK(same_json(calibration_json(corrected), (*one)["corrected_calibration"], v["tolerance"].get<double>()));
    depz_calibration_release(corrected);
    REQUIRE(depz_camera_clear_correction(cam) == DEPZ_OK);
    REQUIRE(depz_camera_stored_correction(cam, &stored, terms) == DEPZ_OK);
    CHECK(stored == 0);
    depz_camera_release(cam);
  }
  SUBCASE("no base record: nothing stored, nothing to clear (no_store)") {
    StandIn stand_in(json{{"calibration", v["calibration"]}, {"serial", "VRX6L1PSJ4"}, {"ptz", true}});
    depz_camera *cam = stand_in_camera(ctx, "VRX6L1PSJ4");
    REQUIRE(depz_camera_stored_correction(cam, &stored, terms) == DEPZ_OK);
    CHECK(stored == 0);
    CHECK(depz_camera_clear_correction(cam) == DEPZ_E_UNAVAILABLE);
    CHECK(last_details().find("\"no_store\"") != std::string::npos);
    depz_camera_release(cam);
  }
  SUBCASE("no storage controls and no web copy: no_place") {
    StandIn stand_in(json{{"calibration", v["calibration"]}, {"serial", "VRX6L1PSJ4"},
                          {"base_record", v["base_record"]}});
    depz_camera *cam = stand_in_camera(ctx, "VRX6L1PSJ4");
    REQUIRE(depz_camera_stored_correction(cam, &stored, terms) == DEPZ_OK);
    CHECK(stored == 0);
    CHECK(depz_camera_clear_correction(cam) == DEPZ_E_UNAVAILABLE);
    CHECK(last_details().find("\"no_place\"") != std::string::npos);
    depz_camera_release(cam);
  }
  SUBCASE("the camera streams for another program: camera_busy, nothing written") {
    StandIn stand_in(json{{"calibration", v["calibration"]}, {"serial", "VRX6L1PSJ4"}, {"ptz", true},
                          {"base_record", v["base_record"]}, {"failures", {{"busy_opens", 100}}}});
    depz_camera *cam = stand_in_camera(ctx, "VRX6L1PSJ4");
    CHECK(depz_camera_clear_correction(cam) == DEPZ_E_CAMERA_BUSY);
    depz_camera_release(cam);
  }
  SUBCASE("correction_store off: none, and nothing to clear (no_store)") {
    depz_config_t off_cfg = ccfg;
    off_cfg.correction_store = DEPZ_SWITCH_OFF;
    depz_context *off = nullptr;
    REQUIRE(depz_context_create(&off_cfg, &off) == DEPZ_OK);
    const json *one = nullptr;
    for (const json &k : v["cases"])
      if (k["name"] == "one_stored") one = &k;
    REQUIRE(one != nullptr);
    StandIn stand_in(json{{"calibration", v["calibration"]}, {"serial", "VRX6L1PSJ4"}, {"ptz", true},
                          {"base_record", v["base_record"]}, {"storage", (*one)["controls"]},
                          {"clock_domain", "store_off"}});
    depz_camera *cam = stand_in_camera(off, "VRX6L1PSJ4");
    REQUIRE(depz_camera_stored_correction(cam, &stored, terms) == DEPZ_OK);
    CHECK(stored == 0);
    depz_calibration *base = nullptr, *corrected = nullptr;
    REQUIRE(depz_camera_calibration(cam, &base) == DEPZ_OK);
    REQUIRE(depz_camera_corrected_calibration(cam, &corrected) == DEPZ_OK);
    CHECK(corrected == base);
    depz_calibration_release(corrected);
    depz_calibration_release(base);
    CHECK(depz_camera_clear_correction(cam) == DEPZ_E_UNAVAILABLE);
    CHECK(last_details().find("\"no_store\"") != std::string::npos);
    depz_camera_release(cam);
    depz_context_release(off);
  }
  SUBCASE("the camera gone: camera_not_found") {
    depz_camera *cam = nullptr;
    {
      StandIn stand_in(json{{"calibration", v["calibration"]}, {"serial", "VRX6L1PSJ4"}, {"ptz", true},
                            {"base_record", v["base_record"]}});
      cam = stand_in_camera(ctx, "VRX6L1PSJ4");
    }
    CHECK(depz_camera_stored_correction(cam, &stored, terms) == DEPZ_E_CAMERA_NOT_FOUND);
    depz_calibration *corrected = nullptr;
    CHECK(depz_camera_corrected_calibration(cam, &corrected) == DEPZ_E_CAMERA_NOT_FOUND);
    CHECK(corrected == nullptr);
    CHECK(depz_camera_clear_correction(cam) == DEPZ_E_CAMERA_NOT_FOUND);
    depz_camera_release(cam);
  }
  SUBCASE("NULL arguments") {
    CHECK(depz_camera_stored_correction(nullptr, &stored, terms) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(depz_camera_corrected_calibration(nullptr, nullptr) == DEPZ_E_INVALID_ARGUMENT);
    CHECK(depz_camera_clear_correction(nullptr) == DEPZ_E_INVALID_ARGUMENT);
  }
  depz_context_release(ctx);
}
