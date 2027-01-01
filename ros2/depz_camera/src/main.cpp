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

// camera_node: the component depz_ros2::CameraNode alone in its process.
#include <atomic>
#include <cstdio>
#include <exception>
#include <memory>

#include <depz/depz.hpp>
#include <rclcpp/rclcpp.hpp>

#include "camera_node.hpp"

int main(int argc, char ** argv)
{
  rclcpp::init(argc, argv);
  std::atomic<int> code{0};
  try {
    // alone in its process the node ends the program when it is done: 1 for a failure no camera
    // coming back mends (exit_on_failure), 0 at the end of a recording; in a container it only says
    // so in /diagnostics
    const auto node = std::make_shared<depz_ros2::CameraNode>(
      rclcpp::NodeOptions(), [&code](int exit_code) {
        code = exit_code;
        rclcpp::shutdown();
      });
    rclcpp::spin(node);
  } catch (const depz::DepzError & e) {
    if (e.code() == depz::ErrorCode::ABORTED && !rclcpp::ok()) {
      std::fprintf(stderr, "camera_node: stopped before the depth model was ready\n");
    } else {
      std::fprintf(stderr, "camera_node: %s\n", e.what());
      code = 1;
    }
    // no such camera, a model that does not load: said, and not a hang
  } catch (const std::exception & e) {
    std::fprintf(stderr, "camera_node: %s\n", e.what());
    code = 1;
  }
  rclcpp::shutdown();
  return code;
}
