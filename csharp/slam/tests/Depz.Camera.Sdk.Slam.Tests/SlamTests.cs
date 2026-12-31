// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;
using Depz.Camera.Sdk.Interop;
using Depz.Camera.Sdk.Slam;
using Depz.Camera.Sdk.Tests;
using Xunit;

namespace Depz.Camera.Sdk.Slam.Tests
{
    /// <summary>The SLAM package over the built libdepz_slam: the session, its answers, its errors and its end
    /// (as packages/depz-camera-sdk-slam/tests of the Python package).</summary>
    public class SlamTests
    {
        static readonly double[] Identity = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };

        static MkvSource EveryFrame(string? path = null) => new MkvSource(path ?? Repo.SampleMkv, ReplayMode.EveryFrame);

        static MkvSource Realtime() => new MkvSource(Repo.SampleMkv, ReplayMode.Realtime, loop: true);

        static List<long> Walk(FrameSource source, SlamSession slam)
        {
            var pts = new List<long>();
            while (source.Grab() is { } raw)
                using (raw) { slam.Feed(raw); pts.Add(raw.PtsUs); }
            return pts;
        }

        static void WaitFor(Func<bool> condition)
        {
            var clock = Stopwatch.StartNew();
            while (!condition())
            {
                Assert.True(clock.Elapsed < TimeSpan.FromSeconds(30), "nothing within the time");
                Thread.Sleep(10);
            }
        }

        static DepzException Refused(ErrorCode code, Action call)
        {
            var e = Assert.Throws<DepzException>(call);
            Assert.True(code == e.Code, e.ToString());
            return e;
        }

        [Fact]
        public void A_recording_by_hand()
        {
            using var source = EveryFrame();
            using var slam = new SlamSession(source);
            source.Open();
            var s = slam.Status();
            Assert.Equal((SlamState.Waiting, -1L, 0L, 0L), (s.State, s.PtsUs, s.PathCount, s.FramesTaken));
            Assert.Equal(Identity, s.CameraFromWorld);
            Refused(ErrorCode.InvalidState, () => _ = slam.Lens);
            Refused(ErrorCode.InvalidState, () => slam.View());
            Assert.Equal(0, slam.Path().Count);

            var pts = Walk(source, slam);
            s = slam.Status();
            Assert.Equal((pts[^1], (long)pts.Count, (long)pts.Count, 0L), (s.PtsUs, s.PathCount, s.FramesTaken, s.FramesSkipped));
            var view = slam.View();
            var lens = slam.Lens;
            Assert.Equal((lens.Width, lens.Height), (view.Picture.Width, view.Picture.Height));
            Assert.Contains(view.Picture.Pixels, b => b != 0);
            Assert.NotEmpty(view.Points);
            Assert.All(view.Points, p => Assert.InRange(p.Eyes, 0, 2));
            Assert.Contains(view.Points, p => p.Eyes == 2 && p.DepthM > 0 && p.X > 0 && p.X < lens.Width);
            Assert.Equal(pts[^1], view.PtsUs);
            Assert.True(lens.Fx > 0 && lens.BaselineM > 0);
            Assert.InRange(s.NearestM, 0.01, 1);
            Assert.Equal(source.Info.Serial, lens.Serial);

            slam.Stop();
            Assert.Equal(SlamState.Stopped, slam.Status().State);
            Assert.Null(slam.Error);
            var path = slam.Path();
            Assert.Equal((pts.Count, 16 * pts.Count), (path.Count, path.CameraFromWorld.Length));
            for (var i = 0; i < path.Count; i++) Assert.Equal(new double[] { 0, 0, 0, 1 }, path.Pose(i).Slice(12).ToArray());
            Assert.All(path.CameraFromWorld, v => Assert.True(double.IsFinite(v)));
            Assert.Equal(path.TimesNs.OrderBy(t => t).Distinct(), path.TimesNs);
            Assert.Equal(slam.Status().CameraFromWorld, path.Pose(path.Count - 1).ToArray());
            Assert.Equal(path.CameraFromWorld[^32..], slam.Path(first: pts.Count - 2).CameraFromWorld);
            Assert.Equal(0, slam.Path(first: pts.Count + 5).Count);
            Assert.Equal(path.Count, slam.Path(tracked: true).Count);
            var points = slam.MapPoints();
            Assert.Equal(slam.Status().MapPointsCount, points.Length);
            Assert.NotEmpty(points);
            slam.Stop();    // a second stop does nothing
        }

