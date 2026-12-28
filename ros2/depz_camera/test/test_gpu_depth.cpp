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

// What depth_model:=default runs on each kind of computer (gpu_engine.hpp): the engines as
// describe_engines lists them there, the probes and the recommendations played. The recommendation
// for a PC's engine is asked of the SDK itself: it is data, no GPU is needed.
#include <gtest/gtest.h>

#include <cstring>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <depz/depz.hpp>

#include "gpu_engine.hpp"

namespace
{

using depz_ros2::GpuDepth;

constexpr int kNvidia = DEPZ_ENGINE_CLASS_NVIDIA, kIgpu = DEPZ_ENGINE_CLASS_IGPU;
constexpr int kCpu = DEPZ_ENGINE_CLASS_CPU;

depz::EngineInfo engine(
  const char * slug, int engine_class, bool available = true, bool by_name_only = false)
{
  depz::EngineInfo e{};
  std::strncpy(e.slug, slug, sizeof(e.slug) - 1);
  e.engine_class = engine_class;
  e.available = available;
  e.explicit_only = by_name_only;
  return e;
}

// The choice as text; "" is none, the classical matcher.
struct Computer
{
  std::vector<depz::EngineInfo> engines;
  std::set<std::string> dead{};      // the files are there, the device is not
  std::set<std::string> refused{};   // does not run the model recommended for it
  std::set<std::string> probed{};

  std::string choice(const std::set<std::string> & skip = {})
  {
    const std::optional<GpuDepth> d = depz_ros2::first_gpu_depth(
      engines, skip,
      [this](const std::string & e) {probed.insert(e); return dead.count(e) == 0;},
      [](const std::string & e) {
        if (e == "rknn-npu") {return GpuDepth{"lite-any-stereo-m", "v2-m-640x384", e};}
        return GpuDepth{"lite-any-stereo", "v2-s-640x384", e};
      },
      [this](const GpuDepth & m) {return refused.count(m.engine) == 0;});
    return d ? d->model + " " + d->variant + " on " + d->engine : "";
  }
};

TEST(GpuDepth, a_rockchip_board_runs_the_npus_own_model_on_the_npu) {
  Computer board{{engine("rknn-npu", kIgpu), engine("litert-gpu", kIgpu, false),
    engine("mnn", kCpu), engine("onnx-cpu", kCpu)}};
  EXPECT_EQ(board.choice(), "lite-any-stereo-m v2-m-640x384 on rknn-npu");
  EXPECT_EQ(board.probed, std::set<std::string>{"rknn-npu"});
  // the NPU did not open: the classical matcher, not the next engine's CPU
  EXPECT_EQ(board.choice({"rknn-npu"}), "");
}

TEST(GpuDepth, a_rockchip_board_without_the_npus_library_runs_the_classical_matcher) {
  Computer board{{engine("rknn-npu", kIgpu, false), engine("mnn", kCpu)}};
  EXPECT_EQ(board.choice(), "");
  EXPECT_TRUE(board.probed.empty());
}

TEST(GpuDepth, a_pc_with_nvidia_runs_the_recommended_model_on_the_first_engine) {
  Computer pc{{engine("tensorrt-fp16", kNvidia, false), engine("onnx-cuda", kNvidia),
    engine("onnx-tensorrt", kNvidia, true, true), engine("onnx-cpu", kCpu)}};
  EXPECT_EQ(pc.choice(), "lite-any-stereo v2-s-640x384 on onnx-cuda");
  Computer with_tensorrt{{engine("tensorrt-fp16", kNvidia), engine("onnx-cuda", kNvidia),
    engine("onnx-cpu", kCpu)}};
  EXPECT_EQ(with_tensorrt.choice(), "lite-any-stereo v2-s-640x384 on tensorrt-fp16");
  // an engine that does not run the model, or does not open, gives way to the next GPU engine
  with_tensorrt.refused = {"tensorrt-fp16"};
  EXPECT_EQ(with_tensorrt.choice(), "lite-any-stereo v2-s-640x384 on onnx-cuda");
  EXPECT_EQ(with_tensorrt.choice({"onnx-cuda"}), "");
  // the packs are there, the card is not
  pc.dead = {"onnx-cuda"};
  EXPECT_EQ(pc.choice(), "");
}

TEST(GpuDepth, a_pc_without_a_gpu_engine_runs_the_classical_matcher) {
  EXPECT_EQ(Computer{}.choice(), "");
  EXPECT_EQ((Computer{{engine("openvino-CPU", kCpu), engine("onnx-cpu", kCpu)}}.choice()), "");
  // an engine of a GPU that only runs by name is not the node's to take
  EXPECT_EQ((Computer{{engine("onnx-tensorrt", kNvidia, true, true)}}.choice()), "");
}

TEST(GpuDepth, a_pc_with_an_intel_gpu_and_no_nvidia_runs_the_recommended_model_on_it) {
  Computer pc{{engine("onnx-cuda", kNvidia, false), engine("openvino-GPU", kIgpu),
    engine("openvino-CPU", kCpu), engine("onnx-cpu", kCpu)}};
  EXPECT_EQ(pc.choice(), "lite-any-stereo v2-s-640x384 on openvino-GPU");
}

// Asked of the SDK itself: its model for a PC's GPU engine is the catalog's, and it runs there.
TEST(GpuDepth, the_sdks_recommendation_for_a_pcs_gpu_engine_is_the_catalogs_model_and_it_runs) {
#if !defined(__x86_64__)
  GTEST_SKIP() << "a board may have a default of its own";
#endif
  const depz::Context ctx = depz::Context::create();
  std::string slug, variant;
  for (const depz::ModelInfo & m : depz::list_models(ctx)) {
    if (m.default_for == "stereo") {slug = m.slug, variant = m.default_variant;}
  }
  EXPECT_EQ(slug + " " + variant, "lite-any-stereo v2-s-640x384");
  for (const std::string name : {"onnx-cuda", "openvino-GPU"}) {
    const GpuDepth d = depz_ros2::recommended_depth(ctx, name);
    EXPECT_EQ(d.model, slug) << name;
    EXPECT_EQ(d.variant, variant) << name;
    EXPECT_EQ(d.engine, name);
    const depz::ModelSupport s =
      depz::model_support(ctx, slug.c_str(), variant.c_str(), name.c_str());
    EXPECT_TRUE(s.ok) << name << ": " << s.reason;
    EXPECT_TRUE(s.verified) << name;
  }
}

}  // namespace
