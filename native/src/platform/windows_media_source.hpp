// SPDX-License-Identifier: Apache-2.0
//
// A camera's Media Foundation media source on Windows (open), for its controls: the
// source MFCreateDeviceSource makes on the video input's symbolic link (windows_enum's
// device_path), as windows_mf's stream opens it, without a reader. It exposes
// IAMCameraControl / IAMVideoProcAmp (and IKsControl) by QueryInterface, as the
// reference's DirectShow filter does (platform/windows.py _open_camera_filter). A
// controls source and a stream of the same camera may be open at once.
//
// Internal: never installed.
#pragma once

#if defined(_WIN32)

#include <memory>
#include <string>

struct IUnknown;

namespace depz::platform::win {

// The open source; closing it shuts the source down (IMFMediaSource::Shutdown) and
// releases it, then Media Foundation.
class MediaSource {
 public:
  virtual ~MediaSource() = default;
  // The source as IUnknown, for QueryInterface (valid while this lives).
  virtual IUnknown *unknown() const = 0;
};

// The media source of the camera with this os_id (the listing's Windows os_id). COM
// (multithreaded) on the calling thread if it has none. Throws DepzError:
//   invalid_argument          an os_id of another form
//   camera_not_found          the camera is gone or moved (details: name, index, now /
//                             os_id, hresult)
//   camera_permission_denied  Windows' camera privacy (details: reason "windows_privacy")
//   camera_busy               it did not open after three attempts (details: os_id,
//                             hresult, attempts)
// The HRESULTs are read as the stream's open reads them (classify_open_failure).
std::unique_ptr<MediaSource> open_media_source(const std::string &os_id);

}  // namespace depz::platform::win

#endif
