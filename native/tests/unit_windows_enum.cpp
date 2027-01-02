// SPDX-License-Identifier: Apache-2.0
//
// The Windows device lists (src/platform/windows_enum): the parsing of what
// CfgMgr32 answers, _USB_DEVICE_ID, _devprop_string and _usb_devices do it, on every system; on Windows also
// the lists themselves (read only: nothing is opened), whatever is attached; the
// Media Foundation stream's HRESULT table (src/platform/windows_mf) everywhere,
// and with DEPZ_TEST_CAMERA_WINDOWS_MODE ("MJPG,2560,720,30") a short stream from the
// first DEPZ camera on Windows (reads frames only: no control or flash write).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

#include "common/abi.hpp"
#include "live_camera.hpp"
#include "platform/windows_enum.hpp"
#include "platform/windows_media_source.hpp"
#include "platform/windows_mf.hpp"

namespace win = depz::platform::win;

TEST_CASE("a live test's camera by its place: never one no test may touch, nor one that tells no serial") {
  auto camera = [](const char *os_id, const char *serial, const char *label, const char *usb_serial) {
    depz::platform::ListedCamera c;
    c.os_id = os_id;
    c.serial = serial;
    c.label = label;
    c.usb_serial = usb_serial;
    return c;
  };
  const std::vector<depz::platform::ListedCamera> attached = {
      camera("a", "RRX6L1PSJ4", "DEPZ Minima RRX6L1PSJ4-3-1-81-0000", "RRX6L1PSJ4-3-1-81-0000"),
      camera("b", "rn8p7c9in2", "", ""),
      camera("c", "", "DEPZ Clarity CUF0JU4F9C-1-1-81-0000", ""),
      camera("d", "", "DEPZ Varius", "RN8P7C9IN2-01-002-003"),
      camera("e", "", "DEPZ Varius", "")};
  CHECK(live_refusal(attached, "a") == "");
  for (const char *os_id : {"b", "c", "d"}) CHECK(live_refusal(attached, os_id) == "no test may touch this camera");
  CHECK(live_refusal(attached, "e") == "this camera tells no serial");
  CHECK(live_refusal(attached, "f") != "");
  CHECK_FALSE(no_test_may_touch(nullptr));
  CHECK_FALSE(no_test_may_touch("RRX6L1PSJ4"));
}

TEST_CASE("REG_MULTI_SZ: NUL-separated, an empty string ends it, UTF-16 to UTF-8") {
  const std::u16string raw = std::u16string(u"USB\\ROOT_HUB30\\4&1\0", 19) +
                             std::u16string(u"USB\\VID_1BCF&PID_E026\\RN8P7C9IN2\0", 33) + std::u16string(u"\0x\0", 3);
  const auto ids = win::parse_multi_sz(raw);
  REQUIRE(ids.size() == 2);
  CHECK(ids[0] == "USB\\ROOT_HUB30\\4&1");
  CHECK(ids[1] == "USB\\VID_1BCF&PID_E026\\RN8P7C9IN2");
  CHECK(win::parse_multi_sz(u"").empty());
  CHECK(win::parse_multi_sz(std::u16string(u"\0", 1)).empty());
  // a non-ASCII letter and a pair of surrogates come out as UTF-8
  const std::u16string text = {0x0141, u'x', 0xD83D, 0xDE00};
  CHECK(win::utf8_of(text) == "\xC5\x81x\xF0\x9F\x98\x80");
  CHECK(win::utf16_of("\xC5\x81x\xF0\x9F\x98\x80") == text);
  CHECK(win::utf8_of(std::u16string{0xD800}) == "\xEF\xBF\xBD");  // unpaired: U+FFFD
}

