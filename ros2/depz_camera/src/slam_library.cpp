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

#include "slam_library.hpp"

#include <dlfcn.h>

#include <stdexcept>
#include <string>

namespace depz_ros2
{
namespace
{

template<class F>
void find(void * library, const char * name, F & function)
{
  function = reinterpret_cast<F>(dlsym(library, name));
  if (!function) {
    throw std::runtime_error(
            std::string("slam: the library has no ") + name + ": it is not of this SDK's version");
  }
}

}  // namespace

SlamLibrary::SlamLibrary(const std::string & file)
{
  const char * const name = file.empty() ? "libdepz_slam.so.0" : file.c_str();
  void * const library = dlopen(name, RTLD_NOW | RTLD_LOCAL);
  if (!library) {
    const char * const why = dlerror();
    throw std::runtime_error(
            std::string("slam: the SDK's SLAM library is not installed (") +
            (why ? why : name) + "): README, Path and map");
  }
  find(library, "depz_slam_session_create", create);
  find(library, "depz_slam_session_release", release);
  find(library, "depz_slam_session_check", check);
  find(library, "depz_slam_session_status", status);
  find(library, "depz_slam_session_path", path);
  find(library, "depz_slam_session_map_points", map_points);
  find(library, "depz_slam_session_save_map", save_map);
}

}  // namespace depz_ros2
