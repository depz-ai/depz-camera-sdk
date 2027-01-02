// SPDX-License-Identifier: Apache-2.0
//
// The test-only stand-in camera of DEPZ_TEST_STAND_IN_CAMERA (src/platform/stand_in_camera.hpp)
// on its own, below the C ABI: the file's forms and refusals, the camera it lists (the serial's
// model, a mono one too), its capture (a recording's frames replayed byte for byte and looped at
// the mode's period, or grey ones), its controls (a write round-trips; out of range, not a
// member, gated by an automatic, an unknown name and the storage controls without PTZ are
// refused; the values outlive a handle) and its failures (busy at open, unplugged mid-stream,
// damaged frames), each as the system's backend gives it. No device and no capture library:
// runs on every system (ctest label unit: Linux, macOS and Windows CI).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "common/abi.hpp"
#include "platform/stand_in_camera.hpp"
#include "recording/mkv.hpp"
#include "sources/decode.hpp"

namespace fs = std::filesystem;
using depz::detail::DepzError;
using json = nlohmann::json;
using namespace depz::platform;

namespace {

#if defined(_WIN32)
// The MSVC runtime has no setenv: _putenv_s (an empty value removes the variable).
int setenv(const char *name, const char *value, int) { return _putenv_s(name, value); }
#endif

// A folder of this run's own, removed at the end also when a check fails.
struct OwnDir {
  fs::path path;
  OwnDir() {
    std::random_device rd;
    for (int i = 0; i < 100 && path.empty(); i++) {
      const fs::path p = fs::temp_directory_path() / ("depz-stand-in-unit-" + std::to_string(rd()) + "-" +
                                                      std::to_string(rd()));
      std::error_code ec;
      if (fs::create_directory(p, ec)) path = p;
    }
    REQUIRE(!path.empty());
  }
  ~OwnDir() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};

// DEPZ_TEST_STAND_IN_CAMERA names `doc` written into the folder (each case its own file name:
// a configuration's open count and control memory are per file and text); unset at the end.
struct StandIn {
  OwnDir own;
  explicit StandIn(const json &doc, const std::string &name = "stand_in.json") { set(doc, name); }
  void set(const json &doc, const std::string &name) {
    const fs::path f = own.path / name;
    std::ofstream(f) << doc.dump();
    setenv("DEPZ_TEST_STAND_IN_CAMERA", f.string().c_str(), 1);
  }
  ~StandIn() { setenv("DEPZ_TEST_STAND_IN_CAMERA", "", 1); }
};

// The contract's recording, or none (the open tree alone has no contracts/).
std::optional<std::string> contract_recording(const char *name) {
  const char *dir = std::getenv("DEPZ_CONTRACTS_DIR");
  if (dir == nullptr || *dir == '\0') return std::nullopt;
  const fs::path p = fs::path(dir) / "recording" / name;
  if (!fs::exists(p)) return std::nullopt;
  return p.string();
}

json calib_stub() {  // any object: the stand-in passes it on (the library parses it at the camera's read)
  return json{{"cameras", json::array()}};
}

StreamRequest request(double fps = 30, int32_t w = 64, int32_t h = 36, const std::string &fourcc = "MJPG") {
  StreamRequest r;
  r.os_id = kStandInOsId;
  r.fourcc = fourcc;
  r.width = w;
  r.height = h;
  r.fps = fps;
  return r;
}

StreamFrame next_frame(CaptureStream &s) {
  for (int i = 0; i < 100; i++)
    if (std::optional<StreamFrame> f = s.next(1000)) return *f;
  FAIL("no frame from the stand-in stream");
  return {};
}

}  // namespace

