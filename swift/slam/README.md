<!-- SPDX-License-Identifier: Apache-2.0 -->
# DepzCameraSdkSlam (Swift)

SLAM (simultaneous localisation and mapping) for DEPZ stereo cameras, an optional part of the Swift package
`DepzCameraSdk`: where the camera is, the path it took and a map of the place, live or from a recording. macOS, Linux, iPhone and iPad.

```swift
import DepzCameraSdk
import DepzCameraSdkSlam

let source = try CameraSource(findCamera())
let slam = try SlamSession(source)
try source.open()
for _ in 0..<300 {
    try await Task.sleep(for: .milliseconds(100))
    let s = try slam.status()
    print(s.state, s.cameraFromWorld[3], s.cameraFromWorld[7], s.cameraFromWorld[11], s.pathCount)
}
try slam.stop()                         // the path and the map stay readable
try slam.saveMap("home.map")            // next time: SlamSession(source, mapPath: "home.map")
```

- `status()`: the state (`waiting`, `looking`, `tracking`, `lost`, `noDepth`, `stopped`, `failed`), the pose and the counts.
  The pose is `cameraFromWorld`, 4 x 4, 16 numbers row by row, metres: x right, y down, z forward.
  `noDepth`: for some seconds the two eyes have found no common points: a lens is covered, it is too dark, the wall is bare,
  or things are nearer than `nearestM` (metres, of this camera). It ends by itself.
- `path(from:tracked:)`: the poses and the times of their frames. When `status().pathVersion` grew, a place was
  recognised and earlier poses moved: read the whole path again.
- `mapPoints()`, `view()` (the picture and the points followed in it), `lens()`, `saveMap(_:)`.
- `stop()`, from any thread, waits for the frames already taken. The path and the map are freed with the session.
- `error`: what ended a session by itself (`failed`).
- Show the user of your program how many frames SLAM leaves out because the computer is too slow, for the path suffers from it: the
  recent share is how much `framesSkipped` grew between two calls of `status()` 5 seconds apart, divided by how much `framesTaken` and
  `framesSkipped` grew together. Frames that passed while
  SLAM was starting, before its first answer, are counted in `framesAtStart` alone.

A session runs beside a `Pipeline` on the same source, with depth or without, and does not slow its capture. A live
camera is rectified with the correction stored in it; with what a running pipeline's recalibration has found since, pass
`calibration: try pipeline.activeCalibration()`.

**A recording** read frame by frame: the answer does not depend on the speed of the computer:

```swift
let source = try MkvSource("walk.mkv", replayMode: .everyFrame, pacePlayback: false)
let slam = try SlamSession(source)
try source.open()
while let raw = try source.grab() { try slam.feed(raw) }
```

`Examples/Walk` does both.

## The native library

`libdepz_slam.0.dylib` (`libdepz_slam.so.0`) (on Linux with its libgomp beside it). Nothing is linked: the package loads it when
the first session is made, from the folder of the SDK's `libdepz`, `DEPZ_LIB_DIR`, or the program's rpath. It is of exactly
the SDK's version.

On iPhone and iPad (iOS and iPadOS 17, arm64) the library is a framework, `depz_slam.xcframework` inside the package, and the app
links it: it is never missing. The app adds the packages `DepzCameraSdk` and `DepzCameraSdkSlam` from two folders side by side.

- When the app leaves the screen iOS stops its threads and a camera gives nothing more. Save the map before: an app in the
  background may be ended without a word.
- The map grows with the walk (after 10 minutes 50 to 230 MB, at most 850 MB). iOS ends an app that takes too much memory:
  save the map and stop when the system warns.
- Watch `framesSkipped` and the system's `thermalState`.

## Errors

A `DepzError`, by its `code`:

| Code | When |
|---|---|
| `unavailable`, `details["reason"]` = `slam_not_installed` | the SLAM library was not found |
| `unsupportedPlatform` | the processor lacks AVX2, FMA or BMI2 (x86 only) |
| `ioError` | the map cannot be read or written; a file that was there stays as it was |
| `invalidData`, `not_a_map`, `damaged` | the file is not a map, or a broken one |
| `unsupportedVersion`, `newer_version` | a later version of this package wrote the map |
| `invalidArgument`, `other_camera`, `other_lens` | the map belongs to another camera |
| `invalidState`, `empty` | there is no map to save yet |
| `invalidState`, `not_recognised` | the loaded map's place was not recognised: its file is not written over, save under another name |
| `invalidState`, `no_depth` | the walk never had depth: there is no map to save |
| `modelNeedsStereo`, `noCalibration` | one eye; no calibration |

## Limits

- macOS 15 on Apple silicon, Linux x86-64 and arm64, iOS and iPadOS 17 (arm64).
- Stereo cameras: not a camera with one eye.
- The source is a `CameraSource` or a `MkvSource`, not a `CustomFrameSource`.
- The pose is a guess in the dark, at plain walls and after a jolt (state `lost`).
- A map belongs to the camera that made it: another camera does not open it.
- The map file and this interface may change in the next versions.

The Swift sources are open (Apache-2.0). The SLAM library is closed and comes compiled, under the DEPZ Camera Software License
Agreement (in its archive: `share/doc/depz-slam/EULA`).

`run_tests.sh` runs the tests against a native build with SLAM, `run_tests_ios.sh` in the iOS simulator.
