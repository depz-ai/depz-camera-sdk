// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;
using Depz.Camera.Sdk.Interop;
using Depz.Camera.Sdk.Native;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>The progress events: every case of contracts/sdk/progress_vectors.json as a program gets it, a slow, a
    /// cut and a cancelled download from a server on 127.0.0.1, the engine, the pipeline's start and its first
    /// picture, DepzSdk.SetProgress, a call's own function, and the thread of a window.</summary>
    public class ProgressTests
    {
        const string Family = "lightstereo", Variant = "s-sceneflow-opt-256x512", Engine = "onnx-cpu";

        static readonly Settings Offline = new Settings
        {
            CorrectionStore = false, CalibrationWeb = false, CalibrationCache = false, CorrectionLocalCopy = false,
        };

        public ProgressTests() { DepzSdk.Configure(Offline); }

        static Dictionary<string, object?> Doc(string name) =>
            (Dictionary<string, object?>)Json.Parse(File.ReadAllText(Repo.Contracts("sdk", name)))!;

        static string Snake(Enum v) => string.Concat(v.ToString().Select((c, i) => char.IsUpper(c) ? (i > 0 ? "_" : "") + char.ToLowerInvariant(c) : c.ToString()));

        static int Index<T>(object? word) where T : struct, Enum =>
            Convert.ToInt32(Enum.GetValues<T>().Single(v => Snake(v) == (string)word! || (Convert.ToInt32(v) == 0 && (string)word! == "")));

        /// <summary>The begins and ends alone: a busy machine has a "going" between them.</summary>
        static string[] Edges(List<ProgressEvent> events) => Words(events.Where(e => e.State != ProgressState.Going).ToList());

        static string[] Words(List<ProgressEvent> events)
        {
            var all = events.Select(e => string.Join(" ", new[]
            {
                Snake(e.Step), e.State == ProgressState.Going ? "" : Snake(e.State), Convert.ToInt32(e.Detail) == 0 ? "" : Snake(e.Detail),
            }.Where(w => w.Length > 0))).ToList();
            return all.Where((w, i) => i == 0 || all[i - 1] != w).ToArray();   // each once in a row
        }

        [Fact]
        public unsafe void Every_event_of_the_vectors_arrives_as_it_is()
        {
            var cases = ((List<object?>)Doc("progress_vectors.json")["cases"]!).Cast<Dictionary<string, object?>>().ToList();
            Assert.NotEmpty(cases);
            foreach (var c in cases)
            {
                var what = (string)c["what"]!;
                var events = ((List<object?>)c["events"]!).Cast<Dictionary<string, object?>>().ToList();
                var cancelAt = c.GetValueOrDefault("cancel_at") is { } at ? Convert.ToInt32(at) : (int?)null;
                var heard = new List<ProgressEvent>();
                var aborted = false;
                try
                {
                    Progress.Run(e => { heard.Add(e); return heard.Count - 1 != cancelAt; }, (fn, user) =>
                    {
                        var call = Marshal.GetDelegateForFunctionPointer<NativeMethods.depz_progress_event_fn>(fn);
                        foreach (var e in events)
                        {
                            depz_progress_event_t r = default;
                            r.struct_size = (uint)sizeof(depz_progress_event_t);
                            r.step = Index<ProgressStep>(e["step"]);
                            r.state = Index<ProgressState>(e["state"]);
                            r.detail = Index<ProgressDetail>(e["detail"]);
                            r.item = Convert.ToInt32(e["item"]);
                            r.items = Convert.ToInt32(e["items"]);
                            r.done = Convert.ToInt64(e["done"]);
                            r.total = Convert.ToInt64(e["total"]);
                            r.bytes_per_s = Convert.ToDouble(e["bytes_per_s"]);
                            r.seconds_left = Convert.ToDouble(e["seconds_left"]);
                            r.quiet_s = Convert.ToDouble(e["quiet_s"]);
                            r.elapsed_s = Convert.ToDouble(e["elapsed_s"]);
                            r.earlier_s = Convert.ToDouble(e["earlier_s"]);
                            r.earlier_other_model = (bool)e["earlier_other_model"]! ? 1 : 0;
                            fixed (byte* name = System.Text.Encoding.UTF8.GetBytes((string)e["name"]! + "\0"))
                            {
                                r.name = name;
                                if (call(user, &r) != 0) return NativeMethods.DEPZ_E_ABORTED;
                            }
                        }
                        return 0;
                    });
                }
                catch (DepzException e) when (e.Code == ErrorCode.Aborted) { aborted = true; }
                Assert.True(aborted == cancelAt.HasValue, what);
                Assert.True((cancelAt + 1 ?? events.Count) == heard.Count, what);
                foreach (var (got, want) in heard.Zip(events))
                {
                    void Same(double? v, string key) => Assert.True((v ?? -1) == Convert.ToDouble(want[key]), $"{what}: {key}: {got}");
                    Assert.Equal(Index<ProgressStep>(want["step"]), (int)got.Step);
                    Assert.Equal(Index<ProgressState>(want["state"]), (int)got.State);
                    Assert.Equal(Index<ProgressDetail>(want["detail"]), (int)got.Detail);
                    Assert.Equal((string)want["name"]!, got.Name);
                    Same(got.Item, "item");
                    Same(got.Items, "items");
                    Same(got.Done, "done");
                    Same(got.Total, "total");
                    Same(got.BytesPerS, "bytes_per_s");
                    Same(got.SecondsLeft, "seconds_left");
                    Same(got.QuietS, "quiet_s");
                    Same(got.ElapsedS, "elapsed_s");
                    Same(got.EarlierS, "earlier_s");
                    Assert.Equal((bool)want["earlier_other_model"]!, got.EarlierOtherModel);
                }
            }
        }

        [Fact]
        public void The_words_are_the_contracts()
        {
            var doc = Doc("progress.json");
            void Same<T>(string key) where T : struct, Enum
            {
                var words = ((List<object?>)doc[key]!).Select(w => (string)((Dictionary<string, object?>)w!)["word"]!).ToList();
                Assert.Equal(words.Count, Enum.GetValues<T>().Length);
                for (var i = 0; i < words.Count; i++) Assert.Equal(i, Index<T>(words[i]));
            }
            Same<ProgressStep>("steps");
            Same<ProgressState>("states");
            Same<ProgressDetail>("details");
            Same<ProgressMode>("modes");
        }

        /// <summary>A native call that tells one event, and ends as the library does: aborted after a cancel, which it
        /// takes at every event but a step's last.</summary>
        static unsafe Progress.Call Telling(ProgressState state, int step = 1, int? status = null) => (fn, user) =>
        {
            depz_progress_event_t r = default;
            r.struct_size = (uint)sizeof(depz_progress_event_t);
            r.step = step;
            r.state = (int)state;
            var no = Marshal.GetDelegateForFunctionPointer<NativeMethods.depz_progress_event_fn>(fn)(user, &r) != 0;
            return status ?? (no && state is not (ProgressState.End or ProgressState.Stopped) ? NativeMethods.DEPZ_E_ABORTED : 0);
        };

        /// <summary>An exception at a step's last event: the call keeps its result, the log is told, no later call
        /// throws it.</summary>
        [Theory]
        [InlineData(ProgressState.End)]
        [InlineData(ProgressState.Stopped)]
        public void An_exception_at_the_last_event_loses_nothing(ProgressState last)
        {
            var said = new List<string>();
            DepzSdk.Configure(Offline with { Log = (_, logger, message) => { if (logger == "depz_camera_sdk.progress") lock (said) said.Add(message); } });
            var mine = new InvalidOperationException("mine");
            Progress.Run(_ => throw mine, Telling(last));
            Assert.Contains("mine", Assert.Single(said));
            try
            {
                DepzSdk.SetProgress(_ => throw mine);
                Progress.RunInstall(null, Telling(last));
                Assert.Equal(2, said.Count);
                // the next call is cancelled by a plain false: that is all it says
                DepzSdk.SetProgress(_ => false);
                var e = Assert.Throws<DepzException>(() => Progress.RunInstall(null, Telling(ProgressState.Going)));
                Assert.Equal(ErrorCode.Aborted, e.Code);
            }
            finally { DepzSdk.SetProgress(null); }
            // earlier it cancels; a call that failed of itself says so
            Assert.Same(mine, Assert.Throws<InvalidOperationException>(() => Progress.Run(_ => throw mine, Telling(ProgressState.Going))));
            Assert.Equal(ErrorCode.NotFound, Assert.Throws<DepzException>(() =>
                Progress.Run(_ => throw mine, Telling(ProgressState.Going, status: NativeMethods.DEPZ_E_NOT_FOUND))).Code);
            Assert.Equal(3, said.Count);
        }

        [Fact]
        public void A_later_librarys_numbers_stay()
        {
            ProgressEvent? heard = null;
            Progress.Run(e => { heard = e; return true; }, Telling((ProgressState)9, step: 77));
            Assert.Equal((77, 9), ((int)heard!.Step, (int)heard.State));
            Assert.False(Enum.IsDefined(heard.Step) || Enum.IsDefined(heard.State));
        }

        /// <summary>What was made before a Configure tells the program's function too, one that is set
        /// afterwards.</summary>
        [Fact]
        public void A_pipeline_of_earlier_settings_tells_the_function_set_later()
        {
            using var pipeline = new Pipeline(new MkvSource(Repo.SampleMkv, ReplayMode.EveryFrame, pacePlayback: false), Array.Empty<Stage>());
            pipeline.Source.Open();   // its context is made here
            pipeline.Source.Close();
            DepzSdk.Configure(Offline with { LogLevel = LogLevel.Error });
            GC.Collect();
            GC.WaitForPendingFinalizers();
            var heard = new List<ProgressEvent>();
            try
            {
                DepzSdk.SetProgress(e => { heard.Add(e); return true; });
                pipeline.Start();
                using (var first = pipeline.Get(TimeSpan.FromSeconds(60))) Assert.NotNull(first);
                Assert.Equal(new[] { "picture begin", "picture end" }, Edges(heard));
                pipeline.Stop();
            }
            finally { DepzSdk.SetProgress(null); }
        }

        /// <summary>The model's one file, from the machine's cache (as the golden cases' neural models); skipped where
        /// it is not there.</summary>
        static byte[] ModelFile()
        {
            IReadOnlyList<string> files;
            try { files = DepzInference.DownloadModel(Family, Variant, Engine); }
            catch (DepzException e) { throw new SkipException($"{Family} {Variant} is not in the cache and cannot be fetched here: {e.Message}"); }
            return File.ReadAllBytes(Assert.Single(files));
        }

        /// <summary>An empty cache, and the models from the server, until disposed.</summary>
        sealed class FirstTime : IDisposable
        {
            readonly InferenceSettings _before = DepzInference.CurrentInferenceSettings();
            public FirstTime(LocalServer server)
            {
                DepzSdk.Configure(Offline with { CacheDir = Repo.TempDir() });
                DepzInference.Configure(_before with { ModelIndex = server.Url.TrimEnd('/') });
            }
            public void Dispose()
            {
                DepzInference.Configure(_before);
                DepzSdk.Configure(Offline);
            }
        }

        [SkippableFact]
        public void A_slow_a_cut_and_a_cancelled_download()
        {
            var file = ModelFile();
            long size = file.Length;
            using var server = new LocalServer(file);
            var heard = new List<ProgressEvent>();
            bool Hear(ProgressEvent e) { heard.Add(e); return true; }

            // slow: the bytes grow, the speed is known after 3 seconds, then the time left
            using (new FirstTime(server))
            {
                server.AnswerIn(4500);
                DepzInference.DownloadModel(Family, Variant, Engine, progress: Hear);
                Assert.Equal("download begin", Words(heard)[0]);
                Assert.Equal("download end", Words(heard)[^1]);
                Assert.Contains("download checking", Words(heard));
                var done = heard.Where(e => e.Done.HasValue).Select(e => e.Done!.Value).ToList();
                Assert.True(done.Count > 5);
                Assert.Equal(done.OrderBy(d => d), done);
                Assert.Equal(size, done[^1]);
                Assert.Contains(heard, e => e.BytesPerS > 0 && e.SecondsLeft.HasValue);
                // all is there: nothing is told
                heard.Clear();
                DepzInference.DownloadModel(Family, Variant, Engine, progress: Hear);
                Assert.Empty(heard);
            }
            server.TakeRanges();

            // cut in the middle: it goes on by itself from what came
            using (new FirstTime(server))
            {
                server.AnswerIn(0);
                server.CutNext();
                DepzInference.DownloadModel(Family, Variant, Engine, progress: Hear);
                Assert.Equal("download end", Words(heard)[^1]);
                var ranges = server.TakeRanges();
                Assert.Equal(2, ranges.Length);
                Assert.Equal("", ranges[0]);
                Assert.StartsWith("bytes=", ranges[1]);
            }

            // cancelled: Aborted, nothing told after the answer; the next call checks what came and goes on
            using (new FirstTime(server))
            {
                server.AnswerIn(1500);
                heard.Clear();
                var e = Assert.Throws<DepzException>(() =>
                    DepzInference.DownloadModel(Family, Variant, Engine, progress: p => { heard.Add(p); return (p.Done ?? 0) < size / 4; }));
                Assert.Equal(ErrorCode.Aborted, e.Code);
                Assert.True(heard.Count > 1);
                Assert.All(heard.SkipLast(1), p => Assert.True((p.Done ?? 0) < size / 4));
                server.TakeRanges();
                server.AnswerIn(0);
                heard.Clear();
                DepzInference.PrepareModel(Family, Variant, Engine, progress: Hear);
                var words = Words(heard);
                Assert.Equal(new[] { "download begin", "download checking" }, words.Take(2));
                Assert.Contains("prepare begin", words);
                Assert.Equal("prepare end", words[^1]);
                Assert.Equal(Engine, heard[^1].Name);
                Assert.StartsWith("bytes=", Assert.Single(server.TakeRanges()));
            }
        }

        [SkippableFact]
        public void The_programs_function_hears_of_every_call_and_of_the_first_picture_only()
        {
            ModelFile();
            var heard = new List<ProgressEvent>();
            try
            {
                DepzSdk.SetProgress(e => { heard.Add(e); return true; });
                // kept across a Configure
                DepzSdk.Configure(Offline with { LogLevel = LogLevel.Error });
                using var model = DepzInference.BuildInference(Family, Variant, Engine);
                Assert.Equal(new[] { "prepare begin", "prepare end" }, Edges(heard));
                // a call's own function instead of it
                heard.Clear();
                var own = new List<ProgressEvent>();
                DepzInference.PrepareModel(Family, Variant, Engine, options: new EngineOptions { NumThreads = 2 },
                    progress: e => { own.Add(e); return true; });
                Assert.Equal(new[] { "prepare begin", "prepare end" }, Edges(own));
                Assert.Empty(heard);

                using (var stage = new DepthStage(model))
                using (var pipeline = new Pipeline(new MkvSource(Repo.SampleMkv, ReplayMode.EveryFrame, pacePlayback: false), new Stage[] { stage }))
                {
                    pipeline.Start();
                    using (var first = pipeline.Get(TimeSpan.FromSeconds(60))) Assert.NotNull(first);
                    var words = Words(heard);
                    Assert.DoesNotContain(words, w => w.StartsWith("camera", StringComparison.Ordinal));   // a recording
                    Assert.Equal("prepare begin warmup", words[0]);
                    Assert.Equal("picture end", words[^1]);
                    // and nothing for the pictures after it
                    var n = heard.Count;
                    using (pipeline.Get(TimeSpan.FromSeconds(60))) { }
                    Assert.Equal(n, heard.Count);
                    pipeline.Stop();
                }

                // an exception at the last event leaves the model and the pipeline
                static bool Late(ProgressEvent e) => e.State is ProgressState.End or ProgressState.Stopped ? throw new InvalidOperationException("late") : true;
                using (var kept = DepzInference.BuildInference(Family, Variant, Engine, progress: Late))
                using (var stage = new DepthStage(kept))
                using (var pipeline = new Pipeline(new MkvSource(Repo.SampleMkv, ReplayMode.EveryFrame, pacePlayback: false), new Stage[] { stage }))
                {
                    pipeline.Start(Late);
                    using (var first = pipeline.Get(TimeSpan.FromSeconds(60))) Assert.NotNull(first);
                    pipeline.Stop();
                }

                // it cancels, and its exception comes back
                void Prepare() => DepzInference.PrepareModel(Family, Variant, Engine);
                DepzSdk.SetProgress(_ => false);
                Assert.Equal(ErrorCode.Aborted, Assert.Throws<DepzException>(Prepare).Code);
                var mine = new InvalidOperationException("mine");
                DepzSdk.SetProgress(_ => throw mine);
                Assert.Same(mine, Assert.Throws<InvalidOperationException>(Prepare));
                DepzSdk.SetProgress(null);
                Prepare();
            }
            finally { DepzSdk.SetProgress(null); }
        }

        [Fact]
        public void The_self_check_says_what_is_here()
        {
            var r = DepzInference.Check(cameraScan: false);
            Assert.NotEmpty(r.Checks);
            Assert.All(r.Checks, c => Assert.True(c.Id.Length > 0 && c.Message.Length > 0 && (c.Status != CheckStatus.Fail || c.Fix.Length > 0), c.ToString()));
            var doc = (Dictionary<string, object?>)Json.Parse(r.Json)!;
            Assert.Equal("depz.check/1", doc["schema"]);
            Assert.Equal(r.Ok, doc["ok"]);
            Assert.Equal(((List<object?>)doc["checks"]!).Select(c => (string)((Dictionary<string, object?>)c!)["status"]!),
                r.Checks.Select(c => Snake(c.Status)));
            Assert.Equal(ErrorCode.InvalidArgument, Assert.Throws<DepzException>(() => DepzInference.Check("no-such", false)).Code);
        }

        /// <summary>An engine install has no context: it tells the program's function too.</summary>
        [Fact]
        public void An_install_without_a_function_tells_the_programs()
        {
            using var server = new LocalServer(LocalServer.Bytes(1 << 16));
            var heard = new List<ProgressEvent>();
            try
            {
                DepzSdk.SetProgress(e => { heard.Add(e); return false; });
                var e = Assert.Throws<DepzException>(() => DepzInference.InstallEngines(new[] { "cpu" }, null,
                    new EngineInstallOptions { EnginesDir = Repo.TempDir(), IndexMirror = server.Url }));
                Assert.Equal(ErrorCode.Aborted, e.Code);
                Assert.Equal(ProgressStep.Engines, Assert.Single(heard).Step);
            }
            finally { DepzSdk.SetProgress(null); }
        }

        /// <summary>A window's thread, as Unity's main thread: a queue its loop empties.</summary>
        sealed class Window : SynchronizationContext
        {
            readonly Queue<(SendOrPostCallback, object?)> _queue = new Queue<(SendOrPostCallback, object?)>();
            public override void Post(SendOrPostCallback d, object? state) { lock (_queue) _queue.Enqueue((d, state)); }
            public void Loop()
            {
                while (true)
                {
                    (SendOrPostCallback d, object? state) next;
                    lock (_queue) if (!_queue.TryDequeue(out next)) return;
                    next.d(next.state);
                }
            }
        }

        [Fact]
        public void The_events_of_a_call_on_another_thread_arrive_on_the_windows()
        {
            var before = SynchronizationContext.Current;
            var window = new Window();
            SynchronizationContext.SetSynchronizationContext(window);
            try
            {
                var heard = new List<ProgressEvent>();
                var threads = new HashSet<int>();
                void Show(ProgressEvent e) { heard.Add(e); threads.Add(Environment.CurrentManagedThreadId); }
                static void Start(ProgressCallback progress)
                {
                    using var model = DepzInference.BuildInference("sgbm", "360x640", progress: progress);
                    using var stage = new DepthStage(model);
                    using var pipeline = new Pipeline(new MkvSource(Repo.SampleMkv, ReplayMode.EveryFrame, pacePlayback: false), new Stage[] { stage });
                    pipeline.Start(progress: progress);
                    pipeline.Stop();
                }
                var progress = DepzProgress.On(window, Show);
                var work = Task.Run(() => Start(progress));
                while (!work.IsCompleted) { window.Loop(); Thread.Sleep(1); }
                window.Loop();
                Assert.Null(work.Exception);
                Assert.Equal(ProgressState.Begin, heard[0].State);
                Assert.Equal(ProgressState.End, heard[^1].State);
                Assert.Equal(new[] { Environment.CurrentManagedThreadId }, threads);

                using var cancel = new CancellationTokenSource();
                cancel.Cancel();
                var cancelled = DepzProgress.On(window, _ => { }, cancel.Token);
                work = Task.Run(() => Start(cancelled));
                while (!work.IsCompleted) Thread.Sleep(1);
                Assert.Equal(ErrorCode.Aborted, Assert.IsType<DepzException>(work.Exception!.InnerException).Code);
            }
            finally { SynchronizationContext.SetSynchronizationContext(before); }
        }

        /// <summary>examples/FirstStart with an empty cache and the server's slow model, the SDK showing its own line.</summary>
        static (string Out, string Err) Example(LocalServer server, string? mode, bool terminal)
        {
            var dir = Environment.GetEnvironmentVariable("DEPZ_EXAMPLES_DIR");
            Skip.If(string.IsNullOrEmpty(dir), "DEPZ_EXAMPLES_DIR not set: the examples were not built");
            var args = new[] { Path.Combine(dir!, "FirstStart", "FirstStart.dll"), Repo.SampleMkv, Family, Variant, Engine, "sdk" };
            var psi = new ProcessStartInfo(terminal ? "/usr/bin/script" : "dotnet") { RedirectStandardOutput = true, RedirectStandardError = true, UseShellExecute = false };
            if (terminal)   // script(1) gives it a terminal; what it shows comes back on the standard output
            {
                psi.ArgumentList.Add("-qec");
                psi.ArgumentList.Add("dotnet " + string.Join(" ", args.Select(a => $"'{a}'")));
                psi.ArgumentList.Add("/dev/null");
            }
            else foreach (var a in args) psi.ArgumentList.Add(a);
            psi.Environment["XDG_CACHE_HOME"] = Repo.TempDir();
            psi.Environment["DEPZ_MODEL_INDEX"] = server.Url.TrimEnd('/');
            psi.Environment["TERM"] = "xterm";
            psi.Environment.Remove("DEPZ_PROGRESS");
            if (mode != null) psi.Environment["DEPZ_PROGRESS"] = mode;
            using var p = Process.Start(psi)!;
            var o = p.StandardOutput.ReadToEndAsync();
            var e = p.StandardError.ReadToEndAsync();
            Assert.True(p.WaitForExit(180_000), "FirstStart did not finish");
            Assert.True(p.ExitCode == 0, o.Result + e.Result);
            return (o.Result, e.Result);
        }

        [SkippableFact]
        public void A_terminal_shows_a_line_a_pipe_nothing_and_json_is_for_programs()
        {
            Skip.IfNot(RuntimeInformation.IsOSPlatform(OSPlatform.Linux), "script(1) of util-linux gives the terminal");
            using var server = new LocalServer(ModelFile());
            server.AnswerIn(2500);
            Assert.DoesNotContain("depz: ", Example(server, null, terminal: false).Err);
            var events = Example(server, "json", terminal: false).Err.Split('\n').Where(l => l.StartsWith('{'))
                .Select(l => (Dictionary<string, object?>)Json.Parse(l)!).ToList();
            Assert.All(events, e => Assert.Equal("depz.start/1", e["schema"]));
            foreach (var step in new[] { "download", "prepare", "picture" })
                Assert.Contains(events, e => (string)e["step"]! == step && (string)e["state"]! == "end");
            var shown = Example(server, null, terminal: true).Out;
            Assert.Contains("\rdepz: downloading the model: ", shown);
            Assert.Contains("depz: model downloaded in 0:0", shown);
            Assert.DoesNotContain("depz: ", Example(server, "off", terminal: true).Out);
        }
    }
}