TEST_CASE("device instance ids: the USB device node of a vendor and product, any letter case") {
  const auto a = win::parse_usb_instance_id("USB\\VID_1BCF&PID_E026\\RN8P7C9IN2");
  REQUIRE(a);
  CHECK(a->vid == "1bcf");
  CHECK(a->pid == "e026");
  CHECK(a->tail == "RN8P7C9IN2");
  const auto b = win::parse_usb_instance_id("usb\\vid_1bcf&pid_E027\\5&2a8f&0&3");
  REQUIRE(b);
  CHECK(b->pid == "e027");
  CHECK(b->tail == "5&2a8f&0&3");
  // an interface node, a hub, a short id, a nested tail: not a device node
  CHECK_FALSE(win::parse_usb_instance_id("USB\\VID_1BCF&PID_E026&MI_00\\6&1&0&0000"));
  CHECK_FALSE(win::parse_usb_instance_id("USB\\ROOT_HUB30\\4&1"));
  CHECK_FALSE(win::parse_usb_instance_id("USB\\VID_1BCF&PID_E02\\X"));
  CHECK_FALSE(win::parse_usb_instance_id("USB\\VID_1BCF&PID_E026\\"));
  CHECK_FALSE(win::parse_usb_instance_id("USB\\VID_1BCF&PID_E026\\A\\B"));
  CHECK_FALSE(win::parse_usb_instance_id("USB\\VID_1BXF&PID_E026\\A"));
}

TEST_CASE("DEVPROP strings: only DEVPROP_TYPE_STRING, up to the NUL, trimmed, none when empty") {
  CHECK(win::devprop_string(win::kDevpropTypeString, std::u16string(u"DEPZ Varius RN8P7C9IN2-1-1-81-c6e7 \0", 36)) ==
        "DEPZ Varius RN8P7C9IN2-1-1-81-c6e7");
  CHECK_FALSE(win::devprop_string(0x11, u"DEPZ"));
  CHECK_FALSE(win::devprop_string(win::kDevpropTypeString, std::u16string(u"  \0", 3)));
}

TEST_CASE("a USB device's facts: the DEPZ vendor id only; a serial Windows made up is none") {
  const auto f = win::usb_device_facts("USB\\VID_1BCF&PID_E026\\RN8P7C9IN2", std::string("DEPZ Varius"));
  REQUIRE(f);
  CHECK(f->name == "DEPZ Varius");
  CHECK(f->usb_serial == "RN8P7C9IN2");
  CHECK(f->vid == "1bcf");
  CHECK(f->pid == "e026");
  const auto made_up = win::usb_device_facts("USB\\VID_1BCF&PID_E026\\5&2A8F&0&3", std::nullopt);
  REQUIRE(made_up);
  CHECK_FALSE(made_up->usb_serial);
  CHECK_FALSE(made_up->name);
  CHECK_FALSE(win::usb_device_facts("USB\\VID_046D&PID_0825\\ABC", std::string("Webcam")));
}

TEST_CASE("a DirectShow DevicePath gives its device node's instance id") {
  using depz::platform::win::instance_id_of_device_path;
  CHECK(instance_id_of_device_path(
            "\\\\?\\usb#vid_046d&pid_0825&mi_00#7&2a5e9f3&0&0000#{65e8773d-8f56-11d0-a3b9-00a0c9223196}\\global") ==
        std::optional<std::string>("USB\\VID_046D&PID_0825&MI_00\\7&2A5E9F3&0&0000"));
  CHECK(instance_id_of_device_path("\\\\?\\usb#vid_1bcf&pid_2c99#an69v7skt7#{e5323777-f976-4f5b-9b55-b94699c46e44}") ==
        std::optional<std::string>("USB\\VID_1BCF&PID_2C99\\AN69V7SKT7"));
  CHECK_FALSE(instance_id_of_device_path(""));                               // a virtual camera
  CHECK_FALSE(instance_id_of_device_path("usb#vid_1bcf&pid_2c99#x#{g}"));     // no \\?\ prefix
  CHECK_FALSE(instance_id_of_device_path("\\\\?\\usb#vid_1bcf&pid_2c99#x"));  // no interface class
  CHECK_FALSE(instance_id_of_device_path("\\\\?\\usb#vid_1bcf#{g}"));         // two parts
}

