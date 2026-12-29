// SPDX-License-Identifier: Apache-2.0
//
// macOS: a camera's capture stream through AVFoundation (open, 2026-12-04),
// as FFmpeg's avfoundation demuxer opens it for the reference's DarwinBackend
// (av_open_args, detect_fourcc, trim_payload; libavdevice/avfoundation.m,
// FFmpeg 8.1). Only the system calls are here (avf_stream.mm, Objective-C++);
// every choice is avf_rules', tested on every system.
//
// HARDWARE-TESTED 2026-12-04 on a Mac with the DEPZ Clarity CN7U6JFABC (porting.md).
//
// Internal: never installed. macOS only (the build leaves it out elsewhere).
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "platform/avf_rules.hpp"
#include "platform/capture_stream.hpp"

namespace depz::platform {

// This program's camera permission (AVAuthorizationStatus); not determined: the
// system's prompt, answered within wait_s (granted: authorized, refused: denied,
// no answer: not determined). Python: darwin._camera_authorization.
avf::Access camera_authorization(double wait_s = avf::kAccessWaitS);

// The video capture devices' names, numbered as FFmpeg numbers them
// (avf::number_devices). Opens no device. Asked on the main thread, both listings first let
// AVFoundation take in the cameras that came and went (avf_stream.mm, deliver_device_changes).
std::vector<std::pair<int, std::string>> avf_video_devices();

// The same devices' (uniqueID, localizedName), in the same order (index = position):
// avf::device_on_port's input. Opens no device.
std::vector<std::pair<std::string, std::string>> avf_video_device_ids();

// The stream of a mode. Opening: the permission (camera_permission_denied), the
// device by its index (camera_busy when there is none), the format of the mode
// (mode_not_offered), the session started, the first sample (it decides MJPG,
// YUYV or NV12 and is not delivered; none within kFirstFrameWaitS: no_frames).
// Streaming: the newest sample (late ones dropped); the device unplugged or the
// session failed: capture_stopped.
class AvfStream final : public CaptureStream {
 public:
  explicit AvfStream(const StreamRequest &r);
  ~AvfStream() override;
  AvfStream(const AvfStream &) = delete;
  AvfStream &operator=(const AvfStream &) = delete;

  std::optional<StreamFrame> next(int32_t timeout_ms) override;
  void close() override;

  int32_t width() const noexcept override { return width_; }
  int32_t height() const noexcept override { return height_; }
  std::string fourcc() const override { return fourcc_; }
  const char *clock_domain() const noexcept override { return "macos_avfoundation"; }
  std::string trim_payload(std::string payload) const override {
    return fourcc_ == "NV12" ? trim_to_nv12_size(std::move(payload), width_, height_)
                             : trim_to_yuyv_size(std::move(payload), width_, height_);
  }

  struct Impl;

 private:
  std::unique_ptr<Impl> impl_;
  std::string os_id_, fourcc_;
  int32_t width_ = 0, height_ = 0;
};

}  // namespace depz::platform
