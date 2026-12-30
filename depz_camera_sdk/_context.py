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
import threading
from typing import Callable, Optional

from . import _native
from . import progress as _progress
from ._settings import CORRECTION_TERMS, Settings, current_settings
from .errors import DepzError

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


def progress_fn() -> "Optional[Callable[[str, int, int], bool]]":
    """The progress function the library is given for the current call (None: nobody
    listens): it reports to the call's ``progress`` (:mod:`depz_camera_sdk.progress`) and
    asks the library to cancel when that function returns a true value."""
    if _progress._current.get() is None:
        return None

    def tell(stage: str, done: int, total: int) -> bool:
        try:
            _progress.report(stage, done, total)
        except DepzError:            # aborted: the library stops and raises it
            return True
        return False
    return tell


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
                camera_clock=SWITCH[settings.camera_clock], log_level=_LOG_ALL)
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
