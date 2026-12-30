# SPDX-License-Identifier: Apache-2.0
"""DepthStage, the client: a depth model as a stage of :class:`~depz_camera_sdk.Pipeline`, run
by the native library (depz/depth.h ``depz_depth_stage_create``).

The stage the pipeline runs is the native one: :meth:`DepthStage._depz_native_stage` gives the
base Pipeline the library's stage (the base's ``pipeline/_extensions.native_stages``), so no
Python runs per frame. The model, the filters and disparity -> depth -> point cloud are the
library's; this class holds the reference's interface (the controls of the scope
``"stage:depth"``, the model, the region) and the kind ``depth`` of the pipeline description.
"""
from __future__ import annotations

__all__: list = []          # internal: the API is the package's __all__

from typing import TYPE_CHECKING, Any, Optional, Sequence

import numpy as np

from depz_camera_sdk import CanvasRequest, DepzError, ErrorCode, InferenceRoi, Stage, StageBuildContext, Stream
from depz_camera_sdk._controls import IntControl, StrControl
from depz_camera_sdk.pipeline.description import register_stage_kind
from depz_camera_sdk.pipeline.types import EYES

from . import _native
from .region import input_size_for_eye

if TYPE_CHECKING:
    from depz_camera_sdk.pipeline.stage import StageFrame

    from ._bases import DepthInferenceBase

_SCALE_CONTROLS = ("depth_scale", "depth_offset")
_STEREO_STREAMS = frozenset({Stream.DISPARITY, Stream.DEPTH, Stream.CLOUD})
_MONO_STREAMS = frozenset({Stream.DEPTH, Stream.CLOUD})


def _not_implemented(function: str, needs: str) -> DepzError:
    return DepzError(ErrorCode.NOT_IMPLEMENTED,
                     f"{function} is not in the client binding yet ({needs})",
                     {"function": function, "needs": needs})


def _invalid(message: str, **details: Any) -> DepzError:
    """invalid_argument with these details (the constructor's refusals: none, as the
    reference's DepthStage: contracts/sdk/pipeline_config_vectors.json depth_stage)."""
    return DepzError(ErrorCode.INVALID_ARGUMENT, message, details)


def _refuse_stereo_model(inference) -> None:
    """``model_needs_stereo`` when ``inference`` needs two eyes (the reference's check, from the
    model's facts; the library refuses the same at start)."""
    if getattr(inference, "OUTPUTS_DEPTH", False):
        return
    name = getattr(inference, "LABEL", "") or getattr(inference, "SLUG", "") or type(inference).__name__
    raise DepzError(ErrorCode.MODEL_NEEDS_STEREO,
                    f"{name} is a stereo depth model and the source has one eye",
                    {"model": getattr(inference, "SLUG", "") or type(inference).__name__})