TEST_CASE("unset or empty: no stand-in; a file that is not one: invalid_argument naming the file") {
  setenv("DEPZ_TEST_STAND_IN_CAMERA", "", 1);
  CHECK_FALSE(stand_in_camera().has_value());
  OwnDir own;
  auto refused = [&](const std::string &text, const std::string &name) {
    const fs::path f = own.path / name;
    std::ofstream(f) << text;
    setenv("DEPZ_TEST_STAND_IN_CAMERA", f.string().c_str(), 1);
    try {
      (void)stand_in_camera();
      FAIL("not refused: " << text);
    } catch (const DepzError &e) {
      CHECK(e.code() == DEPZ_E_INVALID_ARGUMENT);
      CHECK(std::string(e.what()).find(name) != std::string::npos);
    }
  };
  refused("{\"not\": \"a stand-in\"}", "a.json");
  refused("not json", "b.json");
  refused("{\"calibration\": [1]}", "c.json");
  refused("{\"recording\": \"no_such.mkv\"}", "d.json");
  refused("{\"calibration\": {}, \"failures\": {\"melt\": 1}}", "e.json");
  refused("{\"calibration\": {}, \"failures\": {\"busy_opens\": -1}}", "f.json");
  refused("{\"calibration\": {}, \"ptz\": \"yes\"}", "g.json");
  setenv("DEPZ_TEST_STAND_IN_CAMERA", (own.path / "missing.json").string().c_str(), 1);
  CHECK_THROWS_AS((void)stand_in_camera(), DepzError);
  setenv("DEPZ_TEST_STAND_IN_CAMERA", "", 1);
}

TEST_CASE("a calibration alone: the Minima ANSTANDIN0, grey YUYV frames of the mode's size at its rate") {
  StandIn si(json{{"calibration", calib_stub()}, {"clock_domain", "my_clock"}});
  const std::optional<StandInCamera> cam = stand_in_camera();
  REQUIRE(cam.has_value());
  CHECK(cam->listed.serial == "ANSTANDIN0");
  CHECK(cam->listed.name == "DEPZ Minima");
  CHECK(cam->listed.label == "DEPZ Minima ANSTANDIN0-5-2-81-fef2");
  CHECK(cam->listed.pid == std::optional<std::string>("e00b"));
  CHECK(cam->listed.os_id == kStandInOsId);
  CHECK(json::parse(cam->calibration_json) == calib_stub());
  CHECK(cam->recording.empty());
  // t0 before the open: the stream's schedule starts at its open (its first frame is due then,
  // the k-th never before (k-1) periods after it), so t0 <= the schedule's start and the bound
  // below holds by construction, however late a slow build (ASan) reaches the first frame.
  const auto t0 = std::chrono::steady_clock::now();
  auto s = open_stand_in_stream(request(50, 32, 8, "MJPG"), *cam);
  CHECK(s->width() == 32);
  CHECK(s->height() == 8);
  CHECK(s->fourcc() == "YUYV");
  CHECK(std::string(s->clock_domain()) == "my_clock");
  for (int i = 1; i <= 6; i++) {
    const StreamFrame f = next_frame(*s);
    CHECK(f.sequence == i);
    CHECK(f.payload == std::string(32 * 8 * 2, '\x80'));
    CHECK(f.ts_ns.has_value());
  }
  // six frames at 50 fps: five periods at least (the stand-in never runs ahead of its rate)
  CHECK(std::chrono::steady_clock::now() - t0 >= std::chrono::milliseconds(5 * 20));
  s->close();
  CHECK_FALSE(s->next(10).has_value());
}

