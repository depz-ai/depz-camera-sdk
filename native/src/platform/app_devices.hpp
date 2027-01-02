// SPDX-License-Identifier: Apache-2.0
//
// App-provided USB cameras and camera events (open; docs/architecture/app-usb-cameras.md): the
// port of the reference's cameras/app_devices.py. A program that cannot list the system's
// cameras (an Android app) hands the library the usbfs descriptors it opened
// (depz_usb_device_add); depz_list_cameras, depz_scan_cameras and depz_find_camera then list
// them after the system's cameras, in the order they were added.
//
// One set for the process (process_app_devices), not one per context: a program's new settings
// are a new context, and its cameras must not go with the old one. The set knows no context: each
// call brings the log it speaks to, and a context's place in the events is its
// CameraEventReader (common/context.hpp), which the set only looks at while it is alive.
//
// Outside the library a camera is named only by its serial (owner rule SC-11): a device whose
// serial cannot be read is never added, so every entry and every event has one. Inside, the
// set is keyed by the device node, which never leaves the library. One device per serial: the
// same serial at another node replaces the earlier entry (DETACHED, then ATTACHED).
//
// The set holds each device's handle (`hold`: platform/usbfs's UsbCamera, the descriptor's
// duplicate) and asks `alive` whether the device is still there (false once it answers
// ENODEV). Its one lock (mu_) guards everything here, the readers too. It is taken last and alone:
// no other lock is taken, no device is asked, no handle is released and no log is called under it.
// The parity test (tests/parity/usbfs.cpp, contracts/usbfs/vectors.json app_devices)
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

#include "common/context.hpp"
#include "platform/camera_listing.hpp"

namespace depz::platform {

struct CameraEvent {
  depz_camera_event_kind kind;
  ListedCamera camera;
};

class AppDevices {
 public:
  static constexpr size_t kQueueMax = 64;  // the newest events, which are kept
  using Alive = std::function<bool()>;
  // The log of the context whose call this is (depz_camera_sdk.cameras.app_devices): used in the
  // call, never kept.
  using Log = std::function<void(depz_log_level, const std::string &)>;
  using Reader = depz::detail::CameraEventReader;

  // Takes `listed` (the device's own listing: os_id its node, from its descriptors) into the
  // set with its handle. Throws DepzError, keeping nothing (the caller's hold is its last):
  // unrecognised_camera (no serial; another DEPZ form), invalid_serial. An old camera
  // (legacy_camera) is added. Returns the entry as the listing shows it.
  ListedCamera add(ListedCamera listed, std::shared_ptr<void> hold, Alive alive, const Log &log);
  // Forgets the entry of this serial (letter case and the spaces around it ignored).
  bool remove(std::string_view serial, const Log &log);
  // Drops the entries whose device is gone (DETACHED each).
  void prune(const Log &log);

  struct Held {
    ListedCamera listed;
    std::shared_ptr<void> hold;
  };
  // The entries still there (after prune), in the order they were added.
  std::vector<Held> listed(const Log &log);

  // The reader's next event within wait_ms (-1: no limit; 0: what is there), or none. Its first
  // wait puts it behind the newest event any reader has taken; from then on it gets every event.
  // While it waits the entries are pruned every gone_check.
  std::optional<CameraEvent> wait(Reader &reader, int32_t wait_ms, const Log &log);
  size_t dropped() const;  // events no reader had taken when they fell out of the newest kQueueMax
  // TESTS ONLY, defined in a build of the tests alone (DEPZ_USBFS_TEST_SEAM, as usbfs::testing):
  // no camera and no event, as in a program that has just started.
  void clear();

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
  uint64_t oldest() const { return next_ - events_.size(); }  // the number of events_.front() (mu_ held)

  mutable std::mutex mu_;
  std::condition_variable changed_;
  std::vector<Entry> entries_;  // in the order they were added
  std::deque<CameraEvent> events_;  // the newest, each with its number: oldest() and on
  uint64_t next_ = 0;               // the number of the next event
  uint64_t taken_ = 0;              // behind the newest event a reader has taken
  size_t dropped_ = 0;
};

// The set of this process. Never destroyed: a thread may wait on it while the program ends.
AppDevices &process_app_devices();

// The listing of a context: the system's devices, then the app-provided ones; a device both
// listed and added (the same node or the same serial) appears once, as app-provided.
std::vector<ListedCamera> merge_listing(std::vector<ListedCamera> system, const std::vector<AppDevices::Held> &apps);

// Letter case ignored (ASCII), the spaces around `want` ignored.
bool same_serial_text(std::string_view have, std::string_view want);

}  // namespace depz::platform
