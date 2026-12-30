# SPDX-License-Identifier: Apache-2.0
"""The depth models' base classes for a program's own model, the client: the reference's
``depz_camera_sdk_depth/models/base.py`` with its names, semantics and messages.

A subclass is a program's own model; the native depth stage runs it through the inference
package's own-model adapter (``depz_camera_sdk_inference._extensions``,
``depz_inference_create_custom``) like a catalog model. The catalog's own networks are the
native library's (``build_inference``); their classes are not in the client (R11-D1).

Differences from the reference: no OpenCV. The input blob is the same arithmetic in numpy
(BGR -> RGB, ``(x - BLOB_MEAN) * BLOB_SCALE`` in float32, NCHW), identical to
``cv2.dnn.blobFromImageWithParams`` with :meth:`NeuralInferenceBase.make_blob_params`;
``make_blob_params`` needs OpenCV (``blob_params`` is ``None`` without it). The classical scaffold
converts to grey with ``cv2.COLOR_BGR2GRAY``'s fixed-point weights; its matcher is the
subclass's own (an OpenCV matcher brings OpenCV with it).

Hierarchy::

    depz_camera_sdk_inference.InferenceBase
    └── DepthInferenceBase
        ├── NeuralInferenceBase
        │   ├── NeuralStereoInferenceBase
        │   └── NeuralMonoInferenceBase
        └── ClassicStereoInferenceBase
"""
from __future__ import annotations

import dataclasses
import time
from abc import abstractmethod
from typing import TYPE_CHECKING, Any, ClassVar, Optional

import numpy as np

from depz_camera_sdk._controls import BoolControl, FloatControl
from depz_camera_sdk.calibration import CanvasLayout
from depz_camera_sdk.errors import DepzError, ErrorCode
from depz_camera_sdk_inference import InferenceBase
from depz_camera_sdk_inference.engines import (EventFuture, InferenceEngine, InferenceFuture,
                                               RunningEngineInfo)

from ._records import StereoPairOutput

if TYPE_CHECKING:
    import cv2

__all__ = [
    "DepthInferenceBase",
    "NeuralInferenceBase",
    "NeuralStereoInferenceBase",
    "NeuralMonoInferenceBase",
    "ClassicStereoInferenceBase",
]

# Raw RGB in [0, 255] - for exports that normalise inside the graph.
_RAW_BLOB_MEAN = (0.0, 0.0, 0.0, 0.0)
_RAW_BLOB_SCALE = (1.0, 1.0, 1.0, 0.0)


def _bgr_to_gray(bgr: np.ndarray) -> np.ndarray:
    """``cv2.cvtColor(bgr, cv2.COLOR_BGR2GRAY)``: Y = 0.299 R + 0.587 G + 0.114 B with its
    fixed-point weights (15 bits, rounded)."""
    b = bgr[..., 0].astype(np.uint32)
    g = bgr[..., 1].astype(np.uint32)
    r = bgr[..., 2].astype(np.uint32)
    return ((b * 3735 + g * 19235 + r * 9798 + 16384) >> 15).astype(np.uint8)