TEST_CASE("a recording: its camera (serial, model, calibration) and its frames byte for byte, looped") {
  const std::optional<std::string> rec = contract_recording("tiny_stereo.mkv");
  if (!rec) return;  // the open tree alone
  StandIn si(json{{"recording", *rec}});
  const std::optional<StandInCamera> cam = stand_in_camera();
  REQUIRE(cam.has_value());
  // the recording's camera: a Varius of the catalog (RR: product id e027)
  CHECK(cam->listed.serial == "RRX6L1PSJ4");
  CHECK(cam->listed.name == "DEPZ Varius");
  CHECK(cam->listed.pid == std::optional<std::string>("e027"));
  const depz::recording::MkvReader reader(*rec);
  json camera_json;
  for (const auto &a : reader.attachments())
    if (a.name == "camera.json") camera_json = json::parse(a.data);
  CHECK(json::parse(cam->calibration_json) == camera_json.at("base_calibration"));
  const size_t video = *reader.video_track();
  const std::vector<depz::recording::MkvBlock> &blocks = reader.blocks(video);
  REQUIRE(blocks.size() >= 2);

  // its frames at the MODE's rate (100 fps asked), not the recording's: twice round. t0 before
  // the open, as above: n frames take (n - 1) periods at least, by construction.
  const int64_t n = 2 * static_cast<int64_t>(blocks.size());
  const auto t0 = std::chrono::steady_clock::now();
  auto s = open_stand_in_stream(request(100, 1280, 360), *cam);
  CHECK(s->width() == 128);
  CHECK(s->height() == 36);
  CHECK(s->fourcc() == "MJPG");
  CHECK(std::string(s->clock_domain()) == "depz_stand_in");
  for (int64_t i = 0; i < n; i++) {
    const StreamFrame f = next_frame(*s);
    CHECK(f.sequence == i + 1);
    CHECK(f.payload == reader.read(blocks[static_cast<size_t>(i) % blocks.size()]));
  }
  const auto took = std::chrono::steady_clock::now() - t0;
  CHECK(took >= std::chrono::milliseconds((n - 1) * 10));
  // Not the recording's rate: paced by the file, twice round would take twice its span at least
  // (tiny_stereo.mkv: 6 frames over 667 ms, so 1334 ms), the mode's about (n - 1) * 10 ms
  // (110 ms): some 12x headroom for a slow build (ASan) below the bound.
  const int64_t span_ms = blocks.back().time_ms - blocks.front().time_ms;
  MESSAGE("recording: " << blocks.size() << " frames over " << span_ms << " ms; " << n << " frames took "
                        << std::chrono::duration_cast<std::chrono::milliseconds>(took).count() << " ms");
  REQUIRE(span_ms >= 3 * (n - 1) * 10);  // the recording tells the two rates apart
  CHECK(took < std::chrono::milliseconds(2 * span_ms));
  // relative to the file's folder too
  const fs::path copy = si.own.path / "rec.mkv";
  fs::copy_file(*rec, copy);
  si.set(json{{"recording", "rec.mkv"}, {"calibration", calib_stub()}}, "relative.json");
  const std::optional<StandInCamera> rel = stand_in_camera();
  REQUIRE(rel.has_value());
  CHECK(fs::equivalent(fs::path(rel->recording), copy));
  CHECK(json::parse(rel->calibration_json) == calib_stub());  // the file's calibration before the recording's
}

TEST_CASE("a mono recording under a MONO Odin's serial: one eye, the Odin's model") {
  const std::optional<std::string> rec = contract_recording("tiny_mono.mkv");
  if (!rec) return;
  {  // its own serial: an Odin of the catalog (prefix QR), listed as recorded
    StandIn si(json{{"recording", *rec}});
    const std::optional<StandInCamera> cam = stand_in_camera();
    REQUIRE(cam.has_value());
    CHECK(cam->listed.serial == "QRAB12CD34");
    CHECK(cam->listed.name == "DEPZ Odin");
  }
  StandIn si(json{{"recording", *rec}, {"serial", "PNX6L1PSJ4"}});
  const std::optional<StandInCamera> cam = stand_in_camera();
  REQUIRE(cam.has_value());
  CHECK(cam->listed.serial == "PNX6L1PSJ4");
  CHECK(cam->listed.name == "DEPZ Odin");
  CHECK(cam->listed.pid == std::optional<std::string>("e064"));
  CHECK(json::parse(cam->calibration_json).at("cameras").size() == 1);
  auto s = open_stand_in_stream(request(100, 1280, 720), *cam);
  CHECK(s->width() == 64);
  CHECK(s->height() == 36);
  const StreamFrame f = next_frame(*s);
  const depz::sources::Bgr bgr = depz::sources::decode_to_bgr(f.payload, s->fourcc(), s->width(), s->height(), {}, false);
  CHECK_FALSE(bgr.empty());
}

