# SPDX-License-Identifier: Apache-2.0
"""The depth models of the catalog, the client: the reference's classes
(``depz_camera_sdk_depth/models/*.py``), one per family, with their names, bases, class facts
and controls, registered under the catalog's slugs (``@register_inference``).

Two ways to have one, as in the reference:

* :func:`~depz_camera_sdk_inference.build_inference` (the usual): the native library loads the
  model on an engine (``depz_inference_create``) and returns an instance of the family's class
  that runs on it (``_from_native``): its submit is ``depz_inference_infer``, the depth stage
  takes the library's inference itself.
* the constructor: a classical matcher from its canvas size (``SgbmInference((h, w))``: the
  library's matcher at that size); a network from an engine
  (:func:`~depz_camera_sdk_inference.engines.make_engine`), run through the base's recipe
  (:mod:`._bases`, numpy) - except CREStereo Combined on a canvas of an odd side, whose half-resolution
  input needs OpenCV's resize (``not_implemented``: use ``build_inference``).

The inference package's registry loads this module through the depth package's entry point
(``depz_camera_sdk_inference.models``); ``depz_camera_sdk_depth`` imports it too.
"""
from __future__ import annotations

import math
from typing import Any, ClassVar, Optional

import numpy as np

from depz_camera_sdk._controls import FloatControl, IntControl
from depz_camera_sdk.calibration import CanvasLayout
from depz_camera_sdk.errors import DepzError, ErrorCode
from depz_camera_sdk_inference import register_inference
from depz_camera_sdk_inference.catalog import family
from depz_camera_sdk_inference.engines import EventFuture, InferenceFuture, RunningEngineInfo

from .._bases import (ClassicStereoInferenceBase, DepthInferenceBase, NeuralMonoInferenceBase,
                      NeuralStereoInferenceBase)
from .. import IMAGENET_BLOB_MEAN, IMAGENET_BLOB_SCALE   # the package defines them before it imports this

__all__ = [
    "LiteAnyStereoInference",
    "LiteAnyStereoMInference",
    "LightStereoInference",
    "CREStereoInitialInference",
    "CREStereoCombinedInference",
    "CFastFoundationStereoInference",
    "DepthAnythingV2SmallInference",
    "Metric3DV2VitSmallInference",
    "SgbmInference",
    "StereoBMInference",
]


# ── A model the native library runs ──────────────────────────────────────────────────────

def _valid_region(raw: np.ndarray, layout: CanvasLayout) -> np.ndarray:
    """The library's map of the whole canvas (disparity in canvas pixels, or depth in metres,
    already the model's postprocessing) cut to the canvas's valid region."""
    out = np.asarray(raw, dtype=np.float32)
    y, x = layout.pad_y, layout.pad_x
    return np.ascontiguousarray(out[y: y + layout.valid_h, x: x + layout.valid_w])


