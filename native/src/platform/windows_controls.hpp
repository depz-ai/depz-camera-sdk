// SPDX-License-Identifier: Apache-2.0
//
// A camera's controls on Windows: DshowControls over the IAMVideoProcAmp /
// IAMCameraControl of the camera's media source (windows_controls.cpp). Python:
// platform.windows WindowsBackend.open_controls.
//
// Internal: never installed.
#pragma once

#if defined(_WIN32)

#include <memory>
#include <string>

#include "platform/camera_controls.hpp"

namespace depz::platform::win {

// The control handle of the camera with this os_id (the listing's Windows os_id).
// Throws DepzError: open_media_source's codes (invalid_argument, camera_not_found,
// camera_permission_denied, camera_busy); unavailable when the source gives neither
// property set.
std::unique_ptr<CameraControls> open_windows_controls(const std::string &os_id);

}  // namespace depz::platform::win

#endif
