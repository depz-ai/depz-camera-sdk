<!-- SPDX-License-Identifier: Apache-2.0 -->
# DEPZ Camera SDK for Unity (`com.depz.camera-sdk`)

The DEPZ stereo camera SDK in Unity: list the cameras, replay recordings, and run the depth
pipeline. The managed API is the C# binding `Depz.Camera.Sdk`. It is the same assembly as the
NuGet package's `netstandard2.1` build, byte for byte, with the same native libraries.

| | |
|---|---|
| Unity | 2021.3 or newer (API compatibility level .NET Standard 2.1 or .NET Framework) |
| Scripting backends | Mono and IL2CPP |
| Editor and players | Windows x64, Linux x64, macOS 15 or newer on Apple Silicon (arm64) |
| Android players | Android 12 (API level 31) or newer, ARM64, IL2CPP, built with Unity 6 |
| Web builds | built with Unity 6, by `DepzPlayer`; see "Web builds" for the browsers and the limits |
| Not supported yet | iOS, Intel Macs, Windows and Linux on ARM |
| Licence | the DEPZ Camera Software License Agreement (`licenses/EULA`), because the native libraries carry closed parts. `licenses/` also holds the native SDK's LICENSE, NOTICE and `third_party/` |

## Install

**By git URL (final releases).** In Unity, open **Window > Package Manager**, click **+**,
choose **Add package from git URL...**, and enter:

```
https://github.com/depz-ai/depz-camera-sdk.git?path=unity/com.depz.camera-sdk#v0.9.10
```

or add it to `Packages/manifest.json`:

```json
"com.depz.camera-sdk": "https://github.com/depz-ai/depz-camera-sdk.git?path=unity/com.depz.camera-sdk#v0.9.10"
```

The URL is pinned to the release tag (`#v0.9.10`); never point it at a branch. The public
repository carries the package as released, native libraries included: the same files as the
release's tarball. Only final releases are in that repository. A release candidate such as
`0.3.0rc2` has no `#v0.3.0rc2` there: install its tarball instead.

**From the GitHub Release (a tarball).** Every release, candidates included, attaches
`com.depz.camera-sdk-<version>.tgz` (`v0.9.10`: `com.depz.camera-sdk-0.9.10.tgz`). In Unity, open
**Window > Package Manager**, click **+**, choose **Add package from tarball...**, and pick the
file. To keep the file with the project, put it under `Packages/` and reference it in
`Packages/manifest.json`:

```json
"com.depz.camera-sdk": "file:com.depz.camera-sdk-0.9.10.tgz"
```

OpenUPM and the Asset Store come later.

**Engines and models** work as they do for C#. The classical model (`sgbm`) needs nothing
more. The neural models' runtimes are installed into the shared engines folder with
`depz engines install` (the `depz` command of the native SDK or the Python package), and models
download on first use. The engine plugins themselves ship in this package
(`Plugins/<platform>/depz-engines/`), and a player build copies them beside `depz_inference`.

## Use

```csharp
using Depz.Camera.Sdk;

foreach (var c in DepzSdk.ScanCameras())
    Debug.Log($"{c.Serial} {c.Name}: {c.State}");

using var model = DepzInference.BuildInference("sgbm", "360x640");
using var stage = new DepthStage(model);
using var pipeline = new Pipeline(new CameraSource(DepzSdk.FindCamera()),
    new Stage[] { stage }, new PipelineConfig { Streams = Streams.Depth });
pipeline.Start();
using var frame = pipeline.Get(TimeSpan.FromSeconds(5));
ReadOnlySpan<float> row = frame!.Depth!.Row<float>(180);   // metres, zero copy
```

The C# binding's README describes the whole API. Errors are one exception type,
`DepzException(Code, Message, Details)`.

**As textures, without a thread of your own.** `DepzPlayer` (namespace `Depz.Camera.Sdk.Unity`) opens a camera or a
recording and gives both eyes and the depth as textures. Its calls are awaited and never block, its frames come on
the main thread, and the same script runs on a computer, on Android and in a web build:

