// SPDX-License-Identifier: Apache-2.0
//
// The control table and open_camera_controls (camera_controls.hpp).
#include "platform/camera_controls.hpp"

#include "common/abi.hpp"
#include "platform/camera_link.hpp"
#include "platform/camera_listing.hpp"
#if defined(__linux__)
#include "platform/linux_controls.hpp"
#include "platform/usbfs.hpp"
#elif defined(_WIN32)
#include "platform/windows_controls.hpp"
#elif defined(__APPLE__)
#include <TargetConditionals.h>
#if TARGET_OS_IPHONE
#include "platform/ios_controls.hpp"
#else
#include "platform/darwin_controls.hpp"
#endif
#endif

namespace depz::platform {

namespace {
#include "platform/controls.inc"
}  // namespace

const ControlRow *control_row(std::string_view name) noexcept {
  for (const ControlRow &r : kControls)
    if (name == r.name) return &r;
  return nullptr;
}

std::unique_ptr<CameraControls> open_camera_controls(const std::string &os_id, const std::string &serial,
                                                     const ControlsDegraded &degraded) {
  refuse_if_devices_blocked(os_id);
  if (const CameraLink *link = camera_link_of(os_id)) return link->open_controls(os_id, degraded);
#if defined(__linux__)
  (void)serial;  // macOS only
  (void)degraded;
  if (usbfs::is_usbfs_os_id(os_id)) return usbfs::open_controls(os_id);
  return std::make_unique<V4l2Controls>(os_id);
#elif defined(_WIN32)
  (void)serial;  // macOS only
  (void)degraded;
  return win::open_windows_controls(os_id);
#elif defined(__APPLE__) && TARGET_OS_IPHONE
  (void)serial;
  return open_ios_controls(os_id, degraded);
#elif defined(__APPLE__)
  return open_darwin_controls(os_id, serial, degraded);
#else
  (void)os_id;
  (void)serial;
  (void)degraded;
  throw depz::detail::DepzError(DEPZ_E_UNAVAILABLE,
                                "the camera's controls are not reached on this system by the native SDK yet");
#endif
}

}  // namespace depz::platform
