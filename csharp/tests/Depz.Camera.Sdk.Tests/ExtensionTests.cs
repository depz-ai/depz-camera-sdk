// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Threading;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>The extension points through the C ABI's callbacks: an own source, stage,
    /// engine and depth model (the native examples' cases, in C#), with the GC forced in
    /// the middle of a run (the callbacks' delegates and the objects behind the user
    /// pointers must stay alive) and exceptions mapped to codes.</summary>
    public class ExtensionTests
    {
        public ExtensionTests() { DepzSdk.Configure(new Settings { CorrectionStore = false, CalibrationWeb = false, CalibrationCache = false, CorrectionLocalCopy = false }); }

        const int EyeW = 64, EyeH = 48, Shift = 4;

        /// <summary>The native examples' synthetic stereo source: the right eye sees the scene
        /// moved left by Shift pixels; frame i's pattern moves by 16 * i.</summary>
        public sealed class Synthetic : CustomFrameSource
        {
            private readonly int _count;
            private int _next;
            public int Opens, Closes;
            public Synthetic(int count) { _count = count; }

            protected override SourceInfo OpenSource()
            {
                Opens++;
                _next = 0;
                return new SourceInfo("synthetic", "", 2 * EyeW, EyeH, 30.0, true);
            }

            public static byte Value(int x, int y, int frame) => (byte)((x * 4 + y + frame * 16) & 0xFF);

            protected override SourceImage? GrabImage(TimeSpan? timeout)
            {
                if (_next >= _count) throw new DepzException(ErrorCode.EndOfStream, "the synthetic source has no more frames");
                var px = new byte[EyeH * 2 * EyeW * 3];   // a new array each time: pinned while the library reads it
                for (var y = 0; y < EyeH; y++)
                    for (var x = 0; x < EyeW; x++)
                    {
                        var v = Value(x, y, _next);
                        var xr = x - Shift;
                        for (var c = 0; c < 3; c++)
                        {
                            px[(y * 2 * EyeW + x) * 3 + c] = v;
                            if (xr >= 0) px[(y * 2 * EyeW + EyeW + xr) * 3 + c] = v;
                        }
                    }
                GC.Collect();   // the pinned picture and this object survive a collection
                return new SourceImage(px, 2 * EyeW, EyeH, _next++ * 33333L);
            }

            protected override void CloseSource() => Closes++;
        }

        [Fact]
        public void An_own_source_is_a_source_like_any()
        {
            using var src = new Synthetic(3);
            var info = src.Open();
            Assert.Equal(("synthetic", 2 * EyeW, EyeH, true), (info.Name, info.Width, info.Height, info.IsLive));
            var frames = new List<RawFrame>();
            RawFrame? f;
            while ((f = src.Grab(TimeSpan.FromSeconds(1))) != null) frames.Add(f);
            Assert.True(src.AtEof);
            Assert.Equal(new long[] { 0, 33333, 66666 }, frames.Select(x => x.PtsUs));
            var img = frames[2].Image!;
            Assert.Equal((2 * EyeW, EyeH, PixelFormat.Bgr8), (img.Width, img.Height, img.Format));
            Assert.Equal(Synthetic.Value(10, 7, 2), img.Row(7)[10 * 3]);
            Assert.Equal(Synthetic.Value(10, 7, 2), img.Row(7)[(EyeW + 10 - Shift) * 3 + 1]);
            src.Close();
            Assert.Equal((1, 1), (src.Opens, src.Closes));
            foreach (var x in frames) x.Dispose();
        }

        /// <summary>The native example's pass-through stage, plus a disparity it computes: the
        /// constant shift of the synthetic pair where the pattern allows.</summary>
        sealed class ShiftStage : Stage
        {
            public int Frames, Prepares;
            public StageGeometry? Geometry;
            public double Gain = 1.0;
            public override string Name => "shift";
            public override Streams Streams => Streams.Rectified | Streams.Disparity;
            public override void Prepare(StageGeometry geometry) { Prepares++; Geometry = geometry; }

            public override void Process(StageFrame frame)
            {
                var left = frame.Image(ImageKind.Left)!;
                frame.PutImage(ImageKind.RectifiedLeft, left.Bytes, left.Width, left.Height, PixelFormat.Bgr8, left.StrideBytes);
                var disp = new float[left.Width * left.Height];
                for (var i = 0; i < disp.Length; i++) disp[i] = (float)(Shift * Gain);
                frame.PutImage(ImageKind.Disparity, disp, left.Width, left.Height);
                Frames++;
                GC.Collect();
            }

            public override IReadOnlyList<Control> Controls() => new[]
            {
                new Control { Name = "gain", Label = "Gain", Type = ControlType.Float, Min = 0, Max = 4, Step = double.NaN, Value = Gain, Default = 1.0 },
            };

            public override void ControlSet(string name, double value)
            {
                if (name != "gain") throw new DepzException(ErrorCode.NotFound, $"no control {name}");
                Gain = value;
            }

            public override IReadOnlyDictionary<string, object?> Info() =>
                new Dictionary<string, object?> { ["name"] = Name, ["frames"] = (long)Frames };
        }

        [Fact]
        public void An_own_stage_reads_and_adds_to_every_frame()
        {
            var stage = new ShiftStage();
            using var pipe = new Pipeline(new Synthetic(5), new Stage[] { stage },
                new PipelineConfig { Streams = Streams.Raw | Streams.Rectified | Streams.Disparity, MaxOutputQueue = 1, OutputDropPolicy = DropPolicy.Block, NoFramesAfterS = null });
            pipe.Start();
            Assert.Equal(1, stage.Prepares);
            Assert.Equal((EyeW, EyeH, false), (stage.Geometry!.CanvasWidth, stage.Geometry.CanvasHeight, stage.Geometry.IsRectified));
            var n = 0;
            foreach (var p in pipe.Frames())
                using (p)
                {
                    var left = p.Left!;
                    Assert.True(p.RectifiedLeft!.Bytes.SequenceEqual(left.Bytes));
                    var d = p.Disparity!;
                    Assert.Equal(PixelFormat.F32, d.Format);
                    Assert.All(d.Row<float>(10).ToArray(), v => Assert.Equal((float)Shift, v));
                    n++;
                }
            Assert.Equal(5, n);
            Assert.Equal(5, stage.Frames);
            var info = (Dictionary<string, object?>)Interop.Json.Parse(stage.InfoJson())!;
            Assert.Equal(5L, info["frames"]);
            pipe.Stop();
        }

        /// <summary>Calls Hook in its Prepare ("prepare") or on its first frame ("process").</summary>
        sealed class HookStage : Stage
        {
            readonly string _where;
            public Action Hook = () => { };
            public int Frames;
            public TimeSpan Took;
            public HookStage(string where) { _where = where; }
            public override string Name => "hook";
            public override Streams Streams => Streams.Disparity;
            public override void Prepare(StageGeometry geometry) => At("prepare");
            public override void Process(StageFrame frame) { if (Frames++ == 0) At("process"); }

            void At(string where)
            {
                if (where != _where) return;
                var t = System.Diagnostics.Stopwatch.StartNew();
                Hook();
                Took = t.Elapsed;
            }
        }

        static PipelineConfig HookConfig => new PipelineConfig
            { Streams = Streams.Raw | Streams.Disparity, MaxOutputQueue = 1, OutputDropPolicy = DropPolicy.Block, NoFramesAfterS = null };

        /// <summary>Stop and Dispose from the pipeline's own worker do not wait for the call they are
        /// made in, and do not free the pipeline under it or under a Get in progress.</summary>
        [Theory]
        [InlineData(false)]
        [InlineData(true)]
        public void A_stage_may_stop_or_dispose_its_pipeline(bool dispose)
        {
            var src = new Synthetic(1000);
            var stage = new HookStage("process");
            using var pipe = new Pipeline(src, new Stage[] { stage }, HookConfig);
            stage.Hook = dispose ? pipe.Dispose : pipe.Stop;
            var t = System.Diagnostics.Stopwatch.StartNew();
            pipe.Start();
            try { while (pipe.Get(TimeSpan.FromSeconds(10)) is { } p) p.Dispose(); }
            catch (ObjectDisposedException) { Assert.True(dispose); }   // disposed between two Gets
            while (System.Threading.Volatile.Read(ref src.Closes) == 0 && t.Elapsed < TimeSpan.FromSeconds(10)) System.Threading.Thread.Sleep(5);
            Assert.True(t.Elapsed < TimeSpan.FromSeconds(2), $"ended after {t.Elapsed}");
            Assert.True(stage.Took < TimeSpan.FromSeconds(1), $"returned after {stage.Took}");
            Assert.Equal((1, 1), (src.Closes, stage.Frames));
            Assert.False(pipe.IsRunning);
        }

        /// <summary>A Stop from outside waits for the end of the one a stage began.</summary>
        [Fact]
        public void A_second_stop_waits_for_the_one_a_stage_began()
        {
            var src = new Synthetic(1000);
            var stage = new HookStage("process");
            using var asked = new System.Threading.ManualResetEventSlim();
            using var pipe = new Pipeline(src, new Stage[] { stage }, HookConfig);
            stage.Hook = () => { pipe.Stop(); asked.Set(); System.Threading.Thread.Sleep(200); };
            pipe.Start();
            Assert.True(asked.Wait(TimeSpan.FromSeconds(10)));
            pipe.Stop();
            Assert.Equal((1, 1), (src.Closes, stage.Frames));
        }

        [Fact]
        public void A_stop_inside_Start_ends_that_Start()
        {
            var src = new Synthetic(1000);
            var stage = new HookStage("prepare");
            using var pipe = new Pipeline(src, new Stage[] { stage }, HookConfig);
            stage.Hook = pipe.Stop;
            Assert.Equal(ErrorCode.Aborted, Assert.Throws<DepzException>(() => pipe.Start()).Code);
            Assert.Equal((1, 0), (src.Closes, stage.Frames));
            Assert.False(pipe.IsRunning);
        }

        /// <summary>Photo mode (Python's request_photo / wait_photo): the stage runs only on the
        /// requested frame, which is the photo; the others are previews without its streams.</summary>
        [Fact]
        public void Photo_mode_runs_the_stage_on_the_requested_frame_only()
        {
            var stage = new ShiftStage();
            using var pipe = new Pipeline(new Synthetic(50), new Stage[] { stage },
                new PipelineConfig { Streams = Streams.Rectified | Streams.Disparity, MaxOutputQueue = 1, OutputDropPolicy = DropPolicy.Block, NoFramesAfterS = null, PhotoMode = true });
            pipe.Start();
            for (var i = 0; i < 2; i++)
                using (var p = pipe.Get(TimeSpan.FromSeconds(5))!)
                {
                    Assert.False(p.IsSnapshot);
                    Assert.Null(p.Disparity);
                }
            Assert.Equal(0, stage.Frames);
            pipe.RequestPhoto();
            pipe.RequestPhoto();   // before the photo is taken: one photo
            using (var photo = pipe.WaitPhoto(TimeSpan.FromSeconds(10)))
            {
                Assert.NotNull(photo);
                Assert.True(photo!.IsSnapshot);
                Assert.NotNull(photo.Disparity);
            }
            Assert.Equal(1, stage.Frames);
            Assert.Null(pipe.WaitPhoto(TimeSpan.Zero));   // no time left: none
            pipe.Stop();
            Assert.Null(pipe.WaitPhoto());
            Assert.Equal(1, stage.Frames);
        }

        [Fact]
        public void An_own_stages_controls_are_the_pipelines()
        {
            var stage = new ShiftStage();
            using var pipe = new Pipeline(new Synthetic(1), new Stage[] { stage }, new PipelineConfig { Streams = Streams.Disparity });
            pipe.Start();
            var ctl = pipe.Controls(ControlScope.Stage, "shift");
            Assert.Equal("gain", ctl.List().Single().Name);
            ctl.Set("gain", 2.0);
            Assert.Equal(2.0, stage.Gain);
            Assert.Equal(ErrorCode.NotFound, Assert.Throws<DepzException>(() => ctl.Set("nope", 1.0)).Code);
            pipe.Stop();
        }

        sealed class EnumStage : Stage
        {
            public string Mode = "fast";
            public override string Name => "words";
            public override Streams Streams => Streams.Disparity;
            public override void Process(StageFrame frame) { }
            public override IReadOnlyList<Control> Controls() => new[]
            {
                new Control { Name = "mode", Label = "mode", Type = ControlType.Enum, IsText = true, ValueText = Mode, DefaultText = "fast",
                    EnumValues = new[] { new EnumMember(0, "fast", "Fast"), new EnumMember(0, "fine", "Fine") } },
            };
            public override void ControlSet(string name, string value) =>
                Mode = value is "fast" or "fine" ? value : throw new DepzException(ErrorCode.InvalidArgument, $"no mode {value}");
        }

        [Fact]
        public void An_own_stages_enum_control_has_its_members()
        {
            var stage = new EnumStage();
            using var pipe = new Pipeline(new Synthetic(1), new Stage[] { stage }, new PipelineConfig { Streams = Streams.Disparity });
            var ctl = pipe.Controls(ControlScope.Stage, "words");
            Assert.Equal(new[] { ("fast", "Fast"), ("fine", "Fine") }, ctl.List().Single().EnumValues.Select(m => (m.ValueText!, m.Label)));
            ctl.Set("mode", "fine");
            Assert.Equal("fine", stage.Mode);
            Assert.Equal(ErrorCode.InvalidArgument, Assert.Throws<DepzException>(() => ctl.Set("mode", "none")).Code);
            Assert.Empty(ctl.Reset());
            Assert.Equal("fast", stage.Mode);
        }

        /// <summary>An own source with camera controls (Python: list_camera_controls and a
        /// camera_controls handle): "gain" a float, "mode" an enum of two members.</summary>
        sealed class WithControls : CustomFrameSource
        {
            public double Gain = 1.0;
            public readonly List<(string, double)> Writes = new();
            protected override SourceInfo OpenSource() => new SourceInfo("controls", "", 2 * EyeW, EyeH, 30.0, true);
            protected override SourceImage? GrabImage(TimeSpan? timeout) => null;
            protected override IReadOnlyList<Control> ListCameraControls() => new[]
            {
                new Control { Name = "gain", Type = ControlType.Float, Min = 0, Max = 8, Value = Gain, Default = 1 },
                new Control
                {
                    Name = "mode", Type = ControlType.Enum, Value = 1,
                    EnumValues = new[] { new EnumMember(0, null, "manual"), new EnumMember(1, null, "auto") },
                },
                new Control { Name = "unread", Type = ControlType.Float, Min = 0, Max = 8, HasValue = false, HasDefault = false },
            };
            protected override bool HasCameraControlHandle => true;
            protected override double? CameraControlGet(string name) => name == "gain" ? Gain : (double?)null;
            protected override bool CameraControlSet(string name, double value)
            {
                Writes.Add((name, value));
                if (name != "gain") return false;
                Gain = value;
                return true;
            }
        }

        [Fact]
        public void An_own_sources_camera_controls_are_the_pipelines()
        {
            var src = new WithControls();
            using var pipe = new Pipeline(src, Array.Empty<Stage>());
            var cam = pipe.Controls(ControlScope.Camera);
            var list = cam.List();
            Assert.Equal(new[] { "gain", "mode", "unread" }, list.Select(c => c.Name));
            Assert.Equal(new[] { true, true, false }, list.Select(c => c.HasValue));
            Assert.Equal(new[] { true, true, false }, list.Select(c => c.HasDefault));
            Assert.Equal("auto", list[1].EnumValues[1].Label);
            cam.Set("gain", 2.5);                       // as given: not rounded
            Assert.Equal(2.5, src.Gain);
            Assert.Equal(2.5, cam.Get("gain").Value);
            Assert.Equal(ErrorCode.Unavailable, Assert.Throws<DepzException>(() => cam.Set("mode", 0)).Code);
            Assert.Equal(ErrorCode.InvalidArgument, Assert.Throws<DepzException>(() => cam.Set("pan_absolute", 1)).Code);
            Assert.DoesNotContain(src.Writes, w => w.Item1 == "pan_absolute");
        }

        // A stage runs when one of its streams is wanted (the reference's pull rule): these ask for one.
        sealed class Throwing : Stage
        {
            public override string Name => "throwing";
            public override Streams Streams => Streams.Disparity;
            public override void Process(StageFrame frame) =>
                throw new DepzException(ErrorCode.ModelNeedsStereo, "a stage says no", new Dictionary<string, object?> { ["where"] = "process" });
        }

        [Fact]
        public void A_stage_that_throws_fails_the_pipeline_with_its_code()
        {
            using var pipe = new Pipeline(new Synthetic(3), new Stage[] { new Throwing() },
                                          new PipelineConfig { Streams = Streams.Raw | Streams.Disparity });
            pipe.Start();
            DepzException? e = null;
            try { while (pipe.Get(TimeSpan.FromSeconds(5)) is { } p) p.Dispose(); }
            catch (DepzException ex) { e = ex; }
            var err = e?.Code ?? pipe.LastError?.Code;
            Assert.Equal(ErrorCode.ModelNeedsStereo, err);
        }

        sealed class ThrowingPlain : Stage
        {
            public override string Name => "throwing_plain";
            public override Streams Streams => Streams.Disparity;
            public override void Process(StageFrame frame) => Fail();
            private static void Fail() => throw new InvalidOperationException("boom in a stage");
        }

        /// <summary>A message longer than the 255 bytes depz_error_t takes.</summary>
        sealed class ThrowingLong : Stage
        {
            public override string Name => "throwing_long";
            public override Streams Streams => Streams.Disparity;
            public override void Process(StageFrame frame) => throw new InvalidOperationException(new string('\u00e9', 200) + " the end");
        }

        static ErrorInfo LastErrorAfterARun(Stage stage)
        {
            using var pipe = new Pipeline(new Synthetic(3), new[] { stage }, new PipelineConfig { Streams = Streams.Raw | Streams.Disparity });
            pipe.Start();
            try { while (pipe.Get(TimeSpan.FromSeconds(5)) is { } p) p.Dispose(); }
            catch (DepzException) { }
            return pipe.LastError ?? throw new InvalidOperationException("the run has a last error");
        }

        /// <summary>ErrorInfo.Detail (Python: detail, the traceback): the text and stack of what the
        /// program's own stage threw, a DepzException or another; a run without one has no error.</summary>
        [Fact]
        public void The_last_errors_detail_is_what_the_stage_threw()
        {
            var plain = LastErrorAfterARun(new ThrowingPlain());
            Assert.NotNull(plain.Detail);
            Assert.Contains("System.InvalidOperationException: boom in a stage", plain.Detail);
            Assert.Contains(nameof(ThrowingPlain), plain.Detail);   // its stack
            var depz = LastErrorAfterARun(new Throwing());
            Assert.Equal(ErrorCode.ModelNeedsStereo, depz.Code);
            Assert.NotNull(depz.Detail);
            Assert.Contains("a stage says no", depz.Detail);
            Assert.Contains(nameof(DepzException), depz.Detail);
            var cut = LastErrorAfterARun(new ThrowingLong());
            Assert.DoesNotContain("the end", cut.Message);
            Assert.NotNull(cut.Detail);
            Assert.Contains("the end", cut.Detail);
            using var clean = new Pipeline(new Synthetic(3), Array.Empty<Stage>(), new PipelineConfig { Streams = Streams.Raw });
            clean.Start();
            while (clean.Get(TimeSpan.FromSeconds(5)) is { } p) p.Dispose();
            Assert.Null(clean.LastError);
        }

        /// <summary>Two frames, then the device goes away (camera_not_found).</summary>
        sealed class GoneAfterTwo : CustomFrameSource
        {
            private int _next;
            protected override SourceInfo OpenSource() => new SourceInfo("gone", "", 2 * EyeW, EyeH, 30.0, true);
            protected override SourceImage? GrabImage(TimeSpan? timeout)
            {
                if (_next == 2) throw new DepzException(ErrorCode.CameraNotFound, "the device went away");
                return new SourceImage(new byte[EyeH * 2 * EyeW * 3], 2 * EyeW, EyeH, ++_next * 1000L);
            }
            protected override void CloseSource() { }
        }

        [Fact]
        public void A_sources_failure_before_anything_is_taken_still_gives_the_frames_made_before_it()
        {
            using var pipe = new Pipeline(new GoneAfterTwo(), Array.Empty<Stage>(), new PipelineConfig { Streams = Streams.Raw });
            pipe.Start();
            var deadline = DateTime.UtcNow + TimeSpan.FromSeconds(10);
            while (pipe.IsRunning && DateTime.UtcNow < deadline) Thread.Sleep(10);
            Assert.False(pipe.IsRunning);  // the worker has ended on the failure
            var pts = new List<long>();
            for (var i = 0; i < 2; i++)
            {
                using var p = pipe.Get(TimeSpan.FromSeconds(1));
                Assert.NotNull(p);
                pts.Add(p!.PtsUs);
            }
            Assert.Equal(new long[] { 1000, 2000 }, pts);
            var e = Assert.Throws<DepzException>(() => pipe.Get(TimeSpan.FromSeconds(1)));
            Assert.Equal(ErrorCode.CameraNotFound, e.Code);
        }

        [Fact]
        public void WaitPhoto_after_a_failure_throws_it()
        {
            using var pipe = new Pipeline(new GoneAfterTwo(), Array.Empty<Stage>(), new PipelineConfig { Streams = Streams.Raw, PhotoMode = true });
            pipe.Start();
            var deadline = DateTime.UtcNow + TimeSpan.FromSeconds(10);
            while (pipe.IsRunning && DateTime.UtcNow < deadline) Thread.Sleep(10);
            Assert.False(pipe.IsRunning);
            Assert.Equal(ErrorCode.CameraNotFound, Assert.Throws<DepzException>(() => pipe.WaitPhoto(TimeSpan.FromSeconds(1))).Code);
            pipe.Stop();
            Assert.Null(pipe.WaitPhoto(TimeSpan.FromSeconds(1)));
        }

        [Fact]
        public void A_StageFrame_ends_with_its_call()
        {
            StageFrame? kept = null;
            var stage = new Capture(f => kept = f);
            using (var pipe = new Pipeline(new Synthetic(1), new Stage[] { stage },
                                           new PipelineConfig { Streams = Streams.Raw | Streams.Disparity }))
            {
                pipe.Start();
                using var p = pipe.Get(TimeSpan.FromSeconds(5));
                Assert.NotNull(p);
            }
            Assert.NotNull(kept);
            Assert.Throws<ObjectDisposedException>(() => kept!.Image(ImageKind.Left));
        }

        sealed class Capture : Stage
        {
            private readonly Action<StageFrame> _a;
            public Capture(Action<StageFrame> a) { _a = a; }
            public override string Name => "capture";
            public override Streams Streams => Streams.Disparity;
            public override void Process(StageFrame frame) => _a(frame);
        }

        /// <summary>An engine that runs any "model" as out = 2 * in.</summary>
        sealed class Doubler : InferenceEngine
        {
            public static int Sessions, Closed;
            public override string Slug => "csharp-doubler";
            public override EngineSession Open(string modelPath, IReadOnlyDictionary<string, object?> options)
            {
                if (!File.Exists(modelPath)) throw new FileNotFoundException("no model", modelPath);
                Interlocked.Increment(ref Sessions);
                return new Session();
            }

            sealed class Session : EngineSession
            {
                public override IReadOnlyList<TensorSpec> Inputs => new[] { new TensorSpec(TensorType.F32, new long[] { 1, 4 }) };
                public override IReadOnlyList<TensorSpec> Outputs => new[] { new TensorSpec(TensorType.F32, new long[] { 1, 4 }) };
                public override void Run(IReadOnlyList<Tensor> inputs, IReadOnlyList<Tensor> outputs)
                {
                    var a = inputs[0].As<float>();
                    var b = outputs[0].As<float>();
                    for (var i = 0; i < a.Length; i++) b[i] = 2 * a[i];
                }
                public override void Dispose() => Interlocked.Increment(ref Closed);
            }
        }

        [Theory]
        [InlineData(1431655766, 1, 0)]   // 3 * width is 2 in 32 bits
        [InlineData(1, 1431655767, 3)]   // 3 * height is 5
        public void A_picture_larger_than_its_bytes_is_refused_whatever_its_size(int width, int height, int stride) =>
            Assert.ThrowsAny<ArgumentException>(() => new SourceImage(new byte[16], width, height, 0, stride));

        [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.NoInlining)]
        static (Tensor Output, WeakReference Owner) OutputAlone(ModelSession s, Tensor input)
        {
            var outs = s.RunOutputs(new[] { input });
            return (outs.Tensors.Single(), new WeakReference(outs));
        }

        sealed class ListlessSource : CustomFrameSource
        {
            protected override SourceInfo OpenSource() => new SourceInfo("listless", "", 2 * EyeW, EyeH, 30.0, true);
            protected override SourceImage? GrabImage(TimeSpan? timeout) => null;
            protected override IReadOnlyList<Control> ListCameraControls() => throw new InvalidOperationException("no controls today");
        }

        sealed class Listless : InferenceEngine
        {
            public override string Slug => "csharp-listless";
            public override EngineSession Open(string modelPath, IReadOnlyDictionary<string, object?> options) => new Session();
            sealed class Session : EngineSession
            {
                public override IReadOnlyList<TensorSpec> Inputs => throw new InvalidOperationException("no inputs today");
                public override IReadOnlyList<TensorSpec> Outputs => throw new InvalidOperationException("no outputs today");
                public override void Run(IReadOnlyList<Tensor> inputs, IReadOnlyList<Tensor> outputs) { }
            }
        }

        /// <summary>Its list meets an error of the SDK, deals with it and is empty.</summary>
        sealed class Settled : InferenceEngine
        {
            public override string Slug => "csharp-settled";
            public override EngineSession Open(string modelPath, IReadOnlyDictionary<string, object?> options) => new Session();
            sealed class Session : EngineSession
            {
                public override IReadOnlyList<TensorSpec> Inputs
                {
                    get
                    {
                        try { ModelSession.Open("no-such-engine", "model").Dispose(); }
                        catch (DepzException) { }
                        return Array.Empty<TensorSpec>();
                    }
                }
                public override IReadOnlyList<TensorSpec> Outputs => Inputs;
                public override void Run(IReadOnlyList<Tensor> inputs, IReadOnlyList<Tensor> outputs) { }
            }
        }

        [Fact]
        public void An_empty_list_stays_one_after_an_error_it_dealt_with()
        {
            var model = Path.Combine(Repo.TempDir(), "model.bin");
            File.WriteAllBytes(model, new byte[] { 1 });
            InferenceEngine.Register(new Settled());
            try
            {
                using var s = ModelSession.Open("csharp-settled", model);
                Assert.Empty(s.Inputs);
                Assert.Empty(s.Outputs);
            }
            finally { InferenceEngine.Unregister("csharp-settled"); }
        }

        [Fact]
        public void A_list_that_throws_fails_with_its_text()
        {
            using (var pipe = new Pipeline(new ListlessSource(), Array.Empty<Stage>()))
                Assert.Contains("no controls today", Assert.Throws<DepzException>(() => pipe.Controls(ControlScope.Camera).List()).Message);
            var model = Path.Combine(Repo.TempDir(), "model.bin");
            File.WriteAllBytes(model, new byte[] { 1 });
            InferenceEngine.Register(new Listless());
            try
            {
                using var s = ModelSession.Open("csharp-listless", model);
                Assert.Contains("no inputs today", Assert.Throws<DepzException>(() => s.Inputs).Message);
                Assert.Contains("no outputs today", Assert.Throws<DepzException>(() => s.Outputs).Message);
            }
            finally { InferenceEngine.Unregister("csharp-listless"); }
        }

        [Fact]
        public void An_own_engine_is_registered_opened_and_run_by_its_slug()
        {
            var model = Path.Combine(Repo.TempDir(), "model.bin");
            File.WriteAllBytes(model, new byte[] { 1 });
            InferenceEngine.Register(new Doubler());
            try
            {
                Assert.Contains(DepzInference.DescribeEngines(), e => e.Slug == "csharp-doubler");
                Assert.Equal(ErrorCode.InvalidArgument, Assert.Throws<DepzException>(() => InferenceEngine.Register(new Doubler())).Code);
                using (var s = ModelSession.Open("csharp-doubler", model))
                {
                    var spec = s.Inputs.Single();
                    Assert.Equal((TensorType.F32, 4L), (spec.Type, spec.Shape[1]));
                    var input = new float[] { 1, 2, 3, 4.5f };
                    var output = new float[4];
                    using var ti = Tensor.FromArray(input, TensorType.F32, 1, 4);
                    using var to = Tensor.FromArray(output, TensorType.F32, 1, 4);
                    GC.Collect();
                    s.Run(new[] { ti }, new[] { to });
                    Assert.Equal(new float[] { 2, 4, 6, 9 }, output);
                    var outSpec = s.Outputs.Single();
                    Assert.Equal((TensorType.F32, 4L), (outSpec.Type, outSpec.Shape[1]));
                    // Outputs the library allocates (the engine's declared shape: it has no run_outputs).
                    Tensor kept;
                    using (var outs = s.RunOutputs(new[] { ti }))
                    {
                        kept = outs.Tensors.Single();
                        Assert.Equal(new long[] { 1, 4 }, kept.Shape);
                        Assert.Equal(new float[] { 2, 4, 6, 9 }, kept.As<float>().ToArray());
                    }
                    Assert.Throws<ObjectDisposedException>(() => kept.As<float>().ToArray());
                    // an output tensor kept without its EngineOutputs: its memory stays
                    var (alone, owner) = OutputAlone(s, ti);
                    GC.Collect();
                    GC.WaitForPendingFinalizers();
                    GC.Collect();
                    Assert.True(owner.IsAlive, "the outputs were collected under their tensor");
                    Assert.Equal(new float[] { 2, 4, 6, 9 }, alone.As<float>().ToArray());
                    GC.KeepAlive(alone);
                }
                Assert.True(Doubler.Closed >= 1);
                var e = Assert.Throws<DepzException>(() => ModelSession.Open("csharp-doubler", model + ".missing"));
                Assert.Equal(ErrorCode.NotFound, e.Code);
            }
            finally { InferenceEngine.Unregister("csharp-doubler"); }
            Assert.Equal(ErrorCode.NotFound, Assert.Throws<DepzException>(() => InferenceEngine.Unregister("csharp-doubler")).Code);
        }

        /// <summary>A model that "sees" the synthetic shift: disparity = Shift everywhere.</summary>
        sealed class ConstantModel : DepthInferenceBase
        {
            public int Warmups, Infers;
            public override string Slug => "csharp-constant";
            public override void Warmup() => Warmups++;
            public override void Infer(ImageView left, ImageView? right, Span<float> output, int outputStride)
            {
                Assert.NotNull(right);
                for (var y = 0; y < left.Height; y++) output.Slice(y * outputStride, left.Width).Fill(Shift);
                Infers++;
            }
        }

        sealed class DepthModel : DepthInferenceBase
        {
            public string Output = "metric";
            public bool NeedsFocal;
            public override string Slug => "csharp-depth";
            public override bool Mono => true;
            public override bool OutputsDepth => true;
            public override string DepthOutput => Output;
            public override bool MetricNeedsIntrinsics => NeedsFocal;
            public override void Infer(ImageView left, ImageView? right, Span<float> output, int outputStride) => output.Fill(1f);
        }

        [Theory]
        [InlineData("metric", false, "metric")]
        [InlineData("relative_inverse", false, "relative")]
        [InlineData("metric", true, "relative")]   // no canvas gave a focal length yet
        public void An_own_model_says_what_its_depth_is(string output, bool needsFocal, string kind)
        {
            using var inf = new DepthModel { Output = output, NeedsFocal = needsFocal }.Build();
            using var pipe = new Pipeline(new MkvSource(Repo.Contracts("recording", "tiny_mono.mkv")), new Stage[] { new DepthStage(inf) },
                new PipelineConfig { Streams = Streams.Depth });
            Assert.Equal(kind, pipe.Info.DepthScaleKind);
        }

        [Fact]
        public void An_own_model_runs_under_the_depth_stage()
        {
            var model = new ConstantModel();
            using var inf = model.Build();
            Assert.Equal("csharp-constant", inf.Info.Model);
            using var pipe = new Pipeline(new Synthetic(3), new Stage[] { new DepthStage(inf) },
                new PipelineConfig { Streams = Streams.Disparity, MaxOutputQueue = 1, OutputDropPolicy = DropPolicy.Block, NoFramesAfterS = null });
            pipe.Start();
            var n = 0;
            foreach (var p in pipe.Frames())
                using (p)
                {
                    var d = p.Disparity!;
                    Assert.Equal(Shift, d.Row<float>(d.Height / 2)[d.Width / 2]);
                    n++;
                }
            Assert.Equal(3, n);
            Assert.Equal(3, model.Infers);
        }

        /// <summary>A model whose call answers only once the test lets it (Gate), and then no sooner
        /// than AnswerAfter after it began (a call that takes 2 s); counts its calls and its late
        /// answers, and notes the thread its calls run on (the binding's own for the model).</summary>
        sealed class SlowModel : DepthInferenceBase
        {
            public TimeSpan? AnswerAfter;
            public readonly ManualResetEventSlim Gate = new ManualResetEventSlim(false);
            public readonly ManualResetEventSlim Entered = new ManualResetEventSlim(false);
            public int Calls, Answers;
            public volatile Thread? CalledOn;
            public override string Slug => "csharp-slow";
            public override void Infer(ImageView left, ImageView? right, Span<float> output, int outputStride)
            {
                var began = System.Diagnostics.Stopwatch.StartNew();
                Interlocked.Increment(ref Calls);
                CalledOn = Thread.CurrentThread;
                Entered.Set();
                Gate.Wait();
                if (AnswerAfter is { } t && began.Elapsed < t) Thread.Sleep(t - began.Elapsed);   // the model's own work
                for (var y = 0; y < left.Height; y++) output.Slice(y * outputStride, left.Width).Fill(Shift);
                Interlocked.Increment(ref Answers);
            }
        }

        /// <summary>A program's single-threaded context (a UI thread's): what it posts runs on its one
        /// thread, in order. stop() is called from there while a model call is pending.</summary>
        sealed class OneThreadContext : SynchronizationContext, IDisposable
        {
            private readonly System.Collections.Concurrent.BlockingCollection<(SendOrPostCallback, object?)> _q = new();
            private readonly Thread _t;
            public OneThreadContext()
            {
                _t = new Thread(() =>
                {
                    SetSynchronizationContext(this);
                    foreach (var (d, st) in _q.GetConsumingEnumerable()) d(st);
                }) { IsBackground = true, Name = "test-ui" };
                _t.Start();
            }
            public override void Post(SendOrPostCallback d, object? state) => _q.Add((d, state));
            public override void Send(SendOrPostCallback d, object? state)
            {
                using var done = new ManualResetEventSlim(false);
                Exception? error = null;
                _q.Add((_ => { try { d(state); } catch (Exception ex) { error = ex; } finally { done.Set(); } }, null));
                done.Wait();
                if (error != null) throw error;
            }
            public void Dispose() { _q.CompleteAdding(); _t.Join(TimeSpan.FromSeconds(5)); }
        }

        /// <summary>OWN-MODEL-ASYNC-SPEC: the model's runs are the asynchronous four on a thread of
        /// the model's own, so stop() never waits for the program's code: called from a
        /// SynchronizationContext's thread while a model call is pending - one answering after 2 s,
        /// one never answering - it returns within 1 s; the late answer is dropped; the release ends.</summary>
        [Theory]
        [InlineData(true)]
        [InlineData(false)]
        public void Stop_returns_at_once_while_an_own_model_call_is_pending(bool answersAfter2s)
        {
            var model = new SlowModel { AnswerAfter = answersAfter2s ? TimeSpan.FromSeconds(2) : null };
            using var ui = new OneThreadContext();
            var inf = model.Build();
            var stage = new DepthStage(inf);
            var pipe = new Pipeline(new Synthetic(1000), new Stage[] { stage },
                new PipelineConfig { Streams = Streams.Disparity, MaxOutputQueue = 1, OutputDropPolicy = DropPolicy.Block, NoFramesAfterS = null });
            try
            {
                pipe.Start();
                Assert.True(model.Entered.Wait(TimeSpan.FromSeconds(20)), "the model was never called");
                TimeSpan took = default;
                ui.Send(_ =>
                {
                    var sw = System.Diagnostics.Stopwatch.StartNew();
                    pipe.Stop();
                    took = sw.Elapsed;
                }, null);
                Assert.True(took < TimeSpan.FromSeconds(1), $"stop took {took.TotalMilliseconds:F0} ms while the model's call was pending");
                Assert.Equal(0, Volatile.Read(ref model.Answers));   // stop did not wait for the call
            }
            finally
            {
                // The release before the answer. The pipeline keeps pipeline_depth (max_concurrent_runs + 1
                // = 2) frames in flight: beside the pending run, one more waits in the model's queue. Stop
                // drops its frame at once, but the library tells the model (cancel) on its run thread, in
                // submit order, after the pending run's wait: a call answering right after stop may meet
                // that run before its cancel and call the model again. The inference's last release joins
                // the run thread, which cancels every run left: once it returned, no queued run is called.
                pipe.Dispose();
                stage.Dispose();
                inf.Dispose();      // the last reference
                model.Gate.Set();   // the call answers now (the 2 s one no sooner than 2 s after it began)
            }
            // the late answer comes and is dropped; the model's thread ends after it (the release closed its queue)
            var thread = model.CalledOn;
            Assert.NotNull(thread);
            Assert.True(thread!.Join(TimeSpan.FromSeconds(20)), "the model's thread did not end after its call returned");
            Assert.Equal(1, model.Answers);
            // only the pending run reached the model: the queued one was cancelled before its turn
            Assert.Equal(1, model.Calls);
        }

        /// <summary>A run cancelled while its call is going on (a stop): the call returns afterwards,
        /// the process lives, and the model's next run works.</summary>
        [Fact]
        public void A_run_cancelled_during_its_call_lets_the_next_run_work()
        {
            var model = new SlowModel();
            using var inf = model.Build();
            using (var pipe = new Pipeline(new Synthetic(1000), new Stage[] { new DepthStage(inf) },
                new PipelineConfig { Streams = Streams.Disparity, MaxOutputQueue = 1, OutputDropPolicy = DropPolicy.Block, NoFramesAfterS = null }))
            {
                pipe.Start();
                Assert.True(model.Entered.Wait(TimeSpan.FromSeconds(20)), "the model was never called");
                pipe.Stop();          // the pending run is cancelled while its call goes on
            }
            model.Gate.Set();         // now the call returns: its run was cancelled
            var deadline = DateTime.UtcNow + TimeSpan.FromSeconds(10);
            while (Volatile.Read(ref model.Answers) < 1 && DateTime.UtcNow < deadline) Thread.Sleep(10);
            Assert.True(model.Answers >= 1, "the cancelled run's call never returned");

            using var again = new Pipeline(new Synthetic(3), new Stage[] { new DepthStage(inf) },
                new PipelineConfig { Streams = Streams.Disparity, MaxOutputQueue = 1, OutputDropPolicy = DropPolicy.Block, NoFramesAfterS = null });
            again.Start();
            using (var p = again.Get(TimeSpan.FromSeconds(20)))
            {
                Assert.NotNull(p);
                Assert.All(p!.Disparity!.Row<float>(10).ToArray(), v => Assert.Equal((float)Shift, v));
            }
            again.Stop();
            Assert.True(model.Calls >= 2);
        }

        [Fact]
        public void An_own_model_is_warmed_up_once_before_the_first_frame()
        {
            var model = new ConstantModel();
            using var inf = model.Build();
            using var pipe = new Pipeline(new Synthetic(2), new Stage[] { new DepthStage(inf) },
                new PipelineConfig { Streams = Streams.Disparity, MaxOutputQueue = 1, OutputDropPolicy = DropPolicy.Block, NoFramesAfterS = null });
            pipe.Start();
            foreach (var p in pipe.Frames()) p.Dispose();
            Assert.Equal(1, model.Warmups);
        }
    }
}
