# SPDX-License-Identifier: Apache-2.0
"""Facts about this computer that the base needs: :func:`system_info` ->
:class:`SystemInfo` (the single-board computer it is, the operating system,
the attached DEPZ cameras). Facts only, read when asked, never raises.

Which board a host is, and the recalibration load profile it runs, are
``contracts/boards.json`` (its generated copy ``_boards.py``). What a computer
can run - GPU, CUDA, NPU, the engines' runtimes - is the inference package's
(``depz_camera_sdk_inference.host_info``).
"""
from __future__ import annotations

import os
import platform
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Optional

from . import _boards

__all__ = ["SystemInfo", "AttachedCamera", "system_info"]

# The files the board is recognised by (a test points them elsewhere).
DT_MODEL = "/proc/device-tree/model"
DT_COMPATIBLE = "/proc/device-tree/compatible"


@dataclass(frozen=True, slots=True)
class AttachedCamera:
    """A DEPZ camera the system lists (:func:`system_info` with ``list_cameras=True``), found
    without opening it: whether the SDK can use it is :func:`scan_cameras`'s answer."""

    name: str
    """Its name as its USB descriptor gives it (``"DEPZ Minima"``); ``""`` when it names none."""
    serial: str
    """Its serial as its USB descriptor gives it; ``""`` when it shows none."""
    device: str
    """The system's name of its capture device, for people (Linux: ``/dev/videoN``; Windows:
    the DirectShow name; macOS: the AVFoundation index)."""
    accessible: Optional[bool]
    """Linux: this user may open the device (read and write); None where the system does not
    tell without opening it. True for a camera the program added (:attr:`app_provided`)."""
    app_provided: bool = False
    """The program handed the SDK this camera's descriptor (:func:`add_usb_device`); it is
    listed after the system's cameras and read through usbfs, read only."""


@dataclass(frozen=True, slots=True)
class SystemInfo:
    """Facts about this computer (:func:`system_info`), read at the time of the call."""

    os: str
    """``"linux"``, ``"windows"``, ``"macos"`` or Python's ``sys.platform`` for another."""
    os_release: str
    """The kernel's / system's release as Python's ``platform.release()`` gives it."""
    machine: str
    """The processor architecture (``platform.machine()``: ``"x86_64"``, ``"aarch64"``,
    ``"AMD64"``, ``"arm64"``)."""
    board: Optional[str]
    """The single-board computer of ``contracts/boards.json`` this is (``"rpi4"``: a
    Raspberry Pi 4 / 400 / Compute Module 4; ``"rk3588"``; ``"jetson"``), found in the device
    tree, or None."""
    recalibration_profile: str
    """The recalibration load profile this computer runs by default (the board's
    ``recalibration_profile``: ``"light"`` on a Raspberry Pi 4; ``"normal"`` elsewhere)."""
    cameras: "Optional[tuple[AttachedCamera, ...]]" = None
    """The DEPZ cameras the system lists, in its order, then those the program added
    (:func:`add_usb_device`) in the order they were added (nothing is opened); None when not
    asked (``system_info(list_cameras=False)``, the default) or when the list cannot be read."""


def read_device_tree(path: str) -> str:
    """A device-tree text (``/proc/device-tree/model`` / ``compatible``); ``""`` off Linux or
    when it cannot be read (Android included: the same kernel)."""
    if sys.platform not in ("linux", "android"):
        return ""
    try:
        return Path(path).read_bytes().decode("utf-8", "replace")
    except OSError:
        return ""


# Android's system properties that name the processor (a Rockchip image: ro.board.platform
# "rk3588"); an app may read them where it may not read the device tree (SELinux).
ANDROID_SOC_PROPERTIES = ("ro.board.platform", "ro.soc.model", "ro.hardware")


