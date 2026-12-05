"""The camera controls the SDK knows, once, with their id on every platform.

Each row is one UVC control (USB Video Class 1.1/1.5, section 4.2.2): its
unit and selector, and how each operating system names it — the V4L2
control id (Linux), the DirectShow interface and property (Windows), the
UVC request itself (macOS talks to the device directly). The platform
backends build their lookup tables from this one table, and
``contracts/controls.json`` (written by ``scripts/export_contracts.py``) is
this table for every other implementation.

Four rows are not camera settings: DEPZ firmware keeps those values in its
flash, and they hold the correction of the camera's calibration
(``cameras/correction_store.py``; ``storage`` names the field of the
correction they carry, in the order they are written). They are read-only
on the public control paths (``CameraSource.camera_controls``,
``pipeline.controls("camera")``: :func:`refuse_storage_write`); only the
correction store writes them, through the handle under the public one
(``FrameSource._storage_controls``), and the tools' flasher through its own.
"""
from __future__ import annotations

__all__: list = []          # internal: the API is the package's __all__


from dataclasses import dataclass
from typing import Optional

from ..errors import DepzError, ErrorCode

# UVC entities as macOS addresses them: (interface number, unit id).
PROCESSING_UNIT = (0, 2)
CAMERA_TERMINAL = (0, 1)

# Windows hands a UVC pan / tilt value to programs divided by 3600 (arc
# seconds → degrees) and multiplies it back on the way in.
PAN_TILT_UNIT = 3600


@dataclass(frozen=True, slots=True)
class ControlEntry:
    name: str                      # the SDK's canonical name
    unit: str                      # "processing" or "camera" (UVC entity)
    selector: int                  # UVC control selector
    size: int                      # payload bytes of the UVC request
    signed: bool                   # the value is a signed integer
    v4l2_id: int                   # Linux V4L2 control id
    # Windows: ("vpa", property) = IAMVideoProcAmp, ("cc", property) =
    # IAMCameraControl; None = not reachable as a property of its own (the
    # two auto switches ride on their manual property's flags).
    dshow: Optional[tuple[str, int]] = None
    # Pan and tilt are ONE UVC control (selector 0x0D, 8 bytes): the byte
    # offset of this name's half; None for an ordinary control.
    half: Optional[int] = None
    # The correction term this control stores ("pan", "tilt", "focus",
    # "zoom"); None for camera settings.
    storage: Optional[str] = None
    # Windows scales this storage control by PAN_TILT_UNIT.
    windows_scaled: bool = False

    @property
    def entity(self) -> tuple[int, int]:
        return PROCESSING_UNIT if self.unit == "processing" else CAMERA_TERMINAL


_P, _C = "processing", "camera"

CONTROLS: tuple[ControlEntry, ...] = (
    ControlEntry("brightness", _P, 0x02, 2, True, 0x00980900, ("vpa", 0)),
    ControlEntry("contrast", _P, 0x03, 2, False, 0x00980901, ("vpa", 1)),
    ControlEntry("saturation", _P, 0x07, 2, False, 0x00980902, ("vpa", 3)),
    ControlEntry("hue", _P, 0x06, 2, True, 0x00980903, ("vpa", 2)),
    ControlEntry("gain", _P, 0x04, 2, False, 0x00980913, ("vpa", 9)),
    # CT_AE_MODE: a 1-byte bitmap on UVC; the SDK uses the V4L2 menu values.
    ControlEntry("auto_exposure", _C, 0x02, 1, False, 0x009A0901),
    # CT_EXPOSURE_TIME_ABSOLUTE: 4 bytes, 100 µs units.
    ControlEntry("exposure", _C, 0x04, 4, False, 0x009A0902, ("cc", 4)),
    ControlEntry("gamma", _P, 0x09, 2, False, 0x00980910, ("vpa", 5)),
    ControlEntry("white_balance_auto", _P, 0x0B, 1, False, 0x0098090C),
    # Manual colour temperature in K; inactive while white_balance_auto=1.
    ControlEntry("white_balance", _P, 0x0A, 2, False, 0x0098091A, ("vpa", 7)),
    # Anti-flicker menu: 0 = disabled, 1 = 50 Hz, 2 = 60 Hz.
    ControlEntry("power_line_frequency", _P, 0x05, 1, False, 0x00980918),
    ControlEntry("sharpness", _P, 0x08, 2, False, 0x0098091B, ("vpa", 4)),
    ControlEntry("backlight_compensation", _P, 0x01, 2, False, 0x0098091C, ("vpa", 8)),
    # ── the calibration correction's storage (DEPZ firmware) ──
    ControlEntry("pan_absolute", _C, 0x0D, 4, True, 0x009A0908, ("cc", 0),
                 half=0, storage="pan", windows_scaled=True),
    ControlEntry("tilt_absolute", _C, 0x0D, 4, True, 0x009A0909, ("cc", 1),
                 half=4, storage="tilt", windows_scaled=True),
    # Focus is writable only with focus_auto off.
    ControlEntry("focus_absolute", _C, 0x06, 2, False, 0x009A090A, ("cc", 6),
                 storage="focus"),
    ControlEntry("focus_auto", _C, 0x08, 1, False, 0x009A090C),
    ControlEntry("zoom_absolute", _C, 0x0B, 2, False, 0x009A090D, ("cc", 3),
                 storage="zoom"),
)

BY_NAME: dict[str, ControlEntry] = {c.name: c for c in CONTROLS}


def v4l2_ids() -> dict[str, int]:
    """Linux: canonical name → V4L2 control id."""
    return {c.name: c.v4l2_id for c in CONTROLS}


def uvc_requests() -> dict[str, tuple[int, int, int, int, bool]]:
    """macOS: canonical name → (interface, unit, selector, size, signed),
    for every control that is a UVC request of its own (not pan / tilt)."""
    return {c.name: (*c.entity, c.selector, c.size, c.signed)
            for c in CONTROLS if c.half is None}


def pan_tilt_halves() -> dict[str, int]:
    """macOS: pan / tilt → byte offset of its half of the shared control."""
    return {c.name: c.half for c in CONTROLS if c.half is not None}


def dshow_settings() -> dict[str, tuple[str, int]]:
    """Windows: camera setting → (interface, property)."""
    return {c.name: c.dshow for c in CONTROLS if c.dshow and c.storage is None}


def dshow_storage() -> dict[str, int]:
    """Windows: storage control → IAMCameraControl property."""
    return {c.name: c.dshow[1] for c in CONTROLS if c.dshow and c.storage}


def storage_controls() -> dict[str, str]:
    """Correction term → control name, in the order they are written
    (the check, zoom, last)."""
    return {c.storage: c.name for c in CONTROLS if c.storage}


def is_storage_control(name: str) -> bool:
    """``name`` is one of the storage controls (its row has ``storage``)."""
    entry = BY_NAME.get(name)
    return entry is not None and entry.storage is not None


def refuse_storage_write(name: str) -> None:
    """A write to a storage control on a public control path: refused
    (``invalid_argument``, ``details["reason"] == "storage_control"``); any
    other name passes."""
    if is_storage_control(name):
        raise DepzError(
            ErrorCode.INVALID_ARGUMENT,
            f"{name} holds the stored calibration correction; it is read-only here "
            "(the correction API writes it)",
            {"name": name, "reason": "storage_control"})
