// SPDX-License-Identifier: Apache-2.0
//
// Windows: one request to a camera at a time. Every read and write of a control and every
// request of the camera's clock (the closed part's command_clock) is sent under the lock of
// the camera's USB port, one per process; Windows' own order is not relied on. A camera that
// does not answer holds only its own. Python: platform/windows.py request_gate.
//
// Internal: never installed.
#pragma once

#include <mutex>
#include <string>
#include <unordered_map>

namespace depz::platform {

// usb_port as the camera's listing names it. The lock is never destroyed: a request without
// an answer may outlive main.
inline std::mutex &request_gate(const std::string &usb_port) {
  static std::mutex *const mu = new std::mutex;
  static auto *const gates = new std::unordered_map<std::string, std::mutex>;
  std::string key = usb_port;
  for (char &c : key)
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
  std::lock_guard<std::mutex> lock(*mu);
  return (*gates)[key];  // a map's node stays where it is
}

}  // namespace depz::platform
