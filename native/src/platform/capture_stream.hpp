// SPDX-License-Identifier: Apache-2.0
//
// A camera's capture stream as every system's backend gives it (open, owner
// 2026-12-03): the one internal interface that CameraCapture (its pump and the
// frame timing) reads, whatever the system - Linux V4L2 (linux_v4l2), Windows
// Media Foundation, macOS AVFoundation. Python: what PlatformBackend gives
// CameraSource (open_stream, detect_fourcc, trim_payload, clock_domain,
// open_frame_clock), the capture library's packets in between.
//
// Internal: never installed.
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "common/abi.hpp"

namespace depz::platform {

// One frame as the system handed it over.
struct StreamFrame {
  std::string payload;           // the camera's bytes: MJPEG or YUYV (macOS: NV12 too)
  std::optional<int64_t> ts_ns;  // the capture library's frame time (clock_domain()); none: a packet
                                 // without a time (skipped and counted, as the reference's pkt.pts None)
  int64_t sequence = 0;          // the system's frame number, where it gives one (else 0)
  bool error = false;            // the system flagged the frame as damaged
};

// What a stream is asked for: the camera (the os_id the listing gave), the
// mode (fourcc "MJPG" / "YUYV", the frame of both eyes, the rate).
struct StreamRequest {
  std::string os_id;
  std::string fourcc = "MJPG";
  int32_t width = 0, height = 0;
  double fps = 30;
  std::string serial;     // the camera's serial (macOS binds its USB device by it)
  std::string mode_slug;  // the mode's slug, for messages ("640x360@30/MJPG/stereo")
};

// A running capture stream. Constructed open (the factory below); throws
// DepzError: camera_not_found, camera_permission_denied, camera_busy,
// usb_bandwidth, mode_not_offered, unsupported_platform, io_error.
class CaptureStream {
 public:
  virtual ~CaptureStream() = default;

  // The next frame, waiting up to timeout_ms; none within the time. The camera
  // gone: DepzError capture_stopped.
  virtual std::optional<StreamFrame> next(int32_t timeout_ms) = 0;
  virtual void close() = 0;

  virtual int32_t width() const noexcept = 0;
  virtual int32_t height() const noexcept = 0;
  // What the stream delivers, upper case ("MJPG", "YUYV"; macOS also "NV12": the
  // MJPEG the system decoded): the mode's, unless the system delivers another
  // format of the same size and rate (macOS). The decoder follows it, the frame
  // timing model its wire format (avf::wire_fourcc). Python: detect_fourcc.
  virtual std::string fourcc() const = 0;
  // The clock of ts_ns: "linux_monotonic" (on the host clock), "windows_dshow",
  // "macos_avfoundation". Python: PlatformBackend.clock_domain.
  virtual const char *clock_domain() const noexcept = 0;
  // The payload cut to what the frame holds (macOS: AVFoundation's padding line
  // after a YUYV frame). Python: trim_payload. Default: as it came.
  virtual std::string trim_payload(std::string payload) const { return payload; }
};

// The stream of the request on this system.
std::unique_ptr<CaptureStream> open_capture_stream(const StreamRequest &r);

// What a stream's open refused by the system's errno means (Linux, macOS; the
// reference's PlatformBackend.open_stream and explain_open_error; vectors:
// contracts/cameras/resolve.json open_failures): EACCES / EPERM
// camera_permission_denied, ENOENT / ENODEV / ENXIO camera_not_found, ENOSPC
// usb_bandwidth (details: the mode's slug), anything else camera_busy after
// `attempts` (the open tried that many times). `why`: the system's error as a
// message's last parenthesis quotes it (errno_text).
depz::detail::DepzError errno_open_refusal(const StreamRequest &r, int err, int attempts, const std::string &why);
// The refusal where the system says that another program has the camera: its details with reason "in_use".
// Nobody has to close and open such a camera again to repair it. Without the reason it is not known.
depz::detail::DepzError in_use(const depz::detail::DepzError &refusal);
// Python's str() of an OSError: "[Errno 13] Permission denied".
std::string errno_text(int err);

// One record of a camera clock read beside the stream (Linux: a buffer of the
// UVC metadata node).
struct MetaBuffer {
  int64_t sequence = 0;
  std::string data;
  bool overflow = false;  // the headers did not fit
};

// The camera's own clock beside the stream. Python: open_frame_clock.
class FrameClock {
 public:
  virtual ~FrameClock() = default;
  // The record of the frame with capture time ts_us, or none.
  virtual std::optional<MetaBuffer> buffer_for(int64_t ts_us, int32_t timeout_ms = 20) = 0;
  virtual void close() = 0;
};

// The camera clock of os_id, or none (the system gives a program none, or the
// device has none). Throws DepzError when it has one that cannot be opened (busy,
// not a metadata node): the caller times frames by their arrival and says so.
std::unique_ptr<FrameClock> open_frame_clock(const std::string &os_id);

// AVFoundation's trim of a YUYV frame (Python: DarwinBackend.trim_payload):
// cut to width * height * 2 bytes when longer, whatever the format.
std::string trim_to_yuyv_size(std::string payload, int32_t width, int32_t height);
// The same for an NV12 frame (DarwinBackend.trim_payload of "NV12"): cut to
// width * height * 3 / 2 bytes when longer (FFmpeg's packet carries the image
// buffer's zero slack after the packed planes).
std::string trim_to_nv12_size(std::string payload, int32_t width, int32_t height);

}  // namespace depz::platform
