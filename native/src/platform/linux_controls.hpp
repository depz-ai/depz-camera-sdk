// SPDX-License-Identifier: Apache-2.0
//
// Linux: a camera's controls through V4L2 (VIDIOC_G_CTRL / VIDIOC_S_CTRL, a
// struct v4l2_control of 8 bytes: the control id, the value as a signed 32-bit
// integer) on a file descriptor of the camera's video node of its own, opened
// read-write. Python: platform/linux.py's _LinuxCameraControls, request for
// request (contracts/camera-protocol/storage_controls.json).
//
// Internal: never installed. Linux only (the build leaves it out elsewhere).
#pragma once

#include <functional>
#include <mutex>
#include <string>

#include "platform/camera_controls.hpp"

namespace depz::platform {

// What the handle uses of the system; tests give stand-ins (no device is opened).
struct V4l2Io {
  std::function<int(const std::string &path, int flags)> open;            // default ::open
  std::function<int(int fd, unsigned long request, void *arg)> ioctl;     // default ::ioctl (EINTR retried)
  std::function<int(int fd)> close;                                       // default ::close
};

class V4l2Controls final : public CameraControls {
 public:
  // Opens os_id read-write (O_RDWR | O_CLOEXEC). Throws DepzError io_error.
  explicit V4l2Controls(std::string os_id, V4l2Io io = {});
  ~V4l2Controls() override;
  V4l2Controls(const V4l2Controls &) = delete;
  V4l2Controls &operator=(const V4l2Controls &) = delete;

  std::optional<int64_t> get(const std::string &name) override;
  // A value outside the signed 32 bits: std::out_of_range, nothing sent.
  bool set(const std::string &name, int64_t value) override;
  void close() override;

 private:
  int call(unsigned long request, void *arg);
  std::string os_id_;
  V4l2Io io_;
  std::mutex mu_;
  int fd_ = -1;
};

}  // namespace depz::platform
