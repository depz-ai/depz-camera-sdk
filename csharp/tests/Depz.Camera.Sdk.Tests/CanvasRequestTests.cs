// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>A program's own stage asks the pipeline for its canvas (Stage.RequestedCanvas over the
    /// vtable's requested_canvas; Python: Stage.requested_canvas, CanvasRequest): the size, one eye or a
    /// region it asks for is the canvas it gets (its StageGeometry with the eye and the layout, its
    /// images), and requests that disagree fail Start; on the sample recording.</summary>
    public class CanvasRequestTests
    {
        sealed class Asking : Stage
        {
            private readonly CanvasRequest? _want;
            private readonly string _name;
            public StageGeometry? Geometry;
            public (int W, int H)? Left, Right;
            public int Asked;
            public Asking(CanvasRequest? want, string name = "asking") { _want = want; _name = name; }
            public override string Name => _name;
            public override Streams Streams => Streams.Disparity;
            public override CanvasRequest? RequestedCanvas() { Asked++; return _want; }
            public override void Prepare(StageGeometry geometry) => Geometry = geometry;

            public override void Process(StageFrame frame)
            {
                var l = frame.Image(ImageKind.CanvasLeft);
                var r = frame.Image(ImageKind.CanvasRight);
                Left = l == null ? null : (l.Width, l.Height);
                Right = r == null ? null : (r.Width, r.Height);
                var size = l ?? r ?? throw new InvalidOperationException("no canvas");
                frame.PutImage(ImageKind.Disparity, new float[size.Width * size.Height], size.Width, size.Height);
            }
        }

        static Pipeline Pipe(params Stage[] stages) =>
            new Pipeline(new MkvSource(Repo.SampleMkv, ReplayMode.EveryFrame, pacePlayback: false), stages,
                new PipelineConfig
                {
                    Streams = Streams.Disparity,
                    Recalibration = new RecalibrationConfig { Mode = RecalibrationMode.Off, Persist = false, WebCopy = false },
                });

        static void OnePacket(Pipeline p)
        {
            p.Start();
            try { using var f = p.Get(TimeSpan.FromSeconds(30)); Assert.NotNull(f); }
            finally { p.Stop(); }
        }

        [Fact]
        public void The_canvas_a_stage_asks_for_is_the_one_it_gets()
        {
            var s = new Asking(new CanvasRequest(320, 192));
            using (var p = Pipe(s)) OnePacket(p);
            Assert.True(s.Asked >= 1);
            var g = s.Geometry ?? throw new InvalidOperationException("not prepared");
            Assert.Equal((320, 192, Eye.Left), (g.CanvasWidth, g.CanvasHeight, g.Eye));
            Assert.True(g.IsRectified);
            var l = g.Layout ?? throw new InvalidOperationException("a rectifying pipeline gives the layout");
            Assert.Equal((320, 192, Eye.Left), (l.CanvasWidth, l.CanvasHeight, l.Eye));
            Assert.InRange(l.ValidW, 1, 320);
            Assert.Null(l.Roi);
            Assert.Equal((320, 192), s.Left);
            Assert.Equal((320, 192), s.Right);
        }

        [Fact]
        public void A_stage_that_reads_the_right_eye_alone_gets_its_frame()
        {
            var want = new CanvasRequest(320, 192) { Eyes = new[] { Eye.Right } };
            Assert.Equal(Eye.Right, want.Eye);
            Assert.Equal(Eye.Left, new CanvasRequest(320, 192).Eye);
            var s = new Asking(want);
            using (var p = Pipe(s)) OnePacket(p);
            var g = s.Geometry!;
            Assert.Equal(Eye.Right, g.Eye);
            Assert.Equal(Eye.Right, g.Layout!.Eye);
            Assert.Equal((320, 192), s.Right);
            Assert.Null(s.Left);   // the left eye is not rectified for it
        }

        [Fact]
        public void A_stage_that_asks_for_a_region_gets_it()
        {
            (int, int) eye;
            using (var src = new MkvSource(Repo.SampleMkv, ReplayMode.EveryFrame, pacePlayback: false))
            using (var cal = src.BaseCalibration!) eye = (cal.ImageWidth, cal.ImageHeight);
            var plan = DepzInference.PlanRegion((0.25, 0.25, 0.5, 0.5), "sgbm", "360x640", eye);
            var (h, w) = plan.ModelInput!.Value;
            var s = new Asking(new CanvasRequest(w, h) { Region = plan.Region });
            using (var p = Pipe(s)) OnePacket(p);
            var l = s.Geometry!.Layout!;
            Assert.Equal((w, h), (l.CanvasWidth, l.CanvasHeight));
            Assert.Equal((w, h), s.Left);
            var roi = l.Roi ?? throw new InvalidOperationException("a region's layout names it");
            Assert.InRange(roi.X, 0.2, 0.3);
            Assert.InRange(roi.W, 0.45, 0.55);
        }

        [Fact]
        public void Requests_that_disagree_fail_start()
        {
            using var p = Pipe(new Asking(new CanvasRequest(320, 192), "a"), new Asking(new CanvasRequest(640, 384), "b"));
            Assert.Equal(ErrorCode.InvalidArgument, Assert.Throws<DepzException>(() => p.Start()).Code);
            // no eye at all: refused the same way
            using var q = Pipe(new Asking(new CanvasRequest(320, 192) { Eyes = Array.Empty<Eye>() }));
            Assert.Equal(ErrorCode.InvalidArgument, Assert.Throws<DepzException>(() => q.Start()).Code);
        }

        [Fact]
        public void A_stage_without_a_wish_leaves_the_canvas_to_the_pipeline()
        {
            var s = new Asking(null);
            using (var p = Pipe(s)) OnePacket(p);
            Assert.True(s.Asked >= 1);
            Assert.NotNull(s.Geometry);
            Assert.Equal(Eye.Left, s.Geometry!.Eye);
        }
    }
}
