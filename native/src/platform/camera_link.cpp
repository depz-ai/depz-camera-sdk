// SPDX-License-Identifier: Apache-2.0
#include "platform/camera_link.hpp"

#include <atomic>

namespace depz::platform {

namespace {
std::atomic<const CameraLink *> g_link{nullptr};
}  // namespace

void set_camera_link(const CameraLink *link) noexcept { g_link.store(link); }

const CameraLink *camera_link() noexcept { return g_link.load(); }

const CameraLink *camera_link_of(const std::string &os_id) noexcept {
  const CameraLink *l = g_link.load();
  return l != nullptr && os_id.rfind(l->prefix, 0) == 0 ? l : nullptr;
}

}  // namespace depz::platform
