# SPDX-License-Identifier: Apache-2.0
"""FrameSource: the common interface of the camera and recording sources, and the
base a program subclasses for its own source (the reference's
``depz_camera_sdk.sources.base``: the same interface and defaults).

How the binding differs from the reference:

- Decoding. ``decode_to_bgr``'s default is the library's decode of a grabbed frame
  (``depz_decode_bgr``: MJPG or YUYV, with the eyes turned); there is no OpenCV in
  Python. It returns a writable array that nothing else holds (zero copy).
  ``decode_to_gray`` of an MJPG payload is the luma of that decode, box-averaged.
  The reference reads a reduced luma straight from the JPEG; the two agree to within
  one grey level.
- A subclass runs under a :class:`~depz_camera_sdk.Pipeline` through the C ABI's
  own-source callbacks (``pipeline/_extensions.py``). The pipeline's worker calls
  ``grab`` and ``decode_to_bgr``, taking the GIL for each call.
"""

__all__: list = []          # internal: the API is the package's __all__


import logging
from abc import ABC, abstractmethod
from typing import TYPE_CHECKING, Callable, Optional

import numpy as np

from .. import _native
from .._controls import Control
from ..errors import DepzError, ErrorCode
from .types import RawFrame, SourceInfo, SourceStats

if TYPE_CHECKING:
    from ..calibration import Calibration


def decode_yuyv(payload: bytes, width: int, height: int
                ) -> Optional[np.ndarray]:
    """Packed YUYV 4:2:2 (``width*height*2`` bytes, no row padding) →
    BGR. Returns ``None`` for a payload that is too short — a truncated
    USB transfer is an ordinary dropped frame, not an error. Trailing
    bytes beyond one frame are ignored."""
    expected = width * height * 2
    if expected <= 0 or len(payload) < expected:
        return None
    return _native.decode_bgr(bytes(payload), "YUYV", int(width), int(height), 0, 0, False, False)


