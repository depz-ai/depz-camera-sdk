"""The host clock every :class:`~depz_camera_sdk.FrameTiming` is on, and UTC.

``contracts/camera-timing/timing.json`` ``host_clock``: Linux ``CLOCK_MONOTONIC``
(``time.monotonic_ns``), Windows ``QueryPerformanceCounter`` (``time.perf_counter_ns`` -
NOT ``time.monotonic_ns``, which on Python 3.12 and before is ``GetTickCount64``, 15.6 ms
steps), macOS ``mach_absolute_time`` (``time.monotonic_ns``).
"""
from __future__ import annotations

__all__: list = []          # internal: the API is the package's __all__


import sys
import time

from ._timing_defaults import TIMING

# the contract's entry for this platform: its name and the Python clock that reads it
_HOST = TIMING["host_clock"][sys.platform if sys.platform in ("win32", "darwin") else "linux"]
HOST_CLOCK_DOMAIN: str = _HOST["clock_domain"]
_clock = getattr(time, _HOST["python"].removeprefix("time."))


def host_clock_ns() -> int:
    """Now on the host clock of :attr:`FrameTiming.clock_domain`
    (``"linux_monotonic"``, ``"windows_qpc"``, ``"macos_mach"``): compare a
    frame's times with this, never with ``time.monotonic_ns()`` on Windows."""
    return _clock()


def utc_offset_ns(samples: int = 3) -> int:
    """UTC (Unix epoch ns) minus the host clock, now: ``utc = host + offset``.
    The wall clock read between two host-clock reads, the tightest of
    ``samples`` tries. It moves when the system clock is set or slewed (NTP):
    take it again now and then (a live source does, every few seconds)."""
    best = None
    for _ in range(max(1, samples)):
        a = _clock()
        u = time.time_ns()
        b = _clock()
        if best is None or b - a < best[0]:
            best = (b - a, u - (a + b) // 2)
    return best[1]
