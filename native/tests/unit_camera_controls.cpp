// SPDX-License-Identifier: Apache-2.0
//
// The camera controls' rules apart from the system, on stand-ins (no device):
// DirectShow's value and auto flag kept independent as on V4L2 (Python:
// tests/test_windows_control_flags.py, the same cases), the storage controls'
// scaling, the control table's Windows and UVC columns.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cstring>
#include <map>
#include <memory>
#include <stdexcept>
#include <tuple>
#include <vector>

#include "common/abi.hpp"
#include "platform/camera_controls.hpp"
#include "platform/dshow_controls.hpp"
#include "platform/uvc_controls.hpp"
#include "sources/observed_writes.hpp"

using depz::platform::DshowControls;
using depz::platform::DshowPropertySet;
using depz::platform::kCcExposure;
using depz::platform::kVpaWhiteBalance;

namespace {

constexpr int32_t AUTO = depz::platform::kDshowFlagAuto, MANUAL = depz::platform::kDshowFlagManual;
constexpr int32_t BRIGHTNESS = 0;

// A DirectShow property set: per property a value and a flag, and every Set as
// it was handed (the device's view) - a UVC driver that honours lValue even with
// the AUTO flag. Shared with the test after the handle takes its own pointer.
struct Property {
  std::map<int32_t, std::pair<int32_t, int32_t>> values;
  std::vector<std::tuple<int32_t, int32_t, int32_t>> sets;
  bool broken = false, silent = false;
};

struct StandIn final : DshowPropertySet {
  std::shared_ptr<Property> p;
  explicit StandIn(std::shared_ptr<Property> q) : p(std::move(q)) {}
  std::pair<int32_t, int32_t> get(int32_t prop) override {
    if (p->silent) throw depz::detail::DepzError(DEPZ_E_TIMEOUT, "no answer", "{}");
    if (p->broken || !p->values.count(prop)) throw std::runtime_error("E_PROP_ID_UNSUPPORTED");
    return p->values.at(prop);
  }
  void set(int32_t prop, int32_t value, int32_t flags) override {
    if (p->silent) throw depz::detail::DepzError(DEPZ_E_TIMEOUT, "no answer", "{}");
    if (p->broken) throw std::runtime_error("E_FAIL");
    p->sets.emplace_back(prop, value, flags);
    p->values[prop] = {value, flags};
  }
};

struct Handle {
  std::shared_ptr<Property> cc = std::make_shared<Property>(), vpa = std::make_shared<Property>();
  std::unique_ptr<DshowControls> h;
  Handle(std::pair<int32_t, int32_t> exposure = {-6, AUTO}, std::pair<int32_t, int32_t> white_balance = {4600, AUTO},
         std::pair<int32_t, int32_t> brightness = {0, MANUAL}) {
    cc->values[kCcExposure] = exposure;
    vpa->values[kVpaWhiteBalance] = white_balance;
    vpa->values[BRIGHTNESS] = brightness;
    h = std::make_unique<DshowControls>(std::make_unique<StandIn>(vpa), std::make_unique<StandIn>(cc));
  }
};

std::tuple<int32_t, int32_t, int32_t> S(int32_t p, int32_t v, int32_t f) { return {p, v, f}; }

}  // namespace

TEST_CASE("a write behind a request without an answer throws, a read has no value") {
  Handle t({-6, MANUAL});
  t.cc->silent = true;
  CHECK_THROWS_AS(t.h->set("exposure", -8), depz::detail::DepzError);
  CHECK_THROWS_AS(t.h->set("auto_exposure", 3), depz::detail::DepzError);
  CHECK_FALSE(t.h->get("exposure"));
  t.cc->silent = false;
  CHECK(t.h->set("exposure", -8));
}

TEST_CASE("an exposure written while auto is on is refused, and auto stays") {
  Handle t;
  CHECK_FALSE(t.h->set("exposure", -8));  // as V4L2's EACCES
  CHECK(t.cc->sets.empty());              // nothing reached the device
  CHECK(t.h->get("auto_exposure") == 3);
  CHECK(t.h->get("exposure") == -6);
}

TEST_CASE("an exposure set and restored in manual keeps manual") {
  Handle t({-5, MANUAL});
  CHECK(t.h->set("exposure", -7));
  CHECK(t.h->get("exposure") == -7);
  CHECK(t.h->set("exposure", -5));
  CHECK(t.h->get("exposure") == -5);
  CHECK(t.h->get("auto_exposure") == 1);
  REQUIRE(t.cc->sets.size() == 2);
  for (const auto &s : t.cc->sets) CHECK(std::get<2>(s) == MANUAL);
}

