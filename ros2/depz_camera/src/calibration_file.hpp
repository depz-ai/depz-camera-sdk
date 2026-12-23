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

// calibration:= : the camera's calibration from a file, the SDK calibration JSON (what
// save_calibration, and "Save calibration to file" of the viewer and of the production program,
// write). The pipeline rectifies with it from the first frame (Pipeline::set_calibration: nothing
// is written to the camera, and the camera's stored correction does not apply to it).
#pragma once

#include <string>

#include <depz/depz.hpp>

namespace depz_ros2
{

struct CalibrationFile
{
  std::string path;
  depz::Calibration calibration;
  // the camera the file names ("": none); its lens model
  std::string serial, lens_model;
};

// Reads and checks a file. Throws std::runtime_error, in words, for a file that cannot be read, is
// not a calibration, or names two different cameras.
CalibrationFile read_calibration_file(const std::string & path);

// The serial a calibration JSON names, at serial_number, depz.serial or
// depz_calibration_report.serial ("": none). Throws std::runtime_error when two of them differ or
// the text is not JSON.
std::string serial_in(const std::string & json);

// Two serials of one camera (letter case ignored).
bool same_serial(const std::string & a, const std::string & b);

}  // namespace depz_ros2
