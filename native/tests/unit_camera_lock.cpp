// SPDX-License-Identifier: Apache-2.0
//
// The camera's write lock (src/platform/camera_lock.hpp): the keys of
// contracts/sdk/camera_lock_keys.json (the reference's depz_camera_metadata_codec._camlock.port_key),
// scans share and a writer excludes, a writer's bounded wait, a holder that dies
// releases it (POSIX: a child killed while it holds it), the lock files' rules.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>

#include <nlohmann/json.hpp>

#include "platform/avf_rules.hpp"
#include "platform/camera_listing.hpp"
#include "platform/camera_lock.hpp"
#include "platform/windows_enum.hpp"

#if !defined(_WIN32)
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;
using depz::platform::CameraLock;
using depz::platform::camera_lock_key;

namespace {

struct OwnDir {
  fs::path path;
  OwnDir() {
    std::random_device rd;
    for (int i = 0; i < 100 && path.empty(); i++) {
      const fs::path p = fs::temp_directory_path() / ("depz-camlock-" + std::to_string(rd()) + std::to_string(rd()));
      std::error_code ec;
      if (fs::create_directory(p, ec)) path = p;
    }
    REQUIRE(!path.empty());
  }
  ~OwnDir() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};

}  // namespace

TEST_CASE("camera lock keys: the contract's vectors") {
  const char *dir = std::getenv("DEPZ_CONTRACTS_DIR");
  if (dir == nullptr || *dir == '\0') {
    MESSAGE("skipped: no DEPZ_CONTRACTS_DIR (the parity family camera-lock-keys checks the vectors)");
    return;
  }
  const fs::path file = fs::path(dir) / "sdk" / "camera_lock_keys.json";
  if (!fs::exists(file)) {  // the open build's contracts are a subset
    MESSAGE("skipped: no sdk/camera_lock_keys.json in DEPZ_CONTRACTS_DIR (the parity family camera-lock-keys checks the vectors)");
    return;
  }
  std::ifstream in(file);
  REQUIRE(in.good());
  const nlohmann::json v = nlohmann::json::parse(in);
  int n = 0;
  for (const auto &c : v.at("keys")) {
    std::optional<std::string> port;
    if (c.at("port").is_string()) port = c.at("port").get<std::string>();
    const std::string serial = c.contains("serial") ? c.at("serial").get<std::string>() : "";
    CAPTURE(c.dump());
    CHECK(camera_lock_key(port, serial) == std::optional<std::string>(c.at("key").get<std::string>()));
    n++;
  }
  CHECK(n >= 8);
  CHECK_FALSE(camera_lock_key(std::nullopt, "").has_value());
}

TEST_CASE("camera lock keys of the listings: Windows' location path, macOS' locationID, Linux's sysfs name") {
  using namespace depz::platform;
  const std::string name = "DEPZ Varius RN8P7C9IN2-1-1-81-c6e7";
  // Windows: the USB device's first location path (the reference's _usb_ports / windows_port)
  NamedCaptureFacts w;
  w.captures.push_back({name, 0});
  w.usb_devices.push_back({name, "RN8P7C9IN2-1-1-81-c6e7", "1bcf", "e026",
                           win::windows_port({"PCIROOT(0)#PCI(1400)#USBROOT(0)#USB(2)#USB(3)", "ACPI(_SB_)"},
                                             "USB\\ROOT_HUB30\\4&2D1E2C4&0&0", "Port_#0003.Hub_#0001")});
  auto listed = list_windows(w);
  REQUIRE(listed.size() == 1);
  CHECK(camera_lock_key(listed[0].usb_port, listed[0].serial) ==
        std::optional<std::string>("port-PCIROOT_0__PCI_1400__USBROOT_0__USB_2__USB_3_"));
  // no location path: the hub's node, "#", the port text (the vector's second Windows key)
  CHECK(win::windows_port({}, "USB\\ROOT_HUB30\\4&2D1E2C4&0&0", "Port_#0003.Hub_#0001") ==
        "USB\\ROOT_HUB30\\4&2D1E2C4&0&0#Port_#0003.Hub_#0001");
  CHECK(win::windows_port({}, "", "Port_#0001.Hub_#0002") == "?#Port_#0001.Hub_#0002");
  // a device the listing could not tie to a port: the serial's key
  NamedCaptureFacts none;
  none.captures.push_back({name, 0});
  none.usb_devices.push_back({name, "RN8P7C9IN2-1-1-81-c6e7", "1bcf", "e026", std::nullopt});
  listed = list_windows(none);
  REQUIRE(listed.size() == 1);
  CHECK(camera_lock_key(listed[0].usb_port, listed[0].serial) == std::optional<std::string>("serial-RN8P7C9IN2"));
  // macOS: the locationID as 0x + 8 lower-case hex digits
  CHECK(avf::macos_port(0x14200000) == "0x14200000");
  CHECK(avf::macos_port(0x1100000) == "0x01100000");
  avf::RegistryDevice r;
  r.vid = 0x1bcf;
  r.pid = 0xe026;
  r.name = name;
  r.usb_serial = "RN8P7C9IN2-1-1-81-c6e7";
  r.location_id = 0x14200000;
  const NamedCaptureFacts m = macos_listing_facts({{0, name}}, {r});
  listed = list_macos(m);
  REQUIRE(listed.size() == 1);
  CHECK(camera_lock_key(listed[0].usb_port, listed[0].serial) == std::optional<std::string>("port-0x14200000"));
}

