// SPDX-License-Identifier: Apache-2.0
using System;
using System.Runtime.InteropServices;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>A source's counters (Python FrameSource.stats, get_pump_stats), the host clock's name
    /// (timing.HOST_CLOCK_DOMAIN), and Pipeline.SetStreamEnabled's answer (applied, reason).</summary>
    public class SourceStatsAndStreamsTests
    {
        static MkvSource Tiny() =>
            new MkvSource(Repo.Contracts("recording", "tiny_stereo.mkv"), ReplayMode.EveryFrame, loop: true, pacePlayback: false);

        [Fact]
        public void A_recording_counts_nothing_and_ticks_its_pump_once_per_call()
        {
            using var src = Tiny();
            Assert.Equal(new SourceStats(), src.Stats());
            src.Open();
            using (var f = src.Grab(TimeSpan.FromSeconds(5))) Assert.NotNull(f);
            Assert.Equal(new SourceStats(0, 0, 0), src.Stats());
            // an every-frame recording has no pump of its own: (1, 0) per call, so per-frame metrics tick
            Assert.Equal((1L, 0L), src.GetPumpStats());
            Assert.Equal((1L, 0L), src.GetPumpStats());
            src.Close();
        }

        [Fact]
        public void The_host_clock_is_named_as_the_contract_names_this_platforms()
        {
            var want = RuntimeInformation.IsOSPlatform(OSPlatform.Windows) ? "windows_qpc"
                : RuntimeInformation.IsOSPlatform(OSPlatform.OSX) ? "macos_mach" : "linux_monotonic";
            Assert.Equal(want, DepzSdk.HostClockDomain);
            using var doc = System.Text.Json.JsonDocument.Parse(System.IO.File.ReadAllText(Repo.Contracts("camera-timing", "timing.json")));
            var platform = RuntimeInformation.IsOSPlatform(OSPlatform.Windows) ? "win32"
                : RuntimeInformation.IsOSPlatform(OSPlatform.OSX) ? "darwin" : "linux";
            Assert.Equal(doc.RootElement.GetProperty("host_clock").GetProperty(platform).GetProperty("clock_domain").GetString(),
                DepzSdk.HostClockDomain);
        }

        [Fact]
        public void A_stream_that_is_on_already_brings_what_it_needs()
        {
            using var model = DepzInference.BuildInference("sgbm", "360x640");
            using var p = new Pipeline(Tiny(), new Stage[] { new DepthStage(model) },
                new PipelineConfig { Streams = Streams.Depth, OutputDropPolicy = DropPolicy.DropOldest });
            p.Start();
            Assert.Equal(Streams.Depth, p.Info.Streams);
            Assert.Equal((true, ""), p.SetStreamEnabled(Streams.Depth, true));
            Assert.Equal(Streams.Disparity | Streams.Depth, p.Info.Streams);
        }

        [Fact]
        public void SetStreamEnabled_answers_applied_and_why_not_as_the_reference()
        {
            using var model = DepzInference.BuildInference("sgbm", "360x640");
            using var p = new Pipeline(Tiny(), new Stage[] { new DepthStage(model) },
                new PipelineConfig { Streams = Streams.Disparity | Streams.Depth, OutputDropPolicy = DropPolicy.DropOldest });
            p.Start();
            Assert.Equal(Streams.Disparity | Streams.Depth, p.Info.Streams & (Streams.Disparity | Streams.Depth));

            // off, while depth needs it: refused, nothing changed
            Assert.Equal((false, "depended on by: depth"), p.SetStreamEnabled(Streams.Disparity, false));
            Assert.Equal(Streams.Disparity, p.Info.Streams & Streams.Disparity);
            // with cascade: both off
            Assert.Equal((true, ""), p.SetStreamEnabled(Streams.Disparity, false, cascade: true));
            Assert.Equal(Streams.None, p.Info.Streams & (Streams.Disparity | Streams.Depth));
            // on: what it needs comes on with it
            Assert.Equal((true, ""), p.SetStreamEnabled(Streams.Depth, true));
            Assert.Equal(Streams.Disparity | Streams.Depth, p.Info.Streams & (Streams.Disparity | Streams.Depth));
            Assert.Equal((true, ""), p.SetStreamEnabled(Streams.Rectified, true));
            Assert.Equal(Streams.Rectified, p.Info.Streams & Streams.Rectified);

            // one stream only: a set of two, or none, is no stream
            foreach (var bad in new[] { Streams.Disparity | Streams.Depth, Streams.None })
            {
                var e = Assert.Throws<DepzException>(() => p.SetStreamEnabled(bad, true));
                Assert.Equal(ErrorCode.InvalidArgument, e.Code);
            }
            p.Stop();
        }
    }
}
