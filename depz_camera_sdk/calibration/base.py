# SPDX-License-Identifier: Apache-2.0
"""The calibration's base class and records (the reference's calibration.base)."""
from __future__ import annotations

import enum
import functools
import json
import math
from abc import ABC, abstractmethod
from dataclasses import dataclass
from typing import Any, ClassVar, Optional

import numpy  # the text of EyeRectification's annotations: test_client_surface compares it with the reference's numpy.ndarray
import numpy as np

from .. import _native
from .._controls import ControlOwner, StrControl
from ..errors import DepzError, ErrorCode

__all__: list = []          # internal: the API is the package's __all__

# OpenCV's border modes (cv2.BORDER_CONSTANT, cv2.BORDER_REPLICATE): what remap puts
# where a canvas pixel has no source pixel.
_BORDER_CONSTANT = 0
_BORDER_REPLICATE = 1

# a disparity at or below it is no match (the reference's; the library has its own, geometry/depth.hpp)
DISPARITY_VALID_PX = 0.1


@dataclass(frozen=True, eq=False)
class EyeRectification:
    """A raw eye and its rectification (:meth:`Calibration.eye_rectification`): K, D, R, P as OpenCV
    names them, row major; ``width`` x ``height``: the raw eye they hold for."""
    K: numpy.ndarray   # 3 x 3
    D: numpy.ndarray   # 8: k1 k2 p1 p2 k3 k4 k5 k6
    R: numpy.ndarray   # 3 x 3
    P: numpy.ndarray   # 3 x 4
    width: int
    height: int


class LensModel(str, enum.Enum):
    """The lens model of a calibration (:attr:`Calibration.lens_model`; a ``str``, so it
    compares with its value). The same names as ``contracts/calibration/lens_models.json``,
    the calibration programs' solver and the storage schemes."""

    OPENCV5 = "opencv5"
    """OpenCV pinhole with k1, k2, p1, p2, k3 (k4, k5, k6 are 0 in every eye)."""
    OPENCV8 = "opencv8"
    """OpenCV pinhole with k1, k2, p1, p2, k3, k4, k5, k6 (the rational model)."""
    KB4 = "kb4"
    """OpenCV fisheye: Kannala-Brandt with k1 ... k4 (cv2.fisheye)."""
    EUCM = "eucm"
    """The Enhanced Unified Camera Model (alpha, beta)."""
    SPLINED = "splined"
    """mrcal's splined stereographic model."""

    def __str__(self) -> str:
        return self.value


@dataclass(frozen=True)
class CanvasLayout:
    """Geometry of the rectified eye inside the model's fixed-size canvas.

    Produced by :meth:`Calibration._compute_canvas_remap`. The model
    sees a `canvas_w × canvas_h` image, but only ``valid_w × valid_h``
    of it is real rectified content; the rest is letterbox padding (or,
    in ``crop`` mode, off-canvas content the rectifier didn't draw).
    Postprocess slices the disparity back to that valid region so
    downstream stages don't see padding."""

    scale: float
    """Raw-eye → canvas pixel ratio (multiplicative). Scales focal
    length and principal point when projecting to canvas coords."""
    valid_w: int
    """Width in canvas pixels of the unpadded rectified region."""
    valid_h: int
    """Height in canvas pixels of the unpadded rectified region."""
    pad_x: int
    """Left edge (column) of the valid region inside the canvas — the
    width of the left padding strip in fit-with-padding mode (zero in
    fill-with-cropping, where the content fills the canvas)."""
    pad_y: int
    """Top edge (row) of the valid region inside the canvas — the
    height of the top padding strip in fit-with-padding mode (zero in
    fill-with-cropping)."""
    eye_h: int
    """Original sensor height in pixels (before rectification)."""
    eye_w: int
    """Original sensor width in pixels (before rectification)."""
    frame_x: int = 0
    """Column of the valid region's left edge inside the WHOLE rectified
    frame at this scale. Zero unless the canvas shows a region of
    interest (:class:`InferenceRoi`)."""
    frame_y: int = 0
    """Row of the valid region's top edge inside the whole rectified
    frame at this scale."""
    frame_w: int = 0
    """Width of the whole rectified frame at this scale, in pixels.
    Zero when the canvas shows the whole frame (then it is ``valid_w``)."""
    frame_h: int = 0
    """Height of the whole rectified frame at this scale. Zero when the
    canvas shows the whole frame."""
    right_shift_px: int = 0
    """How many pixels the right eye's window is moved to the left of
    the left eye's. The network then sees every disparity reduced by
    this amount, so the true disparity is its output plus this value
    (see ``disparity_offset_px`` on :class:`~depz_camera_sdk_depth.DepthStage`)."""
    eye: str = "left"
    """The eye whose rectified frame a monocular depth model sees and
    its depth and point cloud are in: ``"left"`` (always, for a stereo
    model) or ``"right"`` (``mono_eye`` on :class:`~depz_camera_sdk_depth.DepthStage`)."""

    @property
    def roi(self) -> "Optional[tuple[float, float, float, float]]":
        """The region of the rectified frame the valid area covers, as
        ``(x, y, w, h)`` fractions of the frame; ``None`` when it is the
        whole frame."""
        if not self.frame_w or not self.frame_h:
            return None
        return (self.frame_x / self.frame_w, self.frame_y / self.frame_h,
                self.valid_w / self.frame_w, self.valid_h / self.frame_h)


