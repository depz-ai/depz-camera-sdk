// SPDX-License-Identifier: Apache-2.0
using System;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>The examples, built by tools/run_tests.sh (DEPZ_EXAMPLES_DIR: one folder per
    /// example with its dll), run as a program would and checked by what they do.</summary>
    public class ExampleTests
    {
        static (int Code, string Out, string Err) Run(string example, params string[] args)
        {
            var dir = Environment.GetEnvironmentVariable("DEPZ_EXAMPLES_DIR");
            Skip.If(string.IsNullOrEmpty(dir), "DEPZ_EXAMPLES_DIR not set: the examples were not built");
            var dll = Path.Combine(dir!, example, example + ".dll");
            Assert.True(File.Exists(dll), dll);
            var psi = new ProcessStartInfo("dotnet") { RedirectStandardOutput = true, RedirectStandardError = true, UseShellExecute = false };
            psi.ArgumentList.Add(dll);
            foreach (var a in args) psi.ArgumentList.Add(a);
            using var p = Process.Start(psi)!;
            var o = p.StandardOutput.ReadToEndAsync();
            var e = p.StandardError.ReadToEndAsync();
            Assert.True(p.WaitForExit(180_000), $"{example} did not finish");
            return (p.ExitCode, o.Result, e.Result);
        }

        [SkippableFact]
        public void ListCameras_lists_what_the_scan_finds()
        {
            var (code, o, e) = Run("ListCameras");
            Assert.True(code == 0, e);
            Assert.Contains($"DEPZ SDK {DepzSdk.Version}", o);
            Assert.Contains("cameras: 0", o);   // tests.runsettings: no attached camera is seen
        }

        [SkippableFact]
        public void DepthToDisk_writes_one_depth_image_per_frame()
        {
            var outDir = Repo.TempDir();
            var (code, o, e) = Run("DepthToDisk", Repo.SampleMkv, outDir, "sgbm", "360x640", "5");
            Assert.True(code == 0, o + e);
            var files = Directory.GetFiles(outDir, "depth_*.pfm").OrderBy(f => f).ToArray();
            Assert.Equal(5, files.Length);
            var bytes = File.ReadAllBytes(files[0]);
            var header = "Pf\n640 360\n-1.0\n";
            Assert.Equal(header, Encoding.ASCII.GetString(bytes, 0, header.Length));
            Assert.Equal(header.Length + 640 * 360 * 4, bytes.Length);
            var depth = Enumerable.Range(0, 640 * 360).Select(i => BitConverter.ToSingle(bytes, header.Length + i * 4)).ToArray();
            var valid = depth.Where(d => d > 0).ToArray();
            Assert.True(valid.Length > 640 * 360 / 4, $"only {valid.Length} pixels with depth");
            Assert.InRange(valid.OrderBy(d => d).ElementAt(valid.Length / 2), 0.2f, 20f);   // a room, metres
        }

        /// <summary>No model: the source's eyes choose it - sgbm on two eyes; on one eye (an Odin's
        /// recording) the catalog's mono model, never the stereo default (model_needs_stereo). On an
        /// engine there is none of, the model is refused after it is chosen: no download.</summary>
        [SkippableFact]
        public void DepthToDisk_without_a_model_takes_one_for_the_sources_eyes()
        {
            var (code, o, e) = Run("DepthToDisk", Repo.SampleMkv, Repo.TempDir(), "", "", "2");
            Assert.True(code == 0, o + e);
            Assert.Contains("model sgbm 360x640 on -", o);
            Assert.Contains("wrote 2 depth frames", o);
            var mono = DepzInference.DefaultModel(mono: true);
            Assert.NotNull(mono);
            (code, o, e) = Run("DepthToDisk", Repo.Contracts("recording", "tiny_mono.mkv"), Repo.TempDir(), "", "", "1", "no-such-engine");
            Assert.Contains($"model {mono!.Value.Family} {mono.Value.Variant} on no-such-engine", o);
            Assert.DoesNotContain("model_needs_stereo", o + e);
            Assert.NotEqual(0, code);
        }

        [SkippableFact]
        public void CustomStage_finds_the_synthetic_shift_on_every_frame()
        {
            var (code, o, e) = Run("CustomStage");
            Assert.True(code == 0, o + e);
            Assert.Equal(5, o.Split('\n').Count(l => l.Contains("shift 4")));
            Assert.Contains("\"frames\":5", o);
        }
    }
}
