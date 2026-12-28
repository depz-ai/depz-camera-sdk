// SPDX-License-Identifier: Apache-2.0
//
// macOS capture's rules without the system (src/platform/avf_rules): FFmpeg's
// avfoundation demuxer as the reference's DarwinBackend runs it (FFmpeg 8.1,
// libavdevice/avfoundation.m), checked on every system.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <limits>
#include <string>
#include <vector>

#include "platform/avf_rules.hpp"
#include "platform/camera_listing.hpp"
#include "sources/decode.hpp"

namespace avf = depz::platform::avf;

TEST_CASE("device numbering: video devices, then muxed ones after them") {
  const auto n = avf::number_devices({"FaceTime HD Camera", "DEPZ Varius RRX6L1PSJ4-3-1-8-ec99"}, {"DV camcorder"});
  REQUIRE(n.size() == 3);
  CHECK(n[0] == std::make_pair(0, std::string("FaceTime HD Camera")));
  CHECK(n[1] == std::make_pair(1, std::string("DEPZ Varius RRX6L1PSJ4-3-1-8-ec99")));
  CHECK(n[2] == std::make_pair(2, std::string("DV camcorder")));
  CHECK(avf::number_devices({}, {"m"}).at(0).first == 0);
}

TEST_CASE("the USB port a uniqueID carries, and the device on a port") {
  using depz::platform::avf::device_on_port;
  using depz::platform::avf::port_of_unique_id;
  CHECK(port_of_unique_id("0x142000001bcf2c99") == std::optional<std::string>("0x14200000"));
  CHECK(port_of_unique_id("0X01100000046D0825") == std::optional<std::string>("0x01100000"));
  CHECK_FALSE(port_of_unique_id("47B4B64B70674B9CAD2BAE273A71F4B5"));  // a built-in camera
  CHECK_FALSE(port_of_unique_id("0x14200000"));
  CHECK_FALSE(port_of_unique_id("0x142000001bcf2c9g"));
  const std::vector<std::pair<std::string, std::string>> devices = {
      {"47B4B64B70674B9CAD2BAE273A71F4B5", "FaceTime HD Camera"},
      {"0x142000001bcf2c99", "USB 2.0 Camera"},
      {"0x143000001bcf2c99", "USB 2.0 Camera"},
  };
  const auto f = device_on_port(devices, "0x14300000");
  REQUIRE(f);
  CHECK(f->os_id == "2:none");
  CHECK(f->name == "USB 2.0 Camera");
  CHECK(device_on_port(devices, " 0x14200000 ")->os_id == "1:none");
  CHECK_FALSE(device_on_port(devices, "0x14100000"));
}

TEST_CASE("os_id: <index>:none and back, as FFmpeg reads the video part") {
  CHECK(avf::os_id_of(3) == "3:none");
  CHECK(avf::index_of("3:none") == 3);
  CHECK(avf::index_of("12") == 12);
  CHECK(avf::index_of(" 7:none") == 7);
  CHECK(avf::index_of("2abc:none") == 2);  // sscanf("%d") stops at the first non-digit
  CHECK_FALSE(avf::index_of("none:0").has_value());
  CHECK_FALSE(avf::index_of("").has_value());
  CHECK_FALSE(avf::index_of("/dev/video0").has_value());
  CHECK_FALSE(avf::index_of("-1:none").has_value());
}

namespace {
// The rates the DEPZ firmware offers (AVFoundation reports 30 as 30.00003).
std::vector<avf::Range> rates(std::initializer_list<double> fps) {
  std::vector<avf::Range> out;
  for (double f : fps) out.push_back({f, f});
  return out;
}
const std::vector<double> kAll = {30.00003000003, 25, 20, 15.000015000015, 10, 7.500001875000469, 5, 2.5};
std::vector<avf::Range> all_rates() {
  std::vector<avf::Range> out;
  for (double f : kAll) out.push_back({f, f});
  return out;
}
}  // namespace

