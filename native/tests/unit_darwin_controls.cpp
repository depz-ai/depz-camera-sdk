// SPDX-License-Identifier: Apache-2.0
//
// macOS's camera controls apart from the system, on stand-ins (every system):
// the transfer over a DarwinUsb-shaped control function, the opening rule
// (Python: _DarwinCameraControls.__init__: a serial not on USB raises, any
// other failure is a degraded handle), and the correction's four storage
// controls written, the handle closed, a new one opened, read back bit-exact
// (the range edges of layout 2: pan / tilt multiples of 3600 over 20 signed
// bits, focus 2 << 12 | ty, zoom the 16-bit check).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <cstring>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "common/abi.hpp"
#include "platform/camera_controls.hpp"
#include "platform/darwin_controls.hpp"
#include "platform/shared_open.hpp"
#include "platform/uvc_controls.hpp"

using namespace depz::platform;
using depz::detail::DepzError;

namespace {

// A device behind DarwinUsb::control: a GET fills data with size bytes (the
// register, zero-padded, as IOUSBHost's buffer of wLength), a SET keeps the
// first size bytes of data. `fail`: the system refuses every request.
struct UsbDevice {
  std::map<std::pair<uint16_t, uint16_t>, std::string> regs;
  int requests = 0, released = 0;
  bool fail = false;
  bool short_answer = false;  // a GET hands back fewer bytes than asked

  UsbControlFn fn() {
    return [this](uint8_t bm, uint8_t, uint16_t wv, uint16_t wi, std::string &data, uint16_t size) {
      requests++;
      if (fail) return false;
      if (bm == kUvcSet) {
        std::string v = data.substr(0, size);
        v.resize(size, '\0');
        regs[{wv, wi}] = v;
        return true;
      }
      const auto it = regs.find({wv, wi});
      std::string v = it == regs.end() ? std::string() : it->second;
      v.resize(size, '\0');
      data = short_answer ? v.substr(0, size / 2) : v;
      return true;
    };
  }
  std::unique_ptr<CameraControls> open() {
    return std::make_unique<UvcControls>(std::make_unique<UsbRequestTransfer>(fn(), [this] { released++; }));
  }
};

}  // namespace

TEST_CASE("darwin transfer: a GET answers size bytes, a SET answers empty, a refusal none") {
  UsbDevice dev;
  UsbRequestTransfer t(dev.fn());
  const std::string two("\x34\x12", 2);
  CHECK(t.control(kUvcSet, kSetCur, 0x0200, 0x0200, 2, &two) == std::string());
  CHECK(t.control(kUvcGet, kGetCur, 0x0200, 0x0200, 2, nullptr) == two);
  dev.short_answer = true;
  CHECK_FALSE(t.control(kUvcGet, kGetCur, 0x0200, 0x0200, 2, nullptr).has_value());
  dev.short_answer = false;
  dev.fail = true;
  CHECK_FALSE(t.control(kUvcGet, kGetCur, 0x0200, 0x0200, 2, nullptr).has_value());
  CHECK_FALSE(t.control(kUvcSet, kSetCur, 0x0200, 0x0200, 2, &two).has_value());
  UsbRequestTransfer none(UsbControlFn{});
  CHECK_FALSE(none.control(kUvcGet, kGetCur, 0x0200, 0x0200, 2, nullptr).has_value());
}

TEST_CASE("darwin transfer: a GET answer is the bytes the device sent, never the zero-padded buffer") {
  const char buf[4] = {'\x34', '\x12', '\0', '\0'};
  // two of four bytes transferred: two bytes, which UsbRequestTransfer refuses as short
  CHECK(usb_control_answer(kUvcGet, "", buf, 4, 2) == std::string("\x34\x12", 2));
  CHECK(usb_control_answer(kUvcGet, "", buf, 4, 4) == std::string(buf, 4));
  CHECK(usb_control_answer(kUvcGet, "", buf, 4, 9) == std::string(buf, 4));  // never past the buffer
  CHECK(usb_control_answer(kUvcSet, "ab", buf, 4, 2) == "ab");
  const char *b = buf;
  UsbRequestTransfer t([b](uint8_t bm, uint8_t, uint16_t, uint16_t, std::string &data, uint16_t size) {
    data = usb_control_answer(bm, data, b, size, size / 2);  // the device answers half
    return true;
  });
  CHECK_FALSE(t.control(kUvcGet, kGetCur, 0x0200, 0x0200, 4, nullptr).has_value());
}

