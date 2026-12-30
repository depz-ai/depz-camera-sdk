# SPDX-License-Identifier: Apache-2.0
"""The Enhanced Unified Camera Model."""
from __future__ import annotations

import numpy as np

from .base import LensModel, register_calibration
from .wide_angle import WideAngleCalibration


@register_calibration
class EUCMCalibration(WideAngleCalibration):
    """The Enhanced Unified Camera Model."""

    _POLYMORPHIC_NAME = "LENSMODEL_EUCM"
    _LENS_MODEL = LensModel.EUCM
    _LENS_MODELS = ("eucm",)

    def _extract_distortion(self, cam: dict) -> np.ndarray:
        return self._library_distortion()

    def _distortion_params_dict(self, D: np.ndarray) -> dict:
        return self._library_distortion()