TEST_CASE("the capture format: the DEPZ Clarity's list on a Mac gives 420v (NV12) at 2560x720 @ 30") {
  // as the Clarity CN7U6JFABC listed them on macOS 2026-12-04 (an excerpt, in the device's order)
  const std::vector<avf::Format> f = {
      {640, 480, all_rates(), avf::kSubtypeYuvs},                          // 0
      {640, 480, all_rates(), avf::kSubtype420v},                          // 1
      {1280, 720, all_rates(), avf::kSubtype420v},                         // 2
      {1280, 720, rates({7.500001875000469, 5, 2.5}), avf::kSubtypeYuvs},  // 3
      {2560, 720, all_rates(), avf::kSubtype420v},                         // 4
      {2560, 720, rates({5, 2.5}), avf::kSubtypeYuvs},                     // 5: FFmpeg's pick (the last of the size)
  };
  avf::Choice c = avf::choose_format(f, 2560, 720, 30, "MJPG");
  REQUIRE(c.format.has_value());
  CHECK(*c.format == 4);
  CHECK(c.range == 0);
  CHECK(c.delivers == "NV12");
  CHECK(c.pixel_format == avf::kPixelFormat420v);
  c = avf::choose_format(f, 2560, 720, 5, "MJPG");  // 420v offers 5 too: still the decoded MJPEG
  CHECK(*c.format == 4);
  CHECK(c.range == 6);
  c = avf::choose_format(f, 2560, 720, 5, "YUYV");
  CHECK(*c.format == 5);
  CHECK(c.range == 0);
  CHECK(c.delivers == "YUYV");
  CHECK(c.pixel_format == avf::kPixelFormatYuvs);
  c = avf::choose_format(f, 640, 480, 30, "MJPG");  // yuvs first in the list: the subtype decides
  CHECK(*c.format == 1);
  c = avf::choose_format(f, 640, 480, 30, "YUYV");
  CHECK(*c.format == 0);
  c = avf::choose_format(f, 1280, 720, 15.005, "MJPG");  // within 0.01 of the maximum
  CHECK(*c.format == 2);
  CHECK(c.range == 3);
}

TEST_CASE("the capture format: a range is never borrowed from another format") {
  const std::vector<avf::Format> f = {
      {2560, 720, rates({30}), avf::kSubtype420v},
      {2560, 720, rates({5}), avf::kSubtypeYuvs},
  };
  // YUYV at 30: only the 420v format has 30; the yuvs format must not take it (FFmpeg would)
  CHECK_FALSE(avf::choose_format(f, 2560, 720, 30, "YUYV").format.has_value());
  // MJPG at 5: no MJPEG / NV12 format has 5, and there is no fallback to YUYV
  CHECK_FALSE(avf::choose_format(f, 2560, 720, 5, "MJPG").format.has_value());
}

TEST_CASE("the capture format: none offered is mode_not_offered") {
  const std::vector<avf::Format> f = {{1280, 720, rates({30, 15}), avf::kSubtype420v}};
  CHECK_FALSE(avf::choose_format(f, 640, 480, 30, "MJPG").format.has_value());      // no such size
  CHECK_FALSE(avf::choose_format(f, 1280, 720, 15.02, "MJPG").format.has_value());  // no such rate
  CHECK_FALSE(avf::choose_format(f, 1280, 720, 30, "H264").format.has_value());     // no such fourcc
  CHECK_FALSE(avf::choose_format({}, 1280, 720, 30, "MJPG").format.has_value());
  const avf::Refusal r = avf::mode_refusal("1:none", 640, 480, 30, "640x480@30/MJPG/stereo");
  CHECK(r.code == DEPZ_E_MODE_NOT_OFFERED);
}

TEST_CASE("the capture format: the order of preference (compressed, 420v, 420f; yuvs, 2vuy)") {
  std::vector<avf::Format> f = {
      {1280, 720, rates({30}), avf::kSubtype420f},
      {1280, 720, rates({30}), avf::kSubtype420v},
      {1280, 720, rates({30}), avf::kSubtype2vuy},
      {1280, 720, rates({30}), avf::kSubtypeYuvs},
  };
  CHECK(*avf::choose_format(f, 1280, 720, 30, "MJPG").format == 1);
  CHECK(*avf::choose_format(f, 1280, 720, 30, "YUYV").format == 3);
  f.erase(f.begin() + 1);  // no 420v: 420f, asked as 420v
  avf::Choice c = avf::choose_format(f, 1280, 720, 30, "MJPG");
  CHECK(*c.format == 0);
  CHECK(c.pixel_format == avf::kPixelFormat420v);
  f.erase(f.begin() + 2);  // no yuvs: 2vuy, asked as yuvs
  c = avf::choose_format(f, 1280, 720, 30, "YUYV");
  CHECK(*c.format == 1);
  CHECK(c.pixel_format == avf::kPixelFormatYuvs);
  f.push_back({1280, 720, rates({30}), avf::kSubtypeDmb1});  // a compressed format: the camera's own samples
  c = avf::choose_format(f, 1280, 720, 30, "MJPG");
  CHECK(*c.format == f.size() - 1);
  CHECK(c.delivers == "MJPG");
  CHECK(c.pixel_format == 0);
}

