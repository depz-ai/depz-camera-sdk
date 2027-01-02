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

// The words of preparing.hpp: what the log and /diagnostics say while a depth model is fetched and
// prepared.
#include <cstdio>
#include <string>

#include "preparing.hpp"

namespace
{

int failed = 0;

void same(const std::string & got, const std::string & want)
{
  if (got == want) {return;}
  std::fprintf(stderr, "got  '%s'\nwant '%s'\n", got.c_str(), want.c_str());
  failed++;
}

depz_progress_event_t event(depz_progress_step step, const char * name)
{
  depz_progress_event_t e{};
  e.struct_size = sizeof e;
  e.step = step;
  e.state = DEPZ_PROGRESS_GOING;
  e.name = name;
  e.item = e.items = 1;
  e.done = e.total = -1;
  e.bytes_per_s = e.seconds_left = e.quiet_s = e.earlier_s = -1;
  e.elapsed_s = 4;
  return e;
}

}  // namespace

int main()
{
  using depz_ros2::preparing_text;
  depz_progress_event_t e = event(DEPZ_PROGRESS_STEP_DOWNLOAD, "model.onnx");
  same(preparing_text(e), "downloading model.onnx");
  e.item = 2, e.items = 3, e.done = 12000000, e.total = 48000000;
  e.bytes_per_s = 3.1e6, e.seconds_left = 11.6;
  same(
    preparing_text(e), "downloading model.onnx (2 of 3): 12 of 48 MB, 3.1 MB/s, about 12 s left");
  e.quiet_s = 8;
  same(
    preparing_text(e),
    "downloading model.onnx (2 of 3): 12 of 48 MB, no data for 8 s: is the network there?");
  same(depz_ros2::preparing_values(e).at(2).second, "12.0");
  e.state = DEPZ_PROGRESS_END;
  same(preparing_text(e), "downloading model.onnx (2 of 3): done in 4 s");

  e = event(DEPZ_PROGRESS_STEP_PREPARE, "tensorrt-fp16");
  e.detail = DEPZ_PROGRESS_DETAIL_BUILDING;
  same(
    preparing_text(e),
    "preparing the depth model on tensorrt-fp16: 4 s so far, it can take minutes, once");
  e.earlier_s = 95;
  same(
    preparing_text(e),
    "preparing the depth model on tensorrt-fp16: 4 s so far, 95 s the last time");
  e.earlier_other_model = 1;  // another model's time promises nothing of this one
  same(
    preparing_text(e),
    "preparing the depth model on tensorrt-fp16: 4 s so far, it can take minutes, once");
  same(depz_ros2::preparing_values(e).at(0).second, "prepare");

  e = event(DEPZ_PROGRESS_STEP_CAMERA, "CNAB12CD34");
  same(preparing_text(e), "opening camera CNAB12CD34");
  e.detail = DEPZ_PROGRESS_DETAIL_STARTING_AGAIN;
  same(preparing_text(e), "starting camera CNAB12CD34 again, one eye sent no picture");
  return failed == 0 ? 0 : 1;
}
