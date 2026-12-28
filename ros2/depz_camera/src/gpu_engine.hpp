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

// The neural depth this computer's GPU or NPU runs, and what to install when it runs none: one
// answer for the node (depth_model.cpp), fetch_model and doctor.
#pragma once

#include <optional>
#include <set>
#include <string>
#include <vector>

#include <depz/depz.hpp>

namespace depz_ros2
{

// A model and the engine it goes with.
struct GpuDepth
{
  std::string model, variant, engine;
};

// The first engine of the SDK's own order (engines.json "order", the order describe_engines lists
// in) that is a GPU or an NPU (class igpu or nvidia), runs here, and runs the model recommended for
// it. An engine kept for a request by name is passed over, and so is one of `skip`; one whose files
// are there but whose device or driver is not (a pack installed on a computer without the card) is
// probed, as the SDK finds out when it opens it. A CPU engine ends the search: none.
//   usable(engine): the probe; recommended(engine): the model and variant to run on it (a
//   GpuDepth); runs(GpuDepth): whether the engine runs that model, verified.
template<class Usable, class Recommended, class Runs>
std::optional<GpuDepth> first_gpu_depth(
  const std::vector<depz::EngineInfo> & engines, const std::set<std::string> & skip,
  Usable usable, Recommended recommended, Runs runs)
{
  for (const depz::EngineInfo & e : engines) {
    if (!e.available || e.explicit_only) {continue;}
    if (e.engine_class != DEPZ_ENGINE_CLASS_IGPU && e.engine_class != DEPZ_ENGINE_CLASS_NVIDIA) {
      return std::nullopt;
    }
    const std::string engine = e.slug;
    if (skip.count(engine) || !usable(engine)) {continue;}
    const GpuDepth depth = recommended(engine);
    if (runs(depth)) {return depth;}
  }
  return std::nullopt;
}

// The model to run on `engine` when nobody names one: the SDK's recommendation for it on this
// computer (a Rockchip NPU has its own), else the catalog's recommended stereo model.
inline GpuDepth recommended_depth(const depz::Context & ctx, const std::string & engine)
{
  const depz::ModelDefault own =
    depz::model_default(ctx, engine.empty() ? nullptr : engine.c_str());
  if (own.has_default) {return {own.family, own.variant, engine};}
  for (const depz::ModelInfo & m : depz::list_models(ctx)) {
    if (m.default_for == "stereo") {return {m.slug, m.default_variant, engine};}
  }
  return {"", "", engine};
}

// The neural depth of this computer's GPU or NPU; none: the SDK would run the model on the CPU.
inline std::optional<GpuDepth> gpu_depth(
  const depz::Context & ctx, const std::set<std::string> & skip = {})
{
  return first_gpu_depth(
    depz::describe_engines(ctx), skip,
    [](const std::string & engine) {return depz::probe_engine(engine.c_str()).usable == 1;},
    [&ctx](const std::string & engine) {return recommended_depth(ctx, engine);},
    [&ctx](const GpuDepth & d) {
      const depz::ModelSupport s =
      depz::model_support(ctx, d.model.c_str(), d.variant.c_str(), d.engine.c_str());
      return s.ok && s.verified;
    });
}

// The CUDA packs are for x86-64 only (the SDK's engines.json, engine_platform_unoffered).
#if defined(__x86_64__)
constexpr bool kHasGpuPack = true;
constexpr const char * kGpuEngineAdvice =
  "install a GPU engine pack (depz engines install cuda13-bundled --accept-license nvidia)";
#else
constexpr bool kHasGpuPack = false;
constexpr const char * kGpuEngineAdvice =
  "a Jetson needs the TensorRT of its JetPack (sudo apt install nvidia-jetpack), a Rockchip board "
  "with an NPU its runtime (depz engines install rknn --accept-license rockchip); on another ARM "
  "computer name a CPU engine "
  "(depth_engine:=onnx-cpu or mnn)";
#endif

}  // namespace depz_ros2
