// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text.Json;
using Depz.Camera.Sdk.Native;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>The view window of a wide-angle calibration (Python: ViewGeometry, ViewRequest,
    /// FramePacket.view; C: depz/base/view.h) against contracts/view/view_vectors.json: the c_abi
    /// section (the canvas options' view fields, the refusals) and, per case and window, the solved
    /// window, the figures, the mask, the outline, the rays of the sampled pixels and their pixels back,
    /// and the ranges (as the Swift binding's ViewTests).</summary>
    public class ViewTests
    {
        static readonly JsonElement Vectors =
            JsonDocument.Parse(File.ReadAllText(Repo.Contracts("view", "view_vectors.json"))).RootElement;

        static readonly Dictionary<string, string> Wires = Load();

        static Dictionary<string, string> Load()
        {
            var w = new Dictionary<string, string>();
            using var doc = JsonDocument.Parse(File.ReadAllText(Repo.Contracts("calibration", "sdk_json_vectors.json")));
            foreach (var c in doc.RootElement.GetProperty("cases").EnumerateArray())
                if (c.TryGetProperty("case", out var n) && c.TryGetProperty("wire", out var wire))
                    w[n.GetString()!] = wire.GetRawText();
            return w;
        }

        static ErrorCode? CodeOf(Action call)
        {
            try { call(); return null; }
            catch (DepzException e) { return e.Code; }
        }

        static string Name(ErrorCode? c) => c?.Value() ?? "no error";

        static string Name(int status) => status == NativeMethods.DEPZ_OK ? "ok" : ((ErrorCode)status).Value();

        static JsonElement? Get(JsonElement e, string key) =>
            e.ValueKind == JsonValueKind.Object && e.TryGetProperty(key, out var v) && v.ValueKind != JsonValueKind.Null ? v : null;

        static bool IsNull(JsonElement e) => e.ValueKind == JsonValueKind.Null;

        static double Num(JsonElement? v) =>
            v is not JsonElement e ? double.NaN
            : e.ValueKind == JsonValueKind.String ? (e.GetString() == "nan" ? double.NaN : double.Parse(e.GetString()!, System.Globalization.CultureInfo.InvariantCulture))
            : e.ValueKind == JsonValueKind.Number ? e.GetDouble() : double.NaN;

        static bool Near(double want, double got, double rel) => Math.Abs(got - want) <= rel * Math.Max(1.0, Math.Abs(want));

        /// <summary>The calibration of a case (its own wire, or the calibration vectors' case of that name).</summary>
        static Calibration CalibrationOf(JsonElement c)
        {
            if (Get(c, "wire") is JsonElement wire) return Calibration.FromJson(wire.GetRawText());
            var name = c.GetProperty("case").GetString()!;
            return Calibration.FromJson(Wires.TryGetValue(name, out var w) ? w : throw new InvalidOperationException($"no wire for {name}"));
        }

        static (int W, int H)? CanvasOf(JsonElement e) =>
            Get(e, "canvas") is JsonElement a && a.GetArrayLength() == 2 ? (a[0].GetInt32(), a[1].GetInt32()) : null;

        static string ProjectionName(int p) =>
            p == 0 ? "auto" : p - 1 < ViewGeometry.Projections.Length ? ViewGeometry.Projections[p - 1] : "fisheye";

        /// <summary>depz_calibration_with_canvas of a c_abi entry's options, as written (struct_size, view_* as given).</summary>
        static unsafe int RawCanvas(Calibration cal, JsonElement e)
        {
            depz_canvas_options_t o;
            NativeMethods.depz_canvas_options_init(&o);
            var (w, h) = CanvasOf(e)!.Value;
            o.canvas_width = w;
            o.canvas_height = h;
            if (Get(e, "struct_size")?.GetString() == "before view_set")
                o.struct_size = (uint)Marshal.OffsetOf<depz_canvas_options_t>(nameof(depz_canvas_options_t.view_set));
            if (Get(e, "view") is JsonElement v)
            {
                o.view_set = v.GetProperty("view_set").GetInt32();
                o.view_projection = v.GetProperty("view_projection").GetInt32();
                o.view_coverage = Num(Get(v, "view_coverage"));
                o.view_azimuth_deg = Num(Get(v, "view_azimuth_deg"));
                o.view_elevation_deg = Num(Get(v, "view_elevation_deg"));
            }
            var st = NativeMethods.depz_calibration_with_canvas(cal.Handle, &o, out var made);
            made.Dispose();
            return st;
        }

        static ViewRequest RequestOf(JsonElement v) =>
            new ViewRequest(Num(Get(v, "view_coverage")), Num(Get(v, "view_azimuth_deg")), Num(Get(v, "view_elevation_deg")),
                ProjectionName(v.GetProperty("view_projection").GetInt32()));

        static IEnumerable<string> WindowProblems(string what, ViewGeometry g, JsonElement w)
        {
            if (g.Projection != Get(w, "projection")?.GetString() || g.Window.Projection != g.Projection)
                yield return $"{what}: projection {g.Projection}";
            foreach (var (k, got) in new[] { ("theta0", g.Window.Theta0), ("phi0", g.Window.Phi0), ("pitch", g.Window.Pitch),
                         ("h_rad", g.Window.HRad), ("v_rad", g.Window.VRad) })
                if (!Near(Num(Get(w, k)), got, 1e-9)) yield return $"{what}: {k} {got}, the reference's {Num(Get(w, k))}";
            // the whole window and the images' place in it (a region's; else the images, 0, 0)
            foreach (var (k, got) in new[] { ("frame_width", g.Window.FrameWidth), ("frame_height", g.Window.FrameHeight),
                         ("x0", g.Window.X0), ("y0", g.Window.Y0) })
                if (Get(w, k) is not JsonElement e) yield return $"{what}: the vector has no {k}";
                else if (e.GetInt32() != got) yield return $"{what}: {k} {got}, the reference's {e.GetInt32()}";
        }

        [Fact]
        public void The_C_ABI_numbers_are_the_bindings_projections()
        {
            var c = Vectors.GetProperty("c_abi");
            var n = 0;
            foreach (var p in c.GetProperty("projection_numbers").EnumerateObject())
            {
                if (p.Name == "auto")
                {
                    Assert.Equal(NativeMethods.DEPZ_VIEW_AUTO, p.Value.GetInt32());
                    Assert.Equal(NativeMethods.DEPZ_VIEW_AUTO, new ViewRequest().NativeProjection);
                }
                else
                {
                    Assert.Equal(p.Value.GetInt32(), Array.IndexOf(ViewGeometry.Projections, p.Name) + 1);
                    Assert.Equal(p.Value.GetInt32(), new ViewRequest(projection: p.Name).NativeProjection);
                }
                n++;
            }
            Assert.Equal(5, n);
            Assert.Equal(NativeMethods.DEPZ_VIEW_DEPTH_Z, c.GetProperty("depth_kind_numbers").GetProperty("z").GetInt32());
            Assert.Equal(NativeMethods.DEPZ_VIEW_DEPTH_RANGE, c.GetProperty("depth_kind_numbers").GetProperty("range").GetInt32());
        }

        [Fact]
        public void The_canvas_options_view_fields()
        {
            var bad = new List<string>();
            var n = 0;
            foreach (var e in Vectors.GetProperty("c_abi").GetProperty("canvas_options").EnumerateArray())
            {
                var what = e.GetProperty("what").GetString()!;
                using var cal = CalibrationOf(e);
                // as written: view_set 0, an older program's struct, the window asked for
                var st = RawCanvas(cal, e);
                if (st != NativeMethods.DEPZ_OK) bad.Add($"{what}: depz_calibration_with_canvas {Name(st)}");
                // the binding's request: view_set 1 is a ViewRequest, otherwise none
                var request = Get(e, "view") is JsonElement v && v.GetProperty("view_set").GetInt32() == 1 ? RequestOf(v) : null;
                var (cw, ch) = CanvasOf(e)!.Value;
                using var k = cal.WithCanvas(cw, ch, view: request);
                var g = k.View();
                if (Get(e, "window") is JsonElement w)
                {
                    if (g == null) { bad.Add($"{what}: no view window"); continue; }
                    if (!k.CanvasLayout().IsView) bad.Add($"{what}: the layout is not a view");
                    bad.AddRange(WindowProblems(what, g, w));
                    if (CodeOf(() => k.CanvasProjection(Eye.Left)) != ErrorCode.Unavailable)
                        bad.Add($"{what}: a view window has a projection matrix");
                }
                else
                {
                    if (g != null) bad.Add($"{what}: a pinhole canvas has a view window");
                    if (k.CanvasLayout().IsView) bad.Add($"{what}: a pinhole layout is a view");
                }
                n++;
            }
            Assert.True(bad.Count == 0, string.Join("\n", bad));
            Assert.True(n > 0);
        }

        [Fact]
        public unsafe void The_refusals()
        {
            var bad = new List<string>();
            var n = 0;
            foreach (var e in Vectors.GetProperty("c_abi").GetProperty("refusals").EnumerateArray())
            {
                var what = e.GetProperty("what").GetString()!;
                var code = e.GetProperty("code").GetString()!;
                var call = e.GetProperty("c").GetString()!;
                if (call.StartsWith("depz_controls_count") || call == "depz_frame_view") continue;   // a pipeline's: below
                using var cal = CalibrationOf(e);
                var canvas = CanvasOf(e);
                switch (call)
                {
                    case "depz_calibration_with_canvas":
                    {
                        var st = RawCanvas(cal, e);
                        if (Name(st) != code) bad.Add($"{what}: status {Name(st)}, the reference's {code}");
                        // the binding refuses what the request cannot hold before the library sees it
                        var got = CodeOf(() => { using var _ = cal.WithCanvas(canvas!.Value.W, canvas.Value.H, view: RequestOf(e.GetProperty("view"))); });
                        if (Name(got) != code) bad.Add($"{what}: the binding gives {Name(got)}");
                        break;
                    }
                    case "depz_calibration_view":
                        if (canvas.HasValue)
                        {
                            var cv = canvas.Value;
                            using var k = cal.WithCanvas(cv.W, cv.H);
                            if (code != "unavailable" || k.View() != null) bad.Add($"{what}: a view window");
                        }
                        else
                        {
                            var got = CodeOf(() => cal.View());
                            if (Name(got) != code) bad.Add($"{what}: {Name(got)}");
                        }
                        break;
                    case "depz_calibration_view_mask":
                    {
                        using var k = cal.WithCanvas(canvas!.Value.W, canvas.Value.H);
                        nuint needed = 0;
                        if (NativeMethods.depz_calibration_view_mask(k.Handle, null, 0, &needed) != NativeMethods.DEPZ_OK) bad.Add($"{what}: the size asked");
                        if ((long)needed != (long)canvas.Value.W * canvas.Value.H) bad.Add($"{what}: needed {needed}");
                        var buf = new byte[(int)needed];
                        nuint again = 0;
                        int st;
                        fixed (byte* p = buf) st = NativeMethods.depz_calibration_view_mask(k.Handle, p, needed - 1, &again);
                        if (Name(st) != code || again != needed) bad.Add($"{what}: {Name(st)}, needed {again}");
                        if (k.View()?.Mask.Length != (int)needed) bad.Add($"{what}: the binding's mask");
                        break;
                    }
                    case "depz_view_disparity_to_range":
                    {
                        using var k = cal.WithCanvas(canvas!.Value.W, canvas.Value.H);
                        var g = k.View() ?? throw new InvalidOperationException($"{what}: no view window");
                        var got = CodeOf(() => g.DisparityToRange(3, g.Width / 2.0, g.Height / 2.0));
                        if (Name(got) != code) bad.Add($"{what}: {Name(got)}");
                        break;
                    }
                    default:
                        bad.Add($"a refusal this test does not know: {call}");
                        break;
                }
                n++;
            }
            // the request's own refusals (Python: ViewRequest)
            Assert.Equal(ErrorCode.InvalidArgument, CodeOf(() => new ViewRequest(projection: "fisheye")));
            Assert.Equal(ErrorCode.InvalidArgument, CodeOf(() => new ViewRequest(azimuthDeg: double.NaN)));
            Assert.Equal(ErrorCode.InvalidArgument, CodeOf(() => new ViewRequest(coverage: double.PositiveInfinity)));
            Assert.Equal(1.0, new ViewRequest(coverage: 1.5).Coverage);
            Assert.Equal(0.0, new ViewRequest(coverage: -0.5).Coverage);
            Assert.True(bad.Count == 0, string.Join("\n", bad));
            Assert.True(n > 0);
        }

        [Fact]
        public void View_direction_of_raw()
        {
            // c_abi "view_direction_of_raw" (Calibration.ViewDirectionOfRaw): per calibration, raw pixels of an eye
            var bad = new List<string>();
            var n = 0;
            foreach (var c in Vectors.GetProperty("c_abi").GetProperty("view_direction_of_raw").EnumerateArray())
            {
                using var cal = CalibrationOf(c);
                foreach (var e in c.GetProperty("points").EnumerateArray())
                {
                    var eye = e.GetProperty("eye").GetString() == "right" ? Eye.Right : Eye.Left;
                    var what = $"{c.GetProperty("case").GetString()} {e.GetRawText()}";
                    var got = cal.ViewDirectionOfRaw(Num(Get(e, "x")), Num(Get(e, "y")), eye);
                    if (got is null) { bad.Add($"{what}: null"); continue; }
                    var (az, el) = got.Value;
                    double wa = Num(Get(e, "azimuth_deg")), we = Num(Get(e, "elevation_deg"));
                    if (double.IsNaN(wa) ? !(double.IsNaN(az) && double.IsNaN(el)) : !(Near(wa, az, 1e-7) && Near(we, el, 1e-7)))
                        bad.Add($"{what}: got {az}, {el}");
                    n++;
                }
                if (CodeOf(() => cal.ViewDirectionOfRaw(double.NaN, 10.0)) != ErrorCode.InvalidArgument)
                    bad.Add($"{c.GetProperty("case").GetString()}: x NaN");
            }
            Assert.True(bad.Count == 0, string.Join("\n", bad));
            Assert.True(n > 0);
            using var pinhole = Calibration.FromJson(Wires["opencv8_stereo"]);
            Assert.Null(pinhole.ViewDirectionOfRaw(10.0, 10.0));
        }

        [Fact]
        public void View_coverage_and_the_turn_ranges()
        {
            // c_abi "view_coverage" (Calibration.ViewCoverage) and the figures' ranges (ViewGeometry.AzimuthRangeDeg)
            // and model reach (ModelReachDeg, PastModelReach)
            var bad = new List<string>();
            var n = 0;
            var past = 0;
            foreach (var e in Vectors.GetProperty("c_abi").GetProperty("view_coverage").EnumerateArray())
            {
                using var cal = CalibrationOf(e);
                var cv = e.GetProperty("canvas");
                var got = cal.ViewCoverage(Num(Get(e, "h_fov_deg")), cv[0].GetInt32(), cv[1].GetInt32(),
                    Num(Get(e, "azimuth_deg")), Num(Get(e, "elevation_deg")));
                var what = $"{e.GetProperty("case").GetString()} {Num(Get(e, "h_fov_deg"))}";
                if (got is not double g || !Near(Num(Get(e, "coverage")), g, 1e-9)) bad.Add($"{what}: coverage {got}");
                if (CodeOf(() => cal.ViewCoverage(0.0, 640, 384)) != ErrorCode.InvalidArgument) bad.Add($"{what}: width 0");
                if (CodeOf(() => cal.ViewCoverage(60.0, 0, 384)) != ErrorCode.InvalidArgument) bad.Add($"{what}: canvas of no pixels");
                if (CodeOf(() => cal.ViewCoverage(60.0, 640, 384, double.NaN)) != ErrorCode.InvalidArgument) bad.Add($"{what}: direction not finite");
                n++;
            }
            Assert.True(n > 0);
            foreach (var cs in Vectors.GetProperty("cases").EnumerateArray())
            {
                using var cal = CalibrationOf(cs);
                foreach (var w in cs.GetProperty("windows").EnumerateArray())
                {
                    var what = $"{cs.GetProperty("case").GetString()}: {w.GetProperty("what").GetString()}";
                    var q = w.GetProperty("request");
                    var (cw, ch) = CanvasOf(w)!.Value;
                    using var k = cal.WithCanvas(cw, ch, rightShiftPx: w.GetProperty("right_shift_px").GetInt32(),
                        view: new ViewRequest(Num(Get(q, "coverage")), Num(Get(q, "azimuth_deg")), Num(Get(q, "elevation_deg")),
                            q.GetProperty("projection").GetString()!));
                    var g = k.View()!;
                    var fig = w.GetProperty("figures");
                    var az = fig.GetProperty("azimuth_range_deg");
                    var el = fig.GetProperty("elevation_range_deg");
                    if (!Near(Num(az[0]), g.AzimuthRangeDeg.Min, 1e-9) || !Near(Num(az[1]), g.AzimuthRangeDeg.Max, 1e-9)) bad.Add($"{what}: azimuth range {g.AzimuthRangeDeg}");
                    if (!Near(Num(el[0]), g.ElevationRangeDeg.Min, 1e-9) || !Near(Num(el[1]), g.ElevationRangeDeg.Max, 1e-9)) bad.Add($"{what}: elevation range {g.ElevationRangeDeg}");
                    // the fold guard: where a lens model turns back (null: none), whether the window goes past it
                    var reach = fig.GetProperty("model_reach_deg");
                    if (reach.ValueKind == JsonValueKind.Null ? g.ModelReachDeg is not null
                        : g.ModelReachDeg is not double r || !Near(reach.GetDouble(), r, 1e-9)) bad.Add($"{what}: model reach {g.ModelReachDeg}");
                    if (g.PastModelReach != fig.GetProperty("past_model_reach").GetBoolean()) bad.Add($"{what}: past model reach {g.PastModelReach}");
                    if (g.PastModelReach) past++;
                }
            }
            Assert.True(bad.Count == 0, string.Join("\n", bad));
            Assert.True(past > 0);
        }

        [Fact]
        public void A_pinhole_pipelines_frames_have_no_view_and_no_view_scope()
        {
            // c_abi refusals "depz_frame_view" (FramePacket.View is null) and the view scope (not_found)
            using var p = new Pipeline(new MkvSource(Repo.SampleMkv, ReplayMode.EveryFrame, pacePlayback: false), Array.Empty<Stage>(),
                new PipelineConfig
                {
                    Streams = Streams.Raw | Streams.Rectified, OutputDropPolicy = DropPolicy.Block,
                    Recalibration = new RecalibrationConfig { Mode = RecalibrationMode.Off, Persist = false, WebCopy = false },
                });
            p.Start();
            try
            {
                using var f = p.Get(TimeSpan.FromSeconds(30)) ?? throw new InvalidOperationException("no frame");
                Assert.Null(f.View);
                Assert.Equal(ErrorCode.NotFound, CodeOf(() => p.Controls(ControlScope.View).List()));
            }
            finally { p.Stop(); }
        }

        [Fact]
        public void The_windows_formulas_and_figures()
        {
            var bad = new List<string>();
            int windows = 0, points = 0;
            foreach (var cs in Vectors.GetProperty("cases").EnumerateArray())
            {
                using var cal = CalibrationOf(cs);
                var stereo = cs.GetProperty("stereo").GetBoolean();
                foreach (var w in cs.GetProperty("windows").EnumerateArray())
                {
                    var what = $"{cs.GetProperty("case").GetString()}: {w.GetProperty("what").GetString()}";
                    var q = w.GetProperty("request");
                    var (cw, ch) = CanvasOf(w)!.Value;
                    var shift = w.GetProperty("right_shift_px").GetInt32();
                    using var k = cal.WithCanvas(cw, ch, rightShiftPx: shift,
                        view: new ViewRequest(Num(Get(q, "coverage")), Num(Get(q, "azimuth_deg")), Num(Get(q, "elevation_deg")),
                            q.GetProperty("projection").GetString()!));
                    var g = k.View();
                    if (g == null) { bad.Add($"{what}: no view window"); continue; }
                    var win = w.GetProperty("window");
                    var fig = w.GetProperty("figures");
                    bad.AddRange(WindowProblems(what, g, win));
                    if (g.Width != cw || g.Height != ch) bad.Add($"{what}: canvas {g.Width}x{g.Height}");
                    if (g.IsStereo != stereo || g.Window.Stereo != stereo) bad.Add($"{what}: stereo {g.IsStereo}");
                    if (g.DepthKind != Get(win, "depth_kind")?.GetString() || g.Window.DepthKind != g.DepthKind) bad.Add($"{what}: depth kind {g.DepthKind}");
                    if (g.RightShiftPx != shift) bad.Add($"{what}: right shift {g.RightShiftPx}");
                    if (g.EdgeWarning != fig.GetProperty("edge_warning").GetBoolean()) bad.Add($"{what}: edge warning {g.EdgeWarning}");
                    if (!Near(Num(Get(win, "coverage")), g.Coverage, 1e-9)) bad.Add($"{what}: coverage {g.Coverage}");
                    if (!Near(Num(Get(win, "theta0")) * 180 / Math.PI, g.AzimuthDeg, 1e-9)) bad.Add($"{what}: azimuth {g.AzimuthDeg}");
                    if (!Near(Num(Get(win, "phi0")) * 180 / Math.PI, g.ElevationDeg, 1e-9)) bad.Add($"{what}: elevation {g.ElevationDeg}");
                    if (!Near(Num(Get(win, "cx")), g.Window.Cx, 1e-9) || !Near(Num(Get(win, "cy")), g.Window.Cy, 1e-9))
                        bad.Add($"{what}: centre {g.Window.Cx}, {g.Window.Cy}");
                    foreach (var (key, got) in new[] { ("h_fov_deg", g.HFovDeg), ("v_fov_deg", g.VFovDeg), ("d_fov_deg", g.DFovDeg), ("px_per_deg", g.PxPerDeg) })
                        if (!Near(Num(Get(fig, key)), got, 1e-9)) bad.Add($"{what}: {key} {got}, the reference's {Num(Get(fig, key))}");
                    if (!Near(Num(Get(fig, "lens_px_per_deg")), g.LensPxPerDeg, 1e-3)) bad.Add($"{what}: lens_px_per_deg {g.LensPxPerDeg}");
                    if (!Near(Num(Get(fig, "valid_fraction")), g.ValidFraction, 1e-3)) bad.Add($"{what}: valid_fraction {g.ValidFraction}");
                    if (Get(fig, "edge_accuracy") == null)
                    {
                        if (g.EdgeAccuracy != null) bad.Add($"{what}: a mono window's edge accuracy");
                    }
                    else if (!Near(Num(Get(fig, "edge_accuracy")), g.EdgeAccuracy ?? double.NaN, 1e-6)) bad.Add($"{what}: edge_accuracy {g.EdgeAccuracy}");
                    if (stereo ? !Near(Num(Get(cs, "baseline_m")), g.BaselineM, 1e-9) : !double.IsNaN(g.BaselineM)) bad.Add($"{what}: baseline {g.BaselineM}");
                    // the mask: its pixels in all and at the samples
                    if (g.Mask.Length != g.Width * g.Height) bad.Add($"{what}: mask of {g.Mask.Length}");
                    double count = g.Mask.Sum(b => (int)b), wantCount = Num(Get(w, "mask_count"));
                    if (Math.Abs(count - wantCount) > 1e-3 * wantCount + 1) bad.Add($"{what}: mask {count} of {wantCount}");
                    // the outline: every 8th point (float32)
                    if (g.OutlineLeftPx.Count != w.GetProperty("outline_points").GetInt32()) bad.Add($"{what}: outline of {g.OutlineLeftPx.Count}");
                    var oi = 0;
                    foreach (var pt in w.GetProperty("outline_left_px").EnumerateArray())
                    {
                        if (8 * oi < g.OutlineLeftPx.Count)
                        {
                            var got = g.OutlineLeftPx[8 * oi];
                            foreach (var (d, gv) in new[] { (0, (double)got.X), (1, (double)got.Y) })
                            {
                                if (IsNull(pt[d])) { if (!double.IsNaN(gv)) bad.Add($"{what}: outline {oi} {gv}, the reference's NaN"); }
                                else if (!Near(Num(pt[d]), gv, 1e-5)) bad.Add($"{what}: outline {oi} {gv}, the reference's {Num(pt[d])}");
                            }
                        }
                        oi++;
                    }
                    if (g.EyeSize.Width <= 0 || g.EyeSize.Height <= 0) bad.Add($"{what}: eye size {g.EyeSize}");
                    // rays, and back; the ranges
                    var rays = w.GetProperty("rays");
                    var back = w.GetProperty("ray_to_pixel");
                    var mask = w.GetProperty("mask");
                    var depths = Get(w, "disparity_to_depth")?.EnumerateArray().ToArray() ?? Array.Empty<JsonElement>();
                    var i = 0;
                    foreach (var row in w.GetProperty("rows").EnumerateArray())
                    foreach (var col in w.GetProperty("columns").EnumerateArray())
                    {
                        double u = Num(col), v = Num(row);
                        var ray = g.PixelToRay(u, v);
                        var want = rays[i];
                        foreach (var (d, got) in new[] { (0, ray.X), (1, ray.Y), (2, ray.Z) })
                            if (!(Math.Abs(got - Num(want[d])) <= 1e-9)) bad.Add($"{what}: ray {i}[{d}] {got}, the reference's {Num(want[d])}");
                        var px = g.RayToPixel(ray);
                        var b = back[i];
                        if (IsNull(b[0])) { if (px != null) bad.Add($"{what}: back {i} reached"); }
                        else if (px is (double pu, double pv))
                        {
                            double bu = Num(b[0]), bv = Num(b[1]);
                            if (!(Math.Abs(pu - bu) <= 1e-9 * Math.Max(1, Math.Abs(pu)) + 1e-9) || !(Math.Abs(pv - bv) <= 1e-9 * Math.Max(1, Math.Abs(pv)) + 1e-9))
                                bad.Add($"{what}: back {i} ({pu}, {pv}), the reference's ({bu}, {bv})");
                        }
                        else bad.Add($"{what}: back {i} not reached");
                        var m = g.Mask[(int)v * g.Width + (int)u] != 0;
                        if (m != mask[i].GetBoolean()) bad.Add($"{what}: mask {i} {m}");
                        foreach (var dd in depths)
                        {
                            var r = g.DisparityToRange(Num(Get(dd, "disparity")), u, v);
                            var wr = dd.GetProperty("formula_range")[i];
                            if (IsNull(wr)) { if (!double.IsNaN(r)) bad.Add($"{what}: range {i} {r}, the reference's NaN"); }
                            else if (!Near(Num(wr), r, 1e-9)) bad.Add($"{what}: range {i} d {Num(Get(dd, "disparity"))} {r}, the reference's {Num(wr)}");
                        }
                        i++;
                        points++;
                    }
                    if (!stereo && CodeOf(() => g.DisparityToRange(3, g.Window.Cx, g.Window.Cy)) != ErrorCode.Unavailable)
                        bad.Add($"{what}: a mono window's range");
                    windows++;
                }
            }
            Assert.True(bad.Count == 0, $"{bad.Count} mismatches:\n{string.Join("\n", bad.Take(40))}");
            Assert.True(windows > 0 && points > 0, $"{windows} windows, {points} points");
        }
    }
}
