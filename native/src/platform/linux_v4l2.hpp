// SPDX-License-Identifier: Apache-2.0
//
// Linux: a UVC camera's video stream (V4L2, memory-mapped buffers) and its
// metadata node (the camera clock beside the stream). Python: what PyAV's v4l2
// demuxer does for CameraSource (the format, size and rate set, no probing; the
// kernel's buffer timestamps on CLOCK_MONOTONIC) and platform/linux_uvc_meta.py
// (UvcMetaReader, find_meta_node). Nothing here writes a camera control, the
// firmware or the calibration: a stream's format is set and the stream read.
//
// Internal: never installed. Linux only (the build leaves it out elsewhere).
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "platform/capture_stream.hpp"

namespace depz::platform {

// The metadata node of the same USB interface as video_node ("/dev/videoN"):
// sysfs `index` 1 under the same device; none without one. Opens nothing.
std::optional<std::string> find_meta_node(const std::string &video_node);

// Streams a UVC metadata node (V4L2_META_FMT_UVC); buffer_for pairs its buffers
// with video frames by their kernel timestamp. 8 buffers of 64 KiB
// (VIDIOC_CREATE_BUFS), or the kernel's own size (VIDIOC_REQBUFS) where that is
// refused (EINVAL, ENOTTY, ENOMEM). Throws DepzError io_error / unsupported_platform.
class UvcMetaReader final : public FrameClock {
 public:
  static constexpr uint32_t kBuffers = 8;
  static constexpr uint32_t kBufferBytes = 64 * 1024;

  explicit UvcMetaReader(std::string node);
  ~UvcMetaReader() override;
  UvcMetaReader(const UvcMetaReader &) = delete;
  UvcMetaReader &operator=(const UvcMetaReader &) = delete;

  // The buffer of the video frame with kernel timestamp ts_us (µs, CLOCK_MONOTONIC),
  // or none. Older buffers met on the way are dropped (their frames were not
  // delivered); a newer one is kept for the next call.
  std::optional<MetaBuffer> buffer_for(int64_t ts_us, int32_t timeout_ms = 20) override;
  void close() override;

  const std::string &node() const noexcept { return node_; }
  int64_t unmatched() const noexcept { return unmatched_; }
  uint32_t buffer_bytes() const noexcept { return buffer_bytes_; }
  bool created() const noexcept { return created_; }  // CREATE_BUFS (false: REQBUFS)

 private:
  struct Item {
    int64_t ts_us;
    MetaBuffer buf;
  };
  std::optional<Item> dequeue(int32_t timeout_ms);

  std::string node_;
  int fd_ = -1;
  std::vector<std::pair<void *, size_t>> maps_;
  uint32_t first_ = 0;
  uint32_t buffer_bytes_ = 0;
  bool created_ = false;
  std::optional<Item> pending_;
  int64_t unmatched_ = 0;
};

// A capture stream: fourcc ("MJPG" or "YUYV"), size and rate set, memory-mapped
// buffers streamed. Throws DepzError: camera_not_found, camera_permission_denied,
// camera_busy, usb_bandwidth (ENOSPC at STREAMON), mode_not_offered (the driver
// chose another format or size), io_error.
// Its frames: ts_ns the buffer's timestamp (CLOCK_MONOTONIC; µs resolution),
// error V4L2_BUF_FLAG_ERROR.
class V4l2Stream final : public CaptureStream {
 public:
  static constexpr uint32_t kBuffers = 8;

  explicit V4l2Stream(const StreamRequest &r);
  ~V4l2Stream() override;
  V4l2Stream(const V4l2Stream &) = delete;
  V4l2Stream &operator=(const V4l2Stream &) = delete;

  // The next frame, waiting up to timeout_ms; none within the time. A device that
  // went away: DepzError capture_stopped.
  std::optional<StreamFrame> next(int32_t timeout_ms) override;
  void close() override;

  int32_t width() const noexcept override { return width_; }
  int32_t height() const noexcept override { return height_; }
  std::string fourcc() const override { return fourcc_; }
  const char *clock_domain() const noexcept override { return "linux_monotonic"; }
  const std::string &node() const noexcept { return node_; }

 private:
  StreamRequest req_;
  std::string node_, fourcc_;
  int fd_ = -1;
  int32_t width_ = 0, height_ = 0;
  std::vector<std::pair<void *, size_t>> maps_;
  bool streaming_ = false;
};

}  // namespace depz::platform
