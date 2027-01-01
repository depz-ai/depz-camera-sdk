# SPDX-License-Identifier: Apache-2.0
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

import math
import os
import threading
from dataclasses import dataclass, field, replace
from typing import TYPE_CHECKING, Mapping, Optional
from urllib.parse import urlsplit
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
# The words of Settings.progress, in the order of depz_progress_mode.
PROGRESS_MODES = ("auto", "off", "plain", "json")
"""The values of :attr:`Settings.linux_backend`."""


def _switched_off(value: str) -> bool:
    """How the SDK's switches say "no": ``off``, ``none``, ``0`` (any case)."""
    return value.strip().lower() in ("off", "none", "0")


_REMOVED_WEB_VARIABLE = "DEPZ_CALIBRATION_API"


def _refuse_removed(env: Mapping[str, str]) -> None:
    """It was the website's switch and address in one: whoever switched the
    website off with it must not go online unnoticed."""
    if _REMOVED_WEB_VARIABLE in env:
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"{_REMOVED_WEB_VARIABLE} is no longer read; use DEPZ_CALIBRATION_WEB (on or off), "
                        f"DEPZ_CALIBRATION_WEB_URL and DEPZ_CALIBRATION_WEB_TIMEOUT_S",
                        {"variable": _REMOVED_WEB_VARIABLE})


def _web_address(value) -> str:
    """A website's address: http(s)://host[:port][/path], nothing after it."""
    text = value.strip() if isinstance(value, str) else ""
    try:
        u = urlsplit(text)
        good = (u.scheme in ("http", "https") and bool(u.hostname) and u.port != 0
                and not any(c in text for c in "?#\\") and text.isprintable() and " " not in text)
    except ValueError:                  # a port that is no number, a broken IPv6 address
        good = False
    if not good:
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"Settings.calibration_web_url must be an http(s) address, got {value!r}")
    return text