        [Fact]
        public void The_same_recording_gives_the_same_path()
        {
            static SlamPath Once()
            {
                using var source = EveryFrame();
                using var slam = new SlamSession(source);
                source.Open();
                Walk(source, slam);
                slam.Stop();
                return slam.Path();
            }
            var (a, b) = (Once(), Once());
            Assert.Equal(a.CameraFromWorld, b.CameraFromWorld);
            Assert.Equal(a.TimesNs, b.TimesNs);
        }

        [Fact]
        public void A_saved_map_is_gone_on_in()
        {
            var map = Path.Combine(Repo.TempDir(), "карта.map");
            using (var source = EveryFrame())
            using (var slam = new SlamSession(source))
            {
                Refused(ErrorCode.InvalidState, () => slam.SaveMap(map));    // no frame yet
                source.Open();
                Walk(source, slam);
                slam.Stop();
                slam.SaveMap(map);
            }
            Assert.True(new FileInfo(map).Length > 0);
            using var again = EveryFrame();
            using var on = new SlamSession(again, mapPath: map);
            again.Open();
            using (var raw = again.Grab()!) on.Feed(raw);
            Assert.Equal(SlamState.Looking, on.Status().State);  // one picture has nothing before it to agree with
            using (var raw = again.Grab()!) on.Feed(raw);
            Assert.Equal(SlamState.Tracking, on.Status().State);
            Assert.True(on.Status().PathVersion > 0);      // recognised: the path moved into the map
            Assert.True(on.Status().MapPointsCount > 0);
        }

        [Fact]
        public void A_map_that_was_not_recognised_is_not_written_over()
        {
            string old = Path.Combine(Repo.TempDir(), "old.map"), next = Path.Combine(Repo.TempDir(), "new.map");
            using (var source = EveryFrame())
            using (var slam = new SlamSession(source))
            {
                source.Open();
                Walk(source, slam);
                slam.SaveMap(old);
            }
            var before = File.ReadAllBytes(old);
            using var negative = EveryFrame(Path.Combine(Path.GetDirectoryName(Repo.SampleMkv)!, "sample_stereo_negative.mkv"));
            using var elsewhere = new SlamSession(negative, mapPath: old);
            negative.Open();
            Walk(negative, elsewhere);
            Assert.Equal(SlamState.Looking, elsewhere.Status().State);
            Assert.Equal("not_recognised", Refused(ErrorCode.InvalidState, () => elsewhere.SaveMap(old)).Details["reason"]);
            Assert.Equal(before, File.ReadAllBytes(old));
            elsewhere.SaveMap(next);
            Assert.True(new FileInfo(next).Length > 0);
        }

        [Fact]
        public async Task Beside_a_running_source_and_stopped_from_another_thread()
        {
            using var source = Realtime();
            using var slam = new SlamSession(source);
            source.Open();
            var over = false;
            var askers = Enumerable.Range(0, 4).Select(n => Task.Run(() =>
            {
                while (!Volatile.Read(ref over)) { slam.Status(); slam.Path(); slam.MapPoints(); _ = slam.Error; }
            })).ToArray();
            WaitFor(() => slam.Status().FramesTaken >= 3);
            using (var raw = source.Grab(TimeSpan.FromSeconds(5))!) Refused(ErrorCode.InvalidState, () => slam.Feed(raw));
            await Task.Run(slam.Stop);
            Volatile.Write(ref over, true);
            await Task.WhenAll(askers);
            Assert.Equal(SlamState.Stopped, slam.Status().State);
            var taken = slam.Status().FramesTaken;
            using (var raw = source.Grab(TimeSpan.FromSeconds(5))) Assert.NotNull(raw);    // the source goes on
            Assert.Equal(taken, slam.Status().FramesTaken);
        }

