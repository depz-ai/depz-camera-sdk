# SPDX-License-Identifier: Apache-2.0
"""The stage interface of :class:`~depz_camera_sdk.Pipeline`.

A stage adds its streams to the frames of a pipeline: the depth model is
one (:class:`~depz_camera_sdk_depth.DepthStage`), later modules add their own. The
contract — what the pipeline promises a stage and what a stage must not do —
is ``contracts/sdk/pipeline.md``; the C form is the stage vtable of
``depz/depz.h`` (``depz_stage_vtable_t``, ``depz_stage_geometry_t``).
"""

__all__: list = []          # internal: the API is the package's __all__


import math
import weakref
from dataclasses import dataclass
from typing import TYPE_CHECKING, Any, ClassVar, Optional, Protocol

import numpy as np

from .._controls import ControlOwner
from .types import EYES, FramePacket, Stream
from ..errors import DepzError, ErrorCode

if TYPE_CHECKING:
    from ..calibration import CanvasLayout, InferenceRoi
    from .pipeline import Pipeline


@dataclass(frozen=True)
class CanvasRequest:
    """What a stage asks the pipeline to rectify onto
    (:meth:`Stage.requested_canvas`). The stages of one pipeline must agree on
    size, region and shift; the eyes are their union."""

    width: int
    """The canvas's width, pixels (a model's input width)."""
    height: int
    """Its height, pixels."""
    eyes: "tuple[str, ...]" = ("left", "right")
    """The eyes the stage reads: both, or one (``("left",)`` /
    ``("right",)``: a monocular model; depth and point cloud are then in that
    eye's rectified frame). An eye no stage asks for is not rectified, unless
    the ``rectified`` stream shows it."""
    region: "Optional[InferenceRoi]" = None
    """A region of the rectified frame instead of the whole frame
    (:class:`~depz_camera_sdk.InferenceRoi`)."""
    right_shift_px: int = 0
    """Stereo: the right eye's window this many pixels to the left of the
    left eye's (a disparity offset)."""

    def __post_init__(self) -> None:
        from ..calibration import InferenceRoi
        for name in ("width", "height"):
            v = getattr(self, name)
            if isinstance(v, bool) or not isinstance(v, (int, np.integer)) or v < 1:
                raise DepzError(ErrorCode.INVALID_ARGUMENT, f"{name} must be a whole number >= 1, got {v!r}")
            object.__setattr__(self, name, int(v))
        eyes = tuple(self.eyes)
        if not eyes or any(e not in EYES for e in eyes) or len(set(eyes)) != len(eyes):
            raise DepzError(ErrorCode.INVALID_ARGUMENT, f"eyes must be one or both of {EYES}, got {self.eyes!r}")
        object.__setattr__(self, "eyes", tuple(e for e in EYES if e in eyes))
        if self.region is not None and not isinstance(self.region, InferenceRoi):
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "region must be an InferenceRoi or None")
        shift = self.right_shift_px
        if isinstance(shift, bool) or not isinstance(shift, (int, np.integer)) or shift < 0:
            raise DepzError(ErrorCode.INVALID_ARGUMENT, f"right_shift_px must be a whole number >= 0, got {shift!r}")
        object.__setattr__(self, "right_shift_px", int(shift))
        if shift and self.eyes != ("left", "right"):
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "right_shift_px needs both eyes")

    @property
    def eye(self) -> str:
        """The eye the canvas's intrinsics, depth and cloud are in."""
        return "right" if self.eyes == ("right",) else "left"