TEST_CASE("what arrives, from the first sample; the wire format of each") {
  CHECK(avf::detect_fourcc(false, 0, "MJPG") == "MJPG");  // a compressed sample: the camera's JPEG
  CHECK(avf::detect_fourcc(true, avf::kSubtype420v, "MJPG") == "NV12");
  CHECK(avf::detect_fourcc(true, avf::kSubtype420f, "MJPG") == "NV12");
  CHECK(avf::detect_fourcc(true, avf::kSubtypeYuvs, "MJPG") == "YUYV");
  CHECK(avf::detect_fourcc(true, avf::kSubtypeYuvs, "YUYV") == "YUYV");
  CHECK(avf::wire_fourcc("NV12") == "MJPG");  // macOS decoded the camera's MJPEG
  CHECK(avf::wire_fourcc("YUYV") == "YUYV");
  CHECK(avf::wire_fourcc("MJPG") == "MJPG");
}

TEST_CASE("an NV12 frame packed: the Y plane, then CbCr, without the rows' padding") {
  // 4x2 frame, rows padded to 6 bytes
  const uint8_t y[] = {1, 2, 3, 4, 0, 0, 5, 6, 7, 8, 0, 0};
  const uint8_t uv[] = {9, 10, 11, 12, 0, 0};
  const std::string p = avf::pack_nv12(y, 6, uv, 6, 4, 2);
  CHECK(p == std::string("\x01\x02\x03\x04\x05\x06\x07\x08\x09\x0a\x0b\x0c", 12));
  CHECK(avf::pack_nv12(nullptr, 6, uv, 6, 4, 2).empty());
}

TEST_CASE("pts in µs: av_rescale_q, nearest, halves away from zero") {
  CHECK(avf::pts_us(90000, 90000, true) == 1000000);
  CHECK(avf::pts_us(1, 3, true) == 333333);
  CHECK(avf::pts_us(2, 3, true) == 666667);
  CHECK(avf::pts_us(1, 2000000, true) == 1);  // 0.5 µs: away from zero
  CHECK(avf::pts_us(-1, 2000000, true) == -1);
  CHECK(avf::pts_us(123456789012345, 1000000000, true) == 123456789012);
  CHECK(avf::pts_us(std::numeric_limits<int64_t>::max(), 1000000000, true) == INT64_C(9223372036854776));
  CHECK_FALSE(avf::pts_us(5, 0, true).has_value());
  CHECK_FALSE(avf::pts_us(5, 600, false).has_value());
}

TEST_CASE("an uncompressed frame's rows without their padding") {
  const std::vector<uint8_t> buf = {1, 2, 3, 4, 0xEE, 0xEE, 5, 6, 7, 8, 0xEE, 0xEE};
  CHECK(avf::pack_rows(buf.data(), 6, 4, 2) == std::string("\x01\x02\x03\x04\x05\x06\x07\x08", 8));
  CHECK(avf::pack_rows(nullptr, 6, 4, 2).empty());
}

TEST_CASE("USB ids: four lower-case hex digits") {
  CHECK(avf::usb_hex(0x1BCF) == "1bcf");
  CHECK(avf::usb_hex(0xE000) == "e000");
  CHECK(avf::usb_hex(0x51BCF) == "1bcf");
  CHECK(avf::usb_hex(-1) == "ffff");
  CHECK(avf::usb_hex(0x42) == "0042");
}

TEST_CASE("the camera permission: refused, restricted, unanswered are camera_permission_denied") {
  CHECK_FALSE(avf::access_refusal(avf::Access::authorized, "0:none").has_value());
  const auto denied = avf::access_refusal(avf::Access::denied, "0:none");
  REQUIRE(denied.has_value());
  CHECK(denied->code == DEPZ_E_CAMERA_PERMISSION_DENIED);
  CHECK(denied->details == R"({"os_id": "0:none", "reason": "macos_privacy", "status": "denied"})");
  CHECK(denied->message.find("Privacy & Security") != std::string::npos);
  CHECK(avf::access_refusal(avf::Access::restricted, "1:none")->details ==
        R"({"os_id": "1:none", "reason": "macos_privacy", "status": "restricted"})");
  const auto unanswered = avf::access_refusal(avf::Access::not_determined, "0:none");
  CHECK(unanswered->details == R"({"os_id": "0:none", "reason": "macos_privacy", "status": "not_determined"})");
  CHECK(unanswered->message.find("within 30 s") != std::string::npos);
  const auto declined = avf::access_refusal(avf::Access::prompt_refused, "0:none");
  REQUIRE(declined.has_value());
  CHECK(declined->code == DEPZ_E_CAMERA_PERMISSION_DENIED);
  CHECK(declined->details == R"({"os_id": "0:none", "reason": "macos_privacy", "status": "prompt_refused"})");
  CHECK(declined->message.find("could not show it") != std::string::npos);
  CHECK(declined->message.find("is off") == std::string::npos);
}