TEST_CASE("the video input on a USB port: any name, its os_id as the listing's") {
  using depz::platform::win::input_on_port;
  using depz::platform::win::VideoInput;
  const std::string factory = "\\\\?\\usb#vid_1bcf&pid_2c99&mi_00#7&1&0&0000#{65e8773d-8f56-11d0-a3b9-00a0c9223196}\\global";
  const std::string webcam = "\\\\?\\usb#vid_046d&pid_0825&mi_00#7&2&0&0000#{65e8773d-8f56-11d0-a3b9-00a0c9223196}\\global";
  const std::vector<VideoInput> inputs = {
      {"OBS Virtual Camera", ""},
      {"USB 2.0 Camera", webcam},
      {"USB 2.0 Camera", factory},
  };
  std::vector<std::string> asked;
  const auto port_of = [&](const std::string &node) -> std::optional<std::string> {
    asked.push_back(node);
    if (node == "USB\\VID_1BCF&PID_2C99&MI_00\\7&1&0&0000")
      return std::string("PCIROOT(0)#PCI(0102)#PCI(0000)#USBROOT(0)#USB(13)");
    if (node == "USB\\VID_046D&PID_0825&MI_00\\7&2&0&0000") return std::string("PCIROOT(0)#PCI(1400)#USBROOT(0)#USB(3)");
    return std::nullopt;
  };
  const auto f = input_on_port(inputs, " pciroot(0)#pci(0102)#pci(0000)#usbroot(0)#usb(13) ", port_of);
  REQUIRE(f);
  CHECK(f->os_id == depz::platform::win::encode_os_id(2, 1, "USB 2.0 Camera"));  // the second of its name
  CHECK(f->name == "USB 2.0 Camera");
  CHECK(asked.size() == 2);  // the virtual camera has no device node to ask
  CHECK_FALSE(input_on_port(inputs, "PCIROOT(0)#PCI(1400)#USBROOT(0)#USB(4)", port_of));
  CHECK_FALSE(input_on_port({}, "PCIROOT(0)#PCI(1400)#USBROOT(0)#USB(3)", port_of));
}

TEST_CASE("os_id: three parts; anything else is invalid_argument") {
  const std::string id = win::encode_os_id(1, 0, "DEPZ Varius RN8P7C9IN2-1-1-81-c6e7");
  CHECK(id == "1\x1f" "0\x1f" "DEPZ Varius RN8P7C9IN2-1-1-81-c6e7");
  const auto d = win::decode_os_id(id);
  CHECK(d.friendly_name == "DEPZ Varius RN8P7C9IN2-1-1-81-c6e7");
  CHECK(d.enum_index == 1);
  CHECK(d.name_index == 0);
  for (const char *bad : {"/dev/video0", "1\x1f" "x\x1f" "N", "1\x1f" "N", "1\x1f" "0\x1f" "N\x1f" "M", ""}) {
    try {
      (void)win::decode_os_id(bad);
      FAIL("decoded: " << bad);
    } catch (const depz::detail::DepzError &e) {
      CHECK(e.code() == DEPZ_E_INVALID_ARGUMENT);
    }
  }
}

TEST_CASE("listing facts: the captures in order, index = position, the USB devices as they are") {
  const auto f = win::listing_facts({{"DEPZ Odin X", "\\\\?\\usb#a"}, {"Webcam", ""}},
                                    {{std::string("DEPZ Odin X"), std::string("X-1"), "1bcf", "e05e", std::nullopt}});
  REQUIRE(f.captures.size() == 2);
  CHECK(f.captures[1].name == "Webcam");
  CHECK(f.captures[1].index == 1);
  REQUIRE(f.usb_devices.size() == 1);
  CHECK(f.usb_devices[0].usb_serial == "X-1");
  CHECK(f.usb_devices[0].pid == "e05e");
}

TEST_CASE("the open's HRESULTs: privacy and a gone camera at once, the rest tried again (then camera_busy)") {
  using win::OpenFailure;
  CHECK(win::classify_open_failure(win::kEAccessDenied) == OpenFailure::permission);
  CHECK(win::classify_open_failure(win::kDeviceInvalidated) == OpenFailure::gone);
  CHECK(win::classify_open_failure(win::kDeviceNotConnected) == OpenFailure::gone);
  CHECK(win::classify_open_failure(win::kFileNotFound) == OpenFailure::gone);
  CHECK(win::classify_open_failure(win::kSharingViolation) == OpenFailure::retry);
  CHECK(win::classify_open_failure(win::kHwMftFailedStartStreaming) == OpenFailure::retry);
  CHECK(win::classify_open_failure(win::kDevicePreempted) == OpenFailure::retry);
  CHECK(win::classify_open_failure(0x80004005) == OpenFailure::retry);  // E_FAIL
  CHECK(win::hresult_text(win::kEAccessDenied) == "0x80070005");
}

