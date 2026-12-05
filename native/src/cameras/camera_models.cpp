// SPDX-License-Identifier: Apache-2.0
#include "cameras/camera_models.hpp"

#include <cstdio>
#include <functional>
#include <map>

namespace depz::cameras {

const std::vector<CameraModel> &camera_models() {
  static const std::vector<CameraModel> all = {
#include "cameras/camera_models.inc"
  };
  return all;
}

const char *catalog_commit() noexcept {
#define DEPZ_CATALOG_COMMIT_ONLY
#include "cameras/camera_models.inc"
#undef DEPZ_CATALOG_COMMIT_ONLY
  return DEPZ_CATALOG_COMMIT;
}

namespace {

struct Index {
  std::map<std::string, const CameraModel *, std::less<>> prefix, pid, sku;
  Index() {
    for (const CameraModel &m : camera_models()) {
      prefix[m.serial_prefix] = &m;
      pid[m.usb_pid] = &m;
      sku[m.sku] = &m;
      for (const auto &s : m.former_skus) sku[s] = &m;
    }
  }
};
const Index &index() {
  static const Index i;
  return i;
}
template <class M>
const CameraModel *lookup(const M &m, std::string_view k) {
  auto it = m.find(k);
  return it == m.end() ? nullptr : it->second;
}
std::string lower(std::string_view s) {
  std::string out(s);
  for (char &c : out)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return out;
}

}  // namespace

const CameraModel *camera_model_of_serial(std::string_view serial) noexcept {
  if (serial.size() <= SERIAL_SUFFIX_CHARS) return nullptr;
  const std::string_view suffix = serial.substr(serial.size() - SERIAL_SUFFIX_CHARS);
  for (char c : suffix)
    if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'))) return nullptr;
  return lookup(index().prefix, serial.substr(0, serial.size() - SERIAL_SUFFIX_CHARS));
}

const CameraModel *camera_model_of_pid(std::string_view pid) noexcept {
  try {
    return lookup(index().pid, lower(pid));
  } catch (...) {
    return nullptr;
  }
}

const CameraModel *camera_model_of_pid(int64_t pid) noexcept {
  if (pid < 0) return nullptr;
  char buf[32];
  std::snprintf(buf, sizeof buf, "%04llx", static_cast<long long>(pid));
  return lookup(index().pid, std::string_view(buf));
}

const CameraModel *camera_model_of_sku(std::string_view sku) noexcept { return lookup(index().sku, sku); }

bool is_valid_serial(std::string_view serial) noexcept { return camera_model_of_serial(serial) != nullptr; }

}  // namespace depz::cameras