class _OnNative:
    """What a model loaded by the native library (``depz_inference``) does in place of its
    class's Python recipe: the library runs the model, its pre- and postprocessing and its
    controls. Mixed into a hidden subclass of each family's class (:func:`_native_class`), so
    the public class's MRO is the reference's."""

    _native_inference: Any = None
    _closed = False
    _engine_info_at_close: "Optional[RunningEngineInfo]" = None

    def _bind_native(self, native, input_size: "Optional[tuple[int, int]]",
                     engine: "Optional[str]") -> None:
        self._native_inference = native
        self._native_input_size = input_size
        self._native_engine = engine
        if not self.NEURAL and input_size is not None:
            self._canvas_h, self._canvas_w = input_size       # the classical label's
            self._matcher = None

    def _seed_control_defaults(self) -> None:
        """The library's model has its own."""

    def __getattr__(self, name: str) -> Any:
        """A control's value (``_control_<name>``, what its descriptor and ``control_get`` read)
        is the library's, which a pipeline's scope and ``fit_depth_scale`` set too: not kept here
        while the model is loaded (``depz_inference_control_get``)."""
        control = type(self)._control_index.get(name.removeprefix("_control_"))
        if control is None or name != self._control_attr(control):
            raise AttributeError(f"{type(self).__name__!r} object has no attribute {name!r}")
        return type(control.default)(self._native_inference.control_get(control.name))

    def _depz_native_inference(self):
        return self._native_inference

    def control_set(self, name: str, value: Any) -> Any:
        """The reference's coercion here, then the library's model takes the value
        (``depz_inference_control_set_number`` / ``_text``): the next run, alone or in a
        pipeline (its ``inference`` scope is this model's), runs with it."""
        coerced = self._coerce(self._resolve_control(name), value)
        if isinstance(coerced, str):
            self._native_inference.control_set_text(name, coerced)
        else:
            self._native_inference.control_set_number(name, float(coerced))
        return coerced

    @property
    def input_size(self) -> "tuple[int, int]":
        return self._native_input_size

    @property
    def label(self) -> str:
        if not self.NEURAL:
            return super().label                       # "SGBM (HxW)", the class's own
        return f"{self.SLUG} on {self._native_engine}"

    @property
    def engine_slug(self) -> "Optional[str]":
        """A network's engine slug; a classical matcher has none (the reference's classical
        classes have no ``engine_slug``: DepthStage.info's engine is None)."""
        if not self.NEURAL:
            return None
        return self._native_engine or ""

    @property
    def model_path(self) -> str:
        """The client's library keeps the file (``download_model`` fetches it): not given."""
        return ""

    @property
    def parallel_runs(self) -> int:
        info = self.engine_info()
        return info.max_concurrent_runs if info is not None else 1

    def engine_info(self) -> "Optional[RunningEngineInfo]":
        if self._closed:                 # what it ran on, read before the release
            return self._engine_info_at_close
        d = self._native_inference.engine_info()
        return None if d is None else RunningEngineInfo(**d)

    def submit(self, canvas_l: np.ndarray, canvas_r: "np.ndarray | None" = None) -> InferenceFuture:
        """One run (``depz_inference_infer``): the left canvas and, for a stereo model, the
        right one; the future holds the map of the whole canvas."""
        future = EventFuture()
        try:
            left = np.ascontiguousarray(canvas_l, dtype=np.uint8)
            right = None if self.MONO or canvas_r is None else np.ascontiguousarray(canvas_r, dtype=np.uint8)
            future.set_result(self._native_inference.infer(left, right))
        except BaseException as e:   # the future carries it, as an engine's would
            future.set_error(e)
        return future

    def preprocess(self, canvas_l, canvas_r):
        raise DepzError(ErrorCode.NOT_IMPLEMENTED,
                        "a model loaded by the native library runs its input recipe there "
                        "(submit takes the canvases)",
                        {"function": f"{type(self).__name__}.preprocess",
                         "needs": "the model's recipe in Python: construct it from an engine"})

    def postprocess(self, raw_output: np.ndarray, canvas_layout: CanvasLayout) -> np.ndarray:
        return _valid_region(raw_output, canvas_layout)

    def warmup(self) -> None:
        self._native_inference.warmup()

    def abort(self) -> None:
        """The library's run cannot be cut short; the stage stops after it."""

    def shutdown(self, abandon: bool = False) -> None:
        """Release the native model (the reference's: its engine's resources freed; a stopped
        pipeline shuts its stages' models down). Its runs and engine end once no pipeline or
        stage holds it either; using it afterwards is ``DepzError`` ``invalid_state``."""
        if self._closed:
            return
        try:
            self._engine_info_at_close = self.engine_info()
        except Exception:                # noqa: BLE001 - a model that cannot say keeps None
            self._engine_info_at_close = None
        try:
            if not abandon:                  # the last values stay readable (a hung run would hold them)
                for control in self.controls():
                    self._store_control_raw(control.name, self.control_get(control.name))
        finally:
            self._closed = True
            self._native_inference.close()

    def set_intrinsics(self, fx: float, fy: float, cx: float, cy: float) -> None:
        self._native_inference.set_intrinsics(fx, fy, cx, cy)

    def _rebuild_matcher(self) -> None:
        """The library's matcher takes each control as it is set (control_set)."""