```csharp
using Depz.Camera.Sdk;
using Depz.Camera.Sdk.Unity;

DepzPlayer player;
float[] metres;

async void Start()
{
    try
    {
        player = await DepzPlayer.OpenCameraAsync();   // the first camera; or OpenRecordingAsync(path), then player.Play()
        player.FrameReady += frame =>
        {
            left.texture = player.Left;                // both eyes, straightened
            right.texture = player.Right;
            depth.texture = player.Depth;              // metres, one float a pixel; 0: none there
            if (player.ReadDepth(ref metres))          // the same as numbers, rows from the top
                Debug.Log(metres[frame.DepthHeight / 2 * frame.DepthWidth + frame.DepthWidth / 2]);
        };
        player.Ended += why => Debug.Log(why == null ? "the end of the recording" : why.Message);
    }
    catch (DepzException e) { Debug.LogError(e.Code + ": " + e.Message); }
}

void OnDestroy() => player?.Dispose();
```

A texture is filled only when a script has asked for it. `DepzPlayerOptions` names the model (`sgbm` unless you say
otherwise; `""`: no depth), the engine and the picture's size. `player.Pipeline` is the pipeline behind it, for
everything else; it is null in a web build.

**Threads.** With a `Pipeline` of your own, `Pipeline.Get` blocks, and your own `Stage`s and sources run on the
library's threads. Do not touch Unity objects there: hand the data to the main thread.

**The first start** may download a model or build an engine for minutes, and these calls block:
make them on another thread. `DepzUnityProgress.OnMainThread` (namespace `Depz.Camera.Sdk.Unity`) brings the
progress to the main thread, where a script may show it, and a `CancellationToken` ends the call:

```csharp
var progress = DepzUnityProgress.OnMainThread(e => label.text = $"{e.Step} {e.Name} {e.Done} of {e.Total}", cancel.Token);
await Task.Run(() => DepzInference.PrepareModel("lite-any-stereo", "v2-s-320x192", progress: progress));
```

`BuildInference`, `Pipeline.Start` and the installs take the same function; `DepzSdk.SetProgress` sets it for the
whole program. The sample does this. In Unity the SDK writes no progress to the terminal by itself.

`DepzInference.Check()` says what is missing on a computer. Its advice (`Fix`) may name the command `depz-camera prepare`, which this
package does not have: call `DepzInference.InstallEngines` for a missing engine and `DepzInference.PrepareModel` for the rest.

**A camera that delivers nothing.** If an open camera sends no frame for
`PipelineConfig.NoFramesAfterS` (10 s), the pipeline reports it (`LastError`, `NoFrames`) and
reopens the camera once. If frames do not come back, `Get()` with no timeout (and `Frames()`)
throws `DepzException` with `ErrorCode.NoFrames` instead of blocking for ever; `Get(timeout)`
still returns null. Stop the pipeline and start a new one, or ask the user to replug the camera.

**SLAM** (where the camera is, its path and a map) is a second package, `com.depz.camera-sdk.slam`, of the same version
and from the same places.

## Sample: Live depth

Import it from the Package Manager (**com.depz.camera-sdk > Samples > Live depth**) and open
`LiveDepth.unity`. It is a script on `DepzPlayer`: it lists the attached cameras and shows the first
one's depth, in grey from near (white) to far (black), on a computer, on Android and in a web build. It
uses the classical `sgbm` model, so nothing is downloaded.

**Mono model + eye.** Tick `MonoModel` (or start the player with `-depzMono left|right`) to run
the catalog's model for one eye (`DepzInference.DefaultModel(mono: true)`: Metric3D,
downloaded on first use) on the eye `MonoEye` instead of `sgbm`; a mono camera (an
Odin) or a one-eye recording always gets it. The status line shows what the depth is (`PipelineInfo.DepthScaleKind`:
`metric`, `relative` or `user_scaled`). To set the scale, click points of known distance on the
picture (`ScaleDistanceMetres` each), then **Fit scale** (`DepthStage.FitDepthScale`: one point
for a metric model, two or more at different depths for a relative one); **Reset scale** gives
the model's defaults back (`DepthStage.ResetDepthScale`). Not in a web build.

To play a recording instead, set `DepzLiveDepth.RecordingPath`, or start the player with
`-depzRecording <file.mkv>`; in a web build the path is an address. `MaxFrames` (or `-depzFrames <n>`) stops after `n` frames. In
batch mode the player then quits, with exit code 0 when frames arrived.

## What the package does for you