TEST_CASE("camera lock: scans share, a writer excludes and waits bounded") {
  OwnDir own;
  const std::string d = own.path.string();
  CameraLock a = CameraLock::try_shared("port-1-2", d);
  CameraLock b = CameraLock::try_shared("port-1-2", d);
  REQUIRE(a.held());
  REQUIRE(b.held());
  const auto t0 = std::chrono::steady_clock::now();
  CHECK_FALSE(CameraLock::hold_exclusive("port-1-2", d, 200).held());
  CHECK(std::chrono::steady_clock::now() - t0 >= std::chrono::milliseconds(150));
  a.release();
  b.release();
  CameraLock w = CameraLock::hold_exclusive("port-1-2", d, 0);
  REQUIRE(w.held());
  CHECK_FALSE(CameraLock::try_shared("port-1-2", d).held());  // a scan never waits: busy at once
  CameraLock moved = std::move(w);
  CHECK(moved.held());
  CHECK_FALSE(w.held());
  moved.release();
  CHECK(CameraLock::try_shared("port-1-2", d).held());
}

#if !defined(_WIN32)
TEST_CASE("camera lock: a holder that dies releases it; files 0666; links and other files refused") {
  OwnDir own;
  const std::string d = own.path.string();
  int ready[2];
  REQUIRE(pipe(ready) == 0);
  const pid_t child = fork();
  REQUIRE(child >= 0);
  if (child == 0) {
    CameraLock held = CameraLock::hold_exclusive("port-9-9", d, 2000);
    const char c = held.held() ? 'y' : 'n';
    (void)!write(ready[1], &c, 1);
    for (;;) pause();
  }
  char c = 0;
  REQUIRE(read(ready[0], &c, 1) == 1);
  REQUIRE(c == 'y');
  CHECK_FALSE(CameraLock::try_shared("port-9-9", d).held());
  kill(child, SIGKILL);
  int status = 0;
  waitpid(child, &status, 0);
  CHECK(CameraLock::hold_exclusive("port-9-9", d, 1000).held());
  close(ready[0]);
  close(ready[1]);

  const mode_t old = umask(077);
  CHECK(CameraLock::try_shared("port-m", d).held());
  umask(old);
  struct stat st {};
  REQUIRE(stat((own.path / "port-m.lock").c_str(), &st) == 0);
  CHECK((st.st_mode & 0777) == 0666);

  std::ofstream(own.path / "victim") << "x";
  fs::create_symlink(own.path / "victim", own.path / "port-l.lock");
  CHECK_THROWS(CameraLock::try_shared("port-l", d));
  fs::create_directory(own.path / "port-dir.lock");
  CHECK_THROWS(CameraLock::try_shared("port-dir", d));
}

TEST_CASE("camera lock: another user's file, read-only to this one, is locked all the same") {
  // (root may write any file: there the case checks only that the lock is taken)
  OwnDir own;
  const std::string d = own.path.string();
  const fs::path file = own.path / "port-r.lock";
  std::ofstream(file).close();
  REQUIRE(chmod(file.c_str(), 0444) == 0);
  const CameraLock held = CameraLock::hold_exclusive("port-r", d, 0);
  REQUIRE(held.held());
  CHECK_FALSE(CameraLock::try_shared("port-r", d).held());
  struct stat st {};
  REQUIRE(stat(file.c_str(), &st) == 0);
  CHECK((st.st_mode & 0777) == 0444);  // the other user's file as it was
}
#endif
