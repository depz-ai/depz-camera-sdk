// SPDX-License-Identifier: Apache-2.0
using System;
using System.IO;
using System.Linq;
using System.Text.Json;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>A live camera's path on the native SDK's stand-in camera (TESTS ONLY:
    /// src/platform/stand_in_camera.hpp): tools/run_tests.sh runs this class alone, in a process
    /// started with DEPZ_TEST_STAND_IN_CAMERA naming tiny_stereo.mkv's camera (.NET hands the
    /// native library only the environment the process started with), and the main run leaves
    /// it out (Category StandIn). The stand-in's calibration is its recording's: no stored record,
    /// so the stored calibration's facts are null, as the reference gives them for a camera
    /// record without one (the client's test_a_camera_info_built_by_hand_is_the_references_record).</summary>
    [Trait("Category", "StandIn")]
    public class StandInCameraTests
    {
        const string Serial = "RRX6L1PSJ4";   // tiny_stereo.mkv's camera: a Varius of the catalog

        public StandInCameraTests()
        {
            Assert.False(string.IsNullOrEmpty(Environment.GetEnvironmentVariable("DEPZ_TEST_STAND_IN_CAMERA")),
                "run by tools/run_tests.sh's stand-in step (DEPZ_TEST_STAND_IN_CAMERA set at the process start)");
            DepzSdk.Configure(new Settings { CorrectionStore = false, CalibrationWeb = false, CalibrationCache = false, CorrectionLocalCopy = false });
        }

        [Fact]
        public void The_listing_and_find_camera_give_the_stand_in_with_its_stored_calibrations_facts()
        {
            var listed = DepzSdk.ScanCameras();
            Assert.Equal(new[] { Serial }, listed.Select(c => c.Serial).ToArray());
            Assert.NotNull(listed[0].Camera);
            using var info = DepzSdk.FindCamera(Serial);
            Assert.Equal("varius", info.CameraFamily);
            Assert.True(info.IsStereo);
            Assert.Equal((null, null, null, null, null),
                (info.Firmware, info.CalibrationNumber, info.CalibrationScheme, info.CalibrationCrc, info.CalibrationSource));
            Assert.Equal((listed[0].Camera!.Firmware, listed[0].Camera!.CalibrationNumber, listed[0].Camera!.CalibrationSource),
                (info.Firmware, info.CalibrationNumber, info.CalibrationSource));
        }

        [Fact]
        public void A_scan_and_a_find_without_the_web_give_the_stand_in()
        {
            Assert.Equal(new[] { Serial }, DepzSdk.ScanCameras(web: false).Select(c => c.Serial).ToArray());
            using var info = DepzSdk.FindCamera(Serial, web: false);
            Assert.Equal(Serial, info.Serial);
            // the family's modes, and behind them the ones its firmware adds (the stand-in is on the oldest
            // firmware a Varius may have: contracts/cameras/family_modes.json, fast_modes and added_modes)
            var family = DepzSdk.CameraFamilyModes(info.CameraFamily);
            Assert.Equal(family, info.Modes.Take(family.Count).ToList());
            using var doc = JsonDocument.Parse(File.ReadAllText(Repo.Contracts("cameras", "family_modes.json")));
            var more = new[] { "fast_modes", "added_modes" }.SelectMany(kind =>
                doc.RootElement.GetProperty(kind).GetProperty("families").GetProperty(info.CameraFamily!)
                .GetProperty("modes").EnumerateArray().Select(m => m.GetProperty("slug").GetString()!)).ToArray();
            Assert.NotEmpty(more);
            Assert.Equal(more, info.Modes.Skip(family.Count).Select(m => m.Slug).ToArray());
        }

        [Fact]
        public void A_camera_sources_exposure_poll_and_no_capture_size()
        {
            using var info = DepzSdk.FindCamera(Serial);
            Assert.Equal(ErrorCode.InvalidArgument,
                Assert.Throws<DepzException>(() => new CameraSource(info, exposurePoll: TimeSpan.FromSeconds(-1))).Code);
            foreach (var poll in new TimeSpan?[] { null, TimeSpan.Zero, TimeSpan.FromMilliseconds(250) })
            {
                using var src = new CameraSource(info, exposurePoll: poll);
                Assert.Equal(poll, src.ExposurePoll);
                Assert.Null(src.CaptureSize);   // a live camera: no streamed size in the C ABI (F-swift-04)
                var opened = src.Open();
                try
                {
                    Assert.True(opened.Width > 0 && opened.Height > 0);
                    Assert.Null(src.CaptureSize);
                    using var f = src.Grab(TimeSpan.FromSeconds(15));
                    Assert.NotNull(f);
                }
                finally { src.Close(); }
            }
        }

        /// <summary>A calibration of one eye given to a stereo camera's source is the source's and
        /// the pipeline's built on it, null the camera's own again; on an open source: InvalidState.</summary>
        [Fact]
        public void A_camera_sources_base_calibration_is_the_one_given()
        {
            using var camera = DepzSdk.FindCamera(Serial);
            var wire = JsonDocument.Parse(File.ReadAllText(Repo.Contracts("calibration", "sdk_json_vectors.json"))).RootElement
                .GetProperty("cases").EnumerateArray().Single(c => c.GetProperty("case").GetString() == "opencv5_mono")
                .GetProperty("wire").GetRawText();
            using var own = camera.BaseCalibration;
            Assert.True(own.IsStereo);
            using var given = Calibration.FromJson(wire);
            using var src = new CameraSource(camera);
            using (var pipe = new Pipeline(src, Array.Empty<Stage>(), new PipelineConfig { Streams = Streams.Raw }))
            {
                // built, not started: the pipeline reads the source's base as it is now
                src.SetBaseCalibration(given);
                using (var c = pipe.ActiveCalibration) Assert.Equal((false, given.LensModel), (c.IsStereo, c.LensModel));
                src.SetBaseCalibration(null);
                using (var c = pipe.ActiveCalibration)
                {
                    Assert.Equal((true, own.LensModel), (c.IsStereo, c.LensModel));
                    Assert.Equal(own.BaselineM, c.BaselineM, 9);
                }
            }
            src.Open();
            try
            {
                var e = Assert.Throws<DepzException>(() => src.SetBaseCalibration(given));
                Assert.Equal(ErrorCode.InvalidState, e.Code);
            }
            finally { src.Close(); }
        }

        [Fact]
        public void The_systems_list_gives_the_stand_in_by_its_descriptor()
        {
            // the stand-in alone (DEPZ_TEST_NO_DEVICES keeps real devices out): its USB serial, nothing opened
            var l = DepzSdk.ListCameras();
            Assert.Equal(new[] { Serial }, l.Select(c => c.Serial).ToArray());
            Assert.All(l, c => Assert.NotNull(c.Name));
        }

        [Fact]
        public void A_cameras_controls_carry_their_value_and_automatic_switch()
        {
            using var info = DepzSdk.FindCamera(Serial);
            using var p = new Pipeline(new CameraSource(info), Array.Empty<Stage>(),
                new PipelineConfig { Streams = Streams.Rectified, Recalibration = new RecalibrationConfig { Mode = RecalibrationMode.Off } });
            p.Start();
            try
            {
                using (var f = p.Get(TimeSpan.FromSeconds(15))) Assert.NotNull(f);
                var cs = p.Controls(ControlScope.Camera).List();
                Assert.NotEmpty(cs);
                Assert.All(cs, c => Assert.True(c.HasValue, $"{c.Name}: the stand-in reads every control back"));
                var gated = cs.Where(c => c.AutoCompanion != null).ToList();
                Assert.NotEmpty(gated);   // the family's exposure / white balance behind their automatic switches
                var names = cs.Select(c => c.Name).ToHashSet();
                Assert.All(gated, c => Assert.Contains(c.AutoCompanion!, names));
            }
            finally { p.Stop(); }
        }
    }
}