@dataclass(frozen=True)
class InferenceRoi:
    """A region of the rectified frame the depth model runs on instead
    of the whole frame.

    ``x, y, w, h`` are fractions of the rectified frame (origin top
    left). ``frame_width`` is the pixel density: the width in pixels the
    WHOLE frame would have at the scale the region is fed to the model —
    the same number as the width of a full-frame model size. A region
    of ``w = 0.5`` at ``frame_width = 1280`` is 640 model pixels wide,
    exactly as detailed as the same part of a 1280-wide full frame.

    The model's input (the canvas) must be at least as large as the
    region in pixels; what is left over is filled with the real scene
    around the region — to its left first, where a stereo network finds
    the matches for the region's left edge — and cut off again after
    inference. :func:`depz_camera_sdk_depth.plan_region` gives
    the canvas for a region."""

    x: float
    y: float
    w: float
    h: float
    frame_width: int

    def __post_init__(self) -> None:
        for name in ("x", "y", "w", "h"):
            v = float(getattr(self, name))
            if not math.isfinite(v):
                raise DepzError(ErrorCode.INVALID_ARGUMENT, f"InferenceRoi.{name} must be a number")
            object.__setattr__(self, name, v)
        object.__setattr__(self, "frame_width", int(self.frame_width))
        if self.w <= 0 or self.h <= 0:
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "InferenceRoi: w and h must be positive")
        if (self.x < 0 or self.y < 0
                or self.x + self.w > 1 + 1e-6 or self.y + self.h > 1 + 1e-6):
            raise DepzError(
                ErrorCode.INVALID_ARGUMENT,
                "InferenceRoi must lie inside the frame: 0 ≤ x, y and "
                f"x + w ≤ 1, y + h ≤ 1 (got {self.x}, {self.y}, {self.w}, {self.h})")
        if self.frame_width < 32:
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "InferenceRoi.frame_width must be at least 32")

    def pixel_rect(self, frame_h: int) -> "tuple[int, int, int, int]":
        """``(x, y, w, h)`` in pixels of a frame ``frame_width`` wide and
        ``frame_h`` high, clipped to it."""
        fw, fh = self.frame_width, int(frame_h)
        x = min(max(int(round(self.x * fw)), 0), fw - 1)
        y = min(max(int(round(self.y * fh)), 0), fh - 1)
        w = min(max(int(round(self.w * fw)), 1), fw - x)
        h = min(max(int(round(self.h * fh)), 1), fh - y)
        return x, y, w, h

    def to_dict(self) -> dict:
        return {"x": self.x, "y": self.y, "w": self.w, "h": self.h, "frame_width": self.frame_width}

    @classmethod
    def from_dict(cls, d: "dict | InferenceRoi | None") -> "Optional[InferenceRoi]":
        """Build from :meth:`to_dict` output; ``None`` stays ``None``."""
        if d is None or isinstance(d, InferenceRoi):
            return d
        return cls(x=d["x"], y=d["y"], w=d["w"], h=d["h"], frame_width=d["frame_width"])


_LAYOUT_FIELDS = ("scale", "valid_w", "valid_h", "pad_x", "pad_y", "eye_h", "eye_w", "frame_x", "frame_y",
                  "frame_w", "frame_h", "right_shift_px", "eye")


_CANVAS_FIT_MODES = ("fit-with-padding-middle", "fit-with-padding-upper-left", "fill-with-cropping")


