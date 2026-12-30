# SPDX-License-Identifier: Apache-2.0
"""Stereo and mono calibrations (the reference's ``depz_camera_sdk.calibration``)
over the C ABI's ``depz_calibration_*`` calls.

A :class:`Calibration` is read from the SDK calibration JSON
(``contracts/calibration/sdk_json.md``) by :meth:`Calibration.from_json` (the lens
model's class: :class:`OpenCVBasicCalibration`, :class:`OpenCVFisheyeCalibration`,
:class:`EUCMCalibration`, :class:`MrcalSplinedCalibration`), or handed out by the
SDK (a camera's, a pipeline's). Its controls (``canvas_fit_mode``; ``rectify_alpha``
of a pinhole model) are set with ``control_set``; it rectifies onto a model's canvas
(a wide-angle model: onto a view window, :class:`ViewGeometry`) and turns disparity
into depth and points.

The native calibration is a value: a change makes a new one, which this object
takes in place of the old (the reference's objects change in place).
"""
from .base import (
    Calibration,
    CanvasLayout,
    EyeRectification,
    InferenceRoi,
    LensModel,
)
from .view import ViewGeometry
from .opencv_basic import OpenCVBasicCalibration  # noqa: F401  (registers the lens model; internal)
from .opencv_fisheye import OpenCVFisheyeCalibration  # noqa: F401  (registers the lens model; internal)
from .eucm import EUCMCalibration  # noqa: F401  (registers the lens model; internal)
from .mrcal_splined import MrcalSplinedCalibration  # noqa: F401  (registers the lens model; internal)

__all__ = [
    "Calibration",
    "CanvasLayout",
    "EyeRectification",
    "InferenceRoi",
    "ViewGeometry",
    "LensModel",
]


# Every public class and function names this public path as its __module__ (_public_path).
from depz_camera_sdk._public_path import publish as _publish  # noqa: E402
_publish(__name__, globals(), __all__)
del _publish
