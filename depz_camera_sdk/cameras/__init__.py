# SPDX-License-Identifier: Apache-2.0
"""Camera discovery (the reference's ``depz_camera_sdk.cameras``) over
``depz_scan_cameras`` / ``depz_find_camera`` / ``depz_camera_*``.

:func:`scan_cameras` gives every attached camera with what it can be used for
(:class:`CameraStatus`); :func:`find_camera` one camera by its serial, or the first
usable one, and raises the reason (a :class:`DepzError`) otherwise. A usable camera is
a :class:`CameraInfo`: identity, capture modes and calibration. What the C ABI does not
tell yet raises ``not_implemented`` (``contracts/sdk/client_coverage.json``).
"""
from __future__ import annotations

import logging
import weakref
from dataclasses import dataclass, field
from enum import Enum
from typing import TYPE_CHECKING, Optional

from .. import _context, _native
from .._native_errors import _BY_NUMBER
from ..calibration import Calibration
from ..errors import DepzError, ErrorCode
from ._modes import CaptureMode, ModeGeometry
from .app_devices import (CameraEvent, CameraEventKind, add_usb_device, remove_usb_device,
                          wait_camera_event)
from .catalog import CameraModel, camera_model_of_serial

if TYPE_CHECKING:
    from .._controls import Control
    from ..pipeline import Correction

__all__ = ["scan_cameras", "find_camera", "camera_calibration", "stored_correction", "clear_correction", "CameraStatus", "CameraState", "CameraInfo",
           "CalibrationSource", "camera_on_usb_port", "camera_family_controls", "camera_family_modes",
           "CameraModel", "camera_model_of_serial",
           "add_usb_device", "remove_usb_device", "wait_camera_event", "CameraEvent", "CameraEventKind"]

_LOGGER = logging.getLogger("depz_camera_sdk.cameras.camera_info")


class CalibrationSource(str, Enum):
    """Where a camera's calibration was read from (:attr:`CameraInfo.calibration_source`;
    a ``str``, so it compares with its value)."""

    NAME = "name"
    """The word in the camera's USB name (a packed calibration, schemes 5 and 8)."""
    FLASH = "flash"
    """The camera's flash record (CBOR, schemes 51, 81, 30, ...)."""
    WEB = "web"
    """The web copy, by serial and calibration number (the flash could not be read here)."""
    FRAMES = "frames"
    """The camera's first pictures (a Varius from firmware 8 on, a Varius V from 7 on, a Clarity from 2 on, a Minima from 5 on)."""
    CACHE = "cache"
    """This computer's copy of a calibration :attr:`FRAMES` or :attr:`WEB` gave before
    (:attr:`Settings.calibration_cache`)."""


class CameraState(str, Enum):
    """What a program can do with an attached DEPZ camera
    (:attr:`CameraStatus.state`; a ``str``, so it compares with its value)."""

    USABLE = "usable"
    """The SDK opens it (:attr:`CameraStatus.camera` is set)."""
    NEEDS_UPDATE = "needs_update"
    """Old firmware (``legacy_camera``: the legacy-v1 one, or a number below
    the first its model is run with): usable once its firmware is updated."""
    UNUSABLE = "unusable"
    """Not usable, and no update helps (:attr:`CameraStatus.code` says why)."""
    BUSY = "busy"
    """Another program is writing the camera now (its firmware, name,
    calibration or a correction: it holds the camera's write lock,
    ``depz_camera_metadata_codec._camlock``); nothing of it was read. Not broken, and not to be
    updated: look again when the write is over (:attr:`CameraStatus.code`
    ``camera_busy``)."""


# depz_calibration_source -> CalibrationSource (0: none)
_SOURCES = {1: CalibrationSource.NAME, 2: CalibrationSource.FLASH, 3: CalibrationSource.WEB,
            4: CalibrationSource.FRAMES, 5: CalibrationSource.CACHE}


