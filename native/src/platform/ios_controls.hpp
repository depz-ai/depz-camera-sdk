// SPDX-License-Identifier: Apache-2.0
//
// iPadOS: the control handle of a UVC camera. AVFoundation gives an app neither the camera's UVC controls nor
// its control pipe, so the handle is a degraded one: every get none, every set refused, the frames flow.
//
// Internal: never installed.
#pragma once

#include <memory>
#include <string>

#include "platform/camera_controls.hpp"

namespace depz::platform {

inline std::unique_ptr<CameraControls> open_ios_controls(const std::string &, const ControlsDegraded &degraded) {
  class None final : public CameraControls {
    std::optional<int64_t> get(const std::string &) override { return std::nullopt; }
    bool set(const std::string &, int64_t) override { return false; }
    void close() override {}
  };
  if (degraded) degraded("iPadOS gives an app no access to the settings of a USB camera");
  return std::make_unique<None>();
}

}  // namespace depz::platform
