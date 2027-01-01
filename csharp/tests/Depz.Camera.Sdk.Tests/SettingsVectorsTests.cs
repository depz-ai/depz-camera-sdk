// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.Json;
using System.Text.Json.Nodes;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>Settings.FromEnv over contracts/settings.json from_env (the reference's vectors): the
    /// fields with "c": true compared, a refusal's code. The process's environment is never changed
    /// from managed code on Linux and macOS (libc setenv/getenv from .NET crashed the test host: the
    /// runtime keeps its own copy of the block): there tools/run_tests.sh starts one process per vector
    /// with its variables set (DEPZ_TEST_SETTINGS_VECTOR names it), as the stand-in camera's step does.
    /// On Windows .NET writes the process's block, so one test sets each vector in turn.</summary>
    public static class SettingsVectors
    {
        public static List<JsonElement> Fields(JsonElement root) =>
            root.GetProperty("settings").EnumerateArray().Where(f => f.GetProperty("c").GetBoolean()).ToList();

        public static JsonDocument Load() => JsonDocument.Parse(File.ReadAllText(Repo.Contracts("settings.json")));

        /// <summary>FromEnv in this process's environment against the vector c; the differences.</summary>
        public static List<string> Check(JsonElement c, List<JsonElement> fields)
        {
            var problems = new List<string>();
            var what = c.GetProperty("what").GetString();
            var error = c.GetProperty("error");
            Settings? s = null;
            string? code = null;
            try { s = Settings.FromEnv(); }
            catch (DepzException e) { code = e.Code.Value(); }
            if (error.ValueKind == JsonValueKind.String)
            {
                if (code != error.GetString()) problems.Add($"{what}: expected {error.GetString()}, got {code ?? "settings"}");
                return problems;
            }
            if (s == null) { problems.Add($"{what}: refused ({code})"); return problems; }
            var got = Json(s);
            foreach (var f in fields)
            {
                var name = f.GetProperty("field").GetString()!;
                var want = c.GetProperty("settings").GetProperty(name).GetRawText();
                var have = got.TryGetPropertyValue(name, out var v) ? (v?.ToJsonString() ?? "null") : "<missing>";
                if (Canon(want) != Canon(have)) problems.Add($"{what}: {name} {have}, the reference {want}");
            }
            return problems;
        }

        /// <summary>One spelling of a value; a number by its value (2.0 of the vectors is 2 here).</summary>
        static string Canon(string json)
        {
            var node = JsonNode.Parse(json);
            return node is JsonValue v && v.GetValue<JsonElement>().ValueKind == JsonValueKind.Number
                ? v.GetValue<double>().ToString("R", System.Globalization.CultureInfo.InvariantCulture)
                : node?.ToJsonString() ?? "null";
        }

        /// <summary>The settings as the vectors write them (Python's Settings fields).</summary>
        static JsonObject Json(Settings s) => new JsonObject
        {
            ["cache_dir"] = s.CacheDir,
            ["data_dir"] = s.DataDir,
            ["calibration_web"] = s.CalibrationWeb,
            ["calibration_web_url"] = s.CalibrationWebUrl,
            ["calibration_web_timeout_s"] = s.CalibrationWebTimeoutS,
            ["calibration_cache"] = s.CalibrationCache,
            ["correction_local_copy"] = s.CorrectionLocalCopy,
            ["correction_store"] = s.CorrectionStore,
            ["recalibration"] = s.Recalibration?.ToString().ToLowerInvariant(),
            ["recalibration_held_terms"] = new JsonArray(new (string Name, CorrectionTerms Bit)[]
                {
                    ("pitch", CorrectionTerms.Pitch), ("roll", CorrectionTerms.Roll),
                    ("ty", CorrectionTerms.Ty), ("yaw", CorrectionTerms.Yaw),
                }.Where(t => (s.RecalibrationHeldTerms & t.Bit) != 0).Select(t => (JsonNode)JsonValue.Create(t.Name)!).ToArray()),
            ["linux_backend"] = s.LinuxBackend == LinuxBackend.Usbfs ? "usbfs" : "v4l2",
            ["camera_clock"] = s.CameraClock,
            ["progress"] = s.Progress.ToString().ToLowerInvariant(),
        };
    }

    /// <summary>One vector, in a process tools/run_tests.sh started with its variables (Linux, macOS).</summary>
    [Trait("Category", "SettingsEnv")]
    public class SettingsVectorProcessTests
    {
        [SkippableFact]
        public void FromEnv_of_the_vector_this_process_was_started_with()
        {
            var what = Environment.GetEnvironmentVariable("DEPZ_TEST_SETTINGS_VECTOR");
            Skip.If(string.IsNullOrEmpty(what), "run by tools/run_tests.sh's settings step (DEPZ_TEST_SETTINGS_VECTOR set at the process start)");
            using var doc = SettingsVectors.Load();
            var root = doc.RootElement;
            var c = root.GetProperty("from_env").EnumerateArray().Single(v => v.GetProperty("what").GetString() == what);
            // the process was started with exactly the vector's variables of the base's settings
            foreach (var p in c.GetProperty("environ").EnumerateObject())
                Assert.Equal(p.Value.GetString(), Environment.GetEnvironmentVariable(p.Name) ?? "");
            var problems = SettingsVectors.Check(c, SettingsVectors.Fields(root));
            Assert.True(problems.Count == 0, string.Join("\n", problems));
            // a variable that is refused is an ordinary error of the SDK, and Configure gets past it
            if (c.GetProperty("error").ValueKind == JsonValueKind.String)
                Assert.Equal(c.GetProperty("error").GetString(), Assert.Throws<DepzException>(() => DepzSdk.CurrentSettings).Code.Value());
            var mine = new Settings { CalibrationWeb = false, CalibrationCache = false, CorrectionLocalCopy = false };
            DepzSdk.Configure(mine);
            Assert.Same(mine, DepzSdk.CurrentSettings);
        }
    }

    /// <summary>Every vector in this process (Windows: .NET writes the process's block). Serial: the
    /// variables are the process's.</summary>
    [Collection(ProcessEnvironment.Name)]
    public class SettingsVectorsTests
    {
        [SkippableFact]
        public void FromEnv_matches_the_reference_vectors()
        {
            Skip.IfNot(OperatingSystem.IsWindows(), "on Linux and macOS one process per vector (tools/run_tests.sh)");
            using var doc = SettingsVectors.Load();
            var root = doc.RootElement;
            var fields = SettingsVectors.Fields(root);
            var cases = root.GetProperty("from_env").EnumerateArray().ToList();
            var names = root.GetProperty("settings").EnumerateArray()
                .Where(f => f.TryGetProperty("variable", out var v) && v.ValueKind == JsonValueKind.String)
                .Select(f => f.GetProperty("variable").GetString()!)
                .Concat(cases.SelectMany(c => c.GetProperty("environ").EnumerateObject().Select(p => p.Name)))
                .Distinct().ToList();
            var saved = names.ToDictionary(n => n, Environment.GetEnvironmentVariable);
            var problems = new List<string>();
            try
            {
                foreach (var c in cases)
                {
                    foreach (var n in names) Environment.SetEnvironmentVariable(n, null);
                    // an empty value: .NET removes the variable on SetEnvironmentVariable(n, ""), so a
                    // vector with one is the run_tests step's (Linux, macOS) alone
                    var env = c.GetProperty("environ").EnumerateObject().ToList();
                    if (env.Any(p => p.Value.GetString() == "")) continue;
                    foreach (var p in env) Environment.SetEnvironmentVariable(p.Name, p.Value.GetString());
                    problems.AddRange(SettingsVectors.Check(c, fields));
                }
            }
            finally
            {
                foreach (var kv in saved) Environment.SetEnvironmentVariable(kv.Key, kv.Value);
            }
            Assert.True(problems.Count == 0, string.Join("\n", problems));
            Assert.Contains(cases, c => c.GetProperty("environ").TryGetProperty("DEPZ_LINUX_BACKEND", out _));
        }
    }

    /// <summary>The tests that change the process's environment run alone.</summary>
    [CollectionDefinition(Name, DisableParallelization = true)]
    public class ProcessEnvironment
    {
        public const string Name = "process environment";
    }
}
