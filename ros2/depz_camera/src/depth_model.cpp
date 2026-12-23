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

#include <stdexcept>

namespace depz_ros2
{
namespace
{

// What depth_model:=default is where no GPU engine runs: the classical matcher at the camera's 640
// x 360 (it has several sizes).
constexpr const char * kNoGpuModel = "sgbm", * kNoGpuVariant = "360x640";

// Whether the SDK, asked for no engine, runs a neural model on a GPU. The SDK's own rule
// (engines.json "order", the order describe_engines lists in) takes the first engine this host runs
// and does not keep for a request by name; a GPU is an engine of the class igpu or nvidia. One
// whose files are there but whose device or driver is not (a pack installed on a computer without
// the card) is probed, as the SDK finds out when it opens it, and the next one is looked at.
bool gpu_engine_runs(const depz::Context & ctx)
{
  for (const depz::EngineInfo & e : depz::describe_engines(ctx)) {
    if (!e.available || e.explicit_only) {continue;}
    if (e.engine_class != DEPZ_ENGINE_CLASS_IGPU && e.engine_class != DEPZ_ENGINE_CLASS_NVIDIA) {
      return false;
    }
    if (depz::probe_engine(e.slug).usable == 1) {return true;}
  }
  return false;
}

}  // namespace

DepthRequest resolve_depth(
  const depz::Context & ctx, const rclcpp::Logger & log, DepthRequest request)
{
  const std::string & engine = request.engine;
  std::string & variant = request.variant, & slug = request.model;
  if (slug == "none") {return request;}
  const char * engine_slug = engine.empty() ? nullptr : engine.c_str();
  if (slug.empty() || slug == "default") {
    const depz::ModelDefault recommended = depz::model_default(ctx, engine_slug);
    if (engine.empty() && variant.empty() && !gpu_engine_runs(ctx)) {
      RCLCPP_INFO(
        log,
        "depth: no GPU engine runs on this computer and the recommended neural model gives about "
        "1 frame a second on the CPU: %s %s, the classical matcher, runs instead. For the neural "
        "model install a GPU engine pack "
        "(depz engines install cuda13-bundled --accept-license nvidia) and start again.",
        kNoGpuModel,
        kNoGpuVariant);
      slug = kNoGpuModel, variant = kNoGpuVariant;
    } else if (recommended.has_default) {
      slug = recommended.family;
      if (variant.empty()) {variant = recommended.variant;}
    } else {
      slug.clear();
      for (const depz::ModelInfo & m : depz::list_models(ctx)) {
        if (m.default_for == "stereo") {
          slug = m.slug, variant = variant.empty() ? m.default_variant : variant;
        }
      }
    }
  }
  std::string choices;  // the model's variants, for the error below
  if (variant.empty()) {
    for (const depz::ModelInfo & m : depz::list_models(ctx)) {
      if (m.slug != slug) {continue;}
      variant = !m.default_variant.empty() ? m.default_variant : m.variants.size() ==
        1 ? m.variants[0].slug : "";
      for (const depz::ModelVariantInfo & v : m.variants) {
        choices += std::string(choices.empty() ? "" : ", ") + v.slug;
      }
    }
  }
  if (variant.empty()) {
    throw std::runtime_error(
            "depth_variant is needed for the model " + slug + " (one of: " + choices + ")");
  }
  return request;
}

std::vector<const depz::StageHandle *> DepthModel::start(
  depz::Context & ctx, const rclcpp::Logger & log,
  DepthRequest request)
{
  request = resolve_depth(ctx, log, request);
  const std::string & slug = request.model, & variant = request.variant, & engine = request.engine;
  if (slug == "none") {return {};}
  const char * engine_slug = engine.empty() ? nullptr : engine.c_str();
  RCLCPP_INFO(
    log, "depth: %s %s on %s", slug.c_str(), variant.c_str(),
    engine.empty() ? "the SDK's pick" : engine.c_str());
  inference_.emplace(depz::Inference::create(ctx, slug.c_str(), variant.c_str(), engine_slug));
  stage_ = depz::make_depth_stage(*inference_);
  return {&stage_};
}

}  // namespace depz_ros2