_NATIVE_CLASSES: "dict[type, type]" = {}


def _native_class(cls: type) -> type:
    """``cls`` run by the native library: a hidden subclass with :class:`_OnNative` first, the
    same name (``type(m).__name__``) and an ``isinstance`` of ``cls``."""
    sub = _NATIVE_CLASSES.get(cls)
    if sub is None:
        sub = type(cls.__name__, (_OnNative, cls),
                   {"__module__": cls.__module__, "__qualname__": cls.__qualname__,
                    "__doc__": cls.__doc__})
        _NATIVE_CLASSES[cls] = sub
    return sub


def _from_native(cls, native) -> DepthInferenceBase:
    """An instance of the family's class over a model the library loaded (what
    :func:`~depz_camera_sdk_inference.build_inference` returns)."""
    info = native.info()
    obj = object.__new__(_native_class(cls))
    obj._bind_native(native, info["input_size"], info["engine"])
    return obj


def _family(slug: str):
    """``@register_inference(slug)`` plus the client's ``_from_native`` (a hidden attribute)."""
    register = register_inference(slug)

    def wrap(cls):
        cls._from_native = classmethod(_from_native)
        return register(cls)
    return wrap


# ── The networks ─────────────────────────────────────────────────────────────────────────

@_family("lite-any-stereo")
class LiteAnyStereoInference(NeuralStereoInferenceBase):
    """LiteAnyStereo V2 S — fast disparity stereo. Takes RGB 0..255 (the
    network normalises internally). Its variants - one per camera feed
    width, the height padded to /32 - and their measured facts are
    ``contracts/models.json``.

    The M size is :class:`LiteAnyStereoMInference` — a separate family,
    because the viewer keys the active preset card, its resolution list
    and the chosen resolution by family."""

    LABEL = "Lite Any Stereo"


@_family("lite-any-stereo-m")
class LiteAnyStereoMInference(LiteAnyStereoInference):
    """LiteAnyStereo V2 M — the same network with a deeper cost
    aggregation: about a third slower than S and clearly more accurate
    (Middlebury zero-shot Bad2.0 5.47 vs 8.87 in the paper). Same input
    and output contract as S."""

    LABEL = "Lite Any Stereo M"


@_family("lightstereo")
class LightStereoInference(NeuralStereoInferenceBase):
    """LightStereo-S — lightweight stereo (ImageNet-normalised input)."""

    LABEL = "LightStereo"
    BLOB_MEAN = IMAGENET_BLOB_MEAN
    BLOB_SCALE = IMAGENET_BLOB_SCALE


@_family("crestereo-initial")
class CREStereoInitialInference(NeuralStereoInferenceBase):
    """High-accuracy stereo (CREStereo iter2 init export)."""

    LABEL = "CREStereo Initial"
    # Raw RGB in (the base default); out comes a 2-channel flow field
    # whose channel 0 is the horizontal disparity.
    OUTPUT_CHANNEL = 0


@_family("crestereo-combined")
class CREStereoCombinedInference(NeuralStereoInferenceBase):
    """CREStereo combined-stage stereo (init + next, single graph)."""

    LABEL = "CREStereo Combined"
    # Raw RGB in (the base default); out comes a 2-channel flow field
    # whose channel 0 is the horizontal disparity.
    OUTPUT_CHANNEL = 0

    def preprocess(self,
                   canvas_l: np.ndarray, canvas_r: np.ndarray,
                   ) -> tuple[np.ndarray, ...]:
        """Four blobs: the pair at half resolution for the init stage,
        then at full resolution for the refinement stage."""
        return (self._to_blob(_half(canvas_l)), self._to_blob(_half(canvas_r)),
                self._to_blob(canvas_l), self._to_blob(canvas_r))


