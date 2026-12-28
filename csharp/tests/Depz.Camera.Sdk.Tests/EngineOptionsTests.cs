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
    /// <summary>EngineOptions (Python: build_inference's engine_options) through
    /// depz_inference_create_with_options: the reference's vectors
    /// (contracts/models/engine_options.json) for the engines every pod has - a classical
    /// matcher (no engine) and onnx-cpu where the host has it - and what the binding checks
    /// itself.</summary>
    public class EngineOptionsTests
    {
        readonly ITestOutputHelper _out;
        public EngineOptionsTests(ITestOutputHelper o) { _out = o; DepzSdk.Configure(new Settings { CorrectionStore = false, CalibrationWeb = false, CalibrationCache = false, CorrectionLocalCopy = false }); }

        // the model each engine of the vectors runs here (options are checked before anything
        // is downloaded: a taken one then fails later, never with invalid_argument)
        static readonly Dictionary<string, (string Slug, string Variant)> ModelOf = new()
        {
            [""] = ("sgbm", "360x640"),
            ["onnx-cpu"] = ("lightstereo", "s-sceneflow-opt-256x512"),
        };

        /// <summary>A vector's options as EngineOptions; null when the binding's types cannot
        /// say them (a typed field given text, a bool or a fraction: C# refuses that at compile time).</summary>
        static EngineOptions? Of(JsonElement options)
        {
            var o = new EngineOptions();
            var extras = new Dictionary<string, string>();
            foreach (var p in options.EnumerateObject())
            {
                switch (p.Name)
                {
                    case "num_threads" or "max_concurrent_runs":
                        if (p.Value.ValueKind != JsonValueKind.Number || !p.Value.TryGetInt32(out var n)) return null;
                        o = p.Name == "num_threads" ? o with { NumThreads = n } : o with { MaxConcurrentRuns = n };
                        break;
                    case "cpus":
                        if (p.Value.ValueKind == JsonValueKind.String)
                        {
                            var c = p.Value.GetString() switch { "big" => EngineCpus.Big, "little" => EngineCpus.Little, "all" => EngineCpus.All, _ => (EngineCpus?)null };
                            if (c == null) return null;
                            o = o with { Cpus = c.Value };
                        }
                        else if (p.Value.ValueKind == JsonValueKind.Array && p.Value.EnumerateArray().All(x => x.ValueKind == JsonValueKind.Number))
                            o = o with { CpuList = p.Value.EnumerateArray().Select(x => x.GetInt32()).ToArray() };
                        else return null;
                        break;
                    default:
                        extras[p.Name] = p.Value.GetRawText();
                        break;
                }
            }
            return extras.Count > 0 ? o with { Extras = extras } : o;
        }

        static bool SameJson(JsonElement a, JsonElement b) => (a.ValueKind, b.ValueKind) switch
        {
            (JsonValueKind.Object, JsonValueKind.Object) =>
                a.EnumerateObject().Count() == b.EnumerateObject().Count()
                && a.EnumerateObject().All(p => b.TryGetProperty(p.Name, out var q) && SameJson(p.Value, q)),
            (JsonValueKind.Array, JsonValueKind.Array) =>
                a.GetArrayLength() == b.GetArrayLength() && a.EnumerateArray().Zip(b.EnumerateArray(), SameJson).All(x => x),
            _ => a.GetRawText() == b.GetRawText(),
        };

        [Fact]
        public void The_references_vectors_are_taken_and_refused_as_the_reference_does()
        {
            var doc = JsonDocument.Parse(File.ReadAllText(Repo.Contracts("models", "engine_options.json")));
            var ran = 0;
            var here = DepzInference.DescribeEngines().Where(e => e.Available).Select(e => e.Slug).ToHashSet();
            var absent = new SortedSet<string>();
            foreach (var c in doc.RootElement.GetProperty("cases").EnumerateArray())
            {
                var engine = c.GetProperty("engine").ValueKind == JsonValueKind.Null ? "" : c.GetProperty("engine").GetString()!;
                if (!ModelOf.TryGetValue(engine, out var model)) continue;
                // an engine this host lacks is refused as unavailable first
                if (engine != "" && !here.Contains(engine)) { absent.Add(engine); continue; }
                var options = Of(c.GetProperty("options"));
                if (options == null) continue;
                ran++;
                var what = $"{(engine == "" ? "(classical)" : engine)} {c.GetProperty("options").GetRawText()}";
                DepzException? error = null;
                try { DepzInference.BuildInference(model.Slug, model.Variant, engine == "" ? null : engine, options: options).Dispose(); }
                catch (DepzException e) { error = e; }
                _out.WriteLine($"{what}: {(error == null ? "built" : error.Code.Value() + " " + error.DetailsJson)}");
                if (c.GetProperty("ok").GetBoolean())
                {
                    Assert.True(error?.Code != ErrorCode.InvalidArgument, $"{what} was refused: {error?.Message}");
                    continue;
                }
                Assert.True(error != null, $"{what} was taken");
                Assert.Equal(c.GetProperty("code").GetString(), error!.Code.Value());
                using var details = JsonDocument.Parse(error.DetailsJson);
                Assert.True(SameJson(c.GetProperty("details"), details.RootElement),
                    $"{what}: details {error.DetailsJson}, the reference's {c.GetProperty("details").GetRawText()}");
            }
            _out.WriteLine($"{ran} vectors ran; engines not on this host: {string.Join(", ", absent)}");
            // the classical matcher's vectors always run; onnx-cpu's where the host has it
            Assert.True(ran >= (absent.Count == 0 ? 20 : 2), $"only {ran} vectors ran");
        }

        [Fact]
        public void No_options_and_empty_options_are_the_same_model()
        {
            using var none = DepzInference.BuildInference("sgbm", "360x640");
            using var empty = DepzInference.BuildInference("sgbm", "360x640", options: new EngineOptions());
            Assert.Equal(none.Info, empty.Info);
            Assert.Equal(1, empty.Info.MaxConcurrentRuns);   // a model without an engine
        }

        [Fact]
        public void Download_model_gives_the_files_it_fetched()
        {
            // depz_model_files: none for a classical matcher (nothing is fetched); a model the
            // catalog does not have is refused before anything is
            Assert.Empty(DepzInference.DownloadModel("sgbm", "360x640"));
            var e = Assert.Throws<DepzException>(() => DepzInference.DownloadModel("no-such-model", "360x640"));
            Assert.Equal(ErrorCode.NotFound, e.Code);
        }

        [Fact]
        public void Download_model_gives_the_prebuilt_mnn_file_in_its_key_folder()
        {
            // a temporary cache and an empty file:// mirror (nothing reaches the network); the
            // family's prebuilt .mnn of contracts/models/artifacts.json, as a download leaves it
            var tmp = Directory.CreateTempSubdirectory("depz-dl-").FullName;
            var mirror = Directory.CreateDirectory(Path.Combine(tmp, "mirror")).FullName;
            var before = DepzSdk.CurrentSettings;
            DepzSdk.Configure(before with { CacheDir = Path.Combine(tmp, "cache") });
            DepzInference.Configure(new InferenceSettings { ModelIndex = new Uri(mirror + Path.DirectorySeparatorChar).AbsoluteUri });
            try
            {
                using var doc = JsonDocument.Parse(File.ReadAllText(Path.Combine(Repo.Root, "contracts", "models", "artifacts.json")));
                var art = doc.RootElement.GetProperty("artifacts").EnumerateArray()
                    .Single(a => a.GetProperty("engine").GetString() == "mnn" && a.GetProperty("family").GetString() == "lite-any-stereo");
                var want = Path.Combine(tmp, "cache", "models", "lite-any-stereo", "mnn",
                    art.GetProperty("key").GetString()![..16], "model.mnn");
                var e = Assert.Throws<DepzException>(() => DepzInference.DownloadModel("lite-any-stereo", "v2-s-320x192", "mnn"));
                Assert.Equal(ErrorCode.DownloadFailed, e.Code);
                Assert.False(File.Exists(want));
                Directory.CreateDirectory(Path.GetDirectoryName(want)!);
                using (var f = File.Create(want)) f.SetLength(art.GetProperty("file").GetProperty("size_bytes").GetInt64());
                Assert.Equal(new[] { Path.GetFullPath(want) },
                    DepzInference.DownloadModel("lite-any-stereo", "v2-s-320x192", "mnn").Select(Path.GetFullPath));
            }
            finally
            {
                DepzSdk.Configure(before);           // its own context again (the mirror was this one's)
                Directory.Delete(tmp, true);
            }
        }

        [Fact]
        public void The_inference_settings_stay_when_the_sdk_is_configured_again()
        {
            var tmp = Directory.CreateTempSubdirectory("depz-inf-").FullName;
            var mirror = Directory.CreateDirectory(Path.Combine(tmp, "mirror")).FullName;
            var before = DepzSdk.CurrentSettings;
            var inference = DepzInference.CurrentInferenceSettings();
            DepzInference.Configure(inference with { ModelIndex = new Uri(mirror + Path.DirectorySeparatorChar).AbsoluteUri });
            try
            {
                DepzSdk.Configure(before with { CacheDir = Path.Combine(tmp, "cache") });   // a new native context
                var e = Assert.Throws<DepzException>(() => DepzInference.DownloadModel("lite-any-stereo", "v2-s-320x192", "mnn"));
                Assert.Equal(ErrorCode.DownloadFailed, e.Code);   // the empty mirror was asked, not depz.ai
                Assert.Contains("mirror", e.ToString());
            }
            finally
            {
                DepzInference.Configure(inference);
                DepzSdk.Configure(before);
                Directory.Delete(tmp, true);
            }
        }

        [Fact]
        public void A_refused_option_is_named()
        {
            var e = Assert.Throws<DepzException>(() =>
                DepzInference.BuildInference("sgbm", "360x640", options: new EngineOptions { Extras = new Dictionary<string, string> { ["do_models_cache"] = "true" } }));
            Assert.Equal(ErrorCode.InvalidArgument, e.Code);
            Assert.Contains("do_models_cache", e.Message);
        }

        [Fact]
        public void Cpus_and_a_cpu_list_are_one_option()
        {
            var both = new EngineOptions { Cpus = EngineCpus.Big, CpuList = new[] { 0, 1 } };
            var e = Assert.Throws<DepzException>(() => DepzInference.BuildInference("sgbm", "360x640", options: both));
            Assert.Equal((ErrorCode.InvalidArgument, "cpus"), (e.Code, (string?)e.Details["option"]));
            var tooMany = new EngineOptions { CpuList = Enumerable.Range(0, 65).ToArray() };
            e = Assert.Throws<DepzException>(() => DepzInference.BuildInference("sgbm", "360x640", options: tooMany));
            Assert.Equal((ErrorCode.InvalidArgument, "cpus"), (e.Code, (string?)e.Details["option"]));
        }
    }
}