class DepthInferenceBase(InferenceBase):
    """A depth model: stereo disparity or monocular depth, neural or
    classical — what :class:`~depz_camera_sdk_depth.DepthStage` runs.

    Lifecycle (driven by the depth stage), on top of
    :class:`~depz_camera_sdk_inference.InferenceBase`'s:
      - per frame: the stage calls :meth:`submit` with the rectified
        canvas pair, polls the returned :class:`InferenceFuture`, then
        calls :meth:`postprocess` on the raw output.

    Controls:
      - :meth:`controls` returns the static descriptor list — drives UI
        introspection and the default :meth:`set` clamp logic (inherited
        from the base SDK's ``ControlOwner``).
      - :meth:`set(name, value)` mutates one control. Default impl
        coerces + clamps via the descriptor and stores via setattr.
        Subclasses override to add side effects (e.g. SGBM rebuilds
        its matcher when controls change) — call ``super().set(...)``
        first."""

    # When True, ``postprocess`` returns metric-ish depth (HxW float32 metres); stereo
    # backends leave it False and emit disparity in canvas pixels.
    OUTPUTS_DEPTH: ClassVar[bool] = False

    # A program's own model, outside the catalog, declares its disparity ceiling (input
    # pixels; None: none or not known) and whether disparity_offset_px was measured with it.
    MAX_DISPARITY_PX: ClassVar["float | None"] = None
    DISPARITY_OFFSET_VERIFIED: ClassVar[bool] = False
    # What the depth is (the catalog's ``depth_output``; a program's own model
    # declares it here): "metric" - metres - or "relative_inverse" - an affine
    # function of the inverse depth (up to scale and shift).
    DEPTH_OUTPUT: ClassVar[str] = "metric"
    # A metric model whose depth is metres only with the canvas's focal length
    # (:meth:`set_intrinsics`; Metric3D). Without one its depth is relative and
    # the depth stage says so (PipelineInfo.depth_scale_kind "relative").
    METRIC_NEEDS_INTRINSICS: ClassVar[bool] = False

    @classmethod
    def _catalog_fact(cls, key: str, own):
        from depz_camera_sdk_inference.catalog import family
        entry = family(cls.SLUG) if cls.SLUG else None
        return entry[key] if entry is not None else own

    @property
    def max_disparity_px(self) -> "float | None":
        """The model's disparity ceiling in input pixels (the catalog's
        ``max_disparity_px``; :attr:`MAX_DISPARITY_PX` for a model outside
        it); objects nearer than the matching distance come out wrong."""
        value = self._catalog_fact("max_disparity_px", self.MAX_DISPARITY_PX)
        return float(value) if value is not None else None

    @property
    def depth_output(self) -> str:
        """What the model's depth is: ``"metric"`` or ``"relative_inverse"``
        (the catalog's ``depth_output``; :attr:`DEPTH_OUTPUT` for a model
        outside it)."""
        return str(self._catalog_fact("depth_output", self.DEPTH_OUTPUT))

    @property
    def disparity_offset_verified(self) -> bool:
        """Whether a disparity offset was measured to work with this model
        (the catalog's ``disparity_offset_verified``;
        :attr:`DISPARITY_OFFSET_VERIFIED` for a model outside it)."""
        return bool(self._catalog_fact("disparity_offset_verified",
                                       self.DISPARITY_OFFSET_VERIFIED))

    @abstractmethod
    def submit(self,
               canvas_l: np.ndarray,
               canvas_r: np.ndarray) -> InferenceFuture:
        """Submit one inference. Sync backends wrap the result in a
        pre-completed :class:`EventFuture` so the worker's polling
        loop is uniform."""

    @abstractmethod
    def postprocess(self,
                    raw_output: np.ndarray,
                    canvas_layout: CanvasLayout) -> np.ndarray:
        """Raw inference output → 2D disparity in canvas pixels
        (``valid_h × valid_w`` float32, sliced to the unpadded region
        of the canvas)."""

    def set_intrinsics(self,
                       fx: float, fy: float,
                       cx: float, cy: float) -> None:
        """Push canvas-space intrinsics to the inference. Default
        no-op — most backends don't need them (classical matchers,
        relative-depth nets, stereo nets that already consume a
        rectified pair).

        Called by the stage whenever the canvas remap is rebuilt
        (start, calibration update, fit-mode change). Focus-aware
        monocular metric-depth networks (Metric3D) override to remember
        them and scale their output to metric depth. On a
        wide-angle camera's view window without a projection matrix
        (cylinder, sphere, stereographic) ``fx`` / ``fy`` are its pixels per
        radian at the centre (the focal length of a pinhole with the same
        angular resolution there) and ``cx`` / ``cy`` its centre. All four are NaN when the canvas has no focal length at
        all: forget the previous ones."""

    def _depz_postprocess(self, raw_output, canvas_layout: CanvasLayout) -> np.ndarray:
        """What the own-model adapter calls on a raw output (the reference's
        ``Postprocessor.process`` step 1): a network that ran twice for the
        left-right check (:class:`StereoPairOutput`) is checked on whole
        canvases; any other output goes to :meth:`postprocess`."""
        if isinstance(raw_output, StereoPairOutput):
            return _checked_disparity(self, raw_output, canvas_layout)
        return self.postprocess(raw_output, canvas_layout)


