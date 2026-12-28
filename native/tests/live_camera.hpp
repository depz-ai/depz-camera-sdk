// SPDX-License-Identifier: Apache-2.0
// A live test's camera named by its place (a node, an index), not by its serial: who it is, from the
// system's list (nothing is opened), and why no test may open it (test_camera.hpp's rule).
#pragma once

#include <string>
#include <vector>

#include "platform/camera_listing.hpp"
#include "test_camera.hpp"

// "" for a camera a test may open. One without a serial could be anybody's: refused.
inline std::string live_refusal(const depz::platform::ListedCamera &c) {
  if (no_test_may_touch(c.serial.c_str()) || no_test_may_touch(c.label.c_str()) ||
      no_test_may_touch(c.usb_serial.value_or("").c_str()))
    return "no test may touch this camera";
  return c.serial.empty() ? "this camera tells no serial" : "";
}
inline std::string live_refusal(const std::vector<depz::platform::ListedCamera> &attached, const std::string &os_id) {
  for (const auto &c : attached)
    if (c.os_id == os_id) return live_refusal(c);
  return "no attached DEPZ camera is " + os_id;
}
