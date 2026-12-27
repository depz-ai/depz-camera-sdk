// SPDX-License-Identifier: Apache-2.0
//
// The interface of a locked white balance with the same colours in both eyes (Python:
// sources.white_balance.WhiteBalanceLock). The rule is the closed part's
// (native-private/src/sources/white_balance.*); a build without it writes the lock as it is asked.
//
// Internal: never installed.
#pragma once

#include "platform/camera_controls.hpp"

namespace depz::sources {

// In front of an open camera's control handle, for one stream.
struct WhiteBalanceLock : platform::CameraControls {
  // A frame of the stream came (the thread that reads the frames; never waits for the camera).
  virtual void frame() = 0;
  // Before the stream closes: a lock that still waits is written.
  virtual void finish() = 0;
};

}  // namespace depz::sources
