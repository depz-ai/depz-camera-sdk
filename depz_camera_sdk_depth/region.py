# SPDX-License-Identifier: Apache-2.0
"""The region of interest, the client: :func:`plan_region` over the native region plan
(depz/depth.h ``depz_plan_region``), its :class:`RegionPlan` and :class:`RegionStatus` (the
reference's ``depz_camera_sdk_depth/region.py``). Every calibration shows a region: a
wide-angle one a part of its view window.
"""
from __future__ import annotations

__all__: list = []          # internal: the API is the package's __all__

from collections.abc import Mapping
from dataclasses import dataclass
from enum import IntEnum
from typing import Any, Optional

from depz_camera_sdk import InferenceRoi

from . import _native


class RegionStatus(IntEnum):
    """What a region plan made of the rectangle (:attr:`RegionPlan.status`). The ids are
    frozen (``contracts/region/region_status.json``; C: ``depz_region_status``)."""

    SUPPORTED = 0
    """The plan holds: a region and its model input, or the whole frame (no rectangle)."""
    # 1 is retired (refused_wide_angle, last produced by 0.3.4): never reused.
    NO_SMALLER_SIZE = 2
    """The model runs only at listed sizes and none is smaller than the whole frame's: the
    whole frame."""
    NO_INPUT_SIZE = 3
    """The model declares no input size (no density to plan the region at): the whole frame."""


@dataclass(frozen=True)
class RegionPlan:
    """The result of :func:`plan_region`: what a pipeline is built with to run the model on a
    region (C: ``depz_region_plan_t``)."""

    status: RegionStatus
    """What the plan made of the rectangle; every status but ``SUPPORTED`` means the whole
    frame."""
    region: "Optional[InferenceRoi]"
    """The region to run (``DepthStage(region=...)``); ``None``: the whole frame."""
    model_input: "Optional[tuple[int, int]]"
    """The model input ``(H, W)`` to build the model at (``build_inference(...,
    input_size=...)``); ``None``: the variant's own."""


def _fractions(roi: Any) -> "tuple[float, float, float, float]":
    if isinstance(roi, InferenceRoi):
        return roi.x, roi.y, roi.w, roi.h
    if isinstance(roi, Mapping):
        return tuple(float(roi[k]) for k in ("x", "y", "w", "h"))
    x, y, w, h = roi
    return float(x), float(y), float(w), float(h)


def region_limits() -> dict:
    """The region size limits (pixels at the model's density) and the margin rule."""
    from depz_camera_sdk_inference import RegionLimits
    lim = RegionLimits()
    return {"min_w": lim.min_width, "min_h": lim.min_height,
            "good_w": lim.good_width, "good_h": lim.good_height,
            "multiple": lim.input_multiple,
            "margin_max": lim.left_margin_max_px, "margin_share": lim.left_margin_share}


def input_size_for_eye(model: str, variant: str, eye_size: "tuple[int, int]",
                       engine: Optional[str] = None) -> "Optional[tuple[int, int]]":
    """The model input ``(H, W)`` to build ``variant`` with for the whole frame of a camera whose
    eye is ``eye_size`` ``(width, height)`` - pass it as ``input_size`` to
    :func:`~depz_camera_sdk_inference.build_inference`; ``None`` = the variant's own size.

    The catalog's sizes are landscape (wider than high), like the eyes of most cameras: for a
    landscape (or square) eye the answer is ``None``. A portrait eye - a camera with turned
    sensors, a Varius V, delivers 720x1280 eyes - gets a portrait input of the same pixel count:
    the variant's size turned (640x384 -> 384x640) where the model takes any size
    (``input_size_support`` ``"any"``: classical matchers, networks with a free-size file on an
    engine that pins it). A model that runs only at listed sizes takes the nearest listed
    portrait size; without one it keeps its own landscape size, into which the portrait frame is
    fitted with bars on both sides (valid, at a lower pixel density)."""
    return plan_region(None, inference=model, variant=variant, eye_size=eye_size,
                       engine=engine).model_input


def plan_region(roi, *, inference: str, variant: str, eye_size: "tuple[int, int]",
                engine: Optional[str] = None,
                full_size: "Optional[tuple[int, int]]" = None,
                ) -> RegionPlan:
    """What a pipeline is built with to run the model on a region (a :class:`RegionPlan`):
    the region, the model input that holds it, and what the plan made of the rectangle.

    ``roi``: ``{x, y, w, h}`` (or a 4-tuple, or an :class:`InferenceRoi`), fractions of the
    rectified frame; ``None`` for the whole frame. ``inference`` / ``variant``: the model
    (``models.json`` slug and variant); ``engine``: its engine slug (``None``: the engine
    :func:`~depz_camera_sdk_inference.build_inference` would take for the variant on this host);
    ``eye_size``: ``(width, height)`` of one camera eye - only its aspect ratio matters.
    ``full_size``: the model input ``(H, W)`` the whole frame runs at (the density of the
    region); ``None``: the whole frame's own (the variant's size, turned for portrait eyes).

    ``roi=None``: the whole frame - ``region`` ``None``, ``model_input`` the variant's own size
    (``None``) or the portrait one for a portrait eye (one call gives the model input for the
    whole frame and a region alike). A rectangle: ``region`` and the ``model_input`` that holds
    it - ``DepthStage(model, region=plan.region)`` with a model built at ``plan.model_input``
    (``build_inference(..., input_size=plan.model_input)``) runs the region - unless the plan
    refuses it (``region`` ``None``, the whole frame):

    * :attr:`RegionStatus.NO_SMALLER_SIZE`: the model runs only at listed sizes, none smaller
      than the whole frame's; ``model_input`` ``None``;
    * :attr:`RegionStatus.NO_INPUT_SIZE`: the model declares no input size; ``model_input``
      ``None``."""
    from depz_camera_sdk import _context
    rect = None if roi is None else _fractions(roi)
    full = None if full_size is None else (int(full_size[0]), int(full_size[1]))
    status, region, model_input = _native.plan_region(
        _context.address(), inference, variant, engine, int(eye_size[0]), int(eye_size[1]),
        rect, full)
    if region is not None:
        x, y, w, h, frame_width = region
        region = InferenceRoi(x=x, y=y, w=w, h=h, frame_width=frame_width)
    return RegionPlan(RegionStatus(status), region,
                      None if model_input is None else (int(model_input[0]), int(model_input[1])))
