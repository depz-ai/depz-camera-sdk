// SPDX-License-Identifier: Apache-2.0
//
// App-provided cameras through the C ABI over a stand-in USB device, as the reference's
// tests/test_app_devices.py runs add_usb_device over tools/usbfs/fake.py's FakeUsb:
//
// * contracts/usbfs/vectors.json app_scan (tools/usbfs/make_usbfs_vectors.py): an added camera
//   scanned and found through its descriptor (the calibration read from its flash, read only;
//   find by the serial in lower case; find with no serial picks it), a device whose descriptors
//   answer ENODEV (camera_not_found, its descriptor closed, no event), the device gone (the next
//   scan is without it, one DETACHED, the descriptor closed). The stand-in answers every control
//   request from the vectors' answers, keyed by the request and the last OUT data of its unit
//   (contracts/usbfs/README.md app_scan): the native code asks what the reference asked.
// * a log callback that calls back into the library at a queue drop (it is called with the set's
//   lock released); a blocked event wait that notices a gone device within the check period, and
//   one that wakes when another thread adds a device.
//
// The stand-in is the usbfs backend's test seam (platform/usbfs.hpp, usbfs::testing): this program
// links libdepz's code itself (static, DEPZ_STATIC) with the closed part, as abi_recalibration_hooks,
// and drives it through depz_* calls. Linux only (the usbfs backend).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>
#include <sys/eventfd.h>
#include <unistd.h>

#include <depz/depz.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "base/objects.hpp"
#include "platform/usbfs.hpp"

// usbfs::testing::set_lookup is defined in a build of the tests alone (DEPZ_USBFS_TEST_SEAM)

namespace {

using json = nlohmann::json;
using depz::platform::uvc::Bytes;
using depz::platform::uvc::UsbOsError;
namespace testing = depz::platform::usbfs::testing;

const json &vectors() {
  static const json doc = [] {
    const char *dir = std::getenv("DEPZ_CONTRACTS_DIR");
    REQUIRE_MESSAGE((dir != nullptr && *dir != '\0'), "DEPZ_CONTRACTS_DIR is not set");
    std::ifstream f(std::string(dir) + "/usbfs/vectors.json");
    REQUIRE(f.good());
    return json::parse(f);
  }();
  return doc;
}

std::string hex(const Bytes &b) {
  static const char *digits = "0123456789abcdef";
  std::string out;
  for (unsigned char c : b) {
    out += digits[c >> 4];
    out += digits[c & 15];
  }
  return out;
}

Bytes unhex(const std::string &h) {
  Bytes out;
  for (size_t i = 0; i + 1 < h.size(); i += 2) out += static_cast<char>(std::stoi(h.substr(i, 2), nullptr, 16));
  return out;
}

// The virtual camera of the vectors (its descriptors, the answers of app_scan); `gone`: every
// request answers ENODEV from then on; `descriptors_errno`: its descriptors refused from the start.
class Virtual final : public testing::Device {
 public:
  // `serial`: the vectors' serial replaced by this one (as long) in every answer.
  explicit Virtual(int descriptors_errno = 0, std::string serial = "")
      : descriptors_errno_(descriptors_errno), serial_(std::move(serial)) {}
  Bytes descriptors() override {
    if (gone) throw UsbOsError(ENODEV, "[Errno 19] No such device");
    if (descriptors_errno_ != 0) throw UsbOsError(descriptors_errno_, "[Errno " + std::to_string(descriptors_errno_) + "]");
    return unhex(vectors().at("camera").at("descriptors_hex").get<std::string>());
  }
  Bytes control(uint8_t type, uint8_t request, uint16_t value, uint16_t index, const Bytes &out,
                uint16_t in_length) override {
    if (gone) throw UsbOsError(ENODEV, "[Errno 19] No such device");
    std::lock_guard<std::mutex> g(mu_);
    const bool in = (type & 0x80) != 0;
    json state = json::array();
    for (const auto &[key, data] : last_)
      if (key.first == index) state.push_back(json::array({key.second, data}));
    const json asked = in ? json(in_length) : json(hex(out));
    for (const json &row : vectors().at("app_scan").at("answers")) {
      if (row.at(0) != type || row.at(1) != request || row.at(2) != value || row.at(3) != index || row.at(4) != asked ||
          row.at(5) != state)
        continue;
      const std::string answer = row.at(6);
      if (answer == "stall") throw UsbOsError(EPIPE, "[Errno 32] Broken pipe");
      if (!in) last_[{index, value}] = hex(out);
      return in ? renamed(unhex(answer)) : Bytes();
    }
    unknown.push_back(json::array({type, request, value, index, asked, state}).dump());
    throw UsbOsError(EPIPE, "[Errno 32] Broken pipe (a request the reference did not make)");
  }
  void claim(int) override {
    if (gone) throw UsbOsError(ENODEV, "[Errno 19] No such device");
    claims++;
  }
  void release(int) override { releases++; }
  void closed() override { closes++; }

