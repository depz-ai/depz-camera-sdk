// SPDX-License-Identifier: Apache-2.0
//
// UVC payload headers of one frame, as Linux's uvcvideo metadata node gives
// them (V4L2_META_FMT_UVC), and their summary UvcFrameTime: the frame's PTS,
// the camera clock at its first and last data and the clock sync's sample.
// contracts/camera-timing/FORMAT.md section 2. Python:
// depz_camera_sdk.timing.uvc_meta.
//
// Internal: never installed.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace depz::timing {

inline constexpr uint8_t kUvcFid = 0x01, kUvcEof = 0x02, kUvcPts = 0x04, kUvcScr = 0x08, kUvcErr = 0x40;

// One payload header of the metadata node.
struct UvcHeader {
  int64_t host_ns = 0;  // host clock (CLOCK_MONOTONIC) when the driver handled the packet
  uint8_t flags = 0;    // bmHeaderInfo
  std::optional<uint32_t> pts;
  std::optional<uint32_t> stc;  // the camera clock when the packet was sent (SCR's STC)
};

// The records of one metadata buffer (its bytesused bytes). A record cut short
// ends the list.
std::vector<UvcHeader> parse_meta_buffer(const uint8_t *data, size_t n);

// What the payload headers of one frame say about its time (Python: UvcFrameTime).
struct UvcFrameTime {
  int64_t sequence = 0;
  int64_t buffer_ns = 0;
  int64_t headers = 0;
  bool complete = false;
  std::optional<uint32_t> pts;
  std::optional<uint32_t> first_data_stc;
  std::optional<uint32_t> eof_stc;
  std::optional<uint32_t> sync_stc;
  std::optional<int64_t> sync_host_ns;
};

// Sums up one frame's headers. clock_hz: the camera clock's rate (to pick the
// least late header); overflow: the metadata buffer's error flag.
UvcFrameTime frame_time(const std::vector<UvcHeader> &headers, int64_t sequence, int64_t buffer_ns, int64_t clock_hz,
                        bool overflow = false);

}  // namespace depz::timing
