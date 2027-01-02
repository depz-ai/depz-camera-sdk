<!-- SPDX-License-Identifier: Apache-2.0 -->
# C# / Unity SDK: the first start

The first start with a model takes longer than every later one: the model is downloaded, its engine is made, the
camera opens. With TensorRT the engine is built once per model, size and GPU, which takes minutes. Nothing of it
is silent.

## In a terminal

Nothing to do: the SDK shows one line by itself when a step takes longer than a second.

```
depz: downloading the model: 12 of 40 MB, 8.1 MB/s, 0:04 left
```

It is shown only where standard error is a terminal, so a service or a pipe gets nothing. `DEPZ_PROGRESS`, or
`Settings.Progress`, changes it:

| Value | Shown |
|---|---|
| `auto` | the line, in a terminal |
| `off` | nothing |
| `plain` | lines of their own, one every 10 seconds, also into a file |
| `json` | one JSON document a line, for a program that watches this one |

In Unity the SDK shows nothing by itself.

## Your own display

`DepzSdk.SetProgress` gives the SDK one function for the whole program. It gets a `ProgressEvent`: the step, which of
how many files, the bytes, the speed, the time left, and how long the step has run. It is called on the thread of the
call it is about, at least once a second. A number that is not known is `null`.

```csharp
using var cancel = new CancellationTokenSource();
Console.CancelKeyPress += (_, e) => { e.Cancel = true; cancel.Cancel(); };   // Ctrl+C

DepzSdk.SetProgress(e =>
{
    var size = e.Done is { } done && e.Total is { } total ? $"{done / 1e6:0.0} of {total / 1e6:0.0} MB" : "";
    Console.Error.Write($"\r{e.Step} {e.Name} {size} {e.ElapsedS:0} s   ");
    return !cancel.IsCancellationRequested;   // false cancels: the call throws Aborted
});

DepzInference.PrepareModel("lite-any-stereo", "v2-s-320x192");   // ahead of the start: an installer, a first screen
using var inference = DepzInference.BuildInference("lite-any-stereo", "v2-s-320x192");
using var stage = new DepthStage(inference);
using var pipeline = new Pipeline(new CameraSource(DepzSdk.FindCamera()), new Stage[] { stage });
pipeline.Start();
using var frame = pipeline.Get(TimeSpan.FromSeconds(60));
```

The whole program is `examples/FirstStart`.

`DownloadModel`, `BuildInference`, `PrepareModel`, `InstallEngines` and `Pipeline.Start` also take a `progress`
function for one call; it is then told instead. The wait for the first picture is told to `SetProgress`'s function only.
`SetProgress(null)` puts the default back: the terminal's line. To show nothing, set `DEPZ_PROGRESS=off` or
`Settings.Progress = ProgressMode.Off`.

## Preparing ahead

`DepzInference.PrepareModel` downloads the model, makes its engine once and releases it. Call it from an installer or a
program's first screen, and the next start takes its short way. It installs no engine pack: when one is missing, its
error names `InstallEngines`.

## What is missing on this computer

`DepzInference.Check()` looks at the engines, the cameras and their permissions, the model folder and the disk, and names
the one command that repairs each. It writes nothing and opens no camera's stream.

```csharp
foreach (var c in DepzInference.Check().Checks)
    if (c.Fix.Length > 0) Console.WriteLine($"{c.Message} {c.Fix}");
```

## Cancelling

Return `false` and the call throws `DepzException` with `ErrorCode.Aborted`. What was downloaded stays and is gone on
from the next time; nothing half made is ever used. Ctrl+C without the handler above ends the program at once, which is safe too.

## In a program with a window

These calls block: run them on another thread. `DepzProgress.On` brings the events to the window's thread:

```csharp
using var cancel = new CancellationTokenSource();   // a Cancel button calls cancel.Cancel()
var window = SynchronizationContext.Current!;       // on the window's thread
var progress = DepzProgress.On(window, e => Console.WriteLine($"{e.Step}: {e.Done} of {e.Total}"), cancel.Token);
Task.Run(() => DepzInference.PrepareModel("lite-any-stereo", "v2-s-320x192", progress: progress)).Wait();
```

(In a window's handler: `await Task.Run(...)`, and set a label instead of writing a line.)

## In Unity

`DepzUnityProgress.OnMainThread` of the Unity package does the same with Unity's main thread, where a script may touch
the scene; the package's sample **Live depth** starts this way.

<!-- doc-check: skip — Unity's own types -->
```csharp
using Depz.Camera.Sdk.Unity;

var progress = DepzUnityProgress.OnMainThread(e => label.text = $"{e.Step} {e.Name}", cancel.Token);
await Task.Run(() => DepzInference.PrepareModel("lite-any-stereo", "v2-s-320x192", progress: progress));
```
