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

// slam:=true of a driver that was built where the SDK had no SLAM header (depz/slam.h).
#include "slam.hpp"

#include <memory>
#include <stdexcept>

namespace depz_ros2
{

std::unique_ptr<Slam> start_slam(
  rclcpp::Node &, const NodeConfig &, std::function<std::shared_ptr<Connection>()>)
{
  throw std::runtime_error(
          "slam: this driver was built without SLAM (the SDK it was built against has no "
          "depz/slam.h)");
}

}  // namespace depz_ros2
