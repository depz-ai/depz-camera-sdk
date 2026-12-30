# SPDX-License-Identifier: Apache-2.0
"""The system's camera listing for the vendored ``system`` module (the reference's
``depz_camera_sdk.platform.current_backend``, its listing part only), over
``depz_list_cameras``: the attached DEPZ cameras, none opened or read. Internal: a program
reaches cameras through ``scan_cameras`` / ``find_camera`` / ``CameraSource``, and the list
through ``system_info(list_cameras=True)``."""
from __future__ import annotations

from dataclasses import dataclass

from .. import _context, _native

__all__: list = []


@dataclass(frozen=True, slots=True)
class VideoDeviceInfo:
    """One listed DEPZ camera (the reference's ``VideoDeviceInfo``, its listing fields)."""

    os_id: str
    name: str
    serial: str
    app_provided: bool = False


class _Listing:
    """What ``system._attached_cameras`` asks of a backend."""

    def __init__(self) -> None:
        self._device: "dict[str, str]" = {}

    def list_cameras(self) -> "list[VideoDeviceInfo]":
        listed = _native.list_cameras(_context.context())
        self._device = {d["os_id"]: d["device"] for d in listed}
        return [VideoDeviceInfo(os_id=d["os_id"], name=d["name"], serial=d["serial"],
                                app_provided=d["app_provided"]) for d in listed]

    def os_id_label(self, os_id: str) -> str:
        return self._device.get(os_id, os_id)


def current_backend() -> _Listing:
    return _Listing()
