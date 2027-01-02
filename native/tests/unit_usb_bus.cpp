// SPDX-License-Identifier: Apache-2.0
//
// Who shares a camera's USB bus (platform/usb_bus.hpp), from a sysfs tree made here: the descriptors are a
// real camera's (contracts/usbfs), the alternate settings in force say who streams.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <unistd.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

#include <nlohmann/json.hpp>

#include "platform/usb_bus.hpp"

namespace fs = std::filesystem;
using depz::platform::usb_bus_load;

namespace {

std::string camera_descriptors() {
  const char *dir = std::getenv("DEPZ_CONTRACTS_DIR");
  REQUIRE(dir != nullptr);
  std::ifstream in(fs::path(dir) / "usbfs" / "vectors.json");
  const std::string hex = nlohmann::json::parse(in)["camera"]["descriptors_hex"];
  std::string out;
  for (size_t i = 0; i + 1 < hex.size(); i += 2) out += static_cast<char>(std::stoi(hex.substr(i, 2), nullptr, 16));
  return out;
}

struct Tree {
  fs::path root = fs::temp_directory_path() / ("depz-usb-bus-" + std::to_string(::getpid()));
  Tree() { fs::create_directories(root / "bus/usb/devices"); }
  ~Tree() {
    std::error_code ec;
    fs::remove_all(root, ec);
  }
  static void put(const fs::path &p, const std::string &text) { std::ofstream(p, std::ios::binary) << text; }
  // A camera at a port; alt: the alternate setting of its video interface (0: it does not stream).
  void camera(const std::string &port, const std::string &serial, int alt, int video, const char *speed = "480") {
    const fs::path d = root / "bus/usb/devices" / port;
    fs::create_directories(d);
    put(d / "speed", std::string(speed) + "\n");
    put(d / "busnum", port.substr(0, port.find('-')) + "\n");
    put(d / "devnum", std::to_string(video + 4) + "\n");
    put(d / "bConfigurationValue", "1\n");
    put(d / "idVendor", "1bcf\n");
    put(d / "idProduct", "e026\n");
    put(d / "product", "DEPZ Varius " + serial + "\n");
    put(d / "serial", "DEPZ Varius " + serial + "\n");
    put(d / "descriptors", camera_descriptors());
    for (int k = 0; k < 2; k++) {
      const fs::path i = d / (port + ":1." + std::to_string(k));
      fs::create_directories(i);
      put(i / "bInterfaceNumber", "0" + std::to_string(k) + "\n");
      put(i / "bAlternateSetting", (k == 1 && alt > 9 ? "" : " ") + std::to_string(k == 1 ? alt : 0) + "\n");
    }
    const fs::path node = root / "class/video4linux" / ("video" + std::to_string(video));
    fs::create_directories(node);
    fs::create_directory_symlink(d / (port + ":1.1"), node / "device");
  }
};

}  // namespace

TEST_CASE("two cameras that stream behind one port: both sums, and more than the bus carries") {
  Tree t;
  t.camera("1-1.1", "RNAB12CD34", 11, 0);
  t.camera("1-1.2", "RVAB12CD34", 11, 2);
  const auto load = usb_bus_load("/dev/video0", t.root.string());
  REQUIRE(load);
  CHECK(load->usb_port == "1-1.1");
  CHECK(load->own_bytes == 3060);
  REQUIRE(load->others.size() == 1);
  CHECK(load->others[0].usb_port == "1-1.2");
  CHECK(load->others[0].bytes == 3060);
  CHECK(load->others[0].same_link);
  CHECK(load->names(true) == "camera RVAB12CD34");
  CHECK(load->link_bytes() == 6120);
  CHECK(load->over());
  // the same camera by its usbfs node
  const auto by_node = usb_bus_load("/dev/bus/usb/001/004", t.root.string());
  REQUIRE(by_node);
  CHECK(by_node->usb_port == "1-1.1");
}

TEST_CASE("who does not count: a camera that does not stream, one of another bus, a slower device, a smaller share") {
  Tree t;
  t.camera("1-1.1", "RNAB12CD34", 11, 0);
  SUBCASE("it does not stream") { t.camera("1-1.2", "RVAB12CD34", 0, 2); }
  SUBCASE("another bus") { t.camera("3-1.2", "RVAB12CD34", 11, 2); }
  SUBCASE("full speed") { t.camera("1-1.2", "RVAB12CD34", 11, 2, "12"); }
  const auto load = usb_bus_load("/dev/video0", t.root.string());
  REQUIRE(load);
  CHECK(load->others.empty());
  CHECK_FALSE(load->over());
}

TEST_CASE("neighbours that are no proof: one that leaves room, one at another port of the computer") {
  Tree t;
  t.camera("1-1.1", "RNAB12CD34", 11, 0);
  bool same = true;
  SUBCASE("2880 bytes") { t.camera("1-1.2", "RVAB12CD34", 10, 2); }
  SUBCASE("another port") {
    t.camera("1-2", "RVAB12CD34", 11, 2);
    same = false;
  }
  const auto load = usb_bus_load("/dev/video0", t.root.string());
  REQUIRE(load);
  REQUIRE(load->others.size() == 1);
  CHECK(load->others[0].same_link == same);
  CHECK(load->names(false) == "camera RVAB12CD34");
  CHECK_FALSE(load->over());
}

TEST_CASE("a camera the system does not tell of, and one on a faster bus: nothing is said") {
  Tree t;
  t.camera("2-1", "RNAB12CD34", 11, 0, "5000");
  CHECK_FALSE(usb_bus_load("/dev/video0", t.root.string()));
  CHECK_FALSE(usb_bus_load("/dev/video7", t.root.string()));
}

TEST_CASE("what helps depends on the computer's ports") {
  using depz::platform::usb_bus_advice;
  CHECK(usb_bus_advice("Raspberry Pi 4 Model B Rev 1.4").find("share one bus") != std::string::npos);
  CHECK(usb_bus_advice("Raspberry Pi 5 Model B Rev 1.1").find("two blue USB ports") != std::string::npos);
  CHECK(usb_bus_advice("Orange Pi 5 Plus").find("another USB controller") != std::string::npos);
}
