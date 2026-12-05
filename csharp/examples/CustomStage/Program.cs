// SPDX-License-Identifier: Apache-2.0
// A custom Stage on a custom FrameSource: a synthetic stereo pair whose right eye sees the
// scene moved left by 4 pixels, and a stage that finds that shift on every frame (block
// matching along a row) and adds it as the frame's disparity.
using System;
using System.Collections.Generic;
using Depz.Camera.Sdk;
using static Geometry;

var stage = new ShiftFinder();
using var pipeline = new Pipeline(new Synthetic(5), new Stage[] { stage },
    new PipelineConfig { Streams = Streams.Raw | Streams.Disparity, MaxOutputQueue = 1, OutputDropPolicy = DropPolicy.Block });
pipeline.Start();
var ok = 0;
foreach (var packet in pipeline.Frames())
    using (packet)
    {
        var found = packet.Disparity!.Row<float>(H / 2)[W / 2];
        Console.WriteLine($"frame {packet.FrameNumber}: shift {found}");
        if (found == Shift) ok++;
    }
Console.WriteLine($"stage info: {stage.InfoJson()}");
return ok == 5 ? 0 : 1;

sealed class Synthetic : CustomFrameSource
{
    private readonly int _count;
    private int _next;
    public Synthetic(int count) { _count = count; }

    protected override SourceInfo OpenSource() => new SourceInfo("synthetic", "", 2 * W, H, 30.0, IsLive: false);

    protected override SourceImage? GrabImage(TimeSpan? timeout)
    {
        if (_next >= _count) throw new DepzException(ErrorCode.EndOfStream);
        var px = new byte[H * 2 * W * 3];
        for (var y = 0; y < H; y++)
            for (var x = 0; x < W; x++)
            {
                var v = (byte)((x * 37 + y * 11 + _next * 5) * 7 & 0xFF);
                for (var c = 0; c < 3; c++)
                {
                    px[(y * 2 * W + x) * 3 + c] = v;
                    if (x - Shift >= 0) px[(y * 2 * W + W + x - Shift) * 3 + c] = v;
                }
            }
        return new SourceImage(px, 2 * W, H, _next++ * 33333L);
    }
}

sealed class ShiftFinder : Stage
{
    private int _frames;
    public override string Name => "shift_finder";
    public override Streams Streams => Streams.Disparity;

    public override void Process(StageFrame frame)
    {
        var left = frame.Image(ImageKind.Left)!;
        var right = frame.Image(ImageKind.Right)!;
        var y = left.Height / 2;
        var l = left.Row(y);
        var r = right.Row(y);
        int best = 0;
        var bestCost = long.MaxValue;
        for (var d = 0; d < 16; d++)
        {
            long cost = 0;
            for (var x = 16; x < left.Width - 16; x++) cost += Math.Abs(l[x * 3] - r[(x - d) * 3]);
            if (cost < bestCost) { bestCost = cost; best = d; }
        }
        var disp = new float[left.Width * left.Height];
        Array.Fill(disp, best);
        frame.PutImage(ImageKind.Disparity, disp, left.Width, left.Height);
        _frames++;
    }

    public override IReadOnlyDictionary<string, object?> Info() =>
        new Dictionary<string, object?> { ["name"] = Name, ["frames"] = (long)_frames };
}

static class Geometry
{
    public const int W = 64, H = 48, Shift = 4;
}
