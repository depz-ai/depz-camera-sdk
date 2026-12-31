// SPDX-License-Identifier: Apache-2.0
//
// A UVC camera over a USB device's endpoint 0 and its streaming endpoint: what the
// kernel's uvcvideo does for the V4L2 backend, done by the SDK itself. The port of the
// reference's depz_camera_sdk/platform/uvc_usb.py without its system calls (those are
// platform/usbfs.hpp's): the descriptors, probe and commit, the alternate setting a
// mode needs, payloads into frames (and their header records, as the V4L2 metadata
// node gives them), the controls' requests, and the errors of a USB call. Pinned by
// contracts/usbfs/vectors.json (the parity family "usbfs"); the design is
// packages/depz-camera-sdk-android/docs/p4-usb-fd-design.md.
//
// Read only (design 5a): the only requests sent are a host's standard ones, probe /
// commit, the controls a program sets (never a storage control) and the flash unit's
// page read (the closed part's calibration/usbfs_flash).
//
// Internal: never installed. Portable (no system call): the parity harness runs it on
// every host.
#pragma once

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "common/abi.hpp"

namespace depz::platform::uvc {

using Bytes = std::string;

// usb_device_speed (include/uapi/linux/usb/ch9.h)
inline constexpr int SPEED_UNKNOWN = 0, SPEED_LOW = 1, SPEED_FULL = 2, SPEED_HIGH = 3, SPEED_WIRELESS = 4,
                     SPEED_SUPER = 5, SPEED_SUPER_PLUS = 6;

inline constexpr uint8_t SET_CUR = 0x01, GET_CUR = 0x81, GET_MIN = 0x82, GET_MAX = 0x83;
inline constexpr uint8_t CLASS_IN = 0xA1, CLASS_OUT = 0x21;
inline constexpr uint8_t STD_IN_DEVICE = 0x80, STD_OUT_ENDPOINT = 0x02;
inline constexpr uint8_t REQ_CLEAR_FEATURE = 0x01, REQ_GET_DESCRIPTOR = 0x06;
inline constexpr uint8_t VS_PROBE_CONTROL = 0x01, VS_COMMIT_CONTROL = 0x02;
inline constexpr uint8_t DT_STRING = 3;

inline constexpr int UVC_URBS = 5;            // in flight per stream at least (uvcvideo's UVC_URBS), of 32 packets
// The bus time a stream's URBs cover: a reader that stops for no longer than this loses nothing. uvcvideo
// can do with 20 ms, it reads in the interrupt; a program's thread may wait longer for its turn.
inline constexpr int64_t QUEUE_NS = 150'000'000;
// an iso URB's buffer: allocated by the kernel at every submit, in one piece (the reference's URB_MAX_BYTES)
inline constexpr int URB_MAX_BYTES = 32 * 1024;
inline constexpr int UVC_MAX_PACKETS = 32;    // iso packets per URB
inline constexpr size_t MAX_QUEUED_FRAMES = 32;  // frames waiting for the program
inline constexpr size_t CLOCK_RECORDS = 64;   // header records kept for the camera clock

// A failure of the system's USB call: its errno (the reference's OSError).
struct UsbOsError : std::runtime_error {
  UsbOsError(int e, const std::string &what) : std::runtime_error(what), err(e) {}
  int err;
};

// ---- descriptors -------------------------------------------------------------------

struct UvcFrame {
  int index = 0;
  int width = 0, height = 0;
  uint32_t max_buffer = 0;        // dwMaxVideoFrameBufferSize
  uint32_t default_interval = 0;  // 100 ns
  std::vector<uint32_t> intervals;  // discrete; continuous: (min, max, step)
  bool continuous = false;
};

struct UvcFormat {
  int index = 0;
  std::string fourcc;  // "MJPG", "YUYV", ...
  bool compressed = false;
  std::vector<UvcFrame> frames;
};

struct AltSetting {
  int alt = 0;
  int endpoint = 0;
  std::string transfer;  // "iso" or "bulk"
  int max_packet = 0;    // wMaxPacketSize as written (bits 11-12: extra transactions)
  int interval = 0;
  std::optional<int> ss_bytes_per_interval;
  // uvcvideo's uvc_endpoint_max_bpi
  int bytes_per_interval(int speed) const;
};

struct UvcDescriptors {
  std::string vid, pid;  // lower-case hex, 4 digits
  int bcd_device = 0;
  int i_manufacturer = 0, i_product = 0, i_serial = 0;
  int bcd_uvc = 0;
  int vc_interface = 0;
  int vc_string = 0;
  std::optional<std::pair<int, uint64_t>> camera_terminal, processing_unit;  // (unit id, bmControls)
  std::vector<std::pair<int, Bytes>> extension_units;                         // (unit id, GUID)
  int vs_interface = 0;
  int vs_endpoint = 0;
  std::vector<UvcFormat> formats;
  std::vector<AltSetting> alts;