def _checked_disparity(inference: DepthInferenceBase,
                       pair: StereoPairOutput,
                       layout: CanvasLayout) -> np.ndarray:
    """Left-right check (the reference's postprocess._checked_disparity):
    disparity of the valid region with the pixels the two passes disagree
    on set to 0."""
    canvas_h, canvas_w = inference.input_size
    whole = dataclasses.replace(layout, valid_w=canvas_w, valid_h=canvas_h,
                                pad_x=0, pad_y=0)
    left = inference.postprocess(pair.left, whole)
    # The second pass ran on the mirrored pair, so its map is the right
    # eye's disparity, mirrored.
    right = inference.postprocess(pair.mirrored, whole)[:, ::-1]
    keep = _left_right_consistent(left, right, pair.tolerance_px)
    left = np.where(keep, left, np.float32(0.0)).astype(np.float32, copy=False)
    y, x = layout.pad_y, layout.pad_x
    return np.ascontiguousarray(
        left[y: y + layout.valid_h, x: x + layout.valid_w])


def _left_right_consistent(left: np.ndarray, right: np.ndarray,
                           tolerance_px: float = 1.0) -> np.ndarray:
    """Boolean map: the left-eye disparity agrees with the right eye's (the
    reference's postprocess.left_right_consistent). ``right`` read at
    ``x - left[y, x]`` as ``cv2.remap`` reads it (INTER_LINEAR: the position
    in 1/32 px, the two neighbours of the row weighted; outside the canvas
    -1e6, which fails)."""
    h, w = left.shape
    r = np.ascontiguousarray(right, dtype=np.float32)
    xs = np.arange(w, dtype=np.float32)[None, :] - left.astype(np.float32, copy=False)
    q = np.rint(xs * np.float32(32)).astype(np.int64)
    x0 = q >> 5
    a = (q & 31).astype(np.float32) / np.float32(32)
    rows = np.broadcast_to(np.arange(h)[:, None], (h, w))
    border = np.float32(-1e6)

    def at(xi):
        inside = (xi >= 0) & (xi < w)
        return np.where(inside, r[rows, np.clip(xi, 0, w - 1)], border)

    seen = at(x0) * (np.float32(1) - a) + at(x0 + 1) * a
    return np.abs(seen - left) <= np.float32(tolerance_px)