TEST_CASE("the open's refusals: mode_not_offered, no_frames, camera_busy, capture_stopped") {
  const auto m = avf::mode_refusal("0:none", 640, 480, 30, "320x480@30/MJPG/stereo");
  CHECK(m.code == DEPZ_E_MODE_NOT_OFFERED);
  CHECK(m.details == R"({"os_id": "0:none", "mode": "320x480@30/MJPG/stereo"})");
  const auto f = avf::first_frame_refusal("0:none");
  CHECK(f.code == DEPZ_E_NO_FRAMES);
  CHECK(f.details == R"({"os_id": "0:none", "reason": "no_first_frame"})");
  CHECK(f.message == "the camera '0:none' sent no frame within 5 s of opening");
  const auto b = avf::open_refusal("4:none", "Invalid device index");
  CHECK(b.code == DEPZ_E_CAMERA_BUSY);
  CHECK(b.details == R"({"os_id": "4:none", "errno": 5, "attempts": 1})");
  const auto s = avf::stopped_refusal("0:none", "the camera was disconnected");
  CHECK(s.code == DEPZ_E_CAPTURE_STOPPED);
  CHECK(s.details == R"({"os_id": "0:none"})");
}

TEST_CASE("the newest sample only; a disconnect ends the stream after the sample left") {
  avf::LatestSlot<int> slot;
  CHECK_FALSE(slot.take(0).has_value());
  slot.put(1);
  slot.put(2);  // replaces 1, not read
  CHECK(slot.captured() == 2);
  CHECK(slot.take(0) == 2);
  CHECK_FALSE(slot.take(0).has_value());
  slot.put(3);
  // the fake notification: AVCaptureDeviceWasDisconnectedNotification for our device
  slot.fail(avf::stopped_refusal("0:none", "the camera was disconnected"));
  slot.fail(avf::stopped_refusal("0:none", "a later runtime error"));  // the first reason stays
  slot.put(4);                                                         // nothing after the end
  std::optional<avf::Refusal> ended;
  CHECK(slot.take(0, &ended) == 3);  // the sample before the end is still handed over
  CHECK_FALSE(ended.has_value());
  CHECK_FALSE(slot.take(10, &ended).has_value());
  REQUIRE(ended.has_value());
  CHECK(ended->code == DEPZ_E_CAPTURE_STOPPED);
  CHECK(ended->message.find("disconnected") != std::string::npos);
  CHECK(slot.captured() == 3);
}

TEST_CASE("the IORegistry's USB devices: the DEPZ vendor id only, ids as four hex digits") {
  std::vector<avf::RegistryDevice> reg = {
      {0x1BCF, 0xE004, std::string("DEPZ Varius RRX6L1PSJ4-3-1-8-ec99"), std::string("RRX6L1PSJ4-3-1-8-ec99"), std::nullopt},
      {0x05AC, 0x8600, std::string("FaceTime HD Camera"), std::nullopt, std::nullopt},
      {std::nullopt, 0x0001, std::string("no vendor id"), std::nullopt, std::nullopt},
      {0x1BCF, std::nullopt, std::nullopt, std::nullopt, std::nullopt},
  };
  const auto out = avf::depz_usb_devices(reg, "1bcf");
  REQUIRE(out.size() == 2);
  CHECK(out[0].name == std::optional<std::string>("DEPZ Varius RRX6L1PSJ4-3-1-8-ec99"));
  CHECK(out[0].usb_serial == std::optional<std::string>("RRX6L1PSJ4-3-1-8-ec99"));
  CHECK(out[0].vid == std::optional<std::string>("1bcf"));
  CHECK(out[0].pid == std::optional<std::string>("e004"));
  CHECK_FALSE(out[1].pid.has_value());
  CHECK_FALSE(out[1].name.has_value());
}

