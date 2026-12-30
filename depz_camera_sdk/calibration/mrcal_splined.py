# SPDX-License-Identifier: Apache-2.0
"""mrcal's splined stereographic model."""
from __future__ import annotations

import numpy as np

from .base import LensModel, register_calibration
from .wide_angle import WideAngleCalibration


@register_calibration
class MrcalSplinedCalibration(WideAngleCalibration):
    """mrcal's splined stereographic model."""

    _POLYMORPHIC_NAME = "LENSMODEL_SPLINED_STEREOGRAPHIC"
    _LENS_MODEL = LensModel.SPLINED
    _LENS_MODELS = ("splined",)

    def _extract_distortion(self, cam: dict) -> np.ndarray:
        return self._library_distortion()

    def _distortion_params_dict(self, D: np.ndarray) -> dict:
        return self._library_distortion()
