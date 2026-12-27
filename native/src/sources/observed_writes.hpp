// SPDX-License-Identifier: Apache-2.0
//
// Every write to an open camera's controls (Python: sources.camera_source._ObservedControls): the
// frame timer hears of it, and the camera's own automatic exposure is woken when it is switched on.
// Header only: the open sources and the closed automatic exposure both write through it.
//
// Internal: never installed.
#pragma once

#include <depz/depz.h>

#include <cstdint>
#include <exception>
#include <functional>
#include <optional>
#include <string>

#include "platform/camera_controls.hpp"

namespace depz::sources {

// Told of a write to the camera before it is made (the camera takes the value when it arrives, not
// when the call returns; a write may take longer than the frames it needs to be in force). Returns
// what takes that back when the camera refuses.
using WriteStarts = std::function<std::function<void()>(const std::string &name, double value)>;

// What goes with every write to an open camera (_ObservedControls).
struct ObservedWrites {
  WriteStarts starts;  // the frame timer (none: nobody listens)
  // The control to write again, with the value it has, once the camera's own automatic exposure was
  // switched on: it may stay at the manual exposure else (contracts/auto-exposure/FORMAT.md section 5).
  // None for a family without one.
  const char *after_automatic = nullptr;
  std::function<void(depz_log_level, const std::string &)> log;
};

namespace detail {
inline bool set_told(platform::CameraControls &handle, const WriteStarts &starts, const std::string &name, double value,
              int64_t raw) {
  const std::function<void()> take_back = starts ? starts(name, value) : std::function<void()>();
  bool ok = false;
  try {
    ok = handle.set(name, raw);
  } catch (...) {
    if (take_back) take_back();
    throw;
  }
  if (!ok && take_back) take_back();
  return ok;
}
}  // namespace detail

// _ObservedControls.set: the write `raw` of `value`. The one place that switches the camera's automatic on.
inline bool set_observed(platform::CameraControls &handle, const ObservedWrites &with, const std::string &name, double value,
                  int64_t raw) {
  if (!detail::set_told(handle, with.starts, name, value, raw)) return false;
  constexpr int64_t kManual = 1;  // auto_exposure: manual, on every system
  if (name != "auto_exposure" || raw == kManual || with.after_automatic == nullptr) return true;
  std::string why;
  try {
    const std::optional<int64_t> again = handle.get(with.after_automatic);
    if (again && detail::set_told(handle, with.starts, with.after_automatic, static_cast<double>(*again), *again)) return true;
  } catch (const std::exception &e) {
    why = std::string(" (") + e.what() + ")";
  }
  if (with.log)
    with.log(DEPZ_LOG_WARNING, std::string(with.after_automatic) +
                                   " not written after the camera's automatic: it may keep the manual exposure" + why);
  return true;
}

}  // namespace depz::sources