def _half(canvas: np.ndarray) -> np.ndarray:
    """The canvas at half its size as the reference's ``cv2.dnn.blobFromImageWithParams``
    (``size=(w // 2, h // 2)``) resizes it: OpenCV's INTER_LINEAR, which halving makes the
    mean of each 2x2 block (8-bit: rounded, its fixed point). An odd side is no halving
    (OpenCV interpolates there): not in the client."""
    img = np.asarray(canvas)
    h, w = img.shape[:2]
    if h % 2 or w % 2:
        raise DepzError(ErrorCode.NOT_IMPLEMENTED,
                        f"CREStereo Combined on a program's engine halves the canvas; {w}x{h} has "
                        "an odd side (build_inference('crestereo-combined', ...) runs it in the "
                        "library)",
                        {"function": "CREStereoCombinedInference.preprocess", "canvas": [h, w],
                         "needs": "OpenCV's INTER_LINEAR at a size that is not half"})
    blocks = img.reshape(h // 2, 2, w // 2, 2, *img.shape[2:])
    if img.dtype == np.uint8:
        total = blocks.astype(np.uint32).sum(axis=(1, 3))
        return ((total + 2) >> 2).astype(np.uint8)
    return blocks.astype(np.float32).mean(axis=(1, 3))


@_family("c-fast-foundationstereo")
class CFastFoundationStereoInference(NeuralStereoInferenceBase):
    """C-Fast-FoundationStereo — accurate stereo for NVIDIA GPUs (ImageNet-normalised input)."""

    LABEL = "C-Fast-FoundationStereo"
    BLOB_MEAN = IMAGENET_BLOB_MEAN
    BLOB_SCALE = IMAGENET_BLOB_SCALE


@_family("depth-anything-v2-small")
class DepthAnythingV2SmallInference(NeuralMonoInferenceBase):
    """Monocular relative depth via a DPT-S backbone. ImageNet-normalised
    input; the network's relative inverse depth becomes depth through
    ``1 / (depth_scale · raw + depth_offset)``, 0 beyond ``max_range``."""

    LABEL = "Depth Anything V2 Small"
    BLOB_MEAN = IMAGENET_BLOB_MEAN
    BLOB_SCALE = IMAGENET_BLOB_SCALE

    # The ONNX export has dynamic batch / H / W; 518×518 is the size the
    # network was trained at (37 patches of 14 px).
    INPUT_SIZE: ClassVar[tuple[int, int]] = (518, 518)

    # The base's two controls, redefined in the inverse domain: the
    # network's output is an affine function of the inverse depth, so
    # ``depth_scale · raw + depth_offset`` is the inverse depth in 1/m.
    # (no step grid, as the base's: a fit sets any value)
    depth_scale = FloatControl(default=1.0, label="Inverse-depth scale",
                               min=0.001, max=1000.0, unit="1/m")
    depth_offset = FloatControl(default=0.0, label="Inverse-depth offset",
                                min=-100.0, max=100.0, unit="1/m")
    # The working range: depth beyond it is invalid (0) - the far tail of
    # 1 / (scale·raw + offset) grows without bound as raw nears 0.
    max_range = FloatControl(default=float(family("depth-anything-v2-small")["max_range_m"]),
                             label="Max range", min=0.1, max=1000.0, step=0.1,
                             unit="m")

    def postprocess(self,
                    raw_output: np.ndarray,
                    canvas_layout: CanvasLayout) -> np.ndarray:
        raw = self._extract_map(raw_output, canvas_layout)
        inverse = (raw * np.float32(self.depth_scale)
                   + np.float32(self.depth_offset))
        valid = (raw > 0) & (inverse > 0)
        depth = np.zeros_like(raw)
        np.divide(np.float32(1.0), inverse, out=depth, where=valid)
        depth[depth > np.float32(self.max_range)] = 0.0
        return depth


@_family("metric3d-v2-vit-small")
class Metric3DV2VitSmallInference(NeuralMonoInferenceBase):
    """Monocular metric depth with focal-length awareness (Metric3D V2,
    ViT-S/14 backbone)."""

    LABEL = "Metric3D V2 (ViT-Small)"

    # Trimmed ONNX has dynamic H/W; pinned to 504×504 (14×36: the model's
    # internal upsampling rule rounds 518 down to 516, one stride off canvas).
    INPUT_SIZE: ClassVar[tuple[int, int]] = (504, 504)

    # The depth head of the onnx-community export (predicted_depth, normals, confidence).
    OUTPUT_NAME: ClassVar[str] = "predicted_depth"

    # Metres only with the canvas's focal length (CSTM recovery below).
    METRIC_NEEDS_INTRINSICS: ClassVar[bool] = True

    def _init_extra_state(self) -> None:
        super()._init_extra_state()
        # The CSTM-label canonical focal (canvas pixels) of the trimmed export.
        self._canonical_focal_px = 1000.0
        # Set by set_intrinsics; until then depth at the canonical focal.
        self._actual_focal_px: Optional[float] = None

    def set_intrinsics(self,
                       fx: float, fy: float,
                       cx: float, cy: float) -> None:
        # The geometric mean of fx / fy (equal for a rectified pinhole canvas).
        # NaN (a canvas without a focal length): back to the canonical
        # scale, relative depth (the stage reports it).
        fx, fy = float(fx), float(fy)
        ok = math.isfinite(fx) and math.isfinite(fy) and fx > 0 and fy > 0
        self._actual_focal_px = math.sqrt(fx * fy) if ok else None

    def postprocess(self,
                    raw_output: np.ndarray,
                    canvas_layout: CanvasLayout,
                    ) -> np.ndarray:
        depth = self._extract_map(raw_output, canvas_layout)
        # CSTM-label recovery: canonical-camera depth back to metric depth at the real focal.
        if self._actual_focal_px is not None:
            recovery = self._actual_focal_px / self._canonical_focal_px
            if recovery != 1.0:
                depth = depth * np.float32(recovery)
        return self._apply_depth_affine(depth)


# ── The classical matchers: the library's (contracts/imaging/classical_depth.json) ──────────

def _matcher_new(cls, canvas_size: "tuple[int, int]"):
    """``SgbmInference((h, w))``: the library's matcher, an instance of the hidden native
    subclass (its ``__init__`` takes the same argument)."""
    if cls in _NATIVE_CLASSES.values():
        return object.__new__(cls)
    return object.__new__(_native_class(cls))


def _matcher_init(self, canvas_size: "tuple[int, int]") -> None:
    ClassicStereoInferenceBase.__init__(self, canvas_size)       # the reference's check
    from depz_camera_sdk_inference import _calls
    from depz_camera_sdk_inference import _native as _inf_native
    variant = type(self).variants()[0].slug
    native = _inf_native.Inference.create(_calls.context(), self.SLUG, variant, None,
                                          int(self._canvas_w), int(self._canvas_h))
    self._bind_native(native, (int(self._canvas_h), int(self._canvas_w)), None)


@_family("sgbm")
class SgbmInference(ClassicStereoInferenceBase):
    """Classical Semi-Global Block Matching (cv2.StereoSGBM).

    Construction takes only the canvas size; every matcher parameter
    is a runtime control seeded from its descriptor default::

        inf = SgbmInference(canvas_size=(360, 640))
        # Tune controls at runtime via the pipeline:
        pipe.controls("inference").set("num_disparities", 128)
        pipe.controls("inference").set("block_size", 7)
    """

    LABEL = "SGBM (classical, CPU)"
    NEURAL = False

    min_disparity = IntControl(default=0, label="Min disparity",
                               min=-128, max=128, step=1, unit="px")
    num_disparities = IntControl(default=128, label="Num disparities",
                                 min=16, max=512, step=16, unit="px")
    block_size = IntControl(default=5, label="Block size",
                            min=3, max=21, step=2, unit="px")
    P1 = IntControl(default=0, label="P1 (smoothness, 0 = auto)",
                    min=0, max=4096, step=1)
    P2 = IntControl(default=0, label="P2 (smoothness, 0 = auto)",
                    min=0, max=16384, step=1)
    disp12_max_diff = IntControl(default=1,
                                 label="Disp12 max diff (-1 = off)",
                                 min=-1, max=32, step=1)
    uniqueness_ratio = IntControl(default=10, label="Uniqueness ratio",
                                  min=0, max=50, step=1, unit="%")
    speckle_window_size = IntControl(default=100,
                                     label="Speckle window size",
                                     min=0, max=400, step=1)
    speckle_range = IntControl(default=2, label="Speckle range",
                               min=0, max=32, step=1)
    pre_filter_cap = IntControl(default=63, label="Pre-filter cap",
                                min=0, max=63, step=1)
    # cv2.STEREO_SGBM_MODE_*: SGBM 0, HH 1, SGBM_3WAY 2, HH4 3
    mode = IntControl(type="enum", default=2,
                      label="Algorithm mode",
                      enum_values=((0, "SGBM"), (1, "HH"), (2, "SGBM_3WAY"), (3, "HH4")))

    def __init__(self, canvas_size: "tuple[int, int]") -> None:
        _matcher_init(self, canvas_size)

    __new__ = _matcher_new

    @property
    def label(self) -> str:
        return f"SGBM ({self._canvas_h}x{self._canvas_w})"


@_family("stereo-bm")
class StereoBMInference(ClassicStereoInferenceBase):
    """Classical block matching (cv2.StereoBM).

    Construction takes only the canvas size; every matcher parameter
    is a runtime control seeded from its descriptor default::

        inf = StereoBMInference(canvas_size=(360, 640))
        pipe.controls("inference").set("num_disparities", 96)
        pipe.controls("inference").set("block_size", 9)"""

    LABEL = "StereoBM (classical, CPU, fastest)"
    NEURAL = False

    min_disparity = IntControl(default=0, label="Min disparity",
                               min=-128, max=128, step=1, unit="px")
    num_disparities = IntControl(default=96, label="Num disparities",
                                 min=16, max=512, step=16, unit="px")
    block_size = IntControl(default=9, label="Block size",
                            min=5, max=51, step=2, unit="px")
    # cv2.STEREO_BM_PREFILTER_*: NORMALIZED_RESPONSE 0, XSOBEL 1
    pre_filter_type = IntControl(type="enum", default=1, label="Pre-filter type",
                                 enum_values=((0, "NORMALIZED_RESPONSE"), (1, "XSOBEL")))
    pre_filter_size = IntControl(default=9, label="Pre-filter size",
                                 min=5, max=51, step=2, unit="px")
    pre_filter_cap = IntControl(default=31, label="Pre-filter cap",
                                min=1, max=63, step=1)
    texture_threshold = IntControl(default=10,
                                   label="Texture threshold",
                                   min=0, max=2000, step=1)
    uniqueness_ratio = IntControl(default=15, label="Uniqueness ratio",
                                  min=0, max=50, step=1, unit="%")
    speckle_window_size = IntControl(default=100,
                                     label="Speckle window size",
                                     min=0, max=400, step=1)
    speckle_range = IntControl(default=2, label="Speckle range",
                               min=0, max=32, step=1)
    disp12_max_diff = IntControl(default=-1,
                                 label="Disp12 max diff (-1 = off)",
                                 min=-1, max=32, step=1)

    def __init__(self, canvas_size: "tuple[int, int]") -> None:
        _matcher_init(self, canvas_size)

    __new__ = _matcher_new

    @property
    def label(self) -> str:
        return f"StereoBM ({self._canvas_h}x{self._canvas_w})"

