# SPDX-License-Identifier: Apache-2.0
"""The time of a point of the picture: from a pixel of a packet's picture back to the row of
the captured frame that saw it (``contracts/point-time/README.md``).

A rolling shutter exposes the rows of the CAPTURED frame one after the other, top to bottom, in
both eyes, whatever the firmware turns in the sensor. A pixel's row is found through what was done
to the picture since: the scaling and the turn of the eyes after decoding (a Varius V: the captured
rows are columns of the delivered eye) and, for a rectified picture, the very maps ``cv2.remap``
made it with (:class:`~depz_camera_sdk.Calibration`'s canvas).

:class:`PictureRows` is made once per change of the rectification and kept with the packets' calibration
snapshot (:attr:`FramePacket.calibration`), so with every packet made by it; it computes nothing until
it is asked.
"""
from __future__ import annotations

__all__: list = []          # internal: the API is the package's __all__


import enum
from typing import TYPE_CHECKING, Optional

import numpy as np

from ..errors import DepzError, ErrorCode, _choice
from ..sources.types import PointTime

if TYPE_CHECKING:
    from ..calibration.base import Calibration
    from ..sources.types import FrameTiming


class Picture(str, enum.Enum):
    """The picture of a packet a pixel belongs to (the names of the streams)."""
    RAW = "raw"
    RECTIFIED = "rectified"
    DEPTH = "depth"


