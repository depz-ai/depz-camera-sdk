// SPDX-License-Identifier: Apache-2.0
//
// The self-check's cameras: what the system lists (no device is opened), the DEPZ USB devices it does not
// (Linux), whether this user may open them, and what the SDK makes of each (depz_scan_cameras without the
// web: the name and the calibration record are read, no stream is opened, nothing is written into a camera).
#include "setup/check.hpp"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <sstream>
#include <thread>

#if defined(__linux__)
#include <grp.h>
#include <unistd.h>
#endif

#include "cameras/camera_models.hpp"
#include "cameras/name_rule.hpp"
#include "cameras/test_machine.hpp"
#include "common/abi.hpp"
#include "common/context.hpp"
#include "common/u8path.hpp"
#if defined(__linux__)
#include "platform/linux_enum.hpp"
#include "platform/usb_bus.hpp"
#endif

namespace depz::setup {

namespace fs = std::filesystem;
using nlohmann::json;

namespace {

constexpr auto kScanLimit = std::chrono::seconds(30);

std::string error_message() {
  depz_error_t e{};
  e.struct_size = sizeof e;
  depz_last_error(&e);
  return e.message;
}

std::string upper(std::string s) {
  for (char &c : s)
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
  return s;
}

std::string joined(const std::vector<std::string> &parts, const char *sep = ", ") {
  std::string out;
  for (const std::string &p : parts)
    if (!p.empty()) out += (out.empty() ? "" : sep) + p;
  return out;
}

struct Attached {
  std::string name, serial, device;
  int32_t accessible = -1;
};

bool list_attached(depz_context *ctx, std::vector<Attached> &out) {
  depz_attached_list *list = nullptr;
  if (depz_list_cameras(ctx, &list) != DEPZ_OK) return false;
  size_t n = 0;
  depz_attached_list_count(list, &n);
  for (size_t i = 0; i < n; i++) {
    depz_attached_camera_t c{};
    c.struct_size = sizeof c;
    if (depz_attached_list_at(list, i, &c) == DEPZ_OK) out.push_back({c.name, c.serial, c.device, c.accessible});
  }
  depz_attached_list_release(list);
  return true;
}

// ---- what the camera list does not have (Linux sysfs) ---------------------------------

struct Unlisted {
  std::string usb, port, product, manufacturer, serial;
  cameras::CameraIdentity identity;
  std::vector<std::string> drivers, nodes;  // of its video interfaces; a driver "": none bound
};

std::vector<Unlisted> unlisted_usb([[maybe_unused]] const std::vector<Attached> &listed) {
  std::vector<Unlisted> out;
#if defined(__linux__) && !defined(__ANDROID__)
  const char *test_sys = u8::getenv("DEPZ_TEST_SYSFS_ROOT");
  const bool own_tree = (test_sys != nullptr && *test_sys != '\0') || cameras::test_machine_root();
  const char *blocked = u8::getenv("DEPZ_TEST_NO_DEVICES");
  if (!own_tree && blocked != nullptr && *blocked != '\0' && std::string(blocked) != "0") return out;
  const fs::path root = test_sys != nullptr && *test_sys != '\0' ? u8::path(test_sys) / "bus/usb/devices"
                                                                 : u8::path(cameras::machine_path("/sys/bus/usb/devices"));
  const auto read = [](const fs::path &p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream text;
    if (in) text << in.rdbuf();
    return std::string(cameras::strip_text(text.str()));
  };
  const auto children = [](const fs::path &p) {
    std::vector<fs::path> v;
    std::error_code ec;
    for (fs::directory_iterator d(p, ec), end; !ec && d != end; d.increment(ec)) v.push_back(d->path());
    std::sort(v.begin(), v.end());
    return v;
  };
  const auto has = [&](const std::string &serial) {
    return !serial.empty() &&
           std::any_of(listed.begin(), listed.end(), [&](const Attached &c) { return c.serial == serial; });
  };
  for (const fs::path &dev : children(root)) {
    if (cameras::lower_text(read(dev / "idVendor")) != "1bcf") continue;
    Unlisted u;
    const std::string pid = cameras::lower_text(read(dev / "idProduct"));
    u.usb = "1bcf:" + pid;
    u.port = u8::str(dev.filename());
    u.product = read(dev / "product");
    u.manufacturer = read(dev / "manufacturer");
    u.serial = read(dev / "serial");
    std::string interface;  // old firmware may carry its name there only
    for (const fs::path &itf : children(dev)) {
      if (u8::str(itf.filename()).find(':') == std::string::npos) continue;
      if (interface.empty()) interface = read(itf / "interface");
      if (cameras::lower_text(read(itf / "bInterfaceClass")) != "0e") continue;
      std::error_code ec;
      const fs::path driver = fs::read_symlink(itf / "driver", ec);
      u.drivers.push_back(ec ? "" : u8::str(driver.filename()));
      for (const fs::path &node : children(itf / "video4linux"))
        if (u8::str(node.filename()).rfind("video", 0) == 0) u.nodes.push_back(u8::str(node.filename()));
    }
    const auto text = [](const std::string &s) { return s.empty() ? cameras::OptText() : cameras::OptText(s); };
    u.identity = cameras::camera_identity("1bcf", pid, text(interface), u.product, text(u.serial));
    if (has(u.serial) || has(u.identity.serial.value_or(""))) continue;
    if (std::any_of(listed.begin(), listed.end(), [&](const Attached &c) {
          return !c.serial.empty() &&
                 (u.product.find(c.serial) != std::string::npos || interface.find(c.serial) != std::string::npos);
        }))
      continue;
    out.push_back(std::move(u));
  }
#endif
  return out;
}

json facts_of(const Unlisted &u) {
  const auto text = [](const cameras::OptText &t) { return t ? json(*t) : json(nullptr); };
  return {{"usb", u.usb},
          {"port", u.port},
          {"product", u.product},
          {"manufacturer", u.manufacturer},
          {"serial", u.serial},
          {"kind", u.identity.kind},
          {"reason", u.identity.reason},
          {"legacy", u.identity.kind == "legacy"},
          {"display_name", text(u.identity.display_name)},
          {"camera_serial", text(u.identity.serial)},
          {"video_drivers", u.drivers},
          {"video_nodes", u.nodes}};
}

bool exists(const std::string &path) {
  std::error_code ec;
  return fs::exists(u8::path(cameras::machine_path(path)), ec);
}

// Why a camera of today, its identity intact, is not listed. Never a new firmware: the camera is fine.
void add_not_listed(const Unlisted &u, Report &report) {
  std::vector<std::string> here;
  for (const std::string &n : u.nodes)
    if (exists("/dev/" + n)) here.push_back("/dev/" + n);
  std::string code, why, fix;
  if (!here.empty()) {
    code = "not_listed";
    why = "its video device " + joined(here) + " is here, but the SDK's camera list does not have it";
    fix = "unplug and plug in the camera; if it stays, send the output of depz-camera check --json to DEPZ";
  } else if (std::find(u.drivers.begin(), u.drivers.end(), "usbfs") != u.drivers.end()) {
    code = "held_by_usbfs";
    why = "another program holds it through usbfs (a virtual machine's or an emulator's USB passthrough, or a "
          "libusb program)";
    fix = "close that program or detach the camera from the virtual machine / emulator";
  } else if (!u.drivers.empty() &&
             std::all_of(u.drivers.begin(), u.drivers.end(), [](const std::string &d) { return d.empty(); })) {
    code = "uvc_driver_not_bound";
    why = "the UVC video driver (uvcvideo) is not bound to it";
    fix = "sudo modprobe uvcvideo, then unplug and plug in the camera";
  } else {
    code = "not_visible_here";
    why = "its video device is not visible here (a container or sandbox without the camera's /dev/video* nodes and "
          "/sys/class/video4linux entries)";
    fix = "pass the camera's /dev/video* nodes and their /sys/class/video4linux entries into the container, or run "
          "this on the host";
  }
  const std::string who = joined({u.identity.display_name.value_or(""), u.identity.serial.value_or("")}, " ");
  report.add(DEPZ_CHECK_WARN, "camera_not_listed", code,
             (who.empty() ? "a DEPZ camera" : who) + " (" + u.usb + ", port " + u.port +
                 ") is attached and its identity is intact, but the SDK does not list it: " + why +
                 "; the SDK and the viewer cannot use it until they list it",
             fix);
}

// ---- access (Linux) ------------------------------------------------------------------

#if defined(__linux__) && !defined(__ANDROID__)
constexpr const char *kAccessFix = "sudo usermod -aG video $USER, then log out and in again";

std::optional<bool> in_video_group() {
  const group *g = getgrnam("video");
  if (g == nullptr) return std::nullopt;
  const gid_t video = g->gr_gid;
  if (getgid() == video) return true;
  std::vector<gid_t> mine(static_cast<size_t>(std::max(0, getgroups(0, nullptr))));
  const int n = getgroups(static_cast<int>(mine.size()), mine.data());
  return std::find(mine.begin(), mine.begin() + std::max(0, n), video) != mine.begin() + std::max(0, n);
}

void check_rule(Report &report) {
  const bool rule = exists("/etc/udev/rules.d/70-depz-camera.rules") ||
                    exists("/lib/udev/rules.d/70-depz-camera.rules") ||
                    exists("/usr/lib/udev/rules.d/70-depz-camera.rules");
  if (rule)
    report.add(DEPZ_CHECK_OK, "camera_rule", "", "udev rule 70-depz-camera.rules installed");
  else if (in_video_group() == false)
    report.add(DEPZ_CHECK_WARN, "camera_rule", "not_in_group",
               "this user is not in the 'video' group and the DEPZ camera rule is not installed: the camera may not "
               "open (desktop logins get access anyway)",
               kAccessFix);
  else
    report.add(DEPZ_CHECK_INFO, "camera_rule", "group", "access through the 'video' group (no DEPZ udev rule; not needed)");
}
#endif

#if defined(__linux__)
// Stereo cameras that share one USB 2 bus: each reserves half of it and a little more in every mode
// (3060 of 6000 bytes), so only one of them gives pictures at a time.
void check_bus(const std::vector<Attached> &attached, Report &report) {
  const char *test_sys = u8::getenv("DEPZ_TEST_SYSFS_ROOT");
  const std::string sys = test_sys != nullptr && *test_sys != '\0' ? test_sys : cameras::machine_path("/sys");
  std::map<std::string, std::vector<std::string>> on_link;
  for (const Attached &c : attached) {
    const cameras::CameraModel *model = cameras::camera_model_of_serial(c.serial);
    if (model == nullptr || model->mono) continue;
    if (const auto dir = platform::usb_device_dir(c.device, sys))
      on_link[platform::usb_link_of(fs::path(*dir).filename().string())].push_back(c.serial);
  }
  for (const auto &[link, serials] : on_link)
    if (serials.size() > 1)
      report.add(DEPZ_CHECK_WARN, "camera_bus", "shared",
                 joined(serials) + " share one USB bus (port " + link + "), which carries the pictures of one stereo camera at a time",
                 platform::usb_bus_advice());
}
#endif

// ---- what each camera is ---------------------------------------------------------------

struct Scanned {
  std::string name, serial, code, message;
  depz_camera_state state = DEPZ_CAMERA_UNUSABLE;
};

const char *state_word(depz_camera_state s) {
  switch (s) {
    case DEPZ_CAMERA_USABLE: return "usable";
    case DEPZ_CAMERA_NEEDS_UPDATE: return "needs_update";
    case DEPZ_CAMERA_BUSY: return "busy";
    default: return "unusable";
  }
}

struct Scan {
  std::mutex mutex;
  std::condition_variable done;
  bool finished = false;
  std::string error;
  std::vector<Scanned> cameras;
};

// On a thread of its own: a camera that does not answer must not hold the report. One that never answers
// keeps its thread and its reference to the context.
std::shared_ptr<Scan> scan_cameras(depz_context *ctx) {
  auto box = std::make_shared<Scan>();
  std::thread([box, held = detail::Ref<depz_context>::share(ctx)] {
    std::vector<Scanned> found;
    std::string error;
    depz_scan_options_t o;
    depz_scan_options_init(&o);
    o.web = 0;
    depz_camera_list *list = nullptr;
    if (depz_scan_cameras_with_options(held.get(), &o, &list) != DEPZ_OK) {
      error = error_message();
    } else {
      size_t n = 0;
      depz_camera_list_count(list, &n);
      for (size_t i = 0; i < n; i++) {
        depz_camera_status_t s{};
        s.struct_size = sizeof s;
        if (depz_camera_list_status(list, i, &s) != DEPZ_OK) continue;
        Scanned c{s.name, s.serial, "", "", s.state};
        if (s.code != DEPZ_OK) {
          c.code = depz_status_name(s.code);
          depz_camera *camera = nullptr;  // refused with the camera's own message
          if (depz_camera_list_camera(list, i, &camera) != DEPZ_OK) c.message = error_message();
          else depz_camera_release(camera);
        }
        found.push_back(std::move(c));
      }
      depz_camera_list_release(list);
    }
    const std::lock_guard<std::mutex> lock(box->mutex);
    box->cameras = std::move(found);
    box->error = std::move(error);
    box->finished = true;
    box->done.notify_all();
  }).detach();
  return box;
}

const char *unusable_fix(const std::string &code) {
  static const std::map<std::string, const char *> kFix = {
      {"camera_busy", "close the other program that uses the camera"},
#if defined(__linux__) && !defined(__ANDROID__)
      {"camera_permission_denied", kAccessFix},
#else
      {"camera_permission_denied", "allow this program to use the camera in the system's privacy settings"},
#endif
      {"usb_bandwidth", "plug the camera into its own USB 3 port (no hub)"},
      {"invalid_serial", "contact DEPZ with this message (the camera's identity is not valid)"},
      {"unrecognised_camera", "contact DEPZ with this message"},
      {"no_calibration", "contact DEPZ with this message"},
  };
  const auto it = kFix.find(code);
  return it != kFix.end() ? it->second : "re-plug the camera; if it stays, contact DEPZ with this message";
}

void add_scanned(const Scanned &c, const std::vector<std::string> &unopenable, Report &report) {
  const std::string who = c.name + " " + c.serial;
  if (c.state == DEPZ_CAMERA_USABLE) {
    if (std::find(unopenable.begin(), unopenable.end(), upper(c.serial)) != unopenable.end())
      report.add(DEPZ_CHECK_WARN, "camera_scan", "not_openable",
                 who + ": identified; the node is not openable here (see camera_access)");
    else
      report.add(DEPZ_CHECK_OK, "camera_scan", "", who + ": usable");
  } else if (c.state == DEPZ_CAMERA_BUSY) {
    report.add(DEPZ_CHECK_WARN, "camera_scan", c.code, who + ": another program is writing it now (" + c.code + ")",
               "look again when that write is done");
  } else if (c.state == DEPZ_CAMERA_NEEDS_UPDATE) {
    report.add(DEPZ_CHECK_WARN, "camera_scan", c.code, who + ": needs a firmware update (" + c.code + ")",
               "open the camera in a DEPZ Camera program (Viewer or SLAM): it offers the update");
  } else {
    report.add(DEPZ_CHECK_WARN, "camera_scan", c.code,
               (c.name.empty() ? "?" : c.name) + " " + c.serial + ": not usable (" + c.code + ": " + c.message + ")",
               unusable_fix(c.code));
  }
}

}  // namespace

void check_cameras(depz_context *ctx, bool scan, Report &report) {
  json &facts = report.facts["cameras"] = {{"attached", json::array()}, {"unrecognised_usb", json::array()}, {"scanned", nullptr}};
  if (const char *file = u8::getenv("DEPZ_TEST_STAND_IN_CAMERA"); file != nullptr && *file != '\0')
    report.add(DEPZ_CHECK_WARN, "stand_in_camera", "",
               std::string("DEPZ_TEST_STAND_IN_CAMERA is set (") + file +
                   "): the SDK lists only its test-only stand-in camera, no real camera",
               "unset DEPZ_TEST_STAND_IN_CAMERA to use real cameras");
  std::vector<Attached> attached;
  if (!list_attached(ctx, attached)) {
    report.add(DEPZ_CHECK_WARN, "cameras", "not_read", "could not list cameras: " + error_message());
    return;
  }
  for (const Attached &c : attached)
    facts["attached"].push_back({{"device", c.device},
                                 {"name", c.name},
                                 {"serial", c.serial},
                                 {"accessible", c.accessible < 0 ? json(nullptr) : json(c.accessible != 0)}});
  for (const Unlisted &u : unlisted_usb(attached)) {
    facts["unrecognised_usb"].push_back(facts_of(u));
    if (u.identity.kind == "legacy") continue;  // an old DEPZ camera: the scan below reports it
    if (u.identity.kind == "current" && u.identity.reason == "name") {
      add_not_listed(u, report);
      continue;
    }
    report.add(DEPZ_CHECK_WARN, "camera_identity", u.identity.reason,
               "a USB device of the DEPZ vendor (" + u.usb + " '" + u.product + "', port " + u.port +
                   ") is attached but carries no DEPZ camera identity (" + u.identity.reason +
                   "): the SDK and the viewer do not use it",
               "contact DEPZ: it is a blank or unprogrammed unit");
  }
  std::vector<std::string> unopenable;  // serials whose node is missing or denied here
  if (attached.empty()) {
    report.add(DEPZ_CHECK_INFO, "cameras", "none", "no DEPZ camera attached");
  } else {
    std::vector<std::string> names, missing, denied;
    for (const Attached &c : attached) {
#if defined(__linux__)
      const std::string where = c.device;
#else
      const std::string where = "attached";
#endif
      names.push_back((c.name.empty() ? "?" : c.name) + " " + (c.serial.empty() ? "" : c.serial + " ") + "(" + where + ")");
      if (c.accessible != 0) continue;
      if (!c.serial.empty()) unopenable.push_back(upper(c.serial));
      // not there at all (a container given the camera's /sys entries only): no permission helps
      (c.device.rfind("/dev/", 0) == 0 && !exists(c.device) ? missing : denied).push_back(c.device);
    }
    if (!missing.empty())
      report.add(DEPZ_CHECK_FAIL, "camera_access", "not_visible_here",
                 "the video device " + joined(missing) + (missing.size() == 1 ? " does" : " do") +
                     " not exist in this environment (a container or sandbox without the camera's /dev/video* nodes): "
                     "the SDK lists the camera but cannot open it",
                 "pass the camera's /dev/video* nodes into the container (podman / docker --device /dev/videoN)");
#if defined(__linux__) && !defined(__ANDROID__)
    if (!denied.empty())
      report.add(DEPZ_CHECK_FAIL, "camera_access", "no_permission", "no permission to open " + joined(denied), kAccessFix);
#endif
    if (missing.empty() && denied.empty()) report.add(DEPZ_CHECK_OK, "cameras", "", joined(names));
  }
#if defined(__linux__) && !defined(__ANDROID__)
  check_rule(report);
#endif
#if defined(__linux__)
  check_bus(attached, report);
#endif
  if (!scan || attached.empty()) return;
  const std::shared_ptr<Scan> box = scan_cameras(ctx);
  std::unique_lock<std::mutex> lock(box->mutex);
  const bool finished = box->done.wait_for(lock, kScanLimit, [&] { return box->finished; });
  if (!finished || !box->error.empty()) {
    report.add(DEPZ_CHECK_WARN, "camera_scan", finished ? "failed" : "no_answer",
               finished ? box->error : "the camera scan did not answer within 30 s",
               "close other programs that use the camera (a running viewer)");
    return;
  }
  facts["scanned"] = json::array();
  for (const Scanned &c : box->cameras) {
    facts["scanned"].push_back({{"serial", c.serial},
                                {"name", c.name},
                                {"state", state_word(c.state)},
                                {"code", c.code.empty() ? json(nullptr) : json(c.code)},
                                {"message", c.message.empty() ? json(nullptr) : json(c.message)}});
    add_scanned(c, unopenable, report);
  }
}

}  // namespace depz::setup
