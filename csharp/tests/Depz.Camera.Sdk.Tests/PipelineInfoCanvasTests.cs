// SPDX-License-Identifier: Apache-2.0
using System;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>PipelineInfo's input size, canvas intrinsics and fit mode, and FramePacket.RectifiedEye
    /// (Python PipelineInfo.input_size / canvas_intrinsics / canvas_fit_mode, FramePacket.rectified_eye).</summary>
    public class PipelineInfoCanvasTests
    {
        [Fact]
        public void The_info_names_the_canvas_the_packets_have()
        {
            using var model = DepzInference.BuildInference("sgbm", "360x640");
            using var p = new Pipeline(
                new MkvSource(Repo.Contracts("recording", "tiny_stereo.mkv"), ReplayMode.EveryFrame, loop: true, pacePlayback: false),
                new Stage[] { new DepthStage(model) },
                new PipelineConfig { Streams = Streams.Rectified | Streams.Disparity, OutputDropPolicy = DropPolicy.Block });
            var before = p.Info;
            Assert.Null(before.CanvasIntrinsics);                 // no frame placed yet
            Assert.Equal((360, 640), before.InputSize);           // (height, width), the reference's order
            Assert.Equal((before.InputHeight, before.InputWidth), before.InputSize);

            var cal = p.Controls(ControlScope.Calibration);
            Assert.Equal(cal.Get("canvas_fit_mode").ValueText, before.CanvasFitMode);
            Assert.NotEqual("", before.CanvasFitMode);
            cal.Set("canvas_fit_mode", "fill-with-cropping");
            Assert.Equal("fill-with-cropping", p.Info.CanvasFitMode);

            p.Start();
            using (var f = p.Get(TimeSpan.FromSeconds(30)))
            {
                Assert.NotNull(f);
                Assert.NotNull(f!.Intrinsics);
                Assert.Equal(f.Intrinsics, p.Info.CanvasIntrinsics);
                // the rectified picture depth lines up with: the left eye's here
                Assert.Equal(Eye.Left, f.Eye);
                Assert.NotNull(f.RectifiedEye);
                Assert.True(f.RectifiedEye!.Bytes.SequenceEqual(f.RectifiedLeft!.Bytes));
            }
            p.Stop();
        }
    }
}
