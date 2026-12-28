"""The SDK's settings: one record, :class:`Settings`, and the one place the
SDK reads its environment.

At import the SDK takes a copy of its ``DEPZ_*`` variables (and of the
platform folders' variables); the first :func:`current_settings` turns
that copy into a :class:`Settings` (:meth:`Settings.from_env`). Nothing in
the SDK reads ``os.environ`` after that: a program changes a setting with
:func:`configure`, never by changing the environment
(``tests/test_contracts.py`` checks it). ``contracts/settings.json`` is
this record for other implementations (``scripts/export_contracts.py``);
the C API's ``depz_config_t`` has the same fields. The engines' settings
are the inference package's (``depz_camera_sdk_inference.InferenceSettings``).
"""
from __future__ import annotations

import os
import threading
from dataclasses import dataclass, field, fields, replace
from typing import TYPE_CHECKING, Mapping, Optional
from .errors import DepzError, ErrorCode, _choice

if TYPE_CHECKING:
    from .pipeline.types import RecalibrationConfig, RecalibrationMode

__all__ = ["Settings", "configure", "current_settings"]

DEFAULT_CALIBRATION_WEB = "https://depz.ai"
CORRECTION_TERMS = ("pitch", "roll", "yaw", "ty")

# The platform's own variables the default folders follow (cache_dir.py,
# logging_setup.py), and DEPZ_LOG_DIR: the root of a program's session logs
# (logging_setup.py; a program's, not a setting of the SDK: the C interface
# has no log folder, a host owns its files). Copied at import with the
# DEPZ_* ones.
PLATFORM_VARIABLES = ("XDG_CACHE_HOME", "XDG_STATE_HOME", "XDG_DATA_HOME", "LOCALAPPDATA", "DEPZ_LOG_DIR")


def _setting(default, env: Optional[str], kind: str, meaning: str, *, c: bool = True):
    return field(default=default, metadata={"env": env, "kind": kind, "meaning": meaning, "c": c})


LINUX_BACKENDS = ("v4l2", "usbfs")
"""The values of :attr:`Settings.linux_backend`."""


def _switched_off(value: str) -> bool:
    """How the SDK's switches say "no": ``off``, ``none``, ``0`` (any case)."""
    return value.strip().lower() in ("off", "none", "0")


