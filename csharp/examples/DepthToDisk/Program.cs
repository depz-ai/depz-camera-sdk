// SPDX-License-Identifier: Apache-2.0
// Depth to disk: runs the depth stage on a recording (or the first camera) and writes each
// frame's depth, metres, as a PFM image (portable float map) into a folder.
//   DepthToDisk <recording.mkv | camera> <out-dir> [model] [variant] [max-frames]
using System;
using System.IO;
using System.Text;
using Depz.Camera.Sdk;

if (args.Length < 2)
{
    Console.Error.WriteLine("usage: DepthToDisk <recording.mkv | camera> <out-dir> [model=sgbm] [variant=360x640] [max-frames]");
    return 2;
}
var outDir = Directory.CreateDirectory(args[1]).FullName;
var model = args.Length > 2 ? args[2] : "sgbm";
var variant = args.Length > 3 ? args[3] : "360x640";
var maxFrames = args.Length > 4 ? int.Parse(args[4]) : int.MaxValue;

try
{
    FrameSource source = args[0] == "camera"
        ? new CameraSource(DepzSdk.FindCamera())
        : new MkvSource(args[0], ReplayMode.EveryFrame, pacePlayback: false);
    using var inference = DepzInference.BuildInference(model, variant);
    using var pipeline = new Pipeline(source, new Stage[] { new DepthStage(inference) },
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
