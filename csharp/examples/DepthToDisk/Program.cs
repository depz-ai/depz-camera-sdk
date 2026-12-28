// SPDX-License-Identifier: Apache-2.0
// Depth to disk: runs the depth stage on a recording (or the first camera) and writes each
// frame's depth, metres, as a PFM image (portable float map) into a folder.
//   DepthToDisk <recording.mkv | camera> <out-dir> [model] [variant] [max-frames] [engine]
// No model (or ""): one for the source's eyes - two eyes sgbm 360x640, one eye (an Odin) the
// catalog's mono model (DefaultModel(mono: true)): a stereo model refuses one eye. Prints the
// model first.
using System;
using System.IO;
using System.Text;
using Depz.Camera.Sdk;

if (args.Length < 2)
{
    Console.Error.WriteLine("usage: DepthToDisk <recording.mkv | camera> <out-dir> [model] [variant] [max-frames] [engine]");
    return 2;
}
var outDir = Directory.CreateDirectory(args[1]).FullName;
string? Arg(int i) => args.Length > i && args[i].Length > 0 ? args[i] : null;
var model = Arg(2);
var variant = Arg(3);
var maxFrames = Arg(4) is { } m ? int.Parse(m) : int.MaxValue;
var engine = Arg(5);

try
{
    FrameSource source = args[0] == "camera"
        ? new CameraSource(DepzSdk.FindCamera())
        : new MkvSource(args[0], ReplayMode.EveryFrame, pacePlayback: false);
    // no model given: one for the source's eyes (open it to know them; the pipeline keeps it open)
    if (model is null && !source.Open().IsStereo)
    {
        var mono = DepzInference.DefaultModel(mono: true)
            ?? throw new DepzException(ErrorCode.NotFound, "no mono model in the catalog: give a model");
        model = mono.Family;
        variant ??= mono.Variant;
    }
    model ??= "sgbm";
    variant ??= "360x640";
    Console.WriteLine($"model {model} {variant} on {engine ?? "-"}");
    using var inference = DepzInference.BuildInference(model, variant, engine);
    using var stage = new DepthStage(inference);
    using var pipeline = new Pipeline(source, new Stage[] { stage },
        new PipelineConfig { Streams = Streams.Depth, MaxOutputQueue = 2, OutputDropPolicy = DropPolicy.Block });
    pipeline.Start();
    var n = 0;
    foreach (var packet in pipeline.Frames())
    {
        using (packet)
        {
            var depth = packet.Depth;
            if (depth is null)
            {
                Console.Error.WriteLine($"failed: frame {packet.FrameNumber} has no depth image");
                return 1;
            }
            WritePfm(Path.Combine(outDir, $"depth_{packet.FrameNumber:00000}.pfm"), depth);
            n++;
        }
        if (n >= maxFrames) break;
    }
    pipeline.Stop();
    Console.WriteLine($"wrote {n} depth frames to {outDir}");
    return 0;
}
catch (DepzException e)
{
    Console.Error.WriteLine($"failed: {e.Code.Value()}: {e.Message} {e.DetailsJson}");
    return 1;
}

// PFM: "Pf", width height, scale (negative: little-endian), rows bottom to top.
static void WritePfm(string path, ImageView depth)
{
    using var f = File.Create(path);
    var header = Encoding.ASCII.GetBytes($"Pf\n{depth.Width} {depth.Height}\n-1.0\n");
    f.Write(header, 0, header.Length);
    for (var y = depth.Height - 1; y >= 0; y--) f.Write(depth.Row(y));
}
