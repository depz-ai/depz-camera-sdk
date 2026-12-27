// SPDX-License-Identifier: Apache-2.0
//
// The end of a frame's readout on the host clock, for a system that gives a program no
// camera clock beside the stream (Windows; depz_config_t.camera_clock on:
// off by default). What reads it is the closed part's
// (common/closed.hpp, command_clock). Python: PlatformBackend.open_command_clock.
//
// Internal: never installed.
#pragma once

#include <cstdint>
#include <optional>

#include "timing/types.hpp"

namespace depz::sources {

struct CommandClockSource {
  virtual ~CommandClockSource() = default;  // stops the reading
  // The readout end of the frame that arrived at arrival_ns; none: time it by its arrival.
  // Never waits for the camera. The capture thread's.
  virtual std::optional<timing::ReadoutEnd> frame(int64_t arrival_ns) = 0;
  // A request is under way: another one to the camera would wait for it, up to 5 s when it gets no answer.
  virtual bool busy() const { return false; }
};

}  // namespace depz::sources
