# SPDX-License-Identifier: Apache-2.0
"""App-provided USB cameras and camera events (the reference's
``depz_camera_sdk.cameras.app_devices``) over ``depz_usb_device_add`` /
``depz_usb_device_remove`` / ``depz_camera_event_wait``
(``docs/architecture/app-usb-cameras.md``).

A program that cannot list the system's cameras itself (an Android app) hands the SDK the
usbfs descriptors it opened (:func:`add_usb_device`); :func:`~depz_camera_sdk.scan_cameras`,
:func:`~depz_camera_sdk.find_camera` and :func:`~depz_camera_sdk.system_info`
``(list_cameras=True)`` then list them after the system's cameras. Outside the SDK a camera
is named only by its serial. Events (:func:`wait_camera_event`) are pulled.
"""
from __future__ import annotations

import math
import sys
from dataclasses import dataclass
from enum import Enum
from typing import Optional, Union

from .. import _context, _native
from ..errors import DepzError, ErrorCode
from ..system import AttachedCamera

__all__ = ["add_usb_device", "remove_usb_device", "wait_camera_event", "CameraEvent", "CameraEventKind"]

# The longest single wait handed to the library: a wait without a limit goes on in steps, so
# that the program's signals (Ctrl-C) are seen between them.
_STEP_MS = 1000


class CameraEventKind(str, Enum):
    """What happened to a camera (:attr:`CameraEvent.kind`; a ``str``)."""

    ATTACHED = "attached"
    """The camera entered the set of cameras the SDK lists."""
    DETACHED = "detached"
    """The camera left it (removed, replaced, or unplugged)."""


@dataclass(frozen=True, slots=True)
class CameraEvent:
    """A camera that came or went (:func:`wait_camera_event`)."""

    kind: CameraEventKind
    """:class:`CameraEventKind`: attached or detached."""
    camera: AttachedCamera
    """The camera as the listing shows (showed) it; its serial is always set."""


def _attached(d: dict) -> AttachedCamera:
    return AttachedCamera(name=d["name"], serial=d["serial"], device=d["device"],
                          accessible=d["accessible"], app_provided=d["app_provided"])


def listed_devices(system: list) -> list:
    """The listing of the vendored ``system`` module: the library's list already holds the
    app-provided cameras (after the system's); each with a mark when it is one (a device
    record without ``app_provided``, such as a backend stand-in, is the system's)."""
    return [(d, True if getattr(d, "app_provided", False) else None) for d in system]


def add_usb_device(usb_fd: int) -> AttachedCamera:
    """Hand the SDK a usbfs descriptor the program opened (Android:
    ``UsbDeviceConnection.getFileDescriptor()``; Linux:
    ``os.open("/dev/bus/usb/BBB/DDD", os.O_RDWR)``), so that
    :func:`~depz_camera_sdk.scan_cameras`, :func:`~depz_camera_sdk.find_camera` and
    :func:`~depz_camera_sdk.system_info` list the camera behind it (after the
    system's cameras). The SDK keeps a duplicate (``F_DUPFD_CLOEXEC``); the caller
    may close its own at once. It stays listed until it is removed or unplugged, also
    after :func:`~depz_camera_sdk.configure`. The camera is read through usbfs, read only: nothing
    is written into it, no stored correction is read or written.

    Returns the camera as the listing shows it (its name and serial from its
    descriptors; nothing else of it is read), with
    :attr:`~depz_camera_sdk.AttachedCamera.app_provided` set. The same device added
    again replaces the earlier duplicate (one entry, no second event); the same
    serial at another node replaces the earlier entry (DETACHED, then ATTACHED). An
    old camera (``legacy_camera``) is added: :func:`~depz_camera_sdk.scan_cameras`
    says it needs an update.

    Raises :class:`~depz_camera_sdk.DepzError`, each time keeping no descriptor:
    ``invalid_argument`` (not an open usbfs descriptor; ``details["usb_fd"]``),
    ``unrecognised_camera`` (a USB device that is not a DEPZ camera, or one whose
    serial cannot be read), ``invalid_serial`` (a DEPZ camera whose serial is not
    a valid one), ``camera_permission_denied`` (the descriptor gives no access),
    ``camera_not_found`` (the device is gone), ``unsupported_platform`` (not Linux
    or Android)."""
    if sys.platform not in ("linux", "android"):  # the reference's refusal, before the arguments
        raise DepzError(ErrorCode.UNSUPPORTED_PLATFORM,
                        f"add_usb_device is Linux's and Android's (usbfs), not {sys.platform}'s",
                        {"platform": sys.platform})
    if isinstance(usb_fd, bool) or not isinstance(usb_fd, int) or usb_fd < 0:
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"usb_fd must be an open file descriptor (an int >= 0), got {usb_fd!r}",
                        {"usb_fd": repr(usb_fd)})
    return _attached(_native.usb_device_add(_context.context(), int(usb_fd)))


def remove_usb_device(camera: Union[str, AttachedCamera]) -> bool:
    """Forget an app-provided camera: its serial (letter case ignored) or the
    :class:`~depz_camera_sdk.AttachedCamera` :func:`add_usb_device` returned.
    ``False`` when no such camera was added. Gives a DETACHED event. Cameras
    already resolved from it (:class:`~depz_camera_sdk.CameraInfo`, their sources)
    keep the descriptor until they are released."""
    if isinstance(camera, AttachedCamera):
        serial = camera.serial
    elif isinstance(camera, str):
        serial = camera
    else:
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"remove_usb_device takes a serial or an AttachedCamera, got {camera!r}",
                        {"camera": repr(camera)})
    return _native.usb_device_remove(_context.context(), serial)


def wait_camera_event(timeout: Optional[float] = None) -> Optional[CameraEvent]:
    """The next camera event of this process (:class:`CameraEvent`), or ``None``
    when none came within ``timeout`` seconds (``None``: wait without a limit).
    Each event is given once, also across :func:`~depz_camera_sdk.configure`: one
    consumer at a time. While it waits, the
    app-provided cameras that are gone are noticed within 1 s. Events cover the
    app-provided cameras (:func:`add_usb_device`); the system's cameras are polled
    with :func:`~depz_camera_sdk.scan_cameras`."""
    if timeout is not None and (isinstance(timeout, bool) or not isinstance(timeout, (int, float))
                                or timeout < 0 or math.isnan(timeout)):
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"timeout must be a number of seconds >= 0 or None, got {timeout!r}",
                        {"timeout": repr(timeout)})
    ctx = _context.context()
    if timeout is None:
        while True:
            got = _native.camera_event_wait(ctx, _STEP_MS)
            if got is not None:
                break
    else:
        got = _native.camera_event_wait(ctx, int(min(math.ceil(timeout * 1000), 2**31 - 1)))
    if got is None:
        return None
    return CameraEvent(CameraEventKind(got["kind"]), _attached(got["camera"]))
