// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json;
using Xunit;
using Xunit.Abstractions;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>PlanRegion over depz_plan_region against contracts/region/region_cases.json (the parity
    /// family region, as the Rust binding's tests/region.rs runs it): the groups' rectangles (their
    /// snapped region, its pixels and the model input), the whole frame of landscape and portrait eyes;
    /// the statuses' ids (1, refused_wide_angle, retired); the errors. The Rockchip engines' cases need a
    /// Rockchip board: not run here.</summary>
    public class RegionPlanTests
    {
        private readonly ITestOutputHelper _out;
        public RegionPlanTests(ITestOutputHelper output) { _out = output; }

        static JsonElement Json(string name) =>
            JsonDocument.Parse(File.ReadAllText(Repo.Contracts("region", name))).RootElement;

        static string Snake(RegionStatus s) => string.Concat(s.ToString().Select((c, i) =>
            i > 0 && char.IsUpper(c) ? "_" + char.ToLowerInvariant(c) : char.ToLowerInvariant(c).ToString()));

        static (int, int) Eye(JsonElement v) => (v[0].GetInt32(), v[1].GetInt32());

        static string? Engine(JsonElement v) => v.ValueKind == JsonValueKind.String ? v.GetString() : null;

        static bool Rockchip(string? engine) => engine != null && engine.StartsWith("rknn", StringComparison.Ordinal);

        // the case's form: [x, y, w, h, px x, y, w, h, input H, W] (parity_region.cpp case_of)
        static string CaseOf(RegionPlan p, int frameH)
        {
            if (p.Region is not { } r) return "null";
            int fw = r.FrameWidth, fh = frameH;
            int Round(double v) => (int)Math.Round(v, MidpointRounding.ToEven);
            var x = Math.Min(Math.Max(Round(r.X * fw), 0), fw - 1);
            var y = Math.Min(Math.Max(Round(r.Y * fh), 0), fh - 1);
            var w = Math.Min(Math.Max(Round(r.W * fw), 1), fw - x);
            var h = Math.Min(Math.Max(Round(r.H * fh), 1), fh - y);
            var (ih, iw) = p.ModelInput ?? throw new InvalidOperationException("a region has its input");
            return Text(new object[] { r.X, r.Y, r.W, r.H, x, y, w, h, ih, iw });
        }

        static string Text(object[] values) => "[" + string.Join(",", values.Select(v => v is double d ? d.ToString("R") : v.ToString())) + "]";

        static string Want(JsonElement v) => v.ValueKind == JsonValueKind.Null ? "null"
            : Text(v.EnumerateArray().Select(e => e.TryGetInt32(out var i) && !e.GetRawText().Contains('.') ? (object)i : e.GetDouble()).ToArray());

        static string InputOf(RegionPlan p) => p.ModelInput is { } m ? $"[{m.Height},{m.Width}]" : "null";

        [Fact]
        public void The_plans_are_the_references()
        {
            var doc = Json("region_cases.json");
            var statuses = doc.GetProperty("statuses");
            Assert.Equal(3, statuses.EnumerateObject().Count());
            foreach (RegionStatus s in Enum.GetValues(typeof(RegionStatus)))
                Assert.Equal((int)s, statuses.GetProperty(Snake(s)).GetInt32());
            var bad = new List<string>();
            int n = 0, rk = 0;
            foreach (var g in doc.GetProperty("groups").EnumerateArray())
            {
                // "<model>/<variant> on <engine>, eye WxH"
                var name = g.GetProperty("name").GetString()!;
                var on = name.IndexOf(" on ", StringComparison.Ordinal);
                var mv = name.Substring(0, on).Split('/');
                var eng = name.Substring(on + 4).Split(',')[0];
                string? engine = eng == "no engine" ? null : eng;
                if (Rockchip(engine)) { rk += g.GetProperty("cases").GetArrayLength(); continue; }
                var frameH = g.GetProperty("frame_h").GetInt32();
                var wantStatus = g.GetProperty("status").GetString();
                foreach (var c in g.GetProperty("cases").EnumerateArray())
                {
                    var r = (c[0].GetDouble(), c[1].GetDouble(), c[2].GetDouble(), c[3].GetDouble());
                    n++;
                    try
                    {
                        var p = DepzInference.PlanRegion(r, mv[0], mv[1], Eye(g.GetProperty("eye")), engine);
                        if (CaseOf(p, frameH) != Want(c[4]) || Snake(p.Status) != wantStatus)
                            bad.Add($"{name} {r}: {CaseOf(p, frameH)} {Snake(p.Status)} != {Want(c[4])} {wantStatus}");
                    }
                    catch (DepzException e) { bad.Add($"{name} {r}: {e.Code.Value()} {e.Message}"); }
                }
            }
            foreach (var e in doc.GetProperty("whole_frame").EnumerateArray())
            {
                var engine = Engine(e.GetProperty("engine"));
                if (Rockchip(engine)) { rk++; continue; }
                var (model, variant) = (e.GetProperty("model").GetString()!, e.GetProperty("variant").GetString()!);
                var at = $"whole frame {model}/{variant} {e.GetProperty("eye")}";
                n++;
                try
                {
                    var p = DepzInference.PlanRegion(null, model, variant, Eye(e.GetProperty("eye")), engine);
                    var input = DepzInference.InputSizeForEye(model, variant, Eye(e.GetProperty("eye")), engine);
                    if (p.Region != null || InputOf(p) != Want(e.GetProperty("input_size")) || Snake(p.Status) != e.GetProperty("status").GetString()
                        || input != p.ModelInput)
                        bad.Add($"{at}: {p}, want input {e.GetProperty("input_size")} {e.GetProperty("status")}");
                }
                catch (DepzException x) { bad.Add($"{at}: {x.Code.Value()} {x.Message}"); }
            }
            _out.WriteLine($"region: {n - bad.Count} of {n} plans the reference's ({rk} Rockchip cases need a Rockchip board: not run here)");
            Assert.True(n > 0);
            Assert.True(bad.Count == 0, string.Join("\n", bad));
        }

        [Fact]
        public void The_plan_of_sgbm_and_its_errors()
        {
            var p = DepzInference.PlanRegion((0.25, 0.25, 0.5, 0.5), "sgbm", "360x640", (1280, 720));
            Assert.Equal(RegionStatus.Supported, p.Status);
            Assert.NotNull(p.Region);
            Assert.NotNull(p.ModelInput);
            // a portrait eye: the whole frame at the portrait input
            Assert.Equal(new RegionPlan(RegionStatus.Supported, null, (640, 360)), DepzInference.PlanRegion(null, "sgbm", "360x640", (360, 640)));
            Assert.Equal((640, 360), DepzInference.InputSizeForEye("sgbm", "360x640", (360, 640)));
            Assert.Null(DepzInference.InputSizeForEye("sgbm", "360x640", (1280, 720)));
            ErrorCode Code(Action a) => Assert.Throws<DepzException>(a).Code;
            Assert.Equal(ErrorCode.NotFound, Code(() => DepzInference.PlanRegion(null, "no-such-model", "x", (1280, 720))));
            Assert.Equal(ErrorCode.NotFound, Code(() => DepzInference.PlanRegion(null, "sgbm", "no-such-variant", (1280, 720))));
            Assert.Equal(ErrorCode.InvalidArgument, Code(() => DepzInference.PlanRegion(null, "sgbm", "360x640", (0, 720))));
            Assert.Equal(ErrorCode.InvalidArgument, Code(() => DepzInference.PlanRegion(null, "sgbm", "360x640", (1280, 720), fullSize: (0, 640))));
        }
    }
}
