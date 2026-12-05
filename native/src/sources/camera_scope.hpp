// SPDX-License-Identifier: Apache-2.0
//
// A source's camera controls (Python: CameraSource.list_camera_controls,
// CameraSource.camera_controls, MkvSource.list_camera_controls, Pipeline's
// controls("camera")): one implementation behind a pipeline's DEPZ_SCOPE_CAMERA
// and a source's own calls (depz_source_controls_*), over what the source has: its
// camera family's control table, its control handle, its capture (the frame timer
// hears of a write the camera took), a replay's recorded values. And a camera
// source's initial controls (CameraSource(initial_controls=...)).
//
// Internal: never installed.
#pragma once

#include <depz/depz.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "cameras/camera_specs.hpp"
#include "platform/camera_controls.hpp"
#include "recording/schema.hpp"

namespace depz::recording {
class Replay;
}

namespace depz::sources {

class CameraCapture;

// The controls of a camera family on this system.
struct ControlTable {
  const cameras::ControlData *rows = nullptr;
  size_t n = 0;
  const cameras::ControlData *find(std::string_view name) const;
};
ControlTable family_table(std::string_view family);

// A control's description; value as given (none: has_value 0).
depz_control_t describe(const cameras::ControlData &c, std::optional<double> value);

// A program's source's camera controls (its vtable's camera_control_*; Python: a
// FrameSource's list_camera_controls and camera_controls handle). Each throws DepzError
// with what its callback failed with.
struct ProgramControls {
  std::function<std::vector<depz_control_t>()> list;  // none: none listed
  // member i of an enum control (none: the callback is NULL)
  std::function<std::optional<depz_enum_member_t>(const std::string &, size_t)> enum_member;
  std::function<std::optional<double>(const std::string &)> get;  // the handle's read; none: the list's
  std::function<bool(const std::string &, double)> set;           // the handle (taken); none: no handle
};

// What a source gives its camera scope; taken when the scope is made.
struct CameraScopeSource {
  enum class Kind { program, recording, camera };
  Kind kind = Kind::program;
  std::string family;                                       // the camera's, the recorded camera's
  std::shared_ptr<platform::CameraControls> handle;         // a camera's, while it streams
  CameraCapture *capture = nullptr;                         // a camera's (the frame timer)
  // A camera's: the source's capture and its lock (a reopen replaces the capture): a
  // write's time on the capture's clock and its note to the frame timer under it.
  std::mutex *capture_mu = nullptr;
  const std::unique_ptr<CameraCapture> *capture_slot = nullptr;
  const recording::Replay *replay = nullptr;                // a recording's
  ProgramControls program;                                  // a program's
};

// A storage control (contracts/controls.json "storage": the calibration correction's
// pan / tilt / focus / zoom): read through the public paths, never written there; the
// correction store writes them through the source's handle itself.
bool is_storage_control(std::string_view name) noexcept;

class CameraScope {
 public:
  explicit CameraScope(CameraScopeSource s);

  // list_camera_controls: none while the camera gave no control handle (not open);
  // a replay's while it is open and of a known family.
  std::vector<depz_control_t> list() const;
  // The size of list() without reading any value, and its entry i reading only that
  // control (a C caller walks count / at: one device read per control, as the reference's
  // one list, not a whole list per entry). at: nullopt past the end.
  size_t count() const;
  std::optional<depz_control_t> at(size_t i) const;
  // Pipeline._camera_control_get: the device's value; a replay's recorded one.
  depz_control_t get(const std::string &name) const;
  // Pipeline._camera_control_set: straight to the device. Throws DepzError: unavailable
  // (no handle, the camera refused), invalid_argument (not a finite whole-number value),
  // a storage control's refusal.
  void set(const std::string &name, double value);

  const ControlTable &table() const { return table_; }
  // depz_control_enum_member of the scope: the camera family's table; a program's
  // source's callback. Throws DepzError: not_found (no such control), invalid_argument
  // (no such member).
  depz_enum_member_t enum_member(const std::string &name, size_t i) const;

 private:
  std::string no_handle_message() const;
  // The capture's host clock now (a stand-in camera's is fixed); the host's without one.
  int64_t capture_now_ns() const;
  recording::ojson recorded_values() const;
  std::optional<double> value(const std::string &name, const recording::ojson &recorded) const;

  CameraScopeSource s_;
  ControlTable table_;
};

// CameraSource.open's initial controls (camera_source.py, after open_controls): each
// {name: value} in the order given, as the reference's
//   self._controls.set(_name, float(_value))
// inside try / except Exception: _LOGGER.warning("initial control %r=%r failed
// (non-fatal)"). float() of the value (a number, a bool, a text Python reads as a
// float), then the handle's int(): what fails is warned of and skipped; a write the
// camera refuses (set gives false) is skipped without a word, as the reference's;
// a write it took is told to taken with the host time before the write (the frame
// timer, as _ObservedControls': note_written).
void apply_initial_controls(platform::CameraControls &handle, const recording::ojson &values,
                            const std::function<void(const std::string &)> &warn,
                            const std::function<void(const std::string &, double, int64_t)> &taken);

// A write the camera took, told to the capture's frame timer (CameraSource._on_control_set):
// the value as written, the host time before the write, and for an exposure the mains
// filter read from the handle now.
void note_written(CameraCapture &capture, platform::CameraControls &handle, const std::string &name, double value,
                  int64_t at_ns);
// The mains filter an exposure snaps to, read from the handle now (none for another
// control, or not readable).
std::optional<double> mains_filter(platform::CameraControls &handle, const std::string &name);

// Python's float() of a JSON value: a number, a bool (1.0 / 0.0), a text float() reads
// ("  1e3 ", "-inf", "1_000"); none for any other.
std::optional<double> py_float(const recording::ojson &v);

}  // namespace depz::sources
