// SPDX-License-Identifier: Apache-2.0
//
// The attached UVC capture devices from sysfs: linux_enum.hpp.
#include "platform/linux_enum.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>

namespace depz::platform {

namespace fs = std::filesystem;

namespace {

// A sysfs file's text without the white space at its ends (Python's
// read_text().strip()); none when it cannot be read or is empty.
std::optional<std::string> sysfs_text(const fs::path &p) {
  std::ifstream in(p, std::ios::binary);
  if (!in) return std::nullopt;
  std::ostringstream ss;
  ss << in.rdbuf();
  std::string s = ss.str();
  auto space = [](char c) { return c == ' ' || (c >= '\t' && c <= '\r') || (c >= 0x1C && c <= 0x1F); };
  while (!s.empty() && space(s.back())) s.pop_back();
  size_t i = 0;
  while (i < s.size() && space(s[i])) i++;
  s.erase(0, i);
  if (s.empty()) return std::nullopt;
  return s;
}

std::optional<std::string> lower_id(const std::optional<std::string> &t) {
  if (!t) return std::nullopt;
  std::string s = *t;
  for (char &c : s)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return s.empty() ? std::nullopt : std::optional<std::string>(s);
}

// The USB device above a node's sysfs device folder: its first ancestor with
// an idVendor (at most 8 levels up).
std::optional<fs::path> usb_device_of(fs::path real) {
  std::error_code ec;
  for (int up = 0; up < 8; up++) {
    if (fs::is_regular_file(real / "idVendor", ec)) return real;
    if (real.parent_path() == real) break;
    real = real.parent_path();
  }
  return std::nullopt;
}

}  // namespace

std::optional<std::string> usb_device_dir(const std::string &os_id, const std::string &sysfs_root) {
  const fs::path base = fs::path(sysfs_root) / "class" / "video4linux" / fs::path(os_id).filename() / "device";
  std::error_code ec;
  const fs::path real = fs::canonical(base, ec);
  if (ec) return std::nullopt;
  const auto usb = usb_device_of(real);
  if (!usb) return std::nullopt;
  return usb->string();
}

std::vector<UsbVideoDevice> list_usb_video_devices(const std::string &sysfs_root) {
  const fs::path v4l = fs::path(sysfs_root) / "class" / "video4linux";
  std::vector<std::string> names;
  std::error_code ec;
  for (fs::directory_iterator it(v4l, ec), end; !ec && it != end; it.increment(ec)) {
    const std::string n = it->path().filename().string();
    if (n.rfind("video", 0) == 0) names.push_back(n);
  }
  std::sort(names.begin(), names.end(), [](const std::string &a, const std::string &b) {
    return a.size() != b.size() ? a.size() < b.size() : a < b;  // video2 before video10
  });
  std::vector<UsbVideoDevice> out;
  for (const std::string &name : names) {
    const auto index = sysfs_text(v4l / name / "index");
    if (index && *index != "0") continue;  // a metadata node
    const fs::path base = v4l / name / "device";
    if (!fs::exists(base, ec)) continue;
    const fs::path real = fs::is_symlink(base, ec) ? fs::canonical(base, ec) : base;
    if (ec) continue;
    const auto usb = usb_device_of(real);
    if (!usb) continue;  // not on a USB bus
    UsbVideoDevice d;
    d.os_id = "/dev/" + name;
    d.interface = sysfs_text(real / "interface");
    d.product = sysfs_text(*usb / "product");
    d.usb_serial = sysfs_text(*usb / "serial");
    d.vid = lower_id(sysfs_text(*usb / "idVendor"));
    d.pid = lower_id(sysfs_text(*usb / "idProduct"));
    d.usb_port = usb->filename().string();
    if (!d.label()) continue;  // no name
    out.push_back(std::move(d));
  }
  return out;
}

}  // namespace depz::platform
