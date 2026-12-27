// SPDX-License-Identifier: Apache-2.0
using System;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text.Json;
using Depz.Camera.Sdk.Native;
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

        /// <summary>contracts/recalibration/config_defaults.json: what an unsaid config runs with, also in
        /// the C struct (profile: DEPZ_PROFILE_DEFAULT, the board's, never a fixed normal).</summary>
        [Fact]
        public void The_default_config_is_config_defaults_json()
        {
            var want = Json("config_defaults.json");
            Assert.Equal(JsonValueKind.Null, want.GetProperty("profile").ValueKind);
            foreach (var d in new[] { new RecalibrationConfig(), new Settings().RecalibrationConfigFor(live: true) })
            {
                Assert.Equal(want.GetProperty("persist").GetBoolean(), d.Persist);
                Assert.Equal(want.GetProperty("web_copy").GetBoolean(), d.WebCopy);
                Assert.Equal(0, want.GetProperty("held_terms").GetArrayLength());
                Assert.Equal(CorrectionTerms.None, d.HeldTerms);
                Assert.Null(d.Profile);
                var c = d.ToNative();
                Assert.Equal(NativeMethods.DEPZ_PROFILE_DEFAULT, c.profile);
                Assert.Equal(NativeMethods.DEPZ_SWITCH_ON, c.persist);
                Assert.Equal(NativeMethods.DEPZ_SWITCH_ON, c.web_copy);
            }
            Assert.Equal("continuous", want.GetProperty("mode_live").GetString());
            Assert.Equal(RecalibrationMode.Continuous, new Settings().RecalibrationConfigFor(live: true).Mode);
            Assert.Equal(RecalibrationMode.Off, new Settings().RecalibrationConfigFor(live: false).Mode);
            Assert.Equal((int)RecalibrationProfile.Light, new RecalibrationConfig { Profile = RecalibrationProfile.Light }.ToNative().profile);
        }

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
                // the shape and the distance: nothing measured (NaN is none), no known distance given
                Assert.Equal(RecalibrationGrade.Unknown, s.ShapeGrade);
                Assert.True(double.IsNaN(s.RowMisalignmentPx));
                Assert.True(double.IsNaN(s.RowUncertaintyPx));
                Assert.True(double.IsNaN(s.DistanceShiftPx) && double.IsNaN(s.DistanceUncertaintyPx) && double.IsNaN(s.DistanceErrorPerM));
                Assert.Equal(RecalibrationDistance.Unverified, s.Distance);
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
                    // a trigger that takes a fixed part of the loop measures the same frames for ever (the
                    // Jetson, 2026-12-26): a pause that varies moves the next one along the loop
                    if (samples.Count == 0) System.Threading.Thread.Sleep(triggers * 130 % 800);
                }
                var last = r.Status();
                Assert.Empty(r.Samples(Now() + 60));
                Assert.True(samples.Count > 0,
                    $"no sample kept in {triggers} triggers (60 s); last status: shape grade {last.ShapeGrade}, reason {last.Reason}, points {last.Points}");
                Assert.NotNull(last.Reason);
                Assert.All(samples, x => Assert.NotEqual(RecalibrationGrade.Unknown, x.ShapeGrade));
                for (var i = 1; i < samples.Count; i++) Assert.True(samples[i - 1].Time <= samples[i].Time);
                Assert.InRange(samples[0].Time, t0, Now());
                var since = r.Samples(samples[samples.Count - 1].Time);
                Assert.Equal(samples[samples.Count - 1], since[0]);
                var (got, want) = (samples[0], vec.GetProperty("first"));
                Assert.Equal(want.GetProperty("shape_grade").GetString(), got.ShapeGrade.ToString().ToLowerInvariant());
                // no offset is seen on this loop: none, exactly
                Assert.Equal(want.GetProperty("distance_shift_px").ValueKind == JsonValueKind.Null, double.IsNaN(got.DistanceShiftPx));
                foreach (var tol in vec.GetProperty("tolerance").EnumerateObject())
                {
                    var g = tol.Name switch
                    {
                        "row_misalignment_px" => got.RowMisalignmentPx,
                        "row_uncertainty_px" => got.RowUncertaintyPx,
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
