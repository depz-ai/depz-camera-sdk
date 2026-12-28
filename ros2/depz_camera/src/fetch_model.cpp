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
//
// "default" is decided as the node decides it, on this computer (resolve_depth: a GPU engine's
// recommended model, else the classical matcher, which has no files). The files go to the cache of
// the user who runs it (~/.cache/depz): run it as the user the node runs as (a service's user too).
// Prints the model, the variant and each file; exit 0, or 1 with the SDK's error.
#include <cstdio>
#include <string>

#include <depz/depz.hpp>
#include <rclcpp/logging.hpp>

#include "depth_model.hpp"

int main(int argc, char ** argv)
{
  const std::string first = argc > 1 ? argv[1] : "";
  if (argc > 4 || first == "-h" || first == "--help") {
    std::fprintf(stderr, "usage: fetch_model [MODEL|default [VARIANT [ENGINE]]]\n");
    return argc > 4 ? 2 : 0;
  }
  depz_ros2::DepthRequest request{
    argc > 1 ? argv[1] : "default", argc > 2 ? argv[2] : "", argc > 3 ? argv[3] : ""};
  try {
    const depz::Settings settings = depz::config_from_env();
    const depz::Context ctx = depz::Context::create(&settings);
    request = depz_ros2::resolve_depth(ctx, rclcpp::get_logger("fetch_model"), request);
    if (request.model == "none") {
      std::printf("depth_model none: nothing to download\n");
      return 0;
    }
    const char * engine = request.engine.empty() ? nullptr : request.engine.c_str();
    const auto files =
      depz::download_model(ctx, request.model.c_str(), request.variant.c_str(), engine);
    std::printf(
      "%s %s%s: %zu file(s) in the cache%s\n", request.model.c_str(), request.variant.c_str(),
      engine ? (" on " + request.engine).c_str() : "", files.size(),
      files.empty() ? " (a classical matcher: none needed)" : "");
    for (const std::string & f : files) {
      std::printf("  %s\n", f.c_str());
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
