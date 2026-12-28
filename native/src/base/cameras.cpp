// SPDX-License-Identifier: Apache-2.0
//
// Cameras (open, owner 2026-12-03): the attached devices (platform/, Linux's
// sysfs for now), the DEPZ name rule (cameras/name_rule.hpp), the camera's
// family spec (cameras/camera_specs.hpp). Reading a camera's calibration is
// closed (its storage: native-private, through the camera_calibration hook) and
// is part of resolving it, as in the reference (camera_info.resolve_camera): a
// camera whose calibration the closed part cannot give is not usable, with its
// reason. A build without the closed part has no calibration reader: there a
// camera resolves by its identity alone, without a calibration.
// Also the base module's table of closed entry points.
#include <depz/depz.h>

#include <atomic>
#include <cstring>
#include <mutex>
#include <set>

#include <nlohmann/json.hpp>

#include "base/objects.hpp"
#include "cameras/camera_models.hpp"
#include "cameras/camera_specs.hpp"
#include "cameras/name_rule.hpp"
#include "cameras/resolve.hpp"
#include "common/abi.hpp"
#include "common/closed.hpp"
#include "common/log.hpp"
#include "common/u8path.hpp"
#include "platform/app_devices.hpp"
#include "platform/camera_listing.hpp"
#include "platform/camera_lock.hpp"
#include "platform/stand_in_camera.hpp"
#if defined(__linux__)
#include "platform/usbfs.hpp"
#endif
#include "sources/camera_capture.hpp"

namespace depz::closed {
DEPZ_CLOSED_TABLE(BaseHooks, base_hooks, depz_private_install_base)
}  // namespace depz::closed

using depz::closed::base_hooks;
using depz::detail::fail;
using depz::detail::guarded;
using depz::detail::Ref;
namespace cam = depz::cameras;
using json = nlohmann::json;

