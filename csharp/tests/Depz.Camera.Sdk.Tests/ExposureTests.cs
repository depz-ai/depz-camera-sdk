// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.Json.Nodes;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>A frame's gain (Python: FrameTiming.gain) as the recording says it: its value where one
    /// was recorded, null where not.</summary>
    public class FrameGainTests
    {
        public FrameGainTests() { DepzSdk.Configure(new Settings { CorrectionStore = false, CalibrationWeb = false, CalibrationCache = false, CorrectionLocalCopy = false }); }

        static List<double?> Gains(string path)
        {
            using var src = new MkvSource(path, ReplayMode.EveryFrame, pacePlayback: false);
            src.Open();
            var gains = new List<double?>();
            while (src.Grab(TimeSpan.FromSeconds(5)) is { } f)
                using (f) gains.Add(f.Timing!.Gain);
            return gains;
        }

        [Fact]
        public void A_recording_without_the_gain_gives_null()
        {
            Assert.Equal(new double?[6], Gains(Repo.Contracts("recording", "tiny_stereo.mkv")));
        }

        [Fact]
        public void A_recorded_gain_is_the_frames()
        {
            // the first frame's "gain":null made 31.0 (as many bytes): the rest stays not known
            var bytes = File.ReadAllBytes(Repo.Contracts("recording", "tiny_stereo.mkv"));
            var at = bytes.AsSpan().IndexOf(Encoding.ASCII.GetBytes("\"gain\":null"));
            Assert.True(at > 0);
            Encoding.ASCII.GetBytes("31.0").CopyTo(bytes, at + "\"gain\":".Length);
            var path = Path.Combine(Path.GetTempPath(), $"depz-gain-{Guid.NewGuid():N}.mkv");
            File.WriteAllBytes(path, bytes);
            try { Assert.Equal(new double?[] { 31.0, null, null, null, null, null }, Gains(path)); }
            finally { File.Delete(path); }
        }
    }

    /// <summary>The settings of the SDK's automatic exposure (controls.h) on the native SDK's stand-in
    /// camera (TESTS ONLY; "sdk_exposure": the SDK runs its automatic there): run by tools/run_tests.sh in a
    /// process of its own started with DEPZ_TEST_STAND_IN_CAMERA naming a file this class rewrites.</summary>
    [Trait("Category", "Exposure")]
    [Collection("Exposure")]
    public class ExposureTests
    {
        static readonly string[] Limits = { "exposure_lock", "exposure_max_ms", "exposure_min_ms", "exposure_ms", "exposure_priority", "gain_max", "gain_min" };

        static CameraInfo StandIn(bool sdkExposure)
        {
            var file = Environment.GetEnvironmentVariable("DEPZ_TEST_STAND_IN_CAMERA");
            Assert.False(string.IsNullOrEmpty(file), "run by tools/run_tests.sh's exposure step");
            var doc = new JsonObject
            {
                ["recording"] = Repo.Contracts("recording", "tiny_stereo.mkv"),
                ["clock_domain"] = "ex_" + Guid.NewGuid().ToString("N").Substring(0, 12),   // controls of its own
            };
            if (sdkExposure) doc["sdk_exposure"] = true;
            File.WriteAllText(file!, doc.ToJsonString());
            DepzSdk.Configure(new Settings { CorrectionStore = false, CalibrationWeb = false, CalibrationCache = false, CorrectionLocalCopy = false });
            return DepzSdk.FindCamera();
        }

        static Pipeline Raw(CameraSource src) => new Pipeline(src, Array.Empty<Stage>(), new PipelineConfig
        {
            Streams = Streams.Raw, Recalibration = new RecalibrationConfig { Mode = RecalibrationMode.Off },
        });

        [Fact]
        public void Where_the_camera_runs_its_own_automatic_the_limits_are_not_applied()
        {
            using var info = StandIn(false);
            using var p = Raw(new CameraSource(info));
            p.Start();
            var cam = p.Controls(ControlScope.Camera);
            Assert.Equal(Limits.Where(DepzSdk.ExposureLowBlur.ContainsKey),
                cam.SetMany(DepzSdk.ExposureLowBlur).OrderBy(n => n, StringComparer.Ordinal));
            Assert.Equal(3, cam.Get("auto_exposure").Value);
            Assert.DoesNotContain(cam.List(), c => Limits.Contains(c.Name));
            p.Stop();
        }

        [Fact]
        public void The_limits_are_given_before_open_and_written_while_streaming_with_their_fraction()
        {
            using var info = StandIn(true);
            using var src = new CameraSource(info, initialControls: new Dictionary<string, double>(DepzSdk.ExposureLowBlur)
            {
                ["exposure_max_ms"] = 4.99,
            });
            src.Open();
            var listed = src.ListCameraControls().ToDictionary(c => c.Name);
            Assert.All(Limits, n => Assert.Contains(n, listed.Keys));
            Assert.Equal(4.99, listed["exposure_max_ms"].Value, 2);
            Assert.True(listed["exposure_min_ms"].EnumValues.Count > 2 && listed["exposure_max_ms"].EnumValues.Count > 2);
            Assert.Equal(new[] { "low_noise", "low_blur" }, listed["exposure_priority"].EnumValues.Select(m => m.Label));
            Assert.Equal(1, listed["exposure_priority"].Value);
            Assert.True(src.CameraControls!.Set("exposure_max_ms", 9.97));
            Assert.Equal(9.97, src.CameraControls!.Get("exposure_max_ms")!.Value, 2);
            src.Close();
        }

        [Fact]
        public void A_pipelines_camera_takes_a_ready_set_and_a_frames_gain_is_the_one_written()
        {
            using var info = StandIn(true);
            using var p = Raw(new CameraSource(info));
            p.Start();
            var cam = p.Controls(ControlScope.Camera);
            Assert.Empty(cam.SetMany(DepzSdk.ExposureLowBlur));
            Assert.Equal(1, cam.Get("exposure_priority").Value);
            cam.Set("exposure_max_ms", 9.97);
            Assert.Equal(9.97, cam.Get("exposure_max_ms").Value, 2);
            Assert.Empty(cam.SetMany(DepzSdk.ExposureLowNoise));
            Assert.True(cam.Get("exposure_max_ms").Value > 10);   // no limit: the longest the frame allows
            Assert.Empty(cam.SetMany(DepzSdk.ExposureLowLight));
            Assert.True(cam.Get("exposure_max_ms").Value > 40);   // longer than a frame
            cam.Set("auto_exposure", 1);
            cam.Set("gain", 31);
            var until = DateTime.UtcNow + TimeSpan.FromSeconds(20);
            double? gain = null;
            while (gain != 31 && DateTime.UtcNow < until)
                using (var f = p.Get(TimeSpan.FromSeconds(5))) gain = f?.Timing?.Gain;
            Assert.Equal(31.0, gain);
            p.Stop();
        }
    }
}
