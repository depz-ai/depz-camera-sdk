<!-- SPDX-License-Identifier: Apache-2.0 -->
# C# / Unity SDK: guide

## A first program

```csharp
using Depz.Camera.Sdk;

foreach (var c in DepzSdk.ScanCameras())
    Console.WriteLine($"{c.Serial} {c.Name}: {c.State}");

using var model = DepzInference.BuildInference("sgbm", "360x640");
using var stage = new DepthStage(model);
using var pipeline = new Pipeline(new CameraSource(DepzSdk.FindCamera()),
    new Stage[] { stage }, new PipelineConfig { Streams = Streams.Depth });
pipeline.Start();
using var frame = pipeline.Get(TimeSpan.FromSeconds(5));
ReadOnlySpan<float> row = frame!.Depth!.Row<float>(180);   // metres, zero copy
```

`sgbm` is the classical matcher: no download, no engine. A neural model, such as
`DepzInference.BuildInference("lite-any-stereo", "v2-s-640x384")`, is downloaded on first use
and runs on an engine whose runtime, an engine pack, is installed once per machine:
`DepzInference.InstallEngines(new[] { "cpu" })` for ONNX Runtime on the CPU (`"dml"` for DirectML on
Windows, `"openvino"` for Intel; the README's "Engine packs" says more). Without its pack, building
the model fails with `ErrorCode.Unavailable` and a message that names that call.

The package's examples (`examples/` in the SDK's sources): `ListCameras`, `DepthToDisk`,
`CustomStage`.

## The first start

A model is downloaded and its engine made the first time it is used; in a terminal the SDK shows a line meanwhile.
Your own display, preparing ahead, cancelling, and a window's thread: [the first start](first-start.md).

## Errors

One exception type, `DepzException(Code, Message, Details)`. `ErrorCode` holds the frozen codes
of the SDK (the C status values are the same numbers).

## Lifetimes

- Every native object is a `SafeHandle` behind an `IDisposable`; the handles may be disposed in
  any order.
- `FramePacket` images are `ImageView`s over the native frame, with no copy. A span (`Bytes`,
  `Row<T>(y)`, `Pixels<T>()`) is valid until its packet is disposed; reading it after that
  throws `ObjectDisposedException`. `ImageView.Memory` holds a native reference of its own, so
  it stays valid as long as it is reachable. The images are read only: the library shares its
  frames.

## Your own source, stage, engine and model

Subclass `CustomFrameSource`, `Stage`, `InferenceEngine` / `EngineSession` or
`DepthInferenceBase`.

- The library calls them on its own threads (the pipeline's thread), one call at a time per
  object.
- An exception thrown in a callback becomes that call's failure: a `DepzException` keeps its
  code, message and details; any other exception gets a code by its type (TimeoutException:
  timeout, FileNotFoundException: not_found, IOException: io_error, ArgumentException:
  invalid_argument, otherwise internal). No exception crosses into native code.
- While the library holds the object, the binding keeps it alive with a `GCHandle`.
- A `SourceImage`'s pixels stay pinned until the next grab.

## Logs

The SDK is silent unless you give it a handler. It hands its records to `Settings.Log` at or
above `Settings.LogLevel` (default `Warning`):

```csharp
DepzSdk.Configure(new Settings
{
    LogLevel = LogLevel.Info,
    Log = (level, logger, message) => Console.Error.WriteLine($"{level} {logger}: {message}"),
});
```

`logger` is the Python SDK's module path (`depz_camera_sdk.pipeline.pipeline`, ...), so the
records can be filed with the Python SDK's. The handler is called from any of the SDK's
threads, also while a context is released: it must be thread-safe and must not call into the
SDK. An exception it throws is dropped.

Where an engine runs: after each compile the OpenVINO engine logs, at `LogLevel.Debug` on the
logger `depz_camera_sdk_inference.engines.openvino`, the devices OpenVINO compiled the model for
(`OpenVINO compiled model.onnx for GPU: EXECUTION_DEVICES GPU.0`). Set `LogLevel = LogLevel.Debug`
to see it; an engine never falls back to another device.

## Unity

Install the package `com.depz.camera-sdk` (Unity 2021.3 or newer; Mono and IL2CPP; the Editor
and players on Windows x64, Linux x64 and macOS 15 or newer on Apple Silicon; not yet Android,
iOS, WebGL, Intel Macs, or Windows and Linux on ARM):

- **By git URL** (final releases): Window > Package Manager > + > Add package from git URL:
  `https://github.com/depz-ai/depz-camera-sdk.git?path=unity/com.depz.camera-sdk#v<version>`.
  Pin the release tag; never point it at a branch.
- **From the GitHub Release**: Add package from tarball, with
  `com.depz.camera-sdk-<version>.tgz` (release candidates are only there).

The API is this one, the same assembly as the NuGet package's `netstandard2.1` build. Copying
the files into `Assets/Plugins/` by hand is not supported. The package does what Unity needs:

- it carries the libraries under the names Unity probes (`libdepz.so`, `libdepz.dylib`) and
  loads the three in their order before the first scene;
- a build step copies the engine plugins (`depz-engines/`) beside the player's `depz_inference`;
- it hands the linker a `link.xml` that keeps `Depz.Camera.Sdk` whole under any stripping level.

**Threads.** `Pipeline.Get` blocks, and your own `Stage`s and sources run on the library's
threads: do not touch Unity objects there, hand the data to the main thread (a
`ConcurrentQueue` read in `Update`). The package's sample **Live depth** (Package Manager >
com.depz.camera-sdk > Samples) shows the first usable camera's depth with the `sgbm` model,
without allocating per frame, and the first start's progress
(`DepzUnityProgress.OnMainThread`: events on Unity's main thread); `-depzRecording <file.mkv>` plays a recording instead.

macOS is a preview.

## IL2CPP and NativeAOT

- Every callback the native code calls is a static method marked
  `[AOT.MonoPInvokeCallback]`; its delegates are static fields made once, so none is collected
  while native code holds its pointer. Nothing generic is marshalled: every struct is
  blittable, and the `DllImport`s take pointers, `SafeHandle`s and numbers only.
- Stripping: the binding needs no reflection. Outside Unity, with managed stripping set to
  High, keep the assembly: `<assembly fullname="Depz.Camera.Sdk" preserve="all"/>` in
  `link.xml`.
- `net8.0`: the assembly is marked trimmable and AOT-compatible; it uses `DllImport` with
  blittable signatures and a resolver set up by a module initializer.