TEST_CASE("darwin controls: the correction's storage controls survive a close and a new handle, bit-exact") {
  UsbDevice dev;
  dev.regs[{0x0d00, 0x0100}] = std::string(8, '\0');  // pan / tilt as after a flash
  // layout 2's range edges and a few values between (pan, tilt, focus, zoom)
  const std::vector<std::vector<int64_t>> cases = {
      {0, 0, 0x2000, 217},                              // a zero correction
      {9442800, -737244000, 0x200c, 49121},             // a small one
      {3600 * 524287, 3600 * -524288, 0x27ff, 0xffff},  // the edges: 20 signed bits, ty +2047
      {3600 * -524288, 3600 * 524287, 0x2801, 0},       // ty -2047
      {-3600, 3600, 0x2fff, 1}};
  for (const auto &c : cases) {
    CAPTURE(c[0]);
    {
      auto h = dev.open();
      CHECK(h->set("pan_absolute", c[0]));
      CHECK(h->set("tilt_absolute", c[1]));
      CHECK(h->set("focus_absolute", c[2]));
      CHECK(h->set("zoom_absolute", c[3]));  // the check last, as the store writes it
      h->close();
    }
    auto h = dev.open();
    CHECK(h->get("pan_absolute") == c[0]);
    CHECK(h->get("tilt_absolute") == c[1]);
    CHECK(h->get("focus_absolute") == c[2]);
    CHECK(h->get("zoom_absolute") == c[3]);
  }
  // values a storage control cannot carry are refused, the device unchanged
  auto h = dev.open();
  const int before = dev.requests;
  CHECK_FALSE(h->set("focus_absolute", 65536));
  CHECK_FALSE(h->set("zoom_absolute", -1));
  CHECK(dev.requests == before);
  CHECK(h->get("zoom_absolute") == 1);
}

TEST_CASE("darwin controls: close gives the device back once; a closed handle answers none / false") {
  UsbDevice dev;
  auto h = dev.open();
  CHECK(h->set("gain", 7));
  h->close();
  CHECK(dev.released == 1);
  CHECK_FALSE(h->get("gain").has_value());
  CHECK_FALSE(h->set("gain", 8));
  h.reset();
  CHECK(dev.released == 1);
  {
    auto g = dev.open();
  }  // dropped without close: given back too
  CHECK(dev.released == 2);
}

TEST_CASE("darwin opening rule: a serial not on USB raises; any other failure is a degraded handle") {
  auto throws = [](depz_status code) {
    return [code]() -> std::unique_ptr<UvcTransfer> { throw DepzError(code, "stand-in"); };
  };
  CHECK_THROWS_AS(uvc_controls_or_degraded(throws(DEPZ_E_CAMERA_NOT_FOUND), true), DepzError);
  std::vector<int> pauses;
  const auto pause = [&](int ms) { pauses.push_back(ms); };
  for (const auto code : {DEPZ_E_UNAVAILABLE, DEPZ_E_IO_ERROR}) {
    pauses.clear();
    auto h = uvc_controls_or_degraded(throws(code), true, pause);
    REQUIRE(h != nullptr);
    CHECK_FALSE(h->get("pan_absolute").has_value());
    CHECK_FALSE(h->set("pan_absolute", 0));
    // io_error (the device opened by another program) tried again after every pause; others not
    CHECK(pauses.size() == (code == DEPZ_E_IO_ERROR ? std::size(kOpenRetryMs) : 0u));
  }
  auto first = uvc_controls_or_degraded(throws(DEPZ_E_CAMERA_NOT_FOUND), false);  // no serial: degraded
  CHECK_FALSE(first->get("gain").has_value());
  UsbDevice dev;
  auto ok = uvc_controls_or_degraded(
      [&]() -> std::unique_ptr<UvcTransfer> { return std::make_unique<UsbRequestTransfer>(dev.fn()); }, true);
  CHECK(ok->set("gain", 3));
  CHECK(ok->get("gain") == 3);
}

