<!-- SPDX-License-Identifier: Apache-2.0 -->
# DEPZ camera SDK for .NET and Unity

`Depz.Camera.Sdk` is the C# binding of the DEPZ stereo camera SDK. It runs over the
native SDK's C ABI (`libdepz`, `libdepz_inference`, `libdepz_depth`). The package
carries those libraries for each platform. Cameras and the classical matcher (`sgbm`) need
nothing else; a neural model also needs an engine pack, which `DepzInference.InstallEngines`
installs (see [Engine packs](#engine-packs)).

| | |
|---|---|
| Frameworks | `netstandard2.1` (Unity 2021.3 or newer, Mono) and `net8.0` |
| Platforms | linux-x64, linux-arm64, win-x64, win-arm64 (Windows 11 on ARM64, since 0.4.0), osx-arm64 (macOS 15 Sequoia or newer, Apple Silicon; macOS: a preview) |
| Windows runtime | the engines' runtimes (ONNX Runtime) need the Microsoft Visual C++ runtime 14.40 or newer in the process. The SDK itself also loads with an older one in versions after 0.3.4 (up to 0.3.4 `depz.dll` failed to load there: LoadLibrary error 1114, ERROR_DLL_INIT_FAILED, or the process ended while loading it). A process that loads an older copy first (a JDK that bundles msvcp140 14.36, such as Oracle JDK 22) gets `unavailable` from those engines ("LoadLibraryExW failed: 1114"). With a JDK, use one that bundles 14.40 or newer (Temurin 25 does): a JDK's own runtime is loaded before the system's, so installing the redistributable does not replace its msvcp140; such a JDK's msvcp140 14.40 comes without msvcp140_1, which the onnx-cpu engine also needs and which is then loaded from the system: there `depz.dll` and openvino load, and onnx-cpu needs the VC++ Redistributable 14.40+ installed (without it the engine is refused as `unavailable`, `vc_runtime_missing` naming msvcp140_1.dll); otherwise install the current VC++ Redistributable (x64). |
| Licence | the package: the DEPZ Camera Software License Agreement (`licenses/EULA`), as the native libraries under `runtimes/` carry closed parts; `licenses/` also holds the native SDK's LICENSE, NOTICE and `third_party/`. The C# sources themselves are Apache-2.0 (the public mirror) |

## Use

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

The names follow the Python SDK's, one by one: `contracts/sdk/bindings/csharp_map.json`
in the SDK's repository maps each C# name to its Python name, or says why it has none.

- **Errors**: one exception type, `DepzException(Code, Message, Details)`. `ErrorCode`
  holds the frozen codes of `contracts/errors.json`, and the C status values are the same
  numbers.
- **Lifetimes**: every native object is a `SafeHandle` behind an `IDisposable`, and the
  handles may be disposed in any order. `FramePacket` images are `ImageView`s over the
  native frame, with no copy. A span (`Bytes`, `Row<T>(y)`, `Pixels<T>()`) is valid until
  its packet is disposed; reading it after that throws `ObjectDisposedException`.
  `ImageView.Memory` holds a native reference of its own, so it stays valid as long as
  it is reachable. The images are read only, because the library shares its frames.
- **Your own source, stage, engine and model**: subclass `CustomFrameSource`, `Stage`,
  `InferenceEngine` / `EngineSession` or `DepthInferenceBase`. A model's own settings are its
  `Controls()` and `ControlSet`, read and set with `Inference.ControlGet` / `ControlSet` or the pipeline's
  `Controls(ControlScope.Inference)`.
  - The library calls them on its own threads (the pipeline's thread), one call at a
    time per object.
  - An exception thrown in a callback becomes that call's failure: a `DepzException` keeps
    its code, message and details; any other exception gets a code by its
    type (TimeoutException: timeout, FileNotFoundException: not_found, IOException: io_error,
    ArgumentException: invalid_argument, otherwise internal). No exception crosses into native code.
  - While the library holds the object, the binding keeps it alive with a `GCHandle`.
    The library releases it with the release callback.
  - A `SourceImage`'s pixels stay pinned until the next grab.

## A camera on a robot

A camera that moves wants short exposures. The set `DepzSdk.ExposureLowBlur` lets the SDK's automatic
exposure raise the gain first and keep the exposure under one half period of the mains; `DepzSdk.ExposureLowNoise` is
the default, the cleanest picture. `DepzSdk.ExposureLowLight` is for dark
rooms and a camera that stands still: longer exposures, fewer frames per second.

```csharp
using var source = new CameraSource(DepzSdk.FindCamera());
using var robot = new Pipeline(source, config: new PipelineConfig { Streams = Streams.Raw });
robot.Start();
var camera = robot.Controls(ControlScope.Camera);
var notApplied = camera.SetMany(DepzSdk.ExposureLowBlur);
if (notApplied.Count == 0) camera.Set("exposure_max_ms", 5);   // shorter still

using var packet = robot.Get(TimeSpan.FromSeconds(5));
if (packet?.Timing is { } timing)
    Console.WriteLine($"{timing.ExposureNs / 1e6} ms, gain {timing.Gain?.ToString() ?? "not known"}");
```

The settings of the automatic (`exposure_min_ms`, `exposure_max_ms`, `gain_min`, `gain_max`,
`exposure_priority`, `exposure_lock`) and the exposure in ms (`exposure_ms`, written in manual
exposure: `auto_exposure` 1) are ordinary camera controls, listed only where the SDK runs the
exposure: today a Varius, a Minima or a Clarity on Linux. Elsewhere `SetMany` returns their names as
not applied and the camera keeps its own automatic; the code above works either way.

Units: the timing's exposure is in ns, these controls' in ms, fractions included: a limit of 0 is
none, and a limit reads as the step in force. The gain is the value of the camera's `gain`
control, not a factor, and is `null` when it is not known: the camera's own automatic runs, or the
frame lies around a change of it.

## Engine packs

A neural model (such as `DepzInference.BuildInference("lite-any-stereo", "v2-s-640x384")`) runs
on an engine whose runtime is installed once per machine: an engine pack (`cpu`: ONNX Runtime on
the CPU, and CoreML on macOS; `dml`: DirectML on Windows; `openvino`: Intel; `cuda12-bundled`:
NVIDIA, a large download under NVIDIA's licence; the full list: `contracts/models/engines.json`).
A program installs them itself:

```csharp
DepzInference.InstallEngines(new[] { "cpu" },
    p => { Console.WriteLine($"{p.Name} {p.Done}/{p.Total}"); return true; });

DepzInference.InstallEngines(new[] { "cuda12-bundled" }, null,
    new EngineInstallOptions { AcceptLicenses = new[] { "nvidia" } });
```

- It downloads each pinned file (resuming an interrupted download), checks its sha256 and size
  and unpacks it into the shared engines folder, under that folder's lock: another process
  installing into the same folder is waited for, never an error, and `progress` is told
  (`ProgressDetail.WaitingForOther`) and can cancel meanwhile. A pack already installed is not downloaded
  again. A model on the pack's engine can be built right after, in the same process.
- `progress` is called with a `ProgressEvent`: the step, which of how many files, the bytes, the
  speed, the time left, what is waited for; at least once a second, on the calling thread; returning
  `false` cancels the install (`ErrorCode.Aborted`; the partial download is kept and the next
  call resumes it). An exception thrown in it is rethrown by `InstallEngines`.
- `EngineInstallOptions`: `EnginesDir` (another folder; the library then finds the packs only
  through `DepzInference.AddEngineSearchPath`), `IndexMirror` (a URL or folder serving the pinned
  files by name), `AcceptLicenses`.
- Errors are `DepzException`s: `InvalidArgument` (no pack, or a licence not accepted: details
  `licence`), `NotFound` (no pack of that name: details `packs`), `UnsupportedPlatform`,
  `DownloadFailed`, `IoError`.
- Without network: `depz engines pack` (the `depz` command of the native SDK archive) writes the
  packs' files into an archive on a machine that has network, and
  `DepzInference.InstallEnginesFrom(archive)` installs from it.

Without its pack, creating a model on that engine fails with `ErrorCode.Unavailable`, and the
message names the call to make, such as
`engine pack not installed: DepzInference.InstallEngines(new[] { "cpu" })`.

### The command `depz-camera`

The package has it in its `tools` folder, for the computer a program is developed or installed on:

```bash
sh ~/.nuget/packages/depz.camera.sdk/<version>/tools/depz-camera.sh check                  # Linux, macOS
%USERPROFILE%\.nuget\packages\depz.camera.sdk\<version>\tools\depz-camera.cmd check      # Windows
```

`check` says what is installed for the SDK on this computer, what is missing, and the one command that repairs it. It
installs and downloads nothing, opens no camera's stream and never offers a firmware. `prepare` does the work of a model's first
start ahead: the engine pack when it is missing, the model's files, and the model's preparation on its engine (minutes with
TensorRT); without a name it takes the model recommended for this computer. An engine part under another company's licence is never
accepted by itself: the command stops, names the licence and prints the command that accepts it. Both take `--json` for a
program and end with the installer's exit codes (`depz-camera --help`).

The packs go to the shared engines folder, where the library finds them:

- Windows: `%LOCALAPPDATA%\depz\engines`
- Linux: `$XDG_DATA_HOME/depz/engines` when that is set, else `~/.local/share/depz/engines`
- macOS: `~/Library/Application Support/depz/engines`

The native SDK archive's `depz engines install <pack>` installs the same packs into the same
folder.

## SLAM

Where the camera is, the path it took and a map of the place: the optional package `Depz.Camera.Sdk.Slam`
(`dotnet add package Depz.Camera.Sdk.Slam`), of the same version as this one. A `SlamSession` runs beside a `Pipeline`
on the same source or alone, live or on a recording; its README has the examples. This package does not need it.

## Logs

The SDK is silent unless you give it a handler. It hands its records to `Settings.Log`
at or above `Settings.LogLevel` (default `Warning`):

```csharp
DepzSdk.Configure(new Settings
{
    LogLevel = LogLevel.Info,
    Log = (level, logger, message) => Console.Error.WriteLine($"{level} {logger}: {message}"),
});
```

`logger` is the reference SDK's module path (`depz_camera_sdk.pipeline.pipeline`, ...;
`contracts/sdk/log_events.json`), so the records can be filed with the Python SDK's records.
The handler is called from any of the SDK's threads, also while a context is released. It
must be thread-safe and must not call into the SDK. An exception it throws is dropped.

## Unity, IL2CPP and AOT

- **Unity**: use the Unity package `com.depz.camera-sdk` (`packages/depz-camera-sdk-unity/` in
  the SDK's repository; the `.tgz` on each GitHub Release, installed with Package Manager > Add
  package from tarball). It carries this package's `netstandard2.1` assembly and native libraries
  byte for byte, with the import settings, the library load order, the engine plugins' place in a
  player and a `link.xml` done for you; see its README. Copying the files into `Assets/Plugins/`
  by hand is not supported (Unity probes `lib<name>.so`, the libraries name each other by their
  versioned names, and a player build flattens `depz-engines/`).
- **IL2CPP**: every callback the native code calls is a static method marked with
  `[AOT.MonoPInvokeCallback]`, as IL2CPP requires. The binding defines the attribute
  itself (IL2CPP recognises it by its full name). Its delegates are static fields made
  once, so no delegate is collected while native code holds its pointer. The object
  behind a callback travels as a `GCHandle` in the C `user` pointer. Nothing generic is
  marshalled: every struct is blittable, and the `DllImport`s take pointers, `SafeHandle`s
  and numbers only.
- The callbacks of a running pipeline come from native threads. IL2CPP and Mono attach
  those threads to the runtime on their first call. Do not touch Unity objects from a
  `Stage` or a `CustomFrameSource`: hand the data to the main thread instead (a
  `ConcurrentQueue`, read in `Update`).
- Stripping: the binding needs no reflection. With managed stripping set to High, keep
  `Depz.Camera.Sdk` (`link.xml`: `<assembly fullname="Depz.Camera.Sdk" preserve="all"/>`; the
  Unity package hands the linker this itself): the native code reaches the callbacks only
  through function pointers.
- **NativeAOT** (`net8.0`): the assembly is marked trimmable and AOT-compatible. It uses
  `DllImport` with blittable signatures and a resolver set up by a module initializer.

## Build and test (repository)

```bash
python packages/depz-camera-sdk-csharp/tools/gen_bindings.py      # the P/Invoke layer and ErrorCode
packages/depz-camera-sdk-csharp/tools/run_tests.sh                # .NET SDK, native build, probe, examples, tests
python packages/depz-camera-sdk-csharp/tools/pack_nupkg.py --archives <dir> --version 0.3.0rc1   # -> 0.3.0-rc.1
```

- **Generated, never edited**: `Native/NativeMethods.g.cs` (every constant, struct,
  callback and function of `contracts/sdk/include/depz/*.h`), `ErrorCode.g.cs`
  (`contracts/errors.json`) and the tests' `AbiProbe.g.c`. `make check-generated` runs
  the generator's `--check`.
- **What the tests check**:
  - every struct's size and field offsets against the C compiler's;
  - the codes against the contract, and errors both ways across the ABI;
  - recordings and the pipeline: a port of the client Python binding's tests;
  - the four extension points, with forced garbage collections during their calls;
  - the golden vectors' classical cases, by the contract's tolerance metric;
  - the public surface map;
  - the four examples (`examples/`: ListCameras, DepthToDisk, CustomStage, FirstStart), built
    and run.