def _capture_mode(d: dict) -> CaptureMode:
    geometry = None
    if "kind" in d:
        geometry = ModeGeometry(scale_x=d["scale_x"], scale_y=d["scale_y"], crop_x=d["crop_x"],
                                crop_y=d["crop_y"], eye=d["eye"])
    fps = float(d["fps"])
    # a whole rate is the spec's int (CaptureMode(640, 480, 30, ...)), a fractional one a float
    mode = CaptureMode(width=d["width"], height=d["height"], fps=int(fps) if fps.is_integer() else fps,
                       fourcc=d["fourcc"],
                       stereo=d["stereo"], is_default=d["is_default"], geometry=geometry)
    if mode.slug != d["slug"]:
        # the slug is computed in both places (contracts/sdk/porting.md, vendored modules)
        raise DepzError(ErrorCode.INTERNAL, "the library's mode slug is not the SDK's",
                        {"native": d["slug"], "python": mode.slug})
    return mode


# The library's resolved camera of each base calibration find_camera / scan_cameras made,
# by the calibration object (weakly: an entry goes with its calibration; the camera holds
# nothing of it). CameraInfo is the reference's frozen, slotted record of its own fields
# alone, so the camera is not one of them: a CameraInfo whose base_calibration is such an
# object is that camera's, any other (built by hand, from a recording's record, or given
# another calibration) is opened by its serial with its own calibration (CameraSource).
_RESOLVED: "weakref.WeakKeyDictionary[Calibration, _native.Camera]" = weakref.WeakKeyDictionary()


def _resolved_camera(info: "CameraInfo") -> "Optional[_native.Camera]":
    """The library's camera ``info`` was resolved as, or ``None`` (see :data:`_RESOLVED`)."""
    try:
        cam = _RESOLVED.get(info.base_calibration)
    except TypeError:           # not a calibration object that can be weakly referenced
        return None
    if cam is None or cam.info()["serial"] != info.serial:
        return None
    return cam


