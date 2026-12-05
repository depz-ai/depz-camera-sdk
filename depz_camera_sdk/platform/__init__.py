"""Platform abstraction.

Three backends: :class:`LinuxBackend` (V4L2 ioctl + sysfs USB
iProduct), :class:`WindowsBackend` (DirectShow enumeration +
``IAMVideoProcAmp``/``IAMCameraControl``) and :class:`DarwinBackend`
(AVFoundation capture + UVC control transfers through IOUSBHost).

Concrete impl is selected by :func:`current_backend` and cached for
the process lifetime.

The process setup that used to run when this package was imported (the
OpenCL switch, the CUDA runtime preload) is ``depz_camera_sdk._runtime``,
called explicitly when ``depz_camera_sdk`` is imported.

Internal to the SDK: a program reaches cameras through
``depz_camera_sdk.find_camera`` / ``scan_cameras`` and ``CameraSource``;
nothing here is part of the public surface.
"""

# (The SDK's own modules import these from here.)
from .base import (  # noqa: F401
    CameraControls,
    PlatformBackend,
    VideoDeviceInfo,
    current_backend,
)


__all__: list = []