class Calibration(ABC, ControlOwner):
    """Calibration: rectifier + canvas-fit remap + depth/cloud projection.

    Supports both stereo (two-camera) and mono (single-camera) wire
    payloads — see :attr:`is_stereo`. On the mono path the right-eye
    fields and extrinsics stay ``None`` and the depth projection is
    expected to come from a monocular depth inference rather than from
    :meth:`disparity_to_depth`.

    Concrete subclasses register a stable :attr:`POLYMORPHIC_NAME`
    (the cereal lens-model identifier) and declare their own
    lens-specific controls (``rectify_alpha``, FoVs, ...) as typed control
    class attributes. The shared :attr:`canvas_fit_mode` control lives
    here on the base, so every subclass inherits it.

    Runtime params follow the same descriptor pattern as
    :class:`~depz_camera_sdk_depth.filters.Filter` and
    :class:`~depz_camera_sdk_depth.DepthInferenceBase` — each is a
    :class:`~depz_camera_sdk._controls.Control` (with kind / min / max / step /
    enum_values / unit / label). :meth:`control_set` (ControlOwner contract,
    overridden here) coerces + stores via the descriptor and triggers
    :meth:`_compute_rectification` (or canvas remap invalidation, for
    ``canvas_fit_mode``). Subclasses override only when they need
    sentinel handling or other special semantics.

    All subclasses share the persistence shape, dispatch, canvas-fit
    math, and depth-projection math — that all lives on this base."""

    _CANVAS_BORDER_MODE = _BORDER_CONSTANT
    _POLYMORPHIC_NAME: ClassVar[str] = ""
    _LENS_MODEL: ClassVar[Optional[LensModel]] = None
    _SUPPORTS_VIEW: ClassVar[bool] = False   # a view window (the wide-angle models; the reference's flag)
    _LENS_MODELS: ClassVar["tuple[str, ...]"] = ()  # the lens_model values it reads (register_calibration)

    canvas_fit_mode = StrControl(
        default="fit-with-padding-middle", label="Canvas fit mode",
        enum_values=tuple((m, m) for m in _CANVAS_FIT_MODES))

    def __init__(self, *, canvas_fit_mode: "str | None" = None) -> None:
        self._seed_control_defaults()
        if canvas_fit_mode is not None:
            if canvas_fit_mode not in _CANVAS_FIT_MODES:
                raise DepzError(ErrorCode.INVALID_ARGUMENT,
                                f"canvas_fit_mode must be one of {_CANVAS_FIT_MODES}, "
                                f"got {canvas_fit_mode!r}")
            self._store_control_raw("canvas_fit_mode", canvas_fit_mode)
        # the reference's attribute: ``(width, height)`` of the eye the calibration is for
        self.image_size: "Optional[tuple[int, int]]" = None
        self._native: "Optional[_native.Calibration]" = None
        self._info: dict = {}
        self._layout: "Optional[dict]" = None
        self._bufs: "list[Optional[np.ndarray]]" = [None, None]
        self._read_only = False      # a packet's (FramePacket.calibration), as the reference's snapshot
        self._picture_rows = None    # a packet's: its pixels -> the captured rows (pipeline/_point_time.py)

    # ── the native value ──────────────────────────────────────────────

    @classmethod
    def _of_native(cls, native: "_native.Calibration", *, read_only: bool = False) -> "Calibration":
        """The lens model's class over a calibration the library made; ``read_only``: a packet's,
        which refuses every change (INVALID_STATE), as the reference's snapshot."""
        if not isinstance(native, _native.Calibration):
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                            "a Calibration comes from the SDK (from_json, a camera, a pipeline), got "
                            f"{type(native).__name__}")
        obj = _class_of(native.info()["lens_model"])()
        obj._take(native)
        obj._read_only = read_only
        return obj

    def _check_mutable(self) -> None:
        if self._read_only:
            raise DepzError(ErrorCode.INVALID_STATE,
                            "a packet's calibration is read-only (the one its frame was rectified "
                            "with); change the pipeline's calibration instead")

    def _take(self, native: "_native.Calibration") -> None:
        self._native = native
        self._info = native.info()
        self.image_size = (int(self._info["image_width"]), int(self._info["image_height"]))
        self._layout = native.canvas_layout()
        self._bufs = [None, None]
        index = type(self)._control_index
        for d in native.controls():      # the values, where the reference keeps them
            if d["name"] in index:
                self._store_control_raw(d["name"], d["value"])

    # ── pickling ──────────────────────────────────────────────────────
    # The reference's Calibration pickles (a packet crosses a multiprocessing queue with its
    # calibration: the viewer's pipeline host, 0.6.1); the library's value is no Python object,
    # so it travels as what makes it again (_native_state) and is made again on arrival.

    def __getstate__(self) -> dict:
        state = self.__dict__.copy()
        native = state.pop("_native", None)
        state["_bufs"] = [None, None]                    # scratch, as the reference's _packet_copy
        state["_native_state"] = None if native is None else _native_state(native, self._layout)
        return state

    def __setstate__(self, state: dict) -> None:
        state = dict(state)
        native_state = state.pop("_native_state", None)
        self.__dict__.update(state)
        self._native = None
        if native_state is not None:
            self._take(_native_of_state(native_state))

    def _handle(self) -> "_native.Calibration":
        if self._native is None:
            raise DepzError(ErrorCode.INVALID_STATE, f"{type(self).__name__} has no calibration loaded")
        return self._native

    # The reference's hooks of its own geometry (the lens model's distortion block, the
    # rectification): the library does both here. The concrete classes have them, as the
    # reference's, so that only those can be made.

    @abstractmethod
    def _extract_distortion(self, cam: dict) -> np.ndarray:
        """Read distortion coefficients from a camera's ``parameters`` block."""

    @abstractmethod
    def _distortion_params_dict(self, D: np.ndarray) -> dict:
        """The ``parameters`` block of distortion coefficients."""

    @abstractmethod
    def _compute_rectification(self) -> None:
        """Make the rectification again from the controls' values."""

    def _library_geometry(self) -> None:
        """The concrete classes' :meth:`_compute_rectification`: the library's calibration
        made again with the controls' values (nothing before one is loaded)."""
        if self._native is None:
            return
        native = self._native
        current = {d["name"]: d["value"] for d in native.controls()}
        for c in self.controls():
            value = self.control_get(c.name)
            if current.get(c.name) != value:
                native = native.with_control(c.name, value)
        if native is not self._native:
            self._take(native)

    def _library_distortion(self) -> Any:
        """The concrete classes' distortion hooks: the library reads and writes the lens
        model's distortion block (internal, never called by the client)."""
        raise DepzError(ErrorCode.NOT_IMPLEMENTED,
                        f"{type(self).__name__}: the library reads and writes the lens model's distortion")

    # ── reading and writing ───────────────────────────────────────────

    @classmethod
    def from_json(cls, text: "str | bytes") -> "Calibration":
        """Read a calibration from the SDK's calibration JSON
        (``contracts/calibration/sdk_json.md``, schema ``sdk_json.schema.json``):
        ``{"cameras": [...], <controls>}`` with one camera (mono) or two
        (stereo: left, then right), the lens model named by the first
        camera's ``polymorphic_name``. Called on :class:`Calibration` it
        picks the class of that lens model; on a lens model's class it reads
        that model only.

        Raises :class:`~depz_camera_sdk.DepzError` ``calibration_malformed``
        for text that is not such a calibration."""
        if isinstance(text, (bytes, bytearray)):
            try:
                text = bytes(text).decode("utf-8")
            except UnicodeDecodeError as e:
                raise DepzError(ErrorCode.CALIBRATION_MALFORMED, f"the calibration is not JSON: {e}") from e
        if not isinstance(text, str):
            raise DepzError(ErrorCode.CALIBRATION_MALFORMED, "the calibration is not JSON: not text")
        native = _native.Calibration.from_json(text)
        impl = _class_of(native.info()["lens_model"])
        if cls is not Calibration and not issubclass(impl, cls):
            raise DepzError(ErrorCode.CALIBRATION_MALFORMED,
                            f"not a {cls.__name__} calibration: its lens model is {native.info()['lens_model']}")
        return impl._of_native(native)

    @classmethod
    def _from_dict(cls, d: dict) -> "Calibration":
        return cls.from_json(json.dumps(d))

    def _load(self, data: dict) -> None:
        """Load the calibration of a cereal-shaped dict into this object: the control
        values the dict has, and this object's for those it has not (the reference's
        ``_populate``)."""
        native = _native.Calibration.from_json(json.dumps(data))
        if type(self) is not Calibration and _class_of(native.info()["lens_model"]) is not type(self):
            raise DepzError(ErrorCode.CALIBRATION_MALFORMED, f"not a {type(self).__name__} calibration",
                            {"lens_model": native.info()["lens_model"]})
        current = {d["name"]: d["value"] for d in native.controls()}
        for c in self.controls():
            if c.name not in data and current.get(c.name) != self.control_get(c.name):
                native = native.with_control(c.name, self.control_get(c.name))
        self._take(native)

    def to_json(self) -> str:
        """This calibration as the SDK's calibration JSON (what
        :meth:`from_json` reads back): the controls, then ``cameras``."""
        return self._handle().to_json()

    def _to_dict(self) -> dict:
        return json.loads(self.to_json())

    def rescaled(self, width: int, height: int) -> "Calibration":
        """A new calibration for frames of ``width`` x ``height`` per eye,
        the same aspect ratio as :attr:`image_size`: fx, fy times
        s = width / image width, cx' = (cx + 0.5) * s - 0.5 (cy alike: pixel
        centres at whole coordinates); the distortion, the rotation and the
        translation do not change. This calibration is not changed.

        Raises :class:`~depz_camera_sdk.DepzError` ``invalid_argument`` when
        the aspect ratio differs."""
        return type(self)._of_native(self._handle().rescaled(int(width), int(height)))

    def _adapt_to_resolution(self, eye_w: int, eye_h: int) -> None:
        self._check_mutable()
        self._take(self._handle().rescaled(int(eye_w), int(eye_h)))

    # ── what it is ────────────────────────────────────────────────────

    @property
    def lens_model(self) -> LensModel:
        """The lens model of this calibration (:class:`LensModel`). An OpenCV
        calibration whose k4, k5, k6 are exactly 0 in every eye is
        :attr:`LensModel.OPENCV5` (the storage codec's rule), any other
        :attr:`LensModel.OPENCV8`."""
        return LensModel(self._info["lens_model"])

    @property
    def is_stereo(self) -> bool:
        """True when the calibration was built from two cameras (left +
        right, baseline + transform). False for a single-camera (mono)
        calibration — no right-eye intrinsics, no baseline. Mono
        pipelines route depth from the inference instead of computing
        it via :meth:`disparity_to_depth`."""
        return bool(self._info.get("is_stereo", False))   # not loaded: no right eye (the reference's)

    @property
    def baseline_m(self) -> float:
        """The distance between the rectified eyes (m); 0 for a mono calibration."""
        return float(self._info.get("baseline_m", 0.0))   # the C ABI's; not loaded: 0 (the reference's)

    @property
    def focal_native_px(self) -> float:
        return float(self._info["focal_native_px"])

    def eye_rectification(self, eye: str = "left") -> "EyeRectification":
        """An eye of a pinhole calibration (OpenCV5 / OpenCV8) as OpenCV names its calibration,
        at the calibration's image size: ``K`` the raw eye's camera matrix, ``D`` its
        k1 k2 p1 p2 k3 k4 k5 k6, ``R`` the rotation that rectifies it and ``P`` its rectified
        projection (cv2.stereoRectify's R1 / P1, R2 / P2; mono: identity and K | 0).
        ``cv2.initUndistortRectifyMap(K, D, R, P, size)`` rectifies the raw eye at the raw size;
        the canvas's own projection (scaled, padded) replaces ``P`` for the canvas.
        The canvas's remap of an OpenCV calibration repeats the eye's edge pixels where the canvas
        reaches past them (``cv2.BORDER_REPLICATE``; C: ``depz_canvas_layout_t.is_border_replicate``):
        remap with that border to get the packet's rectified images exactly.
        A wide-angle lens has no such model: :class:`DepzError` UNAVAILABLE; the right eye of a
        mono calibration: INVALID_ARGUMENT."""
        code = {"left": 1, "right": 2}.get(eye, -1) if isinstance(eye, str) else -1   # -1: no eye (0 would be the left)
        r = self._handle().eye_rectification(code)
        return EyeRectification(K=r["K"], D=r["D"], R=r["R"], P=r["P"], width=r["width"], height=r["height"])

    def range_factor_m(self, rectify_alpha: Optional[float] = None) -> Optional[float]:
        """``focal · baseline / frame width`` in metres — the one number that turns a stereo
        model's pixel limits into distances at any frame size (the focal length scales with the
        frame): ``depth = range_factor_m · frame_width / disparity``; at a
        model's largest and smallest usable disparity, the nearest and farthest usable distance.

        The focal length is the RECTIFIED one, which depends on ``rectify_alpha``: given, the
        factor a pipeline rectifying with that value will have (``-1``: automatic); ``None``: as
        this calibration is set. This calibration is not changed. ``None`` for a mono
        calibration or one without a usable geometry."""
        try:
            if not self.is_stereo:
                return None
            info = self._info
            if rectify_alpha is not None:
                info = self._handle().with_control("rectify_alpha", float(rectify_alpha)).info()
            factor = info["range_factor_m"]
        except Exception:  # noqa: BLE001 - the reference's: no usable geometry is None
            return None
        return None if factor is None else float(factor)

    # ── the controls ──────────────────────────────────────────────────
    # controls(), control_get() and controls_to_dict() are ControlOwner's: the descriptors
    # and the values kept in _control_<name>.

    def control_set(self, key: str, value: Any) -> Any:
        """Update one named runtime control and rebuild geometry. Same
        side-effect-on-control_set pattern as :class:`Filter` /
        :class:`~depz_camera_sdk_depth.DepthInferenceBase` — base impl coerces and stores, this
        override layers on the geometry rebuild.

        Side-effect dispatch: :meth:`_compute_rectification` for numeric
        controls, canvas-state invalidation for ``canvas_fit_mode`` (caller
        rebuilds the remap separately, since canvas size also varies).

        Subclasses override only when they need special semantics
        (sentinels, cross-control constraints) — call ``super().control_set``
        for the unaffected branches.

        A packet's calibration (:attr:`FramePacket.calibration`) is read-only:
        :class:`DepzError` INVALID_STATE."""
        self._check_mutable()
        self._resolve_control(key)                       # not_found, as the reference's
        if self._native is None:
            return ControlOwner.control_set(self, key, value)
        self._take(self._native.with_control(key, value))   # invalid_argument: unchanged
        return self.control_get(key)

    def _set_canvas_fit_mode(self, mode: str) -> None:
        self._check_mutable()
        if mode not in _CANVAS_FIT_MODES:
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                            f"canvas_fit_mode must be one of {_CANVAS_FIT_MODES}, got {mode!r}")
        if self._native is None:
            self._store_control_raw("canvas_fit_mode", mode)
        else:
            self._take(self._native.with_control("canvas_fit_mode", mode))

    # ── the canvas ────────────────────────────────────────────────────

    def _prepare_canvas(self, *, eye_size: "Optional[tuple[int, int]]", canvas_size: "tuple[int, int]",
                        roi: "Optional[InferenceRoi]" = None, right_shift_px: int = 0,
                        eye: str = "left") -> Optional[np.ndarray]:
        """Ready to rectify the camera's eyes (``eye_size``; ``None``: the calibration's
        own) onto a ``canvas_size`` canvas; the canvas projection of ``eye`` (3 x 4) or
        ``None`` (a wide-angle camera's view window)."""
        self._check_mutable()
        if eye_size is not None:
            self._adapt_to_resolution(int(eye_size[0]), int(eye_size[1]))
        self._compute_canvas_remap(int(canvas_size[0]), int(canvas_size[1]), roi=roi,
                                   right_shift_px=int(right_shift_px), eye=eye)
        return self._P_eye_canvas

    def _compute_canvas_remap(self, canvas_w: int, canvas_h: int, *, roi: "Optional[InferenceRoi]" = None,
                              right_shift_px: int = 0, eye: str = "left") -> None:
        self._check_mutable()
        roi = InferenceRoi.from_dict(roi)
        r = None if roi is None else (roi.x, roi.y, roi.w, roi.h, roi.frame_width)
        native = self._handle().with_canvas(int(canvas_w), int(canvas_h), roi=r,
                                            right_shift_px=int(right_shift_px), eye=eye)
        self._take(native)

    def view_coverage(self, h_fov_deg: float, width: int, height: int, *,
                      azimuth_deg: float = 0.0, elevation_deg: float = 0.0) -> "Optional[float]":
        """The ``coverage`` (0 to 1) of the view window that is ``h_fov_deg`` degrees across
        (through its centre, at ``azimuth_deg`` / ``elevation_deg``) on a canvas of
        ``width`` x ``height``: the largest window not wider than that, in the default
        projection. 1.0 when even the lens's whole field is not wider; ``None`` for a
        pinhole calibration, which has no view window. Raises ``INVALID_ARGUMENT`` for an
        angle that is not a positive number or a canvas of no pixels."""
        return _native.calibration_view_coverage(self._handle(), float(h_fov_deg), int(width), int(height),
                                                 float(azimuth_deg), float(elevation_deg))

    def view_direction_of_raw(self, x: float, y: float, *,
                              eye: str = "left") -> "Optional[tuple[float, float]]":
        """``(azimuth_deg, elevation_deg)`` of the view window pointed at what the raw
        pixel ``(x, y)`` of ``eye`` (``"left"`` or ``"right"``) sees: the inverse of the lens
        model (NaN, NaN where it sees nothing). What a click on the raw frame turns the
        window to (:class:`~depz_camera_sdk.ViewRequest`'s ``azimuth_deg`` /
        ``elevation_deg``). ``None`` for a pinhole calibration, which has no view window.
        Raises ``INVALID_ARGUMENT`` for a coordinate that is not a finite number, an eye
        that is neither, or the right eye of a mono calibration."""
        for name, v in (("x", x), ("y", y)):
            if isinstance(v, bool) or not isinstance(v, (int, float, np.integer, np.floating)):
                raise DepzError(ErrorCode.INVALID_ARGUMENT, f"{name} must be a finite number")
        if eye not in ("left", "right"):
            raise DepzError(ErrorCode.INVALID_ARGUMENT, f"eye must be 'left' or 'right', not {eye!r}")
        return _native.calibration_view_direction_of_raw(self._handle(), float(x), float(y),
                                                         1 if eye == "left" else 2)

    @property
    def _view_geometry(self):
        """The view window of the canvas (:class:`~depz_camera_sdk.ViewGeometry`;
        ``depz_calibration_view``, its mask and outline), or ``None``: a pinhole
        calibration, or no canvas yet. The reference's attribute."""
        if self._native is None or self._layout is None:
            return None
        from .view import ViewGeometry
        record = _native.calibration_view(self._native)
        return None if record is None else ViewGeometry._of_record(record)

    @property
    def _canvas_layout(self) -> "Optional[CanvasLayout]":
        if self._layout is None:
            return None
        return CanvasLayout(**{k: self._layout[k] for k in _LAYOUT_FIELDS})

    @property
    def _focal_canvas_px(self) -> float:
        v = float(self._info["focal_canvas_px"])
        return 0.0 if math.isnan(v) else v

    def _projection(self, eye: str) -> Optional[np.ndarray]:
        if self._layout is None:
            return None
        return self._handle().canvas_projection(eye)

    @property
    def _P_left_canvas(self) -> Optional[np.ndarray]:
        return self._projection("left")

    @property
    def _P_right_canvas(self) -> Optional[np.ndarray]:
        return self._projection("right") if self.is_stereo else None

    @property
    def _P_eye_canvas(self) -> Optional[np.ndarray]:
        return self._projection("default")

    @property
    def _canvas_maps(self) -> "Optional[tuple]":
        """The fixed-point maps (CV_16SC2 + CV_16UC1) of each eye: ``(m1l, m2l, m1r, m2r)``
        (the right ones ``None`` for a mono calibration); ``None`` without a canvas."""
        if self._layout is None:
            return None
        n = self._handle()
        m1l, m2l = n.canvas_map("left")
        right = n.canvas_map("right") if self.is_stereo else None
        m1r, m2r = right if right is not None else (None, None)
        return m1l, m2l, m1r, m2r

    def _canvas_remap(self, raw_l: Optional[np.ndarray], raw_r: Optional[np.ndarray]
                      ) -> "tuple[Optional[np.ndarray], Optional[np.ndarray]]":
        """Each eye given rectified onto the canvas. The arrays returned are this
        calibration's buffers, written again by the next call (the reference's
        contract): copy them to keep them (:meth:`_canvas_remap_copy`)."""
        if self._layout is None:
            raise DepzError(ErrorCode.INVALID_STATE, "compute_canvas_remap not called yet")
        n = self._handle()
        shape = (self._layout["canvas_height"], self._layout["canvas_width"], 3)
        out: list = [None, None]
        for i, (raw, eye) in enumerate(((raw_l, "left"), (raw_r, "right"))):
            if raw is None or (i == 1 and not self.is_stereo):
                continue
            if self._read_only:          # a packet's: new arrays every call (threads share it)
                dst = np.empty(shape, np.uint8)
            else:
                if self._bufs[i] is None or self._bufs[i].shape != shape:
                    self._bufs[i] = np.empty(shape, np.uint8)
                dst = self._bufs[i]
            n.rectify(eye, np.ascontiguousarray(raw, dtype=np.uint8), dst)
            out[i] = dst
        return out[0], out[1]

    def _canvas_remap_copy(self, raw_l: np.ndarray, raw_r: Optional[np.ndarray]
                           ) -> "tuple[np.ndarray, Optional[np.ndarray]]":
        left, right = self._canvas_remap(raw_l, raw_r)
        return (left.copy() if left is not None else None), (right.copy() if right is not None else None)

    # ── depth and points ──────────────────────────────────────────────

    def disparity_to_depth(self, disparity_canvas_px: np.ndarray) -> np.ndarray:
        """Convert canvas-pixel disparity to metric depth.

        Returns a fresh array each call (FramePacket.depth is held in
        the output queue; reusing a buffer would alias multiple packets).
        Default: pinhole formula `Z = baseline · focal / disparity`.
        Override for non-pinhole models. Raises on mono calibrations
        (depth comes from a monocular depth inference instead)."""
        d = np.ascontiguousarray(disparity_canvas_px, dtype=np.float32)
        return self._handle().disparity_to_depth(d)

    def depth_to_point_cloud(self, depth_m: np.ndarray) -> np.ndarray:
        """Back-project depth to a 3D point cloud (h, w, 3) in meters,
        in the rectified camera frame of the canvas eye — the left one,
        or the right one for a canvas built with ``eye="right"`` (X right,
        Y down, Z forward).

        ``depth_m`` is normally the VALID region of the canvas —
        ``valid_h × valid_w``, what every inference ``postprocess``
        returns after cropping the letterbox padding away; its pixel
        (0, 0) is canvas pixel (``pad_x``, ``pad_y``), and the
        principal point is shifted accordingly. A full-canvas-sized map
        is back-projected with the canvas intrinsics as they are.

        Default: pinhole unprojection using the canvas eye's rectified
        intrinsics (:attr:`P_eye_canvas`). Override for fisheye / omnidir."""
        d = np.ascontiguousarray(depth_m, dtype=np.float32)
        return self._handle().depth_to_point_cloud(d)

    def __repr__(self) -> str:
        if self._native is None:
            return f"{type(self).__name__}(not loaded)"
        return (f"{type(self).__name__}(lens_model={self.lens_model.value!r}, is_stereo={self.is_stereo}, "
                f"baseline_m={self.baseline_m!r})")


