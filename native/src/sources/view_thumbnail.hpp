// SPDX-License-Identifier: Apache-2.0
//
// The recalibration's view thumbnail: an 8-bit gray image (the left eye) resampled
// to 32 x 18 with cv::resize INTER_AREA, as the reference makes it
// (Tracker._note_view: cv2.resize(left, _THUMB, interpolation=cv2.INTER_AREA)).
// Pixel resampling is OpenCV's in every implementation (porting.md); the
// recalibration's tracker (closed, N4) takes this function as its Thumbnailer.
// Parity: contracts/imaging/view_thumbnail.json (family view-thumbnail), exact.
//
// Internal: never installed.
#pragma once

#include <array>
#include <cstdint>

namespace depz::sources {

inline constexpr int32_t kThumbWidth = 32, kThumbHeight = 18;
using ViewThumbnail = std::array<uint8_t, kThumbWidth * kThumbHeight>;

// gray: height rows of width bytes, stride bytes from one row to the next
// (stride >= width). Throws DepzError invalid_argument for an empty image.
ViewThumbnail view_thumbnail(const uint8_t *gray, int32_t width, int32_t height, int64_t stride);

}  // namespace depz::sources