TEST_CASE("auto exposure off and on keeps the value; never 0 with the AUTO flag") {
  Handle t({-6, AUTO});
  CHECK(t.h->set("auto_exposure", 1));
  CHECK(t.h->get("auto_exposure") == 1);
  CHECK(t.h->get("exposure") == -6);
  CHECK(t.h->set("auto_exposure", 3));
  CHECK(t.h->get("auto_exposure") == 3);
  CHECK(t.cc->sets == std::vector{S(kCcExposure, -6, MANUAL), S(kCcExposure, -6, AUTO)});
  CHECK(t.h->set("auto_exposure", 1));
  CHECK(t.h->get("exposure") == -6);
}

TEST_CASE("a save and restore of the exposure leaves the mode as it was") {
  for (int32_t mode : {AUTO, MANUAL}) {
    CAPTURE(mode);
    Handle t({-6, mode});
    const auto saved = t.h->get("exposure");
    REQUIRE(saved.has_value());
    t.h->set("exposure", *saved + 1);
    t.h->set("exposure", *saved);
    CHECK(t.cc->values[kCcExposure] == std::make_pair(-6, mode));
  }
}

TEST_CASE("the white balance's value and mode are independent") {
  Handle t({-6, AUTO}, {4600, AUTO});
  CHECK_FALSE(t.h->set("white_balance", 5000));
  CHECK(t.h->get("white_balance_auto") == 1);
  CHECK(t.h->get("white_balance") == 4600);
  CHECK(t.h->set("white_balance_auto", 0));
  CHECK(t.h->get("white_balance") == 4600);
  CHECK(t.h->set("white_balance", 5000));
  CHECK(t.h->set("white_balance", 4600));
  CHECK(t.h->get("white_balance_auto") == 0);
  CHECK(t.h->set("white_balance_auto", 1));
  CHECK(t.h->get("white_balance_auto") == 1);
  CHECK(t.vpa->values[kVpaWhiteBalance] == std::make_pair(4600, AUTO));
  for (const auto &s : t.vpa->sets) CHECK(s != S(kVpaWhiteBalance, 0, AUTO));
}

TEST_CASE("a setting without an auto mode is written as before") {
  Handle t;
  CHECK(t.h->set("brightness", 3));
  CHECK(t.h->get("brightness") == 3);
  CHECK(t.vpa->sets == std::vector{S(BRIGHTNESS, 3, MANUAL)});
}

TEST_CASE("the storage controls: always MANUAL, pan / tilt by 3600, never refused for an auto flag") {
  Handle t;
  t.cc->values[0] = {64, AUTO};  // pan, as Windows hands it (÷ 3600); a flag the storage ignores
  t.cc->values[6] = {8193, AUTO};  // focus
  CHECK(t.h->get("pan_absolute") == 64 * 3600);
  CHECK(t.h->set("pan_absolute", -3600));
  CHECK(t.h->set("focus_absolute", 12286));
  CHECK_FALSE(t.h->set("tilt_absolute", 1800));  // not a multiple: would not arrive unchanged
  CHECK_FALSE(t.h->set("pan_absolute", INT64_C(3600) * 3000000000));  // beyond a LONG
  CHECK(t.cc->sets == std::vector{S(0, -1, MANUAL), S(6, 12286, MANUAL)});
  CHECK(t.h->get("pan_absolute") == -3600);
}

// The four values of a stored correction through one handle and back through a handle opened later; focus_auto is
// the focus property's flag alone: switched, it leaves the stored value.
TEST_CASE("the storage controls: every value written is read by the next handle; focus_auto keeps the focus value") {
  Handle t;
  for (const int32_t prop : {0, 1, 3, 6}) t.cc->values[prop] = {0, MANUAL};  // pan, tilt, zoom, focus
  const std::vector<std::pair<std::string, int64_t>> four{
      {"pan_absolute", -3600 * 517}, {"tilt_absolute", 3600 * 31}, {"zoom_absolute", 16383}, {"focus_absolute", 8193}};
  for (const auto &[name, v] : four) CHECK(t.h->set(name, v));
  t.h->close();
  t.h = std::make_unique<DshowControls>(std::make_unique<StandIn>(t.vpa), std::make_unique<StandIn>(t.cc));
  const auto all_there = [&] {
    for (const auto &[name, v] : four) {
      CAPTURE(name);
      CHECK(t.h->get(name) == v);
    }
  };
  all_there();
  t.cc->values[6].second = AUTO;
  CHECK(t.h->get("focus_auto") == 1);
  CHECK(t.h->set("focus_auto", 0));
  CHECK(t.cc->sets.back() == S(6, 8193, MANUAL));
  CHECK(t.h->get("focus_auto") == 0);
  all_there();
}