  std::atomic<bool> gone{false};
  std::atomic<int> closes{0};
  std::atomic<int> claims{0}, releases{0};  // the interface claims (the flash read's)
  std::vector<std::string> unknown;  // the requests the vectors have no answer for

 private:
  static Bytes utf16(const std::string &s) {
    Bytes out;
    for (char c : s) {
      out += c;
      out += '\0';
    }
    return out;
  }
  Bytes renamed(Bytes answer) const {
    const std::string was = vectors().at("app_scan").at("serial");
    if (serial_.empty()) return answer;
    for (const auto &[from, to] : {std::pair(utf16(was), utf16(serial_)), std::pair(Bytes(was), Bytes(serial_))})
      for (size_t at = answer.find(from); at != Bytes::npos; at = answer.find(from, at + from.size()))
        answer.replace(at, from.size(), to);
    return answer;
  }
  int descriptors_errno_;
  std::string serial_;
  std::mutex mu_;
  std::map<std::pair<uint16_t, uint16_t>, std::string> last_;  // (wIndex, wValue): the last OUT data
};

// The descriptors the test hands the library: each an eventfd standing for a usbfs descriptor.
struct Devices {
  std::mutex mu;
  std::map<int, std::pair<std::shared_ptr<Virtual>, std::string>> by_fd;
};
Devices &devices() {
  static Devices d;
  return d;
}

std::shared_ptr<testing::Device> lookup(int fd, std::string &node) {
  std::lock_guard<std::mutex> g(devices().mu);
  auto it = devices().by_fd.find(fd);
  if (it == devices().by_fd.end()) return nullptr;
  node = it->second.second;
  return it->second.first;
}

// A descriptor of `device` at `node` (the caller's own: closed by the Fd's end, as an app closes
// its copy once the library holds its duplicate).
struct Fd {
  int fd = -1;
  Fd(std::shared_ptr<Virtual> device, const std::string &node) {
    fd = ::eventfd(0, EFD_CLOEXEC);
    REQUIRE(fd >= 0);
    std::lock_guard<std::mutex> g(devices().mu);
    devices().by_fd[fd] = {std::move(device), node};
  }
  ~Fd() {
    {
      std::lock_guard<std::mutex> g(devices().mu);
      devices().by_fd.erase(fd);
    }
    ::close(fd);
  }
  Fd(const Fd &) = delete;
  Fd &operator=(const Fd &) = delete;
};

// An empty sysfs tree of the test's own (DEPZ_TEST_SYSFS_ROOT): the system lists no camera.
std::string empty_sysfs() {
  struct Dir {
    std::string path;
    Dir() {
      char t[] = "/tmp/depz-app-cameras-XXXXXX";
      const char *d = ::mkdtemp(t);
      REQUIRE(d != nullptr);
      path = d;
    }
    ~Dir() { ::rmdir(path.c_str()); }  // the program's end
  };
  static const Dir dir;
  return dir.path;
}

using LogFn = std::function<void(depz_log_level, const std::string &)>;

void on_log(void *user, depz_log_level level, const char *, const char *msg) {
  auto *fn = static_cast<LogFn *>(user);
  if (*fn) (*fn)(level, msg);
}

// A context without the web, its log handed to `log`; the stand-ins installed; no system camera
// listed (an empty sysfs tree of the test's own; DEPZ_TEST_NO_DEVICES would refuse the stand-in's
// flash too).
struct Rig {
  depz_context *ctx = nullptr;
  LogFn log;
  Rig() {
    ::setenv("DEPZ_TEST_SYSFS_ROOT", empty_sysfs().c_str(), 1);  // no camera of this machine listed
    ::unsetenv("DEPZ_TEST_NO_DEVICES");
    testing::set_lookup(&lookup);
    depz_config_t cfg;
    depz_config_init(&cfg);
    cfg.calibration_web = cfg.calibration_cache = cfg.correction_local_copy = DEPZ_SWITCH_OFF;
    cfg.log = &on_log;
    cfg.log_user = &log;
    cfg.log_level = DEPZ_LOG_INFO;
    REQUIRE(depz_context_create(&cfg, &ctx) == DEPZ_OK);
  }
  ~Rig() {
    depz_context_release(ctx);
    testing::set_lookup(nullptr);
  }
  json events() {
    json out = json::array();
    depz_camera_event_t e;
    std::memset(&e, 0, sizeof e);
    e.struct_size = sizeof e;
    while (depz_camera_event_wait(ctx, 0, &e) == DEPZ_OK)
      out.push_back({{"kind", e.kind == DEPZ_CAMERA_EVENT_ATTACHED ? "attached" : "detached"},
                     {"serial", std::string(e.camera_serial)}});
    return out;
  }
  size_t system_cameras() {
    depz_attached_list *l = nullptr;
    REQUIRE(depz_list_cameras(ctx, &l) == DEPZ_OK);
    size_t n = 0;
    REQUIRE(depz_attached_list_count(l, &n) == DEPZ_OK);
    depz_attached_list_release(l);
    return n;
  }
};

depz_attached_camera_t attached() {
  depz_attached_camera_t a;
  std::memset(&a, 0, sizeof a);
  a.struct_size = sizeof a;
  return a;
}

depz_scan_options_t no_web() {
  depz_scan_options_t o;
  depz_scan_options_init(&o);
  o.web = 0;
  return o;
}

const char *state_name(depz_camera_state s) {
  switch (s) {
    case DEPZ_CAMERA_USABLE:
      return "usable";
    case DEPZ_CAMERA_NEEDS_UPDATE:
      return "needs_update";
    default:
      return "unusable";
  }
}

json info_of(depz_camera *c) {
  depz_camera_info_t i;
  std::memset(&i, 0, sizeof i);
  i.struct_size = sizeof i;
  REQUIRE(depz_camera_info(c, &i) == DEPZ_OK);
  const char *sources[] = {nullptr, "name", "flash", "web", "frames", "cache"};
  auto opt = [](int32_t has, int32_t v) { return has ? json(v) : json(nullptr); };
  return {{"serial", i.serial},
          {"name", i.name},
          {"camera_family", i.camera_family},
          {"firmware", opt(i.has_firmware, i.firmware)},
          {"calibration_number", opt(i.has_calibration_number, i.calibration_number)},
          {"calibration_scheme", opt(i.has_calibration_scheme, i.calibration_scheme)},
          {"calibration_crc", i.calibration_crc[0] ? json(std::string(i.calibration_crc)) : json(nullptr)},
          {"calibration_source", i.calibration_source > 0 && i.calibration_source < 6
                                     ? json(sources[i.calibration_source])
                                     : json(nullptr)},
          {"read_only", c->read_only}};
}

}  // namespace

