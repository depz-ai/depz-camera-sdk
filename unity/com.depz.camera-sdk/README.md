<!-- SPDX-License-Identifier: Apache-2.0 -->
# DEPZ Camera SDK for Unity (`com.depz.camera-sdk`)

The DEPZ stereo camera SDK in Unity: list the cameras, replay recordings, and run the depth
pipeline. The managed API is the C# binding `Depz.Camera.Sdk`. It is the same assembly as the
NuGet package's `netstandard2.1` build, byte for byte, with the same native libraries.

| | |
|---|---|
| Unity | 2021.3 or newer (API compatibility level .NET Standard 2.1 or .NET Framework). |
| Scripting backends | Mono and IL2CPP |
| Editor and players | Windows x64, Linux x64, macOS 15 or newer on Apple Silicon (arm64) |
| Not supported yet | Android, iOS, WebGL, Intel Macs, Windows and Linux on ARM |
| Licence | the DEPZ Camera Software License Agreement (`licenses/EULA`), because the native libraries carry closed parts. `licenses/` also holds the native SDK's LICENSE, NOTICE and `third_party/` |

## Install

**By git URL (final releases).** In Unity, open **Window > Package Manager**, click **+**,
choose **Add package from git URL...**, and enter:

```
https://github.com/depz-ai/depz-camera-sdk.git?path=unity/com.depz.camera-sdk#v0.9.9
```

or add it to `Packages/manifest.json`:

```json
"com.depz.camera-sdk": "https://github.com/depz-ai/depz-camera-sdk.git?path=unity/com.depz.camera-sdk#v0.9.9"
```

The URL is pinned to the release tag (`#v0.9.9`); never point it at a branch. The public
repository carries the package as released, native libraries included: the same files as the
release's tarball. Only final releases are in that repository. A release candidate such as
`0.3.0rc2` has no `#v0.3.0rc2` there: install its tarball instead.

**From the GitHub Release (a tarball).** Every release, candidates included, attaches
`com.depz.camera-sdk-<version>.tgz` (`v0.9.9`: `com.depz.camera-sdk-0.9.9.tgz`). In Unity, open
**Window > Package Manager**, click **+**, choose **Add package from tarball...**, and pick the
file. To keep the file with the project, put it under `Packages/` and reference it in
`Packages/manifest.json`:

```json
"com.depz.camera-sdk": "file:com.depz.camera-sdk-0.9.9.tgz"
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

**Threads.** `Pipeline.Get` blocks, and your own `Stage`s and sources run on the library's
threads. Do not touch Unity objects there. Hand the data to the main thread instead. The
sample shows one way to do this without allocating per frame: three preallocated buffers, a
lock-free exchange that keeps only the newest frame, and `Texture2D.LoadRawTextureData` plus
`Apply` in `Update`.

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

## Sample: Live depth

Import it from the Package Manager (**com.depz.camera-sdk > Samples > Live depth**) and open
`LiveDepth.unity`. It lists the attached cameras and shows the first usable camera's depth,
in grey from near (white) to far (black). It uses the classical `sgbm` model, so nothing is
downloaded; the SDK turns the model's disparity into depth with the camera's calibration.

**Mono model + eye.** Tick `MonoModel` (or start the player with `-depzMono left|right`) to run
the catalog's model for one eye (`DepzInference.DefaultModel(mono: true)`: Metric3D on
`onnx-cpu`, downloaded on first use) on the eye `MonoEye` instead of `sgbm`; a mono camera (an
Odin) or a one-eye recording always gets it. The status line shows what the depth is (`PipelineInfo.DepthScaleKind`:
`metric`, `relative` or `user_scaled`). To set the scale, click points of known distance on the
picture (`ScaleDistanceMetres` each), then **Fit scale** (`DepthStage.FitDepthScale`: one point
for a metric model, two or more at different depths for a relative one); **Reset scale** gives
the model's defaults back (`DepthStage.ResetDepthScale`).

To play a recording instead, set `DepzLiveDepth.RecordingPath`, or start the player with
`-depzRecording <file.mkv>`. `MaxFrames` (or `-depzFrames <n>`) stops after `n` frames. In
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

## macOS

Unity loads `libdepz.dylib`, and the other two libraries name `@rpath/libdepz.1.dylib`.
The load order above satisfies that. macOS is a preview.