- **Library names.** Unity looks for `lib<name>.so` and `lib<name>.dylib`. The package
  therefore carries `libdepz.so`, which is the NuGet package's `libdepz.so.1` under another
  name. `libdepz_inference` and `libdepz_depth` refer to `libdepz` by its versioned name,
  so `DepzNativeLibraries` loads the three in their order before the first scene (and when
  the Editor loads scripts). If they fail to load, it logs the reason once.
- **Engine plugins.** `libdepz_inference` loads them from `depz-engines/` beside itself. Unity
  would flatten them into the player's plugin folder, so they are imported with every platform
  off, and a build step (`DepzEnginesBuildStep`) copies the folder beside the player's
  `depz_inference`.
- **IL2CPP.** Every callback that native code calls is a static method marked
  `[MonoPInvokeCallback]`. Delegates are not generic, structs are blittable, and nothing uses
  reflection. Unity ignores a `link.xml` inside a package, so `DepzLinkerProcessor` hands the
  linker one that keeps `Depz.Camera.Sdk` whole under any stripping level.

- **Android.** A build step adds what the camera needs to the app's manifest (the permissions `CAMERA` and
  `INTERNET`, USB host), has the phone extract the native libraries at the install, and stops a build with other
  settings than the table's, with the reason. The SDK's data and models are in the app's own folders.

## Android

In **Project Settings > Player > Android** choose the scripting backend **IL2CPP**, the target architecture
**ARM64** alone and the minimum API level **31**. The camera is plugged into the phone's USB-C port.

Android gives a USB camera to an app only after the user agreed, twice: to the camera permission and to this device.
`DepzAndroidCameras` (namespace `Depz.Camera.Sdk.Unity`) asks both and hands the camera to the SDK, which then lists
and opens it as on a computer:

```csharp
DepzAndroidCameras.Changed += () =>
{
    if (DepzAndroidCameras.Access == DepzCameraAccess.Ready) StartDepth();   // your code: CameraSource(DepzSdk.FindCamera())
    else StopDepth();                                                        // unplugged, or not allowed
};
DepzAndroidCameras.Start();   // again after a refusal: asks again
```

`Changed` comes on the main thread. On a computer `Access` is `Ready` at once, so the same script works in the
Editor. Dispose the player (or stop the pipeline) in `OnApplicationPause(true)` and start a new one when the app is back. The sample does all
of this.

The engines are `onnx-cpu` and `litert-gpu`; both are in the package, there is nothing to install. The models
download on first use.

## Web builds

In a web build the native libraries cannot run. There `DepzPlayer` works over the DEPZ web SDK
(`@depz/camera-sdk-web` of the same version), which is in this package. All is computed in the page; pictures never leave it.

| To open | Browser |
|---|---|
| a DEPZ stereo camera | Chrome, Edge and other browsers made from Chromium, on Linux and Windows; Firefox on Linux, in one size: 768 x 432 per eye |
| a recording | Chrome and Firefox on Linux, Chrome and Edge on Windows, Chrome on Android |

- **Serving the build.** Over https or from localhost. A build step puts the folder `DepzCameraSdk` (27 MB) beside `index.html`: serve it
  too. The browser loads from it only what is used: the core when a script first opens something, an engine only with a neural model.
- **Cameras.** The browser asks the person for the camera: call `ListCamerasAsync` or `OpenCameraAsync` from a click. Open it before a scene begins heavy work: a camera's
  calibration comes with its first second of pictures. A page that is shown in
  another one's frame needs `allow="camera"` there.
- **Recordings.** `OpenRecordingAsync` takes an address; a file in `StreamingAssets` is
  `Application.streamingAssetsPath + "/name.mkv"`, as on a computer. Another site's file needs that site's permission (CORS).
- **Models.** `sgbm` and `stereo-bm` download nothing. `lite-any-stereo`, `lite-any-stereo-m` and `c-fast-foundationstereo` are
  downloaded on first use; the last one only with `AcceptLicence`, when the person has accepted its licence.
- **Not in a browser:** models for one eye, `player.Pipeline` and every other call of the SDK (`DepzSdk`, `DepzInference`, `Pipeline`, ...), which
  need the native libraries: they throw `DllNotFoundException`. `DepzNativeLibraries.Load` says it as a `DepzException`
  (`UnsupportedPlatform`). SLAM does not run there either. On an iPhone the page gets `UnsupportedPlatform`.

## macOS

Unity loads `libdepz.dylib`, and the other two libraries name `@rpath/libdepz.1.dylib`.
The load order above satisfies that. macOS is a preview.
