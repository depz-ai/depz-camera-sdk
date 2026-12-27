"""Per-resolution facts about a stereo model, measured on public
benchmarks, in metres of a camera.

Every exported network is a fixed-size graph of the same weights, but a
model does not behave the same at every size: the largest disparity it
can output is a fixed number of pixels, and so is its typical error. In
metres both depend on the camera, so the catalog stores the pixel
figures and the consumer converts them with the camera's own geometry
(see :func:`working_range_m`).

The numbers come from ``tools/model_eval`` — Middlebury 2014 / 2021 and
ETH3D, 66 scenes, framed the way the pipeline frames camera input.
"""
from __future__ import annotations
from depz_camera_sdk.errors import DepzError, ErrorCode

__all__: list = []          # internal: the API is the package's __all__


from typing import Optional

# Depth is called usable up to the distance where the model's typical
# disparity error becomes this share of the disparity (= of the depth).
RANGE_ERROR_SHARE = 0.05


def working_range_m(width: int, range_factor_m: float, *,
                    max_disparity_px: Optional[float],
                    disparity_error_px: Optional[float],
                    disparity_offset_px: int = 0,
                    ) -> tuple[Optional[float], Optional[float]]:
    """``(nearest, farthest)`` usable distance in metres for a model fed
    ``width``-pixel-wide frames from a camera whose
    ``range_factor_m = focal_px · baseline_m / frame_width_px`` (the
    factor does not depend on the feed size — focal length scales with
    the frame).

    Nearest: the distance whose disparity equals the model's ceiling.
    Farthest: where the typical error reaches
    :data:`RANGE_ERROR_SHARE` of the depth, in benchmark conditions — a
    real camera adds sensor noise and compression, so read it as an
    upper bound. ``None`` where the input is unknown.

    ``width`` is the width of the WHOLE frame at the model's pixel
    density — for a region of interest its ``frame_width``, not the
    width of the region. ``disparity_offset_px`` (the pipeline control of
    that name) moves the measurable disparities from ``[0, ceiling]`` to
    ``[offset, offset + ceiling]``: the nearest distance shrinks, and the
    farthest becomes the distance of the offset itself when that is
    nearer than the accuracy limit — nothing beyond it can be measured.
    """
    fb = range_factor_m * width                       # focal·baseline, px·m
    offset = max(0, int(disparity_offset_px))
    near = fb / (max_disparity_px + offset) if max_disparity_px else None
    far = (RANGE_ERROR_SHARE * fb / disparity_error_px
           if disparity_error_px else None)
    if offset:
        cut = fb / offset
        far = cut if far is None else min(far, cut)
    return near, far


def disparity_offset_for_range(width: int, range_factor_m: float,
                               farthest_m: float) -> int:
    """The largest ``disparity_offset_px`` that still measures objects
    out to ``farthest_m`` metres, for a frame ``width`` pixels wide (see
    :func:`working_range_m`). A margin of 16 px is kept below the
    farthest object's disparity — the first pixels above the offset are
    the least accurate. Zero when the scene is too deep for an offset."""
    if farthest_m <= 0:
        raise DepzError(ErrorCode.INVALID_ARGUMENT, "farthest_m must be positive")
    disparity = range_factor_m * width / farthest_m
    return max(0, int(disparity) - 16)
