<!-- SPDX-License-Identifier: Apache-2.0 -->
# Depz.Camera.Sdk.Slam

SLAM (simultaneous localisation and mapping) for DEPZ stereo cameras, an optional part of
`Depz.Camera.Sdk`: where the camera is, the path it took and a map of the place, live or from a recording.

```bash
dotnet add package Depz.Camera.Sdk.Slam
```

```csharp
using Depz.Camera.Sdk;
using Depz.Camera.Sdk.Slam;

using var source = new CameraSource(DepzSdk.FindCamera());
using var slam = new SlamSession(source);
source.Open();
for (var i = 0; i < 300; i++)
{
    Thread.Sleep(100);
    var s = slam.Status();
    Console.WriteLine($"{s.State} {s.CameraFromWorld[3]:F2} {s.CameraFromWorld[7]:F2} {s.CameraFromWorld[11]:F2} {s.PathCount}");
}
slam.Stop();                                // the path and the map stay readable
slam.SaveMap("home.map");                   // next time: new SlamSession(source, mapPath: "home.map")
```

- `Status()`: the state (`Waiting`, `Looking`, `Tracking`, `Lost`, `NoDepth`, `Stopped`, `Failed`), the pose and the counts.
  The pose is `CameraFromWorld`, 4 x 4, 16 numbers row by row, metres: x right, y down, z forward.
  `NoDepth`: for some seconds the two eyes have found no common points: a lens is covered, it is too dark, the wall is bare,
  or things are nearer than `NearestM` (metres, of this camera). It ends by itself.
- `Path(first)`: the poses and the times of their frames. When `Status().PathVersion` grew, a place was recognised
  and earlier poses moved: read the whole path again.
- `MapPoints()`, `View()` (the picture and the points followed in it), `Lens`, `SaveMap(path)`.
- `Stop()`, from any thread, waits for the frames already taken. `Dispose()` also frees the path and the map.
- `Error`: what ended a session by itself (`Failed`).
- Show the user of your program how many frames SLAM leaves out because the computer is too slow, for the path suffers from it: the
  recent share is how much `FramesSkipped` grew between two calls of `Status()` 5 seconds apart, divided by how much `FramesTaken` and
  `FramesSkipped` grew together. Frames that passed while
  SLAM was starting, before its first answer, are counted in `FramesAtStart` alone.

A session runs beside a `Pipeline` on the same source, with depth or without, and does not slow its capture. A live
camera is rectified with the correction stored in it; with what a running pipeline's recalibration has found since, pass
`calibration: pipeline.ActiveCalibration`.

**A recording** read frame by frame: the answer does not depend on the speed of the computer:

```csharp
using var source = new MkvSource("walk.mkv", ReplayMode.EveryFrame);
using var slam = new SlamSession(source);
source.Open();
while (source.Grab() is { } raw)
    using (raw) slam.Feed(raw);
```

`examples/Walk` does both.

## Errors

A `DepzException`, by its `Code`:

| Code | When |
|---|---|
| `Unavailable`, `Details["reason"]` = `slam_not_installed` | the SLAM library is not beside the program |
| `UnsupportedPlatform` | the processor lacks AVX2, FMA or BMI2 (x86 only) |
| `IoError` | the map cannot be read or written; a file that was there stays as it was |
| `InvalidData`, `not_a_map`, `damaged` | the file is not a map, or a broken one |
| `UnsupportedVersion`, `newer_version` | a later version of this package wrote the map |
| `InvalidArgument`, `other_camera`, `other_lens` | the map belongs to another camera |
| `InvalidState`, `empty` | there is no map to save yet |
| `InvalidState`, `not_recognised` | the loaded map's place was not recognised: its file is not written over, save under another name |
| `InvalidState`, `no_depth` | the walk never had depth: there is no map to save |
| `ModelNeedsStereo`, `NoCalibration` | one eye; no calibration |

## Limits

- linux-x64, linux-arm64, win-x64, win-arm64 (Windows 11), osx-arm64 (macOS 15). In Unity: the package `com.depz.camera-sdk.slam`, also for Android.
- Stereo cameras: not a camera with one eye.
- The source is a `CameraSource` or a `MkvSource`, not a `CustomFrameSource`.
- The pose is a guess in the dark, at plain walls and after a jolt (state `Lost`).
- A map belongs to the camera that made it: another camera does not open it.
- The map file and this interface may change in the next versions.

The C# sources are open (Apache-2.0). The SLAM library is closed and comes compiled, so the package is under the DEPZ Camera
Software License Agreement (`licenses/EULA`); the licences of the other software inside are beside it. It works with `Depz.Camera.Sdk` of exactly the same version.
