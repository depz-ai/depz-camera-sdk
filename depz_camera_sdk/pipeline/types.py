# SPDX-License-Identifier: Apache-2.0
"""Pipeline-side value types — what :class:`Pipeline` produces.

:class:`FramePacket` is the per-frame output of :meth:`Pipeline.get`.
:class:`RecordingStatus` / :class:`RecordingResult` are the
recording-subsystem status / final-summary types. :class:`PipelineMetrics`
is a snapshot of the live performance counters, returned by
:attr:`Pipeline.metrics`.
:class:`RecalibrationConfig` (with its codes :class:`RecalibrationMode`,
:class:`RecalibrationProfile`), :class:`RecalibrationStatus` (with
:class:`RecalibrationState`, :class:`RecalibrationGrade`,
:class:`RecalibrationReason`, :class:`RecalibrationUnavailable`),
:class:`RecalibrationEvent`, :class:`RecalibrationSample` and
:class:`Correction` describe the online recalibration
(``pipeline.recalibration``).
"""

__all__: list = []          # internal: the API is the package's __all__


import enum
from dataclasses import dataclass, field
from typing import TYPE_CHECKING, Optional

import numpy as np
from ..errors import DepzError, ErrorCode, _choice

if TYPE_CHECKING:
    from ..calibration.base import Calibration, CanvasLayout
    from ..calibration.view import ViewGeometry
    from ..sources.types import FrameTiming, PointTime


@dataclass(frozen=True, slots=True)
class Intrinsics:
    """The pinhole intrinsics of the images a pipeline delivers
    (:attr:`FramePacket.rectified_left` / ``rectified_right``, and the
    disparity, depth and point cloud on the same grid), in their pixels: a
    point ``(X, Y, Z)`` of :attr:`FramePacket.point_cloud` is at column
    ``fx * X / Z + cx``, row ``fy * Y / Z + cy``. The padding and the region
    of the canvas are already taken into account. All NaN for a wide-angle
    camera's view window (fisheye, EUCM, splined; :attr:`FramePacket.view`
    maps its pixels). In C the four fields are flattened into ``depz_frame_info_t``
    (``intrinsics_fx`` ...) and ``depz_pipeline_info_t``
    (``canvas_intrinsics_fx`` ...)."""

    fx: float
    """Focal length along x, pixels."""
    fy: float
    """Focal length along y, pixels."""
    cx: float
    """Principal point, x, pixels of the delivered image."""
    cy: float
    """Principal point, y, pixels of the delivered image."""


