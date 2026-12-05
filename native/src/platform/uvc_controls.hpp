// SPDX-License-Identifier: Apache-2.0
//
// The camera controls as raw UVC class requests (Python: platform.darwin
// _DarwinCameraControls; macOS talks to the device directly), apart from the
// system's USB access: a UvcTransfer sends one control transfer. The rules:
//   - wValue = selector << 8, wIndex = (entity << 8) | interface (UVC 1.1);
//   - the value little-endian at the control's size and sign; one that does
//     not fit is refused (Python's OverflowError);
//   - auto_exposure is CT_AE_MODE, a 1-byte bitmap: the SDK's values are the
//     V4L2 EXPOSURE_AUTO menu's (kV4l2AeToUvc);
//   - pan and tilt are one 8-byte control (CT_PANTILT_ABSOLUTE): a write reads
//     it, replaces its half, and writes the 8 bytes back.
// The table's columns: camera_controls.hpp (contracts/controls.json).
#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include "platform/camera_controls.hpp"

namespace depz::platform {

inline constexpr uint8_t kUvcGet = 0xA1;  // device to host, class, recipient interface
inline constexpr uint8_t kUvcSet = 0x21;  // host to device, class, recipient interface
inline constexpr uint8_t kGetCur = 0x81;
inline constexpr uint8_t kSetCur = 0x01;

// CT_AE_MODE's bitmap and the V4L2 EXPOSURE_AUTO menu (0 auto, 1 manual, 2 shutter
// priority, 3 aperture priority): the UVC bit of each menu value, by index.
inline constexpr uint8_t kV4l2AeToUvc[4] = {0x02, 0x01, 0x04, 0x08};
// The menu value of a UVC bitmap; none for another bitmap.
std::optional<int64_t> uvc_ae_to_v4l2(uint64_t bitmap) noexcept;

// One UVC control transfer. GET: returns the bytes read (size long), none on
// failure. SET: payload is size bytes; returns empty bytes on success, none on
// failure.
class UvcTransfer {
 public:
  virtual ~UvcTransfer() = default;
  virtual std::optional<std::string> control(uint8_t bm_request_type, uint8_t b_request, uint16_t w_value,
                                             uint16_t w_index, uint16_t size, const std::string *payload) = 0;
};

// CameraControls over raw UVC requests. A null transfer: get none, set false
// (darwin's degraded handle). Safe from several threads.
class UvcControls final : public CameraControls {
 public:
  explicit UvcControls(std::unique_ptr<UvcTransfer> transfer);
  std::optional<int64_t> get(const std::string &name) override;
  bool set(const std::string &name, int64_t value) override;
  void close() override;

 private:
  std::optional<std::string> pan_tilt();
  std::mutex mu_;
  std::unique_ptr<UvcTransfer> t_;
};

// The little-endian bytes of value at size and sign; none when it does not fit.
std::optional<std::string> uvc_pack(int64_t value, int size, bool is_signed);
// The value of size little-endian bytes.
int64_t uvc_unpack(const std::string &bytes, int size, bool is_signed);

}  // namespace depz::platform
