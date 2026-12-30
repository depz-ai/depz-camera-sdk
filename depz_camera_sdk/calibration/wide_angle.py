# SPDX-License-Identifier: Apache-2.0
"""The wide-angle models' base: rectification onto a view window (the native
library's; :class:`~depz_camera_sdk.ViewGeometry`)."""
from __future__ import annotations

from typing import Optional

import numpy as np

from .base import Calibration, InferenceRoi
from .view import ViewRequest


class WideAngleCalibration(Calibration):
    """Base of the wide-angle calibrations: rectification onto a view window
    whose rows are epipolar planes (a mono calibration: a window turned
    freely). Not registered: the concrete lens models are."""

    _SUPPORTS_VIEW = True

    def __init__(self, *, canvas_fit_mode: "str | None" = None) -> None:
        super().__init__(canvas_fit_mode=canvas_fit_mode)

    def _compute_rectification(self) -> None:
        self._library_geometry()

    def _compute_canvas_remap(self, canvas_w: int, canvas_h: int, *, roi=None, right_shift_px: int = 0,
                              eye: str = "left", view: "Optional[ViewRequest]" = None) -> None:
        """Rectify each raw eye onto the window ``view`` asks for (``None``: the default
        window, the whole field), canvas-sized (``depz_calibration_with_canvas`` with the
        ``view_*`` options; :attr:`_view_geometry` then says what it is). A region of
        interest is a rectangle of that window's rectified image (the window solved at the
        frame's size, then cropped to the region), as the reference's."""
        self._check_mutable()
        roi = InferenceRoi.from_dict(roi)
        r = None if roi is None else (roi.x, roi.y, roi.w, roi.h, roi.frame_width)
        v = ViewRequest() if view is None else view
        native = self._handle().with_canvas(int(canvas_w), int(canvas_h), roi=r, right_shift_px=int(right_shift_px),
                                            eye=eye, view=(v.coverage, v.azimuth_deg, v.elevation_deg,
                                                           v.projection))
        self._take(native)

    def depth_to_point_cloud(self, depth_m: np.ndarray) -> np.ndarray:
        """Depth of the window's kind → points ``(H, W, 3)`` along each
        pixel's ray in the camera frame (the rectified frame of the canvas
        eye - the left camera's, or the right's for ``eye="right"``: both
        share the rectified basis, X along the baseline, Y down, Z forward;
        a mono camera's own frame), whatever the window. (0, 0, 0) where the
        depth is 0."""
        return Calibration.depth_to_point_cloud(self, depth_m)
