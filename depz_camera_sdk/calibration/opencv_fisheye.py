# SPDX-License-Identifier: Apache-2.0
"""Kannala-Brandt (OpenCV's fisheye model)."""
from __future__ import annotations

import numpy as np

from .base import LensModel, register_calibration
from .wide_angle import WideAngleCalibration


@register_calibration
class OpenCVFisheyeCalibration(WideAngleCalibration):
    """Kannala-Brandt (OpenCV's fisheye model)."""

    _POLYMORPHIC_NAME = "LENSMODEL_OPENCV_FISHEYE"
    _LENS_MODEL = LensModel.KB4
    _LENS_MODELS = ("kb4",)

    def _extract_distortion(self, cam: dict) -> np.ndarray:
        return self._library_distortion()

    def _distortion_params_dict(self, D: np.ndarray) -> dict:
        return self._library_distortion()