class DepthStage(Stage):
    """A depth model as a pipeline stage: ``Pipeline(source,
    [DepthStage(build_inference(model, variant))])``. Name and kind
    ``depth``; adds the streams ``disparity`` (a stereo model), ``depth`` and
    ``cloud``.

    ``region``: run the model on a part of the rectified frame
    (:class:`~depz_camera_sdk.InferenceRoi`; :meth:`set_region` while it
    runs). ``mono_eye``: the eye a monocular model sees on a stereo camera
    (``"left"`` / ``"right"``; ``None``: left, and a replay follows the eye
    the recording was made with). ``disparity_offset_px``: a stereo model's
    disparity offset (the right eye's window moved left, so nearer objects
    come into range — and everything farther than that disparity's distance
    goes out of it). The last two are the controls of the scope
    ``"stage:depth"``; the model's own are the scope ``"inference"``, the
    filters' ``"filter:<slug>"``.

    A monocular model's depth is metres or relative
    (:attr:`~depz_camera_sdk.PipelineInfo.depth_scale_kind`);
    :meth:`fit_depth_scale` sets its scale from a few known distances,
    :meth:`reset_depth_scale` back."""

    name = "depth"
    kind = "depth"

    disparity_offset_px = IntControl(default=0, min=0, max=1024, step=1,
        label="Disparity offset", unit="px")

    mono_eye = StrControl(
        default="left", label="Eye of a mono model",
        enum_values=(("left", "Left"), ("right", "Right")))

    def __init__(self, inference: DepthInferenceBase, *, region: Optional[InferenceRoi] = None,
                 mono_eye: Optional[str] = None, disparity_offset_px: int = 0) -> None:
        if (not callable(getattr(inference, "_depz_native_inference", None))
                or not hasattr(type(inference), "max_disparity_px")):     # a depth model has it, no other
            raise _invalid("inference must be a DepthInferenceBase (build_inference(model, variant)), "
                           f"got {type(inference).__name__}")
        if region is not None and not isinstance(region, InferenceRoi):
            raise _invalid("region must be an InferenceRoi or None")
        if mono_eye is not None and mono_eye not in EYES:
            raise _invalid(f"mono_eye must be one of {EYES} or None, got {mono_eye!r}")
        if (isinstance(disparity_offset_px, bool)
                or not isinstance(disparity_offset_px, (int, np.integer))
                or disparity_offset_px < 0):
            raise _invalid("disparity_offset_px must be a whole number >= 0, "
                           f"got {disparity_offset_px!r}")
        super().__init__()
        self._inference = inference
        self._mono_source = False         # (the pipeline's source tells, at _bind)
        self._region = region
        self._native_stage = None         # depz_camera_sdk._native.Stage, made once
        self._mono_eye_pinned = mono_eye is not None
        if mono_eye is not None:
            self._store_control_raw("mono_eye", mono_eye)
        self.control_set("disparity_offset_px", int(disparity_offset_px))
        self._outputs_depth = bool(getattr(inference, "OUTPUTS_DEPTH", False))

    # ── What it is ─────────────────────────────────────────────────

    @property
    def inference(self) -> DepthInferenceBase:
        """The model this stage runs. Read its properties freely; change its
        controls through the pipeline's ``controls("inference")`` so the
        change is applied between frames."""
        return self._inference

    @property
    def region(self) -> Optional[InferenceRoi]:
        """The region of the rectified frame the model runs on; ``None``:
        the whole frame."""
        return self._region

    @property
    def filters(self) -> tuple:
        """Raises :class:`~depz_camera_sdk.DepzError` (``not_implemented``): the filter chain is not
        given as objects. Its filters and their order: :attr:`PipelineInfo.filters
        <depz_camera_sdk.PipelineInfo.filters>` (:meth:`Pipeline.info`); their controls:
        ``Pipeline.controls("filter:<slug>")``."""
        raise _not_implemented("DepthStage.filters",
                               "the filters' objects are pending removal (R11-D1): "
                               "Pipeline.controls('filter:<slug>')")

    @property
    def streams(self) -> "frozenset[Stream]":
        return _MONO_STREAMS if self._outputs_depth else _STEREO_STREAMS

    @property
    def _mono_model_on_stereo(self) -> bool:
        return self._outputs_depth and not self._mono_source

    def info(self) -> dict:
        inf = self._inference
        engine = getattr(inf, "engine_slug", None)
        if not isinstance(engine, str):
            running = inf.engine_info() if hasattr(inf, "engine_info") else None
            engine = getattr(running, "slug", None)
        size = inf.input_size
        return {"name": self.name, "kind": self.kind,
                "streams": sorted(s.value for s in self.streams),
                "parallel_runs": int(getattr(inf, "parallel_runs", 1)),
                "model": inf.SLUG, "model_label": inf.label,
                "engine": engine if isinstance(engine, str) else None,
                "input_size": [int(v) for v in size] if size else None}

    def _pipeline_info(self) -> dict:
        """The model's fields of :class:`~depz_camera_sdk.PipelineInfo` (the reference's): the
        filters are the library's standard chain (``depz_filter_slugs``, ``depz_filter_info``)."""
        from depz_camera_sdk import FilterInfo
        from depz_camera_sdk._context import address
        inf = self._inference
        info = self.info()
        # model, model_label and engine: the C info's (Pipeline.info, depz_pipeline_info), one source
        fields = {"max_disparity_px": inf.max_disparity_px,
                  "disparity_offset_verified": inf.disparity_offset_verified,
                  "roi": self._region,
                  "filters": tuple(FilterInfo(slug=f["slug"], label=f["label"] or f["slug"],
                                              operates_on=f["operates_on"])
                                   for f in _native.filter_chain(address())),
                  "mono_eye_applies": self._mono_model_on_stereo,
                  "depth_scale_kind": self.depth_scale_kind}
        if info["input_size"]:           # a model of any size (a classical matcher): the canvas's
            fields["input_size"] = tuple(info["input_size"])
        return fields

    # ── The region ─────────────────────────────────────────────────

    def set_region(self, region: Optional[InferenceRoi]) -> None:
        """Run the model on a region of the rectified frame, or on the
        whole frame again (``None``).

        Moving a region is cheap (the rectification maps are rebuilt, the
        model is not). Its SIZE in pixels is bounded by the model's input
        size — a region that does not fit raises ``DepzError`` ``invalid_argument`` and leaves
        the current one in place; to change the size build the inference
        for it (``build_inference(..., input_size=...)``,
        :func:`~depz_camera_sdk_depth.plan_region`) and a new
        pipeline. Depth, disparity, the rectified images and the point
        cloud of every later packet cover the region only; the cloud stays
        in the camera's coordinates (:attr:`FramePacket.roi` tells which part
        of the frame a packet covers). A running pipeline applies it between
        frames."""
        if region is not None and not isinstance(region, InferenceRoi):
            raise _invalid("region must be an InferenceRoi or None")
        native = self._pipeline._native if self._pipeline is not None else None
        if native is not None:
            # the library checks the region (a refusal raises; the region in force stays)
            if region is None:
                _native.pipeline_clear_roi(native._handle())
            else:
                _native.pipeline_set_roi(native._handle(), region.x, region.y, region.w, region.h,
                                         int(region.frame_width))
        self._region = region

    # ── The scale of a monocular model's depth ─────────────────────

    @property
    def depth_scale_kind(self) -> str:
        """What this stage's depth is now
        (:attr:`~depz_camera_sdk.PipelineInfo.depth_scale_kind`):
        ``"metric"`` - metres (a stereo model; a metric monocular model,
        Metric3D with the canvas's focal length) -, ``"relative"`` - right
        order, no metres (Depth Anything at its defaults; Metric3D on a
        canvas without a focal length) - or ``"user_scaled"``: a monocular
        model whose ``depth_scale`` / ``depth_offset`` are not their defaults
        (:meth:`fit_depth_scale`, or set by hand). A recording does not keep
        them: a replay starts at the defaults."""
        native = self._pipeline._native if self._pipeline is not None else None
        if native is not None:
            return str(native.info()["depth_scale_kind"])
        inf = self._inference
        if not self._outputs_depth:
            return "metric"
        if any(c.name in _SCALE_CONTROLS and inf.control_get(c.name) != c.default
               for c in inf.controls()):
            return "user_scaled"
        if inf.depth_output != "metric":
            return "relative"
        if getattr(inf, "METRIC_NEEDS_INTRINSICS", False):
            return "relative"           # no canvas yet: no focal length
        return "metric"

    def fit_depth_scale(self, points: Sequence[tuple[float, float, float]]) -> "dict[str, float]":
        """Make a monocular model's depth metres from known distances:
        ``points`` ``[(x, y, distance_m), ...]``, pixels of the last result's
        depth map (:attr:`~depz_camera_sdk.FramePacket.depth`) and the true
        distance there. A relative model (``depth_output``
        ``"relative_inverse"``) gets ``depth_scale`` and ``depth_offset`` by
        least squares in inverse depth (2 points or more, at different
        depths); a metric one a trim of ``depth_scale`` (1 point or more; the
        offset back to 0). Applied between frames like any control of the
        scope ``"inference"`` (not recorded: a replay starts at the defaults);
        :attr:`depth_scale_kind` becomes ``"user_scaled"``. Returns the
        controls set, ``{"depth_scale": s, "depth_offset": o}``.

        ``DepzError`` ``invalid_argument`` with ``details["reason"]``:
        ``stereo_model`` (a stereo model: its depth is metres from the
        calibration), ``too_few_points``, ``invalid_point``,
        ``point_outside``, ``no_depth_at_point``, ``fit_out_of_range``
        (contracts/errors.json); ``invalid_state`` before the first result.
        Nothing is changed when it refuses."""
        self._mono_model_or_refuse()
        if self._native_stage is None:
            raise DepzError(ErrorCode.INVALID_STATE, "no depth yet: fit the scale on a result")
        try:
            rows = [tuple(float(v) for v in p) for p in points]
            bad = next((i for i, row in enumerate(rows) if len(row) != 3), None)
        except (TypeError, ValueError):
            rows, bad = [], -1
        if bad is not None:
            # A point the C ABI cannot carry (not three numbers). The library's state checks
            # first, as the reference's order (invalid_state before any point): a fit of no
            # points refuses with them, or with too_few_points (nothing set either way).
            try:
                _native.depth_stage_fit_scale(self._native_stage, [])
            except DepzError as e:
                if e.code is not ErrorCode.INVALID_ARGUMENT:
                    raise
            if bad < 0:
                raise _invalid("points must be (x, y, distance_m) numbers", reason="invalid_point")
            raise _invalid(f"point {bad} must be (x, y, distance_m) with finite numbers and a distance > 0",
                           reason="invalid_point", point=bad)
        s, o = _native.depth_stage_fit_scale(self._native_stage, rows)
        return {"depth_scale": float(s), "depth_offset": float(o)}

    def reset_depth_scale(self) -> "dict[str, float]":
        """The model's ``depth_scale`` / ``depth_offset`` back to their
        defaults (:attr:`depth_scale_kind` back to ``"metric"`` /
        ``"relative"``); returns them. ``invalid_argument``
        ``stereo_model`` for a stereo model."""
        inf = self._mono_model_or_refuse()
        if self._native_stage is not None:
            s, o = _native.depth_stage_reset_scale(self._native_stage)
            return {"depth_scale": float(s), "depth_offset": float(o)}
        values = {c.name: c.default for c in inf.controls() if c.name in _SCALE_CONTROLS}
        for name, value in values.items():
            inf.control_set(name, value)
        return {name: float(inf.control_get(name)) for name in values}

    def _mono_model_or_refuse(self):
        inf = self._inference
        model = getattr(inf, "SLUG", "") or type(inf).__name__
        if not self._outputs_depth:
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                            "the depth scale is a monocular model's: a stereo model's depth is "
                            "metres from the calibration", {"reason": "stereo_model", "model": model})
        if not set(_SCALE_CONTROLS) <= {c.name for c in inf.controls()}:
            raise DepzError(ErrorCode.UNAVAILABLE, f"{model} has no depth_scale / depth_offset controls",
                            {"model": model})
        return inf

    # ── The stage interface ────────────────────────────────────────

    def control_set(self, name: str, value: Any) -> Any:
        if name == "disparity_offset_px" and self._mono_source:
            coerced = self._coerce(self._resolve_control(name), value)
            if coerced:
                raise _invalid("disparity_offset_px needs a stereo source",
                               argument="disparity_offset_px", value=int(coerced))
        applied = super().control_set(name, value)
        pipeline = self._pipeline
        if pipeline is not None and getattr(pipeline, "_native", None) is not None:
            # the library's stage keeps them in the pipeline's configuration (its scope
            # "stage:depth"): the native pipeline applies the change between frames
            pipeline.controls(f"stage:{self.name}").set(name, applied)
            if name == "mono_eye":
                self._mono_eye_pinned = True
        return applied

    def requested_canvas(self) -> Optional[CanvasRequest]:
        size = self._inference.input_size
        if not size:
            return None
        h, w = (int(v) for v in size)
        if self._mono_source:
            return CanvasRequest(w, h, ("left",), self._region, 0)
        if self._mono_model_on_stereo:
            return CanvasRequest(w, h, (self.mono_eye,), self._region, 0)
        return CanvasRequest(w, h, ("left", "right"), self._region, int(self.disparity_offset_px))

    def process(self, frame: StageFrame) -> None:
        raise DepzError(ErrorCode.INTERNAL, "the depth stage runs in the library, never per frame "
                        "in Python", {"stage": self.name})

    def warmup(self) -> None:
        self._inference.warmup()

    def abort(self) -> None:
        abort = getattr(self._inference, "abort", None)
        if abort is not None:
            abort()

    def shutdown(self, abandon: bool = False) -> None:
        self._native_stage = None
        self._inference.shutdown(abandon=abandon)

    # ── The pipeline's internal protocol ───────────────────────────

    def _depz_native_stage(self):
        """The library's stage (``depz_camera_sdk._native.Stage``) the base Pipeline puts into
        the native pipeline; made once, on the model's depz_inference
        (``inference._depz_native_inference()``: a catalog model's, or a program's own model's
        over depz_inference_create_custom)."""
        if self._native_stage is not None:
            return self._native_stage
        native = self._inference._depz_native_inference()
        if native is None:
            raise _not_implemented("DepthStage(<a model without a native inference>)",
                                   "the model's depz_inference (_depz_native_inference())")
        self._native_stage = _native.depth_stage_create(native._handle())
        return self._native_stage

    def _depz_pipeline_config(self) -> dict:
        """What the stage puts into depz_pipeline_config_t when the base Pipeline makes the
        native pipeline (the C API keeps the region, the offset and the mono eye there):
        ``mono_eye`` ``"default"`` unless the caller chose one (a replay then follows the eye
        the recording was made with, as the reference)."""
        r = self._region
        return {"roi": None if r is None else (float(r.x), float(r.y), float(r.w), float(r.h),
                                               int(r.frame_width)),
                "disparity_offset_px": int(self.disparity_offset_px),
                "mono_eye": self.mono_eye if self._mono_eye_pinned else "default"}

    def _bind(self, pipeline) -> None:
        source = pipeline.source
        mono = bool(getattr(source, "is_mono", False))
        if mono:
            _refuse_stereo_model(self._inference)
            if self.disparity_offset_px:
                raise _invalid("disparity_offset_px needs a stereo source",
                               argument="disparity_offset_px", value=int(self.disparity_offset_px))
        super()._bind(pipeline)
        self._mono_source = mono

    def _pin(self, name: str) -> None:
        # set through the pipeline's scope "stage:depth": this object says the same
        if self._pipeline is not None and getattr(self._pipeline, "_native", None) is not None:
            self._store_control_raw(name, self._pipeline.controls(f"stage:{self.name}").get(name))
        if name == "mono_eye":
            self._mono_eye_pinned = True


