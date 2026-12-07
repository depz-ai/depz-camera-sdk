// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.Linq;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>ControlSet.SetMany (the reference's scope_many; depz_controls_set_many_json): one call,
    /// one step of a running pipeline (a packet shows all of its values or none), the names not applied
    /// given back, every control written once.</summary>
    public class SetManyTests
    {
        static Pipeline Make()
        {
            var p = new Pipeline(
                new MkvSource(Repo.Contracts("recording", "tiny_stereo.mkv"), ReplayMode.EveryFrame, loop: true, pacePlayback: false),
                Array.Empty<Stage>(), new PipelineConfig { Streams = Streams.Rectified, OutputDropPolicy = DropPolicy.Block });
            // the recording's own calibration history stays out: the canvas is the controls' alone
            p.Controls(ControlScope.Pipeline).Set("replay_calibration_mode", "none");
            return p;
        }

        /// <summary>A frame's picture: its rectified left eye's pixels and the canvas intrinsics (the
        /// fit mode moves the eye within the canvas, which the intrinsics do not show).</summary>
        static string Picture(FramePacket f)
        {
            var img = f.RectifiedLeft;
            Assert.NotNull(img);
            var bytes = img!.Bytes.ToArray();
            return $"{img.Width}x{img.Height} {f.Intrinsics} " + Convert.ToHexString(System.Security.Cryptography.SHA256.HashData(bytes));
        }

        /// <summary>The picture of every frame of the recording (by its index) once the values set one
        /// by one are in force (a few frames on, then one loop).</summary>
        static Dictionary<long, string> Settled(Pipeline p, ControlSet view, IReadOnlyDictionary<string, object> values)
        {
            foreach (var kv in values)
                if (kv.Value is string s) view.Set(kv.Key, s); else view.Set(kv.Key, Convert.ToDouble(kv.Value));
            for (var i = 0; i < 8; i++)
                using (var f = p.Get(TimeSpan.FromSeconds(10))) Assert.NotNull(f);
            var pictures = new Dictionary<long, string>();
            for (var i = 0; i < 1000; i++)
                using (var f = p.Get(TimeSpan.FromSeconds(10)))
                {
                    Assert.NotNull(f);
                    var idx = f!.SourceFrameIdx ?? throw new InvalidOperationException("a recording's frame has its index");
                    if (pictures.ContainsKey(idx)) break;   // one loop
                    pictures[idx] = Picture(f);
                }
            Assert.NotEmpty(pictures);
            return pictures;
        }

        /// <summary>The first frame (of 200) whose picture is the one of <paramref name="want"/> for its
        /// recording frame (as the reference's view test waits: a frame between the values is skipped).</summary>
        static bool Reaches(Pipeline p, Dictionary<long, string> want)
        {
            for (var i = 0; i < 200; i++)
                using (var f = p.Get(TimeSpan.FromSeconds(10)))
                {
                    Assert.NotNull(f);
                    if (want.TryGetValue(f!.SourceFrameIdx!.Value, out var w) && w == Picture(f)) return true;
                }
            return false;
        }

        [Fact]
        public void A_view_SetMany_brings_its_values_into_force()
        {
            using var p = Make();
            p.Start();
            var view = p.Controls(ControlScope.Calibration);
            var fit = view.Get("canvas_fit_mode");
            Assert.True(fit.EnumValues.Count >= 2, "canvas_fit_mode has two words");
            var A = new Dictionary<string, object> { ["rectify_alpha"] = 0.0, ["canvas_fit_mode"] = fit.EnumValues[0].ValueText! };
            var B = new Dictionary<string, object> { ["rectify_alpha"] = 0.5, ["canvas_fit_mode"] = fit.EnumValues[1].ValueText! };
            var a = Settled(p, view, A);
            var b = Settled(p, view, B);
            Assert.True(a.Keys.Any(k => b.TryGetValue(k, out var pb) && pb != a[k]), "the two states' pictures differ");

            for (var round = 0; round < 6; round++)
            {
                var (to, want) = round % 2 == 0 ? (A, a) : (B, b);
                Assert.Empty(view.SetMany(to));
                Assert.True(Reaches(p, want), $"round {round}: no frame with the picture of {string.Join(", ", to)}");
                foreach (var kv in to)
                    if (kv.Value is string w) Assert.Equal(w, view.Get(kv.Key).ValueText);
                    else Assert.Equal(Convert.ToDouble(kv.Value), view.Get(kv.Key).Value, 6);
            }
            p.Stop();
        }

        /// <summary>The rectification's view changed by SetMany on a running depth pipeline is applied in
        /// one step (the reference's scope_many, depz_controls_set_many_json): the packets' canvas
        /// intrinsics go from the old view straight to the new one, never through the view one of the two
        /// controls alone gives, which a control-by-control Set shows (Swift setManyChangesTheViewInOneStep).</summary>
        [Fact]
        public void A_view_SetMany_changes_the_view_in_one_step()
        {
            using var model = DepzInference.BuildInference("sgbm", "256x512");  // a 1:2 canvas: the fit mode changes the eye's scale
            using var p = new Pipeline(
                new MkvSource(Repo.SampleMkv, ReplayMode.EveryFrame, loop: true, pacePlayback: false),
                new Stage[] { new DepthStage(model) },
                new PipelineConfig
                {
                    Streams = Streams.Disparity, OutputDropPolicy = DropPolicy.Block, NoFramesAfterS = null,
                    Recalibration = new RecalibrationConfig { Mode = RecalibrationMode.Off, Persist = false, WebCopy = false },
                });
            var cal = p.Controls(ControlScope.Calibration);
            var alpha = cal.Get("rectify_alpha");
            var fit = cal.Get("canvas_fit_mode");
            Assert.True(double.IsFinite(alpha.Min) && double.IsFinite(alpha.Max), "rectify_alpha has a range");
            var a1 = alpha.Value == alpha.Max ? alpha.Min : alpha.Max;
            var fit0 = fit.ValueText!;
            // the other word: filling (cropping) when the canvas is fitted, a different scale; the
            // padding words differ only in the eye's place, which the canvas intrinsics leave out
            var fit1 = fit0 == "fill-with-cropping" ? fit.EnumValues.Select(e => e.ValueText!).First(v => v != fit0) : "fill-with-cropping";
            p.Start();
            Intrinsics View()
            {
                using var f = p.Get(TimeSpan.FromSeconds(30));
                Assert.NotNull(f);
                return f!.Intrinsics ?? throw new InvalidOperationException("a rectified packet has its intrinsics");
            }
            // the views of the packets from the first that differs from `from`, eight of them
            List<Intrinsics> ViewsAfterChange(Intrinsics from)
            {
                var seen = new List<Intrinsics>();
                for (var i = 0; i < 300 && seen.Count < 8; i++)
                {
                    var k = View();
                    if (k != from || seen.Count > 0) seen.Add(k);
                }
                return seen;
            }
            var k0 = View();
            Assert.Empty(cal.SetMany(new Dictionary<string, object> { ["rectify_alpha"] = a1, ["canvas_fit_mode"] = fit1 }));
            var after = ViewsAfterChange(k0);
            Assert.True(after.Count == 8, "the view did not change");
            var k1 = after[0];
            Assert.True(after.All(k => k == k1), "a packet between the two views: " + string.Join("; ", after));
            Assert.Equal(a1, cal.Get("rectify_alpha").Value, 6);
            Assert.Equal(fit1, cal.Get("canvas_fit_mode").ValueText);
            // what a control-by-control change shows on the way: the view of one of the two
            cal.Set("canvas_fit_mode", fit0);
            var partial = ViewsAfterChange(k1);
            Assert.NotEmpty(partial);
            Assert.True(partial[0] != k0 && partial[0] != k1, $"the two controls do not make distinct views ({k0}, {k1}, {partial[0]}); the test proves nothing");
            p.Stop();
        }

        [Fact]
        public void SetMany_gives_the_names_not_applied()
        {
            using var p = Make();
            p.Start();
            var view = p.Controls(ControlScope.Calibration);
            var refused = view.SetMany(new Dictionary<string, object> { ["rectify_alpha"] = 0.5, ["no_such_control"] = 1.0 });
            Assert.Equal(new[] { "no_such_control" }, refused.ToArray());
            Assert.Equal(0.5, view.Get("rectify_alpha").Value, 6);
            p.Stop();
        }
    
        /// <summary>An own source whose camera controls count the library's writes: many long names (41 bytes; a name holds 47),
        /// every one refused (its write says no), so a refused list is far longer than a first guess
        /// of a buffer (the old probe-and-retry path would have applied everything twice).</summary>
        sealed class Counting : CustomFrameSource
        {
            public static readonly string[] Names =
                Enumerable.Range(0, 40).Select(i => $"control_{i:D2}_" + new string('x', 30)).ToArray();
            public readonly Dictionary<string, int> Writes = new();
            readonly Dictionary<string, double> _values = Names.ToDictionary(n => n, _ => 5.0);
            protected override SourceInfo OpenSource() => new SourceInfo("counting", "", 128, 48, 30.0, true);
            protected override SourceImage? GrabImage(TimeSpan? timeout) => null;
            protected override IReadOnlyList<Control> ListCameraControls() =>
                Names.Select(n => new Control { Name = n, Type = ControlType.Float, Min = 0, Max = 8, Value = _values[n], Default = 1 }).ToArray();
            protected override bool HasCameraControlHandle => true;
            protected override double? CameraControlGet(string name) => _values.TryGetValue(name, out var v) ? v : (double?)null;
            protected override bool CameraControlSet(string name, double value)
            {
                Writes[name] = Writes.TryGetValue(name, out var k) ? k + 1 : 1;
                return false;
            }
        }

        [Fact]
        public void SetMany_and_Reset_apply_once_even_with_a_long_refused_list()
        {
            var src = new Counting();
            using var p = new Pipeline(src, Array.Empty<Stage>());
            var cam = p.Controls(ControlScope.Camera);

            var values = Counting.Names.ToDictionary(n => n, n => (object)2.0);
            foreach (var i in Enumerable.Range(0, 20)) values[$"no_such_control_{i:D2}_" + new string('y', 48)] = 1.0;
            var refused = cam.SetMany(values);
            Assert.Equal(values.Keys.OrderBy(n => n, StringComparer.Ordinal), refused.OrderBy(n => n, StringComparer.Ordinal));
            Assert.True(string.Join(",", refused).Length > 1024, "the refused list is longer than any first guess");
            Assert.True(string.Join(",", cam.List().Select(c => c.Name)).Length > 1024, "so is the one of a Reset");
            // a program's source is asked for every name (the unknown ones too): each once
            Assert.Equal(values.Keys.OrderBy(n => n, StringComparer.Ordinal), src.Writes.Keys.OrderBy(n => n, StringComparer.Ordinal));
            Assert.All(src.Writes, w => Assert.True(w.Value == 1, $"{w.Key} written {w.Value} times by one SetMany"));

            src.Writes.Clear();
            var notReset = cam.Reset();
            Assert.Equal(Counting.Names.OrderBy(n => n, StringComparer.Ordinal), notReset.OrderBy(n => n, StringComparer.Ordinal));
            Assert.Equal(Counting.Names.Length, src.Writes.Count);
            Assert.All(src.Writes, w => Assert.True(w.Value == 1, $"{w.Key} written {w.Value} times by one Reset"));
        }

        [Fact]
        public void The_refused_lists_room_is_sized_from_the_names()
        {
            // 2 brackets, per name 6 bytes a UTF-8 byte + 2 quotes + a comma, the NUL ("\u00e9": 2 bytes)
            Assert.Equal(2 + (6 * 3 + 3) + (6 * 2 + 3) + 1, ControlSet.RefusedCap(new[] { "abc", "\u00e9" }));
        }
}
}