namespace {

// One attached device as the platform lists it, with what the name rule makes
// of it (Python: VideoDeviceInfo).
struct Device {
  std::string os_id, name, serial, label;
  cam::OptText usb_serial, vid, pid;
  std::optional<std::string> usb_port;  // the write lock's key (platform/camera_lock.hpp)
  std::shared_ptr<void> usb_hold;       // an app-provided camera's handle (its descriptor's duplicate)
};

// The DEPZ cameras among the attached devices, in the system's order (Python:
// PlatformBackend.list_cameras): platform/camera_listing.hpp, which each
// system's backend feeds (Linux today; Windows and macOS with their backends).
// TESTS ONLY: a listing that gave the stand-in camera of DEPZ_TEST_STAND_IN_CAMERA says so, a
// WARNING on the scan's channel - never silently a camera that is not there (and no real one
// listed) - once per process and file (a viewer lists every second; c_api.md section 7: the one
// record outside log_events.json, native-only and test-only)
void warn_if_stand_in(const depz_context *ctx, const std::string &os_id, const std::string &serial) {
  if (!depz::platform::is_stand_in(os_id)) return;
  const char *file = depz::u8::getenv("DEPZ_TEST_STAND_IN_CAMERA");
  {
    static std::mutex mu;
    static std::set<std::string> said;
    std::lock_guard<std::mutex> lock(mu);
    if (!said.insert(file != nullptr ? file : "").second) return;
  }
  depz::detail::log(ctx, DEPZ_LOG_WARNING, depz::detail::loggers::camera_info,
                    "DEPZ_TEST_STAND_IN_CAMERA is set (" + std::string(file != nullptr ? file : "") +
                        "): the only camera listed is the test-only stand-in " + serial +
                        "; no real camera is listed while it is set");
}

// The context's Linux backend: usbfs or not (other systems ignore it).
bool usbfs_backend(const depz_context *ctx) {
  return ctx != nullptr && ctx->config.linux_backend == DEPZ_LINUX_BACKEND_USBFS;
}

// The context's app-provided cameras (depz_usb_device_add), made when create; else none
// before the first add.
std::shared_ptr<depz::platform::AppDevices> app_devices(depz_context *ctx, bool create) {
  if (ctx == nullptr) return nullptr;
  std::lock_guard<std::mutex> g(ctx->app_devices_mutex);
  if (!ctx->app_devices && create)
    ctx->app_devices = std::make_shared<depz::platform::AppDevices>([ctx](depz_log_level level, const std::string &msg) {
      depz::detail::log(ctx, level, depz::detail::loggers::app_devices, msg);
    });
  return ctx->app_devices;
}

// The system's cameras, then the app-provided ones (each with its handle); a camera both
// listed and added appears once, as added (platform/app_devices.hpp).
std::vector<depz::platform::AppDevices::Held> listed_with_apps(depz_context *ctx, bool usbfs,
                                                               std::vector<depz::platform::ListedCamera> &out) {
  std::vector<depz::platform::ListedCamera> system = depz::platform::list_attached(usbfs || usbfs_backend(ctx));
  for (const depz::platform::ListedCamera &c : system) warn_if_stand_in(ctx, c.os_id, c.serial);
  std::vector<depz::platform::AppDevices::Held> apps;
  if (auto set = app_devices(ctx, false)) apps = set->listed();
  out = depz::platform::merge_listing(std::move(system), apps);
  return apps;
}

std::vector<Device> list_cameras(depz_context *ctx = nullptr, bool usbfs = false) {
  std::vector<depz::platform::ListedCamera> listed;
  const std::vector<depz::platform::AppDevices::Held> apps = listed_with_apps(ctx, usbfs, listed);
  std::vector<Device> out;
  for (depz::platform::ListedCamera &c : listed) {
    std::shared_ptr<void> hold;
    if (c.app_provided)
      for (const depz::platform::AppDevices::Held &a : apps)
        if (a.listed.os_id == c.os_id) hold = a.hold;
    out.push_back({std::move(c.os_id), std::move(c.name), std::move(c.serial), std::move(c.label),
                   std::move(c.usb_serial), std::move(c.vid), std::move(c.pid), std::move(c.usb_port),
                   std::move(hold)});
  }
  return out;
}

using Refusal = cam::Refusal;

// The reference's resolve_camera (cameras/resolve.hpp): the open refusals, the
// calibration (closed: the camera_calibration hook; without the closed part
// there is none), the family's spec.
// The camera's write lock held shared for the reads of the camera (the reference's
// camera_info._read_hold): never waits; held by a writer: the camera_busy refusal
// (reason being_written), and nothing of the camera is read. A lock that cannot be
// used: read without it (logged).
std::optional<Refusal> read_hold(depz_context *ctx, const Device &d, depz::platform::CameraLock &held) {
  const std::optional<std::string> key = depz::platform::camera_lock_key(d.usb_port, d.serial);
  if (!key) return std::nullopt;
  try {
    bool per_user = false;
    const std::string dir = depz::platform::camera_lock_dir(&per_user);
    if (static std::atomic<bool> said{false}; per_user && !said.exchange(true))
      depz::detail::log(ctx, DEPZ_LOG_WARNING, depz::detail::loggers::camera_info,
                        "the shared folder of camera locks cannot be used: " + dir +
                            " instead (the locks hold between this user's programs only)");
    held = depz::platform::CameraLock::try_shared(*key, dir);
  } catch (const std::exception &e) {
    depz::detail::log(ctx, DEPZ_LOG_WARNING, depz::detail::loggers::camera_info,
                      "camera " + (d.serial.empty() ? d.os_id : d.serial) + ": its write lock cannot be used (" +
                          e.what() + "); read without it");
    return std::nullopt;
  }
  if (held.held()) return std::nullopt;
  const json details = {{"serial", d.serial}, {"port", d.usb_port.value_or("")}, {"reason", "being_written"}};
  return Refusal{DEPZ_E_CAMERA_BUSY,
                 "camera " + (d.serial.empty() ? d.name : d.serial) +
                     " is being written by another program (firmware, name or calibration); look again when it "
                     "is done",
                 details.dump(), d.serial};
}

// The website for one call: whether it may be asked, and the time it may take in all.
struct WebUse {
  bool allowed = true;
  std::shared_ptr<double> left_s;
};

std::optional<Refusal> resolve(depz_context *ctx, const Device &d, const WebUse &web, Ref<depz_camera> &out,
                               std::shared_ptr<void> usb_hold = nullptr) {
  depz::platform::CameraLock held;
  if (auto busy = read_hold(ctx, d, held)) return busy;
  auto *c = new depz_camera();
  Ref<depz_camera> camera = Ref<depz_camera>::adopt(c);
  c->ctx = Ref<depz_context>::share(ctx);
  c->web_allowed = web.allowed;
  c->web_left_s = web.left_s;
  c->serial = d.serial;
  c->name = d.name;
  c->os_id = d.os_id;
  c->label = d.label;
  c->usb_port = d.usb_port;
  c->usb_serial = d.usb_serial;
  c->vid = d.vid;
  c->pid = d.pid;
  if (usb_hold) {  // a camera from a usbfs descriptor: reached through it, read only
    c->usb_hold = std::move(usb_hold);
    c->usbfs = true;
    c->read_only = true;
  }
#if defined(__linux__)
  if (depz::platform::usbfs::is_usbfs_os_id(d.os_id)) {  // the usbfs backend's camera: read only
    c->usbfs = true;
    c->read_only = true;
  }
#endif
  cam::ReadCalibration read_calibration;
  // hooks by value: the if's own variable ends with the if, and resolve_device
  // calls this later (a reference to it read a reused stack slot: the scan's crash)
  if (const auto *hooks = base_hooks(); hooks != nullptr && hooks->camera_calibration != nullptr)
    read_calibration = [&, hooks]() -> std::optional<Refusal> {
      if (depz::platform::devices_blocked()) {  // a test run: the camera's flash is not read (DEPZ_TEST_NO_DEVICES)
        try {
          depz::platform::refuse_if_devices_blocked(d.os_id);
        } catch (const depz::detail::DepzError &e) {
          return Refusal{e.code(), e.what(), e.details(), d.serial};
        }
      }
      depz_calibration *cal = nullptr;
      const depz_status s = depz::detail::guarded([&] { return hooks->camera_calibration(c, &cal); });
      if (s != DEPZ_OK) {
        const StoredError e = StoredError::of_thread(s);
        return Refusal{e.code, e.message, e.details, d.serial};
      }
      c->base = Ref<depz_calibration>::adopt(cal);
      return std::nullopt;
    };
  if (depz::platform::is_stand_in(d.os_id))  // TESTS ONLY: the stand-in camera's calibration is its file's
    read_calibration = [c]() -> std::optional<Refusal> {
      const std::optional<depz::platform::StandInCamera> st = depz::platform::stand_in_camera();
      depz_calibration *cal = nullptr;
      const depz_status s = st ? depz_calibration_from_json(st->calibration_json.c_str(), &cal) : DEPZ_E_CAMERA_NOT_FOUND;
      if (s != DEPZ_OK) {
        const StoredError e = StoredError::of_thread(s);
        return Refusal{e.code, e.message, e.details, c->serial};
      }
      // its base record (the file's "base_record"): what the closed part keeps of a camera's read
      if (const auto *hooks = base_hooks(); hooks != nullptr && hooks->camera_record_of_json != nullptr &&
                                            !st->base_record_json.empty())
        cal->record = hooks->camera_record_of_json(st->base_record_json);
      c->base = Ref<depz_calibration>::adopt(cal);
      return std::nullopt;
    };
  cam::Resolved r;
  const cam::DeviceFacts facts{d.serial, d.name, d.label, d.usb_serial, d.vid, d.pid};
  if (auto refused = cam::resolve_device(facts, read_calibration, r)) return refused;
  c->spec = r.spec;
  c->camera_family = r.camera_family;
  c->eyes = r.eyes;
  out = std::move(camera);
  return std::nullopt;
}

depz_status raise(const Refusal &r) { return fail(r.code, r.message.c_str(), r.details); }

bool is_being_written(const std::string &details) {
  const json j = json::parse(details, nullptr, false);
  return j.is_object() && j.contains("reason") && j["reason"] == "being_written";
}

// resolve, looked at again while the refusal is one the camera may get over as it
// settles (a flash read the system refused for a moment; the reference's scan_cameras).
std::optional<Refusal> resolve_settled(depz_context *ctx, const Device &d, const WebUse &web, Ref<depz_camera> &out) {
  return depz::sources::settle<std::optional<Refusal>>(
      depz::sources::platform_find_retry(), [&] { return resolve(ctx, d, web, out, d.usb_hold); },
      [](const std::optional<Refusal> &r) {
        return r && r->code != DEPZ_E_CAMERA_NOT_FOUND && depz::sources::settling_refusal(r->code, r->details);
      });
}

bool same_serial(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); i++) {
    char x = a[i], y = b[i];
    if (x >= 'A' && x <= 'Z') x = static_cast<char>(x - 'A' + 'a');
    if (y >= 'A' && y <= 'Z') y = static_cast<char>(y - 'A' + 'a');
    if (x != y) return false;
  }
  return true;
}

