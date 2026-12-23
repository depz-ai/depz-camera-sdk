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

// list_cameras: one line "namespace serial" for each attached camera the SDK can use, for a launch
// file that starts a node for each (cameras:=all). The namespace is the camera family and the
// camera's number in that family, the cameras in the order of their serials: varius_0, varius_1,
// minima_0. Never the serial: a topic name is copied into logs, bags and public issues; the serial
// stays in this line's second column, the node's log and /diagnostics.
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include <depz/depz.hpp>

int main()
{
  try {
    const depz::Settings settings = depz::config_from_env();
    const depz::Context ctx = depz::Context::create(&settings);
    std::vector<depz::CameraStatus> usable;  // move-only: they hold the camera
    for (depz::CameraStatus & status : depz::scan_cameras(ctx)) {
      if (!status.usable()) {
        std::fprintf(
          stderr, "list_cameras: skipped %s %s (%s)\n",
          status.name.c_str(), status.serial.c_str(), status.message.c_str());
        continue;
      }
      usable.push_back(std::move(status));
    }
    std::sort(
      usable.begin(), usable.end(),
      [](const depz::CameraStatus & a, const depz::CameraStatus & b) {return a.serial < b.serial;});
    std::map<std::string, int> in_family;
    for (const depz::CameraStatus & status : usable) {
      const std::string family = status.camera->camera_family();
      std::string name = family + "_" + std::to_string(in_family[family]++);
      for (char & c : name) {
        c =
          std::isalnum(static_cast<unsigned char>(c)) ? static_cast<char>(std::tolower(
            static_cast<
              unsigned char>(c))) : '_';
      }
      std::printf("%s %s\n", name.c_str(), status.serial.c_str());
    }
  } catch (const depz::DepzError & e) {
    std::fprintf(stderr, "list_cameras: %s (%s)\n", depz::code_name(e.code()), e.what());
    return 1;
  }
  return 0;
}