        [Fact]
        public async Task Disposed_while_other_threads_ask()
        {
            using var source = Realtime();
            source.Open();
            for (var round = 0; round < 3; round++)
            {
                var slam = new SlamSession(source);
                var askers = Enumerable.Range(0, 3).Select(n => Task.Run(() =>
                {
                    try { while (true) { slam.Status(); slam.Path(); } }
                    catch (ObjectDisposedException) { }
                })).ToArray();
                WaitFor(() => slam.Status().FramesTaken >= 1);
                slam.Dispose();
                await Task.WhenAll(askers).WaitAsync(TimeSpan.FromSeconds(30));
                slam.Dispose();
            }
        }

        [Fact]
        public void Beside_a_pipeline_with_its_calibration()
        {
            using var source = Realtime();
            using var pipe = new Pipeline(source);
            pipe.Start();
            using (var p = pipe.Get(TimeSpan.FromSeconds(10))) Assert.NotNull(p);
            using var cal = pipe.ActiveCalibration;
            using (var slam = new SlamSession(source, calibration: cal))
                WaitFor(() => slam.Status().FramesTaken >= 2);
            using (var p = pipe.Get(TimeSpan.FromSeconds(10))) Assert.NotNull(p);
        }

        [Fact]
        public void The_source_may_go_first_and_a_forgotten_session_is_freed()
        {
            var source = Realtime();
            var slam = new SlamSession(source);
            source.Open();
            WaitFor(() => slam.Status().FramesTaken >= 1);
            source.Dispose();
            Assert.True(slam.Status().FramesTaken >= 1);
            slam.Stop();
            slam.Dispose();

            using var other = Realtime();
            other.Open();
            Forget(other);
            for (var i = 0; i < 3; i++) { GC.Collect(); GC.WaitForPendingFinalizers(); }
            using var raw = other.Grab(TimeSpan.FromSeconds(5));
            Assert.NotNull(raw);
        }

        [MethodImpl(MethodImplOptions.NoInlining)]
        static void Forget(FrameSource source)
        {
            var slam = new SlamSession(source);
            WaitFor(() => slam.Status().FramesTaken >= 1);
        }

        [Fact]
        public void The_errors()
        {
            using var source = EveryFrame();
            Assert.Equal("source", Refused(ErrorCode.InvalidArgument, () => new SlamSession(null!)).Details["argument"]);
            var junk = Path.Combine(Repo.TempDir(), "junk.map");
            File.WriteAllText(junk, string.Concat(Enumerable.Repeat("not a map at all", 20)));
            Assert.Equal("not_a_map", Refused(ErrorCode.InvalidData, () => new SlamSession(source, mapPath: junk)).Details["reason"]);
            Refused(ErrorCode.IoError, () => new SlamSession(source, mapPath: junk + ".none"));
            using var slam = new SlamSession(source);
            Refused(ErrorCode.InvalidArgument, () => slam.Path(-1));
            Refused(ErrorCode.InvalidArgument, () => slam.SaveMap(null!));
            Refused(ErrorCode.InvalidArgument, () => slam.Feed(null!));
            using var other = EveryFrame();
            other.Open();
            using var foreign = other.Grab()!;
            Refused(ErrorCode.InvalidArgument, () => slam.Feed(foreign));
            Assert.Equal(0, slam.Status().FramesTaken);
        }

        static DepzException EndedBy(string recording, ErrorCode code)
        {
            using var source = EveryFrame(recording);
            source.Open();
            SlamSession slam;
            try { slam = new SlamSession(source); }
            catch (DepzException e) { Assert.Equal(code, e.Code); return e; }
            using (slam)
            using (var raw = source.Grab()!)
            {
                var error = Refused(code, () => slam.Feed(raw));
                Assert.Equal(SlamState.Failed, slam.Status().State);
                Assert.Equal(code, slam.Error!.Code);
                return error;
            }
        }

        [Fact]
        public void A_camera_with_turned_sensors()
        {
            using var source = EveryFrame(Repo.Contracts("golden", "varius_v_turned.mkv"));
            using var slam = new SlamSession(source);
            source.Open();
            var pts = Walk(source, slam);
            Assert.NotEmpty(pts);
            Assert.Equal(pts.Count, slam.Status().FramesTaken);
            Assert.Null(slam.Error);
        }

        [Fact]
        public void A_camera_with_one_eye() => EndedBy(Repo.Contracts("recording", "tiny_mono.mkv"), ErrorCode.ModelNeedsStereo);