TEST_CASE("darwin opening rule: a degraded handle is told once, with the open's last failure (log_events.json)") {
  // the reference's _DarwinCameraControls warns "native UVC controls unavailable: ..." once per
  // open; the native SDK said nothing (F-mac-19 follow-up): its source logs what this tells
  std::vector<std::string> told;
  const auto degraded = [&](const std::string &why) { told.push_back(why); };
  const auto no_pause = [](int) {};
  int tries = 0;
  auto busy = [&]() -> std::unique_ptr<UvcTransfer> {
    tries++;
    throw DepzError(DEPZ_E_IO_ERROR, "the device is opened by another program");
  };
  auto h = uvc_controls_or_degraded(busy, true, no_pause, degraded);
  CHECK_FALSE(h->get("gain").has_value());
  CHECK(tries == static_cast<int>(std::size(kOpenRetryMs)) + 1);  // every retry made, then one word of it
  REQUIRE(told.size() == 1);
  CHECK(told[0].find("the device is opened by another program") != std::string::npos);
  // opened: nothing told (also after a retry)
  told.clear();
  UsbDevice dev;
  int calls = 0;
  auto second = uvc_controls_or_degraded(
      [&]() -> std::unique_ptr<UvcTransfer> {
        if (calls++ == 0) throw DepzError(DEPZ_E_IO_ERROR, "busy for a moment");
        return std::make_unique<UsbRequestTransfer>(dev.fn());
      },
      true, no_pause, degraded);
  CHECK(second->set("gain", 3));
  CHECK(told.empty());
  // a serial not on USB is raised, not a degraded handle: nothing told
  CHECK_THROWS_AS(uvc_controls_or_degraded(
                      []() -> std::unique_ptr<UvcTransfer> { throw DepzError(DEPZ_E_CAMERA_NOT_FOUND, "no such"); },
                      true, no_pause, degraded),
                  DepzError);
  CHECK(told.empty());
}

TEST_CASE("darwin opening rule: the device opened by another program for a moment is opened again (F-mac-19)") {
  // IOUSBHost lets one program open the camera at a time: a stream that started while
  // another process scanned the cameras (~40 ms) ran with a degraded handle, every
  // control write refused. Python: test_platform.py's
  // test_macos_controls_open_again_while_another_program_holds_the_camera.
  for (const size_t busy : {size_t{0}, size_t{1}, size_t{5}, size_t{6}}) {
    UsbDevice dev;
    size_t tries = 0;
    std::vector<int> pauses;
    auto h = uvc_controls_or_degraded(
        [&]() -> std::unique_ptr<UvcTransfer> {
          if (++tries <= busy) throw DepzError(DEPZ_E_IO_ERROR, "IOUSBHostDevice open failed (stand-in)");
          return std::make_unique<UsbRequestTransfer>(dev.fn());
        },
        true, [&](int ms) { pauses.push_back(ms); });
    const bool opened = busy <= std::size(kOpenRetryMs);
    CHECK(h->set("gain", 5) == opened);
    CHECK(tries == std::min(busy + 1, std::size(kOpenRetryMs) + 1));
    CHECK(pauses == std::vector<int>(std::begin(kOpenRetryMs), std::begin(kOpenRetryMs) + (tries - 1)));
  }
  int total = 0;
  for (const int ms : kOpenRetryMs) total += ms;
  CHECK(total < 2000);  // a camera never opened costs under 2 s
}

TEST_CASE("a device the system opens once is shared, and closed by the last to leave") {
  struct Device {
    int &open;
    explicit Device(int &o) : open(o) { open++; }
    ~Device() { open--; }
  };
  int open = 0, opens = 0;
  SharedOpen<Device> all;
  const auto make = [&] {
    CHECK(open == 0);  // never a second one, nor one while the other closes
    opens++;
    return std::make_unique<Device>(open);
  };
  auto a = all.take(7, make), b = all.take(7, make);
  CHECK((a.get() == b.get() && opens == 1));
  a.reset();
  CHECK(open == 1);
  b.reset();
  CHECK(open == 0);
  CHECK_THROWS_AS(all.take(7, []() -> std::unique_ptr<Device> { throw 1; }), int);
  const auto c = all.take(7, make);  // a refused open leaves nothing behind
  CHECK((open == 1 && opens == 2));
}
