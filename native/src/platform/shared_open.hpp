// SPDX-License-Identifier: Apache-2.0
//
// Devices the system opens once, in the same program too (macOS: IOUSBHostDevice): everyone who
// takes a key shares the open device, and the last to leave closes it. Closing and opening are done
// under one lock, so a new open never meets a close under way. Python: platform/darwin.py _HostDevice.
//
// Internal: never installed.
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <utility>

namespace depz::platform {

template <class Device>
class SharedOpen {
 public:
  // The open device `key`, opened with open() (a unique_ptr; it may throw) when nobody has it.
  template <class Open>
  std::shared_ptr<Device> take(uint64_t key, Open &&open) {
    std::lock_guard<std::recursive_mutex> lock(mu_);
    auto it = open_.find(key);
    if (it == open_.end()) it = open_.emplace(key, Entry{std::unique_ptr<Device>(open()), 0}).first;
    it->second.users++;
    return std::shared_ptr<Device>(it->second.device.get(), [this, key](Device *) { leave(key); });
  }

 private:
  struct Entry {
    std::unique_ptr<Device> device;
    int users;
  };
  void leave(uint64_t key) {
    std::lock_guard<std::recursive_mutex> lock(mu_);
    const auto it = open_.find(key);
    if (it != open_.end() && --it->second.users == 0) open_.erase(it);
  }
  std::recursive_mutex mu_;  // take: without memory for its pointer the deleter runs under it
  std::map<uint64_t, Entry> open_;
};

}  // namespace depz::platform
