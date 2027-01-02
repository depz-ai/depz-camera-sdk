// SPDX-License-Identifier: Apache-2.0
//
// Linux V4L2 capture and the UVC metadata node: see linux_v4l2.hpp.
#include "platform/linux_v4l2.hpp"

#include <linux/videodev2.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/mman.h>

#include <cerrno>
#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <unistd.h>

#include "common/abi.hpp"
#include "common/c_number.hpp"

namespace depz::platform {

using depz::detail::DepzError;
using depz::detail::json_string;

namespace fs = std::filesystem;

namespace {

// ioctl's request type: glibc's is unsigned long, bionic's (Android) int; the V4L2 request numbers
// are the same bits either way.
#if defined(__BIONIC__)
using IoctlRequest = int;
#else
using IoctlRequest = unsigned long;
#endif

int xioctl(int fd, unsigned long req, void *arg) {
  int r;
  do {
    r = ::ioctl(fd, static_cast<IoctlRequest>(req), arg);
  } while (r < 0 && errno == EINTR);
  return r;
}

std::string details(const std::string &node, int err) {
  return "{\"os_id\": " + json_string(node) + ", \"errno\": " + std::to_string(err) + "}";
}

[[noreturn]] void io_failure(const std::string &node, const char *what, int err) {
  throw DepzError(DEPZ_E_IO_ERROR, node + ": " + what + " failed (" + std::strerror(err) + ")", details(node, err));
}

std::string read_line(const fs::path &p) {
  std::ifstream in(p);
  std::string s;
  std::getline(in, s);
  while (!s.empty() && (s.back() == '\n' || s.back() == ' ')) s.pop_back();
  return s;
}

void unmap(std::vector<std::pair<void *, size_t>> &maps) {
  for (auto &[p, n] : maps) ::munmap(p, n);
  maps.clear();
}

uint32_t fourcc_code(const std::string &f) {
  if (f.size() != 4) return 0;
  return v4l2_fourcc(f[0], f[1], f[2], f[3]);
}

}  // namespace

std::optional<std::string> find_meta_node(const std::string &video_node, const std::string &sysfs_root) {
  const fs::path sysfs = fs::path(sysfs_root) / "class" / "video4linux";
  const std::string name = fs::path(video_node).filename().string();
  std::error_code ec;
  const fs::path dev = fs::canonical(sysfs / name / "device", ec);
  if (ec) return std::nullopt;
  std::vector<std::string> entries;
  for (const auto &e : fs::directory_iterator(sysfs, ec)) entries.push_back(e.path().filename().string());
  std::sort(entries.begin(), entries.end());
  for (const std::string &entry : entries) {
    if (entry == name || entry.rfind("video", 0) != 0) continue;
    std::error_code e2;
    if (fs::canonical(sysfs / entry / "device", e2) != dev || e2) continue;
    if (read_line(sysfs / entry / "index") != "1") continue;
    return "/dev/" + entry;
  }
  return std::nullopt;
}

// ---- the metadata node -------------------------------------------------------------

UvcMetaReader::UvcMetaReader(std::string node) : node_(std::move(node)) {
  fd_ = ::open(node_.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
  if (fd_ < 0) io_failure(node_, "open", errno);
  try {
    v4l2_format fmt{};
    fmt.type = V4L2_BUF_TYPE_META_CAPTURE;
    if (xioctl(fd_, VIDIOC_G_FMT, &fmt) < 0) io_failure(node_, "VIDIOC_G_FMT", errno);
    if (fmt.fmt.meta.dataformat != V4L2_META_FMT_UVC)
      throw DepzError(DEPZ_E_UNSUPPORTED_PLATFORM, node_ + " is not a UVC metadata node",
                      "{\"os_id\": " + json_string(node_) + "}");
    // 8 buffers of 64 KiB; the kernel's size (10 KiB: ~56 ms of a DEPZ camera's
    // headers) where CREATE_BUFS is refused.
    uint32_t count = 0;
    v4l2_create_buffers create{};
    create.count = kBuffers;
    create.memory = V4L2_MEMORY_MMAP;
    create.format.type = V4L2_BUF_TYPE_META_CAPTURE;
    create.format.fmt.meta.dataformat = V4L2_META_FMT_UVC;
    create.format.fmt.meta.buffersize = kBufferBytes;
    if (xioctl(fd_, VIDIOC_CREATE_BUFS, &create) == 0 && create.count > 0) {
      first_ = create.index;
      count = create.count;
    } else {
      const int err = errno;
      if (create.count == 0 && err == 0) {
        // created none: as a refusal
      } else if (err != EINVAL && err != ENOTTY && err != ENOMEM) {
        io_failure(node_, "VIDIOC_CREATE_BUFS", err);
      }
      v4l2_requestbuffers req{};
      req.count = kBuffers;
      req.type = V4L2_BUF_TYPE_META_CAPTURE;
      req.memory = V4L2_MEMORY_MMAP;
      if (xioctl(fd_, VIDIOC_REQBUFS, &req) < 0) io_failure(node_, "VIDIOC_REQBUFS", errno);
      first_ = 0;
      count = req.count;
    }
    for (uint32_t i = first_; i < first_ + count; i++) {
      v4l2_buffer b{};
      b.index = i;
      b.type = V4L2_BUF_TYPE_META_CAPTURE;
      b.memory = V4L2_MEMORY_MMAP;
      if (xioctl(fd_, VIDIOC_QUERYBUF, &b) < 0) io_failure(node_, "VIDIOC_QUERYBUF", errno);
      void *p = ::mmap(nullptr, b.length, PROT_READ, MAP_SHARED, fd_, b.m.offset);
      if (p == MAP_FAILED) io_failure(node_, "mmap", errno);
      maps_.emplace_back(p, b.length);
      if (xioctl(fd_, VIDIOC_QBUF, &b) < 0) io_failure(node_, "VIDIOC_QBUF", errno);
    }
    int type = V4L2_BUF_TYPE_META_CAPTURE;
    if (xioctl(fd_, VIDIOC_STREAMON, &type) < 0) io_failure(node_, "VIDIOC_STREAMON", errno);
  } catch (...) {
    close();
    throw;
  }
}

UvcMetaReader::~UvcMetaReader() { close(); }

void UvcMetaReader::close() {
  if (fd_ < 0) return;
  int type = V4L2_BUF_TYPE_META_CAPTURE;
  xioctl(fd_, VIDIOC_STREAMOFF, &type);
  unmap(maps_);
  ::close(fd_);
  fd_ = -1;
  pending_.reset();
}

std::optional<UvcMetaReader::Item> UvcMetaReader::dequeue(int32_t timeout_ms) {
  v4l2_buffer b{};
  b.type = V4L2_BUF_TYPE_META_CAPTURE;
  b.memory = V4L2_MEMORY_MMAP;
  if (xioctl(fd_, VIDIOC_DQBUF, &b) < 0) {
    if (errno != EAGAIN) io_failure(node_, "VIDIOC_DQBUF", errno);
    pollfd p{fd_, POLLIN, 0};
    if (::poll(&p, 1, timeout_ms) <= 0) return std::nullopt;
    if (xioctl(fd_, VIDIOC_DQBUF, &b) < 0) {
      if (errno == EAGAIN) return std::nullopt;
      io_failure(node_, "VIDIOC_DQBUF", errno);
    }
  }
  Item it;
  it.ts_us = static_cast<int64_t>(b.timestamp.tv_sec) * 1000000 + b.timestamp.tv_usec;
  it.buf.sequence = b.sequence;
  const auto &[p, n] = maps_.at(b.index - first_);
  it.buf.data.assign(static_cast<const char *>(p), std::min<size_t>(b.bytesused, n));
  it.buf.overflow = (b.flags & V4L2_BUF_FLAG_ERROR) != 0;
  if (xioctl(fd_, VIDIOC_QBUF, &b) < 0) io_failure(node_, "VIDIOC_QBUF", errno);
  return it;
}

std::optional<MetaBuffer> UvcMetaReader::buffer_for(int64_t ts_us, int32_t timeout_ms) {
  if (fd_ < 0) return std::nullopt;
  std::optional<Item> pending = std::move(pending_);
  pending_.reset();
  while (true) {
    std::optional<Item> item = pending ? std::move(pending) : dequeue(timeout_ms);
    pending.reset();
    if (!item) return std::nullopt;
    if (item->ts_us == ts_us) return std::move(item->buf);
    if (item->ts_us > ts_us) {
      pending_ = std::move(item);
      return std::nullopt;
    }
  }
}

// ---- the video stream ----------------------------------------------------------------

// Why the device did not open, by errno (Python: open_stream and explain_open_error;
// one attempt, as the reference's open_attempts on Linux)
[[noreturn]] static void open_failure(const StreamRequest &r, int err) {
  const DepzError refusal = errno_open_refusal(r, err, 1, errno_text(err));
  throw err == EBUSY ? in_use(refusal) : refusal;  // the driver's word for: another open file streams
}

V4l2Stream::V4l2Stream(const StreamRequest &r) : req_(r), node_(r.os_id), fourcc_(r.fourcc) {
  const std::string &fourcc = r.fourcc;
  const int32_t width = r.width, height = r.height;
  const double fps = r.fps;
  const uint32_t code = fourcc_code(fourcc);
  if (code != V4L2_PIX_FMT_MJPEG && code != V4L2_PIX_FMT_YUYV)
    throw DepzError(DEPZ_E_INVALID_ARGUMENT, "unsupported fourcc " + fourcc + "; supported: MJPG, YUYV");
  fd_ = ::open(node_.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);
  if (fd_ < 0) open_failure(req_, errno);
  try {
    v4l2_format fmt{};
    fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    fmt.fmt.pix.width = static_cast<uint32_t>(width);
    fmt.fmt.pix.height = static_cast<uint32_t>(height);
    fmt.fmt.pix.pixelformat = code;
    fmt.fmt.pix.field = V4L2_FIELD_ANY;
    if (xioctl(fd_, VIDIOC_S_FMT, &fmt) < 0) {
      if (errno == EBUSY) open_failure(req_, EBUSY);
      io_failure(node_, "VIDIOC_S_FMT", errno);
    }
    if (fmt.fmt.pix.pixelformat != code)
      throw DepzError(DEPZ_E_MODE_NOT_OFFERED, node_ + ": the camera does not send " + fourcc,
                      "{\"os_id\": " + json_string(node_) + "}");
    width_ = static_cast<int32_t>(fmt.fmt.pix.width);
    height_ = static_cast<int32_t>(fmt.fmt.pix.height);  // another size: as FFmpeg, taken (CameraCapture::open logs it)
    if (fps > 0) {
      v4l2_streamparm parm{};
      parm.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
      // the rate as FFmpeg's v4l2 demuxer gives it: 1 / fps as a fraction
      const double rounded = std::round(fps * 1000.0);
      parm.parm.capture.timeperframe.numerator = 1000;
      parm.parm.capture.timeperframe.denominator = static_cast<uint32_t>(rounded);
      if (xioctl(fd_, VIDIOC_S_PARM, &parm) < 0 && errno != ENOTTY && errno != EINVAL)
        io_failure(node_, "VIDIOC_S_PARM", errno);
    }
    v4l2_requestbuffers req{};
    req.count = kBuffers;
    req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    req.memory = V4L2_MEMORY_MMAP;
    if (xioctl(fd_, VIDIOC_REQBUFS, &req) < 0) {
      if (errno == EBUSY) open_failure(req_, EBUSY);
      io_failure(node_, "VIDIOC_REQBUFS", errno);
    }
    for (uint32_t i = 0; i < req.count; i++) {
      v4l2_buffer b{};
      b.index = i;
      b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
      b.memory = V4L2_MEMORY_MMAP;
      if (xioctl(fd_, VIDIOC_QUERYBUF, &b) < 0) io_failure(node_, "VIDIOC_QUERYBUF", errno);
      void *p = ::mmap(nullptr, b.length, PROT_READ | PROT_WRITE, MAP_SHARED, fd_, b.m.offset);
      if (p == MAP_FAILED) io_failure(node_, "mmap", errno);
      maps_.emplace_back(p, b.length);
      if (xioctl(fd_, VIDIOC_QBUF, &b) < 0) io_failure(node_, "VIDIOC_QBUF", errno);
    }
    int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if (xioctl(fd_, VIDIOC_STREAMON, &type) < 0) {
      const int err = errno;
      if (err == ENOSPC) open_failure(req_, err);
      io_failure(node_, "VIDIOC_STREAMON", err);
    }
    streaming_ = true;
  } catch (...) {
    close();
    throw;
  }
}

V4l2Stream::~V4l2Stream() { close(); }

void V4l2Stream::close() {
  if (fd_ < 0) return;
  if (streaming_) {
    int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    xioctl(fd_, VIDIOC_STREAMOFF, &type);
    streaming_ = false;
  }
  unmap(maps_);
  v4l2_requestbuffers req{};  // give the buffers back: the device is free for the next open
  req.count = 0;
  req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
  req.memory = V4L2_MEMORY_MMAP;
  xioctl(fd_, VIDIOC_REQBUFS, &req);
  ::close(fd_);
  fd_ = -1;
}

std::optional<StreamFrame> V4l2Stream::next(int32_t timeout_ms) {
  if (fd_ < 0) throw DepzError(DEPZ_E_INVALID_STATE, "the stream is closed");
  pollfd p{fd_, POLLIN, 0};
  const int r = ::poll(&p, 1, timeout_ms);
  if (r < 0 && errno != EINTR) io_failure(node_, "poll", errno);
  if (r <= 0) return std::nullopt;
  if (p.revents & (POLLERR | POLLHUP | POLLNVAL)) {
    if (!(p.revents & POLLIN))
      throw DepzError(DEPZ_E_CAPTURE_STOPPED, "the camera's stream stopped (" + node_ + ")",
                      "{\"os_id\": " + json_string(node_) + "}");
  }
  v4l2_buffer b{};
  b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
  b.memory = V4L2_MEMORY_MMAP;
  if (xioctl(fd_, VIDIOC_DQBUF, &b) < 0) {
    const int err = errno;
    if (err == EAGAIN) return std::nullopt;
    if (err == ENODEV || err == EIO)
      throw DepzError(DEPZ_E_CAPTURE_STOPPED, "the camera's stream stopped (" + node_ + ")", details(node_, err));
    io_failure(node_, "VIDIOC_DQBUF", err);
  }
  StreamFrame f;
  const auto &[ptr, n] = maps_.at(b.index);
  f.ts_ns = (static_cast<int64_t>(b.timestamp.tv_sec) * 1000000 + b.timestamp.tv_usec) * 1000;
  f.sequence = b.sequence;
  f.error = (b.flags & V4L2_BUF_FLAG_ERROR) != 0;
  // a damaged frame has no payload (as usbfs, and as libavdevice gives it to the reference): skipped
  if (!f.error) f.payload.assign(static_cast<const char *>(ptr), std::min<size_t>(b.bytesused, n));
  if (xioctl(fd_, VIDIOC_QBUF, &b) < 0) {
    const int err = errno;
    if (err == ENODEV)
      throw DepzError(DEPZ_E_CAPTURE_STOPPED, "the camera's stream stopped (" + node_ + ")", details(node_, err));
    io_failure(node_, "VIDIOC_QBUF", err);
  }
  return f;
}

}  // namespace depz::platform
