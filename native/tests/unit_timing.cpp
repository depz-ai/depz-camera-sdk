// SPDX-License-Identifier: Apache-2.0
//
// Unit tests of the open timing code where the contract vectors do not reach:
// Python's integer arithmetic (pynum.hpp), the families' model, and the frame
// timer without a family model (contracts/camera-timing/FORMAT.md section 6:
// timed by arrival).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cmath>
#include <cstdlib>
#include <stdexcept>
#include <tuple>

#include "common/pynum.hpp"
#include "timing/clock_sync.hpp"
#include "timing/exposure_model.hpp"
#include "timing/frame_timer.hpp"

using namespace depz;

TEST_CASE("floor division and modulo follow Python") {
  CHECK(py::floordiv(int64_t{-7}, int64_t{2}) == -4);
  CHECK(py::floordiv(int64_t{7}, int64_t{-2}) == -4);
  CHECK(py::mod(int64_t{-7}, int64_t{2}) == 1);
  CHECK(py::mod(int64_t{7}, int64_t{-2}) == -1);
  CHECK(py::mod(-1, int64_t{1} << 32) == (int64_t{1} << 32) - 1);
}

TEST_CASE("true division is correctly rounded beyond 2^53") {
  // (2^60 + 1) / 3: Python gives 3.843071682022823e+17
  const py::i128 n = (static_cast<py::i128>(1) << 60) + 1;
  CHECK(py::true_div(n, 3) == 384307168202282325.0);
  CHECK(py::true_div(1, 3) == 1.0 / 3.0);
  CHECK(py::true_div(-7, 2) == -3.5);
  // 2^54 + 2 is a tie between 2^54 and 2^54 + 4: halves to even, 2^54
  CHECK(py::true_div((static_cast<py::i128>(1) << 55) + 4, 2) == 18014398509481984.0);
  // 2^53 + 1 is not a double: halves to even, 2^53
  CHECK(py::true_div((static_cast<py::i128>(1) << 53) + 1, 1) == 9007199254740992.0);
  CHECK(py::true_div((static_cast<py::i128>(1) << 53) + 3, 1) == 9007199254740996.0);
}

TEST_CASE("round halves to even, round(x, n) as Python") {
  CHECK(py::round_int(2.5) == 2);
  CHECK(py::round_int(3.5) == 4);
  CHECK(py::round_int(-2.5) == -2);
  CHECK(py::round_digits(2.675, 2) == 2.67);  // 2.675 is 2.67499999... as a double
  CHECK(py::round_digits(0.0005, 3) == 0.001);
}

TEST_CASE("the families' model: the FourCC in any case, none for another format or family") {
  CHECK(timing::timing_model("odin", "mjpg", 1080, false).has_value());
  CHECK_FALSE(timing::timing_model("odin", "H264", 1080, false).has_value());
  CHECK_FALSE(timing::timing_model("no_such_family", "MJPG", 1080, false).has_value());
}

TEST_CASE("a family without a model: frames timed by their arrival") {
  timing::FrameTimer t("no_such_family", "MJPG", 720, true, 33'333'333, timing::Platform::linux, "linux_monotonic");
  CHECK_FALSE(t.model().has_value());
  const timing::FallbackData &fb = timing::fallback(timing::Platform::linux);
  const auto a = t.frame(0, 1'000'000'000'000, nullptr, 5);
  CHECK(a.time_source == "arrival");
  CHECK(a.exposure_end_ns == 1'000'000'000'000 + fb.last_row_offset_ns);
  CHECK(a.timestamp_uncertainty_ns == fb.uncertainty_ns);
  CHECK(a.exposure_ns == 16'666'666);  // half the nominal period (halves to even)
  CHECK(a.exposure_uncertainty_ns == 16'666'666);
  CHECK(a.exposure_start_ns == a.exposure_end_ns - a.exposure_ns);
  CHECK(a.utc_offset_ns == 5);
  // the next frame, 40 ms later: arrivals measure no period - the exposure is still
  // half the nominal period, and period_ns() is the nominal one
  const auto b = t.frame(1, 1'000'040'000'000);
  CHECK(b.exposure_ns == 16'666'666);
  CHECK(b.exposure_uncertainty_ns == 16'666'666);
  CHECK(t.period_ns() == 33'333'333);
  CHECK_FALSE(t.clock_period_ns().has_value());
  // a frame lost
  t.frame(3, 1'000'120'000'000);
  CHECK(t.frames_lost() == 1);
  t.reset();
  CHECK(t.frames_lost() == 0);
}

