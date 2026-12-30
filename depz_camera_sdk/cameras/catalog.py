# SPDX-License-Identifier: Apache-2.0
"""The DEPZ product catalog's camera models (the reference's ``depz_camera_metadata_codec.codec``
``CameraModel`` and its three lookups) over ``depz_camera_model_of_serial`` /
``_of_pid`` / ``_of_sku``: the catalog is the native library's (generated from
``contracts/camera_models.json``)."""
from __future__ import annotations

from dataclasses import dataclass
from typing import Any, Optional

from .. import _native

__all__ = ["CameraModel", "camera_model_of_serial", "camera_model_of_pid", "camera_model_of_sku"]


@dataclass(frozen=True)
class CameraModel:
    """One camera model of the DEPZ product catalog (a catalog variant): what a valid serial names.

    id               the catalog's variant id ("v_BC6C"; the site's `variant_id`)
    sku              the sku of today; former_skus the ones it had before (read-only aliases)
    serial_prefix    a serial is this prefix + exactly 8 of A-Z 0-9
    camera_family    "varius", "minima", "clarity", "odin", "odin_mini" (CAMERA_FAMILIES)
    firmware_image   what the flasher writes: the family's image (a Varius V gets "varius")
    usb_pid          the model's own USB product id, 4 lower-case hex digits, frozen for ever
    eye_rotations_deg (left eye, right eye): the turn of each eye (+ = counter-clockwise: 0, 90,
                     -90) that makes the pair horizontal - not (0, 0) for a Varius V
    eyes_swapped     True when the left eye arrives in the right half of the frame and the right eye
                     in the left half (the Ultra Short Varius V); the SDK takes each eye from its
                     half, then turns it. Both are the layout of sensors that send the picture as
                     they are mounted; a firmware can turn one of them: eye_layout(model, firmware)
    mono             True for a camera with one eye (an Odin)
    lens_class       the lens option (LENS_CLASSES)
    baseline_m       the catalog's nominal baseline in metres (None: mono, or none in the catalog)
    name             the catalog's Full Model Name ("Stereo Camera Varius Regular Baseline Regular
                     Lenses Enclosed v2.1"): what a program calls the camera
    short_name       the name without its kind words and version ("Varius Regular Baseline Regular
                     Lenses Enclosed"): where the place is small, the name on hover"""
    id: str
    sku: str
    former_skus: tuple
    serial_prefix: str
    camera_family: str
    firmware_image: str
    usb_pid: str
    eye_rotations_deg: tuple
    eyes_swapped: bool
    mono: bool
    lens_class: str
    baseline_m: float | None
    name: str
    short_name: str

    def to_dict(self):
        return {"id": self.id, "sku": self.sku, "former_skus": list(self.former_skus),
                "serial_prefix": self.serial_prefix, "camera_family": self.camera_family,
                "firmware_image": self.firmware_image, "usb_pid": self.usb_pid,
                "eye_rotations_deg": list(self.eye_rotations_deg), "eyes_swapped": self.eyes_swapped,
                "mono": self.mono,
                "lens_class": self.lens_class, "baseline_m": self.baseline_m,
                "name": self.name, "short_name": self.short_name}


def _model(d: "Optional[dict[str, Any]]") -> "Optional[CameraModel]":
    if d is None:
        return None
    return CameraModel(**{**d, "former_skus": tuple(d["former_skus"]),
                          "eye_rotations_deg": tuple(d["eye_rotations_deg"])})


def camera_model_of_serial(serial) -> "Optional[CameraModel]":
    """The CameraModel a valid serial names ("VRX6L1PSJ4" -> prefix "VR", family "varius";
    "GVX6L1PSJ4" -> family "varius", eye_rotations_deg (-90, 90)); None for a
    serial that is not valid (the bare serial, not the serial word "VRX6L1PSJ4-1-4-9")."""
    if not isinstance(serial, str):
        return None
    return _model(_native.camera_model_of_serial(serial))


def camera_model_of_pid(pid) -> "Optional[CameraModel]":
    """The CameraModel whose USB product id is `pid` (4 hexadecimal digits as text, or a
    number), else None."""
    if isinstance(pid, int) and not isinstance(pid, bool):
        pid = f"{pid:04x}"
    if not isinstance(pid, str):
        return None
    return _model(_native.camera_model_of_pid(pid.lower()))


def camera_model_of_sku(sku) -> "Optional[CameraModel]":
    """The CameraModel of a catalog sku - of today or a former one - else None."""
    if not isinstance(sku, str):
        return None
    return _model(_native.camera_model_of_sku(sku))
