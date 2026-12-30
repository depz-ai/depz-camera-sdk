// SPDX-License-Identifier: Apache-2.0
//
// The Windows camera controls' rules, apart from COM (Python: platform.windows
// _WindowsCameraControls get / set / _set_flag). DirectShow keeps a setting's
// value and its auto mode in one property (a value and a flag); the SDK keeps
// them independent, as on V4L2:
//   - a value written while its property is automatic is refused (V4L2's
//     EACCES): nothing reaches the device;
//   - an auto switch (auto_exposure, white_balance_auto, focus_auto) changes
//     only the flag, handing back the property's current value - never 0 (a
//     driver that honours it gave the Varius a 1 s exposure);
//   - a setting is written with the MANUAL flag; the storage controls (the
//     calibration correction) always MANUAL, pan / tilt divided by kPanTiltUnit
//     (only a multiple of it reaches the camera unchanged).
// The mains filter (power_line_frequency) is in neither interface: it is the driver's own
// property (ksmedia.h: KSPROPERTY_VIDEOPROCAMP_POWERLINE_FREQUENCY, values as on Linux: 0 off,
// 1 50 Hz, 2 60 Hz), KsPropertySet. What a value of the exposure is in time depends on it.
// The property sets are abstract: src/platform/windows_controls.cpp binds them to
// IAMVideoProcAmp / IAMCameraControl / IKsControl; tests to stand-ins (Linux too).
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

#include "platform/camera_controls.hpp"

namespace depz::platform {

// The Flags argument of Get / Set (CameraControl_Flags_*, VideoProcAmp_Flags_*).
inline constexpr int32_t kDshowFlagAuto = 0x0001;
inline constexpr int32_t kDshowFlagManual = 0x0002;
// The properties whose flag an auto switch rides on.
inline constexpr int32_t kVpaWhiteBalance = 7;  // VideoProcAmp_WhiteBalance
inline constexpr int32_t kCcExposure = 4;       // CameraControl_Exposure
inline constexpr int32_t kCcFocus = 6;          // CameraControl_Focus

// One DirectShow property set (IAMVideoProcAmp or IAMCameraControl). Both throw
// on a failed call (an HRESULT that is not S_OK).
class DshowPropertySet {
 public:
  virtual ~DshowPropertySet() = default;
  virtual std::pair<int32_t, int32_t> get(int32_t property) = 0;  // (value, flags)
  virtual void set(int32_t property, int32_t value, int32_t flags) = 0;
};

inline constexpr int32_t kKsPowerlineFrequency = 13;  // KSPROPERTY_VIDEOPROCAMP_POWERLINE_FREQUENCY
inline constexpr uint32_t kKsGet = 1, kKsSet = 2;      // KSPROPERTY_TYPE_GET, _SET

// KSPROPERTY_VIDEOPROCAMP_S: KSPROPERTY (set, id, type), then Value, Flags, Capabilities. 40 bytes,
// not 36: KSPROPERTY is aligned to 8 (a LONGLONG in its union), and Windows refuses a shorter buffer.
struct alignas(8) KsVideoProcAmp {
  uint8_t set[16];  // PROPSETID_VIDCAP_VIDEOPROCAMP as it is in memory
  uint32_t id, type;
  int32_t value;
  uint32_t flags, capabilities, padding;
};
static_assert(sizeof(KsVideoProcAmp) == 40);

// The driver's video processing properties. `send` hands the struct to the driver as property and as
// data, answered in place, and throws when the driver refuses it.
class KsPropertySet final : public DshowPropertySet {
 public:
  explicit KsPropertySet(std::function<void(KsVideoProcAmp &)> send) : send_(std::move(send)) {}
  std::pair<int32_t, int32_t> get(int32_t property) override;
  void set(int32_t property, int32_t value, int32_t flags) override;

 private:
  std::function<void(KsVideoProcAmp &)> send_;
};

// CameraControls over the property sets (any may be null: a camera
// without IAMCameraControl has no exposure surface, without `ks` no mains filter). Safe from several threads.
class DshowControls final : public CameraControls {
 public:
  DshowControls(std::unique_ptr<DshowPropertySet> vpa, std::unique_ptr<DshowPropertySet> cc,
                std::unique_ptr<DshowPropertySet> ks = nullptr);
  std::optional<int64_t> get(const std::string &name) override;
  bool set(const std::string &name, int64_t value) override;
  void close() override;

 private:
  bool set_flag(DshowPropertySet *iface, int32_t property, bool automatic);
  std::mutex mu_;
  std::unique_ptr<DshowPropertySet> vpa_, cc_, ks_;
};

}  // namespace depz::platform
