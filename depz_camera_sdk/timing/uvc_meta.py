# SPDX-License-Identifier: Apache-2.0
"""The camera clock's record of one frame (the reference's ``depz_camera_sdk.timing.uvc_meta``
:class:`UvcFrameTime`): what a frame's UVC payload headers say about its time, as the native
library summed them up (``depz_frame_info_t.device_time_*``). :attr:`RawFrame.device_time`.
"""
from __future__ import annotations

__all__: list = []          # internal: the API is the package's __all__


from dataclasses import dataclass
from typing import Optional


@dataclass(frozen=True, slots=True)
class UvcFrameTime:
    """What the payload headers of one frame say about its time: raw camera
    clock values (ticks, u32) and host times (ns). Recorded as is (schema 5's
    ``frame_timing`` track); the exposure model turns it into a
    :class:`~depz_camera_sdk.FrameTiming`."""
    sequence: int
    """The driver's buffer sequence number (counts frames, gaps = lost)."""
    buffer_ns: int
    """The driver's buffer timestamp (host clock; the video packet's)."""
    headers: int
    """Payload headers recorded for the frame."""
    complete: bool
    """False when the metadata buffer overflowed (the frame's last headers,
    with its EOF, are missing)."""
    pts: Optional[int]
    """The PTS the frame's data carries (the last PTS of the buffer)."""
    first_data_stc: Optional[int]
    """STC of the first header carrying :attr:`pts` after headers that carried
    another PTS (a Sunplus camera in MJPEG: the frame's first data - its new PTS
    comes with it); None when the buffer carries one PTS only (a Sonix camera,
    or a buffer whose first headers are missing)."""
    eof_stc: Optional[int]
    """STC of the header with the EOF flag (the frame's last data), or None."""
    sync_stc: Optional[int]
    """The STC of the frame's least late header (the smallest host time minus
    camera time): the sample the clock sync takes."""
    sync_host_ns: Optional[int]
    """Host time of that header."""


def _of_binding(d: "Optional[dict]") -> "Optional[UvcFrameTime]":
    """The binding's ``device_time`` (``depz_frame_info_t.device_time_*``) as the reference's type."""
    return None if d is None else UvcFrameTime(**d)
