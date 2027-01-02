// SPDX-License-Identifier: Apache-2.0
// The cameras a program hands over (docs/architecture/app-usb-cameras.md): an Android app lists and
// opens USB devices itself and gives the SDK their descriptors. The native library keeps them for the process,
// whatever context was made or released since.
using System;
using Depz.Camera.Sdk.Interop;
using Depz.Camera.Sdk.Native;

namespace Depz.Camera.Sdk
{
    public static partial class DepzSdk
    {
        /// <summary>Hands the SDK a USB descriptor the program opened (Android:
        /// UsbDeviceConnection.getFileDescriptor(); Linux: /dev/bus/usb/BBB/DDD opened for reading and
        /// writing), so that <see cref="ScanCameras"/>, <see cref="FindCamera"/> and
        /// <see cref="ListCameras"/> have the camera behind it. The SDK keeps a duplicate: close yours at
        /// once if you like. The camera is only read: no correction is stored in it. It stays across a
        /// <see cref="Configure"/>, until <see cref="RemoveUsbDevice"/> or until it is unplugged. The same
        /// camera added again replaces the earlier descriptor. Returns the camera as the listing shows it.
        /// Throws DepzException, keeping nothing: invalid_argument (not an open USB descriptor),
        /// unrecognised_camera (not a DEPZ camera, or no serial to read), invalid_serial,
        /// camera_permission_denied, camera_not_found (it is gone), unsupported_platform (not Linux or
        /// Android). Python: add_usb_device.</summary>
        public static AttachedCamera AddUsbDevice(int usbFd)
        {
            unsafe
            {
                depz_attached_camera_t a;
                a.struct_size = (uint)sizeof(depz_attached_camera_t);
                Status.Check(NativeMethods.depz_usb_device_add(Context(), usbFd, &a));
                return AttachedCamera.Of(a);
            }
        }

        /// <summary>Forgets a camera of <see cref="AddUsbDevice"/>, by its serial (letter case ignored);
        /// false: none such. A camera already found, and its sources, keep their descriptor until they
        /// are disposed. Python: remove_usb_device.</summary>
        public static unsafe bool RemoveUsbDevice(string serial)
        {
            var s = Utf8.Bytes(serial ?? throw new ArgumentNullException(nameof(serial)));
            int removed;
            fixed (byte* ps = s) Status.Check(NativeMethods.depz_usb_device_remove(Context(), ps, &removed));
            return removed != 0;
        }
    }
}
