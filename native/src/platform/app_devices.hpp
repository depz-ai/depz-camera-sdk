// SPDX-License-Identifier: Apache-2.0
//
// App-provided USB cameras and camera events (open; docs/architecture/app-usb-cameras.md): the
// port of the reference's cameras/app_devices.py. A program that cannot list the system's
// cameras (an Android app) hands the context the usbfs descriptors it opened
// (depz_usb_device_add); depz_list_cameras, depz_scan_cameras and depz_find_camera then list
// them after the system's cameras, in the order they were added.
//
// Outside the library a camera is named only by its serial (owner rule SC-11): a device whose
// serial cannot be read is never added, so every entry and every event has one. Inside, the
// set is keyed by the device node, which never leaves the library. One device per serial: the
// same serial at another node replaces the earlier entry (DETACHED, then ATTACHED).
//
// The set holds each device's handle (`hold`: platform/usbfs's UsbCamera, the descriptor's
// duplicate) and asks `alive` whether the device is still there (false once it answers
// ENODEV). The parity test (tests/parity/usbfs.cpp, contracts/usbfs/vectors.json app_devices)
// drives it with stand-ins for both. Events are pulled (c_api.md section 5.2): wait().
//
// Internal: never installed. Every system (the logic); the descriptors are Linux's and
// Android's (src/base/cameras.cpp).
#pragma once

#include <depz/depz.h>

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "platform/camera_listing.hpp"

namespace depz::platform {

struct CameraEvent {
  depz_camera_event_kind kind;
  ListedCamera camera;
};

class AppDevices {
 public:
  static constexpr size_t kQueueMax = 64;  // the most events that wait
  using Alive = std::function<bool()>;
  // A record for the context's log (depz_camera_sdk.cameras.app_devices).
  using Log = std::function<void(depz_log_level, const std::string &)>;

  explicit AppDevices(Log log = {}) : log_(std::move(log)) {}

  // Takes `listed` (the device's own listing: os_id its node, from its descriptors) into the
  // set with its handle. Throws DepzError, keeping nothing (the caller's hold is its last):
  // unrecognised_camera (no serial; another DEPZ form), invalid_serial. An old camera
  // (legacy_camera) is added. Returns the entry as the listing shows it.
  ListedCamera add(ListedCamera listed, std::shared_ptr<void> hold, Alive alive);
  // Forgets the entry of this serial (letter case and the spaces around it ignored).
  bool remove(std::string_view serial);
  // Drops the entries whose device is gone (DETACHED each).
  void prune();

  struct Held {
    ListedCamera listed;
    std::shared_ptr<void> hold;
  };
  // The entries still there (after prune), in the order they were added.
  std::vector<Held> listed();

  // The next event within wait_ms (-1: no limit; 0: what is queued), or none. While it waits
  // the entries are pruned every gone_check.
  std::optional<CameraEvent> wait(int32_t wait_ms);
  size_t dropped() const;

  std::chrono::milliseconds gone_check{1000};

 private:
  struct Entry {
    ListedCamera listed;
    std::shared_ptr<void> hold;
    Alive alive;
  };
  // Queues an event (mu_ held). A drop is noted in `drops` (the count so far) and logged by
  // say_drops once mu_ is released: the log callback is the program's code, which may call back
  // into this set (depz_list_cameras, depz_usb_device_remove, depz_camera_event_wait).
  void post(depz_camera_event_kind kind, const ListedCamera &camera, std::vector<size_t> &drops);
  void say_drops(const std::vector<size_t> &drops) const;  // mu_ released
  void say(depz_log_level level, const std::string &msg) const;  // mu_ released

  Log log_;
  mutable std::mutex mu_;
  std::condition_variable changed_;
  std::vector<Entry> entries_;  // in the order they were added
  std::deque<CameraEvent> events_;
  size_t dropped_ = 0;
};

// The listing of a context: the system's devices, then the app-provided ones; a device both
// listed and added (the same node or the same serial) appears once, as app-provided.
std::vector<ListedCamera> merge_listing(std::vector<ListedCamera> system, const std::vector<AppDevices::Held> &apps);

// Letter case ignored (ASCII), the spaces around `want` ignored.
bool same_serial_text(std::string_view have, std::string_view want);

}  // namespace depz::platform
