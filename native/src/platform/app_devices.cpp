// SPDX-License-Identifier: Apache-2.0
//
// App-provided USB cameras and camera events (app_devices.hpp; the reference's
// cameras/app_devices.py).
#include "platform/app_devices.hpp"

#include <algorithm>

#include <nlohmann/json.hpp>

#include "cameras/resolve.hpp"
#include "common/abi.hpp"

namespace depz::platform {

namespace {

using json = nlohmann::json;

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }

bool is_space(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }

}  // namespace

bool same_serial_text(std::string_view have, std::string_view want) {
  while (!want.empty() && is_space(want.front())) want.remove_prefix(1);
  while (!want.empty() && is_space(want.back())) want.remove_suffix(1);
  if (have.size() != want.size()) return false;
  for (size_t i = 0; i < have.size(); i++)
    if (lower(have[i]) != lower(want[i])) return false;
  return true;
}

void AppDevices::say(depz_log_level level, const std::string &msg) const {
  if (log_) log_(level, msg);
}

void AppDevices::post(depz_camera_event_kind kind, const ListedCamera &camera, std::vector<size_t> &drops) {
  if (events_.size() >= kQueueMax) {
    events_.pop_front();
    dropped_++;
    drops.push_back(dropped_);
  }
  events_.push_back(CameraEvent{kind, camera});
  changed_.notify_all();
}

void AppDevices::say_drops(const std::vector<size_t> &drops) const {
  for (size_t so_far : drops)
    say(DEPZ_LOG_WARNING, "camera events: the queue is full (" + std::to_string(kQueueMax) + "); " +
                              std::to_string(so_far) + " dropped so far");
}

ListedCamera AppDevices::add(ListedCamera listed, std::shared_ptr<void> hold, Alive alive) {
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
  say_drops(drops);
  say(DEPZ_LOG_INFO, "camera " + shown.serial + " added by the program (" + shown.os_id + ")");
  return shown;
}

bool AppDevices::remove(std::string_view serial) {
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
  say_drops(drops);
  say(DEPZ_LOG_INFO, "camera " + gone->listed.serial + " removed by the program");
  return true;
}

void AppDevices::prune() {
  std::vector<std::pair<std::string, Alive>> look;
  {
    std::lock_guard<std::mutex> g(mu_);
    for (const Entry &e : entries_) look.emplace_back(e.listed.os_id, e.alive);
  }
  std::vector<std::string> gone_nodes;
  for (auto &[node, alive] : look)  // the devices are asked outside the lock (a USB request)
    if (alive && !alive()) gone_nodes.push_back(node);
  if (gone_nodes.empty()) return;
  std::vector<Entry> released;
  std::vector<std::string> serials;
  std::vector<size_t> drops;
  {
    std::lock_guard<std::mutex> g(mu_);
    for (auto it = entries_.begin(); it != entries_.end();) {
      if (std::find(gone_nodes.begin(), gone_nodes.end(), it->listed.os_id) != gone_nodes.end()) {
        post(DEPZ_CAMERA_EVENT_DETACHED, it->listed, drops);
        serials.push_back(it->listed.serial);
        released.push_back(std::move(*it));
        it = entries_.erase(it);
      } else {
        ++it;
      }
    }
  }
  say_drops(drops);
  for (const std::string &s : serials) say(DEPZ_LOG_INFO, "camera " + s + " is gone (unplugged)");
}

std::vector<AppDevices::Held> AppDevices::listed() {
  {
    std::lock_guard<std::mutex> g(mu_);
    if (entries_.empty()) return {};
  }
  prune();
  std::lock_guard<std::mutex> g(mu_);
  std::vector<Held> out;
  for (const Entry &e : entries_) out.push_back(Held{e.listed, e.hold});
  return out;
}

std::optional<CameraEvent> AppDevices::wait(int32_t wait_ms) {
  using clock = std::chrono::steady_clock;
  const std::optional<clock::time_point> end =
      wait_ms < 0 ? std::nullopt : std::optional<clock::time_point>(clock::now() + std::chrono::milliseconds(wait_ms));
  for (;;) {
    {
      std::unique_lock<std::mutex> g(mu_);
      auto take = [&]() -> std::optional<CameraEvent> {
        if (events_.empty()) return std::nullopt;
        CameraEvent e = std::move(events_.front());
        events_.pop_front();
        return e;
      };
      if (auto e = take()) return e;
      const clock::time_point now = clock::now();
      if (end && now >= *end) return std::nullopt;
      const bool watching = !entries_.empty();
      if (!watching && !end) {
        changed_.wait(g, [&] { return !events_.empty() || !entries_.empty(); });
      } else {
        clock::time_point until = end ? *end : now + gone_check;
        if (watching) until = std::min(until, now + gone_check);
        changed_.wait_until(g, until, [&] { return !events_.empty(); });
      }
      if (auto e = take()) return e;
    }
    prune();
  }
}

size_t AppDevices::dropped() const {
  std::lock_guard<std::mutex> g(mu_);
  return dropped_;
}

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