@dataclass(frozen=True, slots=True)
class CameraInfo:
    """One attached DEPZ camera, fully resolved: who it is, what it can
    capture, its controls and its calibration.

    The single source of truth for a camera's identity, capability and
    calibration during a session. Made by :func:`find_camera` /
    :func:`scan_cameras` (or, for the camera record a recording carries,
    by :meth:`from_dict`); never mutate."""

    serial: str
    """Camera serial number."""
    camera_family: str
    """The camera family (``"varius"``, ``"minima"``, ``"clarity"``,
    ``"odin"``, ``"odin_mini"``) of the camera model its serial names.
    (Not written into recordings: they name the camera by its serial
    alone.)"""
    name: str
    """The camera's name as people see it (e.g. ``"DEPZ Varius"``; a
    Varius V names itself so too)."""
    base_calibration: Calibration
    """Built ``Calibration`` instance (rectification computed), decoded
    once from what the camera's name, its flash record or the web holds —
    frozen for the lifetime of this info object. A live
    :class:`CameraSource` hands this same instance out as both
    ``base_calibration`` and ``active_calibration``. ``None`` for a camera
    opened by its USB port (:func:`camera_on_usb_port`)."""
    _os_id: str = field(default="", repr=False)
    _usb_port: Optional[str] = field(default=None, repr=False, compare=False)
    _base_record: Optional[dict] = field(default=None, repr=False, compare=False)
    # the model the program named for a camera opened by its USB port (camera_on_usb_port): it
    # has no serial to name one; its sources find it again by _usb_port
    _camera_model: Optional[CameraModel] = field(default=None, repr=False, compare=False)
    # the firmware number such a camera's name carries, if any (depz_camera_info_t)
    _port_firmware: Optional[int] = field(default=None, repr=False, compare=False)

    @classmethod
    def _of(cls, cam: "_native.Camera") -> "CameraInfo":
        i = cam.info()
        source = _SOURCES.get(i["calibration_source"])
        # what the reference's _base_record gives the properties (the rest of it stays in the
        # library: the correction store's)
        record = {"firmware": i["firmware"], "number": i["calibration_number"],
                  "format": i["calibration_scheme"], "crc": i["calibration_crc"],
                  "source": source.value if source is not None else None}
        base = Calibration._of_native(cam.calibration())
        _RESOLVED[base] = cam
        return cls(serial=i["serial"], camera_family=i["camera_family"], name=i["name"],
                   base_calibration=base, _base_record=record)

    @property
    def modes(self) -> "tuple[CaptureMode, ...]":
        """The capture modes this camera offers (each eye the sensor's
        whole picture at one scale; exactly one ``is_default``): its
        family's, and those its firmware adds. Pass one
        to :class:`CameraSource`; :meth:`mode` finds one by its slug."""
        cam = _resolved_camera(self)
        if cam is None:            # built by hand or from a recording's record
            from .camera_spec import spec_by_camera_family
            spec = spec_by_camera_family(self.camera_family)
            return spec.modes if spec is not None else ()
        return tuple(_capture_mode(d) for d in cam.modes())

    def mode(self, slug: str) -> CaptureMode:
        """The offered capture mode of this slug (``CaptureMode.slug``,
        e.g. ``"640x360@30/MJPG/stereo"``). Raises :class:`DepzError`
        ``mode_not_offered`` for a mode the firmware advertises that the
        SDK does not offer (a crop, an uneven squeeze) and ``not_found``
        for a slug this camera has no mode of."""
        for m in self.modes:
            if m.slug == slug:
                return m
        from .camera_spec import spec_by_camera_family
        spec = spec_by_camera_family(self.camera_family)
        if spec is not None:
            return spec.get_mode(slug)
        raise DepzError(ErrorCode.NOT_FOUND,
                        f"no mode {slug!r} in spec {self.camera_family!r}; "
                        f"available slugs: {[m.slug for m in self.modes]}",
                        {"mode": str(slug), "camera_family": self.camera_family})

    @property
    def camera_model(self) -> Optional[CameraModel]:
        """The catalog's camera model the serial names (variant, sku, lens
        class, mono, eye rotation, nominal baseline); of a camera opened by
        its USB port (:func:`camera_on_usb_port`), the model the program
        named; ``None`` for a serial that names none (a record of a
        recording made by an unknown unit)."""
        if self._camera_model is not None:
            return self._camera_model
        return camera_model_of_serial(self.serial)

    @property
    def controls(self) -> tuple[Control, ...]:
        """The camera's controls on this system (exposure, gain, ...: name,
        type, range or members, default; ``value`` is ``None`` here — an
        open source reads them, :meth:`Pipeline.list_camera_controls`).
        Windows reports some in other units than Linux and macOS
        (``exposure`` in log2 seconds) and lacks ``power_line_frequency``.
        The same as :func:`camera_family_controls` of its family."""
        from .camera_spec import camera_family_controls
        return camera_family_controls(self.camera_family)

    # The stored calibration's facts (depz_camera_info_t), as the reference reads its
    # _base_record: None for a camera record that came from a recording or was built by hand.
    @property
    def calibration_number(self) -> Optional[int]:
        """The number of the camera's calibration (1 for the factory one,
        then counting up with each new calibration written to it);
        ``None`` for a camera record that came from a recording."""
        number = (self._base_record or {}).get("number")
        return int(number) if number is not None else None

    @property
    def firmware(self) -> Optional[int]:
        """The firmware's number the camera's name carries (``F`` of
        ``<serial>-<F>-<N>-<V>``); ``None`` for a camera record that came
        from a recording, and for a camera opened by its USB port
        (:func:`camera_on_usb_port`) whose name carries none."""
        value = (self._base_record or {}).get("firmware", self._port_firmware)
        return int(value) if value is not None else None

    @property
    def calibration_scheme(self) -> Optional[int]:
        """The scheme (format) of the stored calibration (``V``: 5, 8, 51,
        81, ...); ``None`` for a camera record that came from a recording."""
        value = (self._base_record or {}).get("format")
        return int(value) if value is not None else None

    @property
    def calibration_crc(self) -> Optional[str]:
        """The camera's crc of its calibration (4 hexadecimal digits);
        ``None`` when nothing gave it, and for a camera record that came
        from a recording."""
        value = (self._base_record or {}).get("crc")
        return str(value) if value is not None else None

    @property
    def calibration_source(self) -> Optional[CalibrationSource]:
        """Where the calibration was read from (:class:`CalibrationSource`:
        the camera's name, its flash, the web); ``None`` for a camera
        record that came from a recording."""
        source = (self._base_record or {}).get("source")
        return CalibrationSource(source) if source else None

    @classmethod
    def from_dict(cls, payload: dict, *, os_id: str) -> "Optional[CameraInfo]":
        """Build from the camera record a recording carries (the shape
        :meth:`to_dict` writes) + an OS-side identifier.

        Returns ``None`` if any required piece is missing or unrecognized:
        no ``serial``, a serial that names no model (not a valid
        DEPZ serial), the model not in the device registry, or a
        calibration block that can't deserialize."""
        from .camera_spec import spec_by_camera_family
        serial = payload.get("serial")
        if not serial:
            return None
        cm = camera_model_of_serial(str(serial))
        spec = spec_by_camera_family(cm.camera_family) if cm else None
        if spec is None:
            _LOGGER.warning(
                "camera serial=%s names no model this SDK knows (not a "
                "valid DEPZ serial?) — ignoring this camera record.", serial)
            return None
        cal_block = payload.get("base_calibration")
        if not isinstance(cal_block, dict):
            _LOGGER.error("no base_calibration block for serial=%s", serial)
            return None
        try:
            cal = Calibration._from_dict(cal_block)
        except (DepzError, ValueError, KeyError, TypeError):
            _LOGGER.exception("calibration deserialize failed for serial=%s", serial)
            return None
        return cls(serial=str(serial), camera_family=spec.camera_family,
                   name=str(payload.get("name") or ""), base_calibration=cal, _os_id=os_id)

    def to_dict(self) -> dict:
        """The camera record a recording carries (its ``camera.json``,
        contracts/recording/FORMAT.md, without the recalibration's
        ``stored_correction``): the serial, the name, the firmware, the
        calibration's number, scheme, crc and source, and the decoded
        calibration. No model: the serial names it. Round-trips through
        :meth:`from_dict` (which keeps the identity and the calibration)."""
        source = self.calibration_source
        return {
            "serial": self.serial,
            "name": self.name,
            "firmware": self.firmware,
            "calibration_number": self.calibration_number,
            "calibration_scheme": self.calibration_scheme,
            "calibration_crc": self.calibration_crc,
            "calibration_source": source.value if source is not None else None,
            "base_calibration": self.base_calibration._to_dict(),
        }