class NeuralInferenceBase(DepthInferenceBase):
    """Engine + the pre/post-processing every network shares. Subclassed
    by :class:`NeuralStereoInferenceBase` (two eyes in, disparity out)
    and :class:`NeuralMonoInferenceBase` (one eye in, depth out), which
    supply default :meth:`preprocess` / :meth:`postprocess`. A concrete
    network class (under ``models/``) normally only sets class
    attributes — :attr:`BLOB_MEAN` / :attr:`BLOB_SCALE`,
    :attr:`OUTPUT_CHANNEL`, :attr:`INPUT_SIZE`, :attr:`OUTPUT_NAME` —
    and overrides a method only where its network really differs."""

    OUTPUTS_DEPTH: ClassVar[bool] = False

    # blob = (RGB - BLOB_MEAN) * BLOB_SCALE per channel (4-tuples: R, G, B, unused).
    BLOB_MEAN: ClassVar[tuple] = _RAW_BLOB_MEAN
    BLOB_SCALE: ClassVar[tuple] = _RAW_BLOB_SCALE

    # Which channel of a (1, C, H, W) output is the map; None: a single map that squeezes to 2-D.
    OUTPUT_CHANNEL: ClassVar["int | None"] = None

    def __init__(self, engine: InferenceEngine) -> None:
        """Bind to a pre-built engine (already loaded with its model file)."""
        self._engine: InferenceEngine = engine
        try:
            self.blob_params = self.make_blob_params()
            """The ``cv2.dnn.Image2BlobParams`` this instance converts a BGR
            canvas with — see :meth:`make_blob_params` (``None`` without OpenCV)."""
        except ImportError:
            self.blob_params = None
        self._init_extra_state()

    @classmethod
    def make_blob_params(cls) -> cv2.dnn.Image2BlobParams:
        """The network's input recipe as ``cv2.dnn.Image2BlobParams``:
        BGR uint8 HxWx3 → RGB, ``(x - BLOB_MEAN) * BLOB_SCALE``, NCHW
        float32, no resize. A classmethod so tools can preprocess for a
        network without building an engine:
        ``cv2.dnn.blobFromImageWithParams(img, cls.make_blob_params())``."""
        import cv2
        return cv2.dnn.Image2BlobParams(
            scalefactor=cls.BLOB_SCALE,
            size=(0, 0),
            mean=cls.BLOB_MEAN,
            swapRB=True,
            ddepth=cv2.CV_32F,
        )

    def _init_extra_state(self) -> None:
        """Subclass hook, called at the end of ``__init__``. Default: nothing."""

    def _to_blob(self, canvas: np.ndarray) -> np.ndarray:
        """One BGR canvas → the network's NCHW float32 input blob."""
        mean = np.asarray(self.BLOB_MEAN[:3], dtype=np.float32)
        scale = np.asarray(self.BLOB_SCALE[:3], dtype=np.float32)
        rgb = np.asarray(canvas)[..., 2::-1].astype(np.float32)
        blob = (rgb - mean) * scale
        return np.ascontiguousarray(blob.transpose(2, 0, 1)[None])

    def _extract_map(self, raw_output: np.ndarray,
                     canvas_layout: CanvasLayout) -> np.ndarray:
        """Raw engine output → the 2-D float32 map of the canvas's valid
        region: pick :attr:`OUTPUT_CHANNEL` (or squeeze), check it is
        2-D, cast, crop the letterbox padding away."""
        arr = np.asarray(raw_output)
        channel = self.OUTPUT_CHANNEL
        if channel is None:
            out = np.squeeze(arr)
            if out.ndim != 2:
                raise DepzError(
                    ErrorCode.INTERNAL,
                    f"model output shape {tuple(arr.shape)} does not yield "
                    f"a 2D map after squeeze (got {tuple(out.shape)})",
                    {"shape": list(arr.shape)})
        else:
            if arr.ndim != 4 or arr.shape[0] != 1 or arr.shape[1] <= channel:
                raise DepzError(
                    ErrorCode.INTERNAL,
                    f"{self.SLUG} expects raw output shape (1, C, H, W) "
                    f"with C > {channel}; got {tuple(arr.shape)}",
                    {"inference": self.SLUG, "shape": list(arr.shape),
                     "channel": channel})
            out = arr[0, channel]
        if out.dtype != np.float32:
            out = out.astype(np.float32, copy=False)
        y, x = canvas_layout.pad_y, canvas_layout.pad_x
        h, w = canvas_layout.valid_h, canvas_layout.valid_w
        return np.ascontiguousarray(out[y: y + h, x: x + w])

    @property
    def engine_slug(self) -> str:
        """Engine slug (e.g. ``"openvino-CPU"``). Read from the engine
        instance, which :func:`make_engine` stamps at construction."""
        return self._engine.slug

    @property
    def model_path(self) -> str:
        """Resolved absolute path of the .onnx file."""
        return self._engine.model_path

    @property
    def input_size(self) -> tuple[int, int]:
        return self._engine.input_size

    @property
    def label(self) -> str:
        return f"{self.SLUG} on {self._engine.slug}"

    @property
    def parallel_runs(self) -> int:
        runs = getattr(self._engine, "parallel_runs", 1)
        return runs if isinstance(runs, int) and not isinstance(runs, bool) and runs >= 1 else 1

    def engine_info(self) -> "Optional[RunningEngineInfo]":
        info = getattr(self._engine, "engine_info", None)
        if callable(info):
            got = info()
            if isinstance(got, RunningEngineInfo):
                return got
        return RunningEngineInfo(slug=getattr(self._engine, "slug", "") or "")

    def warmup(self) -> None:
        self._engine.warmup()

    def abort(self) -> None:
        self._engine.abort()

    def shutdown(self, abandon: bool = False) -> None:
        self._engine.shutdown(abandon=abandon)

    @abstractmethod
    def preprocess(self,
                   canvas_l: np.ndarray,
                   canvas_r: "np.ndarray | None",
                   ) -> tuple[np.ndarray, ...]:
        """BGR canvas pair (uint8 HxWx3) → engine input blobs.

        Returns NCHW float32 blobs in the order the model declares
        its inputs. The stereo / mono bases implement the usual
        ``(left, right)`` / ``(left,)``; multi-stage networks (CREStereo
        combined: 4 blobs) override."""

    @abstractmethod
    def postprocess(self,
                    raw_output: np.ndarray,
                    canvas_layout: CanvasLayout) -> np.ndarray:
        """Raw engine output → 2D map in canvas pixels
        (``valid_h × valid_w`` float32, sliced to the unpadded region
        of the canvas). Stereo subclasses return disparity; mono
        subclasses return depth (or relative depth)."""

    def submit(self,
               canvas_l: np.ndarray,
               canvas_r: "np.ndarray | None") -> InferenceFuture:
        blobs = self.preprocess(canvas_l, canvas_r)
        return self._engine.submit(*blobs)