  bool iso() const;
  int max_bytes_per_interval(int speed) const;
};

// The device descriptor followed by the configuration descriptors (a read() of a usbfs
// node). DepzError invalid_argument when they are not a UVC camera's.
UvcDescriptors parse_descriptors(const Bytes &blob);

// ---- endpoint 0 --------------------------------------------------------------------

// One control transfer on endpoint 0: OUT with `out` (returns ""), IN (request_type bit
// 7) of up to in_length bytes (returns what came). Throws UsbOsError (a stall: EPIPE).
class Endpoint0 {
 public:
  virtual ~Endpoint0() = default;
  virtual Bytes control(uint8_t request_type, uint8_t request, uint16_t value, uint16_t index, const Bytes &out,
                        uint16_t in_length, uint32_t timeout_ms = 1000) = 0;
};

// String descriptor `index` in langid, or none (index 0, a stall); other failures throw.
std::optional<std::string> read_string(Endpoint0 &ep0, int index, int langid);
// The device's first language id, 0x0409 when it gives none.
int read_langid(Endpoint0 &ep0);

// ---- mode negotiation -------------------------------------------------------------

int probe_size(int bcd_uvc);

struct Probe {
  uint16_t bmHint = 0;
  uint8_t bFormatIndex = 0, bFrameIndex = 0;
  uint32_t dwFrameInterval = 0;
  uint16_t wKeyFrameRate = 0, wPFrameRate = 0, wCompQuality = 0, wCompWindowSize = 0, wDelay = 0;
  uint32_t dwMaxVideoFrameSize = 0, dwMaxPayloadTransferSize = 0;
  Bytes rest;
  Bytes pack(size_t size) const;
  static Probe unpack(const Bytes &data);
};

struct Negotiated {
  UvcFormat format;
  UvcFrame frame;
  Probe probe;
  std::optional<AltSetting> alt;  // none: bulk
  int endpoint = 0;
  std::string transfer;  // "iso" or "bulk"
  int packet_size = 0;
  int packets = 0;
  int urb_bytes = 0;
  int urbs = UVC_URBS;  // in flight at least: with fewer the stream is short of memory
  uint32_t max_frame_size() const { return probe.dwMaxVideoFrameSize; }
};

struct Mode {
  const UvcFormat *format;
  const UvcFrame *frame;
  uint32_t interval;
};
// mode_not_offered when the camera has no such format or size.
Mode find_mode(const UvcDescriptors &uvc, const std::string &fourcc, int width, int height, double fps);
uint32_t frame_interval(const UvcFrame &frame, double fps);
// usb_bandwidth when no alternate setting carries `bandwidth`.
AltSetting choose_alt(const UvcDescriptors &uvc, uint32_t bandwidth, int speed);
// Probe and commit (uvcvideo's uvc_probe_video without quirks); `device`: for messages.
// mode_not_offered, usb_bandwidth, or the device's failure (usb_error).
Negotiated negotiate(Endpoint0 &ep0, const UvcDescriptors &uvc, const std::string &fourcc, int width, int height,
                     double fps, int speed, const std::string &device);

// How many URBs to put in flight: QUEUE_NS of bus time and the one being filled, of those that `room` bytes
// of the kernel's memory hold, but never fewer than n.urbs. Each stays as small as it is, so the depth costs
// no delay.
int queue_urbs(const Negotiated &n, int speed, int64_t room);
// What the kernel counts for one URB of the mode (its buffer, its packets' descriptors, itself).
int64_t urb_cost(const Negotiated &n);

// ---- payloads into frames ---------------------------------------------------------

struct DecodedFrame {
  Bytes data;
  int64_t sequence = 0;
  int64_t ts_ns = 0;
  bool error = false;
  Bytes meta;
  bool meta_error = false;
};

// uvcvideo's uvc_video_decode_isoc / _bulk with a buffer always queued (uvc_usb.py's
// PayloadDecoder).
class PayloadDecoder {
 public:
  PayloadDecoder(uint32_t max_frame_size, bool compressed, size_t meta_capacity, uint32_t max_payload_size = 0);
  void iso_packet(const Bytes &data, int status, int64_t host_ns);
  void bulk_transfer(const Bytes &data, size_t transfer_length, int64_t host_ns);
  std::vector<DecodedFrame> take();
  // the frame being filled is damaged (a URB that failed)
  void mark_error() { buf_.error = true; }
  int64_t invalid() const { return invalid_; }