@dataclass(frozen=True)
class CameraStatus:
    """One attached DEPZ camera and what it can be used for
    (:func:`scan_cameras`)."""

    serial: str
    """The camera's serial; ``""`` for a unit that shows none."""
    name: str
    """The camera's name as people see it (``"DEPZ Varius"``; an old
    camera's ``"DEPZ Varius v2.1"``); ``""`` when it names none."""
    state: CameraState
    """:class:`CameraState`: usable, needs an update, or unusable."""
    code: Optional[ErrorCode] = None
    """The error code of the reason it is not usable (``contracts/errors.json``:
    ``legacy_camera``, ``unrecognised_camera``, ``invalid_serial``,
    ``no_calibration``, ``unsupported_scheme``, ``unknown_camera_family``, ...);
    ``None`` for a usable camera."""
    message: Optional[str] = None
    """The reason, a short English line for the log (classify by :attr:`code`)."""
    camera: Optional[CameraInfo] = field(default=None, repr=False)
    """The resolved camera, for a usable one; ``None`` otherwise."""


def scan_cameras(web: bool = True) -> "list[CameraStatus]":
    """Every attached DEPZ camera with what it can be used for, in the
    order the system lists them, then the cameras the program added
    (:func:`add_usb_device`) in the order they were added: usable ones carry their resolved
    :class:`CameraInfo` (:attr:`CameraStatus.camera`), the others the
    error code and text of the reason (an old camera:
    :attr:`CameraState.NEEDS_UPDATE`). Reads every camera (its name, flash
    record, and the web when ``web`` is not ``False``/``None``): call it
    when the list is needed. It waits for the web at most
    :attr:`Settings.calibration_web_timeout_s`, for all cameras together. Never raises for one
    camera that cannot be used."""
    out = []
    for st, cam in _native.scan_cameras(_context.context(), web is True):
        code = None if st["code"] == 0 else _BY_NUMBER.get(st["code"], ErrorCode.INTERNAL)
        out.append(CameraStatus(serial=st["serial"], name=st["name"], state=CameraState(st["state"]),
                                code=code, message=st["message"],
                                camera=CameraInfo._of(cam) if cam is not None else None))
    return out


