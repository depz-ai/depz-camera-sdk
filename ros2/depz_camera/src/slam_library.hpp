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

// The SDK's SLAM library (libdepz_slam), found when the node runs: the driver is not linked with
// it, so it starts and runs the same where the library is not installed.
#pragma once

#include <depz/slam.h>

#include <memory>
#include <string>

namespace depz_ros2
{

struct SlamLibrary
{
  // The library of `path`; "": libdepz_slam.so.0 beside the SDK's own or on the loader's path.
  // Throws std::runtime_error, in words. It stays loaded: its threads may outlive a session.
  explicit SlamLibrary(const std::string & path);

  decltype(&depz_slam_session_create) create;
  decltype(&depz_slam_session_release) release;
  decltype(&depz_slam_session_check) check;
  decltype(&depz_slam_session_status) status;
  decltype(&depz_slam_session_path) path;
  decltype(&depz_slam_session_map_points) map_points;
  decltype(&depz_slam_session_save_map) save_map;
};

}  // namespace depz_ros2