TEST_CASE("unknown names, a missing interface, a failing call, close") {
  Handle t;
  CHECK_FALSE(t.h->get("no_such_control").has_value());
  CHECK_FALSE(t.h->set("no_such_control", 1));
  CHECK_FALSE(t.h->get("power_line_frequency").has_value());  // without the driver's own properties
  t.vpa->broken = true;
  CHECK_FALSE(t.h->get("brightness").has_value());
  CHECK_FALSE(t.h->set("brightness", 1));
  CHECK_FALSE(t.h->set("white_balance_auto", 0));
  DshowControls no_cc(std::make_unique<StandIn>(t.cc), nullptr);  // only IAMVideoProcAmp
  CHECK_FALSE(no_cc.get("exposure").has_value());
  CHECK_FALSE(no_cc.set("auto_exposure", 1));
  t.h->close();
  CHECK_FALSE(t.h->get("auto_exposure").has_value());
  CHECK_FALSE(t.h->set("auto_exposure", 3));
}

// The firmware's fault (Varius, Minima, Clarity): switched from manual to automatic the picture keeps
// the manual exposure in steady light, until the mains filter is written, with the value it has.
TEST_CASE("Windows: the camera's automatic is woken by the mains filter written after it") {
  using depz::platform::KsVideoProcAmp;
  for (const char *after : {"power_line_frequency", static_cast<const char *>(nullptr)}) {
    auto vpa = std::make_shared<Property>(), cc = std::make_shared<Property>();
    cc->values[kCcExposure] = {-10, MANUAL};
    int32_t held = 1;
    int brightness = 3;  // of the manual exposure; the automatic's is 100
    DshowControls h(std::make_unique<StandIn>(vpa), std::make_unique<StandIn>(cc),
                    std::make_unique<depz::platform::KsPropertySet>([&](KsVideoProcAmp &d) {
                      if (d.type == 1) {
                        d.value = held;
                      } else {
                        held = d.value;
                        if (cc->values.at(kCcExposure).second == AUTO) brightness = 100;
                      }
                    }));
    depz::sources::ObservedWrites with;
    with.after_automatic = after;
    CHECK(depz::sources::set_observed(h, with, "auto_exposure", 3.0, 3));
    CHECK(h.get("auto_exposure") == 3);
    CHECK(brightness == (after != nullptr ? 100 : 3));
    CHECK(held == 1);
  }
}

TEST_CASE("the mains filter is the driver's own property: KSPROPERTY_VIDEOPROCAMP_S as it is in memory") {
  using depz::platform::KsVideoProcAmp;
  auto vpa = std::make_shared<Property>(), cc = std::make_shared<Property>();
  int32_t held = 1;
  bool refused = false, silent = false;
  std::vector<uint32_t> types;
  DshowControls h(std::make_unique<StandIn>(vpa), std::make_unique<StandIn>(cc),
                  std::make_unique<depz::platform::KsPropertySet>([&](KsVideoProcAmp &d) {
                    if (silent) throw depz::detail::DepzError(DEPZ_E_TIMEOUT, "no answer", "{}");
                    if (refused) throw std::runtime_error("E_PROP_SET_UNSUPPORTED");
                    unsigned char raw[40];
                    REQUIRE(sizeof d == sizeof raw);
                    std::memcpy(raw, &d, sizeof raw);
                    // the set's GUID, the id 13, at 16 and 20; the value at 24
                    const unsigned char head[20] = {0x60, 0x33, 0xe1, 0xc6, 0xac, 0x30, 0xd0, 0x11, 0xa1, 0x8c,
                                                    0x00, 0xa0, 0xc9, 0x11, 0x89, 0x56, 13,   0,    0,    0};
                    CHECK(std::memcmp(raw, head, sizeof head) == 0);
                    types.push_back(d.type);
                    if (d.type == 1) d.value = held;
                    else {
                      CHECK(raw[20] == 2);
                      CHECK(d.flags == static_cast<uint32_t>(MANUAL));
                      std::memcpy(&held, raw + 24, sizeof held);
                    }
                  }));
  CHECK(h.get("power_line_frequency") == 1);
  CHECK(h.set("power_line_frequency", 2));
  CHECK(held == 2);
  CHECK(h.get("power_line_frequency") == 2);
  CHECK(types == std::vector<uint32_t>{1, 2, 1});
  CHECK((vpa->sets.empty() && cc->sets.empty()));
  CHECK_FALSE(h.set("power_line_frequency", INT64_C(1) << 40));
  refused = true;
  CHECK_FALSE(h.get("power_line_frequency").has_value());
  CHECK_FALSE(h.set("power_line_frequency", 1));
  refused = false, silent = true;  // behind a request without an answer
  CHECK_THROWS_AS(h.set("power_line_frequency", 1), depz::detail::DepzError);
  silent = false;
  CHECK(held == 2);
  h.close();
  CHECK_FALSE(h.get("power_line_frequency").has_value());
  CHECK_FALSE(h.set("power_line_frequency", 1));
}