def find_camera(serial: Optional[str] = None, web: bool = True, *, usb_fd: Optional[int] = None) -> CameraInfo:
    """The attached camera with this serial (letter case ignored), freshly
    resolved — after a replug too: a camera is found by its serial, never
    by where the system put it. Without a serial: the first usable camera.

    Raises the reason when the camera is attached but cannot be used (a
    :class:`DepzError`: ``legacy_camera``, ``unrecognised_camera``,
    ``invalid_serial``, ``no_calibration``, ``io_error`` with
    ``details["reason"]`` ``"flash_read_failed"`` (and ``os_error``) when
    its flash could not be read and no other source gave the calibration,
    ...; without a serial an old camera's reason first), and
    ``camera_not_found`` when no such camera is attached. Where the system
    lists a camera late or refuses its flash for a moment (the backend's
    ``find_settle_s``; Windows: 5 s, as for up to 3 s after another
    process closed it DirectShow lists none and its flash cannot be read;
    macOS: 5 s, IOUSBHost refusing the camera's USB device), a camera that is not found or whose
    flash could not be read is looked for again for that long, the pauses
    0.25, 0.5, 1, 1.25, 2 s; otherwise one look. A caller that rides
    out a replug calls it again. It waits for the website at most
    :attr:`Settings.calibration_web_timeout_s` in all, however often it
    looks.

    ``usb_fd``: the camera behind a usbfs descriptor the program opened
    (``/dev/bus/usb/BBB/DDD``; on Android the descriptor of a
    ``UsbDeviceConnection``), instead of a listed camera; Linux only
    (``unsupported_platform`` elsewhere), without ``serial``. The SDK takes a
    duplicate of it (``F_DUPFD_CLOEXEC``; the program may close its own at
    once) and keeps it for as long as the camera and its sources live; the
    camera streams through usbfs (the backend of
    :attr:`Settings.linux_backend` ``"usbfs"``), read only: nothing is
    written into it, no stored correction is read or written. Its name and
    serial number are read from the device and classified as every
    camera's (``legacy_camera``, ``invalid_serial``, ``unrecognised_camera``:
    also a USB device that is not a DEPZ camera). ``invalid_argument`` for a
    descriptor that is not an open usbfs node of a UVC camera;
    ``camera_permission_denied`` when it gives no access;
    ``camera_not_found`` when the device is gone."""
    if usb_fd is not None:
        import sys
        if sys.platform not in ("linux", "android"):  # the reference's refusal, before the arguments
            raise DepzError(ErrorCode.UNSUPPORTED_PLATFORM,
                            f"a camera from a usbfs descriptor is Linux's (and Android's), not {sys.platform}'s",
                            {"platform": sys.platform})
        if isinstance(usb_fd, bool) or not isinstance(usb_fd, int) or usb_fd < 0:
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                            f"usb_fd must be an open file descriptor (an int >= 0), got {usb_fd!r}",
                            {"usb_fd": repr(usb_fd)})
        if serial is not None:
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                            "find_camera takes a serial or a usb_fd, not both", {"usb_fd": usb_fd})
        return CameraInfo._of(_native.camera_from_usb_fd(_context.context(), int(usb_fd), web is True))
    return CameraInfo._of(_native.find_camera(_context.context(),
                                              None if serial is None else str(serial).strip(), web is True))