@dataclass(frozen=True)
class StageGeometry:
    """What the pipeline tells its stages (:meth:`Stage.prepare`) before the
    first frame and after every change of calibration, capture size or
    request: the canvas the stage's images are on. The C form is
    ``depz_stage_geometry_t``."""

    canvas_width: int
    """Width of the canvases a stage gets (:attr:`StageFrame.left`), pixels."""
    canvas_height: int
    """Their height, pixels."""
    fx: float
    """The canvas's focal length along x, pixels, of :attr:`eye`; NaN when the
    canvas has no projection matrix (a wide-angle camera's view window in the
    cylinder, sphere or stereographic projection; a plane window has one, in
    the window's own frame)."""
    fy: float
    """Focal length along y, pixels; NaN as :attr:`fx`."""
    cx: float
    """Principal point, x, pixels; NaN as :attr:`fx`."""
    cy: float
    """Principal point, y, pixels; NaN as :attr:`fx`."""
    baseline_m: float
    """The distance between the eyes, metres; NaN for one eye."""
    eye_rotations_deg: "tuple[int, int]"
    """How the source turned its left and its right eye after decoding
    (degrees, + = counter-clockwise; turned sensors: the Varius V); (0, 0)
    otherwise. The canvases are already upright."""
    eyes_swapped: bool
    """The source took the left eye from the right half of the camera's frame
    and the right eye from the left half (the Ultra Short Varius V); False
    otherwise. The canvases are already the right way round."""
    is_stereo: bool
    """The source delivers two eyes."""
    is_rectified: bool
    """The canvases are rectified (always, in the reference)."""
    eye: str
    """The eye the intrinsics, depth and point cloud are in: ``"left"``, or
    ``"right"`` when a stage asked for that eye alone."""
    layout: "Optional[CanvasLayout]" = None
    """Where the rectified eye sits in the canvas (:class:`CanvasLayout`:
    padding, region, shift)."""
    px_per_rad_x: float = math.nan
    """On a view window without a projection matrix (:attr:`fx` is NaN), its
    pixels per radian at the centre: the focal length, in pixels, of a
    pinhole with the same angular resolution there (1 / the window's pitch;
    :attr:`FramePacket.view`). NaN on a canvas with a projection matrix."""
    px_per_rad_y: float = math.nan
    """The same along y (equal to :attr:`px_per_rad_x`: the pitch at a
    window's centre is the same on both axes); NaN as :attr:`px_per_rad_x`."""

    @property
    def has_intrinsics(self) -> bool:
        """The canvas has a projection matrix (:attr:`fx` is a number)."""
        return not math.isnan(self.fx)


class StageFrame:
    """The frame a stage gets in :meth:`Stage.process`: the packet being made
    (the stage writes its streams into it), the canvases and the streams the
    frame wants. The canvases are the pipeline's own buffers, valid until
    ``process`` returns (an asynchronous stage copies them into its input
    then)."""

    __slots__ = ("packet", "left", "right", "wanted", "_pending_at", "_pending",
                 "_t_submit_ns", "_t_pending_ns", "_failed")

    def __init__(self, packet: FramePacket, left: Optional[np.ndarray],
                 right: Optional[np.ndarray], wanted: "frozenset[Stream]") -> None:
        self.packet = packet
        """The :class:`FramePacket` this frame becomes; a stage sets its own
        streams' fields (``disparity``, ``depth``, ``point_cloud``)."""
        self.left = left
        """The rectified left canvas (canvas size, BGR uint8), ``None`` when
        no stage asked for that eye."""
        self.right = right
        """The rectified right canvas, ``None`` for one eye."""
        self.wanted = wanted
        """The streams the frame wants: compute only these (and what they
        need)."""
        self._pending_at = -1
        self._pending: "Optional[StagePending]" = None
        self._t_submit_ns = 0
        self._t_pending_ns = 0          # when its stage's run in flight was handed its input (Pipeline._awake_ns)
        self._failed = False            # a stage raised: the frame is dropped


class StagePending(Protocol):
    """An asynchronous stage's frame in flight (:meth:`Stage.process`'s
    return): the pipeline polls :meth:`done` / :meth:`wait` and then calls
    :meth:`finish` once, on its worker, in frame order."""

    def done(self) -> bool:
        """The work is complete (no wait)."""
        ...

    def wait(self, timeout: Optional[float] = None) -> bool:
        """Wait up to ``timeout`` seconds; True when complete."""
        ...

    def finish(self) -> None:
        """Write the stage's streams into the frame; raises what the work
        raised."""
        ...


