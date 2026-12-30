# SPDX-License-Identifier: Apache-2.0
"""Frame timing (the reference's ``depz_camera_sdk.timing``): the host clock every
:class:`~depz_camera_sdk.FrameTiming` is on - the native library's
(``depz_host_clock_ns``) - and UTC."""
from __future__ import annotations

import sys
import time

from .. import _native

__all__ = ["HOST_CLOCK_DOMAIN", "host_clock_ns", "utc_offset_ns"]

HOST_CLOCK_DOMAIN: str = ("windows_qpc" if sys.platform == "win32"
                          else "macos_mach" if sys.platform == "darwin" else "linux_monotonic")


def host_clock_ns() -> int:
    """Now on the host clock of :attr:`FrameTiming.clock_domain`
    (``"linux_monotonic"``, ``"windows_qpc"``, ``"macos_mach"``): compare a
    frame's times with this, never with ``time.monotonic_ns()`` on Windows."""
    return _native.host_clock_ns()


def utc_offset_ns(samples: int = 3) -> int:
    """UTC (Unix epoch ns) minus the host clock, now: ``utc = host + offset``. The wall
    clock read between two host-clock reads, the tightest of ``samples`` tries (the
    reference's)."""
    best = None
    for _ in range(max(1, samples)):
        a = _native.host_clock_ns()
        u = time.time_ns()
        b = _native.host_clock_ns()
        if best is None or b - a < best[0]:
            best = (b - a, u - (a + b) // 2)
    return best[1]


# Every public class and function names this public path as its __module__ (_public_path).
from depz_camera_sdk._public_path import publish as _publish  # noqa: E402
_publish(__name__, globals(), __all__)
del _publish