TEST_CASE("the open's last failure: no resources for the transfer is usb_bandwidth, the rest camera_busy") {
  const std::string id = win::encode_os_id(1, 0, "DEPZ Varius RNAB12CD34");
  CHECK(win::classify_open_failure(win::kNoSystemResources) == win::OpenFailure::retry);
  const auto full = win::windows_last_refusal(id, win::kNoSystemResources, "the stream's start", 3);
  CHECK(full.code() == DEPZ_E_USB_BANDWIDTH);
  CHECK(std::string(full.what()).find("0x800705AA") != std::string::npos);
  CHECK(win::windows_last_refusal(id, win::kSharingViolation, "the stream's start", 3).code() == DEPZ_E_CAMERA_BUSY);
}

#if defined(_WIN32)
TEST_CASE("Windows: the lists of this machine (read only)") {
  const auto inputs = win::video_inputs();
  for (const auto &v : inputs) MESSAGE("video input: " << v.friendly_name << " | " << v.device_path);
  for (const auto &v : inputs) CHECK_FALSE(v.friendly_name.empty());
  const auto usb = win::depz_usb_devices();
  for (const auto &u : usb)
    MESSAGE("DEPZ USB device: " << u.name.value_or("<none>") << " | " << u.usb_serial.value_or("<none>") << " | " << u.vid
                                << ":" << u.pid);
  for (const auto &u : usb) CHECK(u.vid == "1bcf");
  // the listing on top (camera_listing): every DEPZ camera listed, its os_id names its own input
  for (const auto &c : depz::platform::list_attached()) {
    MESSAGE("listed: " << c.name << " " << c.serial << " | " << c.usb_serial.value_or("<none>"));
    CHECK(win::video_input_of(c.os_id).friendly_name == c.device);
  }
  // every input resolves from its os_id; a stale index or name is camera_not_found
  for (size_t i = 0; i < inputs.size(); i++)
    CHECK(win::video_input_of(win::encode_os_id(static_cast<int>(i), 0, inputs[i].friendly_name)).device_path ==
          inputs[i].device_path);
  try {
    (void)win::video_input_of(win::encode_os_id(static_cast<int>(inputs.size()), 0, "DEPZ None"));
    FAIL("resolved a camera that is not there");
  } catch (const depz::detail::DepzError &e) {
    CHECK(e.code() == DEPZ_E_CAMERA_NOT_FOUND);
  }
}
#endif

#if defined(_WIN32)
// the system's headers after ours (windows_com.hpp's rule): IAMVideoProcAmp / IAMCameraControl
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <strmif.h>

namespace {
// How many of IAMVideoProcAmp and IAMCameraControl the source gives by QueryInterface.
int live_has_interfaces(IUnknown *source) {
  int n = 0;
  IAMVideoProcAmp *amp = nullptr;
  if (SUCCEEDED(source->QueryInterface(IID_IAMVideoProcAmp, reinterpret_cast<void **>(&amp))) && amp) {
    n++;
    amp->Release();
  }
  IAMCameraControl *cc = nullptr;
  if (SUCCEEDED(source->QueryInterface(IID_IAMCameraControl, reinterpret_cast<void **>(&cc))) && cc) {
    n++;
    cc->Release();
  }
  return n;
}
}  // namespace
#endif

#if defined(_WIN32)
namespace {
// The request of DEPZ_TEST_CAMERA_WINDOWS_MODE ("MJPG,2560,720,30") for the
// first DEPZ camera a test may open (live_camera.hpp); none without the variable.
std::optional<depz::platform::StreamRequest> live_request() {
  const char *mode = std::getenv("DEPZ_TEST_CAMERA_WINDOWS_MODE");
  if (mode == nullptr || !*mode) return std::nullopt;
  char fourcc[8] = {};
  int w = 0, h = 0;
  double fps = 0;
  REQUIRE(std::sscanf(mode, "%4[A-Z0-9],%d,%d,%lf", fourcc, &w, &h, &fps) == 4);
  depz::platform::StreamRequest r;
  for (const auto &c : depz::platform::list_attached())
    if (r.os_id.empty() && live_refusal(c).empty()) r.os_id = c.os_id;
  REQUIRE_FALSE(r.os_id.empty());
  r.fourcc = fourcc;
  r.width = w;
  r.height = h;
  r.fps = fps;
  return r;
}
// DEPZ_TEST_CAMERA_WINDOWS_EXPECT: "" (a short stream), "permission" (the
// privacy switch is off: the open is refused), "stopped" (the camera is taken
// away while it streams: capture_stopped)
std::string live_expect() {
  const char *e = std::getenv("DEPZ_TEST_CAMERA_WINDOWS_EXPECT");
  return e ? e : "";
}
}  // namespace