# lens model -> its class (register_calibration)
_CALIBRATION_REGISTRY: "dict[str, type]" = {}


def register_calibration(cls: type) -> type:
    """Class decorator: ``cls`` reads the lens models it names (``_LENS_MODELS``)."""
    for lm in cls._LENS_MODELS:
        _CALIBRATION_REGISTRY[lm] = cls
    return cls


def _class_of(lens_model: str) -> type:
    try:
        return _CALIBRATION_REGISTRY[lens_model]
    except KeyError:
        raise DepzError(ErrorCode.INTERNAL, f"no calibration class for the lens model {lens_model!r}") from None


# ── a calibration across pickle (Calibration.__getstate__ / __setstate__) ──

def _native_state(native: "_native.Calibration", layout: "Optional[dict]") -> tuple:
    """What makes the library's calibration again (:func:`_native_of_state`): its calibration
    JSON, its controls' values and the canvas it was made ready for (the options of
    ``with_canvas``, read back from its layout and view window), as plain values."""
    controls = tuple(sorted((d["name"], d["value"]) for d in native.controls()))
    canvas = None
    if layout is not None:
        roi = None
        if layout["frame_w"] > 0 and layout["frame_h"] > 0:      # a region (CalibrationImpl::roi_placement)
            fw, fh = layout["frame_w"], layout["frame_h"]
            roi = (layout["frame_x"] / fw, layout["frame_y"] / fh, layout["valid_w"] / fw,
                   layout["valid_h"] / fh, fw)
        view = None
        if layout["is_view"]:
            v = _native.calibration_view(native)
            if v is not None:
                view = (float(v["coverage"]), float(v["azimuth_deg"]), float(v["elevation_deg"]),
                        str(v["projection"]))
        canvas = (int(layout["canvas_width"]), int(layout["canvas_height"]), int(layout["eye_w"]),
                  int(layout["eye_h"]), roi, int(layout["right_shift_px"]), str(layout["eye"]), view)
    return native.to_json(), controls, canvas


@functools.lru_cache(maxsize=4)
def _native_of_state(state: tuple) -> "_native.Calibration":
    """The library's calibration of :func:`_native_state` (a value: never changed, so the
    packets of one calibration, which unpickle one after another, share the one made)."""
    text, controls, canvas = state
    native = _native.Calibration.from_json(text)
    current = {d["name"]: d["value"] for d in native.controls()}
    for name, value in controls:
        if current.get(name) != value:
            native = native.with_control(name, value)
    if canvas is not None:
        cw, ch, ew, eh, roi, shift, eye, view = canvas
        native = native.with_canvas(cw, ch, ew, eh, roi=roi, right_shift_px=shift, eye=eye, view=view)
    return native
