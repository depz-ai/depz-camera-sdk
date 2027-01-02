<!-- SPDX-License-Identifier: Apache-2.0 -->
# SLAM in C and C++

SLAM (simultaneous localisation and mapping) for DEPZ stereo cameras: where the camera is, the path it took and a map of the
place, live or from a recording. An optional library of its own, `libdepz_slam`, beside the SDK's three.

**What is open:** the interface, `include/depz/slam.h` (Apache-2.0; an installed SDK has it in `include/depz/`), and the
packages of the other languages over it. **What is not:** the library. It comes compiled, under the licence of the SDK's
binaries (`EULA`), and no build of this source tree makes it.

## The library

`depz-slam-native-<version>-<platform>.tar.gz` (Windows: `.zip`) of the same GitHub release and exactly the same version as
the SDK. Unpack it over the SDK's archive, so that its files lie beside `libdepz`:

| System | File | |
|---|---|---|
| Linux x86-64, arm64 | `lib/libdepz_slam.so.0` | with GCC's OpenMP runtime beside it |
| macOS 15, Apple silicon | `lib/libdepz_slam.0.dylib` | |
| Windows x64, ARM64 | `bin/depz_slam.dll` | no import library: load it at run time |

On x86-64 the processor needs AVX2, FMA and BMI2; without them a call gives `DEPZ_E_UNSUPPORTED_PLATFORM`.

A program that should also start where SLAM is not installed loads the library at run time (`dlopen`, `LoadLibrary`), as the
packages of the other languages and the ROS 2 driver do. Otherwise it is linked, on Linux:

```bash
cc -std=c99 examples/walk.c -I$SDK/include -L$SDK/lib -l:libdepz_slam.so.0 -ldepz -Wl,-rpath,$SDK/lib
```

## A walk

`examples/walk.c` reads a recording frame by frame, prints the camera's path and saves the map. The rest (a camera, pictures of
one's own instead of a source, a saved map, the states and errors) is described in the header.

Show the user of your program how many frames SLAM leaves out because the computer is too slow, for the path suffers from it: the
recent share is how much `frames_skipped` grew between two calls of `depz_slam_session_status` 5 seconds apart, divided by how much `frames_taken` and
`frames_skipped` grew together. Frames that passed while
SLAM was starting, before its first answer, are counted in `frames_at_start` alone.

The interface and the map file may change in the next versions.
