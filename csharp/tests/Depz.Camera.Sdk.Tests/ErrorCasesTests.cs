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
    /// <summary>The cases of contracts/sdk/error_cases.json that have a C# call, through the public
    /// interface: each gives a DepzException with the case's code (as the Java port's ErrorsTest and the
    /// client's test_client_surface.py). A case whose argument C#'s types cannot express (a number
    /// where a string goes, a word where an enum goes) is counted as typed; a case without a C# call
    /// yet is counted as such; both are printed in the PARITY line.</summary>
    public class ErrorCasesTests
    {
        readonly ITestOutputHelper _out;
        public ErrorCasesTests(ITestOutputHelper output)
        {
            _out = output;
            DepzSdk.Configure(new Settings { CorrectionStore = false, CalibrationWeb = false, CalibrationCache = false, CorrectionLocalCopy = false });
        }

        sealed class Typed : Exception { public Typed(string why) : base(why) { } }

        static readonly JsonElement Doc =
            JsonDocument.Parse(File.ReadAllText(Repo.Contracts("sdk", "error_cases.json"))).RootElement;

        /// <summary>"&lt;contracts path&gt;#/&lt;json pointer&gt;".</summary>
        static JsonElement Pointer(string reference)
        {
            var parts = reference.Split('#', 2);
            var v = JsonDocument.Parse(File.ReadAllText(Repo.Contracts(parts[0].Split('/')))).RootElement;
            foreach (var k in parts[1].Substring(1).Split('/'))
                v = v.ValueKind == JsonValueKind.Array ? v[int.Parse(k)] : v.GetProperty(k);
            return v;
        }

        static object? Resolve(JsonElement a)
        {
            switch (a.ValueKind)
            {
                case JsonValueKind.String: return a.GetString();
                case JsonValueKind.Number: return a.GetDouble();
                case JsonValueKind.Null: return null;
                case JsonValueKind.Object:
                    if (a.TryGetProperty("$json_of", out var j)) return Pointer(j.GetString()!).GetRawText();
                    if (a.TryGetProperty("$float", out var f))
                        return f.GetString() switch { "nan" => double.NaN, "inf" => double.PositiveInfinity, _ => double.NegativeInfinity };
                    if (a.TryGetProperty("$missing_path", out var m))
                        return Path.Combine(Path.GetTempPath(), "depz-csharp-error-cases", m.GetString()!);
                    if (a.TryGetProperty("$file", out var file))
                    {
                        var d = Directory.CreateTempSubdirectory("depz-csharp-error-cases").FullName;
                        var p = Path.Combine(d, file.GetString()!);
                        File.WriteAllText(p, a.GetProperty("text").GetString());
                        return p;
                    }
                    return a;
                default: return a;
            }
        }

        static string Str(object? a) => a as string ?? throw new Typed("a string in C#");
        static double Num(object? a) => a is double d ? d : throw new Typed("a number in C#");

        static Calibration TheCalibration()
        {
            var o = Doc.GetProperty("objects").GetProperty("calibration");
            return Calibration.FromJson(Str(Resolve(o.GetProperty("args")[0])));
        }

        /// <summary>A pipeline on the contract's tiny recording with this config: made and given back.</summary>
        static void PipelineWith(PipelineConfig config)
        {
            using var src = new MkvSource(Repo.Contracts("recording", "tiny_stereo.mkv"), ReplayMode.EveryFrame, loop: false, pacePlayback: false);
            using var p = new Pipeline(src, Array.Empty<Stage>(), config);
            _ = p.Info;
        }

        static readonly Dictionary<string, Action<JsonElement, List<object?>>> Calls = new()
        {
            ["depz_camera_sdk:Calibration.from_json"] = (c, a) => Calibration.FromJson(Str(a[0])).Dispose(),
            ["Calibration.rescaled"] = (c, a) =>
            {
                using var cal = TheCalibration();
                cal.Rescaled((int)Num(a[0]), (int)Num(a[1])).Dispose();
            },
            ["Calibration.control_set"] = (c, a) =>
            {
                using var cal = TheCalibration();
                if (a[1] is string s) cal.WithControl(Str(a[0]), s).Dispose();
                else cal.WithControl(Str(a[0]), Num(a[1])).Dispose();
            },
            ["depz_camera_sdk:PipelineConfig"] = (c, a) =>
            {
                var kw = c.GetProperty("kwargs");
                if (kw.EnumerateObject().Count() != 1 || !kw.TryGetProperty("no_frames_after_s", out var v))
                    throw new Typed("typed in C#: " + string.Join(",", kw.EnumerateObject().Select(p => p.Name)));
                // checked where it is used: depz_pipeline_create
                PipelineWith(new PipelineConfig { NoFramesAfterS = v.GetDouble() });
            },
            ["depz_camera_sdk:InferenceRoi"] = (c, a) => PipelineWith(new PipelineConfig
            {
                Roi = new InferenceRoi(Num(a[0]), Num(a[1]), Num(a[2]), Num(a[3])) { FrameWidth = (int)Num(a[4]) },
            }),
            ["depz_camera_sdk_inference:build_inference"] = (c, a) =>
            {
                string? engine = c.TryGetProperty("kwargs", out var kw) && kw.TryGetProperty("engine", out var e) ? e.GetString() : null;
                DepzInference.BuildInference(Str(a[0]), Str(a[1]), engine).Dispose();
            },
            ["depz_camera_sdk_inference:input_size_support"] = (c, a) => DepzInference.InputSizeSupport(Str(a[0])),
            ["depz_camera_sdk_inference.engines:parse_engine_slug"] = (c, a) => DepzInference.ParseEngineSlug(Str(a[0])),
            ["depz_camera_sdk_inference:download_model"] = (c, a) => DepzInference.DownloadModel(Str(a[0]), Str(a[1])),
        };

        [Fact]
        public void The_error_cases_with_a_csharp_call_give_their_code()
        {
            int run = 0, passed = 0, typed = 0, noCall = 0;
            var bad = new List<string>();
            var cases = Doc.GetProperty("cases").EnumerateArray().ToList();
            foreach (var c in cases)
            {
                var id = c.GetProperty("id").GetString();
                var want = c.GetProperty("code").GetString();
                if (!Calls.TryGetValue(c.GetProperty("call").GetString()!, out var call)) { noCall++; continue; }
                var args = c.TryGetProperty("args", out var aa) && aa.ValueKind == JsonValueKind.Array
                    ? aa.EnumerateArray().Select(Resolve).ToList() : new List<object?>();
                try
                {
                    call(c, args);
                    run++;
                    bad.Add($"{id}: no error, want {want}");
                }
                catch (Typed) { typed++; }
                catch (DepzException e)
                {
                    run++;
                    if (e.Code.Value() == want) passed++;
                    else bad.Add($"{id}: {e.Code.Value()} ({e.Message}), want {want}");
                }
                catch (Exception e)
                {
                    run++;
                    bad.Add($"{id}: {e.GetType().Name}: {e.Message} (not a DepzException), want {want}");
                }
            }
            _out.WriteLine($"PARITY error-cases {passed}/{run} ({typed} not expressible in C#'s types, {noCall} without a C# call yet, of {cases.Count})");
            Assert.True(bad.Count == 0, $"{bad.Count} mismatches:\n" + string.Join("\n", bad));
            Assert.True(run >= 10, $"cases run: {run}");
        }
    }
}