def _eye_size(source) -> "Optional[tuple[int, int]]":
    """``(width, height)`` of one eye of the source, from its base calibration (known before
    ``open()``, for a camera and a recording alike); ``None`` when it has none."""
    calibration = getattr(source, "base_calibration", None)
    size = getattr(calibration, "image_size", None)
    if not size:
        return None
    return int(size[0]), int(size[1])


def _build_depth_stage(spec: dict, context: StageBuildContext) -> DepthStage:
    """The kind ``depth`` of a pipeline description: the model built with ``build_inference``
    (downloaded on first use), as a stage."""
    from depz_camera_sdk_inference import build_inference
    size = spec.get("input_size")
    if size is None and spec.get("region") is None:
        eye = _eye_size(context.source)
        if eye is not None:
            size = input_size_for_eye(spec["model"], spec["variant"], eye, spec.get("engine"))
    inference = build_inference(
        spec["model"], spec["variant"], engine=spec.get("engine"),
        input_size=tuple(size) if size is not None else None,
        engine_options=spec.get("engine_options"))
    try:
        region = spec.get("region")
        return DepthStage(inference,
                          region=InferenceRoi.from_dict(region) if region is not None else None,
                          mono_eye=spec.get("mono_eye"),
                          disparity_offset_px=int(spec.get("disparity_offset_px", 0)))
    except BaseException:
        inference.shutdown(abandon=True)
        raise


register_stage_kind("depth", _build_depth_stage)