std::string_view trim(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || (s.front() >= '\t' && s.front() <= '\r'))) s.remove_prefix(1);
  while (!s.empty() && (s.back() == ' ' || (s.back() >= '\t' && s.back() <= '\r'))) s.remove_suffix(1);
  return s;
}

// An attached camera into its C struct; a field that does not fit: DEPZ_E_INVALID_DATA.
depz_status attached_to_c(const depz::platform::ListedCamera &c, depz_attached_camera_t &a) {
  if (const char *field = depz::platform::to_c(c, a)) {
    const std::string_view f(field);
    const std::string &v = f == "name" ? c.name : f == "serial" ? c.serial : f == "device" ? c.device : c.os_id;
    const size_t cap = f == "name"     ? sizeof a.name
                       : f == "serial" ? sizeof a.serial
                       : f == "device" ? sizeof a.device
                                       : sizeof a.os_id;
    return depz::detail::does_not_fit(field, cap, v.size() + 1);
  }
  return DEPZ_OK;
}

// Where usbfs descriptors are not the system's: Python's sys.platform.
[[maybe_unused]] depz_status not_usbfs_platform(const char *what) {
#if defined(_WIN32)
  const char *platform = "win32";
#elif defined(__APPLE__)
  const char *platform = "darwin";
#else
  const char *platform = "unknown";
#endif
  return fail(DEPZ_E_UNSUPPORTED_PLATFORM,
              (std::string(what) + " is Linux's and Android's (usbfs), not " + platform + "'s").c_str(),
              json{{"platform", platform}}.dump());
}