TEST_CASE("Windows: every attached USB video input is found again by its port (read only)") {
#if defined(_WIN32)
  const auto inputs = win::video_inputs();
  int found = 0;
  for (size_t i = 0; i < inputs.size(); i++) {
    const auto node = win::instance_id_of_device_path(inputs[i].device_path);
    const auto port = node ? win::usb_port_of_node(*node) : std::nullopt;
    MESSAGE("input " << i << " '" << inputs[i].friendly_name << "' node " << node.value_or("-") << " port "
                     << port.value_or("-"));
    if (!port) continue;
    const auto back = win::input_on_port(inputs, *port, win::usb_port_of_node);
    REQUIRE(back);
    const auto id = win::decode_os_id(back->os_id);
    CHECK(id.enum_index <= static_cast<int>(i));  // this input, or an earlier one of the same USB device
    CHECK(win::usb_port_of_node(*win::instance_id_of_device_path(inputs[static_cast<size_t>(id.enum_index)].device_path)) ==
          port);
    found++;
  }
  MESSAGE(found << " of " << inputs.size() << " inputs on a USB port");
  CHECK_FALSE(win::input_on_port(inputs, "PCIROOT(0)#PCI(9999)#USBROOT(0)#USB(99)", win::usb_port_of_node));
#endif
}

TEST_CASE("Windows: privacy off - camera_permission_denied, reason windows_privacy (DEPZ_TEST_CAMERA_WINDOWS_EXPECT)") {
  if (!std::getenv("DEPZ_TEST_CAMERA_WINDOWS_MODE") || live_expect() != "permission") return;
  const auto r = live_request();
  const auto t0 = std::chrono::steady_clock::now();
  try {
    (void)depz::platform::open_capture_stream(*r);
    FAIL("the stream opened with the privacy switch off");
  } catch (const depz::detail::DepzError &e) {
    MESSAGE("privacy: " << std::string(e.what()) << " " << e.details() << " after "
                        << std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() << " s");
    CHECK(e.code() == DEPZ_E_CAMERA_PERMISSION_DENIED);
    CHECK(e.details().find("windows_privacy") != std::string::npos);
  }
}

TEST_CASE("Windows: the camera taken away while it streams - capture_stopped (DEPZ_TEST_CAMERA_WINDOWS_EXPECT)") {
  if (!std::getenv("DEPZ_TEST_CAMERA_WINDOWS_MODE") || live_expect() != "stopped") return;
  const auto r = live_request();
  auto s = depz::platform::open_capture_stream(*r);
  int frames = 0;
  const auto t0 = std::chrono::steady_clock::now();
  try {
    while (std::chrono::steady_clock::now() - t0 < std::chrono::seconds(90)) {
      if (s->next(1000)) frames++;
    }
    FAIL("the stream did not stop in 90 s");
  } catch (const depz::detail::DepzError &e) {
    MESSAGE("stopped after " << frames << " frames: " << std::string(e.what()) << " " << e.details());
    CHECK(e.code() == DEPZ_E_CAPTURE_STOPPED);
    CHECK(frames > 0);
  }
}