def _seconds(value) -> float:
    if isinstance(value, bool) or not isinstance(value, (int, float)) or not (math.isfinite(value) and value > 0):
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"Settings.calibration_web_timeout_s must be a number of seconds above 0, got {value!r}")
    return float(value)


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

    data_dir: Optional[str] = _setting(
        None, None, "path",
        "root folder of what this computer keeps of the cameras: base calibrations (calibrations/) and "
        "corrections (corrections/), which may exist nowhere else. Emptying the cache does not delete it; None: the platform's data folder (~/.local/share/depz, "
        "~/Library/Application Support/depz, %LOCALAPPDATA%\\depz; on Android the app's files folder)")
    """Root of what this computer keeps of the cameras: base calibrations
    (:attr:`calibration_cache`) and corrections
    (:attr:`correction_local_copy`). Not in the cache folder, which people
    and cleaning tools empty: a camera then still opens without a network.
    ``None``: the platform's data folder."""

    calibration_web: bool = _setting(
        True, "DEPZ_CALIBRATION_WEB", "switch",
        "use the calibration website: read a base calibration and a correction from it, send a copy of "
        "a correction to it. The variable off / none / 0: nothing is read from it or sent to it")
    """Use the calibration website (base calibrations, the copy of
    corrections). ``False``: nothing is read from it or sent to it."""

    calibration_web_url: str = _setting(
        DEFAULT_CALIBRATION_WEB, "DEPZ_CALIBRATION_WEB_URL", "url",
        "address of the calibration website (http or https); empty or not such an address: refused")
    """Address of the calibration website (WEB_API.md): another server for
    tests or of one's own. Empty or not an http(s) address:
    ``invalid_argument`` - :attr:`calibration_web` is the switch."""

    calibration_web_timeout_s: float = _setting(
        2.0, "DEPZ_CALIBRATION_WEB_TIMEOUT_S", "seconds",
        "the longest time one request to the calibration website takes, all of it: the name lookup, the "
        "connection, the answer; also the longest one look at the attached cameras waits for the "
        "website. A number above 0; anything else: refused")
    """Seconds one request to the calibration website may take, all of it
    (name lookup, connection, answer), and what one :func:`find_camera` or
    :func:`scan_cameras` waits for the website in all. Above 0."""

    calibration_cache: bool = _setting(
        True, "DEPZ_CALIBRATION_CACHE", "switch",
        "keep a base calibration that came from the camera's first pictures or the website on this "
        "computer (the data folder's calibrations/) and read it there; the variable off / none / 0: neither")
    """Keep a base calibration that came from the camera's first pictures or
    the website on this computer (``calibrations`` in
    :attr:`data_dir`), and read it there while the camera's name says
    it is the same one."""

    correction_local_copy: bool = _setting(
        True, "DEPZ_CORRECTION_LOCAL_COPY", "switch",
        "keep the camera's correction on this computer too (the data folder's corrections/) and read it "
        "there when the camera holds none; the variable off / none / 0: neither")
    """Keep the camera's correction on this computer too (``corrections``
    in :attr:`data_dir`). It is read when the camera holds none (another
    program erased it) and where the system gives none of the camera's
    storage controls."""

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
        "arrival); None (the variable unset or empty): on for Linux; for Windows "
        "(there by command) but for a Varius V; for macOS (by command) for a Clarity only. The variable off / none / 0: off; anything else: on")
    """Time a live camera's frames by its own clock (``FrameTiming.time_source``
    ``"device_clock"``). ``False``: every frame by its arrival (``"arrival"``, with
    a larger ``timestamp_uncertainty_ns``). ``None``: on on Linux; on Windows and macOS,
    where the clock of a Varius, a Minima and a Clarity is read by command beside
    the stream while the camera delivers up to 40 frames a second (whatever the
    mode's rate), on by default for some camera families only: on macOS for the Clarity, about 80 % of whose
    frames have the camera's time, the others say ``"arrival"`` (docs/guide.md). A source keeps what was in force when it was made."""

    progress: str = _setting(
        "auto", "DEPZ_PROGRESS", "auto, off, plain or json",
        "how the SDK's own progress line is shown: auto (one line of a terminal, nothing where there is "
        "none), plain (lines of their own, one every 10 s), json (one document a line); off / none / 0: "
        "nothing; anything else is an error")
    """How a call that takes time and is given no progress function shows itself on standard error:
    ``"auto"`` (one line of a terminal for a step of more than a second; nothing where there is no
    terminal), ``"off"``, ``"plain"`` (lines of their own, one every 10 s), ``"json"`` (one document a
    line, schema ``depz.start/1``; terminal or not). A function (:func:`set_progress`, or a
    call's ``progress=``) takes its place."""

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
        for name in ("correction_store", "calibration_web", "calibration_cache", "correction_local_copy"):
            if not isinstance(getattr(self, name), bool):
                raise DepzError(ErrorCode.INVALID_ARGUMENT, f"Settings.{name} must be a bool"
                                + (" (the address is calibration_web_url)" if name == "calibration_web" else ""))
        if self.camera_clock is not None and not isinstance(self.camera_clock, bool):
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "Settings.camera_clock must be a bool or None")
        if self.progress not in PROGRESS_MODES:
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                            f"Settings.progress must be one of {', '.join(PROGRESS_MODES)}, got {self.progress!r}")
        object.__setattr__(self, "calibration_web_url", _web_address(self.calibration_web_url))
        object.__setattr__(self, "calibration_web_timeout_s", _seconds(self.calibration_web_timeout_s))
        for name in ("cache_dir", "data_dir"):
            if getattr(self, name) is not None:
                object.__setattr__(self, name, os.fspath(getattr(self, name)) or None)

    @classmethod
    def from_env(cls, environ: Optional[Mapping[str, str]] = None) -> "Settings":
        """The settings ``environ`` (default: this process's environment
        now) gives; a variable that is not set leaves its field's default.
        ``DepzError`` ``invalid_argument``: a mode ``DEPZ_RECALIBRATION``
        or ``DEPZ_PROGRESS`` does not name, an address or a time the fields refuse, and
        ``DEPZ_CALIBRATION_API`` (removed in 0.8) set to anything."""
        from .pipeline.types import RecalibrationMode
        env = os.environ if environ is None else environ
        values: dict = {}
        _refuse_removed(env)
        for name in ("correction_store", "calibration_web", "calibration_cache", "correction_local_copy"):
            variable = "DEPZ_" + name.upper()
            if variable in env:
                values[name] = not _switched_off(env[variable])
        if "DEPZ_CALIBRATION_WEB_URL" in env:
            values["calibration_web_url"] = env["DEPZ_CALIBRATION_WEB_URL"]
        if "DEPZ_CALIBRATION_WEB_TIMEOUT_S" in env:
            values["calibration_web_timeout_s"] = env["DEPZ_CALIBRATION_WEB_TIMEOUT_S"]
            try:
                values["calibration_web_timeout_s"] = float(values["calibration_web_timeout_s"])
            except ValueError:
                pass                    # the text: refused below, with it in the message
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
        shown = env.get("DEPZ_PROGRESS", "").strip().lower()
        if shown:
            shown = "off" if _switched_off(shown) else shown
            if shown not in PROGRESS_MODES:
                raise DepzError(ErrorCode.INVALID_ARGUMENT,
                                f"DEPZ_PROGRESS must name a way to show it ({', '.join(PROGRESS_MODES)}), "
                                f"got {shown!r}", {"variable": "DEPZ_PROGRESS", "value": shown})
            values["progress"] = shown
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
    :attr:`Settings.cache_dir` or :attr:`Settings.data_dir` is made absolute
    now (a later ``chdir`` does not move it). Child processes do not inherit them: give a child
    the record (it is picklable) and call ``configure`` there.
    ``invalid_argument`` while the environment the SDK was imported in sets
    ``DEPZ_CALIBRATION_API`` (removed in 0.8)."""
    global _current
    _refuse_removed(_ENVIRON_AT_IMPORT)
    if not isinstance(settings, Settings):
        raise DepzError(ErrorCode.INVALID_ARGUMENT, f"configure expects a Settings, got {type(settings).__name__}")
    settings = replace(settings, **{name: os.path.abspath(os.path.expanduser(getattr(settings, name)))
                                    for name in ("cache_dir", "data_dir") if getattr(settings, name) is not None})
    with _lock:
        _current = settings


def platform_environ() -> Mapping[str, str]:
    """The platform folders' variables as they were at import (for the
    default cache and log folders)."""
    return {k: v for k, v in _ENVIRON_AT_IMPORT.items() if k in PLATFORM_VARIABLES}