TEST_CASE("the USB device of the controls: by serial; else the first DEPZ camera; never another unit") {
  const std::vector<std::optional<std::string>> reg = {std::nullopt, std::string("AAAA111111"),
                                                       std::string("BBBB222222")};
  auto p = avf::pick_usb_device(reg, std::string("BBBB222222"));
  CHECK(p.index == size_t{2});
  CHECK_FALSE(p.refused.has_value());
  p = avf::pick_usb_device(reg, std::nullopt);
  CHECK(p.index == size_t{1});
  CHECK(p.ambiguous);
  p = avf::pick_usb_device(reg, std::string("CCCC333333"));
  CHECK_FALSE(p.index.has_value());
  REQUIRE(p.refused.has_value());
  CHECK(p.refused->code == DEPZ_E_CAMERA_NOT_FOUND);
  CHECK(p.refused->message == "no DEPZ camera with serial 'CCCC333333' attached");
  p = avf::pick_usb_device({std::nullopt}, std::nullopt);
  CHECK(p.refused->message == "no DEPZ camera found among USB devices");
  p = avf::pick_usb_device({std::string("AAAA111111")}, std::nullopt);
  CHECK_FALSE(p.ambiguous);
}

TEST_CASE("UVC requests: wValue and wIndex as UVC 1.1 section 4.2 orders them") {
  CHECK(avf::uvc_wvalue(0x0D) == 0x0D00);
  CHECK(avf::uvc_windex(1, 0) == 0x0100);  // Camera Terminal, VideoControl interface 0
  CHECK(avf::uvc_windex(4, 0) == 0x0400);  // the extension unit 4
  CHECK(avf::uvc_windex(2, 1) == 0x0201);
}

TEST_CASE("the macOS listing: AVFoundation's devices and the IORegistry's, fed in, the DEPZ cameras out") {
  // as avf_video_devices / registry_usb_devices answer (the vectors' macOS case, from the system's side)
  const std::vector<std::pair<int, std::string>> devices = avf::number_devices(
      {"FaceTime HD Camera", "DEPZ Varius RRX6L1PSJ4-1-1-81-6b51", "DEPZ Varius v2.1 RRX6L1PSJ4"}, {});
  const std::vector<avf::RegistryDevice> registry = {
      {0x05AC, 0x8600, std::string("FaceTime HD Camera"), std::nullopt, std::nullopt},
      {0x1BCF, 0xACB8, std::string("DEPZ Varius v2.1 RRX6L1PSJ4"), std::string("RRX6L1PSJ4"), std::nullopt},
      {0x1BCF, 0xE027, std::string("DEPZ Varius RRX6L1PSJ4-1-1-81-6b51"), std::string("RRX6L1PSJ4-1-1-81-6b51"), std::nullopt},
  };
  const depz::platform::NamedCaptureFacts facts = depz::platform::macos_listing_facts(devices, registry);
  REQUIRE(facts.captures.size() == 3);
  CHECK(facts.captures[1].index == 1);
  CHECK(facts.usb_devices.size() == 2);  // the DEPZ vendor's only
  const auto listed = depz::platform::list_macos(facts);
  REQUIRE(listed.size() == 2);
  CHECK(listed[0].os_id == "1:none");
  CHECK(listed[0].name == "DEPZ Varius");
  CHECK(listed[0].serial == "RRX6L1PSJ4");
  CHECK(listed[0].pid == std::optional<std::string>("e027"));
  CHECK(listed[0].usb_serial == std::optional<std::string>("RRX6L1PSJ4-1-1-81-6b51"));
  CHECK(listed[1].os_id == "2:none");
  CHECK(listed[1].name == "DEPZ Varius v2.1");
  CHECK(listed[1].pid == std::optional<std::string>("acb8"));
  // the IORegistry unreadable: the names alone decide (the reference fails open)
  const auto by_name = depz::platform::list_macos(depz::platform::macos_listing_facts(devices, {}));
  REQUIRE(by_name.size() == 2);
  CHECK(by_name[0].serial == "RRX6L1PSJ4");
  CHECK_FALSE(by_name[0].pid.has_value());
  CHECK(depz::platform::list_macos(depz::platform::macos_listing_facts({}, registry)).empty());
}