TEST_CASE("Windows: a short stream from the first DEPZ camera (DEPZ_TEST_CAMERA_WINDOWS_MODE)") {
  if (!std::getenv("DEPZ_TEST_CAMERA_WINDOWS_MODE") || !live_expect().empty()) return;
  auto r = *live_request();
  const std::string fourcc = r.fourcc;
  const int w = r.width, h = r.height;
  const auto t0 = std::chrono::steady_clock::now();
  auto s = depz::platform::open_capture_stream(r);
  const double open_s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  CHECK(s->fourcc() == r.fourcc);
  CHECK(std::string(s->clock_domain()) == "windows_dshow");
  int frames = 0;
  int64_t first_ts = 0, last_ts = 0;
  size_t bytes = 0;
  int no_soi = 0;
  const auto t1 = std::chrono::steady_clock::now();
  while (frames < 60) {
    auto f = s->next(2000);
    REQUIRE(f);
    REQUIRE(f->ts_ns);
    if (frames == 0) first_ts = *f->ts_ns;
    CHECK(*f->ts_ns >= last_ts);
    last_ts = *f->ts_ns;
    if (fourcc == "MJPG") {
      REQUIRE(f->payload.size() > 4);
      const bool soi = static_cast<unsigned char>(f->payload[0]) == 0xFF &&
                       static_cast<unsigned char>(f->payload[1]) == 0xD8;  // a JPEG's SOI
      if (!soi && frames == 0) {
        std::string head;
        char hx[4];
        for (size_t k = 0; k < 32 && k < f->payload.size(); k++) {
          std::snprintf(hx, sizeof hx, "%02x ", static_cast<unsigned char>(f->payload[k]));
          head += hx;
        }
        const size_t at = f->payload.find("\xFF\xD8\xFF");
        MESSAGE("the first frame does not start with an SOI: " << head << "; the first SOI at "
                                                                 << (at == std::string::npos ? -1 : static_cast<long long>(at)));
      }
      if (!soi) no_soi++;
    } else {
      CHECK(f->payload.size() >= static_cast<size_t>(w) * h * 2);
    }
    bytes += f->payload.size();
    frames++;
  }
  CHECK(no_soi == 0);
  const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now() - t1).count();
  MESSAGE("open " << open_s << " s; " << frames << " frames in " << wall << " s (" << (frames - 1) / wall
                  << " fps by arrival, " << (frames - 1) * 1e9 / static_cast<double>(last_ts - first_ts)
                  << " by the stream's times); " << bytes / frames << " bytes a frame");
  // a second open of the same camera in this process while it streams:
  // camera_busy (after the retries), and the first stream goes on
  try {
    auto again = depz::platform::open_capture_stream(r);
    FAIL("a second open of a streaming camera succeeded");
  } catch (const depz::detail::DepzError &e) {
    MESSAGE("second open: " << std::string(e.what()) << " " << e.details());
    CHECK(e.code() == DEPZ_E_CAMERA_BUSY);
  }
  int after = 0;
  for (int i = 0; i < 10; i++)
    if (s->next(1000)) after++;
  CHECK(after >= 5);
  s->close();
  CHECK_FALSE(s->next(10));  // closed: nothing more
  // a mode the camera does not send
  r.width = 123;
  try {
    (void)depz::platform::open_capture_stream(r);
    FAIL("opened a mode that is not offered");
  } catch (const depz::detail::DepzError &e) {
    CHECK(e.code() == DEPZ_E_MODE_NOT_OFFERED);
  }
}

TEST_CASE("Windows: the camera's controls source, while it streams too (DEPZ_TEST_CAMERA_WINDOWS_EXPECT=controls)") {
  if (!std::getenv("DEPZ_TEST_CAMERA_WINDOWS_MODE") || live_expect() != "controls") return;
  const auto r = *live_request();
  // read only: the interfaces are taken, nothing is set
  auto source = win::open_media_source(r.os_id);
  REQUIRE(source->unknown() != nullptr);
  CHECK(live_has_interfaces(source->unknown()) == 2);
  // the stream opens while the controls source is open, and streams
  auto s = depz::platform::open_capture_stream(r);
  int frames = 0;
  for (int i = 0; i < 20; i++)
    if (s->next(2000)) frames++;
  CHECK(frames >= 10);
  // a second controls source while both are open
  auto again = win::open_media_source(r.os_id);
  CHECK(live_has_interfaces(again->unknown()) == 2);
  again.reset();
  int after = 0;
  for (int i = 0; i < 10; i++)
    if (s->next(1000)) after++;
  CHECK(after >= 5);
  MESSAGE("controls source: " << frames << " frames with it open, " << after << " after a second one closed");
  s->close();
  source.reset();
  // an os_id whose camera is not there
  try {
    (void)win::open_media_source(win::encode_os_id(99, 0, "DEPZ Nothing"));
    FAIL("opened a camera that is not there");
  } catch (const depz::detail::DepzError &e) {
    CHECK(e.code() == DEPZ_E_CAMERA_NOT_FOUND);
  }
}
#endif