TEST_CASE("controls: the family's of this system at their defaults; writes round-trip or are refused as a camera's") {
  StandIn si(json{{"calibration", calib_stub()}});
  const std::optional<StandInCamera> cam = stand_in_camera();
  REQUIRE(cam.has_value());
  const std::shared_ptr<CameraControls> c = open_stand_in_controls(*cam, "minima");
  REQUIRE(c != nullptr);
  CHECK(c->get("gain") == std::optional<int64_t>(32));           // the table's default
  CHECK(c->get("auto_exposure") == std::optional<int64_t>(3));   // aperture priority
  CHECK(c->set("gain", 60));
  CHECK(c->get("gain") == std::optional<int64_t>(60));
  CHECK_FALSE(c->set("gain", 63));                               // above its range (0..62)
  CHECK_FALSE(c->set("gain", -1));
  CHECK(c->get("gain") == std::optional<int64_t>(60));
  CHECK_FALSE(c->set("auto_exposure", 2));                       // not a member (1, 3)
  CHECK_FALSE(c->set("white_balance_auto", 2));                  // a bool
  // the exposure is locked while auto exposure is on
  const int64_t exposure = *c->get("exposure");
  CHECK_FALSE(c->set("exposure", exposure + 1));
  CHECK(c->set("auto_exposure", 1));
  CHECK(c->set("exposure", exposure + 1));
  CHECK(c->get("exposure") == std::optional<int64_t>(exposure + 1));
  CHECK_FALSE(c->get("white_balance").has_value());              // the Odins' only
  CHECK_FALSE(c->set("no_such_control", 1));
  CHECK_FALSE(c->get("no_such_control").has_value());
  // no PTZ (the real Varius v2.1): none of the storage controls
  for (const char *n : {"pan_absolute", "tilt_absolute", "focus_absolute", "zoom_absolute", "focus_auto"}) {
    CAPTURE(n);
    CHECK_FALSE(c->get(n).has_value());
    CHECK_FALSE(c->set(n, 0));
  }
  // the camera keeps its settings: a new handle (a reopen) reads them; a closed one reads none
  c->close();
  CHECK_FALSE(c->get("gain").has_value());
  CHECK_FALSE(c->set("gain", 1));
  const std::shared_ptr<CameraControls> again = open_stand_in_controls(*cam, "minima");
  CHECK(again->get("gain") == std::optional<int64_t>(60));
  // another configuration is another camera: its own memory
  si.set(json{{"calibration", calib_stub()}, {"ptz", true}}, "ptz.json");
  const std::optional<StandInCamera> ptz = stand_in_camera();
  REQUIRE(ptz.has_value());
  const std::shared_ptr<CameraControls> p = open_stand_in_controls(*ptz, "minima");
  CHECK(p->get("gain") == std::optional<int64_t>(32));
  CHECK(p->get("pan_absolute") == std::optional<int64_t>(0));
  CHECK(p->get("focus_auto") == std::optional<int64_t>(1));
  CHECK(p->set("pan_absolute", -230400));
  CHECK(p->get("pan_absolute") == std::optional<int64_t>(-230400));
  CHECK(p->set("zoom_absolute", 17214));
  CHECK_FALSE(p->set("zoom_absolute", 65536));
  CHECK(p->set("focus_auto", 0));
  // an Odin: the colour temperature, locked while its automatic is on
  si.set(json{{"calibration", calib_stub()}}, "odin.json");
  const std::shared_ptr<CameraControls> odin = open_stand_in_controls(*stand_in_camera(), "odin");
  REQUIRE(odin != nullptr);
  CHECK_FALSE(odin->set("white_balance", 4000));
  CHECK(odin->set("white_balance_auto", 0));
  CHECK(odin->set("white_balance", 4000));
  // "controls": false: no control handle
  si.set(json{{"calibration", calib_stub()}, {"controls", false}}, "none.json");
  CHECK(open_stand_in_controls(*stand_in_camera(), "minima") == nullptr);
}

