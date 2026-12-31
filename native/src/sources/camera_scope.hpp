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
#include <utility>
#include <vector>

#include "cameras/camera_specs.hpp"
#include "platform/camera_controls.hpp"
#include "recording/schema.hpp"
#include "sources/exposure_control.hpp"
#include "sources/observed_writes.hpp"

namespace depz::recording {
class Replay;
}

namespace depz::sources {

class CameraCapture;
struct ExposureControl;   // exposure_control.hpp
struct ExposureSettings;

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

// The settings of the SDK's automatic exposure a recording has values of, among `values`, the
// recorded ones in force: the rows without their values, and member i of one.
struct RecordedSettings {
  std::function<std::vector<depz_control_t>(const recording::ojson &values)> list;  // none: never any
  std::function<std::optional<depz_enum_member_t>(const recording::ojson &values, const std::string &, size_t)> enum_member;
};

// What a source gives its camera scope; taken when the scope is made.
struct CameraScopeSource {
  enum class Kind { program, recording, camera };
  Kind kind = Kind::program;
  std::string family;                                       // the camera's, the recorded camera's
  std::shared_ptr<platform::CameraControls> handle;         // a camera's, while it streams
  std::shared_ptr<ExposureControl> exposure;                // a camera's: the SDK's automatic (none: its own)
  // A camera's: the source's capture and its lock (a reopen replaces the capture): a
  // write's time on the capture's clock and its note to the frame timer under it.
  std::mutex *capture_mu = nullptr;
  const std::unique_ptr<CameraCapture> *capture_slot = nullptr;
  const char *after_automatic = nullptr;                    // ObservedWrites'
  std::function<void(depz_log_level, const std::string &)> log;  // ObservedWrites'
  const recording::Replay *replay = nullptr;                // a recording's
  RecordedSettings recorded;                                // a recording's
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
  // (no handle, the camera refused), invalid_argument (not a finite value; one the control does not take),
  // a storage control's refusal.
  void set(const std::string &name, double value);

  // depz_control_enum_member of the scope: the camera family's table; a program's
  // source's callback. Throws DepzError: not_found (no such control), invalid_argument
  // (no such member).
  depz_enum_member_t enum_member(const std::string &name, size_t i) const;

 private:
  bool camera_open() const;
  std::string no_handle_message() const;
  // Tells the capture's frame timer of a write that starts now (WriteStarts).
  std::function<void()> write_starts(const std::string &name, double value) const;
  recording::ojson recorded_values() const;
  // The rows after the family's table: the automatic's settings, a camera's or a recording's.
  std::vector<depz_control_t> settings(const recording::ojson &recorded) const;
  std::optional<double> value(const std::string &name, const recording::ojson &recorded) const;

  CameraScopeSource s_;
  ControlTable table_;
};

// What ControlSet.set_many writes of `values` to a camera whose controls read `now`, in order: the
// automatic switches first, then the camera's own order, unknown names last. A value already in
// force is left out, but not one that a switch gates which is manual then: a step of the automatic
// overwrites the value set by hand in the camera, and what reads back may be the system's copy of the
// old one (contracts/auto-exposure/FORMAT.md section 5). With exposure_ms, `exposure` is left out: the same setting twice.
std::vector<std::pair<std::string, recording::ojson>> writes_of(const std::vector<depz_control_t> &now,
                                                                const recording::ojson &values);

// CameraSource.open's initial controls (camera_source.py, after open_controls): each
// {name: value}, the automatic switches first, the rest in the order given, as the reference's
//   self._controls.set(_name, float(_value))
// inside try / except Exception: _LOGGER.warning("initial control %r=%r failed
// (non-fatal)"). float() of the value (a number, a bool, a text Python reads as a
// float), then the handle's int(): what fails is warned of and skipped; a write the
// camera refuses (set gives false) is warned of too;
// each write goes through set_observed. A limit of the SDK's automatic exposure goes to
// limits (none: the build has no automatic), as given, not to the camera.
void apply_initial_controls(platform::CameraControls &handle, ExposureSettings *limits, const recording::ojson &values,
                            const std::function<void(const std::string &)> &warn,
                            const ObservedWrites &with);

// A write that starts now, told to the capture's frame timer (CameraSource._on_control_set):
// the value as written and, for an exposure of a capture with anti-banding, the mains filter
// read from the handle first. Returns what takes it back.
std::function<void()> note_write(CameraCapture &capture, platform::CameraControls &handle, const std::string &name,
                                 double value);
// The mains filter an exposure snaps to, read from the handle now (none for another
// control, or not readable).
std::optional<double> mains_filter(platform::CameraControls &handle, const std::string &name);

// Python's float() of a JSON value: a number, a bool (1.0 / 0.0), a text float() reads
// ("  1e3 ", "-inf", "1_000"); none for any other.
std::optional<double> py_float(const recording::ojson &v);

}  // namespace depz::sources
