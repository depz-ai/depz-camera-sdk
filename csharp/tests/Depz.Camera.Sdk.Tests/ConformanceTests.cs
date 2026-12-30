// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Text.Json;
using Xunit;
using Xunit.Abstractions;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>The conformance suite (contracts/sdk/conformance/, its README.md) through the C#
    /// binding's public API: the files calibration.json, errors.json, golden.json,
    /// model_support.json, pipeline_config.json and recording.json (MANIFEST.json). Every
    /// scenario whose needs this host meets runs; a call the binding's public surface does not
    /// have makes the scenario unmet (not run, not seen: COVERAGE_EXCEPTIONS.json "csharp" says
    /// why). The IDs of the scenarios whose every step passed go to $DEPZ_VECTOR_SEEN (when set)
    /// for tools/conformance/check_coverage.py; a failing scenario fails the test.</summary>
    public class ConformanceTests
    {
        private readonly ITestOutputHelper _out;

        public ConformanceTests(ITestOutputHelper output)
        {
            _out = output;
            DepzSdk.Configure(new Settings { CorrectionStore = false, CalibrationWeb = false, CalibrationCache = false, CorrectionLocalCopy = false, Recalibration = RecalibrationMode.Off });
        }

        static string Dir => Repo.Contracts("sdk", "conformance");

        /// <summary>A step this runner cannot take: a need the host does not meet, or a call the
        /// C# binding has no public form of.</summary>
        sealed class Unmet : Exception
        {
            public Unmet(string why) : base(why) { }
        }

        [Fact]
        public void The_manifest_lists_the_files_this_runner_reads()
        {
            using var m = JsonDocument.Parse(File.ReadAllText(Path.Combine(Dir, "MANIFEST.json")));
            var files = m.RootElement.GetProperty("files").EnumerateArray().Select(e => e.GetString()!).OrderBy(s => s, StringComparer.Ordinal);
            Assert.Equal(Suites.OrderBy(s => s, StringComparer.Ordinal), files);
        }

        static readonly string[] Suites =
        {
            "calibration.json", "errors.json", "golden.json", "model_support.json", "pipeline_config.json", "recording.json",
        };

        [Theory]
        [InlineData("calibration.json")]
        [InlineData("errors.json")]
        [InlineData("golden.json")]
        [InlineData("model_support.json")]
        [InlineData("pipeline_config.json")]
        [InlineData("recording.json")]
        public void The_suite(string file)
        {
            using var doc = JsonDocument.Parse(File.ReadAllText(Path.Combine(Dir, file)));
            Assert.Equal("depz.conformance/1", doc.RootElement.GetProperty("schema").GetString());
            var scenarios = doc.RootElement.GetProperty("scenarios").EnumerateArray().ToList();
            var failures = new List<string>();
            var seen = new List<string>();
            var unmetWhy = new Dictionary<string, int>();
            var gaps = 0;
            foreach (var s in scenarios)
            {
                var id = s.GetProperty("id").GetString()!;
                try
                {
                    if (s.TryGetProperty("needs", out var needs))
                    {
                        var all = needs.EnumerateArray().Select(n => n.GetString()!).ToList();
                        // a model's files are those of the engine the scenario needs (engine:<kind>)
                        var engine = all.Where(n => n.StartsWith("engine:", StringComparison.Ordinal)).Select(n => n.Substring(7)).FirstOrDefault();
                        foreach (var n in all) Need(n, engine);
                    }
                    Run(s);
                    seen.Add(id);
                }
                catch (Unmet u)
                {
                    unmetWhy[u.Message] = unmetWhy.GetValueOrDefault(u.Message) + 1;
                }
                catch (Exception e)
                {
                    // a failure COVERAGE_EXCEPTIONS.json lists for csharp (or *) is a known gap:
                    // printed, not seen; the coverage gate fails once it passes
                    var why = KnownGap(id);
                    if (why != null) { gaps++; _out.WriteLine($"  known gap {id}: {e.Message} ({why})"); }
                    else failures.Add($"{id}: {e.GetType().Name}: {e.Message}");
                }
            }
            var path = Environment.GetEnvironmentVariable("DEPZ_VECTOR_SEEN");
            if (!string.IsNullOrEmpty(path))
                File.AppendAllText(path, string.Concat(seen.Select(i => i + "\n")));
            _out.WriteLine($"conformance {file}: {scenarios.Count} scenarios, {seen.Count + failures.Count + gaps} run, " +
                           $"{seen.Count} passed, {failures.Count} failed, {gaps} known gaps, {scenarios.Count - seen.Count - failures.Count - gaps} unmet");
            foreach (var kv in unmetWhy.OrderByDescending(kv => kv.Value)) _out.WriteLine($"  unmet x{kv.Value}: {kv.Key}");
            foreach (var f in failures.Take(60)) _out.WriteLine($"  FAILED {f}");
            Assert.True(failures.Count == 0, $"{failures.Count} of {scenarios.Count} failed:\n" + string.Join("\n", failures.Take(40)));
        }

        static readonly Lazy<List<(System.Text.RegularExpressions.Regex Pattern, string Why)>> Gaps = new(() =>
        {
            using var doc = JsonDocument.Parse(File.ReadAllText(Path.Combine(Dir, "COVERAGE_EXCEPTIONS.json")));
            var list = new List<(System.Text.RegularExpressions.Regex, string)>();
            foreach (var who in new[] { "csharp", "*" })
                if (doc.RootElement.TryGetProperty(who, out var entries))
                    foreach (var p in entries.EnumerateObject())
                        list.Add((new System.Text.RegularExpressions.Regex("^" + System.Text.RegularExpressions.Regex.Escape(p.Name)
                            .Replace("\\*", ".*").Replace("\\?", ".") + "$"), p.Value.GetString() ?? ""));
            return list;
        });

        static string? KnownGap(string id) => Gaps.Value.Where(g => g.Pattern.IsMatch(id)).Select(g => g.Why).FirstOrDefault();

        // ---- host ----------------------------------------------------------------------------

        static string? Platform()
        {
            string text;
            try { text = File.ReadAllText("/proc/device-tree/compatible").ToLowerInvariant(); }
            catch (Exception) { return null; }
            foreach (var n in new[] { "rk3588", "rk3576", "rk3568", "rk3562" })
                if (text.Contains(n)) return n;
            if (text.Contains("rk3582")) return "rk3588";
            if (text.Contains("rk3566")) return "rk3568";
            return null;
        }

        // The operating system. The need os:<name> (README "needs").
        static string OsName() => OperatingSystem.IsAndroid() ? "android" : OperatingSystem.IsWindows() ? "windows"
            : OperatingSystem.IsMacOS() ? "macos" : OperatingSystem.IsIOS() ? "ios" : "linux";

        // The GPU of this device as compat.json precision_by_gpu names it, known by its processor
        // (contracts/models/devices.json, a supported Rockchip board's "gpu"); "none" for any other: these
        // tests run on computers and boards, not on a phone. The need gpu_model:<name>.
        static readonly Lazy<string> GpuModel = new Lazy<string>(() =>
        {
            string text;
            try { text = File.ReadAllText("/proc/device-tree/compatible").ToLowerInvariant(); }
            catch (Exception) { return "none"; }
            if (!text.Contains("rockchip")) return "none";
            using var doc = JsonDocument.Parse(File.ReadAllText(Path.Combine(Dir, "..", "..", "models", "devices.json")));
            foreach (var d in doc.RootElement.GetProperty("rockchip").EnumerateArray())
                if (d.GetProperty("match").EnumerateArray().Any(m => text.Contains(m.GetString()!)))
                    return d.GetProperty("supported").GetBoolean() && d.TryGetProperty("gpu", out var gpu) ? gpu.GetString()! : "none";
            return "none";
        });

        // GPU 0's compute capability as the reference reads it from the NVIDIA driver (libcuda.so.1 /
        // nvcuda.dll: cuInit, cuDeviceGet, cuDeviceGetAttribute 75 / 76): "sm_87"; "none" when no
        // driver or GPU answers. The need gpu_arch:<arch> (README "needs"): the C ABI does not say it.
        static readonly Lazy<string> GpuArch = new Lazy<string>(ReadGpuArch);

        static unsafe string ReadGpuArch()
        {
            var name = OperatingSystem.IsWindows() ? "nvcuda.dll" : "libcuda.so.1";
            if (!System.Runtime.InteropServices.NativeLibrary.TryLoad(name, out var lib)) return "none";
            if (!System.Runtime.InteropServices.NativeLibrary.TryGetExport(lib, "cuInit", out var i)
                || !System.Runtime.InteropServices.NativeLibrary.TryGetExport(lib, "cuDeviceGet", out var g)
                || !System.Runtime.InteropServices.NativeLibrary.TryGetExport(lib, "cuDeviceGetAttribute", out var a))
                return "none";
            var init = (delegate* unmanaged<uint, int>)i;
            var get = (delegate* unmanaged<int*, int, int>)g;
            var attr = (delegate* unmanaged<int*, int, int, int>)a;
            int dev = 0, major = 0, minor = 0;
            if (init(0) != 0 || get(&dev, 0) != 0 || attr(&major, 75, dev) != 0 || attr(&minor, 76, dev) != 0 || major <= 0)
                return "none";
            return $"sm_{major}{minor}";
        }

        // A host value against a need's: "none" / "sm_87" that value, "!a,b" none of those (README "needs");
        // a value this runner could not read ("unknown") meets none, a negated one included.
        static bool HostValueMeets(string have, string want) =>
            have != "unknown" &&
            (want.StartsWith("!", StringComparison.Ordinal) ? !want.Substring(1).Split(',').Contains(have) : have == want);

        // The installed TensorRT's major version as the SDK reports it (README "needs"): the
        // runtime_version of an INSTALLED tensorrt-* engine of DescribeEngines ("11.4.1": "11";
        // installed decides which file tensorrt-fp16 answers, whether or not a GPU runs it); "none"
        // without one; "unknown" when its version does not read. The need tensorrt:<major>.
        static string TensorrtMajorOf(string slug, bool installed, string? version)
        {
            if (!slug.StartsWith("tensorrt-", StringComparison.Ordinal) || !installed) return "none";
            var head = (version ?? "").Split('.')[0];
            return head.Length > 0 && head.All(char.IsAsciiDigit) && int.TryParse(head, out var n) && n > 0 ? head : "unknown";
        }

        static readonly Lazy<string> TensorrtMajor = new Lazy<string>(() =>
        {
            try
            {
                foreach (var e in DepzInference.DescribeEngines())
                {
                    var major = TensorrtMajorOf(e.Slug, e.Installed, e.RuntimeVersion);
                    if (major != "none") return major;
                }
                return "none";
            }
            catch (DepzException) { return "unknown"; }
        });

        // The leading numbers of a version ("1.26.0.dev1" -> [1, 26, 0]; "garbage" -> []): compat.json
        // runtime_below's rule (the SDK's models::runtime_applies).
        static List<long> VersionNumbers(string? text)
        {
            var output = new List<long>();
            foreach (var part in (text ?? "").Split('.'))
            {
                var k = 0;
                while (k < part.Length && char.IsAsciiDigit(part[k])) k++;
                if (k == 0) break;
                output.Add(long.Parse(part.Substring(0, Math.Min(k, 18)), System.Globalization.CultureInfo.InvariantCulture));
                if (k != part.Length) break;
            }
            return output;
        }

        // A known version (leading numbers) below the limit.
        static bool RuntimeBelow(string? version, string limit)
        {
            var v = VersionNumbers(version);
            var l = VersionNumbers(limit);
            if (v.Count == 0) return false;
            for (var i = 0; i < Math.Max(v.Count, l.Count); i++)
            {
                var a = i < v.Count ? v[i] : 0;
                var b = i < l.Count ? l[i] : 0;
                if (a != b) return a < b;
            }
            return false;
        }

        // The need runtime:<slug><<version> / runtime:<slug>!<<version> (README "needs"): the runtime
        // version of an AVAILABLE engine of DescribeEngines (the SDK reads only those) below the version,
        // or (!<) not.
        static bool RuntimeNeedMet(string want)
        {
            var negated = want.Contains("!<", StringComparison.Ordinal);
            var p = want.Split(negated ? "!<" : "<", 2);
            var e = DepzInference.DescribeEngines().FirstOrDefault(x => x.Slug == p[0] && x.Available);
            return RuntimeBelow(e?.RuntimeVersion, p[1]) != negated;
        }

        [Fact]
        public void Runtime_below_is_compat_jsons_rule()
        {
            foreach (var (v, below) in new[] { ("1.26.0", true), ("1.27.9", true), ("1.26.0.dev20251201", true),
                         ("1.26.9rc1", true), ("1.28.0", false), ("1.32.0", false), ("garbage", false), ("", false) })
                Assert.Equal(below, RuntimeBelow(v, "1.28.0"));
            Assert.False(RuntimeBelow(null, "1.28.0"));
        }

        [Fact]
        public void A_host_value_that_did_not_read_meets_no_need()
        {
            foreach (var want in new[] { "sm_87", "!sm_87", "!sm_120,sm_87", "11", "!11", "none" })
                Assert.False(HostValueMeets("unknown", want), want);
            Assert.True(HostValueMeets("10", "!11"));
            Assert.False(HostValueMeets("11", "!11"));
            Assert.True(HostValueMeets("none", "!11"));
            Assert.Equal("11", TensorrtMajorOf("tensorrt-fp16", true, "11.4.1"));
            Assert.Equal("none", TensorrtMajorOf("tensorrt-fp16", false, ""));
            Assert.Equal("none", TensorrtMajorOf("onnx-cpu", true, "1.22.0"));
            Assert.Equal("unknown", TensorrtMajorOf("tensorrt-fp16", true, ""));
            Assert.Equal("unknown", TensorrtMajorOf("tensorrt-fp16", true, "JetPack"));
        }

        static void Need(string need, string? engine)
        {
            if (need == "closed") return;   // the native libraries of the tests carry the closed part
            if (need.StartsWith("platform:", StringComparison.Ordinal))
            {
                var want = need.Substring("platform:".Length);
                if ((Platform() ?? "none") != want) throw new Unmet($"needs {need}");
                return;
            }
            if (need.StartsWith("board:", StringComparison.Ordinal))
            {
                var board = DepzSdk.GetSystemInfo().Board ?? "none";
                if (!HostValueMeets(board, need.Substring("board:".Length))) throw new Unmet($"needs {need} (this is {board})");
                return;
            }
            if (need.StartsWith("gpu_arch:", StringComparison.Ordinal))
            {
                if (!HostValueMeets(GpuArch.Value, need.Substring("gpu_arch:".Length))) throw new Unmet($"needs {need} (GPU 0 is {GpuArch.Value})");
                return;
            }
            if (need.StartsWith("os:", StringComparison.Ordinal))
            {
                if (!HostValueMeets(OsName(), need.Substring("os:".Length))) throw new Unmet($"needs {need} (this is {OsName()})");
                return;
            }
            if (need.StartsWith("gpu_model:", StringComparison.Ordinal))
            {
                if (!HostValueMeets(GpuModel.Value, need.Substring("gpu_model:".Length))) throw new Unmet($"needs {need} (the GPU model is {GpuModel.Value})");
                return;
            }
            if (need.StartsWith("tensorrt:", StringComparison.Ordinal))
            {
                if (!HostValueMeets(TensorrtMajor.Value, need.Substring("tensorrt:".Length))) throw new Unmet($"needs {need} (TensorRT {TensorrtMajor.Value})");
                return;
            }
            if (need.StartsWith("runtime:", StringComparison.Ordinal))
            {
                if (!RuntimeNeedMet(need.Substring("runtime:".Length))) throw new Unmet($"needs {need}");
                return;
            }
            if (need.StartsWith("engine:", StringComparison.Ordinal))
            {
                var kind = need.Substring("engine:".Length);
                if (!DepzInference.DescribeEngines().Any(e => e.Slug == kind && e.Available)) throw new Unmet($"needs {need}");
                return;
            }
            if (need.StartsWith("model:", StringComparison.Ordinal))
            {
                var sv = need.Substring("model:".Length).Split(new[] { '/' }, 2);
                bool cached;
                try { cached = DepzInference.IsModelCached(sv[0], sv[1], engine); }
                catch (DepzException) { cached = false; }
                if (!cached) throw new Unmet($"needs {need}");
                return;
            }
            throw new InvalidOperationException($"a need this runner does not know: {need}");
        }

        // ---- values: JSON as plain objects (long, double, bool, string, null, lists, maps) -----

        static object? Plain(JsonElement e) => e.ValueKind switch
        {
            JsonValueKind.Object => e.EnumerateObject().ToDictionary(p => p.Name, p => Plain(p.Value)),
            JsonValueKind.Array => e.EnumerateArray().Select(Plain).ToList(),
            JsonValueKind.String => e.GetString(),
            JsonValueKind.Number => e.TryGetInt64(out var l) ? l : (object)e.GetDouble(),
            JsonValueKind.True => true,
            JsonValueKind.False => false,
            _ => null,
        };

        sealed class Scope : IDisposable
        {
            public readonly Dictionary<string, object?> Bound = new();
            public readonly Dictionary<string, string> Tmp = new();
            public readonly List<IDisposable> Owned = new();

            public void Dispose()
            {
                for (var i = Owned.Count - 1; i >= 0; i--)
                {
                    try { Owned[i].Dispose(); }
                    catch (Exception) { /* a scenario's leftovers */ }
                }
                foreach (var d in Tmp.Values)
                {
                    try { Directory.Delete(d, true); }
                    catch (Exception) { /* a temporary folder */ }
                }
            }

            public T Own<T>(T d) where T : IDisposable { Owned.Add(d); return d; }
        }

        static object? Decode(object? v, Scope scope)
        {
            if (v is Dictionary<string, object?> d)
            {
                if (d.Count == 1)
                {
                    var (k, x) = (d.Keys.First(), d.Values.First());
                    switch (k)
                    {
                        case "$float":
                            return (string)x! switch { "nan" => double.NaN, "inf" => double.PositiveInfinity, "-inf" => double.NegativeInfinity, var s => throw new InvalidOperationException(s) };
                        case "$contracts":
                            return Repo.Contracts(((string)x!).Split('/'));
                        case "$json_of":
                        {
                            var parts = ((string)x!).Split(new[] { '#' }, 2);
                            using var doc = JsonDocument.Parse(File.ReadAllText(Repo.Contracts(parts[0].Split('/'))));
                            var e = doc.RootElement;
                            foreach (var p in parts[1].Trim('/').Split('/'))
                                e = e.ValueKind == JsonValueKind.Array ? e[int.Parse(p, CultureInfo.InvariantCulture)] : e.GetProperty(p);
                            return e.GetRawText();
                        }
                        case "$tmp":
                            if (!scope.Tmp.TryGetValue((string)x!, out var t)) scope.Tmp[(string)x!] = t = Repo.TempDir();
                            return t;
                    }
                }
                return d.ToDictionary(kv => kv.Key, kv => Decode(kv.Value, scope));
            }
            if (v is List<object?> l) return l.Select(x => Decode(x, scope)).ToList();
            return v;
        }

        static bool IsNumber(object? o) => o is long || o is int || o is double;
        static double Num(object? o) => Convert.ToDouble(o, CultureInfo.InvariantCulture);

        /// <summary>Python's == on JSON values (1 == 1.0; True is not compared to numbers here).</summary>
        static bool Same(object? got, object? want)
        {
            if (got is Dictionary<string, object?> g && want is Dictionary<string, object?> w)
                return g.Count == w.Count && w.All(kv => g.TryGetValue(kv.Key, out var x) && Same(x, kv.Value));
            if (got is List<object?> gl && want is List<object?> wl)
                return gl.Count == wl.Count && gl.Zip(wl, Same).All(b => b);
            if (IsNumber(got) && IsNumber(want))
                return got is long a && want is long b ? a == b : Num(got) == Num(want);
            return Equals(got, want);
        }

        static void Close(object? got, object? want, double tol, bool rel, string path, List<string> bad)
        {
            if (want is Dictionary<string, object?> w && got is Dictionary<string, object?> g)
            {
                if (!new HashSet<string>(g.Keys).SetEquals(w.Keys)) { bad.Add($"{path}: keys {string.Join(",", g.Keys)} != {string.Join(",", w.Keys)}"); return; }
                foreach (var kv in w) Close(g[kv.Key], kv.Value, tol, rel, $"{path}.{kv.Key}", bad);
                return;
            }
            if (want is List<object?> wl && got is List<object?> gl)
            {
                if (gl.Count != wl.Count) { bad.Add($"{path}: length {gl.Count} != {wl.Count}"); return; }
                for (var i = 0; i < wl.Count; i++) Close(gl[i], wl[i], tol, rel, $"{path}[{i}]", bad);
                return;
            }
            if (!IsNumber(want) || !IsNumber(got))
            {
                if (!Same(got, want)) bad.Add($"{path}: {Show(got)} != {Show(want)}");
                return;
            }
            if (got is long gi && want is long wi)
            {
                if (gi != wi) bad.Add($"{path}: {gi} != {wi}");
                return;
            }
            double gd = Num(got), wd = Num(want);
            if (double.IsNaN(wd) || double.IsNaN(gd) || double.IsInfinity(wd) || double.IsInfinity(gd))
            {
                if (!((double.IsNaN(wd) && double.IsNaN(gd)) || gd == wd)) bad.Add($"{path}: {gd} != {wd}");
                return;
            }
            var err = Math.Abs(gd - wd) / (rel ? Math.Max(1.0, Math.Abs(wd)) : 1.0);
            if (err > tol) bad.Add($"{path}: {gd.ToString("R", CultureInfo.InvariantCulture)} != {wd.ToString("R", CultureInfo.InvariantCulture)}");
        }

        static string Show(object? o) => o switch
        {
            null => "null",
            string s => JsonSerializer.Serialize(s),
            bool b => b ? "true" : "false",
            double d => d.ToString("R", CultureInfo.InvariantCulture),
            Dictionary<string, object?> m => "{" + string.Join(", ", m.Select(kv => JsonSerializer.Serialize(kv.Key) + ": " + Show(kv.Value))) + "}",
            List<object?> l => "[" + string.Join(", ", l.Select(Show)) + "]",
            _ => Convert.ToString(o, CultureInfo.InvariantCulture)!,
        };

        // ---- the steps -----------------------------------------------------------------------

        void Run(JsonElement scenario)
        {
            using var scope = new Scope();
            var id = scenario.GetProperty("id").GetString();
            var steps = scenario.GetProperty("steps").EnumerateArray().ToList();
            for (var i = 0; i < steps.Count; i++)
            {
                var step = steps[i];
                var name = step.GetProperty("call").GetString()!;
                var where = $"step {i} ({name})";
                object? on = step.TryGetProperty("on", out var o) ? scope.Bound[o.GetString()!] : null;
                var args = (Dictionary<string, object?>)Decode(step.TryGetProperty("args", out var a) ? Plain(a) : new Dictionary<string, object?>(), scope)!;
                var expect = (Dictionary<string, object?>)Plain(step.GetProperty("expect"))!;
                object? got;
                try
                {
                    got = Call(name, on, args, scope);
                }
                catch (DepzException e)
                {
                    var outcome = new Dictionary<string, object?>
                    {
                        ["code"] = e.Code.Value(), ["message"] = e.Message,
                        ["details"] = Plain(JsonDocument.Parse(e.DetailsJson).RootElement),
                    };
                    if (expect.TryGetValue("error", out var want))
                    {
                        if (!Same(outcome, want)) throw new Exception($"{where}: {Show(outcome)} != {Show(want)}");
                    }
                    else if (expect.TryGetValue("error_code", out var code))
                    {
                        if (e.Code.Value() != (string)code!) throw new Exception($"{where}: {e.Code.Value()} ({e.Message}) != {code}");
                        // with "details" beside it: those keys must have those values, the others are not compared
                        if (expect.TryGetValue("details", out var sub) && sub is Dictionary<string, object?> want2)
                        {
                            var have = (Dictionary<string, object?>)outcome["details"]!;
                            foreach (var kv in want2)
                                if (!have.TryGetValue(kv.Key, out var hv) || !Same(hv, kv.Value))
                                    throw new Exception($"{where}: details {Show(have)} lack {Show(want2)}");
                        }
                    }
                    else if (!expect.ContainsKey("refused"))
                    {
                        throw new Exception($"{where}: {Show(outcome)}, expected {Show(expect)}");
                    }
                    continue;
                }
                foreach (var k in new[] { "error", "error_code", "refused" })
                    if (expect.ContainsKey(k)) throw new Exception($"{where}: no error, expected {Show(expect)}");
                if (step.TryGetProperty("as", out var asName)) scope.Bound[asName.GetString()!] = got;
                if (expect.TryGetValue("value", out var value))
                {
                    if (!Same(got, value)) throw new Exception($"{where}: {Show(got)} != {Show(value)}");
                }
                else if (expect.TryGetValue("close", out var close))
                {
                    var tol = (Dictionary<string, object?>)expect["tolerance"]!;
                    var rel = tol.ContainsKey("rel");
                    var bad = new List<string>();
                    Close(got, close, Num(rel ? tol["rel"] : tol["abs"]), rel, "$", bad);
                    if (bad.Count > 0) throw new Exception($"{where}: " + string.Join("; ", bad.Take(10)));
                }
                else if (expect.ContainsKey("golden"))
                {
                    var problems = (List<string>)got!;
                    if (problems.Count > 0) throw new Exception($"{where} {id}: " + string.Join("; ", problems.Take(10)));
                }
            }
        }

        static int I(object? o) => checked((int)Convert.ToInt64(o, CultureInfo.InvariantCulture));

        object? Call(string name, object? on, Dictionary<string, object?> args, Scope scope)
        {
            switch (name)
            {
                case "status.name":
                {
                    var v = I(args["value"]);
                    if (!Enum.IsDefined(typeof(ErrorCode), v))
                        throw new Unmet("status.name of a value that is no ErrorCode member (0 = ok, or unknown): the C# ErrorCode enum has only the failures");
                    return ((ErrorCode)v).Value();
                }
                case "calibration.from_json":
                    return scope.Own(Calibration.FromJson((string)args["json"]!));
                case "calibration.info":
                {
                    var c = (Calibration)on!;
                    return new Dictionary<string, object?>
                    {
                        ["lens_model"] = c.LensModel.Value(), ["is_stereo"] = c.IsStereo,
                        ["image_size"] = new List<object?> { (long)c.ImageWidth, (long)c.ImageHeight },
                        ["baseline_m"] = c.BaselineM, ["focal_native_px"] = c.FocalNativePx,
                    };
                }
                case "calibration.to_json":
                {
                    using var doc = JsonDocument.Parse(((Calibration)on!).ToJson());
                    return Plain(doc.RootElement);
                }
                case "calibration.rescaled":
                    return scope.Own(((Calibration)on!).Rescaled(I(args["width"]), I(args["height"])));
                case "source.recording":
                {
                    var mode = I(args["replay_mode"]) switch { 0 => ReplayMode.Realtime, 1 => ReplayMode.EveryFrame, var m => throw new InvalidOperationException($"replay_mode {m}") };
                    var src = scope.Own(new MkvSource((string)args["path"]!, mode, (bool)args["loop"]!, (bool)args["pace_playback"]!));
                    // The native source is made on first use (depz_source_create_recording, where a
                    // recording of another schema is refused): RecordingTracks makes it ("{}" before Open).
                    _ = src.RecordingTracks();
                    return src;
                }
                case "source.open":
                {
                    var src = (FrameSource)on!;
                    var info = src.Open();
                    return new Dictionary<string, object?>
                    {
                        ["width"] = (long)info.Width, ["height"] = (long)info.Height, ["is_live"] = info.IsLive, ["is_stereo"] = !src.IsMono,
                    };
                }
                case "source.grab":
                {
                    using var raw = ((FrameSource)on!).Grab(TimeSpan.FromMilliseconds(I(args["timeout_ms"])));
                    return raw == null ? null : new Dictionary<string, object?> { ["source_frame_idx"] = raw.SourceFrameIdx };
                }
                case "source.pause":
                    ((MkvSource)on!).Pause();
                    return null;
                case "source.resume":
                    ((MkvSource)on!).Resume();
                    return null;
                case "source.step":
                    if (I(args["direction"]) > 0) ((MkvSource)on!).StepOneForward();
                    else ((MkvSource)on!).StepOneBackward();
                    return null;
                case "source.seek_us":
                    ((MkvSource)on!).SeekRelativeUs(Convert.ToInt64(args["pts_us"], CultureInfo.InvariantCulture));
                    return null;
                case "source.seek_frame":
                    throw new Unmet("source.seek_frame: no public form in the reference either (Python seeks by time: seek_relative_us)");
                case "source.set_loop":
                    ((MkvSource)on!).Loop = (bool)args["loop"]!;
                    return null;
                case "source.replay_info":
                {
                    var m = (MkvSource)on!;
                    return new Dictionary<string, object?> { ["frame_count"] = m.FrameCount, ["is_paused"] = m.IsPaused, ["at_eof"] = m.AtEof };
                }
                case "pipeline.create":
                {
                    var p = scope.Own(new Pipeline((FrameSource)scope.Bound[(string)args["source"]!]!, null,
                        Config((Dictionary<string, object?>)args["config"]!)));
                    _ = p.Info;   // the native pipeline is made on first use: Info makes it (depz_pipeline_create)
                    return p;
                }
                case "recalibration.reset":
                    ((Pipeline)on!).Recalibration.ResetCorrection(TimeSpan.FromMilliseconds(I(args["timeout_ms"])));
                    return null;
                case "inference.build":
                    return scope.Own(DepzInference.BuildInference((string)args["slug"]!,
                        args["variant"] as string ?? throw new Unmet("inference.build without a variant: BuildInference takes a string"),
                        (string?)args["engine"]));
                case "model.support":
                {
                    (int, int)? size = args["input_size"] is List<object?> hw ? (I(hw[1]), I(hw[0])) : null;
                    var s = DepzInference.ModelSupport((string)args["family"]!, (string?)args["variant"], (string)args["engine"]!, size);
                    return new Dictionary<string, object?>
                    {
                        ["ok"] = s.Ok, ["code"] = s.Code.Length == 0 ? null : s.Code, ["reason"] = s.Reason.Length == 0 ? null : s.Reason,
                        ["precision"] = s.Precision.Length == 0 ? null : s.Precision, ["verified"] = s.Verified,
                    };
                }
                case "model.region_sizes":
                {
                    var s = DepzInference.ModelSupport((string)args["family"]!, (string?)args["variant"], (string)args["engine"]!);
                    return new Dictionary<string, object?>
                    {
                        ["kind"] = s.RegionKind,
                        ["sizes"] = s.RegionSizes.Select(x => (object?)new List<object?> { (long)x.Height, (long)x.Width }).ToList(),
                        ["min_input"] = s.MinInput is { } mi ? new List<object?> { (long)mi.Height, (long)mi.Width } : null,
                    };
                }
                case "model.input_sizes":
                {
                    var (kind, sizes) = DepzInference.InputSizeSupport((string)args["slug"]!, (string?)args["engine"]);
                    return new Dictionary<string, object?>
                    {
                        ["kind"] = kind, ["sizes"] = sizes.Select(x => (object?)new List<object?> { (long)x.Height, (long)x.Width }).ToList(),
                    };
                }
                case "model.files":
                {
                    var cache = (string)args["cache_dir"]!;
                    (int, int)? size = args["input_size"] is List<object?> hw ? (I(hw[1]), I(hw[0])) : null;
                    var before = DepzSdk.CurrentSettings;
                    DepzSdk.Configure(before with { CacheDir = cache });
                    try
                    {
                        var files = DepzInference.ModelFiles((string)args["slug"]!, (string)args["variant"]!, (string?)args["engine"], size);
                        return files.Select(f => (object?)Path.GetRelativePath(cache, f).Replace('\\', '/')).ToList();
                    }
                    finally { DepzSdk.Configure(before); }
                }
                case "model.default":
                {
                    var d = DepzInference.DefaultModel((string?)args["engine"]);
                    return d is { } m ? new List<object?> { m.Family, m.Variant } : null;
                }
                case "engine.parse_slug":
                {
                    var (kind, tail) = DepzInference.ParseEngineSlug((string)args["slug"]!);
                    return new Dictionary<string, object?> { ["kind"] = kind, ["device_or_ep"] = tail };
                }
                case "golden.run":
                    return Golden((string)args["case"]!);
            }
            throw new InvalidOperationException($"a call this runner does not know: {name}");
        }

        /// <summary>The C config (contracts/sdk/conformance/README.md) as the binding's PipelineConfig.</summary>
        static PipelineConfig Config(Dictionary<string, object?> c)
        {
            var cfg = new PipelineConfig();
            foreach (var kv in c)
            {
                var v = kv.Value;
                switch (kv.Key)
                {
                    case "streams": cfg = cfg with { Streams = (Streams)I(v) }; break;
                    case "max_output_queue": cfg = cfg with { MaxOutputQueue = I(v) }; break;
                    case "pipeline_depth": cfg = cfg with { PipelineDepth = I(v) == 0 ? null : I(v) }; break;
                    case "output_drop_policy": cfg = cfg with { OutputDropPolicy = I(v) == 2 ? null : (DropPolicy)I(v) }; break;
                    case "photo_mode":
                        cfg = cfg with
                        {
                            PhotoMode = I(v) switch
                            {
                                0 or 2 => false, 1 => true,
                                _ => throw new Unmet("photo_mode outside depz_switch: PipelineConfig.PhotoMode is a bool"),
                            },
                        };
                        break;
                    case "roi":
                    {
                        var r = (Dictionary<string, object?>)v!;
                        cfg = cfg with { Roi = new InferenceRoi(Num(r["x"]), Num(r["y"]), Num(r["w"]), Num(r["h"])) { FrameWidth = I(r["frame_width"]) } };
                        break;
                    }
                    case "disparity_offset_px": cfg = cfg with { DisparityOffsetPx = I(v) }; break;
                    case "mono_eye": cfg = cfg with { MonoEye = I(v) == 0 ? null : (Eye)I(v) }; break;
                    case "no_frames_after_s": cfg = cfg with { NoFramesAfterS = Num(v) < 0 ? null : Num(v) }; break;
                    case "engine_stall_after_s": cfg = cfg with { EngineStallAfterS = Num(v) < 0 ? null : Num(v) }; break;
                    case "canvas_size":
                    {
                        var hw = (List<object?>)v!;
                        cfg = cfg with { CanvasSize = I(hw[0]) == 0 && I(hw[1]) == 0 ? null : (I(hw[1]), I(hw[0])) };
                        break;
                    }
                    case "recalibration":
                    {
                        // depz_recal_config_t's mode (0 auto: no RecalibrationConfig, the source's rule)
                        foreach (var rk in ((Dictionary<string, object?>)v!).Keys)
                            if (rk != "mode") throw new InvalidOperationException($"a recalibration key this runner does not know: {rk}");
                        var mode = I(((Dictionary<string, object?>)v!).GetValueOrDefault("mode") ?? 0L);
                        cfg = cfg with
                        {
                            Recalibration = mode switch
                            {
                                0 => null,
                                1 or 2 or 3 => new RecalibrationConfig { Mode = (RecalibrationMode)mode },
                                _ => throw new Unmet($"recalibration mode {mode}: not a RecalibrationMode"),
                            },
                        };
                        break;
                    }
                    default: throw new InvalidOperationException($"a config key this runner does not know: {kv.Key}");
                }
            }
            return cfg;
        }

        // ---- golden.run: contracts/golden through the binding (GoldenTests' comparison) -------

        List<string> Golden(string name)
        {
            using var mdoc = JsonDocument.Parse(File.ReadAllText(Repo.Contracts("golden", "manifest.json")));
            var manifest = (Dictionary<string, object?>)Plain(mdoc.RootElement)!;
            var c = (Dictionary<string, object?>)((Dictionary<string, object?>)manifest["cases"]!)[name]!;
            var tol = (Dictionary<string, object?>)manifest["tolerance"]!;
            var inf = (Dictionary<string, object?>)c["inference"]!;
            var slug = (string)inf["slug"]!;
            var variant = (string)inf["variant"]!;
            var engine = inf.GetValueOrDefault("engine") as string;
            var pl = (Dictionary<string, object?>)c["pipeline"]!;
            var source = (Dictionary<string, object?>)c["source"]!;
            if (source.ContainsKey("camera"))
                throw new Unmet("golden: a clip the reference derives at run time (scripts/make_golden.py kb4_fit: another camera record on the sample clip's packets)");
            var clip = source.ContainsKey("sha256") ? Repo.Path_(((string)source["clip"]!).Split('/')) : Repo.SampleMkv;
            var wanted = ((Dictionary<string, object?>)c["frames"]!).ToDictionary(kv => long.Parse(kv.Key, CultureInfo.InvariantCulture),
                kv => Convert.ToInt64(((Dictionary<string, object?>)kv.Value!)["pts_us"], CultureInfo.InvariantCulture));
            var reference = Npz.Read(Repo.Contracts("golden", (string)c["file"]!));
            var rectifyOnly = slug == "rectify-only";
            // rectify-only: the canvas is the variant's size, "HxW" (a model's variant is its own name)
            var sizes = rectifyOnly ? variant.Split('x').Select(s => int.Parse(s, CultureInfo.InvariantCulture)).ToArray() : null;
            var config = new PipelineConfig
            {
                Streams = Streams.Raw | Streams.Rectified | (rectifyOnly ? Streams.None : Streams.Disparity | Streams.Depth | Streams.Cloud),
                MaxOutputQueue = 1, OutputDropPolicy = DropPolicy.Block, NoFramesAfterS = null,
                Recalibration = new RecalibrationConfig { Mode = RecalibrationMode.Off, Persist = false, WebCopy = false },
                CanvasSize = sizes != null ? (sizes[1], sizes[0]) : ((int, int)?)null,
                DisparityOffsetPx = pl.TryGetValue("disparity_offset_px", out var off) ? I(off) : 0,
                MonoEye = pl.TryGetValue("mono_eye", out var eye) ? ((string)eye! == "right" ? Eye.Right : Eye.Left) : null,
                Roi = pl.TryGetValue("roi", out var r) && r is Dictionary<string, object?> roi
                    ? new InferenceRoi(Num(roi["x"]), Num(roi["y"]), Num(roi["w"]), Num(roi["h"])) { FrameWidth = I(roi["frame_width"]) }
                    : null,
            };
            using var model = rectifyOnly ? null : DepzInference.BuildInference(slug, variant, engine);
            var stages = model == null ? Array.Empty<Stage>() : new Stage[] { new DepthStage(model) };
            var got = new Dictionary<string, Npz.Array>();
            var seen = new Dictionary<long, long>();
            var problems = new List<string>();
            using (var pipe = new Pipeline(new MkvSource(clip, ReplayMode.EveryFrame, pacePlayback: false), stages, config))
            {
                var controls = (Dictionary<string, object?>)c["controls"]!;
                if (controls.Count > 0)
                {
                    var set = pipe.Controls(ControlScope.Inference);
                    foreach (var kv in controls) set.Set(kv.Key, kv.Value is bool b ? (b ? 1.0 : 0.0) : Num(kv.Value));
                }
                // a wide-angle case's view window (Python: pipeline.view), before the run
                if (pl.TryGetValue("view", out var view) && view is Dictionary<string, object?> vw)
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
                        if (seen.Count == wanted.Count) break;
                    }
                if (pipe.LastError is { } err) problems.Add($"the pipeline stopped: {err.Code.Value()}: {err.Message}");
            }
            foreach (var kv in wanted)
                if (!seen.TryGetValue(kv.Key, out var pts)) problems.Add($"frame {kv.Key} never given");
                else if (pts != kv.Value) problems.Add($"frame {kv.Key}: pts_us {pts} != {kv.Value}");
            foreach (var kv in reference)
            {
                var stage = kv.Key.Split('_')[1];
                if (!got.TryGetValue(kv.Key, out var cand)) { problems.Add($"{kv.Key}: not produced"); continue; }
                var verdict = GoldenTests.Compare(stage, kv.Value, Crop(cand, kv.Value, c), (Dictionary<string, object?>)tol[stage]!);
                _out.WriteLine($"golden {name} {kv.Key}: {verdict ?? "ok"}");
                if (verdict != null) problems.Add($"{kv.Key}: {verdict}");
            }
            return problems;
        }

        static void Put(Dictionary<string, Npz.Array> got, string key, ImageView? v)
        {
            if (v == null) return;
            var ch = v.Channels;
            var shape = ch == 1 ? new[] { v.Height, v.Width } : new[] { v.Height, v.Width, ch };
            got[key] = new Npz.Array(v.Format == PixelFormat.Bgr8 ? "u1" : "f4", shape, v.ToArray());
        }

        /// <summary>The valid region of the canvas (canvas_layout), when the candidate is the whole canvas.</summary>
        static Npz.Array Crop(Npz.Array a, Npz.Array reference, Dictionary<string, object?> c)
        {
            if (a.Shape.SequenceEqual(reference.Shape)) return a;
            if (!c.TryGetValue("canvas_layout", out var l) || l is not Dictionary<string, object?> layout) return a;
            var x0 = I(layout["pad_x"]) + I(layout["frame_x"]);
            var y0 = I(layout["pad_y"]) + I(layout["frame_y"]);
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
    }
}
