// SPDX-License-Identifier: Apache-2.0
//
// Unit tests of the open timing code where the contract vectors do not reach:
// Python's integer arithmetic (pynum.hpp), the families' model, and the frame
// timer without a family model (contracts/camera-timing/FORMAT.md section 6:
// timed by arrival).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <utility>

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

TEST_CASE("controls: the automatic exposure as written; a family without a model has no exposure times") {
  timing::FrameTimer t("no_such_family", "MJPG", 720, false, std::nullopt, timing::Platform::linux, "x");
  t.note_control("auto_exposure", 1.0, 0);  // manual
  CHECK(t.auto_exposure() == false);
  t.note_control("auto_exposure", 3.0, 10);
  CHECK(t.auto_exposure() == true);
  t.note_control("gain", 5.0, 0);  // not a timing control: ignored
  const auto f = t.frame(0, 1'000);
  CHECK(f.exposure_ns == 0);  // no period known: unknown and 0
}

TEST_CASE("a write the camera refused is taken back") {
  const auto gain_after = [](bool refused) {
    timing::FrameTimer t("varius", "MJPG", 720, true, 33'333'333, timing::Platform::linux, "linux_monotonic");
    t.note_control("auto_exposure", 1.0, 0, true);
    t.note_control("power_line_frequency", 1.0, 0, true);
    t.note_control("exposure", 313.0, 0, true);
    t.note_control("gain", 0.0, 0, true);
    const auto gain = t.note_write("gain", 31.0, 10, std::nullopt);
    const auto automatic = t.note_write("auto_exposure", 3.0, 10, std::nullopt);
    CHECK(t.auto_exposure() == true);
    automatic();
    CHECK(t.auto_exposure() == false);
    if (refused) gain();
    for (int64_t f = 0; f < 40; f++) t.frame(f, 1'000'000'000'000 + f * 33'333'333);
    const auto setting = t.last_setting();
    REQUIRE(setting.has_value());
    return setting->second;
  };
  CHECK(gain_after(false) == 31.0);
  CHECK(gain_after(true) == 0.0);
}

TEST_CASE("a write refused late takes back itself only: what was written meanwhile stays") {
  for (const char *slow : {"brightness", "power_line_frequency", "gain"}) {
    CAPTURE(std::string(slow));
    timing::FrameTimer t("varius", "MJPG", 720, true, 33'333'333, timing::Platform::linux, "linux_monotonic");
    t.note_control("auto_exposure", 1.0, 0, true);
    t.note_control("power_line_frequency", 1.0, 0, true);
    t.note_control("exposure", 313.0, 0, true);
    t.note_control("gain", 0.0, 0, true);
    const auto back = t.note_write(slow, 2.0, 10, std::nullopt);
    const auto exposure = t.note_write("exposure", 156.0, 14, std::nullopt);
    (void)exposure;
    if (std::string(slow) != "gain") t.note_write("gain", 31.0, 14, std::nullopt);
    back();
    for (int64_t f = 0; f < 40; f++) t.frame(f, 1'000'000'000'000 + f * 33'333'333);
    const auto setting = t.last_setting();
    REQUIRE(setting.has_value());
    CHECK(setting->second == (std::string(slow) == "gain" ? 0.0 : 31.0));
    CHECK(setting->first < 6'000'000);
  }
}

TEST_CASE("a refused write of a stream before this one changes nothing") {
  timing::FrameTimer t("varius", "MJPG", 720, true, 33'333'333, timing::Platform::linux, "linux_monotonic");
  t.note_control("auto_exposure", 3.0, 0, true);
  const auto back = t.note_write("auto_exposure", 1.0, 900, std::nullopt);
  t.reset();
  t.note_control("auto_exposure", 3.0, 0);
  back();
  CHECK(t.auto_exposure() == true);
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

TEST_CASE("Windows sends the nearest exposure value") {
  // read from the USB requests of Windows 11's UVC driver, -13 to 3 log2 seconds
  const double sent[] = {1, 2, 5, 10, 20, 39, 78, 156, 312, 625, 1250, 2500, 5000, 10000, 20000, 40000, 80000};
  for (int v = -13; v < 4; v++) CHECK(timing::uvc_exposure_value(v, timing::Platform::win32) == sent[v + 13]);
}

TEST_CASE("a value the exposure control cannot mean is not known") {
  const double nan = std::nan(""), inf = std::numeric_limits<double>::infinity();
  for (double v : {-15.0, -5000.0, 18.0, 2496.0, 1e12, nan, inf, -inf})
    CHECK_FALSE(timing::uvc_exposure_value(v, timing::Platform::win32).has_value());
  for (double v : {0.0, -1.0, 2147483648.0, nan, inf, -inf})
    CHECK_FALSE(timing::uvc_exposure_value(v, timing::Platform::linux).has_value());
  // a refused write of one leaves the timing as it was; one the camera took is not known
  for (bool refused : {true, false}) {
    timing::FrameTimer t("varius", "MJPG", 720, true, 33'333'333, timing::Platform::win32, "windows_qpc");
    t.note_control("auto_exposure", 1.0, 0, true);
    t.note_control("power_line_frequency", 1.0, 0, true);
    t.note_control("exposure", -6.0, 0, true);
    t.note_control("gain", 3.0, 0, true);
    const int64_t before = t.frame(9, 1'000'300'000'000).exposure_ns;
    const auto back = t.note_write("exposure", 2496.0, 10, std::nullopt);
    if (refused) back();
    const int64_t after = t.frame(30, 1'001'000'000'000).exposure_ns;
    CHECK((after == before) == refused);
    CHECK(t.last_setting().has_value() == refused);
  }
}

TEST_CASE("a control read back every frame keeps the history of its changes") {
  timing::FrameTimer t("odin", "MJPG", 1080, false, 34'073'200, timing::Platform::linux, "linux_monotonic");
  t.note_control("auto_exposure", 1.0, 0);
  t.note_control("exposure", 50.0, 0);
  t.note_control("exposure", 200.0, 10);  // in force from frame 14 (the Odin's 4 frames)
  for (int64_t f = 11; f < 60; f++) t.note_control("exposure", 200.0, f);
  int64_t e13 = 0, e14 = 0;
  for (int64_t n = 1; n < 16; n++) {
    const auto f = t.frame(n, 1'000'000'000 + n * 34'073'200);
    if (n == 13) e13 = f.exposure_ns;
    if (n == 14) e14 = f.exposure_ns;
  }
  CHECK(e13 == 5'000'000);
  CHECK(e14 == 20'000'000);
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

// ── the Varius' exposure by the firmware's arithmetic, the write latencies (measured with a light;
// the reference's tests: test_varius_anti_banding.py) ─────────────

TEST_CASE("a Varius' manual exposure is the firmware's rows, in every mode") {
  const auto exposure = [](int64_t p, double value, int64_t filter) {
    const auto m = timing::timing_model("varius", "MJPG", 720, true, p);
    REQUIRE(m.has_value());
    const auto got = timing::anti_banding_exposure(&*m, timing::anti_banding_of(&*m, p), value, filter);
    REQUIRE(got.has_value());
    return got->first;
  };
  // (not `near`: windows.h defines near and far as empty macros)
  const auto is_near = [](int64_t got, double ms) { return std::abs(static_cast<double>(got) / 1e6 - ms) < 0.004; };
  CHECK(is_near(exposure(33'333'333, 31.0, 1), 0.623));
  CHECK(is_near(exposure(33'333'333, 128.0, 1), 4.987));
  CHECK(is_near(exposure(33'333'333, 2504.0, 1), 49.867));
  CHECK(is_near(exposure(33'333'333, 256.0, 2), 8.311));
  CHECK(is_near(exposure(100'000'000, 256.0, 2), 8.228));
  CHECK(is_near(exposure(33'333'333, 256.0, 1), 9.973));  // 240 rows, a Varius V's too from firmware 5 on
  const auto m = timing::timing_model("varius", "MJPG", 720, true, 33'333'333);
  CHECK_FALSE(timing::anti_banding_exposure(&*m, timing::anti_banding_of(&*m, 33'333'333), 313.0, std::nullopt));
  // auto: never the read-back; a frame of 33.535 ms (60 Hz) says its exposure
  const auto [ea, ua] = timing::exposure_estimate(&*m, true, 2496.0, std::nullopt, 33'333'333);
  CHECK(ea == 16'518'334);
  CHECK(ua == 16'518'334);
  const auto [e, u] = timing::exposure_estimate(&*m, true, 1248.0, 33'535'300, 33'333'333);
  CHECK(is_near(e, 33.244));
  CHECK(u == 30'000);
}

TEST_CASE("a Minima's and a Clarity's manual exposure is the firmware's rows, not a value x unit") {
  const auto exposure = [](const char *family, int32_t h, int64_t p, double value) {
    timing::FrameTimer t(family, "MJPG", h, true, p, timing::Platform::linux, "linux_monotonic");
    t.note_control("auto_exposure", 1.0, 0);
    t.note_control("power_line_frequency", 1.0, 0);
    t.note_control("exposure", value, 0, true);
    return t.frame(1, 1'000'000'000'000).exposure_ns;
  };
  CHECK(std::llabs(exposure("minima", 720, 33'333'333, 312.0) - 9'973'333) < 5'000);
  CHECK(std::llabs(exposure("clarity", 1080, 33'333'333, 312.0) - 9'985'167) < 5'000);
  // longer than the mode's frame: the camera stretches the frame, the exposure is not cut
  CHECK(std::llabs(exposure("clarity", 1080, 33'333'333, 1252.0) - 39'940'667) < 10'000);
  CHECK(std::llabs(exposure("minima", 720, 33'333'333, 8.0) - 16'518'334) <= 1);  // ignored by the firmware: unknown
}

TEST_CASE("a write's latency: whether it fits the blanking of the running frame") {
  const auto lat = [](const char *fourcc, int32_t h, bool stereo, int64_t p) {
    return timing::FrameTimer("varius", fourcc, h, stereo, p, timing::Platform::linux, "linux_monotonic")
        .latency_frames();
  };
  CHECK(lat("MJPG", 720, true, 33'333'333) == 4);
  CHECK(lat("MJPG", 360, true, 66'666'667) == 4);
  CHECK(lat("YUYV", 360, true, 40'000'000) == 4);
  CHECK(lat("MJPG", 720, true, 100'000'000) == 2);
  CHECK(lat("MJPG", 720, false, 33'333'333) == 3);
  CHECK(lat("MJPG", 720, false, 66'666'667) == 2);
  CHECK(lat("MJPG", 720, false, 100'000'000) == 2);
  CHECK(lat("YUYV", 720, false, 100'000'000) == 2);
}

TEST_CASE("leaving a stretched frame: two frames earlier when its blanking is long enough") {
  for (const auto &[filter, old_v, new_v, want] :
       {std::tuple{1.0, 1252.0, 255.0, 12}, std::tuple{2.0, 2504.0, 256.0, 12}, std::tuple{2.0, 1252.0, 256.0, 14},
        std::tuple{1.0, 1251.0, 255.0, 14}}) {
    timing::FrameTimer t("varius", "MJPG", 720, true, 33'333'333, timing::Platform::linux, "linux_monotonic");
    t.note_control("auto_exposure", 1.0, 0);
    t.note_control("power_line_frequency", filter, 0);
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
  CHECK(m15->row_time_ns == doctest::Approx(2 * m30->row_time_ns).epsilon(1e-3));  // LED: x2.01
  CHECK(m10->row_time_ns == doctest::Approx(3 * m30->row_time_ns).epsilon(1e-3));  // LED: x3.05
  CHECK(m15->offset_ns == -665'011);
  CHECK(m15->offset_uncertainty_ns == 600'104);
  CHECK(m30->next_offset_ns == -520'000);
  CHECK(std::llabs(*m15->next_offset_ns + 870'000) < 150'000);  // LED: -0.84..-0.90 ms
  const auto minima = timing::timing_model("minima", "MJPG", 720, true, 66'666'667);
  REQUIRE(minima);
  CHECK(minima->row_time_ns == doctest::Approx(2 * 41'555.6).epsilon(1e-3));  // 2993 clocks of 36 MHz
  const auto clarity = timing::timing_model("clarity", "YUYV", 1080, true, 400'000'000);
  REQUIRE(clarity);
  CHECK(clarity->row_time_ns == doctest::Approx(360'666.7).epsilon(1e-3));  // 3246 clocks of 9 MHz
  timing::FrameTimer t("varius", "MJPG", 720, true, 100'000'000, timing::Platform::linux, "linux_monotonic");
  REQUIRE(t.model());
  CHECK(t.model()->row_time_ns == doctest::Approx(3 * 41'556.0).epsilon(1e-3));
}

// ── the clock of a real stream (the reference's tests: test_frame_timing.py; 48 MHz, a u32 that wraps every 89.5 s) ──

namespace {
constexpr int64_t kHz48 = 48'000'000, kP30 = 33'333'333;
int64_t ticks_at(int64_t ns, int64_t hz = kHz48) {
  // (whole seconds apart: ns * hz passes 63 bits after some minutes)
  return py::mod(py::floordiv(ns, int64_t{1'000'000'000}) * hz +
                     py::mod(ns, int64_t{1'000'000'000}) * hz / 1'000'000'000,
                 int64_t{1} << 32);
}
int64_t lateness(int64_t i) { return i * 7919 % 13 * 3'000; }  // of a sample, bus and interrupt: 0..36 us
}  // namespace

TEST_CASE("the clock sync through what happens to a camera: a late frame, a reset, a pause of many wraps") {
  struct Case {
    const char *what;
    int64_t late_ns;      // added to one sample at frame 600
    int64_t clock_jump;   // of the camera's clock from frame 600 on (kBack: it starts at 0 again)
    int64_t pause_ns;     // nothing comes for so long before frame 600
    double host_ppm;
    int64_t restarts;
  };
  constexpr int64_t kBack = -1;
  const Case cases[] = {
      {"one frame 60 ms late: dropped", 60'000'000, 0, 0, 0, 0},
      {"the camera's clock starts at 0 again", 0, kBack, 0, 0, 1},
      {"the camera's clock jumps 5 s forward", 0, 5'000'000'000, 0, 0, 1},
      {"200 s without a frame, more than two wraps", 0, 0, 200'000'000'000, 6, 0},
  };
  for (const Case &c : cases) {
    CAPTURE(std::string(c.what));
    timing::ClockSync s = timing::new_clock_sync(kHz48);
    int64_t dropped = 0, off = 0, uncertain = 0;
    for (int64_t i = 0; i < 1200; i++) {
      const int64_t t = i * kP30 + (i >= 600 ? c.pause_ns : 0);
      const int64_t device = i < 600 ? t : c.clock_jump == kBack ? t - 600 * kP30 : t + c.clock_jump;
      const int64_t host = 1'000'000'000'000 + t + std::llround(static_cast<double>(t) * c.host_ppm * 1e-6);
      s.add(ticks_at(device), host + lateness(i) + (i == 600 ? c.late_ns : 0));
      dropped += s.dropped ? 1 : 0;
      if (s.dropped) continue;
      const int64_t error = std::llabs(s.to_host_ns(ticks_at(device)).value() - host);
      if (error > s.uncertainty_ns()) uncertain++;     // never surer than it is
      if ((i > 200 && i < 600) || i >= 750) off = std::max(off, error);  // settled again after 5 s
    }
    CHECK(s.restarts == c.restarts);
    CHECK((dropped > 0) == (c.late_ns > 0 || c.clock_jump == kBack));  // back: late until it is sure
    CHECK(dropped < 30);
    CHECK(uncertain == 0);
    CHECK(off < 20'000);
    CHECK(std::fabs(s.drift_ppm() - c.host_ppm) < 0.5);
  }
}

TEST_CASE("a camera time is put on the turn nearest the last sample: right for half a wrap, then a turn off") {
  timing::ClockSync s = timing::new_clock_sync(kHz48);
  constexpr int64_t kWrap = (int64_t{1} << 32) * 1'000'000'000 / kHz48, kHost = 1'000'000'000'000;
  constexpr int64_t kLast = 2999 * kP30;  // 100 s: the counter wrapped once
  for (int64_t i = 0; i < 3000; i++) s.add(ticks_at(i * kP30), kHost + i * kP30 + lateness(i));
  CHECK(s.restarts == 0);
  const int64_t before_the_wrap = kWrap - 2'000'000'000, old = kLast - 60'000'000'000;
  CHECK(std::llabs(*s.to_host_ns(ticks_at(before_the_wrap)) - (kHost + before_the_wrap)) < 20'000);
  CHECK(std::llabs(*s.to_host_ns(ticks_at(old)) - (kHost + old + kWrap)) < 20'000);  // (a u32 cannot tell)
}

namespace {
// Frame n of an Odin, its PTS and EOF at n periods of its 15 MHz clock.
timing::UvcFrameTime odin_frame(int64_t n, int64_t host_ns, int64_t period, int64_t tick0 = 0) {
  const auto ticks = static_cast<uint32_t>(py::mod(n * period * 15 / 1000 + tick0, int64_t{1} << 32));
  timing::UvcFrameTime f;
  f.sequence = n;
  f.buffer_ns = host_ns;
  f.headers = 1;
  f.complete = true;
  f.pts = ticks;
  f.eof_stc = ticks;
  f.sync_stc = ticks;
  f.sync_host_ns = host_ns;
  return f;
}
}  // namespace

TEST_CASE("a timer's reset starts the stream over: clock, period, numbers and losses") {
  constexpr int64_t p = 34'073'200, kHost = 1'000'000'000'000;
  timing::FrameTimer t("odin", "MJPG", 1080, false, kP30, timing::Platform::linux, "linux_monotonic");
  for (int64_t n = 1; n <= 50; n++) {
    const auto f = odin_frame(n, kHost + n * p, p);
    t.frame(n, f.buffer_ns + 3'000'000, &f);
  }
  CHECK(t.frames_lost() == 0);
  CHECK(t.period_ns() == p);  // measured
  t.reset();
  CHECK(t.period_ns() == kP30);
  CHECK_FALSE(t.clock_period_ns());
  REQUIRE(t.sync());
  CHECK_FALSE(t.sync()->synced());
  int64_t last_end = 0;
  for (int64_t n = 1; n <= 10; n++) {  // the camera's clock from another origin: a new sync, no restart
    const auto f = odin_frame(n, kHost + 60'000'000'000 + n * p, p, 123'456'789);
    const auto got = t.frame(n, f.buffer_ns + 3'000'000, &f);
    CHECK(got.time_source == "device_clock");
    if (n > 1) CHECK(std::llabs(got.exposure_end_ns - last_end - p) < 50'000);
    last_end = got.exposure_end_ns;
  }
  CHECK(t.frames_lost() == 0);
  CHECK(t.sync()->restarts == 0);
}

TEST_CASE("an Odin's exposure is in force four frames later, its gain two; what says nothing changes nothing") {
  constexpr int64_t p = 34'073'200;
  timing::FrameTimer t("odin", "MJPG", 1080, false, p, timing::Platform::linux, "linux_monotonic");
  auto at = [&](int64_t n) { return t.frame(n, 1'000'000'000 + n * p); };
  t.note_control("auto_exposure", 1, 0);
  t.note_control("exposure", 50, 0);
  // a gain, and controls that cannot be read, are no exposure
  t.note_control("gain", 7, 1);
  t.note_control("exposure", std::nullopt, 1);
  t.note_control("auto_exposure", std::nullopt, 1);
  t.note_control("brightness", 3, 1);
  for (int64_t n = 1; n <= 9; n++) CHECK(at(n).exposure_ns == 5'000'000);
  CHECK(t.auto_exposure() == std::optional<bool>(false));
  t.note_control("exposure", 200, 10);  // read back while frame 10 was read out
  for (int64_t n = 10; n <= 15; n++) CHECK(at(n).exposure_ns == (n < 14 ? 5'000'000 : 20'000'000));
  t.note_control("gain", 0, 20, true);
  t.note_control("gain", 9, 30, true);
  t.note_control("exposure", 50, 30, true);  // together: neither waits for the other
  for (int64_t n = 31; n <= 35; n++) {
    const auto f = at(n);
    CAPTURE(n);
    CHECK(f.gain == std::optional<double>(n < 32 ? 0 : 9));
    CHECK(f.exposure_ns == (n < 34 ? 20'000'000 : 5'000'000));
  }
}

TEST_CASE("Windows' exposure value is the UVC one in log2 seconds: the same exposure") {
  for (const auto &[family, h, stereo] : {std::tuple<const char *, int, bool>{"varius", 720, true}, {"odin", 1080, false}}) {
    CAPTURE(std::string(family));
    auto exposure = [&, fam = family, rows = h, both = stereo](timing::Platform platform, double value) {
      timing::FrameTimer t(fam, "MJPG", rows, both, 40'000'000, platform, "linux_monotonic");
      t.note_control("auto_exposure", 1, 0);
      t.note_control("exposure", value, 0);
      return t.frame(0, 1'000'000'000'000).exposure_ns;
    };
    CHECK(exposure(timing::Platform::linux, 312) > 0);
    CHECK(std::llabs(exposure(timing::Platform::win32, -5) - exposure(timing::Platform::linux, 312)) <= 1);
  }
}

TEST_CASE("an exposure without any limit is the contract's 0 +- 0; a reference the model has not is refused") {
  using Est = std::pair<int64_t, int64_t>;
  CHECK(timing::exposure_estimate(nullptr, std::nullopt, std::nullopt, std::nullopt, std::nullopt) == Est{0, 0});
  CHECK(timing::exposure_estimate(nullptr, std::nullopt, std::nullopt, 40'000'000, std::nullopt) == Est{20'000'000, 20'000'000});
  CHECK_THROWS(timing::frame_timing(nullptr, timing::RefEvent::pts, 0, 0, 0, 0, "linux_monotonic", std::nullopt,
                                    timing::Platform::linux));
  const auto odin = timing::timing_model("odin", "MJPG", 1080, false);
  REQUIRE(odin);
  CHECK_THROWS(timing::frame_timing(&*odin, timing::RefEvent::next_pts, 0, 0, 0, 0, "linux_monotonic", std::nullopt,
                                    timing::Platform::linux));
}

TEST_CASE("controls noted from one thread while another times the frames") {
  // the reference: test_controls_and_frames_do_not_interleave; here for ThreadSanitizer, and that no frame is
  // sure of an exposure nobody wrote (writes so close together leave it in doubt between the two)
  constexpr int64_t p = 34'073'200;
  timing::FrameTimer t("odin", "MJPG", 1080, false, p, timing::Platform::linux, "linux_monotonic");
  t.note_control("auto_exposure", 1, 0);
  t.note_control("exposure", 50, 0);
  std::atomic<int64_t> now{0};
  std::atomic<bool> stop{false};
  std::thread writer([&] {
    for (int i = 0; !stop; i++) {
      t.note_control("exposure", i % 2 ? 50 : 200, now + 1);
      t.note_write("gain", i % 3, now + 1, std::nullopt)();
      (void)t.frames_lost();
    }
  });
  int wrong = 0;
  for (int64_t n = 0; n < 2000; n++) {
    now = n;
    const auto f = t.frame(n, 1'000'000'000 + n * p);
    if (std::llabs(f.exposure_ns - 5'000'000) > f.exposure_uncertainty_ns &&
        std::llabs(f.exposure_ns - 20'000'000) > f.exposure_uncertainty_ns)
      wrong++;
  }
  stop = true;
  writer.join();
  CHECK(wrong == 0);
}
