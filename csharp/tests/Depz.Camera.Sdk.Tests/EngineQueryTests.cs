// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json;
using Depz.Camera.Sdk.Native;
using Xunit;
using Xunit.Abstractions;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>The engines area against the reference: the engine-info vectors
    /// (contracts/engine-info/vectors.json, the cpu group), list_engines' scopes, the engine
    /// caches (status, clear and its refusals), the cache root, the catalog's licence and the
    /// engines' class, region limits (engines.json), an inference's controls and first run, a
    /// session's bound slots, the current inference settings and the engine packs' list.</summary>
    public class EngineQueryTests
    {
        readonly ITestOutputHelper _out;

        public EngineQueryTests(ITestOutputHelper output)
        {
            _out = output;
            DepzSdk.Configure(new Settings { CorrectionStore = false, CalibrationWeb = false, CalibrationCache = false, CorrectionLocalCopy = false });
        }

        static HashSet<string> Here() => DepzInference.DescribeEngines().Where(e => e.Available).Select(e => e.Slug).ToHashSet();

        static RunningEngineInfo? Expected(JsonElement e) => e.ValueKind == JsonValueKind.Null ? null
            : new RunningEngineInfo(e.GetProperty("slug").GetString()!, Str(e, "precision"), Int(e, "fp32_layers"),
                Int(e, "total_layers"), Int(e, "opt_level"), e.GetProperty("max_concurrent_runs").GetInt32());

        static string? Str(JsonElement e, string k) => e.GetProperty(k).ValueKind == JsonValueKind.Null ? null : e.GetProperty(k).GetString();
        static int? Int(JsonElement e, string k) => e.GetProperty(k).ValueKind == JsonValueKind.Null ? null : e.GetProperty(k).GetInt32();

        static Dictionary<string, object?> Options(JsonElement o)
        {
            var d = new Dictionary<string, object?>();
            foreach (var p in o.EnumerateObject())
                d[p.Name] = p.Value.ValueKind switch
                {
                    JsonValueKind.String => p.Value.GetString(),
                    JsonValueKind.Number => p.Value.GetInt64(),
                    JsonValueKind.True => true,
                    JsonValueKind.False => false,
                    _ => p.Value.EnumerateArray().Select(x => (object?)x.GetInt64()).ToList(),
                };
            return d;
        }

        [Fact]
        public void The_engine_info_vectors_of_the_cpu_group_hold()
        {
            var doc = JsonDocument.Parse(File.ReadAllText(Repo.Contracts("engine-info", "vectors.json")));
            var here = Here();
            int ran = 0;
            var absent = new SortedSet<string>();
            foreach (var c in doc.RootElement.GetProperty("groups").GetProperty("cpu").GetProperty("cases").EnumerateArray())
            {
                var name = c.GetProperty("name").GetString()!;
                var expected = Expected(c.GetProperty("expected"));
                if (c.GetProperty("level").GetString() == "model")
                {
                    var model = c.GetProperty("model").GetString()!;
                    if (model == "own") continue;   // a program's own model: OwnModelTests' area
                    using var inf = DepzInference.BuildInference(model, c.GetProperty("variant").GetString()!);
                    Assert.Equal(expected, inf.EngineInfo());
                    ran++;
                    continue;
                }
                var engine = c.GetProperty("engine").GetString()!;
                if (!here.Contains(engine)) { absent.Add(engine); continue; }
                using var s = ModelSession.Open(engine, Repo.Path_(c.GetProperty("model_file").GetString()!.Split('/')),
                    Options(c.GetProperty("options")));
                Assert.True(expected == s.EngineInfo(), $"{name}: {s.EngineInfo()}, the reference's {expected}");
                ran++;
            }
            _out.WriteLine($"{ran} cases ran; engines not on this host: {string.Join(", ", absent)}");
            Assert.True(ran >= 2, $"only {ran} cases ran");
        }

        [Fact]
        public void List_engines_gives_the_reference_scopes_in_the_contract_order()
        {
            var all = DepzInference.DescribeEngines();
            var full = DepzInference.ListEngines("full");
            Assert.Equal(all.Select(e => e.Slug), full);
            Assert.Equal(all.Where(e => e.Available && !e.Hidden).Select(e => e.Slug), DepzInference.ListEngines());
            Assert.Equal(all.Where(e => e.Available).Select(e => e.Slug), DepzInference.ListEngines("detected"));
            Assert.Equal(all.Where(e => e.Hidden).Select(e => e.Slug), DepzInference.ListEngines("hidden"));
            var e = Assert.Throws<DepzException>(() => DepzInference.ListEngines("everything"));
            Assert.Equal(ErrorCode.InvalidArgument, e.Code);
            Assert.Equal("everything", e.Details["scope"]);
        }

        [Fact]
        public void Every_engine_has_a_class_of_the_contract_and_a_probe_says_whether_it_runs()
        {
            var classes = JsonDocument.Parse(File.ReadAllText(Repo.Contracts("models", "engines.json")))
                .RootElement.GetProperty("engine_classes").EnumerateArray().Select(c => c.GetProperty("name").GetString()!).ToHashSet();
            foreach (var e in DepzInference.DescribeEngines())
                Assert.True(classes.Contains(e.EngineClass), $"{e.Slug}: engine class '{e.EngineClass}'");
            var cpu = DepzInference.DescribeEngines().Single(e => e.Slug == "onnx-cpu");
            Assert.Equal("cpu", cpu.EngineClass);
            var probed = DepzInference.ProbeEngine("onnx-cpu");
            Assert.Equal("onnx-cpu", probed.Slug);
            Assert.True(probed.Usable == 0 || probed.Usable == 1);
            Assert.Equal(ErrorCode.NotFound, Assert.Throws<DepzException>(() => DepzInference.ProbeEngine("no-such-engine")).Code);
        }

        [Fact]
        public void The_engine_cache_status_of_a_variant_and_its_refusals()
        {
            var (family, variant) = DepzInference.DefaultModel("onnx-cpu") ?? ("lightstereo", "s-sceneflow-opt-256x512");
            var st = DepzInference.EngineCacheStatus(family, variant);
            Assert.Equal(family, st.Family);
            Assert.Equal(variant, st.Variant);
            Assert.True(st.TensorrtPlans >= 0 && st.TensorrtBytes >= 0);
            if (st.TensorrtPlans == 0) Assert.Null(st.TensorrtOptLevel);
            Assert.Equal(ErrorCode.NotFound, Assert.Throws<DepzException>(() => DepzInference.EngineCacheStatus("no-such-model", "s")).Code);
        }

        [Fact]
        public void Clearing_the_engine_caches_refuses_before_it_deletes()
        {
            // nothing deleted on any of these (the library checks them first)
            Assert.Equal(ErrorCode.InvalidArgument,
                Assert.Throws<DepzException>(() => DepzInference.ClearEngineCaches(new[] { "no-such-kind" })).Code);
            Assert.Equal(ErrorCode.InvalidArgument,
                Assert.Throws<DepzException>(() => DepzInference.ClearEngineCaches(family: "lightstereo")).Code);
            Assert.Equal(ErrorCode.InvalidArgument,
                Assert.Throws<DepzException>(() => DepzInference.ClearEngineCaches(new[] { "onnx" }, "lightstereo", "s-sceneflow-opt-256x512")).Code);
            Assert.Equal(ErrorCode.InvalidArgument,
                Assert.Throws<DepzException>(() => DepzInference.ClearEngineCaches(new[] { "onnx,openvino" })).Code);
            Assert.Equal(ErrorCode.NotFound,
                Assert.Throws<DepzException>(() => DepzInference.ClearEngineCaches(family: "no-such-model", variant: "s")).Code);
        }

        [Fact]
        public void Clearing_the_engine_caches_under_a_cache_root_of_its_own_and_a_lost_list()
        {
            var root = Repo.TempDir();
            var before = DepzSdk.CurrentSettings;
            try
            {
                DepzSdk.Configure(before with { CacheDir = root });
                Assert.Equal(Path.GetFullPath(root), Path.GetFullPath(DepzSdk.GetCacheDir()));
                // a cache root of its own: no "coreml" cache in it, nothing deleted
                var made = DepzInference.ClearEngineCaches(new[] { "coreml" });
                Assert.Empty(made);
                var lost = Assert.Throws<DepzException>(() => DepzInference.ClearEngineCachesWithRoom(new[] { "coreml" }, null, null, 1));
                Assert.Equal(ErrorCode.InvalidArgument, lost.Code);
                Assert.Equal(true, lost.Details["cleared"]);
                Assert.True(Convert.ToInt64(lost.Details["needed"]) > 1);
            }
            finally
            {
                DepzSdk.Configure(before);
                Directory.Delete(root, true);
            }
        }

        [Fact]
        public void The_catalog_gives_licences_and_the_region_limits_are_the_contracts()
        {
            var models = DepzInference.ListModels();
            Assert.Contains(models, m => m.Neural && m.Licence != null);
            Assert.All(models.Where(m => m.LicenceUrl != null), m => Assert.StartsWith("http", m.LicenceUrl));
            var limits = JsonDocument.Parse(File.ReadAllText(Repo.Contracts("models", "engines.json"))).RootElement.GetProperty("region_limits");
            var (family, variant) = DepzInference.DefaultModel("onnx-cpu") ?? ("lightstereo", "s-sceneflow-opt-256x512");
            var r = DepzInference.ModelSupport(family, variant, "onnx-cpu").RegionLimits;
            Assert.Equal(new RegionLimits(limits.GetProperty("min_width").GetInt32(), limits.GetProperty("min_height").GetInt32(),
                limits.GetProperty("good_width").GetInt32(), limits.GetProperty("good_height").GetInt32(),
                limits.GetProperty("input_multiple").GetInt32(), limits.GetProperty("left_margin_max_px").GetInt32(),
                limits.GetProperty("left_margin_share").GetInt32()), r);
        }

        [Fact]
        public void An_inference_takes_its_controls_its_first_run_and_the_canvas_intrinsics()
        {
            using var inf = DepzInference.BuildInference("sgbm", "256x512");
            inf.Warmup();
            inf.SetIntrinsics(300, 300, 256, 128);
            inf.ControlSet("block_size", 7);
            Assert.Equal(ErrorCode.NotFound, Assert.Throws<DepzException>(() => inf.ControlSet("no-such-control", 1)).Code);
            Assert.Equal(ErrorCode.NotFound, Assert.Throws<DepzException>(() => inf.ControlSet("no-such-control", "x")).Code);
        }

        [SkippableFact]
        public void A_bound_slot_runs_as_a_plain_run()
        {
            if (!Here().Contains("onnx-cpu")) throw new SkipException("onnx-cpu is not installed here");
            // the engine vectors' model and inputs (contracts/engines/onnx_cpu/vectors.json)
            var vec = JsonDocument.Parse(File.ReadAllText(Repo.Contracts("engines", "onnx_cpu", "vectors.json"))).RootElement;
            using var s = ModelSession.Open("onnx-cpu", Repo.Contracts("engines", "onnx_cpu", "model.onnx"));
            Assert.Equal(ErrorCode.InvalidState, Assert.Throws<DepzException>(() => s.RunBound(0)).Code);
            static long[] Shape(JsonElement t) => t.GetProperty("shape").EnumerateArray().Select(x => x.GetInt64()).ToArray();
            static int Count(long[] shape) => (int)shape.Aggregate(1L, (a, b) => a * b);
            var inputs = vec.GetProperty("inputs").EnumerateArray().Select(t =>
            {
                var bytes = File.ReadAllBytes(Repo.Contracts("engines", "onnx_cpu", t.GetProperty("file").GetString()!));
                var data = new float[bytes.Length / 4];
                Buffer.BlockCopy(bytes, 0, data, 0, bytes.Length);
                return Tensor.FromArray(data, TensorType.F32, Shape(t));
            }).ToList();
            var outShapes = vec.GetProperty("outputs").EnumerateArray().Select(Shape).ToList();
            var plain = outShapes.Select(sh => new float[Count(sh)]).ToList();
            var bound = outShapes.Select(sh => new float[Count(sh)]).ToList();
            try
            {
                var po = plain.Select((a, i) => Tensor.FromArray(a, TensorType.F32, outShapes[i])).ToList();
                s.Run(inputs, po);
                po.ForEach(t => t.Dispose());
                var bo = bound.Select((a, i) => Tensor.FromArray(a, TensorType.F32, outShapes[i])).ToList();
                Assert.Equal(ErrorCode.InvalidArgument, Assert.Throws<DepzException>(() => s.Bind(s.ParallelRuns, inputs, bo)).Code);
                s.Bind(0, inputs, bo);
                s.RunBound(0);
                s.RunBound(0);   // again: the same buffers, no allocation
                for (var i = 0; i < plain.Count; i++) Assert.Equal(plain[i], bound[i]);
                Assert.Contains(plain[0], v => v != 0);
                bo.ForEach(t => t.Dispose());
            }
            finally { inputs.ForEach(t => t.Dispose()); }
        }

        [Fact]
        public void An_engine_class_this_binding_does_not_know_is_unknown()
        {
            Assert.Equal(new[] { "cpu", "igpu", "nvidia", "unknown" },
                new[] { NativeMethods.DEPZ_ENGINE_CLASS_CPU, NativeMethods.DEPZ_ENGINE_CLASS_IGPU, NativeMethods.DEPZ_ENGINE_CLASS_NVIDIA, 99 }
                    .Select(EngineInfo.EngineClassOf));
        }

        [Fact]
        public void The_current_inference_settings_are_the_last_configured()
        {
            var before = DepzInference.CurrentInferenceSettings();
            try
            {
                var mine = before with { TensorrtOptLevel = 4, EngineIndex = "file:///nowhere" };
                DepzInference.Configure(mine);
                Assert.Equal(mine, DepzInference.CurrentInferenceSettings());
            }
            finally { DepzInference.Configure(before); }
        }

        [Fact]
        public void The_engine_packs_list_verify_and_prune_an_engines_folder()
        {
            var dir = Repo.TempDir();
            try
            {
                var o = new EngineInstallOptions { EnginesDir = dir };
                var packs = DepzInference.ListEnginePacks(o);
                Assert.NotEmpty(packs.EnginesDir);
                Assert.NotEmpty(packs.Platform);
                var cpu = packs.Packs.Single(p => p.Name == "cpu");
                Assert.Contains("onnx-cpu", cpu.Engines);
                Assert.True(cpu.Offered);
                Assert.False(cpu.Installed);   // an empty folder
                Assert.All(cpu.Components, c => Assert.False(string.IsNullOrEmpty(c.Name)));
                // an empty folder: verify hashes only what ships with the SDK (the bundled libMNN
                // on aarch64), as the reference does
                var bundled = packs.Packs.SelectMany(p => p.Components)
                    .Where(c => c.Source == "bundled" && c.Installed).Select(c => c.Name).Distinct().Count();
                Assert.Equal(bundled, DepzInference.VerifyEngines(o));
                Assert.Equal(0, DepzInference.PruneEngines(o));
            }
            finally { Directory.Delete(dir, true); }
        }
    }
}
