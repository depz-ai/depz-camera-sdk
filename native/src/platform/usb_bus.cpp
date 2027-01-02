// SPDX-License-Identifier: Apache-2.0
//
// The load of a camera's USB 2 bus: usb_bus.hpp.
#include "platform/usb_bus.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>

#include <nlohmann/json.hpp>

#include "cameras/name_rule.hpp"
#include "cameras/test_machine.hpp"
#if defined(__linux__)
#include "platform/linux_enum.hpp"
#endif

namespace depz::platform {

namespace {
std::string joined(const std::vector<std::string> &names) {
  std::string out;
  for (size_t k = 0; k < names.size(); k++) out += (k == 0 ? "" : k + 1 == names.size() ? " and " : ", ") + names[k];
  return out;
}
}  // namespace

std::string usb_link_of(const std::string &usb_port) { return usb_port.substr(0, usb_port.find('.')); }

std::string usb_bus_advice(const std::string &board) {
  std::string model = board;
#if defined(__linux__)
  if (model.empty()) {
    std::ifstream in(cameras::machine_path("/proc/device-tree/model"));
    std::getline(in, model, '\0');
  }
#endif
  const auto is = [&](const char *name) { return model.rfind(name, 0) == 0; };
  // The board's four ports: one bus for all of them; two controllers, each with one blue and one black port
  if (is("Raspberry Pi 4 ")) return "use one of them at a time: the four USB ports of a Raspberry Pi 4 share one bus";
  if (is("Raspberry Pi 5 ")) return "plug one camera into each of the two blue USB ports, without a hub";
  return "use one of them at a time, or plug one into a port of another USB controller, without a hub";
}

std::string BusNeighbour::words() const {
  if (!serial.empty()) return "camera " + serial;
  return name.empty() ? "a device at USB port " + usb_port : name;
}

int BusLoad::link_bytes() const {
  int sum = own_bytes;
  for (const BusNeighbour &n : others) sum += n.same_link ? n.bytes : 0;
  return sum;
}

std::string BusLoad::names(bool link_only) const {
  std::vector<std::string> out;
  for (const BusNeighbour &n : others)
    if (n.same_link || !link_only) out.push_back(n.words());
  return joined(out);
}

std::string BusLoad::others_json() const {
  nlohmann::ordered_json list = nlohmann::ordered_json::array();
  for (const BusNeighbour &n : others)
    list.push_back({{"usb_port", n.usb_port}, {"name", n.name}, {"serial", n.serial}, {"bytes", n.bytes}});
  return list.dump(-1, ' ', false, nlohmann::ordered_json::error_handler_t::replace);
}

#if defined(__linux__)
namespace {

namespace fs = std::filesystem;

std::string text_of(const fs::path &p) {
  std::ifstream in(p, std::ios::binary);
  std::string s{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  const auto blank = [](char c) { return c == ' ' || c == '\n' || c == '\t' || c == '\r' || c == '\0'; };
  while (!s.empty() && blank(s.back())) s.pop_back();
  size_t i = 0;
  while (i < s.size() && blank(s[i])) i++;
  return s.substr(i);
}

int number_of(const fs::path &p) {
  try {
    return std::stoi(text_of(p));
  } catch (const std::exception &) {
    return -1;
  }
}

// What a high-speed device's interfaces have reserved in one interval as they are set now. (sysfs tells an
// endpoint's packet size without its packets per interval: the descriptors have both.)
int reserved_bytes(const fs::path &device) {
  std::vector<std::pair<int, int>> now;  // interface, its alternate setting
  std::error_code ec;
  const std::string stem = device.filename().string() + ":";
  for (fs::directory_iterator it(device, ec), end; !ec && it != end; it.increment(ec)) {
    if (it->path().filename().string().rfind(stem, 0) != 0) continue;
    std::ifstream in(it->path() / "bInterfaceNumber");
    int number = -1;
    if (!(in >> std::hex >> number)) continue;
    now.emplace_back(number, number_of(it->path() / "bAlternateSetting"));
  }
  std::ifstream in(device / "descriptors", std::ios::binary);
  const std::string d{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
  const auto at = [&](size_t i) { return static_cast<int>(static_cast<unsigned char>(d[i])); };
  const int configuration = number_of(device / "bConfigurationValue");
  int sum = 0;
  bool in_force = false, active = false;
  for (size_t i = 0; i + 2 <= d.size();) {
    const size_t length = static_cast<size_t>(at(i));
    if (length < 2 || i + length > d.size()) break;
    const int type = at(i + 1);
    if (type == 2 && length >= 6) in_force = configuration < 0 || at(i + 5) == configuration;
    if (type == 4 && length >= 4)
      active = in_force && std::find(now.begin(), now.end(), std::make_pair(at(i + 2), at(i + 3))) != now.end();
    if (type == 5 && length >= 7 && active && (at(i + 3) & 3) == 1) {  // isochronous
      const int size = at(i + 4) | at(i + 5) << 8;
      const int every = 1 << (std::clamp(at(i + 6), 1, 16) - 1);  // intervals
      sum += (size & 0x7ff) * (1 + (size >> 11 & 3)) / every;
    }
    i += length;
  }
  return sum;
}

std::string camera_dir(const std::string &os_id, const fs::path &devices, const std::string &sysfs_root) {
  const std::string usbfs = "/dev/bus/usb/";
  if (os_id.rfind(usbfs, 0) != 0) return usb_device_dir(os_id, sysfs_root).value_or("");
  const size_t slash = os_id.find('/', usbfs.size());
  if (slash == std::string::npos) return "";
  std::error_code ec;
  for (fs::directory_iterator it(devices, ec), end; !ec && it != end; it.increment(ec)) {
    if (number_of(it->path() / "busnum") == std::atoi(os_id.c_str() + usbfs.size()) &&
        number_of(it->path() / "devnum") == std::atoi(os_id.c_str() + slash + 1))
      return it->path().string();
  }
  return "";
}

}  // namespace

std::optional<BusLoad> usb_bus_load(const std::string &os_id, const std::string &sysfs_root) {
  const fs::path devices = fs::path(sysfs_root) / "bus" / "usb" / "devices";
  const std::string own = camera_dir(os_id, devices, sysfs_root);
  if (own.empty() || text_of(fs::path(own) / "speed") != "480") return std::nullopt;
  BusLoad load;
  load.usb_port = fs::path(own).filename().string();
  load.own_bytes = reserved_bytes(own);
  const int bus = number_of(fs::path(own) / "busnum");
  std::error_code ec;
  for (fs::directory_iterator it(devices, ec), end; !ec && it != end; it.increment(ec)) {
    const fs::path device = it->path();
    const std::string port = device.filename().string();
    if (port == load.usb_port || port.find(':') != std::string::npos || text_of(device / "speed") != "480" ||
        number_of(device / "busnum") != bus)
      continue;
    BusNeighbour n;
    n.bytes = reserved_bytes(device);
    if (n.bytes == 0) continue;
    n.usb_port = port;
    n.same_link = usb_link_of(port) == usb_link_of(load.usb_port);
    n.name = text_of(device / "product");
    const auto some = [](std::string s) { return s.empty() ? std::nullopt : std::optional<std::string>(std::move(s)); };
    const cameras::CameraIdentity camera =
        cameras::camera_identity(some(text_of(device / "idVendor")), some(text_of(device / "idProduct")), std::nullopt,
                                 some(n.name), some(text_of(device / "serial")));
    n.serial = camera.serial.value_or("");
    load.others.push_back(std::move(n));
  }
  std::sort(load.others.begin(), load.others.end(),
            [](const BusNeighbour &a, const BusNeighbour &b) { return a.usb_port < b.usb_port; });
  return load;
}
#else
std::optional<BusLoad> usb_bus_load(const std::string &, const std::string &) { return std::nullopt; }
#endif

}  // namespace depz::platform
