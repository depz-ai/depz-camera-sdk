<!-- SPDX-License-Identifier: Apache-2.0 -->
# DEPZ Camera SDK SLAM for Unity (`com.depz.camera-sdk.slam`)

Where a DEPZ stereo camera is, the path it took and a map of the place, live or from a recording: SLAM (simultaneous
localisation and mapping) in Unity. An optional part of `com.depz.camera-sdk`. The managed API is the C# package
`Depz.Camera.Sdk.Slam`, the same assembly and the same native library as on NuGet.

| | |
|---|---|
| Unity, scripting backends, systems | those of `com.depz.camera-sdk`: Windows x64, Linux x64, macOS 15 or newer on Apple Silicon (Editor and players), Android 12 or newer on ARM64. Not in a web build: it builds with this package, and `DepzSlamLibrary.Load` says that there is no SLAM (`DepzException`, `UnsupportedPlatform`) |
| Processor | on Windows and Linux one with AVX2, FMA and BMI2 |
| Cameras | stereo cameras, not one with a single eye |
| Licence | the DEPZ Camera Software License Agreement (`licenses/EULA`); the licences of the other software inside are beside it. The package's own C# is Apache-2.0 |

## Install

Install `com.depz.camera-sdk` first, then this package **of exactly the same version**, in the same way: **Window >
Package Manager > + > Add package from git URL...** with

```
https://github.com/depz-ai/depz-camera-sdk.git?path=unity/com.depz.camera-sdk.slam#v<version>
```

or **Add package from tarball...** with `com.depz.camera-sdk.slam-<version>.tgz` from the same GitHub Release. Packages
of different versions are refused when the program starts, with a line in the log.

## Use

```csharp
using Depz.Camera.Sdk;
using Depz.Camera.Sdk.Slam;
using Depz.Camera.Sdk.Slam.Unity;

// once, on another thread: opening a camera takes a second or more
source = new CameraSource(DepzSdk.FindCamera());
slam = new SlamSession(source);      // takes the camera's frames by itself, on threads of its own
source.Open();

// in Update
var s = slam.Status();
var pose = DepzSlamPose.ToUnity(s.CameraFromWorld);
transform.SetPositionAndRotation(pose.position, pose.rotation);
label.text = s.State.ToString();     // Tracking, Lost, NoDepth, ...

// at the end
slam.SaveMap(Path.Combine(Application.persistentDataPath, "home.map"));   // next time: new SlamSession(source, mapPath: ...)
slam.Dispose();
source.Dispose();
```

SLAM's own axes are x right, y down, z forward. `DepzSlamPose.ToUnity` gives a pose as a Unity `Pose` and a map's point
as a `Vector3`, in metres. The world begins where the camera was at the first frame, or is the loaded map's.

`SlamSession` is described in the C# package's README: the states, the path, the map's points, the picture with the points
followed in it, the errors. Any thread may call it. `Status()` is quick enough for every frame; `Path`, `MapPoints` and
`View` copy what they return: ask for them when `PathCount`, `PathVersion` or `MapVersion` grew. `Dispose` waits for the
frames already taken.

SLAM runs beside a `Pipeline` on the same source, so a program may have depth and the pose at once.

**Android.** Ask for the camera with `DepzAndroidCameras` first, end the session in `OnApplicationPause(true)` and begin a
new one when the app is back, as with a pipeline (the README of `com.depz.camera-sdk`, Android).

## Sample: Follow the camera

Import it from the Package Manager (**com.depz.camera-sdk.slam > Samples > Follow the camera**) and open
`FollowCamera.unity`. An object moves and turns as the camera does; its path and its direction are seen from above. To
follow a recording, set `DepzFollowCamera.RecordingPath` or start the player with `-depzRecording <file.mkv>`.
