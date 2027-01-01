// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>DepzInference.InstallEngines over depz_engines_install, against a pack server on
    /// 127.0.0.1 (no network): the options reach the library (the folder, the mirror), progress
    /// reports the download, a cancel and a callback's exception come back, a file that is not the
    /// pinned one is refused; and the "engine pack not installed" message names the C# call.</summary>
    public class EngineInstallTests
    {
        public EngineInstallTests() { DepzSdk.Configure(new Settings { CorrectionStore = false, CalibrationWeb = false, CalibrationCache = false, CorrectionLocalCopy = false }); }

        const int Size = 1 << 20;

        [Fact]
        public void A_file_that_is_not_the_pinned_one_is_refused_after_its_download_is_reported()
        {
            var dir = Repo.TempDir();
            using var server = new LocalServer(LocalServer.Bytes(Size));
            var seen = new List<ProgressEvent>();
            var e = Assert.Throws<DepzException>(() => DepzInference.InstallEngines(new[] { "cpu" },
                p => { seen.Add(p); return true; },
                new EngineInstallOptions { EnginesDir = dir, IndexMirror = server.Url }));
            Assert.Equal(ErrorCode.DownloadFailed, e.Code);
            Assert.Equal("the downloaded file is not the pinned one", e.Message);
            Assert.Equal((long)Size, Convert.ToInt64(e.Details["size"]));
            Assert.True(e.Details.ContainsKey("expected_sha256"));
            // the mirror got the pinned file's own name, under the folder given
            Assert.Contains(server.Paths, p => p.EndsWith(".whl", StringComparison.Ordinal));
            Assert.StartsWith(server.Url, (string)e.Details["url"]!);
            Assert.True(Directory.Exists(Path.Combine(dir, "_downloads")));
            Assert.NotEmpty(seen);
            Assert.All(seen, s => Assert.Equal(ProgressStep.Engines, s.Step));
            Assert.Equal(ProgressState.Begin, seen[0].State);
            Assert.Null(seen[0].Done);
            Assert.False(string.IsNullOrEmpty(seen[0].Name));
            Assert.Equal(ProgressState.Stopped, seen[seen.Count - 1].State);
            Assert.Equal((long)Size, seen[seen.Count - 1].Done);
            Assert.True(seen[seen.Count - 1].Total > Size);   // the pinned file's size, not what the server says
            Assert.False(Directory.Exists(Path.Combine(dir, "_runtimes")) &&
                         Directory.EnumerateFileSystemEntries(Path.Combine(dir, "_runtimes")).Any());
        }

        [Fact]
        public void Progress_returning_false_cancels_and_a_callback_exception_comes_back_as_it_is()
        {
            var dir = Repo.TempDir();
            using var server = new LocalServer(LocalServer.Bytes(Size));
            var options = new EngineInstallOptions { EnginesDir = dir, IndexMirror = server.Url };
            var e = Assert.Throws<DepzException>(() => DepzInference.InstallEngines(new[] { "cpu" }, _ => false, options));
            Assert.Equal(ErrorCode.Aborted, e.Code);
            var mine = new InvalidOperationException("mine");
            // another folder: the cancelled download's .part would be resumed with a Range
            var other = options with { EnginesDir = Repo.TempDir() };
            var thrown = Assert.Throws<InvalidOperationException>(() =>
                DepzInference.InstallEngines(new[] { "cpu" }, _ => throw mine, other));
            Assert.Same(mine, thrown);
        }

        [Fact]
        public void The_packs_are_checked_before_anything_is_downloaded()
        {
            var dir = Repo.TempDir();
            using var server = new LocalServer(LocalServer.Bytes(Size));
            var options = new EngineInstallOptions { EnginesDir = dir, IndexMirror = server.Url };
            Assert.Equal(ErrorCode.InvalidArgument,
                Assert.Throws<DepzException>(() => DepzInference.InstallEngines(Array.Empty<string>(), null, options)).Code);
            Assert.Equal(ErrorCode.InvalidArgument,
                Assert.Throws<DepzException>(() => DepzInference.InstallEngines(new[] { "cpu,dml" }, null, options)).Code);
            var unknown = Assert.Throws<DepzException>(() => DepzInference.InstallEngines(new[] { "no-such-pack" }, null, options));
            Assert.Equal(ErrorCode.NotFound, unknown.Code);
            Assert.Equal("no-such-pack", unknown.Details["pack"]);
            Assert.Contains("cpu", (IEnumerable<object?>)unknown.Details["packs"]!);
            // a pack under a licence: refused until it is accepted (where the pack has files)
            var x64 = RuntimeInformation.OSArchitecture == Architecture.X64;
            if (x64 && (RuntimeInformation.IsOSPlatform(OSPlatform.Linux) || RuntimeInformation.IsOSPlatform(OSPlatform.Windows)))
            {
                var licence = Assert.Throws<DepzException>(() => DepzInference.InstallEngines(new[] { "cuda12-bundled" }, null, options));
                Assert.Equal(ErrorCode.InvalidArgument, licence.Code);
                Assert.Equal("nvidia", licence.Details["licence"]);
            }
            Assert.Empty(server.Paths);
        }

        [Fact]
        public void An_archive_that_is_not_there_is_refused_without_network()
        {
            var dir = Repo.TempDir();
            var e = Assert.Throws<DepzException>(() => DepzInference.InstallEnginesFrom(Path.Combine(dir, "none.tar"), null,
                new EngineInstallOptions { EnginesDir = dir }));
            Assert.NotEqual(ErrorCode.Internal, e.Code);
        }

        [Fact]
        public void Engine_pack_not_installed_names_the_csharp_call()
        {
            var details = new Dictionary<string, object?> { ["install"] = "depz engines install cuda12-bundled", ["engine"] = "onnx-cuda" };
            Assert.Equal("engine pack not installed: DepzInference.InstallEngines(new[] { \"cuda12-bundled\" })",
                DepzInference.NameInstallCall("engine pack not installed: depz engines install cuda12-bundled", details));
            Assert.Equal("ONNX Runtime 1.20 is too old: pip install -U \"onnxruntime>=1.26\" or DepzInference.InstallEngines(new[] { \"cpu\" })",
                DepzInference.NameInstallCall("ONNX Runtime 1.20 is too old: pip install -U \"onnxruntime>=1.26\" or depz engines install cpu",
                    new Dictionary<string, object?> { ["install"] = "depz engines install cpu" }));
            Assert.Equal("the installed x is refused (DepzInference.InstallEngines(new[] { \"cpu\" }))",
                DepzInference.NameInstallCall("the installed x is refused", new Dictionary<string, object?> { ["install"] = "depz engines install cpu" }));
            // anything else is left as the library said it
            Assert.Equal("m", DepzInference.NameInstallCall("m", new Dictionary<string, object?>()));
            Assert.Equal("m", DepzInference.NameInstallCall("m", new Dictionary<string, object?> { ["install"] = "apt install libcurl4" }));
        }

        [SkippableFact]
        public void A_model_on_an_engine_whose_pack_is_missing_names_the_csharp_call()
        {
            // an engine whose pack this host lacks (the shared folder is the user's: only read here)
            var missing = DepzInference.DescribeEngines().FirstOrDefault(e => !e.Installed &&
                e.UnavailableReason.StartsWith("engine pack not installed: depz engines install ", StringComparison.Ordinal));
            Skip.If(missing == null, "every engine pack offered here is installed");
            // the engine is resolved before the model file is read: no model, no network
            var ex = Assert.Throws<DepzException>(() => ModelSession.Open(missing!.Slug, Path.Combine(Repo.TempDir(), "none.onnx")));
            Assert.Equal(ErrorCode.Unavailable, ex.Code);
            Assert.Contains("DepzInference.InstallEngines(new[] { \"", ex.Message);
            Assert.DoesNotContain("depz engines install", ex.Message);
            Assert.StartsWith("depz engines install ", (string)ex.Details["install"]!);
        }
    }
}
