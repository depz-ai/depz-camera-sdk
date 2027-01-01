// SPDX-License-Identifier: Apache-2.0
//
// Cameras that reach this system another way than its video capture: one more
// backend beside the system's own, known by the prefix of its os_ids. The closed
// part fills it (an iPhone has no UVC: a DEPZ camera whose firmware speaks USB
// MIDI 2.0 sends its JPEG pictures over CoreMIDI, os_id "midi:<serial>"); a
// build without it has none, and only the system's own cameras are listed.
//
// Internal: never installed.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "cameras/camera_specs.hpp"
#include "platform/camera_controls.hpp"
#include "platform/camera_listing.hpp"
#include "platform/capture_stream.hpp"

namespace depz::platform {

struct CameraLink {
  const char *prefix;  // of its os_ids ("midi:")
  std::vector<ListedCamera> (*list)();
  // as open_capture_stream and open_camera_controls, for an os_id of this link
  std::unique_ptr<CaptureStream> (*open_stream)(const StreamRequest &r);
  std::unique_ptr<CameraControls> (*open_controls)(const std::string &os_id, const ControlsDegraded &degraded);
  // as open_frame_clock, for a stream of this link that is open (its frame times are on the host clock, domain
  // "macos_mach"); nullptr: this link has none
  std::unique_ptr<FrameClock> (*open_clock)(const std::string &os_id) = nullptr;
  // the slug of the one mode every camera sends over this link; nullptr: its family's modes
  const char *mode = nullptr;
};

// link lives as long as the program; nullptr takes it away (tests).
void set_camera_link(const CameraLink *link) noexcept;
const CameraLink *camera_link() noexcept;
// The link of this os_id, or nullptr: one of the system's own capture.
const CameraLink *camera_link_of(const std::string &os_id) noexcept;
// The one mode of a camera reached through a link that has only one; nullptr: the modes of its family.
const cameras::ModeData *link_mode(const std::string &os_id, const cameras::FamilyData &spec) noexcept;

}  // namespace depz::platform
