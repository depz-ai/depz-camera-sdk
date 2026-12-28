// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using System.Linq;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>What the binding reads without a camera: a camera family's modes (with their
    /// geometry) and controls, this computer's facts, the scan's web option, a lens model's enum, a
    /// correction's derived terms and the standalone decode (Python: camera_family_modes,
    /// camera_family_controls, system_info, scan_cameras(web=False), LensModel, Correction.vertical /
    /// offset, FrameSource.decode_to_bgr's default).</summary>
    public class FamilyAndSystemTests
    {
        static ErrorCode? CodeOf(Action call)
        {
            try { call(); return null; }
            catch (DepzException e) { return e.Code; }
        }

        public static IEnumerable<object[]> Families() =>
            new[] { "varius", "minima", "clarity", "odin", "odin_mini" }.Select(f => new object[] { f });

        [Theory]
        [MemberData(nameof(Families))]
        public void A_family_offers_its_modes_with_their_geometry(string family)
        {
            var modes = DepzSdk.CameraFamilyModes(family);
            Assert.NotEmpty(modes);
            Assert.Single(modes, m => m.IsDefault);
            foreach (var m in modes)
            {
                // an offered mode: one scale on both axes, no crop
                Assert.True(m.Geometry.ScaleX > 0, m.Slug);
                Assert.Equal(m.Geometry.ScaleX, m.Geometry.ScaleY, 12);
                Assert.Equal((0.0, 0.0), (m.Geometry.CropX, m.Geometry.CropY));
                Assert.Contains(m.Geometry.Kind, new[] { "native", "scale" });
                Assert.Contains(m.Geometry.Eye, new[] { "", "left", "right" });
                // the mode by its slug is the same record
                Assert.Equal(m, DepzSdk.CameraFamilyMode(family, m.Slug));
            }
            Assert.Equal(ErrorCode.NotFound, CodeOf(() => DepzSdk.CameraFamilyMode(family, "1x1@1/MJPG/stereo")));
        }

        [Theory]
        [MemberData(nameof(Families))]
        public void A_family_has_its_controls_without_a_camera(string family)
        {
            var controls = DepzSdk.CameraFamilyControls(family);
            Assert.NotEmpty(controls);
            Assert.All(controls, c => Assert.False(c.HasValue, c.Name));
            Assert.Equal(controls.Count, controls.Select(c => c.Name).Distinct().Count());
        }

        [Fact]
        public void An_unknown_family_has_no_modes_and_no_controls()
        {
            Assert.Empty(DepzSdk.CameraFamilyModes("no_such_family"));
            Assert.Empty(DepzSdk.CameraFamilyControls("no_such_family"));
            Assert.Equal(ErrorCode.NotFound, CodeOf(() => DepzSdk.CameraFamilyMode("no_such_family", "640x360@30/MJPG/stereo")));
        }

        [Fact]
        public void The_system_info_names_this_computer()
        {
            var s = DepzSdk.GetSystemInfo();
            Assert.Contains(s.Os, new[] { "linux", "windows", "macos" });
            Assert.False(string.IsNullOrEmpty(s.OsRelease));
            Assert.Contains(s.Machine, new[] { "x86_64", "aarch64", "AMD64", "ARM64", "arm64" });
            Assert.Null(s.Cameras);
            if (s.Board == null) Assert.Equal(RecalibrationProfile.Normal, s.RecalibrationProfile);
            else Assert.Contains(s.Board, new[] { "rpi4", "rpi5", "rk3588", "rockchip", "jetson" });
            var listed = DepzSdk.GetSystemInfo(listCameras: true);
            Assert.NotNull(listed.Cameras);
            Assert.Equal(DepzSdk.ListCameras().Count, listed.Cameras!.Count);
        }

        [Fact]
        public void A_scan_without_the_web_and_a_find_of_an_absent_serial()
        {
            Assert.Equal("1", Environment.GetEnvironmentVariable("DEPZ_TEST_NO_DEVICES"));
            Assert.Empty(DepzSdk.ScanCameras(web: false));   // tests.runsettings: no attached camera is seen
            Assert.Equal(ErrorCode.CameraNotFound, CodeOf(() => DepzSdk.FindCamera("ZZ00000000", web: false).Dispose()));
        }

        [Fact]
        public void A_calibration_names_its_lens_model_with_the_enum()
        {
            using var src = new MkvSource(Repo.SampleMkv, ReplayMode.EveryFrame, pacePlayback: false);
            using var cal = src.BaseCalibration ?? throw new InvalidOperationException("the sample recording has a calibration");
            Assert.Equal(LensModel.Opencv8, cal.LensModel);
            Assert.Equal(new[] { "opencv5", "opencv8", "kb4", "eucm", "splined" },
                Enum.GetValues(typeof(LensModel)).Cast<LensModel>().Select(m => m.Value()));
            Assert.Equal(cal.LensModel, cal.Rescaled(cal.ImageWidth / 2, cal.ImageHeight / 2).LensModel);
        }

        [Fact]
        public void A_correction_gives_its_vertical_and_offset()
        {
            var c = new Correction(0.002, 0.003, -0.004, 0.005);
            Assert.Equal(-0.002, c.Vertical);
            Assert.Equal(-0.004, c.Offset);
        }

        [Fact]
        public void Bytes_decode_as_the_sdk_decodes_a_frame()
        {
            // YUYV grey: Y 128, U 128, V 128 -> BGR (128, 128, 128); 4 x 2 px
            var yuyv = Enumerable.Repeat((byte)128, 4 * 2 * 2).ToArray();
            var img = FrameSource.DecodeBgr(yuyv, "yuyv", 4, 2) ?? throw new InvalidOperationException("YUYV decodes");
            Assert.Equal((4, 2, PixelFormat.Bgr8), (img.Width, img.Height, img.Format));
            for (var y = 0; y < 2; y++)
                for (var x = 0; x < 12; x++)
                    Assert.InRange(img.Bytes[y * img.StrideBytes + x], 126, 130);
            var kept = img.Memory;   // its own reference
            img.Dispose();
            Assert.Throws<ObjectDisposedException>(() => img.ToArray());
            Assert.InRange(kept.Span[0], 126, 130);
            // turned eyes: a 4 x 2 stereo frame is two 2 x 2 eyes, each turned: still 4 x 2
            var turned = FrameSource.DecodeBgr(yuyv, "YUYV", 4, 2, eyeRotationsDeg: (90, 90), isStereo: true)!;
            Assert.Equal((4, 2), (turned.Width, turned.Height));
            // a mono picture turned by 90 degrees: 2 x 4
            var mono = FrameSource.DecodeBgr(yuyv, "YUYV", 4, 2, eyeRotationsDeg: (-90, -90))!;
            Assert.Equal((2, 4), (mono.Width, mono.Height));
            // each eye its own way, and in swapped halves (the Ultra Short Varius V): the left half
            // dark (Y 50), the right half bright (Y 200); with swapped halves the bright one is the left eye
            var halves = new byte[4 * 2 * 2];
            for (var i = 0; i < halves.Length; i++) halves[i] = 128;
            for (var y = 0; y < 2; y++)
                for (var x = 0; x < 4; x++) halves[y * 8 + x * 2] = (byte)(x < 2 ? 50 : 200);
            var straight = FrameSource.DecodeBgr(halves, "YUYV", 4, 2, eyeRotationsDeg: (-90, 90), isStereo: true)!;
            Assert.True(straight.Bytes[0] < 128 && straight.Bytes[3 * 3] > 128, "not swapped: dark left, bright right");
            var swapped = FrameSource.DecodeBgr(halves, "YUYV", 4, 2, eyeRotationsDeg: (90, -90), eyesSwapped: true,
                isStereo: true)!;
            Assert.Equal((4, 2), (swapped.Width, swapped.Height));
            Assert.True(swapped.Bytes[0] > 128 && swapped.Bytes[3 * 3] < 128, "swapped: the bright half is the left eye");
            // one eye turned and the other not: invalid_argument
            Assert.Equal(ErrorCode.InvalidArgument,
                CodeOf(() => FrameSource.DecodeBgr(halves, "YUYV", 4, 2, eyeRotationsDeg: (90, 0), isStereo: true)));
            // bytes that do not decode: null (a dropped frame); a rotation it has not: invalid_argument
            Assert.Null(FrameSource.DecodeBgr(new byte[] { 1, 2, 3 }, "MJPG", 4, 2));
            Assert.Null(FrameSource.DecodeBgr(Array.Empty<byte>(), "YUYV", 4, 2));
            Assert.Equal(ErrorCode.InvalidArgument, CodeOf(() => FrameSource.DecodeBgr(yuyv, "YUYV", 4, 2, eyeRotationsDeg: (45, 45))));
        }
    }
}