@dataclass(frozen=True)
class Settings:
    """Everything the SDK would otherwise take from its environment.

    The SDK starts with :meth:`from_env` of the environment it was imported
    in; :func:`configure` replaces the settings for the process (a pipeline
    built earlier keeps what it started with). Each field names its
    ``DEPZ_*`` variable (``contracts/settings.json``)."""

    cache_dir: Optional[str] = _setting(
        None, None, "path",
        "root folder of the models and the engines' caches; None: the platform's cache folder "
        "(~/.cache/depz, ~/Library/Caches/depz, %LOCALAPPDATA%\\depz\\Cache)")
    """Root of the models and the engines' caches (:func:`get_cache_dir`);
    ``None``: the platform's cache folder."""

    calibration_web: str = _setting(
        DEFAULT_CALIBRATION_WEB, "DEPZ_CALIBRATION_API", "url or off",
        "server of the calibration web API; \"\" (the variable off / none / 0 in any case, or "
        "empty): never ask the web")
    """Server of the calibration web API (base calibrations, the web copy
    of corrections); ``""``: never ask the web."""

    correction_store: bool = _setting(
        True, "DEPZ_CORRECTION_STORE", "switch",
        "read and write the calibration correction in the camera; the variable off / none / 0: "
        "neither (test rigs)")
    """Read and write the calibration correction in the camera."""

    recalibration: "Optional[RecalibrationMode]" = _setting(
        None, "DEPZ_RECALIBRATION", "mode",
        "the recalibration mode of a pipeline given no RecalibrationConfig: continuous, manual "
        "or off; None (the variable auto or unset): continuous for a live camera, off for a "
        "recording")
    """The mode of a pipeline given no :class:`RecalibrationConfig`;
    ``None``: continuous for a live camera, off for a recording."""

    recalibration_held_terms: frozenset = _setting(
        frozenset(), "DEPZ_RECALIBRATION_TERMS", "terms",
        "the correction terms (pitch, roll, yaw, ty) auto-recalibration of such a pipeline may "
        "not change. The variable names the complement, the terms it MAY change: a "
        "comma-separated subset (unknown names ignored); empty or off / none / 0: all held; "
        "unset: none held")
    """The correction terms (``pitch``, ``roll``, ``yaw``, ``ty``) a
    pipeline given no :class:`RecalibrationConfig` may not change (its
    ``auto_<term>`` fields)."""

    linux_backend: str = _setting(
        "v4l2", "DEPZ_LINUX_BACKEND", "v4l2 or usbfs",
        "how the SDK reaches cameras on Linux: v4l2 (the uvcvideo driver's video nodes) or usbfs "
        "(the USB device itself, /dev/bus/usb, with the SDK's own UVC code; read only: nothing is "
        "written into a camera, no stored correction). The variable in any letter case; empty: v4l2; "
        "another value: refused")
    """How the SDK reaches cameras on Linux: ``"v4l2"`` (the default: the
    ``uvcvideo`` driver's video nodes) or ``"usbfs"`` (the USB device itself,
    ``/dev/bus/usb/BBB/DDD``, with the SDK's own UVC code: for hosts without
    ``uvcvideo``, containers, kernels without the UVC metadata node; it takes the
    camera's interfaces from ``uvcvideo`` while it uses them, and writes nothing
    into a camera - no stored correction is read or written). Other systems
    ignore it."""

    camera_clock: Optional[bool] = _setting(
        None, "DEPZ_CAMERA_CLOCK", "on or off",
        "time the frames of a live camera by the camera's own clock: on or off (each frame by its "
        "arrival); None (the variable unset or empty): on where the SDK can read it, Linux and Windows "
        "(there by command). macOS gives none. The variable off / none / 0: off; anything else: on")
    """Time a live camera's frames by its own clock (``FrameTiming.time_source``
    ``"device_clock"``). ``False``: every frame by its arrival (``"arrival"``, with
    a larger ``timestamp_uncertainty_ns``). ``None``: on on Linux; on Windows,
    where the clock of a Varius, a Minima and a Clarity is read by command beside
    the stream while the camera delivers up to 40 frames a second (whatever the
    mode's rate), on by default for some camera families only (docs/guide.md). macOS gives a program no camera clock:
    always by arrival. A source keeps what was in force when it was made."""

    def __post_init__(self) -> None:
        from .pipeline.types import RecalibrationMode
        if self.recalibration is not None:
            object.__setattr__(self, "recalibration", _choice(RecalibrationMode, self.recalibration, "recalibration"))
        held = frozenset(self.recalibration_held_terms)
        unknown = held - set(CORRECTION_TERMS)
        if unknown:
            raise DepzError(ErrorCode.INVALID_ARGUMENT, f"Settings.recalibration_held_terms: unknown terms {sorted(unknown)} "
                             f"(the terms are {', '.join(CORRECTION_TERMS)})")
        object.__setattr__(self, "recalibration_held_terms", held)
        backend = self.linux_backend.strip().lower() if isinstance(self.linux_backend, str) else None
        if backend not in LINUX_BACKENDS:
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                            f"Settings.linux_backend must be one of {', '.join(LINUX_BACKENDS)}, "
                            f"got {self.linux_backend!r}")
        object.__setattr__(self, "linux_backend", backend)
        if not isinstance(self.correction_store, bool):
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "Settings.correction_store must be a bool")
        if self.camera_clock is not None and not isinstance(self.camera_clock, bool):
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "Settings.camera_clock must be a bool or None")
        if not isinstance(self.calibration_web, str):
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "Settings.calibration_web must be a string (\"\": never ask the web)")
        if self.cache_dir is not None:
            object.__setattr__(self, "cache_dir", os.fspath(self.cache_dir) or None)

    @classmethod
    def from_env(cls, environ: Optional[Mapping[str, str]] = None) -> "Settings":
        """The settings ``environ`` (default: this process's environment
        now) gives; a variable that is not set leaves its field's default.
        A mode ``DEPZ_RECALIBRATION`` does not name raises ``DepzError`` ``invalid_argument``."""
        from .pipeline.types import RecalibrationMode
        env = os.environ if environ is None else environ
        values: dict = {}
        if "DEPZ_CALIBRATION_API" in env:
            url = env["DEPZ_CALIBRATION_API"].strip()
            values["calibration_web"] = "" if not url or _switched_off(url) else url
        if "DEPZ_CORRECTION_STORE" in env:
            values["correction_store"] = not _switched_off(env["DEPZ_CORRECTION_STORE"])
        mode = env.get("DEPZ_RECALIBRATION", "").strip().lower()
        if mode and mode != "auto":
            try:
                values["recalibration"] = RecalibrationMode(mode)
            except ValueError:
                raise DepzError(ErrorCode.INVALID_ARGUMENT,
                    f"DEPZ_RECALIBRATION must name a mode (auto, "
                    f"{', '.join(m.value for m in RecalibrationMode)}), got {mode!r}") from None
        if "DEPZ_RECALIBRATION_TERMS" in env:
            raw = env["DEPZ_RECALIBRATION_TERMS"]
            allowed = (set() if not raw.strip() or _switched_off(raw)
                       else {t.strip().lower() for t in raw.split(",")})
            values["recalibration_held_terms"] = frozenset(
                t for t in CORRECTION_TERMS if t not in allowed)
        backend = env.get("DEPZ_LINUX_BACKEND", "").strip().lower()
        if backend:
            if backend not in LINUX_BACKENDS:
                raise DepzError(ErrorCode.INVALID_ARGUMENT,
                    f"DEPZ_LINUX_BACKEND must name a backend ({', '.join(LINUX_BACKENDS)}), "
                    f"got {backend!r}")
            values["linux_backend"] = backend
        clock = env.get("DEPZ_CAMERA_CLOCK", "")
        if clock.strip():
            values["camera_clock"] = not _switched_off(clock)
        return cls(**values)

    def recalibration_config(self, *, live: bool,
                             mode: "RecalibrationMode | str | None" = None) -> "RecalibrationConfig":
        """The :class:`RecalibrationConfig` a pipeline starts with when it is
        given none: ``mode`` (default: :attr:`recalibration`; neither:
        continuous for a ``live`` camera, off for a recording) with the
        terms that are not :attr:`recalibration_held_terms`."""
        from .pipeline.types import RecalibrationConfig, RecalibrationMode
        chosen = mode if mode is not None else self.recalibration
        if chosen is None:
            chosen = RecalibrationMode.CONTINUOUS if live else RecalibrationMode.OFF
        return RecalibrationConfig(mode=RecalibrationMode(chosen), **{
            f"auto_{t}": t not in self.recalibration_held_terms for t in CORRECTION_TERMS})


