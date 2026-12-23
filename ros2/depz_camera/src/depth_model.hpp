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

// The depth stage a node runs: which model, which variant, on which engine, and the stage built on
// it.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include <depz/depz.hpp>
#include <rclcpp/rclcpp.hpp>

namespace depz_ros2
{

// What the parameters depth_model, depth_variant and depth_engine ask for; "" is the SDK's own
// pick, "none" no depth.
struct DepthRequest
{
  std::string model, variant, engine;
};

// The model and variant a request names once "default" and an empty variant are decided: the
// SDK's recommended model where a GPU engine runs, else the classical matcher (DepthModel::start),
// or the model's default variant. "none" stays "none". Throws std::runtime_error when the model
// needs a variant and none is given. fetch_model downloads what this names.
DepthRequest resolve_depth(
  const depz::Context & ctx, const rclcpp::Logger & log, DepthRequest request);

// The stage and the inference under it: both live as long as the node, and every connection's
// pipeline has the stage.
class DepthModel
{
public:
  // The depth stage the request asks for: none, the SDK's recommended model, or one by name. The
  // recommended neural model needs a GPU (about 1 frame a second on the CPU): where the SDK's own
  // rule finds none, and the request names neither a variant nor an engine, "default" is the
  // classical matcher. Throws std::runtime_error when the model needs a variant and none is given.
  // Returns the stages for a pipeline: the one, or none.
  std::vector<const depz::StageHandle *> start(
    depz::Context & ctx, const rclcpp::Logger & log,
    DepthRequest request);

private:
  std::optional<depz::Inference> inference_;
  depz::DepthStage stage_;
};

}  // namespace depz_ros2
