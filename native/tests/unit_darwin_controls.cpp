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

#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "common/abi.hpp"
#include "platform/camera_controls.hpp"
#include "platform/darwin_controls.hpp"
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
  for (const auto code : {DEPZ_E_UNAVAILABLE, DEPZ_E_IO_ERROR}) {
    auto h = uvc_controls_or_degraded(throws(code), true);
    REQUIRE(h != nullptr);
    CHECK_FALSE(h->get("pan_absolute").has_value());
    CHECK_FALSE(h->set("pan_absolute", 0));
  }
  auto first = uvc_controls_or_degraded(throws(DEPZ_E_CAMERA_NOT_FOUND), false);  // no serial: degraded
  CHECK_FALSE(first->get("gain").has_value());
  UsbDevice dev;
  auto ok = uvc_controls_or_degraded(
      [&]() -> std::unique_ptr<UvcTransfer> { return std::make_unique<UsbRequestTransfer>(dev.fn()); }, true);
  CHECK(ok->set("gain", 3));
  CHECK(ok->get("gain") == 3);
}