TEST_CASE("app-provided cameras: scanned and found through the descriptor, as the reference (vectors app_scan)") {
  // the system's listing on a sysfs tree of the test's own, empty: the added cameras alone (no
  // camera of this machine is read; the library's DEPZ_TEST_NO_DEVICES would refuse the stand-in too)
  const std::string sysfs = empty_sysfs();
  ::setenv("DEPZ_TEST_SYSFS_ROOT", sysfs.c_str(), 1);
  Rig rig;
  // the scan's entries of the added cameras (by the vectors' serial)
  auto scan = [&rig](const std::string &want_serial, bool serials_only) {
    const depz_scan_options_t o = no_web();
    depz_camera_list *l = nullptr;
    REQUIRE(depz_scan_cameras_with_options(rig.ctx, &o, &l) == DEPZ_OK);
    size_t n = 0;
    REQUIRE(depz_camera_list_count(l, &n) == DEPZ_OK);
    json out = json::array();
    for (size_t i = 0; i < n; i++) {
      depz_camera_status_t st;
      std::memset(&st, 0, sizeof st);
      st.struct_size = sizeof st;
      REQUIRE(depz_camera_list_status(l, i, &st) == DEPZ_OK);
      if (std::string(st.serial) != want_serial) continue;
      if (serials_only)
        out.push_back(st.serial);
      else
        out.push_back({{"serial", st.serial},
                       {"state", state_name(st.state)},
                       {"code", st.code == DEPZ_OK ? json(nullptr) : json(depz_status_name(st.code))}});
    }
    depz_camera_list_release(l);
    return out;
  };
  const json &doc = vectors().at("app_scan");
  const std::string serial = doc.at("serial"), node = doc.at("node");
  REQUIRE(rig.system_cameras() == 0);  // find with no serial picks the first camera listed
  auto camera = std::make_shared<Virtual>();
  auto refusing = std::make_shared<Virtual>(ENODEV);
  std::map<int, std::unique_ptr<Fd>> fds;
  fds[3] = std::make_unique<Fd>(camera, node);
  fds[4] = std::make_unique<Fd>(refusing, "/dev/bus/usb/001/004");
  for (const json &step : doc.at("steps")) {
    const std::string op = step.at("op");
    CAPTURE(step.dump());
    json got = json::object();
    if (op == "add") {
      depz_attached_camera_t a = attached();
      const depz_status s = depz_usb_device_add(rig.ctx, fds.at(step.at("usb_fd").get<int>())->fd, &a);
      if (s == DEPZ_OK)
        got["result"] = step.at("result").is_object()
                            ? json{{"name", a.name},
                                   {"serial", a.serial},
                                   {"device", a.device},
                                   {"accessible", a.accessible == 1},
                                   {"app_provided", a.app_provided == 1}}
                            : json(a.serial);
      else
        got["error"] = depz_status_name(s);
      if (step.contains("closed_after")) got["closed_after"] = refusing->closes.load() > 0;
    } else if (op == "scan") {
      const json &want = step.at("result");  // the entries, or (after the device went) the serials
      got["result"] = scan(serial, want.empty() || want.at(0).is_string());
      if (step.contains("closed_after")) got["closed_after"] = camera->closes.load() > 0;
    } else if (op == "find") {
      {
        const depz_scan_options_t o = no_web();
        depz_camera *c = nullptr;
        const std::string want = step.at("serial").is_null() ? "" : step.at("serial").get<std::string>();
        const depz_status s =
            depz_find_camera_with_options(rig.ctx, step.at("serial").is_null() ? nullptr : want.c_str(), &o, &c);
        if (s == DEPZ_OK) {
          got["result"] = info_of(c);
          depz_camera_release(c);
        } else {
          got["error"] = depz_status_name(s);
        }
      }
    } else if (op == "gone") {
      camera->gone = true;
      got["result"] = nullptr;
    }
    got["events"] = rig.events();
    json want = step;
    want.erase("op");
    want.erase("usb_fd");
    want.erase("serial");
    CHECK(got == want);
  }
  CHECK(camera->claims.load() > 0);
  CHECK(camera->claims.load() == camera->releases.load());  // every claim given back
  CHECK_MESSAGE(camera->unknown.empty(), "requests the reference did not make: " << json(camera->unknown).dump());
}