class Stage(ControlOwner):
    """One stage of a :class:`~depz_camera_sdk.Pipeline`: it adds
    :attr:`streams` to every frame that wants them. Subclass it, declare the
    stage's controls as class attributes (:class:`~depz_camera_sdk.IntControl`
    …; their scope is ``"stage:<name>"``) and implement :meth:`process`.

    The rules (``contracts/sdk/pipeline.md``): a stage runs on the pipeline's
    worker, on the frame the pipeline rectified once; it never rectifies,
    grabs frames, queues frames or starts threads of its own; the canvases it
    gets are the pipeline's buffers (no copy). It is told the geometry by
    :meth:`prepare`, asks for its canvas with :meth:`requested_canvas`, and is
    called once per frame (:meth:`process`; an asynchronous stage's
    :meth:`StagePending.finish` once more)."""

    name: ClassVar[str] = ""
    """Unique in a pipeline; the control scope ``"stage:<name>"``."""
    kind: ClassVar[str] = ""
    """The kind of the pipeline description (``"depth"``)."""

    def __init__(self) -> None:
        self._seed_control_defaults()
        self._pipeline_ref: "Optional[weakref.ref[Pipeline]]" = None

    @property
    def _pipeline(self) -> "Optional[Pipeline]":
        # weakly: the pipeline holds its stages, a stage does not keep its pipeline alive
        # (no reference cycle; a dropped pipeline is freed at once, see _PipelineView)
        ref = getattr(self, "_pipeline_ref", None)
        return ref() if ref is not None else None

    @_pipeline.setter
    def _pipeline(self, pipeline: "Optional[Pipeline]") -> None:
        self._pipeline_ref = weakref.ref(pipeline) if pipeline is not None else None

    @property
    def streams(self) -> "frozenset[Stream]":
        """The streams this stage adds to frames (none: it is never called)."""
        return frozenset()

    @property
    def pipeline(self) -> "Optional[Pipeline]":
        """The pipeline the stage belongs to (``None`` before it is given to
        one)."""
        return self._pipeline

    def requested_canvas(self) -> "Optional[CanvasRequest]":
        """The canvas the stage needs (:class:`CanvasRequest`), or ``None``
        when any will do. Asked before the first frame and after each of the
        stage's controls changes (never per frame)."""
        return None

    def prepare(self, geometry: StageGeometry) -> None:
        """Before the first frame and after every change of the geometry
        (:class:`StageGeometry`), on the pipeline's worker (or the caller's
        thread of a stopped pipeline). Frames in flight are gone by then."""

    def process(self, frame: StageFrame) -> "Optional[StagePending]":
        """One frame (:class:`StageFrame`): compute the wanted streams and set
        them on ``frame.packet``. Return ``None`` when done, or a
        :class:`StagePending` when the work runs on (an engine's own
        threads)."""
        raise DepzError(ErrorCode.NOT_IMPLEMENTED, f"{type(self).__name__} does not implement process()",
                        {"stage": self.name})

    def info(self) -> dict:
        """What the stage is, a JSON object: at least ``name``, ``kind``,
        ``streams`` and ``parallel_runs`` (frames it computes at once; the
        pipeline keeps one more than the largest in flight)."""
        return {"name": self.name, "kind": self.kind,
                "streams": sorted(s.value for s in self.streams), "parallel_runs": 1}

    def warmup(self) -> None:
        """Heavy preparation (a model's first compile), on start, next to the
        source's opening."""

    def abort(self) -> None:
        """Cancel the work in flight now (the pipeline stops)."""

    def shutdown(self, abandon: bool = False) -> None:
        """Release what the stage holds; ``abandon``: without waiting for
        work in flight."""

    # ── the pipeline's internal protocol (not API) ─────────────────

    def _bind(self, pipeline: "Pipeline") -> None:
        """The pipeline took the stage (its construction). A stage refuses a
        source it cannot work on here."""
        if self._pipeline is not None and self._pipeline is not pipeline:
            raise DepzError(ErrorCode.INVALID_ARGUMENT, f"stage {self.name!r} already belongs to a pipeline")
        self._pipeline = pipeline

    def _scopes(self) -> "dict[str, Any]":
        """Control scopes the stage adds besides ``stage:<name>`` (the depth
        stage: ``inference``, ``filter:<slug>``): scope → owner."""
        return {}

    def _set_scoped(self, scope: str, name: str, value: Any) -> Any:
        """Worker: one control of one of :meth:`_scopes`; returns the value
        applied."""
        return self._scopes()[scope].control_set(name, value)

    def _pin(self, name: str) -> None:
        """The caller set the control ``name``: a replay no longer follows
        the recorded value."""

    def _recorded_settings(self) -> dict:
        """The stage's settings a recording's ``pipeline`` track keeps."""
        return {}

    def _adopt_recorded(self, settings: dict) -> "dict[str, Any]":
        """A replay's recorded ``pipeline`` settings changed: the controls the
        stage wants set to follow them, ``{name: value}``."""
        return {}

    def _pipeline_info(self) -> dict:
        """Fields of :class:`PipelineInfo` the stage fills (the depth stage:
        the model's)."""
        return {}

    def _reset(self) -> None:
        """The frames lost their continuity (a seek): forget per-frame
        state."""