@dataclass
class FramePacket:
    """One processed stereo frame — what `pipeline.get()` returns.

    All array fields are optional and may be None when their stream has
    been disabled via `set_stream_enabled`. Shapes/dtypes are documented
    on each field.
    """
    frame_number: int
    """Pipeline-counter (resets to 0 on `seek()`). Distinct from
    `source_frame_idx`."""

    pts_us: int
    """Mirrors `RawFrame.pts_us` — microseconds since stream start,
    source-local (the capture library's frame time: on Linux the kernel's
    time of the frame's first packet, CLOCK_MONOTONIC, and one frame before its
    arrival for a stream's first picture; on Windows and macOS
    the capture library's own clock). For when the frame was exposed use
    :attr:`timing`."""

    source_frame_idx: Optional[int] = None
    """Mirrors `RawFrame.source_frame_idx` — recording-relative index
    on replay; `None` on live."""

    timing: "Optional[FrameTiming]" = None
    """When the frame was exposed (:class:`~depz_camera_sdk.FrameTiming`,
    host clock, with its uncertainty) — mirrors `RawFrame.timing`;
    ``None`` when the source does not time frames (a recording of
    schema 4)."""

    left: Optional[np.ndarray] = None
    """Raw left eye, HxWx3 uint8 BGR. `None` unless `enable_raw=True`
    (or toggled via `set_stream_enabled`)."""

    right: Optional[np.ndarray] = None
    """Raw right eye, HxWx3 uint8 BGR. Gated by `enable_raw`."""

    rectified_left: Optional[np.ndarray] = None
    """Rectified left eye on inference canvas, h1×w1×3 uint8 BGR.
    Gated by `enable_rectified`."""

    rectified_right: Optional[np.ndarray] = None
    """Rectified right eye on inference canvas, h1×w1×3 uint8 BGR.
    Gated by `enable_rectified`. With a disparity offset it is the picture
    the model was given: see :attr:`right_shift_px`."""

    disparity: Optional[np.ndarray] = None
    """Disparity map in canvas pixels, h1×w1 float32 (the canvas's valid
    region, row-major). A pixel is valid when its disparity is above
    0.1 px (``DISPARITY_VALID_PX``); an invalid one holds 0 or less (the
    classical matchers write 0 where they find no match, the left-right
    check where the two directions disagree). Off-by-default in packet exposure; flip via
    `set_stream_enabled("disparity", True)`."""

    depth: Optional[np.ndarray] = None
    """Metric depth, h1×w1 float32 meters; 0 where there is none (an
    invalid disparity, a pixel outside the view window's mask). On a pinhole
    canvas the z-forward depth; on a wide-angle camera's view window
    (fisheye, EUCM, splined) what its ``depth_kind`` says: z along the
    window's axis on a plane, the range from the eye's centre on the other
    projections (:attr:`view`). Default-on (the typical
    'I want stereo output' field)."""

    point_cloud: Optional[np.ndarray] = None
    """Back-projected XYZ, h1×w1×3 float32 meters, in the rectified frame
    of the canvas eye (X right, Y down, Z forward) — on a wide-angle camera
    whatever its view window (moving the window does not move the scene);
    (0, 0, 0) where the depth is 0. Heaviest stage — gated by `enable_cloud`."""

    roi: "Optional[tuple[float, float, float, float]]" = None
    """The part of the rectified frame the maps of this packet cover, as
    ``(x, y, w, h)`` fractions of the frame; ``None`` — the whole frame.
    Set when the pipeline runs on a region of interest
    (:meth:`depz_camera_sdk_depth.DepthStage.set_region`)."""

    right_shift_px: int = 0
    """How many pixels the window of :attr:`rectified_right` lies to the
    left of the left eye's (the depth stage's ``disparity_offset_px``; 0
    without one). A point at column ``x`` of :attr:`rectified_left` with
    disparity ``d`` is at column ``x - d + right_shift_px`` of
    :attr:`rectified_right`. :attr:`disparity` itself is the true
    disparity — the offset is already added back."""

    is_snapshot: bool = False
    """True iff this packet carries inference results produced by a
    photo-mode snapshot trigger (see
    :meth:`Pipeline.request_photo`). Always False outside
    photo mode and on photo-mode bypass packets. Used by
    :meth:`Pipeline.wait_photo` to filter out the live-preview
    stream while waiting for the result of a Snap."""

    eye: str = "left"
    """The eye whose rectified frame :attr:`depth` and :attr:`point_cloud`
    are in: ``"left"``, or ``"right"`` when a monocular depth model runs
    on the right eye of a stereo camera (the depth stage's ``mono_eye``).
    The maps then line up with :attr:`rectified_right`."""

    intrinsics: "Optional[Intrinsics]" = None
    """The pinhole intrinsics of this packet's images (:class:`Intrinsics`):
    of the canvas the frame was rectified onto, which can change while the
    pipeline runs (a new calibration, a region); ``None`` for a source
    without a calibration."""

    calibration: "Optional[Calibration]" = None
    """The calibration this packet was rectified with (with its canvas): a
    snapshot taken when the pipeline's calibration changes, so a later
    change (a correction, a control, a recording's next calibration) does
    not reach a packet already made — what its geometry (baseline, the raw
    eyes' model: ``eye_rectification``) is to be read from, where
    :attr:`Pipeline.active_calibration` may already be the next one.
    ``None`` for a source without a calibration."""

    view: "Optional[ViewGeometry]" = None
    """The view window of a wide-angle camera (fisheye, EUCM, splined;
    :class:`~depz_camera_sdk.ViewGeometry`): the part of the lens's field the
    images and maps of this packet cover, its projection, and the mapping
    of their pixels to rays of the camera frame (``pixel_to_ray``,
    ``ray_to_pixel``, ``disparity_to_range``) and :attr:`depth`'s kind
    (``depth_kind``: ``"z"`` along the window's axis on a plane, ``"range"``
    from the eye's centre otherwise). ``None`` on a pinhole calibration
    (which has :attr:`intrinsics` and the region of interest) or without
    a calibration. The window is the pipeline's ``view`` scope."""

    @property
    def rectified_eye(self) -> Optional[np.ndarray]:
        """The rectified picture :attr:`depth` and :attr:`point_cloud` line
        up with — the one to show next to them: :attr:`rectified_right`
        when :attr:`eye` is ``"right"``, else :attr:`rectified_left`."""
        return self.rectified_right if self.eye == "right" else self.rectified_left

    def point_time_ns(self, x, y, eye: str = "left", *, picture: str) -> "PointTime":
        """When the point ``(x, y)`` of a picture of this packet was exposed
        (:class:`~depz_camera_sdk.PointTime`: start, middle and end on the host clock, ns). A
        DEPZ camera has a rolling shutter: every row of its sensor has its own time, and after the
        turn of the eyes and the rectification a pixel's row in the picture is not its row in
        the sensor. Everything that lies between is taken from the packet.

        ``x``, ``y``: pixels of the picture you hold, numbers or arrays (pixel centres at whole
        numbers, fractions allowed). ``picture`` says which one, and has no default: the same pixel
        has another time in each.

        - ``"rectified"``: :attr:`rectified_left` / :attr:`rectified_right`, by ``eye``;
        - ``"raw"``: :attr:`left` / :attr:`right`, by ``eye``;
        - ``"depth"``: :attr:`disparity`, :attr:`depth` and the grid of :attr:`point_cloud`. In the eye
          they are in (:attr:`eye`) the same as ``"rectified"``; ``eye="right"`` is when the right eye
          saw that same point (at ``x - disparity``; needs :attr:`disparity`, else :class:`DepzError`
          ``invalid_state``).

        The streams of the pictures need not be on. A point without a time has ``valid`` False and the
        others keep theirs: outside the picture or NaN, outside the lens circle, a rectified pixel
        that shows nothing of the eye. ``invalid_argument``: shapes that do not go together, an
        unknown eye or picture. ``unavailable``: a frame without :attr:`timing`."""
        timing, rows = self._point_time_parts()
        return rows.point_time(self, timing, x, y, eye, picture)

    def point_time_offsets_ns(self, eye: str = "left", *, picture: str) -> np.ndarray:
        """How long after ``timing.exposure_start_ns`` the exposure of each pixel of a picture starts
        (``picture`` as in :meth:`point_time_ns`): float32 nanoseconds, ``H x W`` of that picture;
        NaN where there is no time. Offsets, not times: for times add them as
        ``timing.exposure_start_ns + offsets.astype(numpy.float64)`` (float32 cannot hold a time of the
        host clock), or ask :meth:`point_time_ns`. The middle of a pixel's exposure is
        ``timing.exposure_ns / 2`` after its start.

        They do not depend on the exposure, and stay the same array while the rectification and
        the camera mode do (read-only, shared by the packets: copy it to write into it); only the
        other eye of ``"depth"`` is made anew for each frame."""
        timing, rows = self._point_time_parts()
        return rows.offsets(self, timing, eye, picture)

    def _point_time_parts(self) -> tuple:
        """The frame's timing and its calibration's ``timing.point_time.PictureRows``."""
        if self.timing is None:
            raise DepzError(ErrorCode.UNAVAILABLE, "this frame has no time: its source does not time its frames")
        rows = getattr(self.calibration, "_picture_rows", None)
        if rows is None:
            raise DepzError(ErrorCode.UNAVAILABLE, "this packet was not made by a pipeline")
        return self.timing, rows


@dataclass(frozen=True, slots=True)
class RecordingStatus:
    """What :meth:`Recording.status` tells: the recording that runs now, or that none does."""
    is_recording: bool
    """True between :meth:`Recording.start` and :meth:`Recording.stop`."""

    path: Optional[str]
    """Active MKV path; `None` when idle."""

    frames_written: int
    """Frames already muxed (live counter)."""

    bytes_written: int
    """Bytes of the camera's frames written so far (their payloads; the
    file's other tracks and its container are not counted; live counter)."""

    dropped: int
    """Live drop counter — frames the recorder couldn't keep up with."""

    duration_s: float
    """Recorded time so far: from the first frame written to the latest,
    by the frames' own times (seconds; a pause counts in it)."""

    is_paused: bool = False
    """True while recording is paused (frames not being written) but the
    output file is still open — a subsequent ``resume_recording()``
    continues the same recording."""

    width: int = 0
    """Width of the recorded frames in pixels — the camera's capture size,
    both eyes side by side for a stereo camera (``0`` if unknown)."""

    height: int = 0
    """Height of the recorded frames in pixels (``0`` if unknown)."""

    capture_mode: str = ""
    """The camera mode being recorded, as a :attr:`CaptureMode.slug`
    (``"640x360@30/MJPG/stereo"`` — per-eye size, frame rate, format);
    empty if unknown."""

    error: Optional[str] = None
    """Writer-crash description (``"Type: message"``) when the recorder's
    writer thread died mid-recording — the on-disk file is likely
    incomplete. ``None`` while healthy. UI surfaces this as a
    "recording failed" notice instead of a silently frozen counter."""