TEST_CASE("the control table's Windows and UVC columns (control_table.py)") {
  using depz::platform::control_row;
  const auto *pan = control_row("pan_absolute");
  REQUIRE(pan != nullptr);
  CHECK(std::string(pan->dshow) == "cc");
  CHECK(pan->dshow_property == 0);
  CHECK(pan->windows_scaled);
  CHECK(pan->half == 0);
  CHECK(control_row("tilt_absolute")->half == 4);
  CHECK((pan->uvc_interface == 0 && pan->uvc_entity == 1));  // the camera terminal
  const auto *gain = control_row("gain");
  CHECK((std::string(gain->dshow) == "vpa" && gain->dshow_property == 9 && gain->half == -1));
  CHECK((gain->uvc_interface == 0 && gain->uvc_entity == 2));  // the processing unit
  CHECK(control_row("auto_exposure")->dshow_property == -1);
  CHECK_FALSE(control_row("zoom_absolute")->windows_scaled);
}

// ---- raw UVC requests (Python: platform.darwin _DarwinCameraControls) ----

namespace {

// A device's controls by (wValue, wIndex): what a GET_CUR answers, and every
// request as it was sent.
struct UvcDevice {
  std::map<std::pair<uint16_t, uint16_t>, std::string> regs;
  std::vector<std::tuple<uint8_t, uint8_t, uint16_t, uint16_t, uint16_t, std::string>> sent;
  bool fail = false;
};

struct UvcStandIn final : depz::platform::UvcTransfer {
  std::shared_ptr<UvcDevice> d;
  explicit UvcStandIn(std::shared_ptr<UvcDevice> x) : d(std::move(x)) {}
  std::optional<std::string> control(uint8_t bm, uint8_t b, uint16_t wv, uint16_t wi, uint16_t size,
                                     const std::string *payload) override {
    d->sent.emplace_back(bm, b, wv, wi, size, payload ? *payload : std::string());
    if (d->fail) return std::nullopt;
    if (bm == depz::platform::kUvcSet) {
      REQUIRE(payload != nullptr);
      CHECK(payload->size() == size);
      d->regs[{wv, wi}] = *payload;
      return std::string();
    }
    const auto it = d->regs.find({wv, wi});
    if (it == d->regs.end()) return std::nullopt;
    return it->second.substr(0, size);
  }
};

std::string bytes(std::initializer_list<int> b) {
  std::string s;
  for (int x : b) s.push_back(static_cast<char>(x));
  return s;
}

}  // namespace

TEST_CASE("UVC requests: wValue, wIndex, little-endian payloads at size and sign") {
  using namespace depz::platform;
  auto dev = std::make_shared<UvcDevice>();
  UvcControls h(std::make_unique<UvcStandIn>(dev));
  // brightness: processing unit 2 on interface 0, selector 0x02, 2 bytes signed
  CHECK(h.set("brightness", -3));
  REQUIRE(dev->sent.size() == 1);
  CHECK(dev->sent[0] == std::make_tuple(kUvcSet, kSetCur, uint16_t(0x0200), uint16_t(0x0200), uint16_t(2),
                                        bytes({0xfd, 0xff})));
  CHECK(h.get("brightness") == -3);
  CHECK(std::get<0>(dev->sent.back()) == kUvcGet);
  CHECK(std::get<1>(dev->sent.back()) == kGetCur);
  // exposure: camera terminal 1, selector 0x04, 4 bytes unsigned
  CHECK(h.set("exposure", 312));
  CHECK(dev->sent.back() == std::make_tuple(kUvcSet, kSetCur, uint16_t(0x0400), uint16_t(0x0100), uint16_t(4),
                                            bytes({0x38, 0x01, 0, 0})));
  // a value that does not fit is refused, nothing sent (OverflowError)
  const size_t n = dev->sent.size();
  CHECK_FALSE(h.set("contrast", -1));     // unsigned
  CHECK_FALSE(h.set("contrast", 65536));  // 2 bytes
  CHECK_FALSE(h.set("brightness", 32768));
  CHECK(h.set("brightness", -32768));
  CHECK(dev->sent.size() == n + 1);
  CHECK_FALSE(h.set("no_such_control", 1));
  CHECK_FALSE(h.get("no_such_control").has_value());
}