TEST_CASE("failures: busy at open, unplugged mid-stream, damaged frames - as the system's backend gives them") {
  const std::optional<std::string> rec = contract_recording("tiny_stereo.mkv");
  SUBCASE("busy: the first opens refused as V4L2's EBUSY (camera_busy, one attempt), then it opens") {
    StandIn si(json{{"calibration", calib_stub()}, {"failures", {{"busy_opens", 2}}}});
    const StandInCamera cam = *stand_in_camera();
    for (int i = 0; i < 2; i++) {
      try {
        (void)open_stand_in_stream(request(), cam);
        FAIL("not refused");
      } catch (const DepzError &e) {
        CHECK(e.code() == DEPZ_E_CAMERA_BUSY);
        CHECK(json::parse(e.details()) == json{{"os_id", kStandInOsId}, {"errno", EBUSY}, {"attempts", 1}, {"reason", "in_use"}});
        // the same refusal the backends make of EBUSY (capture_stream.cpp)
        const DepzError want = in_use(errno_open_refusal(request(), EBUSY, 1, errno_text(EBUSY)));
        CHECK(std::string(e.what()) == want.what());
      }
    }
    CHECK(open_stand_in_stream(request(), cam) != nullptr);
  }
  SUBCASE("unplugged: every stream stops after its frames as V4L2's dequeue of a gone camera (ENODEV)") {
    StandIn si(json{{"calibration", calib_stub()}, {"failures", {{"unplug_after_frames", 3}}}});
    const StandInCamera cam = *stand_in_camera();
    for (int stream = 0; stream < 2; stream++) {  // a reopen (a replug) streams again
      auto s = open_stand_in_stream(request(200), cam);
      for (int i = 0; i < 3; i++) CHECK(next_frame(*s).sequence == i + 1);
      try {
        (void)s->next(1000);
        FAIL("the stream did not stop");
      } catch (const DepzError &e) {
        CHECK(e.code() == DEPZ_E_CAPTURE_STOPPED);
        CHECK(std::string(e.what()) == std::string("the camera's stream stopped (") + kStandInOsId + ")");
        CHECK(json::parse(e.details()) == json{{"os_id", kStandInOsId}, {"errno", ENODEV}});
      }
    }
  }
  SUBCASE("headerless: the first streams' JPEGs have other data in their header's place, the next are whole") {
    if (rec) {
      StandIn si(json{{"recording", *rec}, {"failures", {{"headerless_starts", 1}}}});
      const StandInCamera cam = *stand_in_camera();
      const std::string bad = next_frame(*open_stand_in_stream(request(200), cam)).payload;
      const std::string good = next_frame(*open_stand_in_stream(request(200), cam)).payload;
      CHECK(bad.size() == good.size());
      CHECK(good.substr(0, 2) == "\xff\xd8");
      CHECK(bad.substr(0, 2) != "\xff\xd8");
      CHECK(bad.substr(bad.size() / 2) == good.substr(good.size() / 2));
    }
  }
  SUBCASE("damaged: every n-th frame does not decode (MJPG: no picture; YUYV: cut short), the rest do") {
    if (rec) {
      StandIn si(json{{"recording", *rec}, {"failures", {{"corrupt_every", 2}}}});
      const StandInCamera cam = *stand_in_camera();
      auto s = open_stand_in_stream(request(200), cam);
      for (int i = 1; i <= 6; i++) {
        CAPTURE(i);
        const StreamFrame f = next_frame(*s);
        const depz::sources::Bgr bgr =
            depz::sources::decode_to_bgr(f.payload, s->fourcc(), s->width(), s->height(), {}, true);
        CHECK(bgr.empty() == (i % 2 == 0));
      }
    }
    StandIn si(json{{"calibration", calib_stub()}, {"failures", {{"corrupt_every", 3}}}}, "grey.json");
    const StandInCamera cam = *stand_in_camera();
    auto s = open_stand_in_stream(request(200, 16, 4), cam);
    for (int i = 1; i <= 6; i++) {
      CAPTURE(i);
      const StreamFrame f = next_frame(*s);
      const depz::sources::Bgr bgr = depz::sources::decode_to_bgr(f.payload, "YUYV", 16, 4, {}, true);
      CHECK(bgr.empty() == (i % 3 == 0));
    }
  }
}