@dataclass(frozen=True, slots=True)
class RecordingResult:
    """What :meth:`Recording.stop` returns: the finished file."""
    path: str
    """Final on-disk path of the produced MKV."""

    frames: int
    """Total frames muxed into the file."""

    bytes: int
    """Bytes of the camera's frames in the file (their payloads; not the
    file's size, which adds the other tracks and the container)."""

    duration_s: float
    """Recorded time: from the first frame to the last, by the frames' own
    times (seconds)."""

    dropped: int
    """Frames the recorder dropped (writer back-pressure). 0 in
    healthy runs."""

    width: int = 0
    """Width of the recorded frames in pixels (see
    :attr:`RecordingStatus.width`)."""

    height: int = 0
    """Height of the recorded frames in pixels."""

    capture_mode: str = ""
    """The recorded camera mode (see :attr:`RecordingStatus.capture_mode`)."""

    error: Optional[str] = None
    """Writer-crash description when the writer thread died before
    ``stop()`` — the file at :attr:`path` is likely truncated or
    incomplete. ``None`` for a clean recording."""


@dataclass(frozen=True, slots=True)
class PipelineMetrics:
    """Snapshot of pipeline performance — produced by `pipeline.metrics`."""
    camera_fps: float
    """EWMA-smoothed source-grab rate, counted from :meth:`Pipeline.start`.
    Decays toward 0 if the source stalls (no tick for >2 seconds)."""

    inference_fps: float
    """EWMA-smoothed pipeline output rate (post-inference,
    post-postprocess): the packets that ran their stages; for a pipeline
    without stages, every packet."""

    camera_drops: int
    """Cumulative frames the source pump dropped because the worker
    hadn't picked up the previous one. Reset when a paused replay plays
    again."""

    output_drops: int
    """Cumulative packets the worker dropped pushing to the consumer-facing
    output queue (``pipeline.get()``) when it was full and policy is
    ``drop_oldest`` — every packet, also one no stage ran on (a pipeline
    without stages, a photo-mode preview). Indicates the user is reading
    slower than the pipeline produces — not an inference-engine issue.
    Reset when a paused replay plays again."""

    camera_drops_per_s: float
    """EWMA-smoothed camera-drop rate (drops/second). Companion to
    :attr:`camera_drops` — total damage vs. current health. Decays
    toward 0 if no drops fire for >2 seconds."""

    output_drops_per_s: float
    """EWMA-smoothed output-drop rate (drops/second). Companion to
    :attr:`output_drops`. Useful as a live indicator of consumer
    keeping up; total counter is the post-mortem."""

    decode_p50_us: int
    """p50 latency of decode + SBS split + canvas remap (per-frame),
    microseconds."""

    rectify_p50_us: int
    """p50 latency of the rectify cv2.remap pass (subset of decode),
    microseconds."""

    inference_p50_us: int
    """p50 inference latency (engine submit → engine done),
    microseconds."""

    inference_p95_us: int
    """p95 inference latency — the long-tail indicator."""

    postprocess_p50_us: int
    """p50 postprocess latency (model.postprocess + filters + depth
    + cloud), microseconds."""

    worker_loop_p50_us: int
    """p50 worker-loop latency: one iteration of the worker thread, from
    just before it asks the source for the next frame (the wait for that
    frame included) through decode, rectify, inference submit and the
    backpressure wait. A worker that keeps up reads about the frame
    interval; one longer than the interval is falling behind. Does not
    include post-inference consumer latency. Microseconds."""

    worker_loop_p95_us: int
    """p95 worker-loop latency — long-tail indicator for whether the
    worker is keeping up."""

    inference_in_flight: int
    """Engine futures currently in flight. Bounded by `pipeline_depth`; 0
    for a pipeline without stages."""


def _plain(value):
    """A numpy scalar as the Python value it holds — ``json`` cannot write a
    numpy bool, int or float32; an enum member as its string."""
    if isinstance(value, enum.Enum):
        return value.value
    return value.item() if isinstance(value, np.generic) else value


# ── recalibration ────────────────────────────────────────────────────────


class _Coded(str, enum.Enum):
    """A code of one of recalibration's vocabularies: the string
    (``RecalibrationMode.OFF == "off"``) and what it ``meaning`` (a short
    English phrase for logs; programs word the code themselves)."""

    meaning: str

    def __new__(cls, code: str, meaning: str = ""):
        obj = str.__new__(cls, code)
        obj._value_ = code
        obj.meaning = meaning
        return obj

    def __str__(self) -> str:
        return self.value


class RecalibrationMode(_Coded):
    """What recalibration does while the pipeline runs."""

    OFF = ("off", "keeps the stored correction in force and does not change it; "
                  "only watches (status misalignment, every few seconds)")
    MANUAL = ("manual", "measures; corrects only on Recalibration.trigger()")
    CONTINUOUS = ("continuous", "measures and corrects by itself")


class RecalibrationProfile(_Coded):
    """How much work recalibration does."""

    NORMAL = ("normal", "the richer matcher, a measurement every 2 s in steady state")
    LIGHT = ("light", "a fifth of the matching cost, a measurement every 10 s (weak devices)")


class RecalibrationState(_Coded):
    """One word for what recalibration is doing (:attr:`RecalibrationStatus.state`)."""

    UNAVAILABLE = ("unavailable", "the camera is not one recalibration supports (see code)")
    OFF = ("off", "the mode is off")
    STARTING = ("starting", "no measurement yet")
    NO_TEXTURE = ("no_texture", "the scene gives too few matched points")
    ALIGNED = ("aligned", "within tolerance")
    ADJUSTING = ("adjusting", "a correction is pending and will be applied")
    DRIFT = ("drift", "a correction is pending and waits for a trigger")
    MISALIGNED = ("misaligned", "the alignment is poor and nothing is pending (see reason)")
    NOT_ENOUGH_DATA = ("not_enough_data", "the matches are too few or too weak to judge the alignment: "
                       "no evidence of a misalignment")


class RecalibrationGrade(_Coded):
    """How well the rows of the two eyes meet under the calibration in use,
    against what the active depth model tolerates
    (:attr:`RecalibrationStatus.shape_grade`)."""

    UNKNOWN = ("unknown", "not measured, or the measurement cannot judge (state not_enough_data)")
    GOOD = ("good", "within what the model tolerates")
    FAIR = ("fair", "costs the model a little")
    POOR = ("poor", "costs the model noticeably")


