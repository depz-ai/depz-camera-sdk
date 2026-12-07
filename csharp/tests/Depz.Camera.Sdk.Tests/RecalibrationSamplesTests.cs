// SPDX-License-Identifier: Apache-2.0
using System;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text.Json;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>Pipeline.Recalibration over depz_recal_*: the status' codes as enums (status.json's
    /// words), and contracts/recalibration/replay_samples.json - the replay looped in real time, manual
    /// (persist off, no web copy, the normal profile), triggers after the first packet until a sample is
    /// kept (up to 60 s, as the reference's generator); the first sample meets the reference's within
    /// the file's tolerance, every one has a grade, oldest first, and since filters by time (as the Rust
    /// binding's tests/recalibration.rs).</summary>
    public class RecalibrationSamplesTests
    {
        static double Now() => DateTimeOffset.UtcNow.ToUnixTimeMilliseconds() / 1000.0;

        static JsonElement Json(string name) =>
            JsonDocument.Parse(File.ReadAllText(Repo.Contracts("recalibration", name))).RootElement;

        [Fact]
        public void The_codes_are_status_json_s()
        {
            var st = Json("status.json");
            Assert.Equal(st.GetProperty("reason").EnumerateArray().Select(r => (r.GetProperty("code").GetString(), r.GetProperty("meaning").GetString())),
                Enum.GetValues(typeof(RecalibrationReason)).Cast<RecalibrationReason>().Select(r => ((string?)r.Value(), (string?)r.Meaning())));
            Assert.Equal(st.GetProperty("unavailable").EnumerateArray().Select(r => (r.GetProperty("code").GetString(), r.GetProperty("meaning").GetString())),
                Enum.GetValues(typeof(RecalibrationUnavailable)).Cast<RecalibrationUnavailable>().Select(r => ((string?)r.Value(), (string?)r.Meaning())));
        }

        [Fact]
        public void The_samples_of_a_replay_are_the_references()
        {
            var vec = Json("replay_samples.json");
            var t0 = Now();
            using var src = new MkvSource(Repo.Path_(vec.GetProperty("recording").GetString()!), ReplayMode.Realtime, loop: true, pacePlayback: true);
            using var pipe = new Pipeline(src, Array.Empty<Stage>(), new PipelineConfig
            {
                Streams = Streams.Rectified,
                Recalibration = new RecalibrationConfig { Mode = RecalibrationMode.Off, Persist = false, WebCopy = false },
            });
            pipe.Start();
            try
            {
                using (var first = pipe.Get(TimeSpan.FromSeconds(30))) Assert.NotNull(first);
                var r = pipe.Recalibration;
                var s = r.Status();
                // off: nothing measured; a stereo opencv8 calibration: available
                Assert.Equal(RecalibrationMode.Off, s.Mode);
                Assert.True(s.Available);
                Assert.Null(s.Code);
                Assert.Empty(r.Samples());
                Assert.Equal(s.UnverifiedTerms, s.UnverifiedReasons.Keys.Aggregate(CorrectionTerms.None, (a, t) => a | t));
                var words = Json("status.json").GetProperty("unverified_terms").GetProperty("codes").EnumerateArray()
                    .Select(c => c.GetProperty("code").GetString()).ToHashSet();
                Assert.All(s.UnverifiedReasons.Values, w => Assert.Contains(w, words));
                // the generator's profile, not the board's default
                r.Configure(new RecalibrationConfig { Mode = RecalibrationMode.Manual, Persist = false, WebCopy = false,
                    Profile = RecalibrationProfile.Normal });
                s = r.Status();
                Assert.Equal((RecalibrationMode.Manual, RecalibrationProfile.Normal), (s.Mode, s.Profile));
                var samples = r.Samples();
                var triggers = 0;
                var clock = Stopwatch.StartNew();
                while (samples.Count == 0 && clock.Elapsed < TimeSpan.FromSeconds(60))
                {
                    // a trigger whose burst gave too little ends without a correction, or at its timeout
                    try { r.Trigger(TimeSpan.FromSeconds(30)); }
                    catch (DepzException e) when (e.Code == ErrorCode.Timeout) { }
                    triggers++;
                    samples = r.Samples();
                }
                var last = r.Status();
                Assert.Empty(r.Samples(Now() + 60));
                Assert.True(samples.Count > 0,
                    $"no sample kept in {triggers} triggers (60 s); last status: grade {last.Grade}, reason {last.Reason}, points {last.Points}");
                Assert.NotNull(last.Reason);
                Assert.All(samples, x => Assert.NotEqual(RecalibrationGrade.Unknown, x.Grade));
                for (var i = 1; i < samples.Count; i++) Assert.True(samples[i - 1].Time <= samples[i].Time);
                Assert.InRange(samples[0].Time, t0, Now());
                var since = r.Samples(samples[samples.Count - 1].Time);
                Assert.Equal(samples[samples.Count - 1], since[0]);
                var (got, want) = (samples[0], vec.GetProperty("first"));
                Assert.Equal(want.GetProperty("grade").GetString(), got.Grade.ToString().ToLowerInvariant());
                foreach (var tol in vec.GetProperty("tolerance").EnumerateObject())
                {
                    var g = tol.Name switch
                    {
                        "misalignment_px" => got.MisalignmentPx,
                        "uncertainty_px" => got.UncertaintyPx,
                        "points" => got.Points,
                        "coverage" => got.Coverage,
                        var k => throw new InvalidOperationException($"a tolerance this test does not know: {k}"),
                    };
                    var w = want.GetProperty(tol.Name).GetDouble();
                    var bound = tol.Value.GetProperty("abs").GetDouble() + tol.Value.GetProperty("rel").GetDouble() * Math.Abs(w);
                    Assert.True(double.IsFinite(g) && Math.Abs(g - w) <= bound, $"{tol.Name}: {g}, the reference's {w} (tolerance {tol.Value})");
                }
            }
            finally { pipe.Stop(); }
        }
    }
}
