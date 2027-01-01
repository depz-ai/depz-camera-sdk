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
#include <set>
#include <string>
#include <vector>

#include <depz/depz.hpp>
#include <rclcpp/rclcpp.hpp>

#include "preparing.hpp"

namespace depz_ros2
{

// What the parameters depth_model, depth_variant and depth_engine ask for; "" is the SDK's own
// pick, "none" no depth.
struct DepthRequest
{
  std::string model, variant, engine;
  int threads = 0;  // the engine option num_threads; 0: not given

  // Nothing is named: the model and the engine are this computer's.
  bool by_default() const
  {
    return (model.empty() || model == "default") && variant.empty() && engine.empty();
  }
};

// The model, variant and engine a request names once "default" and an empty variant are decided. A
// request that names nothing gets the model and the engine that belong together on this computer's
// GPU or NPU (gpu_engine.hpp), else the classical matcher. An engine the SDK is to pick stays "";
// "none" stays "none". `skip`: engines the choice passes over (they failed to open). Throws
// std::runtime_error when the model needs a variant and none is given. fetch_model downloads what
// this names.
DepthRequest resolve_depth(
  const depz::Context & ctx, const rclcpp::Logger & log, DepthRequest request,
  const std::set<std::string> & skip = {});

// The stage and the inference under it: both live as long as the node, and every connection's
// pipeline has the stage.
class DepthModel
{
public:
  // The depth stage the request asks for: none, this computer's (resolve_depth), or one by name.
  // The log says the model and the engine that runs it. An engine the node chose and that does not
  // open gives way to the next choice; one that was named throws. Throws std::runtime_error when
  // the model needs a variant and none is given.
  // The first start with a model downloads its files and prepares it, minutes on a slow network or
  // on TensorRT: `preparing` says so meanwhile, and ends it when ROS is shut down (Ctrl+C), a
  // depz::DepzError ABORTED.
  // Returns the stages for a pipeline: the one, or none.
  std::vector<const depz::StageHandle *> start(
    depz::Context & ctx, const rclcpp::Logger & log,
    DepthRequest request, Preparing & preparing);

private:
  std::optional<depz::Inference> inference_;
  depz::DepthStage stage_;
};

}  // namespace depz_ros2
