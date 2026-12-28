// SPDX-License-Identifier: Apache-2.0
//
// A capture stream opened, read and closed by a thread of its own, so that no call that hangs in the system
// outlasts the caller's time. For the calibration in a camera's first pictures (strip_reader.hpp), which is read
// while the camera is looked up. Python: depz_camera_sdk.sources.first_frames._Stream.
//
// Internal: never installed.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "platform/capture_stream.hpp"

namespace depz::sources {

inline constexpr int32_t kStreamCloseMs = 1000;  // the end of a stream is waited for so long

// The stream `open` gives; its refusal, or camera_busy (details: os_id) when it is not back within timeout_ms. A thread
// left behind closes its stream as soon as the system lets it go on; `open` holds nothing of the caller's, then.
std::unique_ptr<platform::CaptureStream> open_within(std::function<std::unique_ptr<platform::CaptureStream>()> open,
                                                     const std::string &os_id, int64_t timeout_ms);

}  // namespace depz::sources
