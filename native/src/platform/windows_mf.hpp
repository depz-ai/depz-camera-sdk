// SPDX-License-Identifier: Apache-2.0
//
// A camera's capture stream on Windows (open): Media Foundation's source reader
// on the camera's media source (MFCreateDeviceSource on the video input's
// symbolic link, windows_enum's device_path), asynchronous, the camera's own
// format (MJPG or YUY2) untouched - no decoder, no converter. The reference
// reads the same camera through FFmpeg's dshow (platform/windows.py); what a
// program sees is the same: the os_id, the mode, the frames' bytes, the codes
// of its refusals (contracts/sdk/porting.md, N-win: the HRESULT table).
//
// The HRESULT table is plain code (tested on every system); the stream is
// Windows only.
//
// Internal: never installed.
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "common/abi.hpp"

#include "platform/capture_stream.hpp"

namespace depz::platform::win {

// The HRESULTs the open and the stream tell apart (winerror.h, mferror.h;
// windows_mf.cpp checks them against the SDK's headers).
constexpr uint32_t kEAccessDenied = 0x80070005;          // E_ACCESSDENIED: Windows' camera privacy
constexpr uint32_t kFileNotFound = 0x80070002;           // HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)
constexpr uint32_t kDeviceNotConnected = 0x8007048F;     // HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED)
constexpr uint32_t kNoSystemResources = 0x800705AA;      // HRESULT_FROM_WIN32(ERROR_NO_SYSTEM_RESOURCES)
constexpr uint32_t kSharingViolation = 0x80070020;       // HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION)
constexpr uint32_t kHwMftFailedStartStreaming = 0xC00D3704;  // MF_E_HW_MFT_FAILED_START_STREAMING
constexpr uint32_t kDeviceInvalidated = 0xC00D3EA2;      // MF_E_VIDEO_RECORDING_DEVICE_INVALIDATED
constexpr uint32_t kDevicePreempted = 0xC00D3EA3;        // MF_E_VIDEO_RECORDING_DEVICE_PREEMPTED

// What a failed open means:
//   permission  - camera_permission_denied (details reason "windows_privacy"), at once
//   gone        - camera_not_found, at once
//   retry       - tried again (three attempts, 0.5 s then 1 s apart), then camera_busy; usb_bandwidth when
//                 the last try ended with kNoSystemResources, the USB stack's word for a transfer it has no
//                 room for on the bus
enum class OpenFailure { permission, gone, retry };
OpenFailure classify_open_failure(uint32_t hr);

// "0x80070005"
std::string hresult_text(uint32_t hr);

// The refusal of an open that failed with hr (`what`: the call that failed;
// vectors: contracts/cameras/resolve.json open_failures): permission and gone at
// once, none for a retry (classify_open_failure); camera_busy or usb_bandwidth once
// `attempts` tries failed (windows_last_refusal). The stream's open and the control
// handle's media source (windows_media_source) both.
std::optional<depz::detail::DepzError> windows_open_refusal(const std::string &os_id, uint32_t hr,
                                                           const std::string &what);
depz::detail::DepzError windows_last_refusal(const std::string &os_id, uint32_t hr, const std::string &what,
                                             int attempts);

#if defined(_WIN32)
// The stream of a request (os_id: the listing's Windows os_id). Throws
// DepzError: invalid_argument (fourcc, os_id), camera_not_found,
// camera_permission_denied, mode_not_offered, usb_bandwidth, camera_busy.
std::unique_ptr<CaptureStream> open_mf_stream(const StreamRequest &r);
#endif

}  // namespace depz::platform::win
