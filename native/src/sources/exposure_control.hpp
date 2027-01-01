// SPDX-License-Identifier: Apache-2.0
//
// The SDK's automatic exposure as a camera source uses it: the interface of the closed part's
// driver (Python: sources.exposure_driver.ExposureDriver, timing.exposure_controls). The source
// opens one beside its control handle where the SDK runs the camera's automatic itself; an
// open-only build has none, and the camera's own automatic runs. The hooks: common/closed.hpp.
//
// Internal: never installed.
#pragma once

#include <depz/depz.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "platform/camera_controls.hpp"
#include "sources/observed_writes.hpp"
#include "timing/exposure_model.hpp"
#include "timing/timing_data.hpp"

namespace depz::geometry {
class Calibration;  // geometry/calibration.hpp
}

namespace depz::sources {

// The setting a frame was taken with: known only when both are certain (FrameTimer::last_setting).
struct ExposureUsed {
  int64_t exposure_ns = 0;
  double gain_value = 0;  // the gain control's value
};

// A decoded picture, read in place: 8 bits, 1 channel (luma) or 3 (BGR).
struct MeteredPicture {
  const uint8_t *data = nullptr;
  int32_t width = 0, height = 0;
  ptrdiff_t stride = 0;
  int32_t channels = 3;
};

// The automatic's limits as a program set them, kept by the source across a reopen
// (Python: ExposureSettings).
struct ExposureSettings {
  virtual ~ExposureSettings() = default;
  virtual bool has(std::string_view name) const = 0;
  // Throws DepzError for a value the control does not take.
  virtual void set(std::string_view name, double value) = 0;
};

// The driver on an open camera. Any thread, but close (the source's).
struct ExposureControl {
  virtual ~ExposureControl() = default;
  virtual bool running() const = 0;  // the SDK's automatic is on
  // The rows it adds to the camera's controls, with the values in force.
  virtual std::vector<depz_control_t> rows() const = 0;
  virtual std::optional<depz_enum_member_t> member(std::string_view name, size_t i) const = 0;
  virtual bool owns(std::string_view name) const = 0;  // one of its rows
  // Every control of the camera as a program sees it: its rows, auto_exposure, else the handle's.
  virtual std::optional<double> get(const std::string &name) = 0;
  // false: refused (the exposure and the gain while it runs, or the camera's refusal).
  virtual bool set(const std::string &name, double value) = 0;
  // A frame somebody decoded. Never waits for a write, allocates nothing.
  virtual void observe(const MeteredPicture &picture, int64_t t_ns, const std::optional<ExposureUsed> &used) = 0;
  // A frame as captured (the pump): decoded small now and then while nobody decodes.
  virtual void offer(std::string_view payload, int64_t t_ns, const std::optional<ExposureUsed> &used) = 0;
  // Before the stream closes (closing it stores the controls in the camera): what was found is
  // written back, the thread has ended. Afterwards the camera's own handle answers.
  virtual void close() = 0;
};

struct ExposureOpen {
  std::shared_ptr<platform::CameraControls> controls;  // the camera's own handle
  std::string serial, camera_family, lens_class;
  std::string cache_root;  // the folder of the file that repairs a camera after a crash ("" none)
  const timing::TimingModel *model = nullptr;  // of the mode; both none: not offered
  const timing::tables::AntiBandingData *anti_banding = nullptr;
  int64_t period_ns = 0;
  timing::Platform platform = timing::this_platform();  // whose exposure control `controls` is
  bool stereo = true;
  bool right_alone = false;  // one eye, and it is the right one of `base`
  std::shared_ptr<const geometry::Calibration> base;  // where each delivered eye's picture is centred (none: the middle)
  std::shared_ptr<ExposureSettings> settings;
  bool unproven = false;  // TESTS ONLY (the stand-in camera's "sdk_exposure"): any family with data
  ObservedWrites writes;
  // A payload decoded to luma at an eighth of its size, upright; false: it does not decode.
  std::function<bool(std::string_view payload, std::vector<unsigned char> &luma, int32_t &width, int32_t &height)>
      decode_small;
  std::function<void(depz_log_level, const std::string &)> log;
};

}  // namespace depz::sources