 private:
  struct Buffer {
    Bytes data;
    bool error = false, active = false, ready = false;
    int64_t ts_ns = 0, sequence = 0;
  };
  void next();
  int start(const Bytes &data, int64_t host_ns);
  void meta_record(const Bytes &data, int header_len, int64_t host_ns);
  void data(const Bytes &payload);
  void end(const Bytes &data);

  uint32_t max_frame_size_;
  bool compressed_;
  size_t meta_capacity_;
  uint32_t max_payload_size_;
  int last_fid_ = -1;
  int64_t sequence_ = 0xFFFFFFFF;  // -1 & 0xFFFFFFFF: the first FID change makes it 0
  Bytes last_scr_ = Bytes(6, '\0');
  int64_t invalid_ = 0;
  Buffer buf_;
  Bytes meta_;
  bool meta_error_ = false;
  std::vector<DecodedFrame> out_;
  Bytes bulk_header_;
  bool bulk_skip_ = false;
  size_t bulk_payload_ = 0;
};

// ---- controls -----------------------------------------------------------------------

struct ControlRequest {
  uint16_t w_value = 0, w_index = 0;
  int size = 0;
  bool is_signed = false;
  int half = -1;  // pan / tilt: the byte offset of the name's half; -1 none
};
// The request of the control `name` on this camera (the unit id from the descriptors);
// none when the camera has no such unit or name.
std::optional<ControlRequest> control_request(const UvcDescriptors &uvc, const std::string &name);
// The V4L2 auto-exposure menu value <-> the UVC AE-mode bitmap (uvcvideo's map).
std::optional<int64_t> ae_v4l2_to_uvc(int64_t v);
int64_t ae_uvc_to_v4l2(int64_t v);

// ---- errors ------------------------------------------------------------------------

// The DepzError of a USB call's errno `err` while doing `what` on `device` (its node):
// EACCES / EPERM camera_permission_denied; ENODEV / ENOENT / ENXIO / ESHUTDOWN
// camera_not_found (capture_stopped while streaming); EBUSY camera_busy; ENOSPC
// usb_bandwidth; else io_error. Details: device, os_id, errno.
depz::detail::DepzError usb_error(int err, const std::string &what, const std::string &device,
                                  bool streaming = false);

}  // namespace depz::platform::uvc
