// SPDX-License-Identifier: Apache-2.0
//
// The rectification of an eye: cv::remap of an 8-bit BGR picture by OpenCV's fixed-point maps
// (CV_16SC2 + CV_16UC1), INTER_LINEAR, a border of BORDER_REPLICATE or BORDER_CONSTANT black.
// On ARM64 with a kernel of its own, everywhere else cv::remap itself: the bytes are the same
// (tests/unit_remap_bgr.cpp). OpenCV has no vector code for three channels on ARM64: 43 ms against 7 ms for
// an eye of 1280x720 on one core of a Jetson.
//
// Internal: never installed.
#pragma once

#include <opencv2/core.hpp>

namespace depz::sources {

// dst has its size (the maps') and type already and is written in place; it is not src.
void remap_bgr(const cv::Mat &src, cv::Mat &dst, const cv::Mat &xy, const cv::Mat &index, int border);

}  // namespace depz::sources