class RecalibrationDistance(_Coded):
    """What is known of the depth scale - of the distances the depth is in
    (:attr:`RecalibrationStatus.distance`). A stereo pair shows its rows
    plainly and its depth scale hardly at all, so this is no grade: it
    says what the scale rests on."""

    UNVERIFIED = ("unverified", "nothing checks the depth scale: the factory's, a stored one, or the tracker's own")
    VERIFIED = ("verified", "the depth scale was set from a known distance in this run")
    SHIFTED = ("shifted", "the tracker sees the depth scale off by more than its bar, and it is not corrected")


class RecalibrationReason(_Coded):
    """What the tracker decided at the last measurement
    (:attr:`RecalibrationStatus.reason`; contracts/recalibration/status.json)."""

    FIRST_FRAME = ("first_frame", "waiting for the first frame")
    FEW_POINTS = ("few_points", "not enough matched points")
    UNDETERMINED = ("undetermined", "the matches do not determine a correction")
    MATCHES_DISAGREE = ("matches_disagree", "the matched points do not agree with one another")
    ROLLED_BACK = ("rolled_back", "the last correction did not hold up on new frames: taken back")
    TOO_FAR_OFF = ("too_far_off", "the calibration is too far off to correct")
    NOTHING_SIGNIFICANT = ("nothing_significant", "no significant correction to apply")
    APPLIED = ("applied", "a correction is applied (in continuous mode, or on a trigger)")
    WITHIN_TOLERANCE = ("within_tolerance", "within tolerance")
    NOT_SIGNIFICANT = ("not_significant", "not significant yet")
    WAITING_PERSIST = ("waiting_persist", "waiting for the change to persist")
    WAITING_INTERVAL = ("waiting_interval", "waiting between patches")
    WAITING_FINER = ("waiting_finer", "waiting for more frames to confirm a finer correction")
    HELD_TERM = ("held_term", "misaligned in a term whose auto-correction is off")
    CORRECTION_DUE = ("correction_due", "a correction is due: recalibrate to apply it")
    APPLY_DEFERRED = ("apply_deferred", "the correction could not be applied yet")
    FRAME_SIZE = ("frame_size", "the frame's aspect ratio differs from the calibration's")
    EYES_SWAPPED = ("eyes_swapped", "the camera gives its eyes in swapped halves of the frame "
                    "(its firmware): nothing is corrected or stored")
    LOW_RESOLUTION = ("low_resolution", "the frame is too small to measure on (less than 640 px per eye): "
                      "nothing is measured or corrected, the correction in force stays")


class RecalibrationUnavailable(_Coded):
    """Why recalibration is unavailable (:attr:`RecalibrationStatus.code`)."""

    MONO = ("mono", "the camera has one eye: there is nothing to align")
    LENS_MODEL = ("lens_model", "recalibration has no geometry for the calibration's lens model")


CORRECTION_TERMS = ("pitch", "roll", "yaw", "ty")


@dataclass(frozen=True)
class Correction:
    """A correction of the factory extrinsics: how the right eye turned and
    moved against the left since the camera was calibrated. Absolute
    against the base calibration, independent of image size; all zero is
    the base calibration itself. Extrinsics only — the intrinsics are never
    changed.

    ``pitch`` — a turn about the horizontal axis (one eye looks up),
    ``roll`` — about the optical axis, ``yaw`` — about the vertical axis
    (toe-in or toe-out: it moves the depth scale), radians; ``ty`` — the
    eye moved up or down: the baseline turned about the optical axis by this
    angle, radians (1 mm on a 100 mm baseline is 0.01)."""
    pitch: float = 0.0
    roll: float = 0.0
    yaw: float = 0.0
    ty: float = 0.0

    def as_array(self) -> np.ndarray:
        """The terms in the order of ``pitch, roll, yaw, ty``."""
        return np.array([getattr(self, n) for n in CORRECTION_TERMS], np.float64)

    @classmethod
    def from_array(cls, a) -> "Correction":
        """From the four terms in the order of :meth:`as_array`."""
        return cls(*(float(v) for v in a))

    def to_dict(self) -> dict:
        """``{"pitch", "roll", "yaw", "ty"}`` — radians, plain floats."""
        return {n: float(getattr(self, n)) for n in CORRECTION_TERMS}

    @classmethod
    def from_dict(cls, d: dict) -> "Correction":
        """Missing terms are zero; anything else in ``d`` is ignored."""
        return cls(*(float(d.get(n, 0.0)) for n in CORRECTION_TERMS))

    def is_finite(self) -> bool:
        """All four terms are finite numbers."""
        return bool(np.all(np.isfinite(self.as_array())))

    @property
    def vertical(self) -> float:
        """Row offset at the image centre, / focal length."""
        return -self.pitch

    @property
    def offset(self) -> float:
        """Disparity offset at the image centre, / focal length — what moves
        the depth scale."""
        return self.yaw


def _board_profile() -> "RecalibrationProfile":
    """The recalibration load profile of this board (devices.json), else normal."""
    from ..system import board_recalibration_profile
    try:
        return RecalibrationProfile(board_recalibration_profile())
    except Exception:          # an unreadable device tree is no board
        return RecalibrationProfile.NORMAL


