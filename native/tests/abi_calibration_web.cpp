// SPDX-License-Identifier: Apache-2.0
//
// The calibration website seen from a program's calls (depz_config_t.calibration_web*): switched off
// nothing touches the network, a name lookup that never returns ends with the call's time limit, and a
// first address that swallows everything leaves time for the second.
// The reference's tests/test_calibration_sources.py (test_switched_off_nothing_touches_the_network,
// test_switched_on_the_same_calls_do_use_the_network, test_a_name_that_never_resolves,
// test_the_first_address_does_not_use_up_the_time).
// As the reference replaces socket.getaddrinfo and socket.connect, this program defines getaddrinfo
// and connect itself: the system's libcurl, loaded by the library, then calls these (Linux only:
// CMakeLists.txt). No camera and no site: a sysfs tree and the stand-in camera, a server on 127.0.0.1.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "abi_recalibration_scene.hpp"

#include <arpa/inet.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <random>

#include "http_test_server.hpp"

namespace fs = std::filesystem;
using recal_scene::reached;

namespace {

std::atomic<int> g_lookups{0}, g_connects{0};
constexpr const char *kDeadAddress = "127.0.0.9";
std::atomic<bool> g_dead_first{false};  // every name has two addresses: kDeadAddress, then this machine's
std::atomic<int> g_dead_connects{0};

// While `stuck`, a lookup waits; let go, it ends with this machine's address after all.
struct Lookup {
  std::mutex mu;
  std::condition_variable changed;
  bool stuck = false;
  int ended = 0;
} g_lookup;

}  // namespace

extern "C" __attribute__((visibility("default"))) int getaddrinfo(const char *node, const char *service,
                                                                  const addrinfo *hints, addrinfo **res) {
  static const auto real = reinterpret_cast<decltype(&getaddrinfo)>(dlsym(RTLD_NEXT, "getaddrinfo"));
  g_lookups++;
  if (g_dead_first) {
    addrinfo *second = nullptr;
    int failed = real("127.0.0.1", service, hints, &second);
    if (failed == 0) failed = real(kDeadAddress, service, hints, res);
    if (failed != 0) return failed;
    addrinfo *last = *res;
    while (last->ai_next != nullptr) last = last->ai_next;
    last->ai_next = second;  // (glibc's freeaddrinfo frees a list entry by entry)
    return 0;
  }
  std::unique_lock<std::mutex> lock(g_lookup.mu);
  if (!g_lookup.stuck) {
    lock.unlock();
    return real(node, service, hints, res);
  }
  g_lookup.changed.wait_for(lock, std::chrono::seconds(60), [] { return !g_lookup.stuck; });
  const int r = real("127.0.0.1", service, hints, res);
  g_lookup.ended++;
  g_lookup.changed.notify_all();
  return r;
}

extern "C" __attribute__((visibility("default"))) int connect(int fd, const sockaddr *to, socklen_t size) {
  static const auto real = reinterpret_cast<decltype(&connect)>(dlsym(RTLD_NEXT, "connect"));
  if (to != nullptr && (to->sa_family == AF_INET || to->sa_family == AF_INET6)) g_connects++;
  if (to != nullptr && to->sa_family == AF_INET &&
      reinterpret_cast<const sockaddr_in *>(to)->sin_addr.s_addr == inet_addr(kDeadAddress))
    g_dead_connects++;
  return real(fd, to, size);
}

namespace {

constexpr const char *kNamed = "PRX6L1PSJ4";    // the sysfs tree's camera, an Odin (contracts/cameras/resolve.json)
constexpr const char *kStandIn = "VRX6L1PSJ4";  // the stand-in's: stored_correction_vectors.json

// find_camera's answer for it when the website gives nothing either: its flash could not be read
// (details flash_read_failed), so nobody knows that it has no calibration.
constexpr depz_status kNone = DEPZ_E_IO_ERROR;

// An environment variable for a scope; none: removed.
struct Env {
  std::string name;
  std::optional<std::string> was;
  Env(const char *n, std::optional<std::string> value) : name(n) {
    if (const char *v = std::getenv(n)) was = v;
    set(value);
  }
  ~Env() { set(was); }
  Env(const Env &) = delete;
  Env &operator=(const Env &) = delete;

