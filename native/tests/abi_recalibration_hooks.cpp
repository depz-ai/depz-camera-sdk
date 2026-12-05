// SPDX-License-Identifier: Apache-2.0
//
// Online recalibration through the C ABI when something around it fails, as the reference's
// tests/test_recalibration_controller_failures.py runs it: a store that refuses or breaks, a
// stored correction that cannot be read or put in force, a busy pipeline, a measurement that
// crashes. The scene is abi_recalibration's (a program's own live camera); what the reference
// stages with its fakes and monkeypatches (a camera's storage controls, _apply, _KEEP_RETRY_S,
// _measure, _apply_recalibration_patch) is staged here through the closed part's test seams
// (native-private/tests/recal_test_hooks.hpp), which a test build alone has: this program
// links libdepz's code itself. Everything else is depz_* calls. No web: the store has no web
// client (nothing here reaches a site).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "abi_recalibration_scene.hpp"

#include <map>
#include <mutex>
#include <optional>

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

// A camera with its flash, and the seams in force for the test (none after it).
struct Rig {
  std::shared_ptr<Flash> flash = std::make_shared<Flash>();
  std::shared_ptr<recal::testing::Hooks> hooks = std::make_shared<recal::testing::Hooks>();
  std::atomic<int> saves{0};
  std::mutex mu;
  std::vector<double> periods;
  Rig() {
    hooks->store = [f = flash] {
      return std::make_unique<recal::CorrectionStore>(fake_base(), [f] { return f; }, nullptr);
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

// test_a_restore_deferred_by_a_busy_pipeline_is_tried_again: mode "off" at start, the stored
// correction waits; switched on while the pipeline cannot take a patch, it is put in force
// at a later round, not lost.
TEST_CASE("a restore deferred by a busy pipeline is tried again") {
  Context c;
  Rig rig;
  rig.preload();
  Running r(pipeline(c.ctx, DEPZ_RECAL_OFF));
  CHECK(status(r.p).correction_pitch == 0.0);
  rig.hooks->defer_patches = 1;
  set_mode(r.p, DEPZ_RECAL_MANUAL);
  CHECK(reached([&] { return status(r.p).correction_pitch != 0.0; }, 60000));
  CHECK(rig.hooks->defer_patches == 0);  // the first one was deferred
  CHECK(status(r.p).correction_pitch == doctest::Approx(STORED_PITCH).epsilon(0.03));
  REQUIRE(rig.stored());
  CHECK(rig.stored()->pitch == doctest::Approx(STORED_PITCH).epsilon(0.03));
}

// test_a_trigger_that_cannot_start_from_the_stored_correction_is_refused: mode "off", a
// trigger first brings the stored correction into force; the pipeline cannot take it: BUSY.
TEST_CASE("a trigger that cannot start from the stored correction is refused") {
  Context c;
  Rig rig;
  rig.preload();
  Running r(pipeline(c.ctx, DEPZ_RECAL_OFF));
  rig.hooks->defer_patches = 1000000;
  int32_t applied = 7;
  CHECK(depz_recal_trigger(r.p, 60000, &applied) == DEPZ_E_BUSY);
  CHECK(status(r.p).correction_pitch == 0.0);
  REQUIRE(rig.stored());
  CHECK(rig.stored()->pitch == doctest::Approx(STORED_PITCH).epsilon(0.03));
  rig.hooks->defer_patches = 0;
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
}