@dataclass(frozen=True, slots=True)
class RecalibrationConfig:
    """Settings of recalibration: ``PipelineConfig(recalibration=...)`` at
    construction, :meth:`Recalibration.configure` while it runs,
    :attr:`Recalibration.config` to read them.

    The defaults are what a live camera runs with when nothing is said:
    measure and correct by itself, store every correction in the camera
    with a copy on the web, all four terms."""

    mode: RecalibrationMode = RecalibrationMode.CONTINUOUS
    """``continuous`` (measure and correct), ``manual`` (measure; correct
    only on :meth:`Recalibration.trigger`) or ``off`` (the correction
    the camera stores stays in force and is not changed; it only
    watches: the status's misalignment, every few seconds)."""

    profile: RecalibrationProfile = field(default_factory=lambda: _board_profile())
    """``normal``, or ``light`` — a fifth of the matching cost and a
    measurement every 10 s instead of 2 s, for weak devices. Default: the
    board's (``contracts/models/devices.json`` ``boards``
    ``recalibration_profile``: ``light`` on a Raspberry Pi 4), else
    ``normal``."""

    persist: bool = True
    """Store corrections in the camera (where the system gives none of its
    storage controls: on the web and on this computer) and restore the
    stored one at start. Off: corrections last for this run."""

    web_copy: bool = True
    """With ``persist``: keep a copy of the stored correction on the web
    (and ask it at start when the camera holds none). Off: this pipeline's
    corrections are neither read from the web nor sent to it.
    :attr:`Settings.calibration_web` switches the web off for everything."""

    auto_pitch: bool = True
    """Recalibration may change the pitch between the eyes."""

    auto_roll: bool = True
    """… the roll."""

    auto_yaw: bool = True
    """… the yaw (the depth scale). Switch it off after
    :meth:`Recalibration.set_reference_distance` to keep the scale set."""

    auto_ty: bool = True
    """… the eye's move up or down. A term switched off keeps the value in
    force, also through :meth:`Recalibration.trigger`."""

    def __post_init__(self) -> None:
        object.__setattr__(self, "mode", _choice(RecalibrationMode, self.mode, "mode"))
        object.__setattr__(self, "profile", _choice(RecalibrationProfile, self.profile, "profile"))
        for name in ("persist", "web_copy", "auto_pitch", "auto_roll", "auto_yaw", "auto_ty"):
            if not isinstance(getattr(self, name), (bool, np.bool_)):
                raise DepzError(ErrorCode.INVALID_ARGUMENT, f"RecalibrationConfig.{name} must be a bool")
            object.__setattr__(self, name, bool(getattr(self, name)))

    @property
    def held_terms(self) -> frozenset:
        """The terms recalibration may not change (``auto_<term>`` off)."""
        return frozenset(t for t in CORRECTION_TERMS if not getattr(self, f"auto_{t}"))

    def to_dict(self) -> dict:
        """JSON-safe dict of the fields."""
        return {name: _plain(getattr(self, name)) for name in self.__slots__}

    @classmethod
    def from_dict(cls, d: dict) -> "RecalibrationConfig":
        """From :meth:`to_dict`'s form; missing fields take their defaults,
        an unknown one is refused (``DepzError`` ``invalid_argument``)."""
        unknown = set(d) - set(cls.__slots__)
        if unknown:
            raise DepzError(ErrorCode.INVALID_ARGUMENT, f"unknown recalibration settings: {', '.join(sorted(unknown))}")
        return cls(**d)


@dataclass(frozen=True, slots=True)
class RecalibrationEvent:
    """One change that recalibration made to the calibration."""
    time: float
    """Wall-clock time of the change, seconds since the epoch."""

    kind: str
    """What caused it: ``"auto"`` (continuous mode), ``"manual"`` (a
    trigger), ``"restore"`` (the saved correction, applied at start),
    ``"reference"`` (a known distance), ``"reset"`` (back to factory) or
    ``"rollback"`` (an automatic or manual correction that did not hold
    up on the frames after it, taken back and never stored)."""

    before_px: Optional[float]
    """Misalignment before the change (the rows and the disparity offset
    it corrects, taken together), in pixels of the depth model's input;
    ``None`` when it was not measured."""

    after_px: Optional[float]
    """Row misalignment expected after the change (the uncertainty of the
    estimate), in the same pixels; ``None`` when not measured."""

    vertical_px: float
    """Correction in force after the change: vertical shift of the right
    eye, in pixels of the depth model's input."""

    roll_deg: float
    """… rotation of the right eye about its optical axis, degrees."""

    offset_px: float
    """… constant disparity offset (depth scale), in pixels of the depth
    model's input: the yaw between the eyes, set by a known-distance
    reference or, when it is large and well measured, by the tracker."""

    correction: Correction = field(default_factory=Correction)
    """The correction in force after the change, term by term (as
    :attr:`RecalibrationStatus.correction`): a move of the eye up or down
    (``ty``) shows in no other field."""

    def to_dict(self) -> dict:
        """JSON-safe dict of the fields (``correction`` as its dict)."""
        d = {name: _plain(getattr(self, name)) for name in self.__slots__}
        d["correction"] = self.correction.to_dict()
        return d


@dataclass(frozen=True, slots=True)
class RecalibrationSample:
    """One measurement of the alignment (:meth:`Recalibration.samples`)."""
    time: float
    """Wall-clock time of the measurement, seconds since the epoch."""

    row_misalignment_px: float
    """As :attr:`RecalibrationStatus.row_misalignment_px` at that time."""

    row_uncertainty_px: float
    """Its one-sigma uncertainty."""

    shape_grade: RecalibrationGrade
    """The grade given for it (never ``unknown``: only measurements with an
    estimate are kept)."""

    distance_shift_px: Optional[float]
    """As :attr:`RecalibrationStatus.distance_shift_px` at that time
    (``None``: no offset seen)."""

    points: int
    """Matched points the estimate rested on."""

    coverage: float
    """Share of the image (0–1) that held matched points."""

    def to_dict(self) -> dict:
        """JSON-safe dict of the fields."""
        return {name: _plain(getattr(self, name)) for name in self.__slots__}


