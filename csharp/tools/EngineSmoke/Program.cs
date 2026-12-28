// SPDX-License-Identifier: Apache-2.0
// Engine smoke through the C# binding: loads a catalog model on one engine, runs the depth
// stage on a looped recording for a while and prints what the SDK reports (the engine entry,
// the inference's info), the process id (for an outside observation of placement: nvidia-smi,
// powermetrics, rknpu load, /proc/<pid>/maps) and the frame rate. A development tool of the
// port matrix's engine smoke, not an example.
//   EngineSmoke <recording.mkv> <engine> [model] [variant] [seconds=20]
// model/variant omitted: the host's default model for that engine (DepzInference.DefaultModel).
using System;
using System.Diagnostics;
using System.Linq;
using Depz.Camera.Sdk;

if (args.Length < 2)
{
    Console.Error.WriteLine("usage: EngineSmoke <recording.mkv> <engine> [model] [variant] [seconds=20]");
    return 2;
}
var engine = args[1];
var seconds = args.Length > 4 ? double.Parse(args[4], System.Globalization.CultureInfo.InvariantCulture) : 20.0;
try
{
    // a smoke of the sample clip: no calibration web, no correction store, no recalibration
    DepzSdk.Configure(DepzSdk.CurrentSettings with { CalibrationWeb = false, CalibrationCache = false, CorrectionLocalCopy = false, CorrectionStore = false, Recalibration = RecalibrationMode.Off });
    Console.WriteLine($"SMOKE pid={Environment.ProcessId} engine_requested={engine} os={System.Runtime.InteropServices.RuntimeInformation.OSDescription} arch={System.Runtime.InteropServices.RuntimeInformation.ProcessArchitecture}");
    var kind = DepzInference.ParseEngineSlug(engine).Kind;
    foreach (var e in DepzInference.DescribeEngines().Where(e => e.Slug == engine || (e.Kind == kind && e.Slug == kind)))
        Console.WriteLine($"SMOKE engine_entry slug={e.Slug} kind={e.Kind} device={e.Device} available={e.Available} installed={e.Installed} usable={e.Usable} runtime={e.RuntimeVersion} reason=\"{e.UnavailableReason}\"");
    string model, variant;
    if (args.Length > 3 && args[2] != "" && args[3] != "") { model = args[2]; variant = args[3]; }
    else
    {
        var d = DepzInference.DefaultModel(engine) ?? throw new DepzException(ErrorCode.NotFound, $"no default model for {engine} on this host");
        (model, variant) = (d.Family, d.Variant);
    }
    var t0 = Stopwatch.StartNew();
    using var inference = DepzInference.BuildInference(model, variant, engine);
    var info = inference.Info;
    Console.WriteLine($"SMOKE built in {t0.Elapsed.TotalSeconds:F1}s info model={info.Model} variant={info.Variant} engine={info.Engine} input={info.InputWidth}x{info.InputHeight} label=\"{info.Label}\"");
    // a slug that names a device ("onnx-cuda", "openvino-GPU.0") must be the very engine;
    // a bare kind ("mnn") only that kind
    var placed = engine.Contains('-') ? info.Engine == engine : info.Engine.StartsWith(kind, StringComparison.Ordinal);
    if (!placed)
    {
        Console.Error.WriteLine($"SMOKE FAIL: requested {engine}, the inference reports {info.Engine}");
        return 1;
    }
    using var source = new MkvSource(args[0], ReplayMode.EveryFrame, loop: true, pacePlayback: false);
    // The stage is disposed too (before the inference, after the pipeline): a stage left to the
    // process exit keeps the model's run threads alive into it - on the Rockchip NPU the exit
    // then hangs NPU jobs (dmesg job timeout, iommu page fault) and crashes (SIGSEGV).
    using var stage = new DepthStage(inference);
    using var pipeline = new Pipeline(source, new Stage[] { stage },
        new PipelineConfig { Streams = Streams.Depth, MaxOutputQueue = 2, OutputDropPolicy = DropPolicy.Block });
    pipeline.Start();
    var run = Stopwatch.StartNew();
    var n = 0;
    foreach (var packet in pipeline.Frames())
    {
        using (packet)
        {
            if (packet.Depth is null) { Console.Error.WriteLine($"SMOKE FAIL: frame {packet.FrameNumber} has no depth"); return 1; }
            n++;
        }
        if (run.Elapsed.TotalSeconds >= seconds) break;
    }
    pipeline.Stop();
    Console.WriteLine($"SMOKE PASS engine={info.Engine} frames={n} seconds={run.Elapsed.TotalSeconds:F1} fps={n / run.Elapsed.TotalSeconds:F1}");
    return 0;
}
catch (DepzException e)
{
    Console.Error.WriteLine($"SMOKE DepzException {e.Code.Value()}: {e.Message} {e.DetailsJson}");
    return 3;
}