TEST_CASE("UVC auto exposure: the V4L2 menu over CT_AE_MODE's bitmap") {
  using namespace depz::platform;
  auto dev = std::make_shared<UvcDevice>();
  UvcControls h(std::make_unique<UvcStandIn>(dev));
  const int want[4] = {0x02, 0x01, 0x04, 0x08};
  for (int64_t v = 0; v < 4; v++) {
    CAPTURE(v);
    CHECK(h.set("auto_exposure", v));
    CHECK(std::get<5>(dev->sent.back()) == bytes({want[v]}));
    CHECK(std::get<3>(dev->sent.back()) == uint16_t(0x0100));  // the camera terminal
    CHECK(h.get("auto_exposure") == v);
  }
  CHECK_FALSE(h.set("auto_exposure", 4));
  dev->regs[{0x0200, 0x0100}] = bytes({0x10});  // a bitmap of no menu value: as it is
  CHECK(h.get("auto_exposure") == 0x10);
  CHECK(uvc_ae_to_v4l2(0x08) == 3);
  CHECK_FALSE(uvc_ae_to_v4l2(0x03).has_value());
}

TEST_CASE("UVC pan / tilt: one 8-byte control, the other half written back as read") {
  using namespace depz::platform;
  auto dev = std::make_shared<UvcDevice>();
  UvcControls h(std::make_unique<UvcStandIn>(dev));
  CHECK_FALSE(h.set("pan_absolute", 3600));  // nothing to read back: refused
  dev->regs[{0x0d00, 0x0100}] = bytes({0x00, 0x84, 0x03, 0x00, 0x20, 0x1c, 0x00, 0x00});  // 230400, 7200
  CHECK(h.get("pan_absolute") == 230400);
  CHECK(h.get("tilt_absolute") == 7200);
  CHECK(h.set("tilt_absolute", -7200));
  CHECK(dev->sent.back() == std::make_tuple(kUvcSet, kSetCur, uint16_t(0x0d00), uint16_t(0x0100), uint16_t(8),
                                            bytes({0x00, 0x84, 0x03, 0x00, 0xe0, 0xe3, 0xff, 0xff})));
  CHECK(h.get("pan_absolute") == 230400);
  CHECK(h.get("tilt_absolute") == -7200);
  CHECK_FALSE(h.set("pan_absolute", INT64_C(1) << 31));  // not a signed 32-bit half
  // the other storage controls are requests of their own
  CHECK(h.set("zoom_absolute", 46457));
  CHECK(dev->sent.back() == std::make_tuple(kUvcSet, kSetCur, uint16_t(0x0b00), uint16_t(0x0100), uint16_t(2),
                                            bytes({0x79, 0xb5})));
}

TEST_CASE("UVC: a failing transfer, a short answer, no transfer, close") {
  using namespace depz::platform;
  auto dev = std::make_shared<UvcDevice>();
  dev->regs[{0x0200, 0x0200}] = bytes({0x05});  // short: brightness is 2 bytes
  UvcControls h(std::make_unique<UvcStandIn>(dev));
  CHECK_FALSE(h.get("brightness").has_value());
  dev->fail = true;
  CHECK_FALSE(h.set("brightness", 1));
  CHECK_FALSE(h.get("tilt_absolute").has_value());
  UvcControls none(nullptr);
  CHECK_FALSE(none.get("gain").has_value());
  CHECK_FALSE(none.set("gain", 1));
  h.close();
  dev->fail = false;
  const size_t n = dev->sent.size();
  CHECK_FALSE(h.set("brightness", 1));
  CHECK(dev->sent.size() == n);
}

TEST_CASE("uvc_pack / uvc_unpack") {
  using depz::platform::uvc_pack;
  using depz::platform::uvc_unpack;
  CHECK(uvc_pack(-1, 4, true) == bytes({0xff, 0xff, 0xff, 0xff}));
  CHECK(uvc_unpack(bytes({0xff, 0xff, 0xff, 0xff}), 4, true) == -1);
  CHECK(uvc_unpack(bytes({0xff, 0xff, 0xff, 0xff}), 4, false) == 4294967295);
  CHECK(uvc_pack(255, 1, false) == bytes({0xff}));
  CHECK_FALSE(uvc_pack(256, 1, false).has_value());
  CHECK_FALSE(uvc_pack(-129, 1, true).has_value());
  CHECK(uvc_pack(-128, 1, true) == bytes({0x80}));
}
