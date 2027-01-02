// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>Parity with the recorded answers (family filters, contracts/filters/vectors.json): the
    /// standard filters standalone through the C# binding (Filter over depz_filter_*), as the Rust
    /// binding's tests/filters.rs runs them: their facts, the control sequences, and the runs bit for
    /// bit (a NaN matches any NaN) inside a wider buffer whose padding must stay.</summary>
    public class FilterTests
    {
        static JsonElement Doc() =>
            JsonDocument.Parse(File.ReadAllText(Repo.Contracts("filters", "vectors.json"))).RootElement;

        static double Number(JsonElement v) => v.ValueKind switch
        {
            JsonValueKind.Number => v.GetDouble(),
            JsonValueKind.True => 1,
            JsonValueKind.False => 0,
            JsonValueKind.String => v.GetString() switch
            {
                "nan" => double.NaN,
                "inf" => double.PositiveInfinity,
                "-inf" => double.NegativeInfinity,
                var s => throw new FormatException($"not a number: {s}"),
            },
            _ => throw new FormatException($"not a number: {v}"),
        };

        static bool Same(double got, JsonElement want)
        {
            var w = Number(want);
            return got == w || (double.IsNaN(got) && double.IsNaN(w));
        }

        static float[] Floats(string b64)
        {
            var b = Convert.FromBase64String(b64);
            var f = new float[b.Length / 4];
            Buffer.BlockCopy(b, 0, f, 0, f.Length * 4);
            return f;
        }

        static bool ValuesEqual(IReadOnlyList<Control> controls, JsonElement want) =>
            controls.Count == want.EnumerateObject().Count() && controls.All(c =>
                want.TryGetProperty(c.Name, out var w) && (w.ValueKind is JsonValueKind.True or JsonValueKind.False
                    ? c.Type == ControlType.Bool && (c.Value != 0) == w.GetBoolean()
                    : c.Type != ControlType.Bool && Same(c.Value, w)));

        static string Shown(IReadOnlyList<Control> controls) => string.Join(", ", controls.Select(c => $"{c.Name}={c.Value}"));

        [Fact]
        public void The_filters_facts_are_the_references()
        {
            var bad = new List<string>();
            var want = new List<string>();
            foreach (var facts in Doc().GetProperty("filters").EnumerateArray())
            {
                var slug = facts.GetProperty("slug").GetString()!;
                want.Add(slug);
                using var f = new Filter(slug);
                if ((f.Slug, f.Label, f.OperatesOn) != (slug, facts.GetProperty("label").GetString(), facts.GetProperty("operates_on").GetString()))
                    bad.Add($"{slug}: {f.Slug} / {f.Label} / {f.OperatesOn}");
                var controls = f.Controls();
                var wc = facts.GetProperty("controls").EnumerateArray().ToList();
                if (controls.Count != wc.Count) { bad.Add($"{slug}: {controls.Count} controls"); continue; }
                for (var i = 0; i < wc.Count; i++)
                {
                    var (g, w) = (controls[i], wc[i]);
                    if ((g.Name, g.Label, g.Unit) != (w.GetProperty("name").GetString(), w.GetProperty("label").GetString(), w.GetProperty("unit").GetString()))
                        bad.Add($"{slug} control {g.Name}: {g.Label} {g.Unit}");
                    if (w.GetProperty("default").ValueKind != JsonValueKind.Null && !Same(g.Default, w.GetProperty("default")))
                        bad.Add($"{slug} control {g.Name} default {g.Default}");
                    // a fresh filter: its values are the defaults
                    if (g.HasDefault && !(g.Value == g.Default || (double.IsNaN(g.Value) && double.IsNaN(g.Default))))
                        bad.Add($"{slug} control {g.Name}: value {g.Value} != default {g.Default}");
                }
                Assert.Equal(controls.Select(c => c.Name), f.ControlsToDict().Keys);
                Assert.Equal(controls.Select(c => c.Value), f.ControlsToDict().Values);
            }
            Assert.Equal(want, Filter.Slugs());
            Assert.Equal(ErrorCode.NotFound, Assert.Throws<DepzException>(() => new Filter("median")).Code);
            Assert.True(bad.Count == 0, string.Join("\n", bad));
        }

        [Fact]
        public void A_standalone_filters_controls_take_the_references_sequences()
        {
            var bad = new List<string>();
            var n = 0;
            foreach (var seq in Doc().GetProperty("controls").EnumerateArray())
            {
                var slug = seq.GetProperty("filter").GetString()!;
                using var f = new Filter(slug);
                var k = 0;
                foreach (var st in seq.GetProperty("steps").EnumerateArray())
                {
                    var name = st.GetProperty("name").GetString()!;
                    var given = st.GetProperty("given");
                    var at = $"{slug} #{k++} {name} {given}";
                    n++;
                    var refused = st.TryGetProperty("refused", out var r) ? r.GetString() : null;
                    if (given.ValueKind == JsonValueKind.Object)
                    {
                        // a text: the scope's alone; the number it stored keeps the sequence
                        if (refused == null) f.ControlSet(name, Number(st.GetProperty("stored")));
                        continue;
                    }
                    try
                    {
                        var stored = f.ControlSet(name, Number(given));
                        if (refused != null) bad.Add($"{at}: taken, want {refused}");
                        else if (!Same(stored, st.GetProperty("stored")) || !Same(f.ControlGet(name), st.GetProperty("stored")))
                            bad.Add($"{at}: stored {f.ControlGet(name)} != {st.GetProperty("stored")}");
                    }
                    catch (DepzException e)
                    {
                        if (refused != e.Code.Value()) bad.Add($"{at}: {e.Code.Value()} {e.Message}");
                    }
                    var cs = f.Controls();
                    if (!ValuesEqual(cs, st.GetProperty("after"))) bad.Add($"{at}: after {Shown(cs)} != {st.GetProperty("after")}");
                }
            }
            Assert.True(n > 0);
            Assert.True(bad.Count == 0, string.Join("\n", bad));
        }

        [Fact]
        public void The_runs_are_the_references_bit_for_bit()
        {
            var bad = new List<string>();
            var maps = 0;
            foreach (var run in Doc().GetProperty("runs").EnumerateArray())
            {
                var name = run.GetProperty("case").GetString()!;
                using var f = new Filter(run.GetProperty("filter").GetString()!);
                var ch = f.OperatesOn == "point_cloud" ? 3 : 1;
                var k = 0;
                foreach (var st in run.GetProperty("steps").EnumerateArray())
                {
                    var at = $"{name} step {k++}";
                    if (st.TryGetProperty("set", out var s))
                    {
                        var c = s[0].GetString()!;
                        f.ControlSet(c, Number(s[1]));
                        if (!Same(f.ControlGet(c), st.GetProperty("stored"))) bad.Add($"{at}: stored");
                    }
                    else if (st.TryGetProperty("context", out var x))
                    {
                        double? ceiling = x.TryGetProperty("disparity_ceiling_px", out var cv) && cv.ValueKind != JsonValueKind.Null ? Number(cv) : null;
                        f.SetContext(new FilterContext(x.GetProperty("left_room_px").GetInt32(), Number(x.GetProperty("disparity_floor_px")), ceiling));
                    }
                    else if (st.TryGetProperty("reset", out _)) f.Reset();
                    else
                    {
                        var (w, h) = (st.GetProperty("width").GetInt32(), st.GetProperty("height").GetInt32());
                        var input = Floats(st.GetProperty("apply").GetString()!);
                        var want = Floats(st.GetProperty("out").GetString()!);
                        var row = w * ch;
                        var stride = row + 5;   // 5 values of padding per row, a pattern that must stay
                        var buf = Enumerable.Repeat(-12345.5f, stride * h).ToArray();
                        for (var y = 0; y < h; y++) Array.Copy(input, y * row, buf, y * stride, row);
                        f.Apply(buf, w, h, stride);
                        var diff = 0;
                        var padOk = true;
                        for (var y = 0; y < h; y++)
                        {
                            for (var i = 0; i < row; i++)
                            {
                                float a = buf[y * stride + i], b = want[y * row + i];
                                if (!((float.IsNaN(a) && float.IsNaN(b)) || BitConverter.SingleToInt32Bits(a) == BitConverter.SingleToInt32Bits(b))) diff++;
                            }
                            for (var i = row; i < stride; i++) padOk &= buf[y * stride + i] == -12345.5f;
                        }
                        maps++;
                        if (diff > 0 || !padOk) bad.Add($"{at}: {diff} values differ, padding {(padOk ? "kept" : "written")}");
                    }
                }
            }
            Assert.True(maps > 0);
            Assert.True(bad.Count == 0, string.Join("\n", bad));
        }

        [Fact]
        public void A_buffer_too_small_is_refused()
        {
            using var f = new Filter("speckle");
            var buf = new float[10];
            Assert.Equal(ErrorCode.InvalidArgument, Assert.Throws<DepzException>(() => f.Apply(buf, 4, 3, 4)).Code);
            Assert.Equal(ErrorCode.InvalidArgument, Assert.Throws<DepzException>(() => f.Apply(buf, 4, 2, 3)).Code);
            f.Apply(buf, 4, 2, 4);
            f.Apply(buf, 4, 2);
            Assert.Equal(ErrorCode.NotFound, Assert.Throws<DepzException>(() => f.ControlGet("no_such_control")).Code);
        }
    }
}