class _PairFuture(InferenceFuture):
    """Two engine runs presented as one inference."""

    def __init__(self, first: InferenceFuture, second: InferenceFuture,
                 tolerance_px: float) -> None:
        self._first, self._second = first, second
        self._tolerance_px = tolerance_px

    def done(self) -> bool:
        return self._first.done() and self._second.done()

    def wait(self, timeout: Optional[float] = None) -> bool:
        if timeout is None:
            return self._first.wait() and self._second.wait()
        deadline = time.monotonic() + timeout
        if not self._first.wait(timeout):
            return False
        return self._second.wait(max(0.0, deadline - time.monotonic()))

    def result(self) -> StereoPairOutput:
        return StereoPairOutput(self._first.result(), self._second.result(),
                                self._tolerance_px)


class NeuralStereoInferenceBase(NeuralInferenceBase):
    """Stereo (disparity) inference backed by an ONNX/OpenVINO engine.

    Defaults: both eyes go through the class's blob recipe
    (:attr:`BLOB_MEAN` / :attr:`BLOB_SCALE`) into a two-input network;
    the output map, cropped to the valid canvas region, is the
    disparity in canvas pixels. The catalog's networks (``lightstereo``,
    ``crestereo-initial``, …) set class attributes and override only what differs.

    Controls: ``consistency_check`` — the left-right check. The network
    runs a second time on the mirrored pair and every pixel the two
    passes disagree on (by more than ``consistency_tolerance`` pixels)
    is dropped. It costs a second inference per frame and removes most
    wrong pixels together with everything one eye cannot see: on
    Middlebury crops 77–95 % of the wrong pixels and 12–25 % of the
    correct ones."""

    OUTPUTS_DEPTH = False

    consistency_check = BoolControl(
        default=False, label="Left-right check (2 passes)")
    consistency_tolerance = FloatControl(default=1.0, min=0.25, max=8.0, step=0.25,
        label="Left-right tolerance", unit="px")

    def _init_extra_state(self) -> None:
        self._seed_control_defaults()

    def submit(self,
               canvas_l: np.ndarray,
               canvas_r: "np.ndarray | None") -> InferenceFuture:
        if not self.consistency_check or canvas_r is None:
            return super().submit(canvas_l, canvas_r)
        first = self._engine.submit(*self.preprocess(canvas_l, canvas_r))
        second = self._engine.submit(*self.preprocess(
            np.ascontiguousarray(canvas_r[:, ::-1]),
            np.ascontiguousarray(canvas_l[:, ::-1])))
        return _PairFuture(first, second, float(self.consistency_tolerance))

    def preprocess(self,
                   canvas_l: np.ndarray,
                   canvas_r: "np.ndarray | None",
                   ) -> tuple[np.ndarray, ...]:
        return self._to_blob(canvas_l), self._to_blob(canvas_r)

    def postprocess(self,
                    raw_output: np.ndarray,
                    canvas_layout: CanvasLayout) -> np.ndarray:
        return self._extract_map(raw_output, canvas_layout)


class NeuralMonoInferenceBase(NeuralInferenceBase):
    """Monocular-depth base.

    Defaults: the left eye goes through the class's blob recipe into a
    single-input network (the right canvas is ignored — ``None`` on the
    mono pipeline path); the output map, cropped to the valid canvas
    region and passed through the depth affine, is the depth.

    The two controls ``depth_scale`` and ``depth_offset`` apply
    ``scale·raw + offset`` (defaults 1.0 / 0.0 — a no-op). Tune them
    once you know one reference distance."""

    OUTPUTS_DEPTH = True
    MONO = True

    # No step grid: a fit (DepthStage.fit_depth_scale) sets any value.
    depth_scale = FloatControl(default=1.0, label="Depth scale",
                            min=0.001, max=1000.0)
    depth_offset = FloatControl(default=0.0, label="Depth offset",
                             min=-100.0, max=100.0, unit="m")

    def _init_extra_state(self) -> None:
        self._seed_control_defaults()

    def preprocess(self,
                   canvas_l: np.ndarray,
                   canvas_r: "np.ndarray | None",
                   ) -> tuple[np.ndarray, ...]:
        return (self._to_blob(canvas_l),)

    def postprocess(self,
                    raw_output: np.ndarray,
                    canvas_layout: CanvasLayout) -> np.ndarray:
        return self._apply_depth_affine(
            self._extract_map(raw_output, canvas_layout))

    def _apply_depth_affine(self, depth: np.ndarray) -> np.ndarray:
        """Apply ``scale·depth + offset`` if either control differs from default."""
        if self.depth_scale != 1.0 or self.depth_offset != 0.0:
            depth = (depth * np.float32(self.depth_scale)
                     + np.float32(self.depth_offset))
            depth = np.ascontiguousarray(depth, dtype=np.float32)
        return depth


