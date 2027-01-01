# SPDX-License-Identifier: Apache-2.0
"""The native context (``depz_context``) of the settings in force.

The reference has no context object: its objects read :func:`current_settings`
when they are made. The binding does the same: a source or pipeline made now
gets the context of the settings in force now (one per :class:`Settings`
record, made on first use, with the settings as plain values in
``depz_config_t``); one made earlier keeps its own.
"""
from __future__ import annotations

import atexit
import logging
import sys
import threading
from typing import Optional

from . import _native
from . import progress as _progress
from ._settings import CORRECTION_TERMS, PROGRESS_MODES, Settings, current_settings

_lock = threading.Lock()
_made: "tuple[Settings, _native.Context] | None" = None

# The library's log records (c_api.md section 7, "Logs") go to Python logging under the
# reference's logger names; every level is handed over (the library logs no record per
# frame) and the host's logging configuration filters them as it filters the reference's.
_LOG_ALL = 10  # DEPZ_LOG_DEBUG


def _log(level: int, logger: str, msg: str) -> None:
    logging.getLogger(logger).log(level, msg)


_native._set_log_handler(_log)
# From the interpreter's exit on the library's threads no longer call into Python.
atexit.register(_native._log_shutdown)

# depz_recal_mode: DEPZ_RECAL_AUTO 0 (None), OFF 1, MANUAL 2, CONTINUOUS 3.
RECAL_MODE = {None: 0, "off": 1, "manual": 2, "continuous": 3}
# DEPZ_TERM_* bits.
TERM_BITS = {"pitch": 1, "roll": 2, "yaw": 4, "ty": 8}
assert tuple(TERM_BITS) == CORRECTION_TERMS
# depz_linux_backend: DEPZ_LINUX_BACKEND_V4L2 / _USBFS.
LINUX_BACKEND = {"v4l2": 0, "usbfs": 1}
# depz_switch: DEPZ_SWITCH_DEFAULT / _ON / _OFF.
SWITCH = {None: 0, True: 1, False: 2}


def tell(*fields) -> "Optional[bool]":
    """The progress function every call of the library is given: the event's fields go to who
    listens at this moment (:mod:`depz_camera_sdk.progress`: the call's function, else the
    program's) -> whether to cancel; None: nobody listens, the library's own line shows it. What
    the function raises ends the call."""
    listener = _progress.listener()
    return None if listener is None else _progress.ask(listener, _progress.event_of(*fields))


# The wait for a pipeline's first picture, which belongs to no call's function.
_native._set_progress_handler(tell)


def _on_terminal() -> bool:
    """Whether what the library writes to standard error is what ``sys.stderr`` is, and a
    terminal: not in a notebook, an IDE's console or a test, which put their own object there."""
    try:
        return sys.stderr.fileno() == 2 and sys.stderr.isatty()
    except (AttributeError, OSError, ValueError):
        return False


def _progress_mode(settings: Settings) -> str:
    return "off" if settings.progress == "auto" and not _on_terminal() else settings.progress


def term_bits(terms) -> int:
    bits = 0
    for t in terms:
        bits |= TERM_BITS[t]
    return bits


def context() -> "_native.Context":
    global _made
    settings = current_settings()
    with _lock:
        if _made is None or _made[0] is not settings:
            mode = None if settings.recalibration is None else settings.recalibration.value
            ctx = _native.Context.create(
                cache_dir=settings.cache_dir, data_dir=settings.data_dir, calibration_web=SWITCH[settings.calibration_web],
                calibration_web_url=settings.calibration_web_url,
                calibration_web_timeout_s=settings.calibration_web_timeout_s,
                calibration_cache=SWITCH[settings.calibration_cache],
                correction_local_copy=SWITCH[settings.correction_local_copy],
                correction_store=SWITCH[settings.correction_store],
                recalibration=RECAL_MODE[mode],
                held_terms=term_bits(settings.recalibration_held_terms),
                linux_backend=LINUX_BACKEND[settings.linux_backend],
                camera_clock=SWITCH[settings.camera_clock],
                progress=PROGRESS_MODES.index(_progress_mode(settings)), log_level=_LOG_ALL)
            _made = (settings, ctx)
        return _made[1]


class Address(int):
    """A context as the other packages' native modules take it: its address. As the call's
    argument it holds the context, which a ``configure()`` on another thread may let go of
    while the call runs."""

    def __new__(cls, ctx: "_native.Context") -> "Address":
        self = super().__new__(cls, ctx._handle())
        self._ctx = ctx
        return self


def address() -> Address:
    """:func:`context`'s."""
    return Address(context())