TEST_CASE("app-provided cameras: a log callback that calls back into the library at a queue drop") {
  Rig rig;
  std::atomic<int> drops{0};
  rig.log = [&](depz_log_level level, const std::string &msg) {
    if (level != DEPZ_LOG_WARNING || msg.find("dropped") == std::string::npos) return;
    drops++;
    depz_attached_list *l = nullptr;  // the listing takes the set's lock
    if (depz_list_cameras(rig.ctx, &l) == DEPZ_OK) depz_attached_list_release(l);
    int32_t removed = -1;
    depz_usb_device_remove(rig.ctx, "RRX6L1PSJ0", &removed);  // none: the lock taken and released
  };
  const std::string serial = vectors().at("app_scan").at("serial");
  std::promise<void> done;
  std::future<void> finished = done.get_future();
  std::thread churn([&] {
    for (int i = 0; i < 40; i++) {  // 80 events into a queue of 64: 16 dropped
      Fd fd(std::make_shared<Virtual>(), "/dev/bus/usb/001/003");
      depz_attached_camera_t a = attached();
      if (depz_usb_device_add(rig.ctx, fd.fd, &a) != DEPZ_OK) break;
      int32_t removed = 0;
      depz_usb_device_remove(rig.ctx, serial.c_str(), &removed);
    }
    done.set_value();
  });
  if (finished.wait_for(std::chrono::seconds(30)) != std::future_status::ready) {
    std::fprintf(stderr, "a log callback that calls back into the library deadlocked\n");
    std::fflush(stderr);
    std::_Exit(1);  // the churn thread holds the lock for ever: no clean end
  }
  churn.join();
  CHECK(drops.load() == 16);
}

