// SPDX-License-Identifier: Apache-2.0
using System;
using System.IO;
using System.Linq;
using Xunit;

namespace Depz.Camera.Sdk.Tests
{
    /// <summary>The cameras a program hands over (DepzSdk.AddUsbDevice).</summary>
    public class UsbDeviceTests
    {
        const string Serial = "RRX6L1PSJ4";

        static readonly Settings Quiet = new Settings { CorrectionStore = false, CalibrationWeb = false, CalibrationCache = false, CorrectionLocalCopy = false };

        [SkippableFact]
        public void What_is_no_usb_descriptor_is_refused_and_not_kept()
        {
            Skip.IfNot(OperatingSystem.IsLinux(), "USB descriptors are Linux's and Android's");
            Assert.Equal(ErrorCode.InvalidArgument, Assert.Throws<DepzException>(() => DepzSdk.AddUsbDevice(-1)).Code);
            var path = Path.Combine(Repo.TempDir(), "file");
            using (var f = new FileStream(path, FileMode.Create))
            {
                var fd = (int)f.SafeFileHandle.DangerousGetHandle();
                Assert.Equal(ErrorCode.InvalidArgument, Assert.Throws<DepzException>(() => DepzSdk.AddUsbDevice(fd)).Code);
                f.WriteByte(1);                     // the program's own stays open
            }
            Assert.False(DepzSdk.RemoveUsbDevice(Serial));
            Assert.Throws<ArgumentNullException>(() => DepzSdk.RemoveUsbDevice(null!));
            Directory.Delete(Path.GetDirectoryName(path)!, true);
        }

        [SkippableFact]
        public void Another_system_has_no_usb_descriptors()
        {
            Skip.If(OperatingSystem.IsLinux(), "Windows and macOS");
            Assert.Equal(ErrorCode.UnsupportedPlatform, Assert.Throws<DepzException>(() => DepzSdk.AddUsbDevice(3)).Code);
        }

        /// <summary>Without a camera abi_app_cameras has the same, in C. On a real descriptor: DEPZ_TEST_USB_NODE, a DEPZ camera's /dev/bus/usb/BBB/DDD
        /// (scripts/virtual-camera.sh), in a run without DEPZ_TEST_NO_DEVICES (dotnet test --settings with a
        /// file of its own: tests.runsettings sets it).</summary>
        [SkippableFact]
        public void A_handed_over_camera_outlives_a_configure_on_a_real_descriptor()
        {
            var node = Environment.GetEnvironmentVariable("DEPZ_TEST_USB_NODE");
            Skip.If(string.IsNullOrEmpty(node), "DEPZ_TEST_USB_NODE is not set");
            DepzSdk.Configure(Quiet);
            AttachedCamera added;
            using (var f = new FileStream(node!, FileMode.Open, FileAccess.ReadWrite, FileShare.ReadWrite, 1))
                added = DepzSdk.AddUsbDevice((int)f.SafeFileHandle.DangerousGetHandle());
            try
            {
                Assert.True(added.AppProvided);
                Assert.True(DepzSdk.ListCameras().Single(c => c.Serial == added.Serial).AppProvided);
                DepzSdk.Configure(Quiet with { Recalibration = RecalibrationMode.Off });
                Assert.Contains(DepzSdk.ListCameras(), c => c.Serial == added.Serial && c.AppProvided);
                using var cam = DepzSdk.FindCamera(added.Serial);
                Assert.Equal(added.Serial, cam.Serial);
                // an open camera goes on while the settings change and its entry leaves
                using var source = new CameraSource(cam);
                source.Open();
                using (var frame = source.Grab(TimeSpan.FromSeconds(10))) Assert.NotNull(frame);
                DepzSdk.Configure(Quiet);
                Assert.True(DepzSdk.RemoveUsbDevice(added.Serial));
                for (var i = 0; i < 5; i++)
                    using (var frame = source.Grab(TimeSpan.FromSeconds(10))) Assert.NotNull(frame);
            }
            finally { DepzSdk.RemoveUsbDevice(added.Serial.ToLowerInvariant()); }
            Assert.False(DepzSdk.RemoveUsbDevice(added.Serial));
            DepzSdk.Configure(Quiet);
            Assert.DoesNotContain(DepzSdk.ListCameras(), c => c.AppProvided);
        }
    }
}