class ClassicStereoInferenceBase(DepthInferenceBase):
    """Common scaffolding for OpenCV block matchers
    (:class:`SgbmInference`, :class:`StereoBMInference`).

    Subclasses implement :meth:`_rebuild_matcher` (build / re-build
    the cv2 matcher from the current attribute values) and
    :meth:`controls` (the runtime control descriptor list). Everything
    else — fixed canvas size, grayscale conversion, sync future,
    int16-to-pixel cast, postprocess crop, set() rebuild trigger —
    is shared here."""

    def __init__(self, canvas_size: "tuple[int, int]") -> None:
        if (len(canvas_size) != 2
                or any(not isinstance(v, int) or v <= 0
                       for v in canvas_size)):
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                f"canvas_size must be (H, W) of positive ints; "
                f"got {canvas_size!r}")
        self._canvas_h, self._canvas_w = canvas_size
        self._seed_control_defaults()
        self._matcher = None    # type: ignore[assignment]

    @property
    def input_size(self) -> tuple[int, int]:
        return self._canvas_h, self._canvas_w

    def submit(self,
               canvas_l: np.ndarray,
               canvas_r: np.ndarray) -> InferenceFuture:
        gray_l = _bgr_to_gray(canvas_l)
        gray_r = _bgr_to_gray(canvas_r)
        assert self._matcher is not None
        # CV_16S scaled by 16; the /16 cast is postprocess's, as a neural backend's raw output.
        raw = self._matcher.compute(gray_l, gray_r)
        fut = EventFuture()
        fut.set_result(raw)
        return fut

    def postprocess(self,
                    raw_output: np.ndarray,
                    canvas_layout: CanvasLayout) -> np.ndarray:
        # Everything below the search range (the matcher's "no match") is invalid (0).
        floor = int(getattr(self, "min_disparity", 0)) * 16
        disp = np.where(raw_output < floor, 0, raw_output).astype(np.float32) / 16.0
        if disp.ndim != 2:
            raise DepzError(
                ErrorCode.INTERNAL,
                f"{type(self).__name__} output must be 2D, "
                f"got shape {disp.shape}", {"shape": list(disp.shape)})
        y, x = canvas_layout.pad_y, canvas_layout.pad_x
        h, w = canvas_layout.valid_h, canvas_layout.valid_w
        return np.ascontiguousarray(disp[y: y + h, x: x + w])

    def control_set(self, name: str, value: Any) -> Any:
        # A value the matcher refuses is refused here: the previous value and matcher stay.
        previous = self.control_get(name)
        applied = super().control_set(name, value)
        try:
            self._rebuild_matcher()
        except Exception as exc:  # the matcher's own errors (cv2.error, ...)
            if not isinstance(exc, (DepzError, TypeError, ValueError)) and \
                    type(exc).__module__.split(".")[0] != "cv2":
                raise
            self._store_control_raw(name, previous)
            raise DepzError(
                ErrorCode.INVALID_ARGUMENT,
                f"{type(self).__name__}: control {name!r} = {applied!r} "
                f"refused by the matcher ({exc}); kept {previous!r}",
                {"control": name, "value": applied, "kept": previous}) from exc
        return applied

    def _rebuild_matcher(self) -> None:
        """Build / rebuild the matcher from the current attribute values. Called once at the
        end of the subclass's __init__ and after every control mutation."""
        raise DepzError(ErrorCode.NOT_IMPLEMENTED, f"{type(self).__name__} does not implement _rebuild_matcher()")