// depz_scan_options_t of a call: NULL is the defaults (the web as the settings allow).
depz_status read_options(const depz_context &ctx, const depz_scan_options_t *options, WebUse &web) {
  const depz_scan_options_t o = depz::detail::read_in<depz_scan_options_t>(options, depz_scan_options_init);
  if (o.web != 0 && o.web != 1)
    return fail(DEPZ_E_INVALID_ARGUMENT, "depz_scan_options_t.web is 0 or 1",
                json{{"web", o.web}}.dump());
  web.allowed = o.web == 1;
  web.left_s = std::make_shared<double>(ctx.config.calibration_web_timeout_s);
  return DEPZ_OK;
}

}  // namespace

extern "C" {

DEPZ_API depz_status depz_scan_cameras(depz_context *ctx, depz_camera_list **out) {
  return depz_scan_cameras_with_options(ctx, nullptr, out);
}

DEPZ_API depz_status depz_scan_cameras_with_options(depz_context *ctx, const depz_scan_options_t *options,
                                                    depz_camera_list **out) {
  return guarded([&]() -> depz_status {
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
    if (ctx == nullptr) return depz::detail::null_argument("ctx");
    WebUse web;
    if (depz_status bad = read_options(*ctx, options, web)) return bad;
    auto list = Ref<depz_camera_list>::adopt(new depz_camera_list());
    for (const Device &d : list_cameras(ctx)) {
      depz_camera_list::Entry e;
      e.status.struct_size = sizeof e.status;
      Ref<depz_camera> camera;
      if (const auto r = resolve_settled(ctx, d, web, camera)) {
        if (r->code == DEPZ_E_LEGACY_CAMERA) {
          // the old name without its serial, "DEPZ" first (camera_identity's display_name)
          e.serial = r->serial;
          e.name = cam::camera_identity(d.vid, d.pid, std::nullopt, d.label, d.usb_serial).display_name.value_or("");
          e.status.state = DEPZ_CAMERA_NEEDS_UPDATE;
        } else if (r->code == DEPZ_E_CAMERA_BUSY && is_being_written(r->details)) {
          e.serial = r->serial;
          e.name = d.name;
          e.status.state = DEPZ_CAMERA_BUSY;  // another program writes it: not broken, no update
        } else {
          const json details = json::parse(r->details, nullptr, false);
          std::string serial = d.serial;
          if (details.is_object() && details.contains("serial") && details["serial"].is_string() &&
              !details["serial"].get<std::string>().empty())
            serial = details["serial"].get<std::string>();
          e.serial = serial;
          e.name = d.name;
          e.status.state = DEPZ_CAMERA_UNUSABLE;
        }
        e.status.code = r->code;
        e.message = r->message;
        e.details = r->details;
      } else {
        e.serial = camera->serial;
        e.name = camera->name;
        e.status.state = DEPZ_CAMERA_USABLE;
        e.status.code = DEPZ_OK;
        e.camera = std::move(camera);
      }
      list->entries.push_back(std::move(e));
    }
    *out = list.give();
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_find_camera(depz_context *ctx, const char *serial, depz_camera **out) {
  return depz_find_camera_with_options(ctx, serial, nullptr, out);
}

DEPZ_API depz_status depz_find_camera_with_options(depz_context *ctx, const char *serial,
                                                   const depz_scan_options_t *options, depz_camera **out) {
  return guarded([&]() -> depz_status {
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
    if (ctx == nullptr) return depz::detail::null_argument("ctx");
    WebUse web;
    if (depz_status bad = read_options(*ctx, options, web)) return bad;
    // Looked for again while the camera settles after a close (Windows: it is away from the
    // list, or its flash refused, for up to ~2 s; the reference's find_camera).
    struct Found {
      Ref<depz_camera> camera;
      std::optional<Refusal> refused;
    };
    const auto look = [&] {  // the reference's _find_camera_once
      Found r;
      if (serial != nullptr) {
        const std::string_view want = trim(serial);
        for (const Device &d : list_cameras(ctx)) {
          if (!same_serial(d.serial, want)) continue;
          r.refused = resolve(ctx, d, web, r.camera, d.usb_hold);
          return r;
        }
        r.refused = Refusal{DEPZ_E_CAMERA_NOT_FOUND,
                            std::string("no DEPZ camera with the serial ") + serial + " is attached", "{}", serial};
        return r;
      }
      for (const Device &d : list_cameras(ctx)) {
        std::optional<Refusal> why = resolve(ctx, d, web, r.camera, d.usb_hold);
        if (!why) {
          r.refused.reset();
          return r;
        }
        // the first failure is told, an old camera's before any other
        if (!r.refused || (why->code == DEPZ_E_LEGACY_CAMERA && r.refused->code != DEPZ_E_LEGACY_CAMERA))
          r.refused = std::move(why);
      }
      if (!r.refused) r.refused = Refusal{DEPZ_E_CAMERA_NOT_FOUND, "no DEPZ camera is attached", "{}", ""};
      return r;
    };
    Found f = depz::sources::settle<Found>(depz::sources::platform_find_retry(), look, [](const Found &r) {
      return r.refused && depz::sources::settling_refusal(r.refused->code, r.refused->details);
    });
    if (f.refused) return raise(*f.refused);
    *out = f.camera.give();
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_camera_from_usb_fd(depz_context *ctx, int32_t usb_fd, const depz_scan_options_t *options,
                                             depz_camera **out) {
  return guarded([&]() -> depz_status {
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
    if (ctx == nullptr) return depz::detail::null_argument("ctx");
    WebUse web;
    if (depz_status bad = read_options(*ctx, options, web)) return bad;
#if defined(__linux__)
    if (usb_fd < 0)
      return fail(DEPZ_E_INVALID_ARGUMENT,
                  ("usb_fd must be an open file descriptor (an int >= 0), got " + std::to_string(usb_fd)).c_str(),
                  json{{"usb_fd", std::to_string(usb_fd)}}.dump());
    depz::platform::ListedCamera listed;
    std::shared_ptr<depz::platform::usbfs::UsbCamera> held = depz::platform::usbfs::bind_fd(usb_fd, listed);
    const Device d{listed.os_id, listed.name, listed.serial, listed.label, listed.usb_serial,
                   listed.vid,   listed.pid,  listed.usb_port, nullptr};
    Ref<depz_camera> camera;
    if (auto r = resolve(ctx, d, web, camera, held)) return raise(*r);
    *out = camera.give();
    return DEPZ_OK;
#else
    (void)usb_fd;
    (void)web;
#if defined(_WIN32)
    const char *platform = "win32";  // Python's sys.platform
#elif defined(__APPLE__)
    const char *platform = "darwin";
#else
    const char *platform = "unknown";
#endif
    return fail(DEPZ_E_UNSUPPORTED_PLATFORM,
                (std::string("a camera from a usbfs descriptor is Linux's (and Android's), not ") + platform + "'s")
                    .c_str(),
                json{{"platform", platform}}.dump());
#endif
  });
}

DEPZ_API depz_status depz_camera_on_usb_port(depz_context *ctx, const char *usb_port, const char *camera_model_id,
                                             depz_camera **out) {
  return guarded([&]() -> depz_status {
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
    if (ctx == nullptr) return depz::detail::null_argument("ctx");
    const std::string port(trim(usb_port != nullptr ? usb_port : ""));
    if (port.empty())
      return fail(DEPZ_E_INVALID_ARGUMENT,
                  ("usb_port must be a USB port's name (\"3-3.3\"), got " +
                   json(usb_port != nullptr ? usb_port : "").dump()).c_str(),
                  json{{"usb_port", usb_port != nullptr ? usb_port : ""}}.dump());
    const depz::cameras::CameraModel *model = nullptr;
    for (const depz::cameras::CameraModel &m : depz::cameras::camera_models())
      if (camera_model_id != nullptr && m.id == camera_model_id) model = &m;
    if (model == nullptr)
      return fail(DEPZ_E_INVALID_ARGUMENT,
                  ("camera_model must be a CameraModel of the catalog or its id (\"v_BC6C\"), got " +
                   json(camera_model_id != nullptr ? camera_model_id : "").dump()).c_str(),
                  json{{"camera_model", camera_model_id != nullptr ? camera_model_id : ""}}.dump());
    if (cam::spec_by_camera_family(model->camera_family) == nullptr)
      return fail(DEPZ_E_UNKNOWN_CAMERA_FAMILY, ("no camera spec for the family " + model->camera_family).c_str(),
                  json{{"camera_family", model->camera_family}}.dump());
    const bool usbfs = usbfs_backend(ctx);
    const std::optional<depz::platform::PortDevice> found = depz::platform::video_device_on_port(port, usbfs);
    if (!found)
      return fail(DEPZ_E_CAMERA_NOT_FOUND, ("no capture device is on the USB port " + port).c_str(),
                  json{{"usb_port", port}}.dump());
    auto *c = new depz_camera();
    Ref<depz_camera> camera = Ref<depz_camera>::adopt(c);
    c->ctx = Ref<depz_context>::share(ctx);
    c->web_allowed = false;  // nothing of the camera is read, from it or the web
    c->name = found->name;
    c->label = found->name;
    c->os_id = found->os_id;
    c->usb_port = port;
    c->camera_family = model->camera_family;
    const cam::NameReading named = cam::read_name(found->name);
    c->port_firmware = cam::carried_firmware(model, named.serial_base.value_or(""), named.firmware);
    c->eyes = cam::eye_layout(model, c->port_firmware);
    c->spec = cam::spec_of_camera(model, c->port_firmware);
    c->usbfs = usbfs;
    c->read_only = true;  // nothing is written into it (no stored correction)
    c->by_port = true;
    depz::detail::log(ctx, DEPZ_LOG_INFO, depz::detail::loggers::camera_info,
                      "STEP ok: camera-on-port: usb_port=" + port + " os_id=" + c->os_id +
                          " camera_model=" + model->id);
    *out = camera.give();
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_usb_device_add(depz_context *ctx, int32_t usb_fd, depz_attached_camera_t *out) {
  return guarded([&]() -> depz_status {
    if (ctx == nullptr) return depz::detail::null_argument("ctx");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
#if defined(__linux__)
    if (usb_fd < 0)
      return fail(DEPZ_E_INVALID_ARGUMENT,
                  ("usb_fd must be an open file descriptor (an int >= 0), got " + std::to_string(usb_fd)).c_str(),
                  json{{"usb_fd", std::to_string(usb_fd)}}.dump());
    depz::platform::ListedCamera listed;
    std::shared_ptr<depz::platform::usbfs::UsbCamera> held = depz::platform::usbfs::bind_fd(usb_fd, listed);
    std::weak_ptr<depz::platform::usbfs::UsbCamera> look = held;
    auto alive = [look]() -> bool {  // false once the device answers ENODEV
      std::shared_ptr<depz::platform::usbfs::UsbCamera> cam = look.lock();
      if (!cam) return false;
      try {
        std::lock_guard<std::recursive_mutex> g(cam->lock());
        cam->transport().descriptors();
        return true;
      } catch (const std::exception &) {
        return false;
      }
    };
    const depz::platform::ListedCamera shown =
        app_devices(ctx, true)->add(std::move(listed), std::move(held), std::move(alive));
    depz_attached_camera_t a{};
    if (depz_status bad = attached_to_c(shown, a)) return bad;
    depz::detail::write_out(out, a);
    return DEPZ_OK;
#else
    (void)usb_fd;
    return not_usbfs_platform("depz_usb_device_add");
#endif
  });
}

DEPZ_API depz_status depz_usb_device_remove(depz_context *ctx, const char *serial, int32_t *removed) {
  return guarded([&]() -> depz_status {
    if (removed == nullptr) return depz::detail::null_argument("removed");
    *removed = 0;
    if (ctx == nullptr) return depz::detail::null_argument("ctx");
    if (serial == nullptr) return depz::detail::null_argument("serial");
    if (auto set = app_devices(ctx, false)) *removed = set->remove(serial) ? 1 : 0;
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_camera_event_wait(depz_context *ctx, int32_t wait_ms, depz_camera_event_t *out) {
  return guarded([&]() -> depz_status {
    if (ctx == nullptr) return depz::detail::null_argument("ctx");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    if (wait_ms < -1)
      return fail(DEPZ_E_INVALID_ARGUMENT, "wait_ms is -1 (no limit) or >= 0", json{{"wait_ms", wait_ms}}.dump());
    const std::optional<depz::platform::CameraEvent> e = app_devices(ctx, true)->wait(wait_ms);
    if (!e) return fail(DEPZ_E_TIMEOUT, "no camera event within the time", json{{"wait_ms", wait_ms}}.dump());
    depz_attached_camera_t a{};
    if (depz_status bad = attached_to_c(e->camera, a)) return bad;
    depz_camera_event_t v{};
    v.struct_size = sizeof v;
    v.kind = e->kind;
    std::memcpy(v.camera_name, a.name, sizeof v.camera_name);
    std::memcpy(v.camera_serial, a.serial, sizeof v.camera_serial);
    std::memcpy(v.camera_device, a.device, sizeof v.camera_device);
    std::memcpy(v.camera_os_id, a.os_id, sizeof v.camera_os_id);
    v.camera_accessible = a.accessible;
    v.camera_app_provided = a.app_provided;
    depz::detail::write_out(out, v);
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_list_cameras(depz_context *ctx, depz_attached_list **out) {
  return guarded([&]() -> depz_status {
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
    if (ctx == nullptr) return depz::detail::null_argument("ctx");
    auto list = Ref<depz_attached_list>::adopt(new depz_attached_list());
    listed_with_apps(ctx, false, list->entries);
    *out = list.give();
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_attached_list_count(const depz_attached_list *l, size_t *n) {
  return depz::detail::guarded([&]() -> depz_status {
    if (l == nullptr) return depz::detail::null_argument("l");
    if (n == nullptr) return depz::detail::null_argument("n");
    *n = l->entries.size();
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_attached_list_at(const depz_attached_list *l, size_t i, depz_attached_camera_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (l == nullptr) return depz::detail::null_argument("l");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    if (i >= l->entries.size()) return fail(DEPZ_E_INVALID_ARGUMENT, "no such entry", json{{"index", i}}.dump());
    depz_attached_camera_t a{};
    if (depz_status bad = attached_to_c(l->entries[i], a)) return bad;
    depz::detail::write_out(out, a);
    return DEPZ_OK;
  });
}

DEPZ_API void depz_attached_list_release(depz_attached_list *l) {
  depz::detail::guarded_void([&] {
    depz::detail::release(l);
  });
}

DEPZ_API depz_status depz_camera_list_count(const depz_camera_list *l, size_t *n) {
  return depz::detail::guarded([&]() -> depz_status {
    if (l == nullptr) return depz::detail::null_argument("l");
    if (n == nullptr) return depz::detail::null_argument("n");
    *n = l->entries.size();
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_camera_list_status(const depz_camera_list *l, size_t i, depz_camera_status_t *out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (l == nullptr) return depz::detail::null_argument("l");
    if (depz_status bad = depz::detail::check_out(out)) return bad;
    if (i >= l->entries.size()) return fail(DEPZ_E_INVALID_ARGUMENT, "no such entry", json{{"index", i}}.dump());
    const depz_camera_list::Entry &e = l->entries[i];
    depz_camera_status_t st = e.status;
    if (depz_status bad = depz::detail::copy_text(st.serial, e.serial, "serial")) return bad;
    if (depz_status bad = depz::detail::copy_text(st.name, e.name, "name")) return bad;
    depz::detail::write_out(out, st);
    return DEPZ_OK;
  });
}

DEPZ_API depz_status depz_camera_list_camera(const depz_camera_list *l, size_t i, depz_camera **out) {
  return depz::detail::guarded([&]() -> depz_status {
    if (out == nullptr) return depz::detail::null_argument("out");
    *out = nullptr;
    if (l == nullptr) return depz::detail::null_argument("l");
    if (i >= l->entries.size()) return fail(DEPZ_E_INVALID_ARGUMENT, "no such entry", json{{"index", i}}.dump());
    const depz_camera_list::Entry &e = l->entries[i];
    if (!e.camera) return fail(e.status.code, e.message.c_str(), e.details);
    *out = Ref<depz_camera>::share(e.camera.get()).give();
    return DEPZ_OK;
  });
}

DEPZ_API void depz_camera_list_release(depz_camera_list *l) {
  depz::detail::guarded_void([&] {
    depz::detail::release(l);
  });
}

}  // extern "C"

std::vector<depz::sources::ListedCamera> attached_camera_handles(bool usbfs) {
  std::vector<depz::sources::ListedCamera> out;
  for (const Device &d : list_cameras(nullptr, usbfs)) out.push_back({d.serial, d.os_id, d.usb_port});
  return out;
}