TEST_CASE("a profile (tools/virtual_camera schema 2): the unit's controls as captured, absent ones absent, its rate") {
  // a unit's capture in the profile's form: brightness read 5; gain unreadable; auto exposure a menu
  // of 1 and 3; no contrast and no PTZ (its quirks); MJPG 64x36 at a nominal 30 fps measured 24.6
  const json profile = {
      {"schema", 2},
      {"model", {{"serial", "CNXXXXXXXX"}, {"camera_family", "clarity"}}},  // informational: ignored
      {"v4l2_controls",
       json::array({
           {{"id", 9963776}, {"name", "Brightness"}, {"type", "int"}, {"min", -64}, {"max", 64}, {"step", 1},
            {"default", 0}, {"flags", 0}, {"value", 5}},
           {{"id", 9963795}, {"name", "Gain"}, {"type", "int"}, {"min", 0}, {"max", 100}, {"step", 1},
            {"default", 10}, {"flags", 0}, {"value", nullptr}},
           {{"id", 10094849}, {"name", "Auto Exposure"}, {"type", "menu"}, {"min", 0}, {"max", 3}, {"step", 1},
            {"default", 3}, {"flags", 0}, {"value", 3}, {"menu", {{"1", "Manual Mode"}, {"3", "Aperture Priority Mode"}}}},
       })},
      {"timing", json::array({{{"fourcc", "MJPG"}, {"width", 64}, {"height", 36}, {"interval", json::array({1, 30})},
                               {"nominal_fps", 30.0}, {"fps", 24.6}}})}};
  OwnDir own;
  std::ofstream(own.path / "unit.json") << profile.dump();
  StandIn si(json{{"calibration", calib_stub()}, {"profile", (own.path / "unit.json").string()}});
  const std::optional<StandInCamera> cam = stand_in_camera();
  REQUIRE(cam.has_value());
  CHECK(cam->listed.serial == "ANSTANDIN0");  // the serial decides the model, not the profile
  const std::shared_ptr<CameraControls> c = open_stand_in_controls(*cam, "minima");
#if defined(_WIN32)
  // Windows' table has its own units (stand_in_camera.cpp): the profile says which controls the unit has
  // and which it could read, not their values; brightness reads the Windows table's default
  CHECK(c->get("brightness") == std::optional<int64_t>(0));
#else
  CHECK(c->get("brightness") == std::optional<int64_t>(5));
#endif
  CHECK(c->set("brightness", 64));
  CHECK_FALSE(c->set("brightness", 65));
  CHECK_FALSE(c->get("gain").has_value());  // unreadable on the unit
  CHECK(c->set("gain", 50));
  CHECK(c->get("auto_exposure") == std::optional<int64_t>(3));
  CHECK_FALSE(c->set("auto_exposure", 2));
  for (const char *absent : {"contrast", "saturation", "pan_absolute", "zoom_absolute"}) {
    CAPTURE(absent);
    CHECK_FALSE(c->get(absent).has_value());
    CHECK_FALSE(c->set(absent, 0));
  }
  // the measured rate of the mode: 24.6 fps, not 30. t0 before the open: the stream paces its frames
  // from its own start, so a t0 taken after the open lost that gap (196.9 ms for 5 x 40, ASan build)
  const auto t0 = std::chrono::steady_clock::now();
  auto s = open_stand_in_stream(request(30, 64, 36, "MJPG"), *cam);
  for (int i = 0; i < 6; i++) (void)next_frame(*s);
  CHECK(std::chrono::steady_clock::now() - t0 >= std::chrono::milliseconds(5 * 40));
  // a profile that is not one: invalid_argument naming the stand-in's file
  std::ofstream(own.path / "bad.json") << "{\"schema\": 2}";
  si.set(json{{"calibration", calib_stub()}, {"profile", (own.path / "bad.json").string()}}, "bad_profile.json");
  CHECK_THROWS_AS((void)stand_in_camera(), DepzError);
}