        [SkippableFact]
        public void Every_struct_has_the_C_layout()
        {
            var probe = Environment.GetEnvironmentVariable("DEPZ_SLAM_ABI_PROBE_JSON");
            Skip.If(string.IsNullOrEmpty(probe), "DEPZ_SLAM_ABI_PROBE_JSON not set: no C compiler run on this host");
            var c = (Dictionary<string, object?>)Json.Parse(File.ReadAllText(probe!))!;
            var structs = typeof(SlamSession).Assembly.GetTypes()
                .Where(t => t.Namespace == "Depz.Camera.Sdk.Slam.Native" && t.IsValueType && !t.IsNested).ToList();
            Assert.Equal(c.Keys.OrderBy(k => k, StringComparer.Ordinal), structs.Select(t => t.Name).OrderBy(k => k, StringComparer.Ordinal));
            foreach (var t in structs)
            {
                var want = (Dictionary<string, object?>)c[t.Name]!;
                Assert.Equal((long)want["size"]!, Marshal.SizeOf(t));
                var mine = t.GetFields(BindingFlags.Public | BindingFlags.Instance)
                    .ToDictionary(f => f.Name, f => (object?)Marshal.OffsetOf(t, f.Name).ToInt64());
                Assert.Equal((Dictionary<string, object?>)want["fields"]!, mine);
            }
        }

        static (int Code, string Out, string Err) Example(string variable, params string[] args)
        {
            var dir = Environment.GetEnvironmentVariable(variable);
            Skip.If(string.IsNullOrEmpty(dir), variable + " not set: the example was not built");
            // its own folder: Windows looks for libraries in the current one too, and the tests' has depz_slam.dll
            var psi = new ProcessStartInfo("dotnet") { RedirectStandardOutput = true, RedirectStandardError = true, WorkingDirectory = dir! };
            psi.ArgumentList.Add(Path.Combine(dir!, "Walk.dll"));
            foreach (var a in args) psi.ArgumentList.Add(a);
            using var p = Process.Start(psi)!;
            var o = p.StandardOutput.ReadToEndAsync();
            var e = p.StandardError.ReadToEndAsync();
            Assert.True(p.WaitForExit(120_000), "the example did not finish");
            return (p.ExitCode, o.Result, e.Result);
        }

        [SkippableFact]
        public void The_example_walks_through_a_recording()
        {
            var map = Path.Combine(Repo.TempDir(), "walk.map");
            var (code, o, e) = Example("DEPZ_SLAM_EXAMPLE_DIR", Repo.SampleMkv, map);
            Assert.True(code == 0, o + e);
            Assert.Contains("poses", o);
            Assert.True(new FileInfo(map).Length > 0);
        }

        /// <summary>The example without libdepz_slam beside it.</summary>
        [SkippableFact]
        public void Without_the_library_it_says_that_SLAM_is_not_installed()
        {
            var (code, _, e) = Example("DEPZ_SLAM_EXAMPLE_WITHOUT_DIR", Repo.SampleMkv);
            Assert.Equal(1, code);
            Assert.StartsWith("unavailable: SLAM is not installed", e);
        }

        /// <summary>A program that ends with a session running (slam/tests/LeftRunning) ends cleanly.</summary>
        [SkippableFact]
        public void A_program_may_end_with_a_session_running()
        {
            var dir = Environment.GetEnvironmentVariable("DEPZ_SLAM_LEFT_RUNNING_DIR");
            Skip.If(string.IsNullOrEmpty(dir), "DEPZ_SLAM_LEFT_RUNNING_DIR not set");
            var psi = new ProcessStartInfo("dotnet") { RedirectStandardOutput = true, RedirectStandardError = true };
            psi.ArgumentList.Add(Path.Combine(dir!, "LeftRunning.dll"));
            psi.ArgumentList.Add(Repo.SampleMkv);
            using var p = Process.Start(psi)!;
            var e = p.StandardError.ReadToEndAsync();
            var o = p.StandardOutput.ReadToEndAsync();
            Assert.True(p.WaitForExit(60_000), "it did not end");
            Assert.Equal((0, "end", ""), (p.ExitCode, o.Result.Trim(), e.Result));
        }
    }
}
