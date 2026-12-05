// SPDX-License-Identifier: Apache-2.0
//
// V4l2Controls (linux_controls.hpp): Python's _LinuxCameraControls.
#include "platform/linux_controls.hpp"

#include <fcntl.h>
#include <linux/videodev2.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <utility>

#include <nlohmann/json.hpp>

#include "common/abi.hpp"

namespace depz::platform {

namespace {

// ioctl's request type: glibc's is unsigned long, bionic's (Android) int; the V4L2 request numbers
// are the same bits either way.
#if defined(__BIONIC__)
using IoctlRequest = int;
#else
using IoctlRequest = unsigned long;
#endif

V4l2Io with_defaults(V4l2Io io) {
  if (!io.open) io.open = [](const std::string &path, int flags) { return ::open(path.c_str(), flags); };
  if (!io.ioctl)
    io.ioctl = [](int fd, unsigned long request, void *arg) {
      int r;
      do {
        r = ::ioctl(fd, static_cast<IoctlRequest>(request), arg);
      } while (r < 0 && errno == EINTR);
      return r;
    };
  if (!io.close) io.close = [](int fd) { return ::close(fd); };
  return io;
}

}  // namespace

V4l2Controls::V4l2Controls(std::string os_id, V4l2Io io) : os_id_(std::move(os_id)), io_(with_defaults(std::move(io))) {
  fd_ = io_.open(os_id_, O_RDWR | O_CLOEXEC);
  if (fd_ < 0) {
    const int err = errno;
    throw depz::detail::DepzError(DEPZ_E_IO_ERROR,
                                  "the controls of " + os_id_ + " cannot be opened (" + std::strerror(err) + ")",
                                  nlohmann::json{{"os_id", os_id_}, {"errno", err}}.dump());
  }
}

V4l2Controls::~V4l2Controls() { close(); }

int V4l2Controls::call(unsigned long request, void *arg) {
  std::lock_guard<std::mutex> lock(mu_);
  if (fd_ < 0) return errno = EBADF, -1;
  return io_.ioctl(fd_, request, arg);
}

std::optional<int64_t> V4l2Controls::get(const std::string &name) {
  const ControlRow *row = control_row(name);
  if (row == nullptr) return std::nullopt;
  v4l2_control c{};
  c.id = row->v4l2_id;
  // A refusal (a gated control's EACCES among them): the control reads as not given.
  if (call(VIDIOC_G_CTRL, &c) < 0) return std::nullopt;
  return static_cast<int64_t>(c.value);
}

bool V4l2Controls::set(const std::string &name, int64_t value) {
  const ControlRow *row = control_row(name);
  if (row == nullptr) return false;
  if (value < std::numeric_limits<int32_t>::min() || value > std::numeric_limits<int32_t>::max())
    throw std::out_of_range("'i' format requires -2147483648 <= number <= 2147483647");  // Python's struct.error
  v4l2_control c{};
  c.id = row->v4l2_id;
  c.value = static_cast<int32_t>(value);
  return call(VIDIOC_S_CTRL, &c) == 0;
}

void V4l2Controls::close() {
  std::lock_guard<std::mutex> lock(mu_);
  if (fd_ >= 0) io_.close(std::exchange(fd_, -1));
}

}  // namespace depz::platform