 private:
  void set(const std::optional<std::string> &v) {
    if (v) setenv(name.c_str(), v->c_str(), 1);
    else unsetenv(name.c_str());
  }
};

struct Folder {
  fs::path path;
  Folder() {
    std::random_device rd;
    path = fs::temp_directory_path() / ("depz-abi-calibration-web-" + std::to_string(rd()) + "-" + std::to_string(rd()));
    fs::create_directories(path);
  }
  ~Folder() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};

void put(const fs::path &p, const std::string &text) {
  fs::create_directories(p.parent_path());
  std::ofstream(p) << text;
}

// A sysfs tree with one camera of today: its name says number 2, scheme 81 and the crc, its video
// node does not exist and an Odin sends no first frames, so its calibration is nowhere but
// on the website.
fs::path sysfs_tree(const fs::path &root) {
  const std::string label = std::string("DEPZ Odin ") + kNamed + "-1-2-81-ccb6";
  const fs::path usb = root / "devices" / "usb3" / "3-2";
  put(usb / "idVendor", "1bcf\n");
  put(usb / "idProduct", "e063\n");
  put(usb / "product", label + "\n");
  put(usb / "serial", std::string(kNamed) + "-1-2-81-ccb6\n");
  fs::create_directories(usb / "3-2:1.0");
  const fs::path node = root / "class" / "video4linux" / "video96";
  put(node / "index", "0\n");
  put(node / "name", label + "\n");
  fs::create_directory_symlink(usb / "3-2:1.0", node / "device");
  return root;
}

struct Program {
  depz_context *ctx = nullptr;
  Program(const std::string &url, bool web, double timeout_s, const fs::path &data) {
    const std::string data_dir = data.string();
    depz_config_t cfg;
    depz_config_init(&cfg);
    cfg.data_dir = data_dir.c_str();
    cfg.calibration_web = web ? DEPZ_SWITCH_ON : DEPZ_SWITCH_OFF;
    cfg.calibration_web_url = url.c_str();
    cfg.calibration_web_timeout_s = timeout_s;
    cfg.calibration_cache = cfg.correction_local_copy = cfg.correction_store = DEPZ_SWITCH_ON;
    REQUIRE(depz_context_create(&cfg, &ctx) == DEPZ_OK);
  }
  ~Program() { depz_context_release(ctx); }
};

// kDeadAddress at `port` as a route that swallows everything: a listener whose queue is full, so that the
// kernel drops every further connection request without an answer.
struct DeadAddress {
  std::vector<int> fds;
  sockaddr_in at{};
  explicit DeadAddress(uint16_t port) {
    at.sin_family = AF_INET;
    at.sin_addr.s_addr = inet_addr(kDeadAddress);
    at.sin_port = htons(port);
    fds.push_back(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
    REQUIRE(::bind(fds[0], reinterpret_cast<const sockaddr *>(&at), sizeof at) == 0);
    REQUIRE(::listen(fds[0], 0) == 0);
    bool dead = false;
    for (int i = 0; i < 8 && !dead; i++) dead = !answers();
    REQUIRE(dead);
  }
  bool answers() {
    const int fd = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    REQUIRE(fd >= 0);
    fds.push_back(fd);
    if (::connect(fd, reinterpret_cast<const sockaddr *>(&at), sizeof at) == 0) return true;
    pollfd p{fd, POLLOUT, 0};
    return ::poll(&p, 1, 300) == 1;
  }
  ~DeadAddress() {
    for (const int fd : fds) ::close(fd);
  }
  DeadAddress(const DeadAddress &) = delete;
  DeadAddress &operator=(const DeadAddress &) = delete;
};

// The scan's one camera, the sysfs tree's (the list is released).
void check_named(depz_camera_list *l) {
  size_t n = 0;
  REQUIRE(depz_camera_list_count(l, &n) == DEPZ_OK);
  CHECK(n == 1);
  if (n == 1) {
    depz_camera_status_t st{};
    st.struct_size = sizeof st;
    REQUIRE(depz_camera_list_status(l, 0, &st) == DEPZ_OK);
    CHECK(std::string(st.serial) == kNamed);
    CHECK(st.code == kNone);
  }
  depz_camera_list_release(l);
}

}  // namespace

TEST_CASE("calibration_web off: no call of a program touches the network; on, each of the same calls does") {
  const Env no_proxy("no_proxy", "127.0.0.1");
  depz::testing::HttpTestServer site;  // no route: every request is answered 404
  // every way a program's calls have to the website, and how often each used the network
  const auto use_everything = [&](bool web) {
    const Folder dir;
    const Program c(site.url(""), web, 5.0, dir.path / "data");
    std::map<std::string, int> used;
    const auto step = [&](const std::string &name, const std::function<void()> &call) {
      CAPTURE(name);
      const int before = g_lookups + g_connects;
      call();
      used[name] = g_lookups + g_connects - before;
    };
    {
      // (the caller's block of real devices would refuse the tree's node before it is looked for)
      const Env tree("DEPZ_TEST_SYSFS_ROOT", std::nullopt), no_block("DEPZ_TEST_NO_DEVICES", std::nullopt);
      setenv("DEPZ_TEST_SYSFS_ROOT", sysfs_tree(dir.path / "sys").c_str(), 1);
      step("find", [&] {
        depz_camera *none = nullptr;
        CHECK(depz_find_camera(c.ctx, kNamed, &none) == kNone);
        CHECK(none == nullptr);
      });
      step("scan", [&] {
        depz_camera_list *l = nullptr;
        REQUIRE(depz_scan_cameras(c.ctx, &l) == DEPZ_OK);
        check_named(l);
      });
    }
    const char *contracts = std::getenv("DEPZ_CONTRACTS_DIR");
    REQUIRE(contracts != nullptr);
    const json v = json::parse(std::ifstream(fs::path(contracts) / "recalibration" / "stored_correction_vectors.json"));
    // a file of this call's own: the stand-in keeps its storage controls per file
    const fs::path file = dir.path / "stand_in.json";
    put(file, json{{"calibration", v["calibration"]}, {"serial", kStandIn}, {"ptz", true}, {"base_record", v["base_record"]}}.dump());
    const Env blocked("DEPZ_TEST_NO_DEVICES", std::nullopt), stand_in("DEPZ_TEST_STAND_IN_CAMERA", std::nullopt);
    setenv("DEPZ_TEST_NO_DEVICES", "1", 1);
    setenv("DEPZ_TEST_STAND_IN_CAMERA", file.string().c_str(), 1);
    depz_camera *cam = nullptr;
    REQUIRE(depz_find_camera(c.ctx, kStandIn, &cam) == DEPZ_OK);
    step("stored correction", [&] {
      int32_t stored = -1;
      double terms[4];
      CHECK(depz_camera_stored_correction(cam, &stored, terms) == DEPZ_OK);
      CHECK(stored == 0);
    });
    depz_pipeline *p = nullptr;
    // what the library's own threads send: waited for where something is to come, else given its time
    const auto settle = [&](int before) {
      if (web) CHECK(reached([&] { return g_lookups + g_connects > before; }, 10000));
      else std::this_thread::sleep_for(std::chrono::milliseconds(500));
    };
    step("a pipeline", [&] {
      const int before = g_lookups + g_connects;
      depz_source *s = nullptr;
      REQUIRE(depz_source_create_camera(cam, nullptr, 0, 0, &s) == DEPZ_OK);
      depz_recal_config_t rc;
      depz_recal_config_init(&rc);
      rc.mode = DEPZ_RECAL_MANUAL;
      depz_pipeline_config_t cfg;
      depz_pipeline_config_init(&cfg);
      cfg.output_drop_policy = DEPZ_DROP_OLDEST;
      cfg.recalibration = &rc;
      REQUIRE(depz_pipeline_create(s, nullptr, 0, &cfg, &p) == DEPZ_OK);
      depz_source_release(s);
      REQUIRE(depz_pipeline_start(p, nullptr, nullptr) == DEPZ_OK);
      depz_frame *f = nullptr;
      REQUIRE(depz_pipeline_get(p, 10000, &f) == DEPZ_OK);
      depz_frame_release(f);
      settle(before);  // the recalibration thread's one read of the web copy
    });
    step("a recalibration's reset", [&] {
      const int before = g_lookups + g_connects;
      CHECK(depz_recal_reset(p, 10000) == DEPZ_OK);
      CHECK(std::string(recal_scene::status(p).storage) == "camera");
      settle(before);  // the upload thread
    });
    depz_pipeline_stop(p);
    depz_pipeline_release(p);
    step("clear correction", [&] { CHECK(depz_camera_clear_correction(cam) == DEPZ_OK); });
    depz_camera_release(cam);
    return used;
  };
  g_lookups = g_connects = 0;
  const std::map<std::string, int> off = use_everything(false);
  CHECK(off.size() == 6);
  CHECK(g_lookups == 0);  // also between the steps
  CHECK(g_connects == 0);
  CHECK(site.seen().empty());
  // the check above can fail: the same calls, the switch on
  for (const auto &[name, n] : use_everything(true)) {
    CAPTURE(name);
    CHECK(n > 0);
  }
  CHECK(site.seen().size() >= 6);
}

TEST_CASE("a name lookup that never returns: the call ends after calibration_web_timeout_s, nothing is sent later") {
  constexpr double kLimit = 0.4, kSlack = 1.5;  // the reference's: a loaded machine, far below the other limits
  const Folder dir;
  depz::testing::HttpTestServer site;
  // the name is no site's, and the lookup is this program's own: nothing leaves this machine
  const Env loopback("DEPZ_TEST_LOOPBACK_ONLY", std::nullopt);
  const Env proxy("http_proxy", std::nullopt), all("all_proxy", std::nullopt), all_upper("ALL_PROXY", std::nullopt);
  const Env tree("DEPZ_TEST_SYSFS_ROOT", std::nullopt), no_block("DEPZ_TEST_NO_DEVICES", std::nullopt);
  setenv("DEPZ_TEST_SYSFS_ROOT", sysfs_tree(dir.path / "sys").c_str(), 1);
  const Program c("http://calibration.invalid:" + std::to_string(site.port()), true, kLimit, dir.path / "data");
  g_lookups = 0;
  {
    std::lock_guard<std::mutex> lock(g_lookup.mu);
    g_lookup.stuck = true;
    g_lookup.ended = 0;
  }
  int calls = 0;
  for (const bool scan : {false, true}) {
    CAPTURE(scan);
    const auto began = std::chrono::steady_clock::now();
    depz_camera *cam = nullptr;
    depz_camera_list *l = nullptr;
    if (scan) CHECK(depz_scan_cameras(c.ctx, &l) == DEPZ_OK);
    else CHECK(depz_find_camera(c.ctx, kNamed, &cam) == kNone);
    const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
    if (scan) check_named(l);
    calls++;
    CHECK(took >= kLimit - 0.05);
    CHECK(took < kLimit + kSlack * recal_scene::kSanitizerDeadlineFactor);
    CHECK(g_lookups == calls);  // one lookup, and it is still under way
  }
  std::unique_lock<std::mutex> lock(g_lookup.mu);
  CHECK(g_lookup.ended == 0);
  g_lookup.stuck = false;
  g_lookup.changed.notify_all();
  CHECK(g_lookup.changed.wait_for(lock, std::chrono::seconds(10), [&] { return g_lookup.ended == calls; }));
  lock.unlock();
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  CHECK(site.seen().empty());
}

TEST_CASE("a website whose first address is dead: the second one is asked within the call's time") {
  // as an IPv6 route that swallows everything beside an IPv4 one that works. The share of the time each address
  // gets is libcurl's; that the limit the SDK gives it leaves the second one its turn is what is checked
  constexpr double kLimit = 2.0;  // calibration_web_timeout_s as it is by default
  const Folder dir;
  depz::testing::HttpTestServer site;  // no route: 404, which is an answer
  DeadAddress dead(site.port());
  const Env loopback("DEPZ_TEST_LOOPBACK_ONLY", std::nullopt);  // (the lookup is this program's own)
  const Env proxy("http_proxy", std::nullopt), all("all_proxy", std::nullopt), all_upper("ALL_PROXY", std::nullopt);
  const Env tree("DEPZ_TEST_SYSFS_ROOT", std::nullopt), no_block("DEPZ_TEST_NO_DEVICES", std::nullopt);
  setenv("DEPZ_TEST_SYSFS_ROOT", sysfs_tree(dir.path / "sys").c_str(), 1);
  const Program c("http://calibration.invalid:" + std::to_string(site.port()), true, kLimit, dir.path / "data");
  g_dead_connects = 0;
  g_dead_first = true;
  const auto began = std::chrono::steady_clock::now();
  depz_camera *cam = nullptr;
  const depz_status found = depz_find_camera(c.ctx, kNamed, &cam);
  const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
  g_dead_first = false;
  CHECK(found == kNone);
  CHECK(g_dead_connects >= 1);           // it was tried
  CHECK_FALSE(dead.answers());           // and is dead still
  REQUIRE(site.seen().size() >= 1);      // the second one was asked
  CHECK(site.seen()[0].path.find(kNamed) != std::string::npos);
  CHECK(took < kLimit + 1.5 * recal_scene::kSanitizerDeadlineFactor);
}