@dataclass(frozen=True, slots=True)
class RecalibrationStatus:
    """Snapshot of recalibration: how well the two eyes are aligned right
    now and what the tracker is doing about it. Returned by
    ``pipeline.recalibration.status()``. Every field is a number or a code;
    a program (or the viewer) words them."""
    available: bool
    """False for cameras recalibration does not support (:attr:`code` says
    why)."""

    code: Optional[RecalibrationUnavailable]
    """Why recalibration is unavailable: ``mono`` (one eye) or
    ``lens_model`` (no geometry for its lens model); ``None`` when
    available."""

    mode: RecalibrationMode
    """The mode in force (:attr:`RecalibrationConfig.mode`)."""

    profile: RecalibrationProfile
    """The load profile in force."""

    state: RecalibrationState
    """One word for what is going on: ``unavailable``, ``off``,
    ``starting`` (no measurement yet), ``no_texture`` (the scene gives too
    few matched points), ``aligned`` (within tolerance), ``adjusting`` (a
    correction is pending and will be applied), ``drift`` (a correction is
    pending and waits for a trigger), ``misaligned`` (the measurement shows
    a misalignment the model does not tolerate and nothing is pending: it
    lies in a term whose auto-correction is off, or is too large to correct
    — :attr:`reason` says which) or ``not_enough_data`` (the matches are too
    few or too weak to judge: the error they show is within their
    uncertainty, :attr:`reason` ``within_tolerance`` / ``not_significant`` /
    ``nothing_significant``; typical of a still camera in a bare scene;
    never called poor)."""

    shape_grade: RecalibrationGrade
    """The shape: how well the rows of the two eyes meet - ``good``,
    ``fair``, ``poor`` or ``unknown``, judged against what the active depth
    model tolerates. Rows that are off cost the depth its surfaces (holes,
    noise, bent planes), at every distance. ``unknown`` also with
    :attr:`state` ``not_enough_data``: the measurement cannot judge (its
    numbers stay in :attr:`row_misalignment_px` and
    :attr:`row_uncertainty_px`). It says nothing of the depth scale: that
    is :attr:`distance`."""

    reason: Optional[RecalibrationReason]
    """What the tracker decided at the last measurement, as a code
    (contracts/recalibration/status.json): ``first_frame`` before the first
    one; ``held_term`` — misaligned in a term whose auto-correction is off,
    ``correction_due`` — manual mode, a trigger would apply a correction,
    … ``None`` when unavailable. :attr:`RecalibrationReason.meaning` is an
    English phrase for logs."""

    row_misalignment_px: Optional[float]
    """How far the rows of the two eyes miss each other under the
    calibration in use (rms over the image), in pixels of the depth model's
    input; ``None`` until measured. :attr:`shape_grade` is given for this
    number with two of its sigmas. It includes deformations the tracker
    sees but has not confirmed long enough to correct."""

    row_uncertainty_px: Optional[float]
    """One-sigma uncertainty of :attr:`row_misalignment_px`."""

    distance: RecalibrationDistance
    """The distance: what the depth scale rests on. ``verified`` - a known
    distance given in this run (:meth:`Recalibration.set_reference_distance`;
    not stored in the camera); ``shifted`` - the tracker sees a disparity
    offset beyond its bar (0.5 px of a 640-wide image) that is not
    corrected (:attr:`distance_shift_px`): a yaw waiting for more views or
    for a trigger, or only watched; ``unverified`` - neither: the factory
    scale, one restored from the camera, or one the tracker estimated
    itself. A scale that is off costs nothing in the picture of the depth
    and everything in its numbers, more with distance; and what a stereo
    pair shows of it is faint (a lens moved over its sensor leaves no trace
    in the rows at all), so there is no grade: only a known distance
    verifies it."""

    distance_shift_px: Optional[float]
    """How far the depth scale is seen off: the disparity offset the
    tracker sees against the calibration in use and has not corrected
    (signed: what :attr:`offset_px` would change by), in pixels of the
    depth model's input at the image centre. ``None`` while it sees none it
    can vouch for: nothing significant, a yaw the matches cannot show
    (:attr:`unverified_terms` says why), or one the user holds on a known
    distance. An offset of ``s`` pixels puts a point of disparity ``d``
    pixels off by about ``s / d`` of its distance: the error grows with the
    distance (:attr:`distance_error_per_m`). ``None`` is no proof of a right
    scale (:attr:`distance`)."""

    distance_uncertainty_px: Optional[float]
    """One-sigma uncertainty of :attr:`distance_shift_px` (``None`` with
    it)."""

    distance_error_per_m: Optional[float]
    """:attr:`distance_shift_px` as what it does to the distances: the
    share of its distance a point near the image centre is off by, for
    every metre the depth gives it (signed: positive - the depth reads too
    far). 0.02 is 2 % at 1 m, 10 % at 5 m and 20 % at 10 m. ``None`` with
    :attr:`distance_shift_px`."""

    points: int
    """Matched points the estimate rests on."""

    coverage: float
    """Share of the image (0–1) that holds matched points."""

    vertical_px: float
    """Correction in force: row offset at the image centre (the pitch
    between the eyes), in pixels of the depth model's input."""

    roll_deg: float
    """Correction in force: roll of the right eye, degrees."""

    offset_px: float
    """Correction in force: disparity offset at the image centre (the yaw
    between the eyes — the depth scale), in pixels of the depth model's
    input."""

    correction: Correction
    """The correction in force, term by term; all zero on the base
    calibration. Extrinsics only — the intrinsics are never changed."""

    measurements: int
    """Stereo pairs measured since start."""

    corrections_applied: int
    """Corrections applied since start."""

    busy: bool
    """True while a triggered recalibration is running."""

    measure_ms: float
    """Cost of the last measurement, milliseconds of wall time."""

    interval_s: float
    """Current time between measurements, seconds."""

    last_event: Optional[RecalibrationEvent] = None
    """The most recent change, or ``None``."""

    error: Optional[str] = None
    """Why the last correction could not be applied (a log line); ``None``
    when fine."""

    unverified_terms: dict = field(default_factory=dict)
    """Terms of the correction the matches could not vouch for, with why:
    ``{"yaw": "camera_still", "ty": "not_covered"}``. The shape's grade and
    :attr:`row_misalignment_px` cover the other terms only, so ``"good"``
    with terms listed here means "the rows are aligned; these were not
    checked". Codes: ``camera_still`` (the camera has not moved: one view
    cannot show them), ``too_early`` (not watched long enough yet),
    ``not_covered`` (the matches do not cover the term's pattern — the
    yaw needs texture in the image corners, the eye's vertical move
    ``ty`` objects both near, within about a metre, and far),
    ``uncertain`` (measured, not precisely enough), ``implausible``.
    Pitch is always checked."""

    storage: str = "none"
    """Where corrections are kept: ``"camera"`` — in the camera itself
    (with a copy on the web, when :attr:`RecalibrationConfig.web_copy`);
    ``"web"`` — on the web, and on this computer where
    :attr:`Settings.correction_local_copy` is on (the system gives no storage
    controls); ``"local"`` — on this computer only (nor is there a web copy);
    ``"verifying"`` — the correction in force is checked on the frames that
    follow it and stored once it has held up (until then the one stored
    before stays); ``"none"`` — nowhere (a recording, a calibration given by
    hand, ``persist`` off): they last for this run; ``"not stored: <code>"``
    — the last one is in force but was not stored: ``camera_refused``,
    ``camera_write_failed`` (the write broke off, it is tried again),
    ``out_of_range``, ``no_place`` or ``error``."""

    def to_dict(self) -> dict:
        """JSON-safe dict of the fields (``last_event`` and ``correction``
        nested, codes as strings)."""
        d = {name: _plain(getattr(self, name)) for name in self.__slots__}
        d["correction"] = self.correction.to_dict()
        d["last_event"] = (self.last_event.to_dict()
                           if self.last_event is not None else None)
        return d


# ── the pipeline: its settings, its description, its errors ──────────────


class Stream(str, enum.Enum):
    """A stream of :class:`FramePacket` the pipeline can hand out
    (:attr:`PipelineConfig.streams`, :meth:`Pipeline.set_stream_enabled`).
    Enabling one enables what it needs (``depth`` needs ``disparity``,
    ``cloud`` both)."""

    RAW = "raw"
    """The eyes as the camera delivered them (:attr:`FramePacket.left` /
    :attr:`FramePacket.right`)."""
    RECTIFIED = "rectified"
    """The rectified eyes (:attr:`FramePacket.rectified_left` / ``_right``)."""
    DISPARITY = "disparity"
    """The model's disparity (:attr:`FramePacket.disparity`)."""
    DEPTH = "depth"
    """Depth in metres (:attr:`FramePacket.depth`)."""
    CLOUD = "cloud"
    """The point cloud (:attr:`FramePacket.point_cloud`)."""

    def __str__(self) -> str:
        return self.value