class PictureRows:
    """Where the pixels of a packet's pictures lie in the captured frame, as the fraction of its height
    (0 = the top edge of its first row, 1 = the bottom edge of its last). One belongs to one calibration
    snapshot, the packet's: what it keeps is of that one's canvas."""

    def __init__(self, *, eye_size: "tuple[int, int]", stereo: bool,
                 rotations: "tuple[int, int]" = (0, 0), swapped: bool = False,
                 captured_rows: Optional[int] = None, right_alone: bool = False) -> None:
        """``eye_size``: ``(width, height)`` of a delivered (turned) eye; ``rotations`` / ``swapped``: the
        source's eye layout; ``captured_rows``: the height of the source's payload, for a timing that
        does not say its rows; ``right_alone``: not ``stereo``, and the one eye is the right one."""
        self._eye_w, self._eye_h = int(eye_size[0]), int(eye_size[1])
        self._stereo, self._right_alone = bool(stereo), bool(right_alone) and not stereo
        # a one-eye frame is turned as the sensor of the left half (rotate_eyes)
        left, right = rotations
        self._rotations = (left, right) if stereo else ((right if swapped else left),) * 2
        self._captured_rows = int(captured_rows or (self._eye_w if self._rotations[0] else self._eye_h))
        self._fractions: dict = {}      # eye -> the canvas's fractions (float32, NaN: no row)
        self._offsets: dict = {}        # (picture kind, eye) -> ((rows, row time), the offsets of its pixels)

    def __getstate__(self) -> dict:
        return {**self.__dict__, "_fractions": {}, "_offsets": {}}      # made again where it is asked

    # ── pixel -> fraction of the captured frame ─────────────────────

    def _raw(self, eye: str, x, y):
        """The fractions of points of the delivered raw eye."""
        turn = self._rotations[eye == "right"]
        if turn == 90:                  # counter-clockwise: captured row = delivered column
            return (x + 0.5) / self._eye_w
        if turn == -90:                 # clockwise: the captured rows run right to left
            return 1.0 - (x + 0.5) / self._eye_w
        return (y + 0.5) / self._eye_h

    def _canvas(self, cal: "Calibration", eye: str) -> np.ndarray:
        """The fractions of the whole canvas of ``eye``, from the maps its picture is made with."""
        got = self._fractions.get(eye)
        if got is None:
            maps = cal._canvas_maps
            if maps is None:
                raise DepzError(ErrorCode.INTERNAL, "the packet's calibration has no canvas")
            import cv2          # the client Python carries this file and loads OpenCV only where it needs it
            m1, m2 = maps[2:] if eye == "right" else maps[:2]
            mx, my = cv2.convertMaps(m1, m2, cv2.CV_32FC1)
            seen = ((mx >= -0.5) & (mx <= self._eye_w - 0.5) & (my >= -0.5) & (my <= self._eye_h - 0.5))
            got = np.where(seen, self._raw(eye, mx, my), np.nan).astype(np.float32)
            self._fractions[eye] = got
        return got

    def _canvas_at(self, cal: "Calibration", eye: str, x: np.ndarray, y: np.ndarray) -> np.ndarray:
        """The canvas's fractions at points between its pixels (linear); NaN outside the canvas and
        where a pixel they lean on has none."""
        table = self._canvas(cal, eye)
        h, w = table.shape
        inside = (x >= -0.5) & (x <= w - 0.5) & (y >= -0.5) & (y <= h - 0.5)     # (NaN: False)
        x = np.clip(np.where(inside, x, 0.0), 0, w - 1)
        y = np.clip(np.where(inside, y, 0.0), 0, h - 1)
        x0, y0 = np.floor(x).astype(np.intp), np.floor(y).astype(np.intp)
        x1, y1 = np.minimum(x0 + 1, w - 1), np.minimum(y0 + 1, h - 1)
        fx, fy = x - x0, y - y0

        def mix(a, b, f):
            return np.where(f == 0.0, a, a * (1.0 - f) + b * f)     # (a NaN of weight 0 does not count)
        rows = [mix(table[r, x0].astype(np.float64), table[r, x1].astype(np.float64), fx) for r in (y0, y1)]
        return np.where(inside, mix(rows[0], rows[1], fy), np.nan)

    # ── the pictures ────────────────────────────────────────────────

    def _checked(self, picture, eye) -> "tuple[Picture, str]":
        picture = _choice(Picture, picture, "picture")
        if eye not in ("left", "right"):
            raise DepzError(ErrorCode.INVALID_ARGUMENT, f"eye must be 'left' or 'right', got {eye!r}")
        if eye == "right" and not self._stereo and not self._right_alone:
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "this frame has one eye: there is no right one")
        if eye == "left" and self._right_alone:
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "this frame has one eye, the right one: there is no left one")
        return picture, eye

    def _size(self, picture: Picture, packet) -> "tuple[int, int]":
        if picture is Picture.RAW:
            return self._eye_w, self._eye_h
        layout = packet.calibration._canvas_layout
        return layout.valid_w, layout.valid_h

    def _picture_at(self, picture: Picture, eye: str, x: np.ndarray, y: np.ndarray, packet) -> np.ndarray:
        """The fractions of points (float64 arrays, inside the picture)."""
        if picture is Picture.RAW:
            return self._raw(eye, x, y)
        layout = packet.calibration._canvas_layout
        cx, cy = x + layout.pad_x, y + layout.pad_y
        if picture is Picture.DEPTH and eye != packet.eye:
            cx = cx - self._disparity_at(packet, x, y) + packet.right_shift_px
        return self._canvas_at(packet.calibration, eye, cx, cy)

    def _disparity_at(self, packet, x: np.ndarray, y: np.ndarray) -> np.ndarray:
        """The disparity of the nearest pixel (never a mean over an edge); NaN where there is none."""
        from ..calibration.base import DISPARITY_VALID_PX
        disparity = packet.disparity
        if disparity is None or packet.eye != "left":
            raise DepzError(ErrorCode.INVALID_STATE,
                            f"the other eye of a depth point (the maps are in the {packet.eye} eye) is found by its "
                            "disparity, which this packet does not hold: a stereo model with the stream "
                            "'disparity' on gives it")
        w, h = self._size(Picture.DEPTH, packet)
        if disparity.shape != (h, w):
            raise DepzError(ErrorCode.INVALID_STATE,
                            f"the packet's disparity is {disparity.shape[1]}x{disparity.shape[0]}, its picture {w}x{h}")
        d = disparity[np.clip(np.floor(y + 0.5).astype(np.intp), 0, h - 1),
                      np.clip(np.floor(x + 0.5).astype(np.intp), 0, w - 1)].astype(np.float64)
        return np.where(d > DISPARITY_VALID_PX, d, np.nan)

    # ── fraction -> time ────────────────────────────────────────────

    def _rows_of(self, timing: "FrameTiming") -> int:
        return int(timing.rows) or self._captured_rows

    def point_time(self, packet, timing: "FrameTiming", x, y, eye: str, picture: str) -> PointTime:
        """:meth:`FramePacket.point_time_ns`."""
        kind, eye = self._checked(picture, eye)
        try:
            x, y = np.broadcast_arrays(np.asarray(x, dtype=np.float64), np.asarray(y, dtype=np.float64))
        except (TypeError, ValueError) as e:
            raise DepzError(ErrorCode.INVALID_ARGUMENT, f"x and y must be numbers or arrays of one shape: {e}") from None
        w, h = self._size(kind, packet)
        inside = (x >= -0.5) & (x <= w - 0.5) & (y >= -0.5) & (y <= h - 0.5)      # (NaN: outside)
        x, y = np.where(inside, x, 0.0), np.where(inside, y, 0.0)
        rows = self._picture_at(kind, eye, x, y, packet) * self._rows_of(timing) - 0.5
        valid = inside & np.isfinite(rows)
        start = np.rint(np.where(valid, rows, 0.0) * timing.row_time_ns).astype(np.int64) + timing.exposure_start_ns
        times = [np.where(valid, start + d, PointTime.NO_TIME_NS) for d in (0, timing.exposure_ns // 2, timing.exposure_ns)]
        uncertainty = int(timing.timestamp_uncertainty_ns + timing.exposure_uncertainty_ns // 2)
        if x.ndim == 0:
            return PointTime(*(int(t) for t in times), bool(valid), uncertainty)
        return PointTime(*times, valid, uncertainty)

    def offsets(self, packet, timing: "FrameTiming", eye: str, picture: str) -> np.ndarray:
        """:meth:`FramePacket.point_time_offsets_ns`."""
        kind, eye = self._checked(picture, eye)
        rows = self._rows_of(timing)
        w, h = self._size(kind, packet)
        by_disparity = kind is Picture.DEPTH and eye != packet.eye       # of this frame alone: not kept
        key, scale = (kind is Picture.RAW, eye), (rows, timing.row_time_ns)
        if not by_disparity:
            kept = self._offsets.get(key)
            if kept is not None and kept[0] == scale:
                return kept[1]
        if kind is Picture.RAW or by_disparity:
            y, x = np.indices((h, w), dtype=np.float64)
            fractions = self._picture_at(kind, eye, x, y, packet)
        else:
            layout = packet.calibration._canvas_layout
            fractions = self._canvas(packet.calibration, eye)[layout.pad_y:layout.pad_y + h, layout.pad_x:layout.pad_x + w]
        out = ((fractions.astype(np.float64) * rows - 0.5) * timing.row_time_ns).astype(np.float32)
        out.flags.writeable = False
        if not by_disparity:
            self._offsets[key] = (scale, out)
        return out