TEST_CASE("an NV12 frame decodes (BGR from both planes, gray from the Y plane); a short one does not") {
  const int w = 8, h = 4;
  std::string nv12(static_cast<size_t>(w * h * 3 / 2), static_cast<char>(128));  // Cb = Cr = 128: grey
  for (int i = 0; i < w * h; i++) nv12[static_cast<size_t>(i)] = static_cast<char>(i < w * h / 2 ? 50 : 200);
  const auto bgr = depz::sources::decode_to_bgr(nv12, "NV12", w, h, {}, false, 0, 0);
  REQUIRE(bgr.width == w);
  REQUIRE(bgr.height == h);
  const auto px = [&](int x, int y, int c) {
    return static_cast<int>(bgr.data[static_cast<size_t>((y * w + x) * 3 + c)]);
  };
  CHECK(std::abs(px(0, 0, 0) - px(0, 0, 2)) <= 2);  // grey: B = R
  CHECK(px(0, 0, 1) < px(0, h - 1, 1));             // the dark top, the bright bottom
  const auto gray = depz::sources::decode_to_gray(nv12, "NV12", w, h, {}, false, 1);
  REQUIRE(gray.width == w);
  CHECK(static_cast<int>(gray.data[0]) == 50);
  CHECK(static_cast<int>(gray.data[static_cast<size_t>(w * h - 1)]) == 200);
  CHECK(depz::sources::decode_to_bgr(nv12.substr(0, 10), "NV12", w, h, {}, false, 0, 0).empty());
  CHECK(depz::sources::decode_to_gray(nv12.substr(0, 10), "NV12", w, h, {}, false, 1).data.empty());
}

TEST_CASE("avf on iOS: formats by the pixels handed out, the refusal's words, the listing by name") {
  using depz::platform::list_ios;
  const auto f = [](uint32_t subtype) {
    avf::Format x;
    x.width = 1280, x.height = 360, x.ranges = {{30, 30}}, x.subtype = subtype;
    return x;
  };
  // the camera's MJPG mode is 420f there, its YUYV mode 420v (macOS: 420v is the decoded MJPEG)
  const std::vector<avf::Format> both = {f(avf::kSubtype420v), f(avf::kSubtype420f)};
  CHECK(avf::choose_format(both, 1280, 360, 30, "MJPG", true).format == 1);
  CHECK(avf::choose_format(both, 1280, 360, 30, "YUYV", true).format == 0);
  // one range for all rates of a size: a rate inside it, on iPadOS only; a range that ends at the rate goes first
  const std::vector<avf::Format> wide = {{1280, 720, {{30.0, 60.0}}, avf::kSubtype420f},
                                         {2560, 720, {{30.0, 60.0}}, avf::kSubtype420f},
                                         {2560, 720, {{5.0, 30.0}}, avf::kSubtype420v}};
  CHECK(avf::choose_format(wide, 1280, 720, 30, "MJPG", true).format == 0);
  CHECK(avf::choose_format(wide, 1280, 720, 30, "MJPG", true).inside);
  CHECK(avf::choose_format(wide, 1280, 720, 45, "MJPG", true).inside);
  CHECK_FALSE(avf::choose_format(wide, 1280, 720, 60, "MJPG", true).inside);
  CHECK_FALSE(avf::choose_format(wide, 1280, 720, 25, "MJPG", true).format.has_value());
  CHECK_FALSE(avf::choose_format(wide, 1280, 720, 90, "MJPG", true).format.has_value());
  CHECK_FALSE(avf::choose_format(wide, 1280, 720, 30, "MJPG", false).format.has_value());
  CHECK(avf::choose_format(wide, 2560, 720, 30, "MJPG", true).format == 2);
  CHECK(avf::choose_format(both, 1280, 360, 30, "YUYV", true).delivers == "NV12");
  CHECK(avf::choose_format(both, 1280, 360, 30, "MJPG", false).format == 0);
  CHECK_FALSE(avf::choose_format(both, 1280, 360, 30, "YUYV", false).format.has_value());

  const auto denied = avf::access_refusal(avf::Access::denied, "avf:x", 30, true);
  REQUIRE(denied.has_value());
  CHECK(denied->code == DEPZ_E_CAMERA_PERMISSION_DENIED);
  CHECK(denied->details.find("ios_privacy") != std::string::npos);
  CHECK(denied->message.find("macOS") == std::string::npos);

  const auto listed = list_ios({{"0x1", "DEPZ Minima AN8OTLFRM4"}, {"0x2", "Some Webcam"}});
  REQUIRE(listed.size() == 1);
  CHECK(listed[0].os_id == "avf:0x1");
  CHECK(listed[0].serial == "AN8OTLFRM4");
  CHECK(listed[0].label == "DEPZ Minima AN8OTLFRM4");
}
