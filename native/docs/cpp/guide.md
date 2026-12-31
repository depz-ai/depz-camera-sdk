<!-- SPDX-License-Identifier: Apache-2.0 -->
# C++ SDK: guide

## A first program

Depth from a recording, or from the first usable camera when no file is given, with the
classical matcher `sgbm` (no download, no engine pack):

```cpp
#include <depz/depz.hpp>

#include <cstdio>

int main(int argc, char **argv) {
  try {
    depz::Context ctx = depz::Context::create();
    depz::Source source = argc > 1 ? depz::mkv_source(ctx, argv[1]) : depz::find_camera(ctx).source();
    depz::Inference inf = depz::Inference::create(ctx, "sgbm", "360x640");
    depz::StageHandle depth = depz::make_depth_stage(inf);
    depz::PipelineConfig pc = depz::pipeline_config();
    pc.streams = DEPZ_STREAM_DISPARITY | DEPZ_STREAM_DEPTH;
    depz::Pipeline pipeline = depz::Pipeline::create(source, {&depth}, &pc);
    pipeline.start();
    for (int i = 0; i < 5; i++) {
      depz::Frame f = pipeline.next(10000);
      const depz_image_t d = f.image(DEPZ_IMAGE_DISPARITY);
      std::printf("frame %lld: disparity %dx%d\n", static_cast<long long>(f.info().frame_number), d.width, d.height);
    }
    pipeline.stop();
    return 0;
  } catch (const depz::DepzError &e) {
    std::fprintf(stderr, "%s: %s\n", depz::code_name(e.code()), e.what());
    return 1;
  }
}
```

Stop the pipeline before `main` returns, as here. A pipeline kept in a global or static object, or stopped in an
`atexit` handler, ends while the program is already exiting: on Windows that can wait for ever.

A neural model instead: `depz::Inference::create(ctx, "lite-any-stereo", "v2-s-640x384")`.
It is downloaded on first use and needs its engine's pack (`depz engines install cpu`; the
engines: [C SDK guide](../c/guide.md#engines)). Which model on which device: the
[C SDK guide](../c/guide.md#which-model-on-which-device).

## Build it

```cmake
cmake_minimum_required(VERSION 3.16)
project(app CXX)
set(CMAKE_CXX_STANDARD 17)
find_package(depz REQUIRED)
add_executable(app app.cpp)
target_link_libraries(app PRIVATE depz::depz_depth)   # brings depz_inference and depz
```

```bash
cmake -S . -B build -DCMAKE_PREFIX_PATH=/opt/depz-sdk
cmake --build build
./build/app rec.mkv
```

What a build needs on each system, Windows' runtime and DLLs, pkg-config: the
[C SDK guide](../c/guide.md#build-a-program).

## More of the API

```cpp
for (const depz::CameraStatus &st : depz::scan_cameras(ctx))
  std::printf("%s %s\n", st.serial.c_str(), st.usable() ? "usable" : st.message.c_str());

depz::Calibration cal = pipeline.active_calibration();   // baseline_m(), to_json(), ...
pipeline.controls(DEPZ_SCOPE_CAMERA).set("exposure", 200);
pipeline.recalibration().trigger(2000);                  // true when a correction was applied
```

What the C API of a build does not have yet throws `NOT_IMPLEMENTED`, naming the C call.

## The examples

The archive's `share/depz/examples/` builds each program in C and C++:
`list_cameras_cpp` (the attached cameras and their modes), `depth_to_disk_cpp` (depth frames
of a camera or a recording as PFM files), `custom_stage` (an own pipeline stage),
`custom_model` (an own depth model), `replay_record`.

```bash
cmake -S /opt/depz-sdk/share/depz/examples -B ex -DCMAKE_PREFIX_PATH=/opt/depz-sdk
cmake --build ex
./ex/list_cameras_cpp
./ex/depth_to_disk_cpp out/ rec.mkv 10
```
