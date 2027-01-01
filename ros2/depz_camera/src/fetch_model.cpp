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

// fetch_model: download the depth model a node would run, before the robot goes where there is no
// network. The same three words as the node's parameters, in their order, each optional:
//
//   ros2 run depz_camera fetch_model                      # depth_model:=default, decided here
//   ros2 run depz_camera fetch_model MODEL [VARIANT [ENGINE]]
//   ros2 run depz_camera fetch_model --prepare ...        # and prepared on its engine
//
// --prepare does the rest of a first start too: the engine pack when it is missing (a licence of
// another company is not accepted here: the error names it) and the model's preparation on the
// engine, minutes on TensorRT. Then the node's start needs neither the network nor that time.
// "default" is decided as the node decides it, on this computer (resolve_depth: a GPU engine's
// recommended model, else the classical matcher, which has no files). The files go to the cache of
// the user who runs it (~/.cache/depz): run it as the user the node runs as (a service's user too).
// Prints the model, the variant and each file; exit 0, or 1 with the SDK's error.
#include <cstdio>
#include <string>
#include <vector>

#include <depz/depz.hpp>
#include <rclcpp/logging.hpp>

#include "depth_model.hpp"

int main(int argc, char ** argv)
{
  bool prepare = false, help = false, wrong = false;
  std::vector<std::string> words;
  for (int i = 1; i < argc; i++) {
    const std::string word = argv[i];
    if (word == "--prepare") {prepare = true;} else if (word == "-h" || word == "--help") {
      help = true;
    } else if (word.rfind("-", 0) == 0) {wrong = true;} else {words.push_back(word);}
  }
  wrong = wrong || words.size() > 3;
  if (wrong || help) {
    std::fprintf(
      stderr,
      "usage: fetch_model [--prepare] [MODEL|default [VARIANT [ENGINE]]]\n"
      "  --prepare: prepare the model on its engine too: the node's first start is then quick\n");
    return wrong ? 2 : 0;
  }
  words.resize(3);
  depz_ros2::DepthRequest request{
    words[0].empty() ? "default" : words[0], words[1], words[2]};
  try {
    const depz::Settings settings = depz::config_from_env();
    depz::Context ctx = depz::Context::create(&settings);
    ctx.set_progress(depz_progress_print, ctx.get());
    request = depz_ros2::resolve_depth(ctx, rclcpp::get_logger("fetch_model"), request);
    if (request.model == "none") {
      std::printf("depth_model none: nothing to download\n");
      return 0;
    }
    const char * engine = request.engine.empty() ? nullptr : request.engine.c_str();
    std::string prepared;
    if (prepare) {
      depz::PrepareOptions options = depz::prepare_options();
      options.model = request.model.c_str();
      options.variant = request.variant.c_str();
      options.engine = engine;
      prepared = depz::prepare_model(ctx, &options).engine;
    }
    const auto files =
      depz::download_model(ctx, request.model.c_str(), request.variant.c_str(), engine);
    std::printf(
      "%s %s%s: %zu file(s) in the cache%s\n", request.model.c_str(), request.variant.c_str(),
      engine ? (" on " + request.engine).c_str() : "", files.size(),
      files.empty() ? " (a classical matcher: none needed)" : "");
    for (const std::string & f : files) {
      std::printf("  %s\n", f.c_str());
    }
    if (!prepared.empty()) {
      std::printf("prepared on %s: the node's start needs no network\n", prepared.c_str());
    }
  } catch (const depz::DepzError & e) {
    std::fprintf(stderr, "fetch_model: %s (%s)\n", depz::code_name(e.code()), e.what());
    return 1;
  } catch (const std::exception & e) {
    std::fprintf(stderr, "fetch_model: %s\n", e.what());
    return 1;
  }
  return 0;
}
