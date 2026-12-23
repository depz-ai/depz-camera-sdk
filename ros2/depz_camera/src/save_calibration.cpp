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

// save_calibration: a camera's calibration into a file, for calibration:= (README, A calibration
// from a file). The SDK calibration JSON of the camera (Calibration::to_json), with the stored
// correction applied unless --uncorrected, and the camera's serial under "depz" (a key the SDK
// ignores; the node checks it against the camera it opens). Reads the camera, writes nothing to it.
//
//   ros2 run depz_camera save_calibration FILE [SERIAL] [--uncorrected]
//
// SERIAL: the camera (empty: the only one attached). Exit 0, 1 with the SDK's error, 2 usage.
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

#include <depz/depz.hpp>

#include "calibration_file.hpp"

int main(int argc, char ** argv)
{
  std::vector<std::string> words;
  bool corrected = true;
  for (int i = 1; i < argc; i++) {
    const std::string w = argv[i];
    if (w == "--uncorrected") {
      corrected = false;
    } else if (w == "-h" || w == "--help" || (!w.empty() && w[0] == '-')) {
      std::fprintf(stderr, "usage: save_calibration FILE [SERIAL] [--uncorrected]\n");
      return w == "-h" || w == "--help" ? 0 : 2;
    } else {
      words.push_back(w);
    }
  }
  if (words.empty() || words.size() > 2) {
    std::fprintf(stderr, "usage: save_calibration FILE [SERIAL] [--uncorrected]\n");
    return 2;
  }
  const std::string & file = words[0];
  try {
    const depz::Settings settings = depz::config_from_env();
    const depz::Context ctx = depz::Context::create(&settings);
    const depz::CameraInfo camera = depz::find_camera(ctx, words.size() > 1 ? words[1] : "");
    const std::string serial = camera.serial();
    std::string json =
      depz::camera_calibration(ctx, serial, corrected).to_json();
    if (depz_ros2::serial_in(json).empty() && !serial.empty()) {
      const size_t end = json.find_last_of('}');
      json = json.substr(0, end) + ", \"depz\": {\"serial\": \"" + serial +
        "\", \"source\": \"save_calibration\", \"corrected\": " +
        (corrected ? "true" : "false") + "}}\n";
    }
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out << json;
    out.close();
    if (!out) {
      std::fprintf(stderr, "save_calibration: %s cannot be written\n", file.c_str());
      return 1;
    }
    std::printf(
      "%s: the calibration of %s %s%s\n", file.c_str(), camera.name().c_str(),
      serial.c_str(), corrected ? "" : " (without its stored correction)");
  } catch (const depz::DepzError & e) {
    std::fprintf(stderr, "save_calibration: %s (%s)\n", depz::code_name(e.code()), e.what());
    return 1;
  } catch (const std::exception & e) {
    std::fprintf(stderr, "save_calibration: %s\n", e.what());
    return 1;
  }
  return 0;
}
