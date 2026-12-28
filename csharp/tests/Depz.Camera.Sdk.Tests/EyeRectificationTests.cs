// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>Calibration.EyeRectification (depz_calibration_eye_rectification) and FramePacket.Calibration
    /// (depz_frame_calibration) against the reference's vectors: the "eyes" of every calibration of
    /// contracts/calibration/api_vectors.json (the numbers or the refusal, the lens checked before the
    /// eye) and the packets of contracts/sdk/frame_calibration_vectors.json
    /// (tools/native/make_frame_calibration_vectors.py), as the client's test_eye_rectification.py and
    /// test_frame_calibration.py.</summary>
    public class EyeRectificationTests
    {
        static readonly Settings NoStore = new Settings { CorrectionStore = false, CalibrationWeb = false, CalibrationCache = false, CorrectionLocalCopy = false };

        public EyeRectificationTests() { DepzSdk.Configure(NoStore); }

        static JsonElement Doc(params string[] parts) => JsonDocument.Parse(File.ReadAllText(Repo.Contracts(parts))).RootElement;

        static bool Near(double got, double want, double tol) => Math.Abs(got - want) <= tol * Math.Max(1.0, Math.Abs(want));

        static void SameNumbers(double[] got, JsonElement want, double tol, string where)
        {
            Assert.True(got.Length == want.GetArrayLength(), $"{where}: {got.Length} numbers, the reference {want.GetArrayLength()}");
            for (var i = 0; i < got.Length; i++)
                Assert.True(Near(got[i], want[i].GetDouble(), tol), $"{where}[{i}]: {got[i]}, the reference {want[i].GetDouble()}");
        }

        // the name a vector gives an eye -> the eye; "neither" is a value that is none of the three
        static Eye EyeOf(string name) => name switch { "left" => Eye.Left, "right" => Eye.Right, _ => (Eye)7 };

        static void SameEye(EyeRectification got, JsonElement want, double tol, string where)
        {
            Assert.Equal(want.GetProperty("width").GetInt32(), got.Width);
            Assert.Equal(want.GetProperty("height").GetInt32(), got.Height);
            SameNumbers(got.K, want.GetProperty("K"), tol, where + " K");
            SameNumbers(got.D, want.GetProperty("D"), tol, where + " D");
            SameNumbers(got.R, want.GetProperty("R"), tol, where + " R");
            SameNumbers(got.P, want.GetProperty("P"), tol, where + " P");
        }

        static void SameEyes(Calibration cal, JsonElement eyes, double tol, string where)
        {
            foreach (var e in eyes.EnumerateObject())
            {
                var at = $"{where} {e.Name}";
                if (e.Value.TryGetProperty("refused", out var refused))
                {
                    var ex = Assert.Throws<DepzException>(() => cal.EyeRectification(EyeOf(e.Name)));
                    Assert.True(refused.GetString() == ex.Code.Value(), $"{at}: {ex.Code.Value()}, the reference {refused.GetString()}");
                }
                else SameEye(cal.EyeRectification(EyeOf(e.Name)), e.Value, tol, at);
            }
        }

        [Fact]
        public void Every_calibrations_eyes_are_the_references_numbers_or_refusals()
        {
            var v = Doc("calibration", "api_vectors.json");
            var tol = v.GetProperty("tolerance").GetDouble();
            var wires = Doc("calibration", "sdk_json_vectors.json").GetProperty("cases").EnumerateArray()
                .ToDictionary(c => c.GetProperty("case").GetString()!, c => c.GetProperty("wire").GetRawText());
            int refused = 0, numbers = 0;
            foreach (var cv in v.GetProperty("calibrations").EnumerateArray())
            {
                var name = cv.GetProperty("case").GetString()!;
                using var cal = Calibration.FromJson(wires[name]);
                var eyes = cv.GetProperty("eyes");
                SameEyes(cal, eyes, tol, name);
                foreach (var e in eyes.EnumerateObject()) if (e.Value.TryGetProperty("refused", out _)) refused++; else numbers++;
            }
            Assert.True(refused > 0 && numbers > 0, $"{refused} refusals, {numbers} eyes among the vectors");
        }

        [Fact]
        public void The_default_eye_is_the_left_and_a_copy_is_the_callers()
        {
            var v = Doc("calibration", "api_vectors.json");
            var wires = Doc("calibration", "sdk_json_vectors.json").GetProperty("cases").EnumerateArray()
                .ToDictionary(c => c.GetProperty("case").GetString()!, c => c.GetProperty("wire").GetRawText());
            var cv = v.GetProperty("calibrations").EnumerateArray().First(c => !c.GetProperty("eyes").GetProperty("left").TryGetProperty("refused", out _));
            using var cal = Calibration.FromJson(wires[cv.GetProperty("case").GetString()!]);
            var a = cal.EyeRectification();
            Assert.Equal(cal.EyeRectification(Eye.Left), cal.EyeRectification(Eye.Left), new SameRecord());
            a.K[0] = -1;
            Assert.NotEqual(-1.0, cal.EyeRectification().K[0]);
        }

        sealed class SameRecord : IEqualityComparer<EyeRectification>
        {
            public bool Equals(EyeRectification? a, EyeRectification? b) =>
                a != null && b != null && a.Width == b.Width && a.Height == b.Height
                && a.K.SequenceEqual(b.K) && a.D.SequenceEqual(b.D) && a.R.SequenceEqual(b.R) && a.P.SequenceEqual(b.P);
            public int GetHashCode(EyeRectification e) => e.Width;
        }

        // ---- the calibration a packet was rectified with ---------------------------------------

        static void SameCalibration(Calibration cal, JsonElement want, double tol, string where)
        {
            var info = want.GetProperty("info");
            Assert.Equal(info.GetProperty("lens_model").GetString(), cal.LensModel.Value());
            Assert.Equal(info.GetProperty("is_stereo").GetBoolean(), cal.IsStereo);
            var size = info.GetProperty("image_size");
            Assert.Equal((size[0].GetInt32(), size[1].GetInt32()), (cal.ImageWidth, cal.ImageHeight));
            Assert.True(Near(cal.BaselineM, info.GetProperty("baseline_m").GetDouble(), tol), $"{where}: baseline {cal.BaselineM}");
            Assert.True(Near(cal.FocalNativePx, info.GetProperty("focal_native_px").GetDouble(), tol), $"{where}: focal {cal.FocalNativePx}");
            var rf = info.GetProperty("range_factor_m");
            if (rf.ValueKind == JsonValueKind.Null) Assert.Null(cal.RangeFactorM());
            else Assert.True(Near(cal.RangeFactorM() ?? double.NaN, rf.GetDouble(), tol), $"{where}: range factor {cal.RangeFactorM()}");

            var l = want.GetProperty("layout");
            var layout = cal.CanvasLayout();
            Assert.Equal(l.GetProperty("valid_w").GetInt32(), layout.ValidW);
            Assert.Equal(l.GetProperty("valid_h").GetInt32(), layout.ValidH);
            Assert.Equal(l.GetProperty("pad_x").GetInt32(), layout.PadX);
            Assert.Equal(l.GetProperty("pad_y").GetInt32(), layout.PadY);
            Assert.Equal(l.GetProperty("eye_w").GetInt32(), layout.EyeW);
            Assert.Equal(l.GetProperty("eye_h").GetInt32(), layout.EyeH);
            Assert.Equal(l.GetProperty("frame_w").GetInt32(), layout.FrameW);
            Assert.Equal(l.GetProperty("frame_h").GetInt32(), layout.FrameH);
            Assert.Equal(l.GetProperty("right_shift_px").GetInt32(), layout.RightShiftPx);
            Assert.True(Near(layout.Scale, l.GetProperty("scale").GetDouble(), tol), $"{where}: scale {layout.Scale}");
            Assert.Equal(l.GetProperty("eye").GetString(), layout.Eye == Eye.Right ? "right" : "left");

            var pr = want.GetProperty("projection");
            SameNumbers(cal.CanvasProjection(Eye.Left), pr.GetProperty("left"), tol, where + " projection left");
            SameNumbers(cal.CanvasProjection(Eye.Right), pr.GetProperty("right"), tol, where + " projection right");
            SameNumbers(cal.CanvasProjection(), pr.GetProperty("eye"), tol, where + " projection eye");
            // the canvas's focal length is the pinhole projection's fx
            Assert.True(Near(cal.CanvasProjection()[0], want.GetProperty("focal_canvas_px").GetDouble(), tol), $"{where}: canvas focal");

            SameEyes(cal, want.GetProperty("eyes"), tol, where);
        }

        [Fact]
        public void The_packets_are_what_the_vectors_say_and_a_control_does_not_change_them()
        {
            var v = Doc("sdk", "frame_calibration_vectors.json");
            var tol = v.GetProperty("tolerance").GetDouble();
            var src = new MkvSource(Repo.Contracts(v.GetProperty("recording").GetString()!.Split('/')), ReplayMode.EveryFrame,
                loop: false, pacePlayback: false);
            using var p = new Pipeline(src, Array.Empty<Stage>(), new PipelineConfig
            {
                Streams = Streams.Rectified,
                Recalibration = new RecalibrationConfig { Mode = RecalibrationMode.Off },
                OutputDropPolicy = DropPolicy.Block,
            });
            p.Start();
            var packets = new List<FramePacket>();
            var calibrations = new List<Calibration>();
            try
            {
                var frames = v.GetProperty("frames").EnumerateArray().ToList();
                for (var k = 0; k < frames.Count; k++)
                {
                    var pkt = p.Get(TimeSpan.FromSeconds(30));
                    Assert.True(pkt != null, $"frame {k}: none");
                    packets.Add(pkt!);
                    var want = frames[k];
                    var i = want.GetProperty("intrinsics");
                    var got = pkt!.Intrinsics!;
                    Assert.True(Near(got.Fx, i.GetProperty("fx").GetDouble(), tol) && Near(got.Fy, i.GetProperty("fy").GetDouble(), tol)
                                && Near(got.Cx, i.GetProperty("cx").GetDouble(), tol) && Near(got.Cy, i.GetProperty("cy").GetDouble(), tol),
                        $"frame {k}: intrinsics {got}");
                    var cal = pkt.Calibration;
                    Assert.NotNull(cal);
                    calibrations.Add(cal!);
                    SameCalibration(cal!, want.GetProperty("calibration"), tol, $"frame {k}");
                }
                Assert.Null(p.Get(TimeSpan.FromSeconds(30)));   // the end of the recording

                var after = v.GetProperty("after_control");
                var control = after.GetProperty("control");
                p.Controls(ControlScope.Calibration).Set(control[0].GetString()!, control[1].GetDouble());
                using (var active = p.ActiveCalibration)
                {
                    Assert.True(Near(active.CanvasProjection()[0], after.GetProperty("active_focal_canvas_px").GetDouble(), tol),
                        $"active canvas focal {active.CanvasProjection()[0]}");
                    Assert.True(Near(active.BaselineM, after.GetProperty("active_baseline_m").GetDouble(), tol), "active baseline");
                }
                // the control moved the pipeline's calibration, not the packets': each still says what it did before it
                for (var k = 0; k < packets.Count; k++)
                {
                    using var again = packets[k].Calibration;
                    SameCalibration(again!, frames[k].GetProperty("calibration"), tol, $"frame {k} after the control");
                }
            }
            finally
            {
                foreach (var c in calibrations) c.Dispose();
                foreach (var k in packets) k.Dispose();
            }
        }
    }
}
