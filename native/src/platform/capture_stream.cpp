// SPDX-License-Identifier: Apache-2.0
//
// The capture stream of this system: see capture_stream.hpp. The one place that
// chooses a backend by system (Python: platform.base.current_backend).
#include "platform/capture_stream.hpp"

#include <cerrno>
#include <cmath>
#include <cstring>

#include <nlohmann/json.hpp>

#include "common/abi.hpp"
#include "common/py_repr.hpp"
#include "platform/camera_link.hpp"
#include "platform/camera_listing.hpp"

#if defined(__linux__)
#include "platform/linux_v4l2.hpp"
#include "platform/usbfs.hpp"
#elif defined(_WIN32)
#include "platform/windows_mf.hpp"
#elif defined(__APPLE__)
#include "platform/avf_stream.hpp"
#endif

namespace depz::platform {

using depz::detail::DepzError;

std::unique_ptr<CaptureStream> open_capture_stream(const StreamRequest &r) {
  refuse_if_devices_blocked(r.os_id);
  if (const CameraLink *link = camera_link_of(r.os_id)) return link->open_stream(r);
#if defined(__linux__)
  if (usbfs::is_usbfs_os_id(r.os_id)) return usbfs::open_stream(r);
  return std::make_unique<V4l2Stream>(r);
#elif defined(_WIN32)
  return win::open_mf_stream(r);
#elif defined(__APPLE__)
  return std::make_unique<AvfStream>(r);
#else
  (void)r;
  throw DepzError(DEPZ_E_UNSUPPORTED_PLATFORM, "live capture is not in the native SDK on this system yet");
#endif
}

std::string errno_text(int err) { return "[Errno " + std::to_string(err) + "] " + std::strerror(err); }

DepzError errno_open_refusal(const StreamRequest &r, int err, int attempts, const std::string &why) {
  using nlohmann::json;
  const std::string label = depz::py::str_repr(r.os_id);
  if (err == EACCES || err == EPERM)
    return DepzError(DEPZ_E_CAMERA_PERMISSION_DENIED, "no permission to open the camera " + label + " (" + why + ")",
                     json{{"os_id", r.os_id}, {"errno", err}}.dump());
  if (err == ENOENT || err == ENODEV || err == ENXIO)
    return DepzError(DEPZ_E_CAMERA_NOT_FOUND, "the camera " + label + " is gone (" + why + ")",
                     json{{"os_id", r.os_id}, {"errno", err}}.dump());
  if (err == ENOSPC) {
    // Python's f"{mode.fps}": a whole rate as an int (the catalog's 30), another as its repr (7.5)
    const std::string fps = r.fps == std::floor(r.fps) && std::fabs(r.fps) < 1e15
                                ? std::to_string(static_cast<int64_t>(r.fps))
                                : depz::py::float_repr(r.fps);
    return DepzError(DEPZ_E_USB_BANDWIDTH,
                     "not enough USB bandwidth for " + std::to_string(r.width) + "x" + std::to_string(r.height) +
                         " @ " + fps + " fps " + r.fourcc + " (" + why + ")",
                     json{{"os_id", r.os_id}, {"errno", err}, {"mode", r.mode_slug}}.dump());
  }
  return DepzError(DEPZ_E_CAMERA_BUSY,
                   "the camera " + label + " did not open after " + std::to_string(attempts) + " attempt(s) (" + why +
                       ")",
                   json{{"os_id", r.os_id}, {"errno", err}, {"attempts", attempts}}.dump());
}

DepzError in_use(const DepzError &refusal) {
  nlohmann::json details = nlohmann::json::parse(refusal.details());
  details["reason"] = "in_use";
  return DepzError(refusal.code(), refusal.what(), details.dump());
}

std::unique_ptr<FrameClock> open_frame_clock(const std::string &os_id) {
  refuse_if_devices_blocked(os_id);
  if (const CameraLink *link = camera_link_of(os_id)) return link->open_clock != nullptr ? link->open_clock(os_id) : nullptr;
#if defined(__linux__)
  if (usbfs::is_usbfs_os_id(os_id)) return usbfs::open_frame_clock(os_id);
  if (auto node = find_meta_node(os_id)) return std::make_unique<UvcMetaReader>(*node);
#else
  (void)os_id;
#endif
  return nullptr;
}

std::string trim_to_nv12_size(std::string payload, int32_t width, int32_t height) {
  const int64_t expected = static_cast<int64_t>(width) * height * 3 / 2;
  if (expected >= 0 && static_cast<int64_t>(payload.size()) > expected) payload.resize(static_cast<size_t>(expected));
  return payload;
}

std::string trim_to_yuyv_size(std::string payload, int32_t width, int32_t height) {
  const int64_t expected = static_cast<int64_t>(width) * height * 2;
  if (expected >= 0 && static_cast<int64_t>(payload.size()) > expected) payload.resize(static_cast<size_t>(expected));
  return payload;
}

}  // namespace depz::platform
