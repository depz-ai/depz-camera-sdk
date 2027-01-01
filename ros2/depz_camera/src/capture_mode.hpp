// Copyright 2026 DEPZ
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

// frame_rate:= the camera's capture mode with so many frames a second.
#pragma once

#include <vector>

#include <depz/depz.hpp>

namespace depz_ros2
{

// The mode of `modes` (a camera's, CameraInfo::modes) with this rate and both eyes, as MJPG: the
// size of the camera's default mode, where the rate has it, else the smallest above it, else the
// largest; at a rate above the default mode's always the largest. Throws std::runtime_error with
// the rates there are when the camera has not this one.
depz::CaptureMode mode_at_rate(const std::vector<depz::CaptureMode> & modes, double rate);

}  // namespace depz_ros2