# ── the process's settings ─────────────────────────────────────────────

# What the environment held at import: the only read of it.
_ENVIRON_AT_IMPORT: dict[str, str] = {
    k: v for k, v in os.environ.items() if k.startswith("DEPZ_") or k in PLATFORM_VARIABLES}

_lock = threading.Lock()
_current: Optional[Settings] = None


def current_settings() -> Settings:
    """The settings in force: the last :func:`configure`'s, else
    :meth:`Settings.from_env` of the environment the SDK was imported in."""
    global _current
    with _lock:
        if _current is None:
            _current = Settings.from_env(_ENVIRON_AT_IMPORT)
        return _current


def configure(settings: Settings) -> None:
    """Replace the SDK's settings for this process. A relative
    :attr:`Settings.cache_dir` is made absolute now (a later ``chdir``
    does not move it). Child processes do not inherit them: give a child
    the record (it is picklable) and call ``configure`` there."""
    global _current
    if not isinstance(settings, Settings):
        raise DepzError(ErrorCode.INVALID_ARGUMENT, f"configure expects a Settings, got {type(settings).__name__}")
    if settings.cache_dir is not None:
        settings = replace(settings, cache_dir=os.path.abspath(
            os.path.expanduser(settings.cache_dir)))
    with _lock:
        _current = settings


def platform_environ() -> Mapping[str, str]:
    """The platform folders' variables as they were at import (for the
    default cache and log folders)."""
    return {k: v for k, v in _ENVIRON_AT_IMPORT.items() if k in PLATFORM_VARIABLES}


def setting_fields():
    """The fields of :class:`Settings` with their variable, kind and
    meaning (for ``contracts/settings.json``)."""
    return fields(Settings)
