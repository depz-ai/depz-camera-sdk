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
// The property sets are abstract: src/platform/windows_controls.cpp binds them to
// IAMVideoProcAmp / IAMCameraControl; tests to stand-ins (Linux too).
#pragma once

#include <cstdint>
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

// CameraControls over the two property sets (either may be null: a camera
// without IAMCameraControl has no exposure surface). Safe from several threads.
class DshowControls final : public CameraControls {
 public:
  DshowControls(std::unique_ptr<DshowPropertySet> vpa, std::unique_ptr<DshowPropertySet> cc);
  std::optional<int64_t> get(const std::string &name) override;
  bool set(const std::string &name, int64_t value) override;
  void close() override;

 private:
  bool set_flag(DshowPropertySet *iface, int32_t property, bool automatic);
  std::mutex mu_;
  std::unique_ptr<DshowPropertySet> vpa_, cc_;
};

}  // namespace depz::platform
