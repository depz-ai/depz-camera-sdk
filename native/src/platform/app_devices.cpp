// SPDX-License-Identifier: Apache-2.0
//
// App-provided USB cameras and camera events (app_devices.hpp; the reference's
// cameras/app_devices.py).
#include "platform/app_devices.hpp"

#ifndef DEPZ_USBFS_TEST_SEAM
#define DEPZ_USBFS_TEST_SEAM 0  // as platform/usbfs.cpp
#endif

#include <algorithm>

#include <nlohmann/json.hpp>

#include "cameras/resolve.hpp"
#include "common/abi.hpp"

namespace depz::platform {

namespace {

using json = nlohmann::json;

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

bool is_space(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

void say(const AppDevices::Log &log, depz_log_level level, const std::string &msg) {
  if (log) log(level, msg);
}

void say_drops(const AppDevices::Log &log, const std::vector<size_t> &drops) {
  for (size_t so_far : drops)
    say(log, DEPZ_LOG_WARNING, "camera events: the queue is full (" + std::to_string(AppDevices::kQueueMax) + "); " +
                                   std::to_string(so_far) + " dropped so far");
}

}  // namespace

AppDevices &process_app_devices() {
  static AppDevices &set = *new AppDevices();
  return set;
}

bool same_serial_text(std::string_view have, std::string_view want) {
  while (!want.empty() && is_space(want.front())) want.remove_prefix(1);
  while (!want.empty() && is_space(want.back())) want.remove_suffix(1);
  if (have.size() != want.size()) return false;
  for (size_t i = 0; i < have.size(); i++)
    if (lower(have[i]) != lower(want[i])) return false;
  return true;
}

void AppDevices::post(depz_camera_event_kind kind, const ListedCamera &camera, std::vector<size_t> &drops) {
  if (events_.size() >= kQueueMax) {
    if (taken_ <= oldest()) drops.push_back(++dropped_);
    events_.pop_front();
  }
  events_.push_back(CameraEvent{kind, camera});
  next_++;
  changed_.notify_all();
}

ListedCamera AppDevices::add(ListedCamera listed, std::shared_ptr<void> hold, Alive alive, const Log &log) {
  if (listed.serial.empty())
    throw depz::detail::DepzError(
        DEPZ_E_UNRECOGNISED_CAMERA,
        "the camera " + (listed.name.empty() ? listed.os_id : listed.name) + " shows no serial that can be read",
        json{{"serial", ""}, {"name", listed.name}, {"usb_serial", listed.usb_serial.value_or("")}}.dump());
  const depz::cameras::DeviceFacts facts{listed.serial, listed.name,   listed.label,
                                         listed.usb_serial, listed.vid, listed.pid};
  if (auto refused = depz::cameras::refuse_identity(facts))
    if (refused->code != DEPZ_E_LEGACY_CAMERA)  // an old camera is listed: it needs an update
      throw depz::detail::DepzError(refused->code, refused->message, refused->details);
  listed.accessible = true;
  listed.app_provided = true;
  listed.device = listed.os_id;
  const ListedCamera shown = listed;
  std::vector<Entry> released;  // dropped outside the lock (a handle's last release closes a descriptor)
  std::vector<size_t> drops;
  {
    std::lock_guard<std::mutex> g(mu_);
    std::optional<ListedCamera> same;
    for (auto it = entries_.begin(); it != entries_.end(); ++it)
      if (it->listed.os_id == listed.os_id) {
        same = it->listed;
        released.push_back(std::move(*it));
        entries_.erase(it);
        break;
      }
    bool replaced = false;
    if (same && !same_serial_text(same->serial, listed.serial)) {  // another camera had this node
      post(DEPZ_CAMERA_EVENT_DETACHED, *same, drops);
      replaced = true;
    }
    for (auto it = entries_.begin(); it != entries_.end();) {
      if (same_serial_text(it->listed.serial, listed.serial)) {
        post(DEPZ_CAMERA_EVENT_DETACHED, it->listed, drops);
        released.push_back(std::move(*it));
        it = entries_.erase(it);
        replaced = true;
      } else {
        ++it;
      }
    }
    entries_.push_back(Entry{listed, std::move(hold), std::move(alive)});
    if (!same || replaced) {
      post(DEPZ_CAMERA_EVENT_ATTACHED, shown, drops);
    } else if (same->serial != shown.serial || same->name != shown.name) {
      post(DEPZ_CAMERA_EVENT_DETACHED, *same, drops);
      post(DEPZ_CAMERA_EVENT_ATTACHED, shown, drops);
    }
  }
  say_drops(log, drops);
  say(log, DEPZ_LOG_INFO, "camera " + shown.serial + " added by the program (" + shown.os_id + ")");
  return shown;
}

bool AppDevices::remove(std::string_view serial, const Log &log) {
  std::optional<Entry> gone;
  std::vector<size_t> drops;
  {
    std::lock_guard<std::mutex> g(mu_);
    for (auto it = entries_.begin(); it != entries_.end(); ++it)
      if (same_serial_text(it->listed.serial, serial)) {
        post(DEPZ_CAMERA_EVENT_DETACHED, it->listed, drops);
        gone = std::move(*it);
        entries_.erase(it);
        break;
      }
  }
  if (!gone) return false;
  say_drops(log, drops);
  say(log, DEPZ_LOG_INFO, "camera " + gone->listed.serial + " removed by the program");
  return true;
}

void AppDevices::prune(const Log &log) {
  std::vector<Entry> look;
  {
    std::lock_guard<std::mutex> g(mu_);
    look = entries_;
  }
  // the devices are asked outside the lock (a USB request)
  look.erase(std::remove_if(look.begin(), look.end(), [](const Entry &e) { return !e.alive || e.alive(); }), look.end());
  if (look.empty()) return;
  std::vector<Entry> released;
  std::vector<std::string> serials;
  std::vector<size_t> drops;
  {
    std::lock_guard<std::mutex> g(mu_);
    for (auto it = entries_.begin(); it != entries_.end();) {
      // the handle too: another camera may have been added at this node since
      const bool gone = std::any_of(look.begin(), look.end(), [&](const Entry &e) {
        return e.listed.os_id == it->listed.os_id && e.hold == it->hold;
      });
      if (gone) {
        post(DEPZ_CAMERA_EVENT_DETACHED, it->listed, drops);
        serials.push_back(it->listed.serial);
        released.push_back(std::move(*it));
        it = entries_.erase(it);
      } else {
        ++it;
      }
    }
  }
  say_drops(log, drops);
  for (const std::string &s : serials) say(log, DEPZ_LOG_INFO, "camera " + s + " is gone (unplugged)");
}

std::vector<AppDevices::Held> AppDevices::listed(const Log &log) {
  {
    std::lock_guard<std::mutex> g(mu_);
    if (entries_.empty()) return {};
  }
  prune(log);
  std::lock_guard<std::mutex> g(mu_);
  std::vector<Held> out;
  for (const Entry &e : entries_) out.push_back(Held{e.listed, e.hold});
  return out;
}

std::optional<CameraEvent> AppDevices::wait(Reader &reader, int32_t wait_ms, const Log &log) {
  using clock = std::chrono::steady_clock;
  const std::optional<clock::time_point> end =
      wait_ms < 0 ? std::nullopt : std::optional<clock::time_point>(clock::now() + std::chrono::milliseconds(wait_ms));
  uint64_t missed = 0;
  {
    std::lock_guard<std::mutex> g(mu_);
    if (!reader.started) {
      reader.started = true;
      reader.next = taken_;
    }
    // what another reader took and this one did not in time (what nobody took: say_drops)
    if (reader.next < oldest() && reader.next < taken_) missed = std::min(oldest(), taken_) - reader.next;
  }
  if (missed != 0)
    say(log, DEPZ_LOG_WARNING, "camera events: this context missed " + std::to_string(missed) + "; the newest " +
                                   std::to_string(kQueueMax) + " are kept");
  for (;;) {
    {
      std::unique_lock<std::mutex> g(mu_);
      auto take = [&]() -> std::optional<CameraEvent> {
        reader.next = std::max(reader.next, oldest());
        if (reader.next == next_) return std::nullopt;
        CameraEvent e = events_[static_cast<size_t>(reader.next - oldest())];
        taken_ = std::max(taken_, ++reader.next);
        return e;
      };
      if (auto e = take()) return e;
      const clock::time_point now = clock::now();
      if (end && now >= *end) return std::nullopt;
      const bool watching = !entries_.empty();
      if (!watching && !end) {
        changed_.wait(g, [&] { return reader.next < next_ || !entries_.empty(); });
      } else {
        clock::time_point until = end ? *end : now + gone_check;
        if (watching) until = std::min(until, now + gone_check);
        changed_.wait_until(g, until, [&] { return reader.next < next_; });
      }
      if (auto e = take()) return e;
    }
    prune(log);
  }
}

size_t AppDevices::dropped() const {
  std::lock_guard<std::mutex> g(mu_);
  return dropped_;
}

#if DEPZ_USBFS_TEST_SEAM
void AppDevices::clear() {
  std::vector<Entry> released;  // outside the lock
  std::lock_guard<std::mutex> g(mu_);
  released.swap(entries_);
  events_.clear();
  taken_ = next_;
  dropped_ = 0;
}
#endif

std::vector<ListedCamera> merge_listing(std::vector<ListedCamera> system, const std::vector<AppDevices::Held> &apps) {
  if (apps.empty()) return system;
  std::vector<ListedCamera> out;
  for (ListedCamera &c : system) {
    bool both = false;
    for (const AppDevices::Held &a : apps)
      if (c.os_id == a.listed.os_id || (!c.serial.empty() && same_serial_text(c.serial, a.listed.serial))) {
        both = true;
        break;
      }
    if (!both) out.push_back(std::move(c));
  }
  for (const AppDevices::Held &a : apps) out.push_back(a.listed);
  return out;
}

}  // namespace depz::platform
