// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>A port of the client binding's recording and pipeline tests
    /// (packages/depz-camera-sdk-python/tests/test_binding.py) on the sample clip.</summary>
    public class SourceAndPipelineTests
    {
        static readonly Settings NoStore = new Settings { CorrectionStore = false, CalibrationWeb = false, CalibrationCache = false, CorrectionLocalCopy = false };

        public SourceAndPipelineTests() { DepzSdk.Configure(NoStore); }

        static MkvSource Sample(bool loop = false) =>
            new MkvSource(Repo.SampleMkv, ReplayMode.EveryFrame, loop: loop, pacePlayback: false);

        [Fact]
        public void A_recording_plays_to_its_end_then_says_so()
        {
            var src = Sample();
            var info = src.Open();
            var frames = new List<RawFrame>();
            try
            {
                Assert.Equal(("RRX6L1PSJ4", "varius", false), (info.Serial, info.CameraFamily, info.IsLive));
                Assert.Equal((1280, 360), (info.Width, info.Height));
                RawFrame? f;
                while ((f = src.Grab(TimeSpan.FromSeconds(1))) != null) frames.Add(f);
                Assert.True(src.AtEof);
                Assert.Equal(24, frames.Count);
                Assert.Null(src.Grab(TimeSpan.FromMilliseconds(50)));
                var first = frames[0];
                Assert.True(first.Payload.Length > 2 && first.Payload[0] == 0xFF && first.Payload[1] == 0xD8);   // MJPEG
                Assert.Equal(Enumerable.Range(0, 24).Select(i => (long?)i), frames.Select(x => x.SourceFrameIdx));
                Assert.Equal(Enumerable.Range(1, 24).Select(i => (long)i), frames.Select(x => x.Sequence));
                Assert.True(frames.Zip(frames.Skip(1), (a, b) => b.PtsUs > a.PtsUs).All(x => x));
                Assert.Null(first.Timing);
                Assert.Equal("RRX6L1PSJ4", src.EmbeddedCameraInfo!["serial"]);
                Assert.NotEmpty(src.RecordingTracks());
                Assert.False(src.IsMono);
            }
            finally
            {
                foreach (var x in frames) x.Dispose();
                src.Close();
            }
            src.Close();   // idempotent
            Assert.Equal(ErrorCode.InvalidState, Assert.Throws<DepzException>(() => src.Grab()).Code);
            src.Dispose();
        }

        [Fact]
        public void A_frames_timing_is_the_recordings()
        {
            using var src = new MkvSource(Repo.Contracts("recording", "tiny_stereo.mkv"), ReplayMode.EveryFrame, pacePlayback: false);
            src.Open();
            using var f = src.Grab(TimeSpan.FromSeconds(1))!;
            var t = f.Timing!;
            Assert.Equal(new FrameTiming(1516987157, 1553261772, (1516987157L + 1553261772L) / 2, 6469632, 83020, 381421, 6511142,
                "linux_monotonic", "device_clock", 1796255998950000000, 720, null), t);   // rows: recorded since 2026-12-04
        }

        [Fact]
        public void A_looping_recording_never_ends()
        {
            using var src = Sample(loop: true);
            src.Open();
            var seen = Enumerable.Range(0, 26).Select(_ => src.Grab(TimeSpan.FromSeconds(1))).ToList();
            Assert.All(seen, Assert.NotNull);
            Assert.False(src.AtEof);
            Assert.Equal(seen[0]!.PtsUs, seen[24]!.PtsUs);
            foreach (var f in seen) f!.Dispose();
        }

        static Pipeline RawPipeline() =>
            new Pipeline(Sample(), config: new PipelineConfig { Streams = Streams.Raw, MaxOutputQueue = 1, OutputDropPolicy = DropPolicy.Block });

        [Fact]
        public void ResetCameraSourceDoesNothingToAReplayOrAPipelineNotRunning()
        {
            using var pipe = RawPipeline();
            Assert.False(pipe.ResetCameraSource());                       // before Start
            pipe.Start();
            Assert.False(pipe.ResetCameraSource(TimeSpan.FromSeconds(5)));  // a replay is not live
            using (var f = pipe.Get(TimeSpan.FromSeconds(5))) Assert.NotNull(f);
            pipe.Stop();
            Assert.False(pipe.ResetCameraSource());                       // after Stop
        }

        [Fact]
        public void A_pipeline_without_stages_hands_out_the_eyes()
        {
            using var pipe = RawPipeline();
            pipe.Start();
            Assert.True(pipe.IsRunning);
            Assert.Equal(Streams.Raw, pipe.Info.Streams & Streams.Raw);
            var packets = pipe.Frames().ToList();
            Assert.Equal(24, packets.Count);
            Assert.True(pipe.Replay.AtEof);
            var p = packets[0];
            Assert.Equal((640, 360, 3), (p.Left!.Width, p.Left.Height, p.Left.Channels));
            Assert.Equal(PixelFormat.Bgr8, p.Right!.Format);
            Assert.Null(p.Depth);
            Assert.Null(p.Disparity);
            Assert.Equal(Enumerable.Range(0, 24).Select(i => (long)i), packets.Select(q => q.FrameNumber));   // from 0, as the reference
            var m = pipe.Metrics();
            Assert.Equal((0L, 0L), (m.CameraDrops, m.OutputDrops));
            pipe.Stop();
            Assert.False(pipe.IsRunning);
            Assert.Null(pipe.Get());
            foreach (var q in packets) q.Dispose();
        }

        [Fact]
        public void A_span_ends_with_its_packet_and_memory_outlives_it()
        {
            ReadOnlyMemory<byte> memory;
            byte[] copy;
            ImageView view;
            using (var pipe = RawPipeline())
            {
                pipe.Start();
                using (var p = pipe.Get(TimeSpan.FromSeconds(5))!)
                {
                    view = p.Left!;
                    copy = view.ToArray();
                    memory = view.Memory;
                    Assert.Equal(view.Bytes.Length, memory.Length);
                }
                Assert.Throws<ObjectDisposedException>(() => view.Bytes.Length);
            }
            GC.Collect();
            GC.WaitForPendingFinalizers();
            // the memory holds a native reference of its own: the pixels are still there
            var row = 640 * 3;
            var stride = view.StrideBytes;
            for (var y = 0; y < 360; y += 37)
                Assert.True(memory.Span.Slice(y * stride, row).SequenceEqual(copy.AsSpan(y * row, row)));
        }

        [Fact]
        public void A_pipeline_starts_once()
        {
            using var pipe = RawPipeline();
            pipe.Start();
            pipe.Stop();
            Assert.Equal(ErrorCode.InvalidState, Assert.Throws<DepzException>(() => pipe.Start()).Code);
            pipe.Stop();   // idempotent
        }

        [Fact]
        public void The_active_calibration_is_the_recordings()
        {
            using var pipe = RawPipeline();
            using var cal = pipe.ActiveCalibration;   // from creation on, before start
            Assert.True(cal.IsStereo);
            Assert.Equal(LensModel.Opencv8, cal.LensModel);
            Assert.InRange(cal.BaselineM, 0.09, 0.12);
            var doc = (Dictionary<string, object?>)Interop.Json.Parse(cal.ToJson())!;
            Assert.Equal(2, ((List<object?>)doc["cameras"]!).Count);
        }

        [Fact]
        public void A_controls_reset_gives_the_names_not_applied_empty_when_all_were()
        {
            using var pipe = RawPipeline();
            pipe.Start();
            IReadOnlyList<string> refused = pipe.Controls(ControlScope.Pipeline).Reset();
            Assert.Empty(refused);
            pipe.Stop();
        }

        static List<byte[]> Payloads(string path)
        {
            using var src = new MkvSource(path, ReplayMode.EveryFrame, pacePlayback: false);
            src.Open();
            var list = new List<byte[]>();
            RawFrame? f;
            while ((f = src.Grab(TimeSpan.FromSeconds(1))) != null)
                using (f) list.Add(f.Payload.ToArray());
            return list;
        }

        [Fact]
        public void A_pipeline_records_what_it_replays()
        {
            var output = Path.Combine(Repo.TempDir(), "again.mkv");
            RecordingStatus? status;
            RecordingResult result;
            int n;
            using (var pipe = RawPipeline())
            {
                pipe.Start();
                Assert.Null(pipe.Recording.Status());
                pipe.Recording.Start(output);
                n = 0;
                foreach (var p in pipe.Frames()) { n++; p.Dispose(); }
                status = pipe.Recording.Status();
                result = pipe.Recording.Stop();
            }
            Assert.True(status!.IsRecording);
            Assert.Equal(output, status.Path);
            Assert.Null(result.Error);
            Assert.Equal(24, n);
            Assert.InRange(result.Frames, 20, 24);
            var original = Payloads(Repo.SampleMkv);
            var copy = Payloads(output);
            Assert.Equal(result.Frames, copy.Count);
            Assert.Equal(original.Skip(original.Count - copy.Count).ToList(), copy);
        }

        [Fact]
        public void A_replays_seek_plays_again_after_the_end()
        {
            using var pipe = RawPipeline();
            Assert.Equal(ErrorCode.InvalidArgument, Assert.Throws<DepzException>(() => pipe.Replay.Seek()).Code);
            Assert.Equal(ErrorCode.InvalidArgument, Assert.Throws<DepzException>(() => pipe.Replay.Seek(0, 0)).Code);
            Assert.Equal(ErrorCode.InvalidArgument, Assert.Throws<DepzException>(() => pipe.Replay.Step(2)).Code);
            pipe.Start();
            var first = 0;
            foreach (var p in pipe.Frames()) { first++; p.Dispose(); }
            Assert.True(pipe.Replay.AtEof);
            pipe.Replay.Pause();
            Assert.True(pipe.Replay.IsPaused);
            pipe.Replay.Seek(frame: 0);
            Assert.False(pipe.Replay.AtEof);
            pipe.Replay.Resume();
            Assert.False(pipe.Replay.IsPaused);
            var again = 0;
            foreach (var p in pipe.Frames()) { again++; p.Dispose(); }
            Assert.Equal(first, again);
        }

        [Fact]
        public void A_website_setting_that_is_refused_leaves_the_settings_before()
        {
            DepzSdk.Configure(NoStore);
            foreach (var bad in new[] { NoStore with { CalibrationWebUrl = "" }, NoStore with { CalibrationWebUrl = "depz.ai" },
                                        NoStore with { CalibrationWebTimeoutS = 0 }, NoStore with { CalibrationWebTimeoutS = double.NaN } })
                Assert.Equal(ErrorCode.InvalidArgument, Assert.Throws<DepzException>(() => DepzSdk.Configure(bad)).Code);
            Assert.Same(NoStore, DepzSdk.CurrentSettings);
        }

        [Fact]
        public void Settings_reach_the_library()
        {
            var s = Settings.FromEnv();
            Assert.NotNull(s.CalibrationWebUrl);
            DepzSdk.Configure(NoStore with { Recalibration = RecalibrationMode.Off });
            using var pipe = RawPipeline();
            // made with them: a later Configure is for what is made after it
            DepzSdk.Configure(NoStore with { Recalibration = RecalibrationMode.Continuous });
            pipe.Start();
            var status = pipe.Recalibration.Status();
            Assert.Equal(RecalibrationMode.Off, status.Mode);
            Assert.Null(status.Error);
        }

        [SkippableFact]
        public void A_region_set_while_it_runs_is_in_force_and_named_by_its_packets()
        {
            using var inference = DepzInference.BuildInference("sgbm", "360x640");
            using var stage = new DepthStage(inference);
            using var pipe = new Pipeline(Sample(), new Stage[] { stage },
                new PipelineConfig { Streams = Streams.Depth, MaxOutputQueue = 1, OutputDropPolicy = DropPolicy.Block });
            pipe.Start();
            using (var p = pipe.Get(TimeSpan.FromSeconds(30))) Assert.Null(p!.Roi);
            pipe.SetRoi(new InferenceRoi(0.25, 0.125, 0.5, 0.625) { FrameWidth = 640 });
            (double, double, double, double)? on = null;
            for (var i = 0; i < 5 && on == null; i++)
                using (var p = pipe.Get(TimeSpan.FromSeconds(30))) on = p?.Roi;
            Assert.Equal((0.25, 0.125, 0.5, 0.625), on);
            Assert.Equal(640, pipe.Info.Roi!.FrameWidth);
        }
    }
}
