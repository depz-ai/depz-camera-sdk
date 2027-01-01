# SPDX-License-Identifier: Apache-2.0
"""The time of the points of a packet's pictures (``FramePacket.point_time_ns``,
``point_time_offsets_ns``) from the library's frame (``depz_frame_point_time``,
``depz_frame_point_time_offsets``).

A packet can outlive or leave its frame: pickled to another process, or changed by the program
(``dataclasses.replace``, another disparity). The library has no such frame, so there the
reference's own rule (``timing/point_time.py``, a copy) answers over the library's canvas maps."""
from __future__ import annotations

import weakref
from typing import Optional

import numpy as np

from .. import _native
from ..errors import DepzError, ErrorCode
from ..sources.types import FrameTiming, PointTime
from ..timing.point_time import Picture, PictureRows

__all__: list = []          # internal: the API is the package's __all__

_PICTURES = {Picture.RAW: 1, Picture.RECTIFIED: 2, Picture.DEPTH: 3}      # depz_picture
_EYES = {"left": 1, "right": 2}                                           # depz_eye

# The offsets given out and still held, by the address of the library's array: the packets of one
# rectification share it, as one NumPy array (an entry goes with its array, which keeps the memory).
_OFFSETS: "weakref.WeakValueDictionary[int, np.ndarray]" = weakref.WeakValueDictionary()


class FrameRows(PictureRows):
    """The :class:`PictureRows` of one packet: the library's frame answers while the packet is still
    what the frame is."""

    def __init__(self, frame: "_native.Frame", packet, source) -> None:
        cal, timing = packet.calibration, packet.timing
        layout = cal._canvas_layout
        captured = None
        if timing is None or not timing.rows:       # an old record, or a timing the program puts in: the payload's height
            size = getattr(source, "capture_size", None)
            captured = size[1] if size else None
        stereo = cal.is_stereo and not getattr(source, "is_mono", False)    # (a one-eye mode has the pair's calibration)
        super().__init__(eye_size=(layout.eye_w, layout.eye_h), stereo=stereo, right_alone=not stereo and packet.eye == "right",
                         rotations=getattr(source, "eye_rotations_deg", (0, 0)),
                         swapped=getattr(source, "eyes_swapped", False), captured_rows=captured)
        self._frame: "Optional[_native.Frame]" = frame
        self._timing: Optional[FrameTiming] = timing
        self._maps = (packet.disparity, packet.eye, packet.right_shift_px)

    def __getstate__(self) -> dict:
        return {**super().__getstate__(), "_frame": None, "_timing": None, "_maps": None}

    def _is_the_frames(self, packet, kind: Picture) -> bool:
        if self._frame is None:
            return False
        disparity, eye, shift = self._maps
        return kind is not Picture.DEPTH or (packet.disparity is disparity and packet.eye == eye
                                             and packet.right_shift_px == shift)

    def point_time(self, packet, timing: FrameTiming, x, y, eye: str, picture: str) -> PointTime:
        kind, eye = self._checked(picture, eye)
        if timing is not self._timing or not self._is_the_frames(packet, kind):
            return super().point_time(packet, timing, x, y, eye, picture)
        try:
            x, y = np.broadcast_arrays(np.asarray(x, dtype=np.float64), np.asarray(y, dtype=np.float64))
        except (TypeError, ValueError) as e:
            raise DepzError(ErrorCode.INVALID_ARGUMENT, f"x and y must be numbers or arrays of one shape: {e}") from None
        times = self._frame.point_time(_PICTURES[kind], _EYES[eye], np.ascontiguousarray(x).reshape(-1),
                                       np.ascontiguousarray(y).reshape(-1))
        uncertainty = int(timing.timestamp_uncertainty_ns + timing.exposure_uncertainty_ns // 2)
        if x.ndim == 0:
            start, middle, end = (int(t[0]) for t in times)
            return PointTime(start, middle, end, start != PointTime.NO_TIME_NS, uncertainty)
        start, middle, end = (t.reshape(x.shape) for t in times)
        return PointTime(start, middle, end, start != PointTime.NO_TIME_NS, uncertainty)

    def offsets(self, packet, timing: FrameTiming, eye: str, picture: str) -> np.ndarray:
        kind, eye = self._checked(picture, eye)
        own = self._timing
        if (own is None or (timing.rows, timing.row_time_ns) != (own.rows, own.row_time_ns)
                or not self._is_the_frames(packet, kind)):
            return super().offsets(packet, timing, eye, picture)
        got, address = self._frame.point_time_offsets(_PICTURES[kind], _EYES[eye])
        return _OFFSETS.setdefault(address, got)
