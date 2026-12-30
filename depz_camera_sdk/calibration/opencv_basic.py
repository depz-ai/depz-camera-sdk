# SPDX-License-Identifier: Apache-2.0
"""OpenCV's pinhole model with radial-tangential distortion."""
from __future__ import annotations

from typing import Any

import numpy as np

from .._controls import FloatControl
from .base import _BORDER_REPLICATE, Calibration, LensModel, register_calibration


@register_calibration
class OpenCVBasicCalibration(Calibration):
    """OpenCV's pinhole model with radial-tangential distortion (5 or 8
    coefficients), rectified with ``stereoRectify`` onto a pinhole canvas."""

    _POLYMORPHIC_NAME = "LENSMODEL_OPENCV8"
    _LENS_MODEL = LensModel.OPENCV8
    _LENS_MODELS = ("opencv5", "opencv8")
    _CANVAS_BORDER_MODE = _BORDER_REPLICATE

    # cv2.stereoRectify takes -1 (auto) or [0, 1]: -1 is a sentinel the descriptor's range
    # leaves out; the constructor and control_set keep it (the reference's).
    rectify_alpha = FloatControl(default=0.0, label="Rectify alpha",
                                 min=0.0, max=1.0, step=0.01)

    def __init__(self, *,
                 rectify_alpha: "float | None" = None,
                 canvas_fit_mode: "str | None" = None) -> None:
        super().__init__(canvas_fit_mode=canvas_fit_mode)
        if rectify_alpha is not None:
            self._store_control_raw("rectify_alpha", float(rectify_alpha))

    def _extract_distortion(self, cam: dict) -> np.ndarray:
        return self._library_distortion()

    def _distortion_params_dict(self, D: np.ndarray) -> dict:
        return self._library_distortion()

    def _compute_rectification(self) -> None:
        self._library_geometry()

    def control_set(self, key: str, value: Any) -> Any:
        # rectify_alpha = -1: stereoRectify's "auto", past the descriptor's [0, 1] clamp
        self._check_mutable()
        try:
            auto = key == "rectify_alpha" and float(value) == -1.0
        except (TypeError, ValueError):
            auto = False        # not a number: the coercion refuses it
        if auto and self._native is None:
            self._store_control_raw("rectify_alpha", -1.0)
            return -1.0
        return super().control_set(key, value)