#: An engine's run that has not finished for this long (seconds), or for
#: ENGINE_STALL_LATENCY_FACTOR times the measured time of a run if longer, is a hung engine
#: (engine_stalled; contracts/sdk/pipeline.md stage rule 9): PipelineConfig.engine_stall_after_s's
#: default and an engine's own deadline (OpenVINO's wait_for). Slow devices (a Raspberry Pi, a
#: weak NPU, a CPU) take seconds per frame: the floor stays well above that.
ENGINE_STALL_AFTER_S = 30.0
ENGINE_STALL_LATENCY_FACTOR = 20

OUTPUT_DROP_POLICIES = ("drop_oldest", "block")
"""Values of :attr:`PipelineConfig.output_drop_policy` (and of the
``pipeline`` control of that name)."""


def default_output_drop_policy(source: object) -> str:
    """The output drop policy of a pipeline whose config names none
    (:attr:`PipelineConfig.output_drop_policy` ``None``): ``"block"`` when
    the source is a replay that delivers every frame (its ``replay_mode`` is
    ``"every_frame"``), else ``"drop_oldest"``."""
    return "block" if getattr(source, "replay_mode", None) == "every_frame" else "drop_oldest"

EYES = ("left", "right")
"""The eyes of a stereo camera (:class:`CanvasRequest`, the depth stage's
``mono_eye``)."""


@dataclass(frozen=True)
class PipelineConfig:
    """How a :class:`Pipeline` runs: ``Pipeline(source, stages,
    PipelineConfig(...))``. Every field has a default; the ones that are
    also ``pipeline`` controls (``photo_mode``, ``output_drop_policy``) can
    be changed while it runs (``pipeline.controls("pipeline").set(...)``).
    What belongs to a stage is its own (the depth stage's region, disparity
    offset and mono eye: :class:`~depz_camera_sdk_depth.DepthStage`)."""

    streams: "Optional[frozenset[Stream]]" = None
    """The streams the packets carry (a set of :class:`Stream`, strings
    accepted). Taken as given — a stage computes what its wanted streams
    need; a stage none of whose streams is on does not run. ``None`` (the
    default): ``depth`` for a pipeline with stages, ``rectified`` for one
    without (the capture-only pipeline hands out rectified frames)."""

    max_output_queue: int = 4
    """Packets the output queue holds for :meth:`Pipeline.get`."""

    pipeline_depth: Optional[int] = None
    """Frames in flight; ``None``: one more than the stages compute at once
    (their ``info()["parallel_runs"]``), and a live picture is taken just
    before the engine is free. Leave it out for the freshest depth: with a
    number the pipeline fills all places at once, so a picture waits longer
    in front of the engine, and there are no more pictures a second."""

    output_drop_policy: Optional[str] = None
    """A full output queue: ``"drop_oldest"`` drops the oldest packet (a
    live view: fresh frames first); ``"block"`` holds the pipeline back
    until the caller takes one (a replay analysed frame by frame).
    ``None``: by the source — ``"block"`` for a replay that delivers every
    frame (``MkvSource(replay_mode="every_frame")``: a reader slower than
    the pipeline must not lose one), ``"drop_oldest"`` for a live camera
    and a realtime replay. A value given here is kept as given."""

    photo_mode: bool = False
    """Run the stages only on request (:meth:`Pipeline.request_photo`);
    the other packets carry the images only."""

    recalibration: "Optional[RecalibrationConfig]" = None
    """Settings of the online recalibration. ``None``:
    :meth:`Settings.recalibration_config` of the SDK's settings — its
    mode, else continuous for a live camera (every correction stored in
    the camera, a copy on the web) and off for a recording; the terms it
    does not hold."""

    no_frames_after_s: Optional[float] = 10.0
    """A live source that delivers no frame for this long is reported in
    :attr:`Pipeline.last_error` (code ``no_frames``). A camera is then
    reopened in place once; still no frame this long after that (or the
    reopen not finished in this time: a camera that sends nothing can block
    its open), the pipeline gives up on it: a blocking :meth:`Pipeline.get` (no timeout)
    and iteration raise ``DepzError`` ``no_frames``. Frames again clear it.
    ``None``: never reported, never reopened."""

    canvas_size: "Optional[tuple[int, int]]" = None
    """``(height, width)`` of the canvas the pipeline rectifies onto when no
    stage asks for one (a pipeline without stages: its ``rectified`` stream,
    and the pixels online recalibration reports in); the description's
    ``canvas``. ``None``: the eye's capture size. A stage's request wins."""

    engine_stall_after_s: Optional[float] = ENGINE_STALL_AFTER_S
    """An engine run that has not finished for this long, or for 20 times the
    measured time of the runs if that is longer (``ENGINE_STALL_LATENCY_FACTOR``;
    before a run has finished, of the warmup's), stops the pipeline: it cancels
    the run once without waiting for it and ends its worker with
    :attr:`Pipeline.last_error` ``engine_stalled`` (details ``stage``,
    ``engine``, ``seconds``, ``limit_s``); :attr:`Pipeline.is_running` turns
    False. A GPU driver hang, a device that stopped answering: the picture would
    otherwise freeze with nothing said. Nothing else is tried: stop the pipeline
    and start a new one (it builds a new engine). Slow devices (a Raspberry Pi,
    a CPU) take seconds per frame: keep it well above a frame's time. ``None``:
    never."""

    def __post_init__(self) -> None:
        if self.streams is not None:
            try:
                streams = frozenset(Stream(s) for s in self.streams)
            except (TypeError, ValueError):
                raise DepzError(ErrorCode.INVALID_ARGUMENT,
                    f"streams must be Stream values ({', '.join(s.value for s in Stream)}), "
                    f"got {self.streams!r}") from None
            object.__setattr__(self, "streams", streams)
        for name in ("max_output_queue", "pipeline_depth"):
            value = getattr(self, name)
            if value is None and name == "pipeline_depth":
                continue
            if isinstance(value, bool) or not isinstance(value, (int, np.integer)) or value < 1:
                raise DepzError(ErrorCode.INVALID_ARGUMENT, f"{name} must be a whole number >= 1, got {value!r}")
            object.__setattr__(self, name, int(value))
        if (self.output_drop_policy is not None
                and self.output_drop_policy not in OUTPUT_DROP_POLICIES):
            raise DepzError(ErrorCode.INVALID_ARGUMENT, f"output_drop_policy must be one of {OUTPUT_DROP_POLICIES} "
                             f"or None, got {self.output_drop_policy!r}")
        if not isinstance(self.photo_mode, (bool, np.bool_)):
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "photo_mode must be a bool")
        object.__setattr__(self, "photo_mode", bool(self.photo_mode))
        if self.recalibration is not None and not isinstance(self.recalibration,
                                                             RecalibrationConfig):
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "recalibration must be a RecalibrationConfig or None")
        for name in ("no_frames_after_s", "engine_stall_after_s"):
            value = getattr(self, name)
            if value is not None and (isinstance(value, bool) or not isinstance(value, (int, float, np.number))
                                      or not value > 0):
                raise DepzError(ErrorCode.INVALID_ARGUMENT, f"{name} must be a positive number of seconds or None")
        if self.canvas_size is not None:
            size = self.canvas_size
            if (isinstance(size, (str, bytes)) or not hasattr(size, "__len__") or len(size) != 2
                    or any(isinstance(v, bool) or not isinstance(v, (int, np.integer)) or v < 1
                           for v in size)):
                raise DepzError(ErrorCode.INVALID_ARGUMENT, f"canvas_size must be (height, width), whole numbers >= 1, "
                                 f"or None; got {size!r}")
            object.__setattr__(self, "canvas_size", (int(size[0]), int(size[1])))


