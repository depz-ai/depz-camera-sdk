# SPDX-License-Identifier: Apache-2.0
"""The live recalibration (the reference's ``depz_camera_sdk.recalibration``): a pipeline's
:class:`Recalibration` handle, the :class:`Correction` it applies, and the eye width it
measures on."""
from __future__ import annotations

from ..pipeline.handles import Recalibration
from ..pipeline.types import Correction

MEASURE_EYE_WIDTH = 640
# The library's own is in native-private/src/recalibration/controller.hpp; no C call reads it.
"""The size of one eye, in pixels, that recalibration measures on: the camera's frame is reduced
at decoding to the nearest size not below it, and a frame whose eyes are smaller (the longer
side counts: the width, or the height of a turned eye) is not measured on - the reason is
``RecalibrationReason.LOW_RESOLUTION``, the state ``not_enough_data``, and the correction in
force (the one the camera stores) stays. Public as
``depz_camera_sdk.recalibration.MEASURE_EYE_WIDTH``, for a program that says so about a capture
mode before it starts one."""

__all__ = ["Correction", "MEASURE_EYE_WIDTH", "Recalibration"]


# Every public class and function names this public path as its __module__ (_public_path).
from depz_camera_sdk._public_path import publish as _publish  # noqa: E402
_publish(__name__, globals(), __all__)
del _publish
