// SPDX-License-Identifier: Apache-2.0
//
// TESTS ONLY: a stand-in camera, so that a test without hardware (the client binding's CI)
// can run a live camera's whole path - the listing, CameraInfo, a camera source, a pipeline on
// it, its info - without a device. Off unless the environment variable
// DEPZ_TEST_STAND_IN_CAMERA names a JSON file:
//   {"calibration": <the camera's calibration, as depz_calibration_from_json takes it>,
//    "clock_domain": "<the capture's clock name>" (optional, default "depz_stand_in")}
// Set, the listing gives this one camera (a DEPZ Minima, serial AN8OTLFRM4) and no other,
// also while DEPZ_TEST_NO_DEVICES blocks real devices (it is none); its calibration is the
// file's, its capture an endless grey YUYV stream at the mode's size and rate, timed on
// arrival, and it has no controls. Never set in a program: not part of the SDK's interface
// (contracts/sdk/porting.md "Test-only switches").
#pragma once

#include <memory>
#include <optional>
#include <string>

#include "platform/camera_listing.hpp"
#include "platform/capture_stream.hpp"

namespace depz::platform {

inline constexpr const char *kStandInOsId = "depz-stand-in";

struct StandInCamera {
  ListedCamera listed;
  std::string calibration_json;  // the file's "calibration", as JSON text
  std::string clock_domain;
};

// The stand-in camera of DEPZ_TEST_STAND_IN_CAMERA; none when it is unset or empty.
// A file that cannot be read or parsed: DepzError invalid_argument (a test's mistake).
std::optional<StandInCamera> stand_in_camera();

// Whether a camera's os_id is the stand-in's.
bool is_stand_in(const std::string &os_id);

// The stand-in's capture stream for a request: grey YUYV frames of the request's size at
// its rate, on the given clock.
std::unique_ptr<CaptureStream> open_stand_in_stream(const StreamRequest &r, const std::string &clock_domain);

}  // namespace depz::platform
