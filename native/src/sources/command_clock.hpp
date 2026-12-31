// SPDX-License-Identifier: Apache-2.0
//
// The end of a frame's readout on the host clock, for a system that gives a program no
// camera clock beside the stream (depz_config_t.camera_clock; its default per
// system and camera family: command_clock_default.inc). What reads it is the closed part's
// (common/closed.hpp, command_clock). Python: PlatformBackend.open_command_clock.
//
// Internal: never installed.
#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

#include "timing/types.hpp"

namespace depz::sources {

#include "sources/command_clock_default.inc"

// turned_eyes: a camera with turned sensors (a Varius V) goes by "turned_eyes", not by its family.
constexpr bool command_clock_by_default(std::string_view camera_family, bool turned_eyes) {
  const std::string_view kind = turned_eyes ? std::string_view("turned_eyes") : camera_family;
  for (const std::string_view f : kCommandClockByDefault)
    if (!f.empty() && f == kind) return true;
  return false;
}

struct CommandClockSource {
  virtual ~CommandClockSource() = default;  // stops the reading
  // The readout end of the frame that arrived at arrival_ns; none: time it by its arrival.
  // stamp_ns: the system's own time of the frame on the host clock, where it has one (macOS names the frame
  // by it). Never waits for the camera. The capture thread's.
  virtual std::optional<timing::ReadoutEnd> frame(int64_t arrival_ns, std::optional<int64_t> stamp_ns) = 0;
  // A request is under way: another one to the camera would wait for it, up to 5 s when it gets no answer.
  virtual bool busy() const { return false; }
};

}  // namespace depz::sources
