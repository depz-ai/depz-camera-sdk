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

// What the node says while the SDK downloads and prepares its depth model: the log and, until the
// first frame, /diagnostics.
#pragma once

#include <chrono>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include <depz/depz.hpp>
#include <rclcpp/rclcpp.hpp>

namespace depz_ros2
{

// The step in words for a person: "downloading model.onnx (2 of 3): 12 of 48 MB, 3.1 MB/s, about
// 12 s left"; "preparing the depth model on tensorrt-fp16: 40 s so far, 95 s the last time".
std::string preparing_text(const depz_progress_event_t & event);

// The same as values for /diagnostics: preparing (the step's word), preparing_name, and what is
// known of preparing_done_mb, preparing_total_mb, preparing_elapsed_s, preparing_last_time_s.
std::vector<std::pair<std::string, std::string>> preparing_values(
  const depz_progress_event_t & event);

// Takes the SDK's events on the thread of the call that prepares. The log gets a line when a step
// has gone on for a second, one every ten seconds and one at its end; `tell` gets every change, and
// once a second what goes on.
class Preparing
{
public:
  using Tell = std::function<void (const std::string & text,
      const std::vector<std::pair<std::string, std::string>> & values)>;
  Preparing(const rclcpp::Context & ros, rclcpp::Logger log, Tell tell)
  : ros_(ros), log_(std::move(log)), tell_(std::move(tell)) {}

  // depz_progress_event_fn; user: the Preparing. Nonzero, which ends the call, once ROS is shut
  // down: nothing spins yet, so the context alone knows.
  static int32_t on_event(void * self, const depz_progress_event_t * event);

private:
  using Clock = std::chrono::steady_clock;
  void event(const depz_progress_event_t & event);

  const rclcpp::Context & ros_;
  rclcpp::Logger log_;
  Tell tell_;
  Clock::time_point told_{}, logged_{};
  int32_t detail_ = 0, item_ = 0;
  bool in_log_ = false;  // this step has a line in the log
};

}  // namespace depz_ros2