def android_rockchip_compatible(getprop=None) -> str:
    """On Android, a device-tree ``compatible`` text for a Rockchip processor the system
    properties name (``ANDROID_SOC_PROPERTIES``: ``ro.board.platform`` = ``rk3588`` gives
    ``"rockchip,rk3588"``), the device tree's own words, for when an app cannot read the device
    tree; ``""`` elsewhere or when no property names a Rockchip processor (``rk...``, ``rv...``).
    ``getprop``: name -> value (tests); None: the system's ``getprop``. The native SDK reads the
    same properties (rknn_android.hpp)."""
    if getprop is None:
        if sys.platform != "android":
            return ""
        import subprocess

        def getprop(name: str) -> str:
            try:
                return subprocess.run(["/system/bin/getprop", name], capture_output=True, text=True,
                                      timeout=5).stdout
            except (OSError, subprocess.SubprocessError):
                return ""
    for name in ANDROID_SOC_PROPERTIES:
        value = (getprop(name) or "").strip().lower()
        if value.startswith(("rk", "rv")) and value.replace("_", "").isalnum():
            return f"rockchip,{value}"
    return ""


def board_entry(model: Optional[str] = None,
                compatible: Optional[str] = None) -> Optional[dict]:
    """The ``contracts/boards.json`` entry of this single-board computer, or None: the first
    entry whose ``match`` hits - ``files`` (one exists), ``model`` (text in
    ``/proc/device-tree/model``), ``compatible`` (text in ``/proc/device-tree/compatible``).
    The rule of the installer and the viewer (hardware_detect.detect_board). ``model`` /
    ``compatible`` - the device-tree texts; read from the board when None.

    Given texts describe a board by its texts alone: the ``files`` are this computer's, so they
    are looked at only when both texts are read from it (on a Jetson, whose
    /etc/nv_tegra_release matches first, the texts of a Raspberry Pi 4 are still a Pi 4)."""
    this_host = model is None and compatible is None
    if model is None:
        model = read_device_tree(DT_MODEL)
    if compatible is None:
        compatible = read_device_tree(DT_COMPATIBLE)
    model_text = model.replace("\0", " ").lower()
    compat_text = compatible.lower()
    on_linux = sys.platform in ("linux", "android")
    for board in _boards.BOARDS["boards"]:
        m = board.get("match", {})
        if ((this_host and on_linux and any(Path(f).exists() for f in m.get("files", ())))
                or any(t in model_text for t in m.get("model", ()))
                or any(t in compat_text for t in m.get("compatible", ()))):
            return board
    return None


def board_recalibration_profile(model: Optional[str] = None,
                                compatible: Optional[str] = None) -> str:
    """The recalibration load profile this board runs (its ``recalibration_profile``:
    ``"light"`` on a Raspberry Pi 4), else ``"normal"`` - also on an ARM host no entry
    names."""
    board = board_entry(model, compatible)
    return (board or {}).get("recalibration_profile", "normal")


def _safe(fn, default):
    try:
        return fn()
    except Exception:
        return default


def _attached_cameras() -> "tuple[AttachedCamera, ...]":
    from .cameras.app_devices import listed_devices
    from .platform import current_backend
    backend = current_backend()
    out = []
    for d, own in listed_devices(backend.list_cameras()):
        if own is not None:
            out.append(AttachedCamera(name=d.name or "", serial=d.serial or "", device=d.os_id,
                                      accessible=True, app_provided=True))
            continue
        accessible = None
        if sys.platform in ("linux", "android") and d.os_id.startswith("/dev/"):
            accessible = os.access(d.os_id, os.R_OK | os.W_OK)
        out.append(AttachedCamera(name=d.name or "", serial=d.serial or "",
                                  device=backend.os_id_label(d.os_id), accessible=accessible))
    return tuple(out)


def _os_name() -> str:
    if sys.platform.startswith("linux"):
        return "linux"
    return {"win32": "windows", "darwin": "macos"}.get(sys.platform, sys.platform)


def system_info(*, list_cameras: bool = False) -> SystemInfo:
    """The facts about this computer (:class:`SystemInfo`), read now; never raises (a fact
    that cannot be read is None / ""). ``list_cameras``: also list the attached DEPZ cameras
    (:attr:`SystemInfo.cameras`; none is opened)."""
    board = _safe(board_entry, None)
    return SystemInfo(
        os=_os_name(),
        os_release=_safe(platform.release, ""),
        machine=_safe(platform.machine, ""),
        board=board["id"] if board else None,
        recalibration_profile=(board or {}).get("recalibration_profile", "normal"),
        cameras=_safe(_attached_cameras, None) if list_cameras else None,
    )