def _found(serial: Optional[str]) -> "tuple[CameraInfo, _native.Camera]":
    """find_camera(serial) and the library's camera it was resolved as."""
    cam = _native.find_camera(_context.context(), None if serial is None else str(serial).strip(), True)
    return CameraInfo._of(cam), cam


def camera_calibration(serial: Optional[str] = None, corrected: bool = True) -> Calibration:
    """The calibration of the attached camera with this serial (letter case
    ignored; without a serial: the first usable camera), without starting a
    pipeline.

    ``corrected=True`` (the default: ``camera_calibration()`` is the first
    camera's base calibration with its stored correction applied): the
    calibration a pipeline started on the camera rectifies with before its
    first measurement - the base calibration with :func:`stored_correction`
    put in force (online recalibration's correction: four angles kept in the
    camera, with a copy on the web). A camera with no stored correction (see
    :func:`stored_correction` for what counts as none) is no error: the base
    calibration. Only reads: nothing is written into the camera or to the
    web.

    ``corrected=False``: the base calibration
    (:attr:`CameraInfo.base_calibration` of :func:`find_camera`).

    Raises what :func:`find_camera` raises (``camera_not_found``,
    ``camera_busy`` while another program writes the camera,
    ``no_calibration``, ``legacy_camera``, ``invalid_serial``, ...);
    ``invalid_argument`` for a ``corrected`` that is not a bool."""
    if not isinstance(corrected, bool):
        raise DepzError(ErrorCode.INVALID_ARGUMENT, f"corrected must be a bool, got {corrected!r}")
    info, cam = _found(serial)
    if not corrected:
        return info.base_calibration
    native = cam.corrected_calibration()
    return info.base_calibration if native is None else Calibration._of_native(native)


def stored_correction(serial: Optional[str] = None) -> "Optional[Correction]":
    """The correction of the calibration stored for the attached camera with
    this serial (without a serial: the first usable camera), without
    starting a pipeline: the :class:`Correction` (four angles, radians) that
    :func:`camera_calibration` and a started pipeline put in force, or
    ``None`` when there is none.

    Where it is read, as a pipeline reads it: the camera's storage controls
    (pan, tilt, focus, zoom: layout 2, bound to this base calibration by a
    check); the web copy only when they hold no valid correction for this
    base. ``None`` ("no correction") is: controls never written (the state
    after a flash), a stored zero correction (what :func:`clear_correction`
    and ``Recalibration.reset_correction`` store), controls that hold no valid
    correction for this base (unreadable, a check that fails, another
    calibration's, an unknown layout) with no web copy of one either, and a
    correction too large to be real (a pipeline does not restore it). Also
    ``None`` for a camera that has none: a mono camera, a lens model without
    recalibration, a camera read through usbfs, :attr:`Settings.correction_store`
    off. Only reads.

    Raises what :func:`find_camera` raises."""
    from ..pipeline import Correction
    _, cam = _found(serial)
    t = cam.stored_correction()
    if t is None:
        return None
    return Correction(pitch=t[0], roll=t[1], yaw=t[2], ty=t[3])


def clear_correction(serial: Optional[str] = None) -> None:
    """Erase the correction stored for the attached camera with this serial
    (without a serial: the first usable camera), without starting a pipeline:
    store "no correction", exactly as ``Recalibration.reset_correction``
    stores it - the zero correction written into the camera's storage
    controls (during a short stream of its own: the camera saves them when a
    stream closes) and its web copy (waited for a few seconds; a web failure
    does not fail the call, the next pipeline start makes it up). Afterwards
    :func:`stored_correction` is ``None`` and :func:`camera_calibration` the
    base calibration. A camera that holds no correction is cleared all the
    same (no error).

    Raises what :func:`find_camera` raises; ``camera_busy`` when another
    program streams the camera or holds its write lock; ``unavailable``
    where nothing can be stored (``details["reason"]``: ``"mono"``,
    ``"lens_model"``, ``"no_store"`` - a camera read through usbfs or
    :attr:`Settings.correction_store` off -, ``"no_place"``); ``io_error``
    when the camera did not take the write (``"camera_refused"``,
    ``"camera_write_failed"``)."""
    _, cam = _found(serial)
    cam.clear_correction()


