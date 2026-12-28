// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Net;
using System.Net.Sockets;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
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

        /// <summary>Answers every GET with `size` bytes (a whole answer, Connection: close) and
        /// records the paths asked for.</summary>
        sealed class PackServer : IDisposable
        {
            readonly TcpListener _listener = new TcpListener(IPAddress.Loopback, 0);
            readonly Thread _thread;
            readonly int _size;
            public readonly List<string> Paths = new List<string>();

            public PackServer(int size)
            {
                _size = size;
                _listener.Start();
                _thread = new Thread(Serve) { IsBackground = true };
                _thread.Start();
            }

            public string Url => "http://127.0.0.1:" + ((IPEndPoint)_listener.LocalEndpoint).Port + "/";

            void Serve()
            {
                var body = new byte[_size];
                for (var i = 0; i < body.Length; i++) body[i] = (byte)(i * 7);
                while (true)
                {
                    TcpClient client;
                    try { client = _listener.AcceptTcpClient(); }
                    catch (Exception) { return; }   // stopped
                    using (client)
                    using (var stream = client.GetStream())
                    {
                        try
                        {
                            var head = new StringBuilder();
                            var one = new byte[1];
                            while (!head.ToString().EndsWith("\r\n\r\n", StringComparison.Ordinal) && stream.Read(one, 0, 1) == 1)
                                head.Append((char)one[0]);
                            var line = head.ToString().Split('\n')[0].Split(' ');
                            if (line.Length > 1) lock (Paths) Paths.Add(line[1]);
                            var hdr = Encoding.ASCII.GetBytes("HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: " +
                                                              body.Length + "\r\nConnection: close\r\n\r\n");
                            stream.Write(hdr, 0, hdr.Length);
                            stream.Write(body, 0, body.Length);
                        }
                        catch (IOException) { }   // the client went away (a cancel)
                    }
                }
            }

            public void Dispose() => _listener.Stop();
        }

        const int Size = 1 << 20;

        [Fact]
        public void A_file_that_is_not_the_pinned_one_is_refused_after_its_download_is_reported()
        {
            var dir = Repo.TempDir();
            using var server = new PackServer(Size);
            var seen = new List<(string Stage, long Done, long Total)>();
            var e = Assert.Throws<DepzException>(() => DepzInference.InstallEngines(new[] { "cpu" },
                (stage, done, total) => { seen.Add((stage, done, total)); return true; },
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
            Assert.All(seen, s => Assert.Equal("download", s.Stage));
            Assert.Equal((long)Size, seen[seen.Count - 1].Done);
            Assert.Equal((long)Size, seen[seen.Count - 1].Total);
            Assert.False(Directory.Exists(Path.Combine(dir, "_runtimes")) &&
                         Directory.EnumerateFileSystemEntries(Path.Combine(dir, "_runtimes")).Any());
        }

        [Fact]
        public void Progress_returning_false_cancels_and_a_callback_exception_comes_back_as_it_is()
        {
            var dir = Repo.TempDir();
            using var server = new PackServer(Size);
            var options = new EngineInstallOptions { EnginesDir = dir, IndexMirror = server.Url };
            var e = Assert.Throws<DepzException>(() => DepzInference.InstallEngines(new[] { "cpu" }, (_, _, _) => false, options));
            Assert.Equal(ErrorCode.Aborted, e.Code);
            var mine = new InvalidOperationException("mine");
            // another folder: the cancelled download's .part would be resumed with a Range
            var other = options with { EnginesDir = Repo.TempDir() };
            var thrown = Assert.Throws<InvalidOperationException>(() =>
                DepzInference.InstallEngines(new[] { "cpu" }, (_, _, _) => throw mine, other));
            Assert.Same(mine, thrown);
        }

        [Fact]
        public void The_packs_are_checked_before_anything_is_downloaded()
        {
            var dir = Repo.TempDir();
            using var server = new PackServer(Size);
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

        [Fact]
        public void A_model_on_an_engine_whose_pack_is_missing_names_the_csharp_call()
        {
            // an engine whose pack this host lacks (the shared folder is the user's: only read here)
            var missing = DepzInference.DescribeEngines().FirstOrDefault(e => !e.Installed &&
                e.UnavailableReason.StartsWith("engine pack not installed: depz engines install ", StringComparison.Ordinal));
            if (missing == null) return;   // every pack offered here is installed
            // the engine is resolved before the model file is read: no model, no network
            var ex = Assert.Throws<DepzException>(() => ModelSession.Open(missing.Slug, Path.Combine(Repo.TempDir(), "none.onnx")));
            Assert.Equal(ErrorCode.Unavailable, ex.Code);
            Assert.Contains("DepzInference.InstallEngines(new[] { \"", ex.Message);
            Assert.DoesNotContain("depz engines install", ex.Message);
            Assert.StartsWith("depz engines install ", (string)ex.Details["install"]!);
        }
    }
}