TEST_CASE("app-provided cameras: a blocked wait notices a device that is gone within the check period") {
  Rig rig;
  auto camera = std::make_shared<Virtual>();
  Fd fd(camera, "/dev/bus/usb/001/003");
  depz_attached_camera_t a = attached();
  REQUIRE(depz_usb_device_add(rig.ctx, fd.fd, &a) == DEPZ_OK);
  REQUIRE(rig.events().size() == 1);
  std::thread unplug([&] {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    camera->gone = true;
  });
  const auto t0 = std::chrono::steady_clock::now();
  depz_camera_event_t e;
  std::memset(&e, 0, sizeof e);
  e.struct_size = sizeof e;
  const depz_status s = depz_camera_event_wait(rig.ctx, 10000, &e);
  const double waited = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  unplug.join();
  REQUIRE(s == DEPZ_OK);
  CHECK(e.kind == DEPZ_CAMERA_EVENT_DETACHED);
  CHECK(std::string(e.camera_serial) == std::string(a.serial));
  CHECK(waited < 3.0);  // the check period is 1 s (GONE_CHECK_S)
  CHECK(camera->closes.load() > 0);
}

TEST_CASE("app-provided cameras: a camera whose node another takes leaves with a detached") {
  Rig rig;
  const std::string first = vectors().at("app_scan").at("serial");
  std::string second = first;
  second.back() = second.back() == 'A' ? 'B' : 'A';
  Fd a_fd(std::make_shared<Virtual>(), "/dev/bus/usb/001/010");
  Fd b_fd(std::make_shared<Virtual>(0, second), "/dev/bus/usb/001/011");
  Fd b_again(std::make_shared<Virtual>(0, second), "/dev/bus/usb/001/010");
  depz_attached_camera_t a = attached();
  REQUIRE(depz_usb_device_add(rig.ctx, a_fd.fd, &a) == DEPZ_OK);
  REQUIRE(depz_usb_device_add(rig.ctx, b_fd.fd, &a) == DEPZ_OK);
  CHECK(std::string(a.serial) == second);
  REQUIRE(rig.events().size() == 2);
  REQUIRE(depz_usb_device_add(rig.ctx, b_again.fd, &a) == DEPZ_OK);
  const json events = rig.events();
  REQUIRE(events.size() == 3);
  CHECK(std::count(events.begin(), events.end(), json{{"kind", "detached"}, {"serial", first}}) == 1);
  CHECK(std::count(events.begin(), events.end(), json{{"kind", "detached"}, {"serial", second}}) == 1);
  CHECK(events[2] == json{{"kind", "attached"}, {"serial", second}});
}

TEST_CASE("app-provided cameras: a blocked wait wakes when another thread adds a device") {
  Rig rig;
  Fd fd(std::make_shared<Virtual>(), "/dev/bus/usb/001/003");
  std::thread add([&] {
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    depz_attached_camera_t a = attached();
    CHECK(depz_usb_device_add(rig.ctx, fd.fd, &a) == DEPZ_OK);
  });
  const auto t0 = std::chrono::steady_clock::now();
  depz_camera_event_t e;
  std::memset(&e, 0, sizeof e);
  e.struct_size = sizeof e;
  const depz_status s = depz_camera_event_wait(rig.ctx, -1, &e);
  const double waited = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
  add.join();
  REQUIRE(s == DEPZ_OK);
  CHECK(e.kind == DEPZ_CAMERA_EVENT_ATTACHED);
  CHECK(waited < 2.0);
}
