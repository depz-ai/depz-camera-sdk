// SPDX-License-Identifier: Apache-2.0
using System;
using System.Linq;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>A calibration's canvas through the C# binding (Python: the canvas of a pipeline,
    /// CanvasLayout, disparity_to_depth, depth_to_point_cloud, range_factor_m), on the sample
    /// recording's calibration (as the Swift binding's CanvasTests).</summary>
    public class CanvasTests
    {
        static ErrorCode? CodeOf(Action call)
        {
            try { call(); return null; }
            catch (DepzException e) { return e.Code; }
        }

        [Fact]
        public void The_sample_calibration_on_a_canvas()
        {
            using var src = new MkvSource(Repo.SampleMkv, ReplayMode.EveryFrame, pacePlayback: false);
            using var cal = src.BaseCalibration ?? throw new InvalidOperationException("the sample recording has a calibration");
            Assert.Equal(ErrorCode.InvalidState, CodeOf(() => cal.CanvasLayout()));
            var (w, h) = (cal.ImageWidth, cal.ImageHeight);
            using var c = cal.WithCanvas(640, 384);
            var l = c.CanvasLayout();
            Assert.Equal((640, 384, Eye.Left), (l.CanvasWidth, l.CanvasHeight, l.Eye));
            Assert.InRange(l.ValidW, 1, 640);
            Assert.InRange(l.ValidH, 1, 384);
            Assert.True(l.Scale > 0);
            Assert.Null(l.Roi);
            var map = c.CanvasMap();
            Assert.Equal((2 * 640 * 384, 640 * 384), (map.Xy.Length, map.Index.Length));
            var raw = Enumerable.Repeat((byte)128, 3 * w * h).ToArray();
            var canvas = c.Rectify(raw, w, h);
            Assert.Equal(3 * 640 * 384, canvas.Length);
            // inside the valid region a grey eye stays grey
            var mid = 3 * ((l.PadY + l.ValidH / 2) * 640 + l.PadX + l.ValidW / 2);
            Assert.Equal(128, canvas[mid]);
            Assert.Equal(ErrorCode.InvalidArgument, CodeOf(() => c.Rectify(new byte[] { 1, 2, 3 }, w, h)));

            // z = f * B / d on a pinhole canvas
            var disparity = Enumerable.Repeat(20f, 640 * 384).ToArray();
            var depth = c.DisparityToDepth(disparity, 640, 384);
            Assert.All(depth, z => Assert.True(z > 0));
            Assert.False(l.IsView);   // the sample is an OpenCV pair: a pinhole canvas
            var p = c.CanvasProjection();
            Assert.Equal(12, p.Length);
            var pr = c.CanvasProjection(Eye.Right);
            var want = (float)(p[0] * (-pr[3] / pr[0]) / 20);
            Assert.True(Math.Abs(depth[0] - want) <= want * 1e-5, $"{depth[0]} {want}");
            var cloud = c.DepthToPointCloud(depth, 640, 384);
            Assert.Equal(3 * 640 * 384, cloud.Length);
            Assert.All(c.DisparityToDepth(new float[640 * 384], 640, 384), z => Assert.Equal(0f, z));
            Assert.Equal(ErrorCode.InvalidArgument, CodeOf(() => c.DisparityToDepth(new float[3], 640, 384)));
            Assert.Equal(ErrorCode.InvalidArgument, CodeOf(() => cal.WithCanvas(0, 384)));

            // a region of the frame
            using var r = cal.WithCanvas(320, 192, roi: new InferenceRoi(0.25, 0.25, 0.5, 0.5) { FrameWidth = 640 });
            var rl = r.CanvasLayout();
            Assert.True(rl.FrameW > 0);
            Assert.NotNull(rl.Roi);
        }

        [Fact]
        public void The_range_factor_is_focal_times_baseline_over_the_width()
        {
            using var src = new MkvSource(Repo.SampleMkv, ReplayMode.EveryFrame, pacePlayback: false);
            using var cal = src.BaseCalibration!;
            var f = cal.RangeFactorM();
            Assert.NotNull(f);
            Assert.Equal(cal.FocalNativePx * cal.BaselineM / cal.ImageWidth, f!.Value, 9);
            // another rectify_alpha: the factor of that rectification
            using var a1 = cal.WithControl("rectify_alpha", 1.0);
            Assert.Equal(a1.RangeFactorM(), cal.RangeFactorM(1.0));
        }

        [Fact]
        public void A_pipeline_turns_its_disparity_into_the_depth_it_delivers()
        {
            using var model = DepzInference.BuildInference("sgbm", "360x640");
            using var pipe = new Pipeline(new MkvSource(Repo.SampleMkv, ReplayMode.EveryFrame, pacePlayback: false),
                new Stage[] { new DepthStage(model) },
                new PipelineConfig
                {
                    Streams = Streams.Disparity | Streams.Depth, OutputDropPolicy = DropPolicy.Block, NoFramesAfterS = null,
                    Recalibration = new RecalibrationConfig { Mode = RecalibrationMode.Off, Persist = false, WebCopy = false },
                });
            pipe.Start();
            using (var f = pipe.Get(TimeSpan.FromSeconds(30)))
            {
                Assert.NotNull(f);
                var d = f!.Disparity!;
                var want = f.Depth!.Bytes.ToArray();
                var got = new float[d.Width * d.Height];
                pipe.DisparityToDepth(d, got);
                Assert.Equal(want, System.Runtime.InteropServices.MemoryMarshal.AsBytes(got.AsSpan()).ToArray());
            }
            pipe.Stop();
        }
    }
}