@dataclass(frozen=True)
class FilterInfo:
    """One filter of the pipeline's chain (:attr:`PipelineInfo.filters`);
    its controls are ``pipeline.controls("filter:<slug>")``."""

    slug: str
    """Its id: the scope ``"filter:<slug>"``."""
    label: str
    """A short English name (data; empty → ``slug``)."""
    operates_on: str
    """``"disparity"`` (before depth is computed) or ``"depth"`` (after)."""


@dataclass(frozen=True)
class PipelineInfo:
    """What a :class:`Pipeline` runs, as of the call
    (:meth:`Pipeline.info`). The model's fields are its depth stage's (empty
    without one)."""

    source: "Optional[SourceInfo]"
    """The opened source (geometry, identity, clock); ``None`` before
    :meth:`Pipeline.start`."""
    model: str
    """The depth model's slug (``list_models()``); ``""`` without a depth
    stage."""
    model_label: str
    """Its short English name (data)."""
    engine: Optional[str]
    """The engine it runs on (``"openvino-CPU"``, …); ``None`` for a model
    that needs no engine (classical matchers, rectification only)."""
    input_size: "tuple[int, int]"
    """The model's input, ``(height, width)`` pixels (without a model: the
    canvas)."""
    max_disparity_px: Optional[float]
    """The largest disparity the model measures, in its input's pixels;
    ``None`` when it has no such bound (a monocular model)."""
    disparity_offset_verified: bool
    """The model was verified with a ``disparity_offset_px``."""
    roi: "Optional[InferenceRoi]"
    """The region the model runs on; ``None``: the whole frame."""
    streams: "frozenset[Stream]"
    """The streams enabled now."""
    filters: "tuple[FilterInfo, ...]"
    """The filter chain, in its order."""
    canvas_fit_mode: str
    """How the rectified frame is fitted into the model's input (the
    ``calibration`` control of that name)."""
    mono_eye_applies: bool
    """A monocular model runs on a stereo camera: the control ``mono_eye``
    of the scope ``"stage:depth"`` chooses the eye it sees. False on a source
    of one eye (a mono camera, a single-eye mode or recording): there is no
    eye to choose and ``mono_eye`` is ignored (kept, so a preference recorded
    on a stereo camera does not break the replay of a one-eye source)."""
    canvas_layout: "Optional[CanvasLayout]" = None
    """Where the rectified eye sits in the model's input (scale, padding,
    the part of the frame it shows: :class:`CanvasLayout`); ``None`` until
    the pipeline has placed its first frame."""
    canvas_intrinsics: "Optional[Intrinsics]" = None
    """The pinhole intrinsics of the images the pipeline delivers now
    (:class:`Intrinsics`, as :attr:`FramePacket.intrinsics`); ``None`` until
    the pipeline has placed its first frame."""
    stages: "tuple[dict, ...]" = ()
    """Each stage's :meth:`Stage.info` (a JSON object: ``name``, ``kind``,
    ``streams``, ``parallel_runs``, …), in their order."""
    depth_scale_kind: str = "metric"
    """What the depth of this run is: ``"metric"`` - metres (a stereo model;
    a metric monocular model, Metric3D, given the canvas's focal length;
    also without a depth stage) -, ``"relative"`` - right order but no
    metres (Depth Anything at its defaults; Metric3D on a canvas without a
    focal length, said once by a warning, ``reason`` ``no_intrinsics``) -
    or ``"user_scaled"``: a monocular model's ``depth_scale`` /
    ``depth_offset`` were set (``DepthStage.fit_depth_scale``, or by hand)."""
    eyes_view: str = "unknown"
    """Whether the two eyes see anything in common, from a look once a second
    at the pictures a stereo model gets: ``"common"``;
    ``"no_common_points"`` - a lens is covered, it is dark, or everything is
    nearer than :attr:`nearest_m`: the depth shown now is a guess -; or
    ``"unknown"``: no stereo depth stage, too few looks yet (four), no fresh
    frame, or a scene that does not let it be judged (a bare wall, a pattern
    that repeats), where depth may well be right. The depth itself does not
    change with it."""
    nearest_m: Optional[float] = None
    """Nothing nearer than this has a depth, metres: the model's
    ``max_disparity_px`` (moved by the disparity offset) at this camera's
    focal length and baseline; ``None`` when not known (no such bound, a
    wide-angle window, not started)."""


@dataclass(frozen=True)
class ErrorInfo:
    """What went wrong in a running pipeline
    (:attr:`Pipeline.last_error`)."""

    code: "ErrorCode"
    """The code (``contracts/errors.json``): ``no_frames`` for a stalled
    live source, the error's own code for a crashed worker."""
    message: str
    """A short English line for logs."""
    detail: Optional[str] = None
    """The traceback of a crash; ``None`` otherwise."""


@dataclass(frozen=True)
class RecordingOptions:
    """Options of ``pipeline.recording.start(path, options)``."""

    camera_controls: "Optional[dict[str, float]]" = None
    """The camera controls the recording starts with (its first
    ``camera_controls`` packet, ``{name: value}``); ``None``: the values the
    camera reports at that moment."""


if TYPE_CHECKING:
    from ..calibration import InferenceRoi
    from ..errors import ErrorCode
    from ..sources.types import SourceInfo
