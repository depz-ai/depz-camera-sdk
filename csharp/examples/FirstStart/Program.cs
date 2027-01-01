// SPDX-License-Identifier: Apache-2.0
// The first start with a line of the program's own: the model's download, its engine, the camera, the first picture.
//   dotnet run -- [recording.mkv] [model] [variant] [engine] [sdk]
// Without a recording (or with ""): the first camera. sdk: the SDK's own line instead of this program's (only in a
// terminal; DEPZ_PROGRESS=json for programs). Ctrl+C cancels, with sdk it ends the program: either way a download goes on
// from there the next time.
using System;
using System.Threading;
using Depz.Camera.Sdk;

static string Line(ProgressEvent e) => e.Step switch
{
    ProgressStep.Camera => $"opening the camera {e.Name}",
    ProgressStep.Download when e.Detail == ProgressDetail.Checking => $"{e.Name}: checking",
    ProgressStep.Download when e.Done is { } done && e.Total is { } total => $"{e.Name}: {done / 1e6:0.0} of {total / 1e6:0.0} MB",
    ProgressStep.Download => $"{e.Name}: connecting",
    ProgressStep.Prepare when e.Detail == ProgressDetail.Building => $"{e.Name}: building, once, {e.ElapsedS:0} s",
    ProgressStep.Prepare => $"{e.Name}: preparing the model, {e.ElapsedS:0} s",
    ProgressStep.Picture => $"waiting for the first picture, {e.ElapsedS:0} s",
    ProgressStep.Engines => $"engine files: {e.Name}",
    _ => e.Name,   // a later library's
};

string? Arg(int i) => args.Length > i && args[i].Length > 0 ? args[i] : null;
var (model, variant, engine) = (Arg(1) ?? "lite-any-stereo", Arg(2) ?? "v2-s-320x192", Arg(3));

using var cancel = new CancellationTokenSource();
try
{
    if (Arg(4) != "sdk")
    {
        Console.CancelKeyPress += (_, e) => { e.Cancel = true; cancel.Cancel(); };   // Ctrl+C: the next event (within a second) cancels the call
        DepzSdk.SetProgress(e =>
        {
            var end = e.State is ProgressState.End or ProgressState.Stopped ? "\n" : "";
            Console.Error.Write($"\r{Line(e),-70}{end}");
            return !cancel.IsCancellationRequested;   // false cancels: the call throws Aborted
        });
    }
    FrameSource source = Arg(0) is { } recording
        ? new MkvSource(recording, ReplayMode.EveryFrame, pacePlayback: false)
        : new CameraSource(DepzSdk.FindCamera());
    DepzInference.PrepareModel(model, variant, engine);   // ahead of the start: an installer, a first screen
    using var inference = DepzInference.BuildInference(model, variant, engine);
    using var stage = new DepthStage(inference);
    using var pipeline = new Pipeline(source, new Stage[] { stage });
    pipeline.Start();
    using var frame = pipeline.Get(TimeSpan.FromSeconds(60));
    Console.WriteLine($"first picture: frame {frame?.FrameNumber ?? -1}");
    return 0;
}
catch (DepzException e)
{
    Console.WriteLine($"\n{e.Code.Value()}: {e.Message}");
    return e.Code == ErrorCode.Aborted ? 130 : 1;
}