def _shrink_gray(gray: np.ndarray, reduce: int) -> np.ndarray:
    """The box average of ``reduce`` x ``reduce`` blocks, rounded (what cv2.INTER_AREA
    gives for a whole factor)."""
    if reduce <= 1:
        return gray
    h, w = gray.shape[:2]
    h2, w2 = h // reduce, w // reduce
    blocks = gray[:h2 * reduce, :w2 * reduce].reshape(h2, reduce, w2, reduce)
    n = reduce * reduce
    return ((blocks.sum(axis=(1, 3), dtype=np.uint32) + n // 2) // n).astype(np.uint8)


def _bgr_to_gray(bgr: np.ndarray) -> np.ndarray:
    """The luma of cv2.COLOR_BGR2GRAY, with its fixed-point weights (Y = 0.299 R +
    0.587 G + 0.114 B in 15 bits, rounded)."""
    b = bgr[..., 0].astype(np.uint32)
    g = bgr[..., 1].astype(np.uint32)
    r = bgr[..., 2].astype(np.uint32)
    return ((b * 3735 + g * 19235 + r * 9798 + 16384) >> 15).astype(np.uint8)


def decode_yuyv_gray(payload: bytes, width: int, height: int,
                     reduce: int = 1) -> Optional[np.ndarray]:
    """Luma plane of a packed YUYV 4:2:2 frame, box-averaged by ``reduce``.
    Returns ``None`` for a payload that is too short."""
    expected = width * height * 2
    if expected <= 0 or len(payload) < expected:
        return None
    y = np.frombuffer(payload, dtype=np.uint8, count=expected).reshape(
        height, width, 2)[:, :, 0]
    return _shrink_gray(np.ascontiguousarray(y), reduce)


def decode_nv12_gray(payload: bytes, width: int, height: int,
                     reduce: int = 1) -> Optional[np.ndarray]:
    """The Y plane of an NV12 frame (4:2:0: the ``width*height`` Y plane, then the interleaved
    UV plane), box-averaged by ``reduce``. ``None`` for a payload that is too short."""
    expected = width * height * 3 // 2
    if expected <= 0 or width % 2 or height % 2 or len(payload) < expected:
        return None
    y = np.frombuffer(payload, dtype=np.uint8, count=width * height).reshape(height, width)
    return _shrink_gray(y.copy(), reduce)


_RAW_FOURCCS = ("YUYV", "NV12")

SENSOR_ROTATIONS = (0, 90, -90)


def _check_eye_layout(rotations: "tuple[int, int]") -> None:
    if (len(rotations) != 2 or any(r not in SENSOR_ROTATIONS for r in rotations)
            or bool(rotations[0]) != bool(rotations[1])):
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"eye rotations must be two of {SENSOR_ROTATIONS}, both 0 or both turned, got {rotations!r}")


def _turn_one(image: np.ndarray, rotation: int) -> np.ndarray:
    if not rotation:
        return image
    return np.rot90(image, 1 if rotation == 90 else -1)   # np.rot90: + = counter-clockwise


def rotate_eyes(image: np.ndarray, rotations: "tuple[int, int]", swapped: bool = False,
                stereo: bool = True) -> np.ndarray:
    """``image`` with its eyes put upright: the camera model's eye layout
    (:attr:`CameraModel.eye_rotations_deg`, :attr:`CameraModel.eyes_swapped`).
    A stereo frame holds the eyes side by side and stays so, left eye left:
    the left eye is taken from the left half (the right half when
    ``swapped``) and turned by ``rotations[0]`` degrees (+ =
    counter-clockwise; 0, 90 or -90), the right eye from the other half,
    turned by ``rotations[1]``: 2W×H → 2H×W. A one-eye frame (``stereo``
    False) is the sensor of the left half: turned by the turn of the eye
    that half holds. Any shape of image (BGR, gray). No turn and no swap
    returns ``image`` itself."""
    rotations = tuple(rotations)
    if not any(rotations) and not swapped:
        return image
    _check_eye_layout(rotations)
    if not stereo:
        return np.ascontiguousarray(_turn_one(image, rotations[1] if swapped else rotations[0]))
    half = image.shape[1] // 2
    first, second = image[:, :half], image[:, half:2 * half]
    left, right = (second, first) if swapped else (first, second)
    return np.hstack((_turn_one(left, rotations[0]), _turn_one(right, rotations[1])))


def rotated_size(width: int, height: int, rotations: "tuple[int, int]", stereo: bool = True
                 ) -> tuple[int, int]:
    """``(width, height)`` of a frame of that size after
    :func:`rotate_eyes` (both eyes for a stereo frame)."""
    if not any(rotations):
        return width, height
    return (2 * height, width // 2) if stereo else (height, width)


class FrameSource(ABC):
    """Frame source — yields raw frames (SBS-stereo or single-eye-mono)
    one at a time. Two concrete impls: :class:`CameraSource` (live UVC),
    :class:`MkvSource` (recording replay).

    Lifecycle: ``open()`` once → ``grab()`` until None (EOF) →
    ``close()``. Sources are NOT thread-safe; the pipeline owns and
    uses them from the worker thread only (CameraSource's internal
    pump thread is an implementation detail; consumers see the
    single-threaded surface).
    """

    # ── Required ────────────────────────────────────────────────────

    @abstractmethod
    def open(self) -> SourceInfo:
        """Open underlying device or file. Returns geometry/identity.
        Raises on failure."""

    @abstractmethod
    def grab(self, timeout: float = 1.0) -> Optional[RawFrame]:
        """Return the next frame, waiting up to ``timeout`` seconds.

        ``None`` means "nothing right now": the timeout elapsed, the
        source is paused, or a bounded source reached its end (check
        :attr:`at_eof` to tell that case apart). A source that can no
        longer produce frames at all — a camera whose capture thread
        died — raises instead of returning ``None`` forever."""

    @abstractmethod
    def close(self) -> None:
        """Release resources. Idempotent."""

    # ── Capability flags ────────────────────────────────────────────

    @property
    @abstractmethod
    def is_live(self) -> bool: ...

    @property
    @abstractmethod
    def is_seekable(self) -> bool: ...

    @property
    def at_eof(self) -> bool:
        """True once a bounded source has delivered its last frame and
        will produce no more until it is repositioned (seek / step /
        re-open). ``grab()`` returning ``None`` is ambiguous on its own —
        it also means "paused" or "nothing yet" — so the pipeline reads
        this flag to tell a finished replay from a slow one. Live sources
        and looping replays never reach EOF: always False."""
        return False

    @property
    def is_mono(self) -> bool:
        """True when the source delivers a single-eye frame (no SBS
        split). Live cameras read this from the active
        :class:`CaptureMode`; replay sources read it from the embedded
        calibration's :attr:`Calibration.is_stereo` (inverted). Default
        False keeps existing stereo sources unaffected."""
        m = self.mode
        if m is not None and getattr(m, "mono", False):
            return True
        cal = self.active_calibration
        if cal is not None and not getattr(cal, "is_stereo", True):
            return True
        return False

    @property
    def fourcc(self) -> str:
        """The fourcc of the `RawFrame.payload` layout: ``"MJPG"`` (a JPEG,
        the default), ``"YUYV"`` or ``"NV12"`` (macOS hands a camera's MJPEG
        over decoded, as NV12). Sources producing other byte layouts override."""
        return "MJPG"

    _eye_rotations_deg: "tuple[int, int]" = (0, 0)
    _eyes_swapped: bool = False

    @property
    def eye_rotations_deg(self) -> "tuple[int, int]":
        """The turn of the left and of the right eye (degrees, + =
        counter-clockwise; 0, 90 or -90) every decode applies
        (:func:`rotate_eyes`): not (0, 0) for a camera whose sensors are
        mounted turned (a Varius V), whose calibration is for the turned
        eyes. Taken from the camera model the serial names and the camera's
        firmware number (a firmware can turn one sensor's picture itself),
        at ``open()``; (0, 0) before."""
        self._learn_open()
        return self._eye_rotations_deg

    @property
    def eyes_swapped(self) -> bool:
        """True when the camera sends its left eye in the right half of the
        frame and its right eye in the left half (the Ultra Short Varius V):
        every decode puts them back, left eye left (:func:`rotate_eyes`).
        Taken from the camera model the serial names, at ``open()``; False
        before."""
        self._learn_open()
        return self._eyes_swapped

    def _learn_open(self) -> None:
        """A source of the library that a pipeline opened (its start opens the library's source
        itself, not :meth:`open` here) takes what an open tells, once; nothing for others."""

    def _set_eye_layout(self, layout: "tuple[tuple[int, int], bool]") -> None:
        self._eye_rotations_deg, self._eyes_swapped = (tuple(int(r) for r in layout[0]), bool(layout[1]))

    def _turn(self, image: Optional[np.ndarray]) -> Optional[np.ndarray]:
        """A decoded frame with its eyes put upright (:attr:`eye_rotations_deg`,
        :attr:`eyes_swapped`)."""
        rotations, swapped = self.eye_rotations_deg, self.eyes_swapped
        if image is None or (not any(rotations) and not swapped):
            return image
        return rotate_eyes(image, rotations, swapped, stereo=not self.is_mono)

    def _native_layout(self) -> "tuple[int, int, bool]":
        r = self.eye_rotations_deg
        return int(r[0]), int(r[1]), bool(self.eyes_swapped)

    @property
    def capture_size(self) -> Optional[tuple[int, int]]:
        """``(width, height)`` of the frames in :attr:`RawFrame.payload`
        — what a recorder must declare for the stream — or ``None`` when
        it is the same as the delivered size reported by ``open()``.
        Differs only for sources that rescale after decoding
        (:class:`CameraSource` with ``output_eye``) or turn the eyes
        (:attr:`eye_rotations_deg`)."""
        return None

    # ── Decode (default uses fourcc) ────────────────────────────────

    def decode_to_bgr(self, raw: RawFrame) -> Optional[np.ndarray]:
        """Decode the wire bytes into a BGR HxWx3 uint8 array.

        Default implementation handles MJPG (the library's decode reads the size
        from the JPEG header), YUYV and NV12 (raw layouts — frame size taken
        from the ``_info`` attribute the source sets in ``open()``).
        Sources with other byte layouts, or whose payload size differs
        from the size they report, override.

        With turned sensors (:attr:`eye_rotations_deg`) each eye comes
        turned.

        Returns None when the frame cannot be decoded — corrupt JPEG,
        truncated raw payload — and the caller skips it."""
        fc = self.fourcc.upper()
        w = h = 0
        if fc in _RAW_FOURCCS:
            info = getattr(self, "_info", None)
            if info is None:
                raise DepzError(
                    ErrorCode.INVALID_STATE,
                    "decode_to_bgr called before open() — no frame size "
                    f"available for raw {fc} decode")
            w, h = self.capture_size or (info.width, info.height)
        # The library decodes (as a grabbed frame) and turns the eyes.
        return _native.decode_bgr(bytes(raw.payload), fc, int(w), int(h),
                                  *self._native_layout(), not self.is_mono)

    _GRAY_REDUCE = (1, 2, 4, 8)

    def decode_to_gray(self, raw: RawFrame, reduce: int = 1
                       ) -> Optional[np.ndarray]:
        """Decode the wire bytes into a grayscale HxW uint8 array at the
        CAPTURE size divided by ``reduce`` (1, 2, 4 or 8) — the frame as the
        camera sent it, not the delivered size ``decode_to_bgr`` may have
        scaled it to. Both eyes side by side for a stereo source, each
        put upright (:attr:`eye_rotations_deg`, :attr:`eyes_swapped`).

        A reduced image is the box average of the full one, so a pixel
        centre maps back as ``x_full = reduce * x + (reduce - 1) / 2``.

        Safe to call from any thread: it reads only the payload and the
        geometry fixed at ``open()``. Returns None when the frame cannot be
        decoded."""
        if reduce not in self._GRAY_REDUCE:
            raise DepzError(ErrorCode.INVALID_ARGUMENT, f"reduce must be 1, 2, 4 or 8, got {reduce!r}")
        cls = type(self)
        if (cls.decode_to_bgr is not FrameSource.decode_to_bgr
                and cls.decode_to_gray is FrameSource.decode_to_gray):
            # A source with its own byte layout that only taught us BGR.
            bgr = self.decode_to_bgr(raw)
            if bgr is None:
                return None
            return _shrink_gray(_bgr_to_gray(bgr), reduce)
        fc = self.fourcc.upper()
        if fc in _RAW_FOURCCS:
            size = self.capture_size
            if size is None:
                info = getattr(self, "_info", None)
                if info is None:
                    raise DepzError(
                        ErrorCode.INVALID_STATE,
                        "decode_to_gray called before open() — no frame "
                        f"size available for raw {fc} decode")
                size = (info.width, info.height)
            gray = decode_nv12_gray if fc == "NV12" else decode_yuyv_gray
            return self._turn(gray(raw.payload, size[0], size[1], reduce))
        # MJPG: the colour decode's luma, box-averaged (the reference reads a
        # reduced luma from the JPEG's DCT: within a grey level of this)
        bgr = _native.decode_bgr(bytes(raw.payload), "MJPG", 0, 0,
                                 *self._native_layout(), not self.is_mono)
        if bgr is None:
            return None
        return _shrink_gray(_bgr_to_gray(bgr), reduce)

    # ── Live-capture extensions (default no-ops) ────────────────────

    @property
    def recorded_camera_controls(self) -> dict:
        """The camera controls a recording holds at the current frame
        (its ``camera_controls`` track: ``{name: value}``). ``{}`` for a
        live camera and for sources that are no recording."""
        return {}

    @property
    def recorded_pipeline(self) -> dict:
        """The pipeline settings a recording holds at the current frame
        (its ``pipeline`` track: ``mono_eye``). ``{}`` for a live camera and
        for sources that are no recording."""
        return {}

    @property
    def camera_controls(self):
        """Camera-control handle (CameraControls). None for replay/mock."""
        return None

    def list_camera_controls(self) -> list[Control]:
        """Snapshot of the camera controls available on this
        source. Returns ``[]`` for sources that don't expose controls
        (replay, mocks). Live cameras override.

        Each :class:`~depz_camera_sdk.Control` carries a *snapshot* of its `value`
        / `min` / `max` / `step` at the moment of the call — these may
        change over time (auto-exposure, manual writes). Re-call to
        refresh.

        Controls not actually available on the current platform are
        omitted. The returned list is therefore "what you can really
        use right now" — safe to drive a UI from directly.
        """
        return []

    def stats(self) -> SourceStats:
        """The source's counters now (:class:`SourceStats`: frames captured,
        lost, packets without a time). All zero by default: a recording or a
        mock counts nothing."""
        return SourceStats()

    @property
    def mode(self):
        """CaptureMode the source was configured with. None when irrelevant."""
        return None

    def add_fanout(self, cb: Callable[[RawFrame], None]) -> bool:
        """Register a callback invoked on every grabbed frame at full
        source rate (BEFORE drop-to-latest). Used by the recorder.

        Returns True when the source will really call ``cb`` — it has
        its own capture thread. The default has none: it registers
        nothing and returns False, and the recorder is fed by the
        pipeline worker instead, one frame per consumed frame."""
        return False

    def remove_fanout(self, cb: Callable[[RawFrame], None]) -> None:
        """Inverse of add_fanout. Default: no-op."""

    def get_pump_stats(self) -> tuple[int, int]:
        """Return (frames_grabbed, frames_dropped) since last call.
        For sources without an internal pump thread (replay, mocks),
        returns (1, 0) per call so the pipeline metrics still tick.

        Worker calls this once per consumed frame; counter resets on read.
        """
        return (1, 0)

    # ── Replay extensions (default raise / None) ────────────────────

    @property
    def base_calibration(self) -> Optional["Calibration"]:
        """The calibration as loaded at :meth:`open` time — frozen for
        the lifetime of this source. ``None`` if the source doesn't
        ship one.

        For :class:`CameraSource`: the calibration bound to the
        :class:`CameraInfo` (read from the camera itself).
        For :class:`MkvSource`: parsed once from the recording's
        ``camera.json`` attachment.

        Pair with :attr:`active_calibration` for the in-effect-now one
        (which differs only on replay sources that crossed an
        online-recal history boundary)."""
        return None

    @property
    def active_calibration(self) -> Optional["Calibration"]:
        """The calibration in effect at the source's *current*
        playback position, or ``None`` if the source doesn't ship one.

        For replay sources whose calibration was auto-tuned during
        recording, this advances as the source crosses online-recal
        history-entry boundaries (in :meth:`grab` /
        :meth:`seek_relative_us`), so consumers always see what was
        active at the most recently emitted frame's PTS. Without
        history, equals :attr:`base_calibration`. For live cameras
        also equals :attr:`base_calibration` (no playback timeline).

        Stable identity: when the history epoch hasn't changed,
        consecutive reads return the *same instance* — consumers can
        cheap-detect "nothing changed" with an ``is`` compare instead
        of a dict diff."""
        return None

    @property
    def duration_us(self) -> Optional[int]:
        """Total duration in microseconds, or None for unbounded (live) sources."""
        return None

    @property
    def mode_slug(self) -> Optional[str]:
        """Round-trip slug for the capture mode this source emits (see
        :attr:`CaptureMode.slug`). Live cameras supply their bound
        mode's slug; replay sources read it back from the
        ``CAPTURE_MODE`` Matroska tag. ``None`` when the source
        doesn't model a discrete mode (mocks)."""
        return None

    @property
    def t0_monotonic_ns(self) -> Optional[int]:
        """Anchor of ``RawFrame.pts_us`` on :attr:`SourceInfo.clock_domain`
        (the capture library's clock: CLOCK_MONOTONIC on Linux only).
        Live cameras set this on the first emitted frame; replay sources
        set it eagerly from the recording's first packet timestamp.
        ``None`` until the source has produced its first frame. When a
        frame was exposed, on a host clock: ``RawFrame.timing``."""
        return None

    @property
    def t0_utc_ns(self) -> Optional[int]:
        """UTC anchor for ``RawFrame.pts_us`` in nanoseconds. Replay
        sources read this from the recording's metadata; a live camera
        takes it at its first frame. ``None`` before."""
        return None

    def seek_relative_us(self, pts_us: int) -> None:
        """Seek to a stream-relative microsecond offset. Default raises."""
        raise DepzError(ErrorCode.UNAVAILABLE,
            f"{type(self).__name__} is not seekable")

    # ── Pause / resume (default: not pausable) ──────────────────────

    @property
    def is_pausable(self) -> bool:
        """True iff `pause()` / `resume()` are meaningful for this source.
        Live cameras hardware-pace and can't be paused without dropping
        frames; only replay sources implement pause."""
        return False

    @property
    def is_paused(self) -> bool:
        """Current pause state. Always False for non-pausable sources."""
        return False

    def pause(self) -> None:
        """Pause the source — `grab()` blocks until `resume()`. Default
        raises so live-camera consumers fail fast."""
        raise DepzError(ErrorCode.UNAVAILABLE,
            f"{type(self).__name__} is not pausable")

    def resume(self) -> None:
        """Inverse of `pause()`. Default raises."""
        raise DepzError(ErrorCode.UNAVAILABLE,
            f"{type(self).__name__} is not pausable")

    # ── Context manager sugar ───────────────────────────────────────

    def __enter__(self) -> "FrameSource":
        self.open()
        return self

    def __exit__(self, exc_type, exc_val, exc_tb) -> None:
        self.close()

    # ── the binding: the native source a pipeline runs on ─────────────

    def _depz_handle(self) -> "_native.Source":
        """The native source a :class:`~depz_camera_sdk.Pipeline` runs on: for a
        program's own source, the C ABI's own-source callbacks over this object
        (made once; the source is held weakly, the pipeline holds it)."""
        h = self.__dict__.get("_depz_native_source")
        if h is None:
            from ..pipeline._extensions import native_source
            h = native_source(self)
            self.__dict__["_depz_native_source"] = h
        return h


class PumpedSource:
    """Mixin for a source with its own capture thread (a "pump") that hands
    every frame to the fan-out callbacks at full rate, then keeps only the
    latest one for the pipeline (drop-to-latest).

    The class using it creates, in its constructor, ``_fanout`` (a list),
    ``_fanout_lock`` (a Lock), ``_frame_cv`` (a Condition) and the counters
    ``_frames_grabbed`` / ``_frames_dropped``, and sets ``_pump_logger``.
    :meth:`_pump_runs` says whether the pump is delivering at all (a replay
    paced frame by frame by the pipeline has none)."""

    _pump_logger = logging.getLogger("depz_camera_sdk.sources.base")

    def _pump_runs(self) -> bool:
        return True

    def add_fanout(self, cb: Callable[[RawFrame], None]) -> bool:
        """Register a callback for every frame at full source rate, run on
        the pump thread before drop-to-latest (it must be cheap, typically
        ``queue.put_nowait``). Returns whether the pump will really call
        it; when not, the recorder takes its frames from the pipeline
        worker instead."""
        with self._fanout_lock:
            self._fanout.append(cb)
        return self._pump_runs()

    def remove_fanout(self, cb: Callable[[RawFrame], None]) -> None:
        with self._fanout_lock:
            try:
                self._fanout.remove(cb)
            except ValueError:
                pass

    def _fan_out(self, raw: RawFrame) -> None:
        """Hand ``raw`` to every fan-out callback (pump thread). A callback
        that raises is logged and skipped."""
        with self._fanout_lock:
            callbacks = list(self._fanout)
        for cb in callbacks:
            try:
                cb(raw)
            except Exception:
                self._pump_logger.exception("fanout callback raised (non-fatal)")

    def get_pump_stats(self) -> tuple[int, int]:
        """(frames grabbed, frames dropped) since the last call; both reset
        on read. Without a running pump, (1, 0) per call so the pipeline's
        metrics still tick."""
        if not self._pump_runs():
            return 1, 0
        with self._frame_cv:
            grabbed = self._frames_grabbed
            dropped = self._frames_dropped
            self._frames_grabbed = 0
            self._frames_dropped = 0
        return grabbed, dropped
