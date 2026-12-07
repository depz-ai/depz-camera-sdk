// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using Depz.Camera.Sdk.Interop;
using Xunit;
using Xunit.Abstractions;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>Parity with the reference: the golden vectors of the processing chain
    /// (contracts/golden, scripts/make_golden.py), compared by the README's tolerance metric
    /// (golden_compare), through the C# binding end to end. The classical cases run here;
    /// the neural ones need a downloaded model and an engine pack (not on the test hosts).</summary>
    public class GoldenTests
    {
        private readonly ITestOutputHelper _out;
        public GoldenTests(ITestOutputHelper output)
        {
            _out = output;
            DepzSdk.Configure(new Settings { CorrectionStore = false, CalibrationWeb = "", Recalibration = RecalibrationMode.Off });
        }

        static Dictionary<string, object?> Manifest() =>
            (Dictionary<string, object?>)Json.Parse(File.ReadAllText(Repo.Contracts("golden", "manifest.json")))!;

        /// <summary>Cases the native SDK is known to fail, each with its exact error (strict).</summary>
        static readonly Dictionary<string, (ErrorCode Code, string Message, string Why)> ExpectedFailures = new()
        {
            // none now (canvas_scaled_sgbm was one until the canvas of n/6c)
        };

        [SkippableTheory]
        [InlineData("sgbm")]
        [InlineData("stereo_bm")]
        [InlineData("canvas_scaled_sgbm")]
        [InlineData("roi_disparity_offset_sgbm")]
        [InlineData("kb4_view_sgbm")]
        [InlineData("varius_v_turned_sgbm")]
        [InlineData("mono_source_rectify")]
        [InlineData("stereo_single_eye_mode")]
        [InlineData("odin_real_rectify")]
        public void A_classical_case_matches_the_reference(string name)
        {
            var manifest = Manifest();
            var c = (Dictionary<string, object?>)((Dictionary<string, object?>)manifest["cases"]!)[name]!;
            var tol = (Dictionary<string, object?>)manifest["tolerance"]!;
            var inf = (Dictionary<string, object?>)c["inference"]!;
            var slug = (string)inf["slug"]!;
            var variant = (string)inf["variant"]!;
            var pipeOpts = (Dictionary<string, object?>)c["pipeline"]!;
            var source = (Dictionary<string, object?>)c["source"]!;
            var clip = source.TryGetValue("sha256", out _) ? Repo.Path_(((string)source["clip"]!).Split('/')) : Repo.SampleMkv;
            var wanted = ((Dictionary<string, object?>)c["frames"]!).ToDictionary(kv => long.Parse(kv.Key, CultureInfo.InvariantCulture),
                kv => (long)((Dictionary<string, object?>)kv.Value!)["pts_us"]!);
            var reference = Npz.Read(Repo.Contracts("golden", (string)c["file"]!));

            var sizes = variant.Split('x').Select(s => int.Parse(s, CultureInfo.InvariantCulture)).ToArray();   // "HxW"
            var config = new PipelineConfig
            {
                Streams = Streams.Raw | Streams.Rectified | (slug == "rectify-only" ? Streams.None : Streams.Disparity | Streams.Depth | Streams.Cloud),
                MaxOutputQueue = 1, OutputDropPolicy = DropPolicy.Block, NoFramesAfterS = null,
                Recalibration = new RecalibrationConfig { Mode = RecalibrationMode.Off, Persist = false, WebCopy = false },
                CanvasSize = slug == "rectify-only" ? (sizes[1], sizes[0]) : ((int, int)?)null,
                DisparityOffsetPx = pipeOpts.TryGetValue("disparity_offset_px", out var off) ? (int)(long)off! : 0,
                Roi = pipeOpts.TryGetValue("roi", out var r) && r is Dictionary<string, object?> roi
                    ? new InferenceRoi(D(roi["x"]), D(roi["y"]), D(roi["w"]), D(roi["h"])) { FrameWidth = (int)(long)roi["frame_width"]! }
                    : null,
            };
            // A model the native SDK cannot build yet: the frames still run without it (the raw
            // eyes are compared), then the test is skipped naming the missing function.
            string? gap = null;
            Inference? model = null;
            if (slug != "rectify-only")
            {
                try { model = DepzInference.BuildInference(slug, variant, (string?)inf.GetValueOrDefault("engine")); }
                catch (DepzException e) when (e.Code == ErrorCode.NotImplemented) { gap = NativeGap.Reason(e); }
            }
            var stages = model == null ? Array.Empty<Stage>() : new Stage[] { new DepthStage(model) };
            var got = new Dictionary<string, Npz.Array>();
            var seen = new Dictionary<long, long>();
            ErrorInfo? stopped = null;
            using (var pipe = new Pipeline(new MkvSource(clip, ReplayMode.EveryFrame, pacePlayback: false), stages, config))
            {
                // a wide-angle case's view window (Python: pipeline.view), before the run
                if (pipeOpts.TryGetValue("view", out var view) && view is Dictionary<string, object?> vw)
                    pipe.Controls(ControlScope.View).SetMany(vw.ToDictionary(kv => kv.Key, kv => kv.Value!));
                pipe.Start();
                foreach (var p in pipe.Frames())
                    using (p)
                    {
                        var idx = p.SourceFrameIdx ?? -1;
                        if (!wanted.ContainsKey(idx)) continue;
                        seen[idx] = p.PtsUs;
                        var f = $"f{idx:000}_";
                        Put(got, f + "raw_left", p.Left);   // a mono source: its one eye (B8)
                        Put(got, f + "raw_right", p.Right);
                        Put(got, f + "rectified_left", p.RectifiedLeft);
                        Put(got, f + "rectified_right", p.RectifiedRight);
                        Put(got, f + "disparity", p.Disparity);
                        Put(got, f + "depth", p.Depth);
                        Put(got, f + "cloud", p.PointCloud);
                    }
                stopped = pipe.LastError;
            }
            model?.Dispose();
            // A strict expected failure: the case must stop with exactly its error; no error, or
            // another one, fails the test (then the entry goes, or the new error is looked at).
            if (ExpectedFailures.TryGetValue(name, out var xf))
            {
                Assert.True(stopped != null, $"{name} no longer stops: remove it from ExpectedFailures");
                Assert.Equal((xf.Code, xf.Message), (stopped!.Code, stopped.Message));
                throw new SkipException($"expected failure ({xf.Why}): {stopped.Code.Value()}: {stopped.Message}");
            }
            Assert.Equal(wanted.OrderBy(k => k.Key), seen.OrderBy(k => k.Key));

            // No rectified canvas from the native pipeline (the Postprocessor, n/6c): what comes
            // after rectification (disparity, depth, cloud) is not on the reference's canvas, so it
            // is not compared - the test is skipped by that name after the raw eyes are.
            var rectifiedWanted = (config.Streams ?? Streams.None).HasFlag(Streams.Rectified);
            var noCanvas = rectifiedWanted && !got.Keys.Any(k => k.Contains("_rectified_"));
            if (noCanvas) gap ??= "native SDK: no rectified canvas yet (the Postprocessor, n/6c)";
            var failures = new List<string>();
            var missing = new List<string>();
            foreach (var kv in reference)
            {
                var stage = kv.Key.Split('_')[1];
                if (noCanvas && stage != "raw") { missing.Add(kv.Key); continue; }
                if (!got.TryGetValue(kv.Key, out var cand)) { missing.Add(kv.Key); continue; }
                cand = Crop(cand, kv.Value, c);
                var verdict = Compare(stage, kv.Value, cand, (Dictionary<string, object?>)tol[stage]!);
                _out.WriteLine($"{name} {kv.Key}: {verdict ?? "ok"}");
                if (verdict != null) failures.Add($"{kv.Key}: {verdict}");
            }
            Assert.True(failures.Count == 0, string.Join("\n", failures));
            Assert.True(got.Keys.Any(k => k.Contains("_raw_")), "no raw eye compared");
            // What the native SDK did not produce: a skip only when it says why (a model it cannot
            // build), or when no stage after the raw eyes ran at all (no rectification yet).
            if (missing.Count > 0 && gap != null)
                throw new SkipException(gap +
                                        $"; compared {got.Count} raw arrays, not produced: {string.Join(", ", missing)}");
            Assert.True(missing.Count == 0, "not produced: " + string.Join(", ", missing));
        }

        static double D(object? o) => Convert.ToDouble(o, CultureInfo.InvariantCulture);

        static void Put(Dictionary<string, Npz.Array> got, string key, ImageView? v)
        {
            if (v == null) return;
            var ch = v.Channels;
            var shape = ch == 1 ? new[] { v.Height, v.Width } : new[] { v.Height, v.Width, ch };
            got[key] = new Npz.Array(v.Format == PixelFormat.Bgr8 ? "u1" : "f4", shape, v.ToArray());
        }

        /// <summary>The valid region of the canvas (canvas_layout: padding and the region's
        /// margin removed), when the candidate is the whole canvas.</summary>
        static Npz.Array Crop(Npz.Array a, Npz.Array reference, Dictionary<string, object?> c)
        {
            if (a.Shape.SequenceEqual(reference.Shape)) return a;
            if (!c.TryGetValue("canvas_layout", out var l) || l is not Dictionary<string, object?> layout) return a;
            var x0 = (int)(long)layout["pad_x"]! + (int)(long)layout["frame_x"]!;
            var y0 = (int)(long)layout["pad_y"]! + (int)(long)layout["frame_y"]!;
            var h = reference.Shape[0];
            var w = reference.Shape[1];
            if (y0 + h > a.Shape[0] || x0 + w > a.Shape[1]) return a;
            var px = a.Bytes.Length / (a.Shape[0] * a.Shape[1]);
            var outb = new byte[h * w * px];
            for (var y = 0; y < h; y++)
                Buffer.BlockCopy(a.Bytes, ((y0 + y) * a.Shape[1] + x0) * px, outb, y * w * px, w * px);
            var shape = (int[])a.Shape.Clone();
            shape[0] = h;
            shape[1] = w;
            return new Npz.Array(a.Dtype, shape, outb);
        }

        /// <summary>golden_compare (contracts/golden/README.md, "The tolerance metric");
        /// null when it passes, else why not.</summary>
        internal static string? Compare(string stage, Npz.Array r, Npz.Array c, Dictionary<string, object?> tol)
        {
            if (r.Dtype != c.Dtype || !r.Shape.SequenceEqual(c.Shape))
                return $"dtype/shape {c.Dtype} {string.Join("x", c.Shape)} != {r.Dtype} {string.Join("x", r.Shape)}";
            var rv = r.Values();
            var cv = c.Values();
            var ch = r.Shape.Length == 3 ? r.Shape[2] : 1;
            var n = rv.Length / ch;
            for (var i = 0; i < rv.Length; i++)
            {
                var nanOk = stage == "disparity";
                if ((double.IsNaN(rv[i]) && !nanOk) || (double.IsNaN(cv[i]) && !nanOk) || double.IsInfinity(rv[i]) || double.IsInfinity(cv[i]))
                    return $"non-finite value at {i}";
            }
            bool Valid(double[] v, int p) => stage switch
            {
                "disparity" => !double.IsNaN(v[p]) && v[p] > 0.1,
                "depth" => !double.IsNaN(v[p]) && v[p] > 0,
                "cloud" => v[p * 3 + 2] > 0,
                _ => true,
            };
            var maskR = new bool[n];
            var maskC = new bool[n];
            int inter = 0, union = 0;
            for (var p = 0; p < n; p++)
            {
                maskR[p] = Valid(rv, p);
                maskC[p] = Valid(cv, p);
                if (maskR[p] && maskC[p]) inter++;
                if (maskR[p] || maskC[p]) union++;
            }
            if (tol.TryGetValue("valid_iou", out var iouT))
            {
                var iou = union == 0 ? 1.0 : (double)inter / union;
                if (iou < D(iouT)) return $"valid_iou {iou:F4} < {D(iouT)}";
            }
            var maxAbs = tol.TryGetValue("max_abs", out var ma) ? D(ma) : double.NaN;
            var maxRel = tol.TryGetValue("max_rel", out var mr) ? D(mr) : double.NaN;
            int compared = 0, bad = 0;
            for (var p = 0; p < n; p++)
            {
                if (!(maskR[p] && maskC[p])) continue;
                compared++;
                var worst = 0.0;
                for (var k = 0; k < ch; k++)
                {
                    var a = rv[p * ch + k];
                    var b = cv[p * ch + k];
                    var d = double.IsNaN(maxRel) ? Math.Abs(b - a) : Math.Abs(b - a) / Math.Abs(a);
                    worst = Math.Max(worst, d);
                }
                if (worst > (double.IsNaN(maxRel) ? maxAbs : maxRel)) bad++;
            }
            var frac = compared == 0 ? 0.0 : (double)bad / compared;
            return frac <= D(tol["bad_fraction"]) ? null : $"bad_fraction {frac:F5} > {D(tol["bad_fraction"])} ({bad} of {compared})";
        }
    }

    /// <summary>NumPy .npz (a zip of .npy, format 1.0, little-endian, C order).</summary>
    internal static class Npz
    {
        internal sealed class Array
        {
            public Array(string dtype, int[] shape, byte[] bytes) { Dtype = dtype; Shape = shape; Bytes = bytes; }
            public string Dtype { get; }
            public int[] Shape { get; }
            public byte[] Bytes { get; }

            public double[] Values()
            {
                if (Dtype == "u1") return Bytes.Select(b => (double)b).ToArray();
                if (Dtype == "f4")
                {
                    var v = new double[Bytes.Length / 4];
                    for (var i = 0; i < v.Length; i++) v[i] = BitConverter.ToSingle(Bytes, i * 4);
                    return v;
                }
                throw new NotSupportedException(Dtype);
            }
        }

        public static Dictionary<string, Array> Read(string path)
        {
            var result = new Dictionary<string, Array>();
            using var zip = ZipFile.OpenRead(path);
            foreach (var e in zip.Entries)
            {
                using var s = e.Open();
                using var ms = new MemoryStream();
                s.CopyTo(ms);
                var b = ms.ToArray();
                if (b[0] != 0x93 || Encoding.ASCII.GetString(b, 1, 5) != "NUMPY") throw new InvalidDataException(e.FullName);
                int hlen, start;
                if (b[6] == 1) { hlen = BitConverter.ToUInt16(b, 8); start = 10; }
                else { hlen = (int)BitConverter.ToUInt32(b, 8); start = 12; }
                var header = Encoding.ASCII.GetString(b, start, hlen);
                var descr = Regex.Match(header, @"'descr':\s*'([<|>])(\w+)'");
                if (descr.Groups[1].Value == ">") throw new NotSupportedException("big-endian");
                if (header.Contains("'fortran_order': True")) throw new NotSupportedException("fortran order");
                var shape = Regex.Match(header, @"'shape':\s*\(([^)]*)\)").Groups[1].Value
                    .Split(new[] { ',' }, StringSplitOptions.RemoveEmptyEntries).Select(x => int.Parse(x.Trim(), CultureInfo.InvariantCulture)).ToArray();
                var data = new byte[b.Length - start - hlen];
                Buffer.BlockCopy(b, start + hlen, data, 0, data.Length);
                result[e.FullName.EndsWith(".npy") ? e.FullName.Substring(0, e.FullName.Length - 4) : e.FullName] =
                    new Array(descr.Groups[2].Value, shape, data);
            }
            return result;
        }
    }
}
