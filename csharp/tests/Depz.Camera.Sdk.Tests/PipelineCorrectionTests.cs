// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>Pipeline.SetCalibration / ApplyCorrection (depz_pipeline_set_calibration /
    /// depz_pipeline_apply_correction) against the reference's vectors
    /// (contracts/sdk/pipeline_correction_vectors.json, tools/native/make_pipeline_correction_vectors.py),
    /// every case through the public interface, as the client's test_pipeline_corrections_binding.py:
    /// each step's result (null or the error's code and message), the calibration in force after
    /// the steps (numbers within 1e-9 relative), the recalibration's status and history, and the
    /// first packet's intrinsics and rectified pictures.</summary>
    public class PipelineCorrectionTests
    {
        static readonly Settings NoStore = new Settings { CorrectionStore = false, CalibrationWeb = false, CalibrationCache = false, CorrectionLocalCopy = false };

        public PipelineCorrectionTests() { DepzSdk.Configure(NoStore); }

        static readonly JsonElement Vectors =
            JsonDocument.Parse(File.ReadAllText(Repo.Contracts("sdk", "pipeline_correction_vectors.json"))).RootElement;

        public static IEnumerable<object[]> Cases() =>
            Vectors.GetProperty("cases").EnumerateArray().Select(c => new object[] { c.GetProperty("case").GetString()! });

        static JsonElement Case(string name) =>
            Vectors.GetProperty("cases").EnumerateArray().First(c => c.GetProperty("case").GetString() == name);

        static string? Str(JsonElement o, string key) => o.TryGetProperty(key, out var v) ? v.GetString() : null;

        static RecalibrationMode Mode(string? m) => m switch
        {
            null or "off" => RecalibrationMode.Off,
            "manual" => RecalibrationMode.Manual,
            "continuous" => RecalibrationMode.Continuous,
            _ => throw new ArgumentException(m),
        };

        static DropPolicy Drop(string? d) => d switch
        {
            null or "block" => DropPolicy.Block,
            "drop_oldest" => DropPolicy.DropOldest,
            _ => throw new ArgumentException(d),
        };

        static Pipeline Make(JsonElement c)
        {
            var recording = Str(c, "recording") ?? "tiny_stereo.mkv";
            var loop = c.TryGetProperty("loop", out var l) && l.GetBoolean();
            var src = new MkvSource(Repo.Contracts("recording", recording), ReplayMode.EveryFrame, loop: loop, pacePlayback: false);
            var p = new Pipeline(src, Array.Empty<Stage>(), new PipelineConfig
            {
                Streams = Streams.Rectified,
                Recalibration = new RecalibrationConfig { Mode = Mode(Str(c, "recalibration_mode")) },
                OutputDropPolicy = Drop(Str(c, "output_drop_policy")),
            });
            if (Str(c, "replay_calibration_mode") is { } rcm) p.Controls(ControlScope.Pipeline).Set("replay_calibration_mode", rcm);
            return p;
        }

        /// <summary>Two JSON documents alike: the same keys and words, numbers within 1e-9 (relative).</summary>
        static void Same(JsonElement got, JsonElement want, string where)
        {
            switch (want.ValueKind)
            {
                case JsonValueKind.Object:
                    Assert.True(got.ValueKind == JsonValueKind.Object, where);
                    var gk = got.EnumerateObject().Select(p => p.Name).OrderBy(n => n, StringComparer.Ordinal).ToList();
                    var wk = want.EnumerateObject().Select(p => p.Name).OrderBy(n => n, StringComparer.Ordinal).ToList();
                    Assert.True(gk.SequenceEqual(wk), $"{where}: keys {string.Join(",", gk)} != {string.Join(",", wk)}");
                    foreach (var p in want.EnumerateObject()) Same(got.GetProperty(p.Name), p.Value, $"{where}.{p.Name}");
                    break;
                case JsonValueKind.Array:
                    Assert.True(got.ValueKind == JsonValueKind.Array && got.GetArrayLength() == want.GetArrayLength(), where);
                    for (int i = 0; i < want.GetArrayLength(); i++) Same(got[i], want[i], $"{where}[{i}]");
                    break;
                case JsonValueKind.Number:
                    Assert.True(got.ValueKind == JsonValueKind.Number, where);
                    double g = got.GetDouble(), w = want.GetDouble();
                    Assert.True(Math.Abs(g - w) <= 1e-9 * Math.Max(1.0, Math.Abs(w)), $"{where}: {g} != {w}");
                    break;
                default:
                    Assert.True(got.ToString() == want.ToString() && got.ValueKind == want.ValueKind, $"{where}: {got} != {want}");
                    break;
            }
        }

        static double Mean(ImageView img)
        {
            double sum = 0;
            int row = img.Width * img.BytesPerPixel;
            for (int y = 0; y < img.Height; y++)
            {
                var r = img.Row(y);
                for (int x = 0; x < row; x++) sum += r[x];
            }
            return sum / ((double)img.Height * row);
        }

        static void Close(double got, double want, double tol, string where) =>
            Assert.True(Math.Abs(got - want) <= tol * Math.Max(1.0, Math.Abs(want)), $"{where}: {got} != {want}");

        static void SameFrame(FramePacket pkt, JsonElement want, string where)
        {
            var wi = want.GetProperty("intrinsics");
            if (wi.ValueKind == JsonValueKind.Null) Assert.Null(pkt.Intrinsics);
            else
            {
                var k = pkt.Intrinsics;
                Assert.True(k != null, $"{where}: the packet carries no intrinsics");
                Close(k!.Fx, wi.GetProperty("fx").GetDouble(), 1e-9, $"{where}.fx");
                Close(k.Fy, wi.GetProperty("fy").GetDouble(), 1e-9, $"{where}.fy");
                Close(k.Cx, wi.GetProperty("cx").GetDouble(), 1e-9, $"{where}.cx");
                Close(k.Cy, wi.GetProperty("cy").GetDouble(), 1e-9, $"{where}.cy");
            }
            foreach (var (eye, img) in new[] { ("rectified_left", pkt.RectifiedLeft), ("rectified_right", pkt.RectifiedRight) })
            {
                var w = want.GetProperty(eye);
                Assert.True(img != null, $"{where}: no {eye}");
                Assert.Equal((w.GetProperty("width").GetInt32(), w.GetProperty("height").GetInt32()), (img!.Width, img.Height));
                Assert.True(Math.Abs(Mean(img) - w.GetProperty("mean").GetDouble()) <= 0.5, $"{where}: {eye} mean {Mean(img)}");
            }
        }

        [Theory]
        [MemberData(nameof(Cases))]
        public void The_references_steps_give_its_calibration(string name)
        {
            var c = Case(name);
            using var p = Make(c);
            try
            {
                var steps = c.GetProperty("steps").EnumerateArray().ToList();
                var results = c.GetProperty("results").EnumerateArray().ToList();
                for (int i = 0; i < steps.Count; i++)
                {
                    var step = steps[i];
                    var op = step.GetProperty("op").GetString();
                    string? got = null;
                    try
                    {
                        switch (op)
                        {
                            case "start":
                                p.Start();
                                while (p.Get() != null) { }   // to the end: the worker waits there
                                break;
                            case "frames":
                                if (!p.IsRunning) p.Start();
                                int k = 0;
                                foreach (var wf in c.GetProperty("frames").EnumerateArray())
                                {
                                    using var pkt = p.Get(TimeSpan.FromSeconds(30));
                                    Assert.True(pkt != null, $"frame {k}: none");
                                    Assert.Equal(wf.GetProperty("pts_us").GetInt64(), pkt!.PtsUs);
                                    SameFrame(pkt, wf, $"frame {k}");
                                    k++;
                                }
                                break;
                            case "seek_frame":
                                p.Controls(ControlScope.Pipeline).Set("output_drop_policy", "drop_oldest");
                                p.Replay.Pause();
                                p.Replay.Seek(frame: step.GetProperty("frame").GetInt64());
                                break;
                            case "apply_correction":
                                var t = step.GetProperty("correction").EnumerateArray()
                                    .Select(v => v.ValueKind == JsonValueKind.Null ? double.NaN : v.GetDouble()).ToArray();
                                p.ApplyCorrection(new Correction(t[0], t[1], t[2], t[3]));
                                break;
                            case "set_calibration":
                                using (var cal = Calibration.FromJson(step.GetProperty("calibration").GetRawText()))
                                    p.SetCalibration(cal);
                                break;
                            case "control":
                                p.Controls(ControlScope.Calibration).Set(step.GetProperty("name").GetString()!, step.GetProperty("value").GetDouble());
                                break;
                            default:
                                throw new InvalidOperationException($"a step this test does not know: {op}");
                        }
                    }
                    catch (DepzException e)
                    {
                        got = JsonSerializer.Serialize(new Dictionary<string, string> { ["code"] = e.Code.Value(), ["message"] = e.Message });
                    }
                    var want = results[i];
                    if (want.ValueKind == JsonValueKind.Null) Assert.True(got == null, $"{name} step {i} ({op}): {got}");
                    else
                    {
                        Assert.True(got != null, $"{name} step {i} ({op}): no error, the reference's is {want}");
                        Same(JsonDocument.Parse(got!).RootElement, want, $"{name} step {i} ({op})");
                    }
                }
                using (var active = p.ActiveCalibration)
                    Same(JsonDocument.Parse(active.ToJson()).RootElement, c.GetProperty("calibration"), $"{name} calibration");
                var s = p.Recalibration.Status();
                var r = c.GetProperty("recalibration");
                Assert.Equal(r.GetProperty("available").GetBoolean(), s.Available);
                var rc = r.GetProperty("correction");
                Assert.Equal(rc.GetProperty("pitch").GetDouble(), s.Correction.Pitch);
                Assert.Equal(rc.GetProperty("roll").GetDouble(), s.Correction.Roll);
                Assert.Equal(rc.GetProperty("yaw").GetDouble(), s.Correction.Yaw);
                Assert.Equal(rc.GetProperty("ty").GetDouble(), s.Correction.Ty);
                Assert.Equal(r.GetProperty("corrections_applied").GetInt64(), s.CorrectionsApplied);
                Assert.Equal(r.GetProperty("storage").GetString(), s.Storage);
                Assert.Equal(r.GetProperty("history").GetInt32(), p.Recalibration.History().Count);
                if (c.TryGetProperty("packet", out var packet))
                {
                    // the first packet after the steps: its intrinsics and its rectified pictures
                    p.Start();
                    using var pkt = p.Get(TimeSpan.FromSeconds(30));
                    Assert.True(pkt != null, $"{name}: no packet");
                    SameFrame(pkt!, packet, $"{name} packet");
                }
            }
            finally { p.Stop(); }
        }

        [Fact]
        public void The_arguments_are_checked_as_the_reference()
        {
            using var p = Make(Case("apply-correction"));
            var e = Assert.Throws<DepzException>(() => p.SetCalibration(null!));
            Assert.Equal((ErrorCode.InvalidArgument, "calibration must be a Calibration"), (e.Code, e.Message));
            e = Assert.Throws<DepzException>(() => p.ApplyCorrection(null!));
            Assert.Equal((ErrorCode.InvalidArgument, "correction must be a Correction"), (e.Code, e.Message));
        }
    }
}
