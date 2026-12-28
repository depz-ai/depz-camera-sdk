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

// Whether neural depth runs on this computer's GPU, and what to install when it does not: one
// answer for the node (depth_model.cpp) and for doctor.
#pragma once

#include <depz/depz.hpp>

namespace depz_ros2
{

// Whether the SDK, asked for no engine, runs a neural model on a GPU. The SDK's own rule
// (engines.json "order", the order describe_engines lists in) takes the first engine this host runs
// and does not keep for a request by name; a GPU is an engine of the class igpu or nvidia. One
// whose files are there but whose device or driver is not (a pack installed on a computer without
// the card) is probed, as the SDK finds out when it opens it, and the next one is looked at.
inline bool gpu_engine_runs(const depz::Context & ctx)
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

// The CUDA packs are for x86-64 only (the SDK's engines.json, engine_platform_unoffered).
#if defined(__x86_64__)
constexpr bool kHasGpuPack = true;
constexpr const char * kGpuEngineAdvice =
  "install a GPU engine pack (depz engines install cuda13-bundled --accept-license nvidia)";
#else
constexpr bool kHasGpuPack = false;
constexpr const char * kGpuEngineAdvice =
  "a Jetson needs the TensorRT of its JetPack (sudo apt install nvidia-jetpack); on another ARM "
  "computer name a CPU engine (depth_engine:=onnx-cpu or mnn)";
#endif

}  // namespace depz_ros2
