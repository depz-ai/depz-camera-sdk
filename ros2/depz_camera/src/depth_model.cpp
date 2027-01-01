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

#include "depth_model.hpp"

#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "gpu_engine.hpp"

namespace depz_ros2
{
namespace
{

// What depth_model:=default is where no GPU engine runs: the classical matcher at the camera's 640
// x 360 (it has several sizes).
constexpr const char * kNoGpuModel = "sgbm", * kNoGpuVariant = "360x640";

// The failures of an engine the node chose that leave the choice to the next one.
bool gives_way(depz::ErrorCode code)
{
  return code == depz::ErrorCode::UNAVAILABLE || code == depz::ErrorCode::MODEL_NOT_OFFERED ||
         code == depz::ErrorCode::NOT_FOUND;
}

// The SDK asks it while it downloads and before it opens the engine: nonzero ends the call. Nothing
// spins yet, so the context alone knows that ROS was shut down.
int32_t shut_down(void * ros, const char *, int64_t, int64_t)
{
  return static_cast<const rclcpp::Context *>(ros)->is_valid() ? 0 : 1;
}

}  // namespace

DepthRequest resolve_depth(
  const depz::Context & ctx, const rclcpp::Logger & log, DepthRequest request,
  const std::set<std::string> & skip)
{
  std::string & engine = request.engine;
  std::string & variant = request.variant, & slug = request.model;
  if (slug == "none") {return request;}
  if (request.by_default()) {
    // the model and the engine that belong together here, or the classical matcher: never the
    // neural model on the CPU
    if (const std::optional<GpuDepth> gpu = gpu_depth(ctx, skip)) {
      slug = gpu->model, variant = gpu->variant, engine = gpu->engine;
    } else {
      RCLCPP_INFO(
        log,
        "depth: no GPU engine runs on this computer and the recommended neural model gives about "
        "1 frame a second on the CPU: %s %s, the classical matcher, runs instead. For the neural "
        "model %s and start again.",
        kNoGpuModel,
        kNoGpuVariant,
        kGpuEngineAdvice);
      slug = kNoGpuModel, variant = kNoGpuVariant;
    }
  } else if (slug.empty() || slug == "default") {
    const GpuDepth recommended = recommended_depth(ctx, engine);
    slug = recommended.model;
    if (variant.empty()) {variant = recommended.variant;}
  }
  std::string choices, models;  // the model's variants, the catalog's models: for the errors
  bool known = false;
  if (variant.empty()) {
    for (const depz::ModelInfo & m : depz::list_models(ctx)) {
      models += std::string(models.empty() ? "" : ", ") + m.slug;
      if (m.slug != slug) {continue;}
      known = true;
      variant = !m.default_variant.empty() ? m.default_variant : m.variants.size() ==
        1 ? m.variants[0].slug : "";
      for (const depz::ModelVariantInfo & v : m.variants) {
        choices += std::string(choices.empty() ? "" : ", ") + v.slug;
      }
    }
  }
  if (variant.empty() && !known) {
    throw std::runtime_error("no depth_model " + slug + " (one of: " + models + ")");
  }
  if (variant.empty()) {
    throw std::runtime_error(
            "depth_variant is needed for the model " + slug + " (one of: " + choices + ")");
  }
  return request;
}

std::vector<const depz::StageHandle *> DepthModel::start(
  depz::Context & ctx, const rclcpp::Logger & log,
  DepthRequest request, const rclcpp::Context & ros)
{
  const DepthRequest asked = request;
  for (std::set<std::string> failed; ; ) {
    request = resolve_depth(ctx, log, asked, failed);
    if (request.model == "none") {return {};}
    try {
      depz::EngineOptions options = depz::engine_options();
      options.num_threads = request.threads;
      inference_.emplace(
        depz::Inference::create(
          ctx, request.model.c_str(), request.variant.c_str(),
          request.engine.empty() ? nullptr : request.engine.c_str(), 0, 0, options,
          shut_down, const_cast<rclcpp::Context *>(&ros)));
      break;
    } catch (const depz::DepzError & e) {
      // the node's own choice gives way to the next engine; one that was named is the error, and so
      // is a model that cannot be downloaded
      if (!asked.by_default() || request.engine.empty() ||
        !gives_way(e.code()))
      {
        throw;
      }
      RCLCPP_WARN(
        log, "depth: %s does not run %s %s (%s); the next choice is taken",
        request.engine.c_str(), request.model.c_str(), request.variant.c_str(), e.what());
      failed.insert(request.engine);
    }
  }
  const std::optional<depz::RunningEngineInfo> engine = inference_->engine_info();
  RCLCPP_INFO(
    log, "depth: %s %s on %s%s", request.model.c_str(), request.variant.c_str(),
    engine ? engine->slug : "the CPU",
    request.threads > 0 ? (", num_threads " + std::to_string(request.threads)).c_str() : "");
  stage_ = depz::make_depth_stage(*inference_);
  return {&stage_};
}

}  // namespace depz_ros2