TEST_CASE("controls in force from the frame + the latency") {
  timing::FrameTimer t("no_such_family", "MJPG", 720, false, std::nullopt, timing::Platform::linux, "x");
  t.note_control("auto_exposure", 1.0, 0);  // manual
  CHECK(t.auto_exposure() == false);
  t.note_control("auto_exposure", 3.0, 10);
  CHECK(t.auto_exposure() == true);
  t.note_control("gain", 5.0, 0);  // not a timing control: ignored
  const auto f = t.frame(0, 1'000);
  CHECK(f.exposure_ns == 0);  // no period known: unknown and 0
}

TEST_CASE("the clock sync maps the camera clock to the host's") {
  timing::ClockSync s = timing::new_clock_sync(1'000'000);  // 1 MHz
  CHECK_FALSE(s.synced());
  for (int i = 0; i < 50; i++) s.add(1000 + i * 40'000, 5'000'000'000 + int64_t{i} * 40'000'000);
  REQUIRE(s.synced());
  const auto h = s.to_host_ns(1000 + 25 * 40'000);
  REQUIRE(h.has_value());
  CHECK(std::llabs(*h - (5'000'000'000 + 25 * 40'000'000)) <= 2);
  CHECK(s.ticks_to_ns(1'000'000) == 1'000'000'000);
}

// ── branches the coverage run found untested (t/coverage-risky; the reference's tests:
// test_frame_timing.py) ─────────────────────────────────────────────────────

TEST_CASE("the clock sync starts over when the host time goes back or a sample is early") {
  timing::ClockSync s = timing::new_clock_sync(1'000'000);  // 1 MHz; 40 ms frames, 60 = 2.4 s
  for (int i = 0; i < 60; i++) s.add(1000 + i * 40'000, 5'000'000'000 + int64_t{i} * 40'000'000);
  REQUIRE(s.buckets() > 1);
  CHECK(s.restarts == 0);
  // the host clock went back (another stream on the same timer): a fresh origin
  s.add(1000 + 60 * 40'000, 4'000'000'000);
  CHECK(s.restarts == 1);
  CHECK(s.buckets() == 1);
  CHECK(*s.to_host_ns(1000 + 60 * 40'000) == 4'000'000'000);
  // a sample 100 ms earlier than the line (> max_jump_ns 50 ms): the camera clock jumped
  for (int i = 61; i < 120; i++) s.add(1000 + i * 40'000, 4'000'000'000 + int64_t{i - 60} * 40'000'000);
  REQUIRE(s.buckets() > 1);
  CHECK(s.restarts == 1);
  s.add(1000 + 120 * 40'000 + 100'000, 4'000'000'000 + int64_t{60} * 40'000'000);
  CHECK(s.restarts == 2);
  CHECK(s.buckets() == 1);
  CHECK(*s.to_host_ns(1000 + 120 * 40'000 + 100'000) == 4'000'000'000 + int64_t{60} * 40'000'000);
}

TEST_CASE("a clock sync needs a rate and says nothing before its first sample") {
  CHECK_THROWS_AS(timing::ClockSync(0), std::invalid_argument);
  timing::ClockSync s(15'000'000);
  CHECK_FALSE(s.to_host_ns(123).has_value());
}

TEST_CASE("a Varius in YUYV is timed by the EOF: the readout ends at the EOF + its offset") {
  const int64_t p = 50'000'000;
  timing::FrameTimer t("varius", "YUYV", 360, true, p, timing::Platform::linux, "linux_monotonic");
  REQUIRE(t.model().has_value());
  const timing::TimingModel m = *t.model();
  REQUIRE(m.ref == timing::RefEvent::eof);
  const double span = (m.rows - 1) * m.row_time_ns;
  for (int64_t n = 1; n < 12; n++) {
    const int64_t cam_ns = 5'000'000 + n * p;
    const auto ticks = static_cast<uint32_t>((cam_ns * m.clock_hz / 1'000'000'000) % (int64_t{1} << 32));
    const int64_t host = 1'000'000'000'000 + cam_ns;
    timing::UvcFrameTime d;
    d.sequence = n;
    d.buffer_ns = host;
    d.headers = 1;
    d.complete = true;
    d.pts = ticks;
    d.eof_stc = ticks;
    d.sync_stc = ticks;
    d.sync_host_ns = host;
    const auto f = t.frame(n, host + 3'000'000, &d);
    CHECK(f.time_source == "device_clock");
    CHECK(std::llabs(f.exposure_end_ns - (host - timing::kUvcMeta.completion_delay_ns + m.offset_ns)) < 2'000);
    CHECK(f.exposure_end_ns - f.exposure_start_ns - f.exposure_ns == py::round_int(span));
  }
  CHECK(t.period_ns() == p);
  timing::UvcFrameTime cut;  // an incomplete frame's EOF is no EOF
  cut.sequence = 12;
  cut.eof_stc = 123;
  CHECK(t.frame(12, 1'000'000'000'000 + 5'000'000 + 12 * p + 3'000'000, &cut).time_source == "arrival");
}

TEST_CASE("a control read back every frame keeps the history of its changes") {
  timing::FrameTimer t("odin", "MJPG", 1080, false, 34'073'200, timing::Platform::linux, "linux_monotonic");
  t.note_control("auto_exposure", 1.0, 0);
  t.note_control("exposure", 50.0, 0);
  t.note_control("exposure", 200.0, 10);  // in force from frame 13
  for (int64_t f = 11; f < 60; f++) t.note_control("exposure", 200.0, f);
  int64_t e12 = 0, e13 = 0;
  for (int64_t n = 1; n < 16; n++) {
    const auto f = t.frame(n, 1'000'000'000 + n * 34'073'200);
    if (n == 12) e12 = f.exposure_ns;
    if (n == 13) e13 = f.exposure_ns;
  }
  CHECK(e12 == 5'000'000);
  CHECK(e13 == 20'000'000);
}

TEST_CASE("only the last 256 frame records are used, and cleared records none") {
  timing::FrameTimer t("odin", "MJPG", 1080, false, 34'073'200, timing::Platform::linux, "linux_monotonic");
  REQUIRE(t.record_config().has_value());
  t.note_control("auto_exposure", 3.0, 0);
  for (int64_t k = 0; k < 300; k++)
    t.note_frame_record(k, 1'000'000 + 1000 * k, 500, timing::CameraFrameRecord{k, k, 0, 0});
  t.frame(10, 1'000'000'000'000);
  CHECK_FALSE(t.last_frame_record().has_value());  // frame 10's record was dropped
  const auto got = t.frame(299, 1'000'000'000'000 + int64_t{289} * 34'073'200);
  CHECK(got.exposure_ns == 1'000'000 + 1000 * 299);
  CHECK(got.exposure_uncertainty_ns == 500);
  REQUIRE(t.last_frame_record().has_value());
  CHECK(t.last_frame_record()->frame == 299);
  t.clear_frame_records();
  t.frame(300, 1'000'000'000'000 + int64_t{290} * 34'073'200);
  CHECK_FALSE(t.last_frame_record().has_value());
}

// ── the Varius' manual exposure beyond the levels, the mode latencies, shortening a stretched
// frame (LED stand round 2; the reference's tests: test_varius_anti_banding.py) ─────────────

TEST_CASE("a Varius value below the first level, inside them, above the last") {
  const auto m = timing::timing_model("varius", "MJPG", 720, true);
  REQUIRE(m.has_value());
  const auto *ab = timing::anti_banding_of(&*m, timing::Platform::linux, true, 33'333'333);
  REQUIRE(ab != nullptr);
  const auto below = timing::anti_banding_exposure(ab, 100.0, 1);
  REQUIRE(below.has_value());
  CHECK(below->kind == timing::SnapKind::below);
  CHECK(below->e - below->u <= 0);
  CHECK(below->e + below->u == 5'000'000);
  // a measured plateau below the first level at 50 Hz (LED round 3): a level of its own
  const auto plateau = timing::anti_banding_exposure(ab, 1.0, 1);
  REQUIRE(plateau.has_value());
  CHECK(plateau->kind == timing::SnapKind::level);
  CHECK(plateau->e == 100'000);
  CHECK(plateau->u == 100'000);
  const auto plateau60 = timing::anti_banding_exposure(ab, 1.0, 2);  // 60 Hz: none measured
  REQUIRE(plateau60.has_value());
  CHECK(plateau60->kind == timing::SnapKind::below);
  const auto level = timing::anti_banding_exposure(ab, 2503.0, 2);
  REQUIRE(level.has_value());
  CHECK(level->kind == timing::SnapKind::level);
  CHECK(level->e == 33'333'332);
  CHECK(timing::stretches_frame(&*m, level));
  const auto above = timing::anti_banding_exposure(ab, 2504.0, 1);
  REQUIRE(above.has_value());
  CHECK(above->kind == timing::SnapKind::above);
  CHECK(timing::stretches_frame(&*m, above));
  CHECK_FALSE(timing::stretches_frame(&*m, timing::anti_banding_exposure(ab, 1251.0, 1)));
  CHECK_FALSE(timing::anti_banding_exposure(ab, 313.0, std::nullopt).has_value());
  // above: the period rule from the frame it stretched; auto: never the read-back
  const auto [e, u] = timing::exposure_estimate(&*m, false, 6000.0, 50'128'000, 33'333'333, above);
  CHECK(e == 50'128'000 - 290'000);
  CHECK(u == 150'000);
  CHECK(level->u == 150'000);  // a level's measured uncertainty
  const auto [ea, ua] = timing::exposure_estimate(&*m, true, 2496.0, std::nullopt, 33'333'333);
  CHECK(ea == 16'600'000);
  CHECK(ua == 16'600'000);
}

TEST_CASE("each measured mode has its latency, the others the family's") {
  const auto lat = [](const char *fourcc, int32_t h, bool stereo, int64_t p) {
    return timing::FrameTimer("varius", fourcc, h, stereo, p, timing::Platform::linux, "linux_monotonic")
        .latency_frames();
  };
  CHECK(lat("MJPG", 720, true, 33'333'333) == 4);
  CHECK(lat("MJPG", 360, true, 66'666'667) == 4);
  CHECK(lat("YUYV", 360, true, 40'000'000) == 4);
  CHECK(lat("YUYV", 720, false, 100'000'000) == 2);
  CHECK(lat("MJPG", 720, true, 100'000'000) == 2);
  CHECK(lat("YUYV", 720, false, 200'000'000) == 3);
  CHECK(lat("MJPG", 720, true, 16'666'667) == 3);
}

TEST_CASE("a shorter exposure after one that stretched the frame is in force two frames earlier") {
  for (const auto &[old_v, new_v, want] : {std::tuple{1252.0, 255.0, 12}, std::tuple{6000.0, 626.0, 12},
                                           std::tuple{1251.0, 255.0, 14}}) {
    timing::FrameTimer t("varius", "MJPG", 720, true, 33'333'333, timing::Platform::linux, "linux_monotonic");
    t.note_control("auto_exposure", 1.0, 0);
    t.note_control("power_line_frequency", 1.0, 0);
    t.note_control("exposure", old_v, 0, true);
    t.note_control("exposure", new_v, 10, true);
    const auto before = t.frame(want - 1, 1'000'000'000'000).exposure_ns;
    const auto after = t.frame(want, 1'000'000'000'000 + 33'333'333).exposure_ns;
    CHECK(before != after);
  }
}

TEST_CASE("a slower Varius mode reads out slower: row time, offset, next_pts scale with the period") {
  const auto m30 = timing::timing_model("varius", "MJPG", 720, true, 33'333'333);
  const auto m15 = timing::timing_model("varius", "MJPG", 720, true, 66'666'667);
  const auto m10 = timing::timing_model("varius", "YUYV", 720, true, 100'000'000);
  REQUIRE((m30 && m15 && m10));
  CHECK(m15->row_time_ns == doctest::Approx(2 * m30->row_time_ns).epsilon(1e-6));  // LED: x2.01
  CHECK(m10->row_time_ns == doctest::Approx(3 * m30->row_time_ns).epsilon(1e-6));  // LED: x3.05
  CHECK(m15->offset_ns == -663'520);
  CHECK(m15->offset_uncertainty_ns == 600'000);
  CHECK(m30->next_offset_ns == -520'000);
  CHECK(std::llabs(*m15->next_offset_ns + 870'000) < 150'000);  // LED: -0.84..-0.90 ms
  const auto minima = timing::timing_model("minima", "MJPG", 720, true, 66'666'667);
  REQUIRE(minima);
  CHECK(minima->row_time_ns == 41'510.0);  // not measured: no scaling
  timing::FrameTimer t("varius", "MJPG", 720, true, 100'000'000, timing::Platform::linux, "linux_monotonic");
  REQUIRE(t.model());
  CHECK(t.model()->row_time_ns == doctest::Approx(3 * 41'470.0));
}
