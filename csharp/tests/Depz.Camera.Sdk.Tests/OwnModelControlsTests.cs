// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.Linq;
using System.Threading;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>The controls of a program's own model: read and set through the inference and through
    /// a pipeline's inference scope, and its depth scale fitted.</summary>
    public class OwnModelControlsTests
    {
        public OwnModelControlsTests()
        {
            DepzSdk.Configure(new Settings { CorrectionStore = false, CalibrationWeb = false, Recalibration = RecalibrationMode.Off });
        }

        sealed class Tunable : DepthInferenceBase
        {
            public double Gain = 2, Scale = 1, Offset;
            public string Mode = "fast";
            public bool Hold;
            public readonly ManualResetEventSlim Entered = new ManualResetEventSlim(false), Gate = new ManualResetEventSlim(false);
            public readonly List<double> GainOfRuns = new List<double>();
            public override string Slug => "csharp-tunable";
            public override bool Mono => true;
            public override bool OutputsDepth => true;
            public override (int Width, int Height)? InputSize => (64, 36);
            public override IReadOnlyList<Control> Controls() => new[]
            {
                new Control { Name = "gain", Label = "gain", Min = 0, Max = 10, Step = 0.5, Value = Gain, Default = 2 },
                new Control { Name = "mode", Label = "mode", Type = ControlType.Enum, IsText = true, ValueText = Mode, DefaultText = "fast",
                    EnumValues = new[] { new EnumMember(0, "fast", "Fast"), new EnumMember(0, "fine", "Fine") } },
                new Control { Name = "depth_scale", Label = "scale", Min = 0.001, Max = 1000, Value = Scale, Default = 1 },
                new Control { Name = "depth_offset", Label = "offset", Min = -1000, Max = 1000, Value = Offset, Default = 0 },
            };
            public override void ControlSet(string name, double value)
            {
                if (name == "gain" && value == 5) throw new DepzException(ErrorCode.InvalidArgument, "no gain of 5");
                if (name == "gain") Gain = value;
                else if (name == "depth_scale") Scale = value;
                else Offset = value;
            }
            public override void ControlSet(string name, string value) => Mode = value;
            public override void Infer(ImageView left, ImageView? right, Span<float> output, int outputStride)
            {
                lock (GainOfRuns) GainOfRuns.Add(Gain);
                Entered.Set();
                if (Hold) Gate.Wait(TimeSpan.FromSeconds(30));
                for (var y = 0; y < left.Height; y++) output.Slice(y * outputStride, left.Width).Fill((float)(2 * Scale + Offset));
            }
        }

        static Pipeline On(DepthStage stage) => new Pipeline(
            new MkvSource(Repo.Contracts("recording", "tiny_mono.mkv"), ReplayMode.EveryFrame, loop: true, pacePlayback: false),
            new Stage[] { stage },
            new PipelineConfig { Streams = Streams.Depth, MaxOutputQueue = 1, OutputDropPolicy = DropPolicy.DropOldest, NoFramesAfterS = null });

        [Fact]
        public void The_controls_are_read_and_set_through_the_inference_and_the_pipeline()
        {
            var own = new Tunable();
            using var inf = own.Build();
            Assert.Equal(2, inf.ControlGet("gain").Value);
            inf.ControlSet("gain", 3.3);   // snapped to the step
            Assert.Equal(3.5, own.Gain);
            inf.ControlSet("gain", 99);    // clamped
            Assert.Equal(10, inf.ControlGet("gain").Value);
            Assert.Equal(ErrorCode.InvalidArgument, Assert.Throws<DepzException>(() => inf.ControlSet("gain", 5)).Code);
            Assert.Equal(10, inf.ControlGet("gain").Value);
            inf.ControlSet("mode", "fine");
            Assert.Equal("fine", inf.ControlGet("mode").ValueText);
            Assert.Equal(ErrorCode.NotFound, Assert.Throws<DepzException>(() => inf.ControlGet("nothing")).Code);
            Assert.Equal(ErrorCode.NotFound, Assert.Throws<DepzException>(() => inf.ControlSet("nothing", 1)).Code);

            using var stage = new DepthStage(inf);
            using var pipe = On(stage);
            var scope = pipe.Controls(ControlScope.Inference);
            var all = scope.List();
            Assert.Equal(new[] { "gain", "mode", "depth_scale", "depth_offset" }, all.Select(c => c.Name));
            Assert.Equal(new[] { "fast", "fine" }, all[1].EnumValues.Select(m => m.ValueText));
            scope.Set("gain", 4.0);
            Assert.Equal(4, own.Gain);
            Assert.Empty(scope.Reset());
            Assert.Equal((2.0, "fast"), (own.Gain, own.Mode));
        }

        [Fact]
        public void The_depth_scale_of_an_own_model_is_fitted_and_reset()
        {
            var own = new Tunable();
            using var inf = own.Build();
            using var stage = new DepthStage(inf);
            using var pipe = On(stage);
            pipe.Start();
            using (var p = pipe.Get(TimeSpan.FromSeconds(30))) Assert.NotNull(p);
            stage.FitDepthScale(new[] { (32.0, 18.0, 4.0) });   // it gives 2 m there
            Assert.Equal(2, own.Scale, 3);
            Assert.Equal(2, inf.ControlGet("depth_scale").Value, 3);
            Assert.Equal("user_scaled", pipe.Info.DepthScaleKind);
            stage.ResetDepthScale();
            Assert.Equal(1, own.Scale, 6);
            Assert.Equal("metric", pipe.Info.DepthScaleKind);
            pipe.Stop();
        }

        [Fact]
        public void During_a_run_a_control_is_read_at_once_and_set_after_it()
        {
            var own = new Tunable { Hold = true };
            using var inf = own.Build();
            using var stage = new DepthStage(inf);
            using var pipe = On(stage);
            pipe.Start();
            Assert.True(own.Entered.Wait(TimeSpan.FromSeconds(30)));
            var clock = System.Diagnostics.Stopwatch.StartNew();
            Assert.Equal(2, inf.ControlGet("gain").Value);
            Assert.True(clock.Elapsed < TimeSpan.FromSeconds(2), $"{clock.Elapsed}");
            Exception? error = null;
            var set = new Thread(() => { try { inf.ControlSet("gain", 7); } catch (Exception e) { error = e; } });
            set.Start();
            Assert.False(set.Join(300));   // it waits for the run
            Assert.Equal(2, own.Gain);
            own.Hold = false;
            own.Gate.Set();
            Assert.True(set.Join(TimeSpan.FromSeconds(20)));
            Assert.Null(error);
            Assert.Equal(7, own.Gain);
            pipe.Stop();
            lock (own.GainOfRuns) Assert.Equal(2, own.GainOfRuns[0]);
        }
    }
}
