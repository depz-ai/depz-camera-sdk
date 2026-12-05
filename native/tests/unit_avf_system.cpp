// SPDX-License-Identifier: Apache-2.0
//
// macOS: the AVFoundation layer against the system itself, without a camera
// (a CI runner has none): listing opens no device and asks nothing; an os_id
// that names no device is refused before any capture. The permission prompt
// is never raised here (a runner cannot answer it): only when
// DEPZ_TEST_CAMERA_MAC names a camera ("<index>:none,fourcc,width,height,fps")
// is one opened and streamed for a moment, read only.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

#include "common/abi.hpp"
#include "platform/avf_rules.hpp"
#include "platform/avf_stream.hpp"
#include "platform/capture_stream.hpp"
#include "platform/darwin_registry.hpp"

using depz::detail::DepzError;

TEST_CASE("the video devices: listed without opening one, numbered from 0") {
  const auto devices = depz::platform::avf_video_devices();
  MESSAGE("AVFoundation video devices: " << devices.size());
  for (size_t i = 0; i < devices.size(); i++) {
    MESSAGE("  [" << devices[i].first << "] " << devices[i].second);
    CHECK(devices[i].first == static_cast<int>(i));
  }
}

TEST_CASE("the IORegistry's USB devices: read without opening one") {
  const auto reg = depz::platform::registry_usb_devices();
  MESSAGE("IOUSBHostDevice nodes: " << reg.size());
  for (const auto &d : reg)
    MESSAGE("  " << depz::platform::avf::usb_hex(d.vid.value_or(0)) << ":"
                 << depz::platform::avf::usb_hex(d.pid.value_or(0)) << " " << d.name.value_or("(no name)"));
  CHECK(depz::platform::avf::depz_usb_devices(reg, "1bcf").size() <= reg.size());
}

TEST_CASE("a device index past the list: camera_busy (FFmpeg's invalid index), after the permission") {
  const char *spec = std::getenv("DEPZ_TEST_CAMERA_MAC");
  if (spec == nullptr || *spec == '\0') {
    MESSAGE("DEPZ_TEST_CAMERA_MAC not set: no open tried (it may raise the permission prompt)");
    return;
  }
  depz::platform::StreamRequest r;
  r.os_id = "999:none";
  r.width = 640;
  r.height = 480;
  try {
    depz::platform::AvfStream s(r);
    FAIL("opened");
  } catch (const DepzError &e) {
    CHECK((e.code() == DEPZ_E_CAMERA_BUSY || e.code() == DEPZ_E_CAMERA_PERMISSION_DENIED));
  }
}

TEST_CASE("a camera's stream: the first frames, timed, of the format detected") {
  const char *spec = std::getenv("DEPZ_TEST_CAMERA_MAC");
  if (spec == nullptr || *spec == '\0') return;
  std::vector<std::string> f;
  std::stringstream ss(spec);
  for (std::string part; std::getline(ss, part, ',');) f.push_back(part);
  REQUIRE(f.size() == 5);
  depz::platform::StreamRequest r;
  r.os_id = f[0];
  r.fourcc = f[1];
  r.width = std::stoi(f[2]);
  r.height = std::stoi(f[3]);
  r.fps = std::stod(f[4]);
  depz::platform::AvfStream s(r);
  MESSAGE("the camera sends " << s.fourcc() << " for " << r.fourcc);
  int frames = 0;
  int64_t last = -1;
  for (int i = 0; i < 100 && frames < 30; i++) {
    auto fr = s.next(200);
    if (!fr || fr->payload.empty()) continue;
    frames++;
    REQUIRE(fr->ts_ns.has_value());
    CHECK(*fr->ts_ns > last);
    last = *fr->ts_ns;
    if (s.fourcc() == "YUYV") CHECK(s.trim_payload(fr->payload).size() == static_cast<size_t>(r.width) * r.height * 2);
    if (s.fourcc() == "MJPG") CHECK(static_cast<unsigned char>(fr->payload[0]) == 0xFF);
  }
  CHECK(frames >= 20);
  s.close();
}