def _model_named(camera_model) -> CameraModel:
    """The catalog's model a program named (a :class:`CameraModel` of the catalog, by its id:
    the model its serial prefix names must be the one of that id)."""
    if isinstance(camera_model, CameraModel):
        m = camera_model_of_serial(f"{camera_model.serial_prefix}00000000")
        if m is not None and m.id == camera_model.id:
            return m
        want = camera_model.id
    else:
        want = camera_model
    raise DepzError(ErrorCode.INVALID_ARGUMENT,
                    f"camera_model must be a CameraModel of the catalog (camera_model_of_serial), got {want!r}",
                    {"camera_model": str(want)})


def camera_on_usb_port(usb_port: str, camera_model: CameraModel) -> CameraInfo:
    """The camera on the USB port ``usb_port``, as a camera of the model
    ``camera_model`` (a :class:`CameraModel` of the catalog), whatever its
    firmware calls it: a camera that has no DEPZ serial yet (a unit on its factory
    firmware) or no calibration yet (a unit fresh from the flash), which
    :func:`find_camera` refuses. For the programs that make cameras (the production
    program): its frames only.

    The port as the system names the USB device (Linux: its sysfs name, ``"3-3.3"``;
    Windows: the first location path,
    ``"PCIROOT(0)#PCI(1400)#USBROOT(0)#USB(3)"``; macOS: the locationID ``"0x%08x"``).
    Any capture device on the port is found (Linux: a UVC capture node of the USB
    device; Windows: a DirectShow video input of it; macOS: an AVFoundation device
    whose uniqueID carries the locationID), whatever its firmware calls it; Linux's
    usbfs backend only finds a camera the SDK lists (a DEPZ camera, an old one). Nothing is read from or written
    into the camera; the model gives its capture modes, controls and the turn of its
    eyes (a Varius V's: with the firmware number its name carries, if any).

    The :class:`CameraInfo` has no serial (``""``) and no calibration
    (``base_calibration`` ``None``: a :class:`Pipeline` cannot run on it, a
    :class:`CameraSource` can); its :attr:`~CameraInfo.camera_model` is the one named.
    A :class:`CameraSource` of it finds its device again by the port at every open (the
    system may have renumbered it). ``invalid_argument`` for a port that is not a
    non-empty text or a model the catalog has not (details ``camera_model``: its id);
    ``camera_not_found`` (details
    ``usb_port``) when no capture device is on the port."""
    if not isinstance(usb_port, str) or not usb_port.strip():
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"usb_port must be a USB port's name (\"3-3.3\"), got {usb_port!r}",
                        {"usb_port": str(usb_port)})
    model = _model_named(camera_model)
    port = usb_port.strip()
    i = _native.camera_on_usb_port(_context.context(), port, model.id).info()
    return CameraInfo(serial="", camera_family=i["camera_family"], name=i["name"], base_calibration=None,
                      _os_id="", _usb_port=port, _camera_model=model, _port_firmware=i["firmware"])


def camera_family_modes(camera_family: str) -> "tuple[CaptureMode, ...]":
    """The capture modes the SDK offers for every camera of a family (width,
    height, fps, fourcc, the default one, mono or stereo), without a camera
    attached. A camera with a newer firmware may have more:
    :attr:`CameraInfo.modes`. ``()`` for an unknown family."""
    from .camera_spec import spec_by_camera_family
    spec = spec_by_camera_family(camera_family)
    return spec.modes if spec is not None else ()


# the reference's name, the same function (last: camera_spec builds its specs with _capture_mode)
from .camera_spec import camera_family_controls  # noqa: E402


# Every public class and function names this public path as its __module__ (_public_path).
from depz_camera_sdk._public_path import publish as _publish  # noqa: E402
_publish(__name__, globals(), __all__)
del _publish
