"""The scale of a monocular model's depth, fitted to known distances
(:meth:`~depz_camera_sdk_depth.DepthStage.fit_depth_scale`).

The fit reads the model's depth map of the last result (before the
filters) at a few pixels whose true distance the caller knows, and gives
the model's two controls ``depth_scale`` / ``depth_offset`` that make the
depth there metres:

- a ``"relative_inverse"`` model (Depth Anything: ``depth = 1 / (s·raw + o)``):
  the raw value of each pixel is recovered from its depth and the controls
  in force, ``raw = (1/depth - o) / s``, and ``s, o`` are the least squares
  fit of ``s·raw + o = 1/distance`` (at least 2 points at different depths);
- a ``"metric"`` model (Metric3D: ``depth = s·m + o``): the depth at the
  default controls is ``m = (depth - o) / s`` and the fit is a trim of the
  scale alone, the least squares ``s = Σ m·d / Σ m²`` (one point is
  enough), the offset back to 0.

Pure and deterministic (float64): the native SDK computes the same,
checked by ``contracts/neural-depth/scale_fit_vectors.json``
(``tools/native/make_scale_fit_vectors.py``).

A point is ``(x, y, distance_m)``: ``x``, ``y`` pixel coordinates of the
depth map (:attr:`~depz_camera_sdk.FramePacket.depth`, the canvas's
valid region; a pixel's centre is its integer coordinate, so a point is
in the pixel ``floor(x + 0.5), floor(y + 0.5)``) and the true distance
along the model's depth, metres. The refusals are ``DepzError``
``invalid_argument`` with ``details["reason"]`` (contracts/errors.json):
``too_few_points``, ``invalid_point``, ``point_outside``,
``no_depth_at_point`` (``details["point"]``: its index), ``fit_out_of_range``.
"""

__all__: list = []          # internal: the API is DepthStage's


import math
from typing import Sequence

import numpy as np

from depz_camera_sdk import DepzError, ErrorCode

DEPTH_OUTPUTS = ("metric", "relative_inverse")

# Two points whose raw values differ by less than this fraction of their mean are one point.
_DISTINCT = 1e-6


def _refuse(reason: str, message: str, **details) -> DepzError:
    return DepzError(ErrorCode.INVALID_ARGUMENT, message, {"reason": reason, **details})


def _pixel(value: float) -> int:
    return int(math.floor(value + 0.5))


def depth_at_points(depth: np.ndarray, points: Sequence) -> "list[tuple[float, float]]":
    """``[(depth at the point, distance_m), ...]``: each point's pixel of the
    depth map ``(H, W)``. Refuses a malformed point, one outside the map and
    one where the map has no depth (0 or not finite)."""
    try:
        rows = [tuple(float(v) for v in p) for p in points]
    except (TypeError, ValueError):
        raise _refuse("invalid_point", "points must be (x, y, distance_m) numbers") from None
    h, w = int(depth.shape[0]), int(depth.shape[1])
    out = []
    for i, row in enumerate(rows):
        if len(row) != 3 or not all(math.isfinite(v) for v in row) or row[2] <= 0:
            raise _refuse("invalid_point", f"point {i} must be (x, y, distance_m) with finite numbers "
                          "and a distance > 0", point=i)
        x, y, d = row
        px, py = _pixel(x), _pixel(y)
        if not (0 <= px < w and 0 <= py < h):
            raise _refuse("point_outside", f"point {i} ({x}, {y}) is outside the depth map ({w}x{h})",
                          point=i, width=w, height=h)
        value = float(depth[py, px])
        if not (math.isfinite(value) and value > 0):
            raise _refuse("no_depth_at_point", f"the depth map has no depth at point {i} ({x}, {y})",
                          point=i)
        out.append((value, d))
    return out


def fit_scale(depth_output: str, samples: "Sequence[tuple[float, float]]",
              scale: float, offset: float,
              scale_range: "tuple[float, float]",
              offset_range: "tuple[float, float]") -> "tuple[float, float]":
    """``(depth_scale, depth_offset)`` from ``samples`` ``[(depth, distance_m), ...]``:
    each pixel's depth as the model gave it with the controls ``scale`` /
    ``offset`` in force, and its true distance (module text). A result outside
    the controls' ranges (``(min, max)``; a scale <= 0: the distances contradict
    the model's order) is refused, ``fit_out_of_range``."""
    if depth_output not in DEPTH_OUTPUTS:
        raise DepzError(ErrorCode.INVALID_ARGUMENT, f"depth_output must be one of {DEPTH_OUTPUTS}",
                        {"depth_output": str(depth_output)})
    scale, offset = float(scale), float(offset)
    if depth_output == "relative_inverse":
        if len(samples) < 2:
            raise _refuse("too_few_points", "a relative model's scale needs at least 2 points",
                          needed=2, given=len(samples))
        raw = np.array([(1.0 / v - offset) / scale for v, _ in samples], dtype=np.float64)
        target = np.array([1.0 / d for _, d in samples], dtype=np.float64)
        mean_raw = float(raw.mean())
        spread = float(((raw - mean_raw) ** 2).mean())
        if not spread > (_DISTINCT * abs(mean_raw)) ** 2:
            raise _refuse("too_few_points", "the points are all at the same depth of the model: "
                          "at least 2 points at different depths are needed", needed=2, given=len(samples))
        new_scale = float(((raw - mean_raw) * (target - target.mean())).mean()) / spread
        new_offset = float(target.mean()) - new_scale * mean_raw
    else:
        if len(samples) < 1:
            raise _refuse("too_few_points", "the scale needs at least 1 point", needed=1, given=0)
        base = np.array([(v - offset) / scale for v, _ in samples], dtype=np.float64)
        dist = np.array([d for _, d in samples], dtype=np.float64)
        if not (base > 0).all():
            raise _refuse("no_depth_at_point", "the model's depth without the offset is not positive "
                          "at a point", point=int(np.argmin(base > 0)))
        new_scale = float((base * dist).sum() / (base * base).sum())
        new_offset = 0.0
    lo, hi = (float(v) for v in scale_range)
    olo, ohi = (float(v) for v in offset_range)
    if not (math.isfinite(new_scale) and math.isfinite(new_offset)
            and lo <= new_scale <= hi and olo <= new_offset <= ohi):
        raise _refuse("fit_out_of_range", "the fitted depth_scale / depth_offset is outside the "
                      "controls' ranges: the distances do not fit the model's depth",
                      depth_scale=new_scale if math.isfinite(new_scale) else None,
                      depth_offset=new_offset if math.isfinite(new_offset) else None)
    return new_scale, new_offset
