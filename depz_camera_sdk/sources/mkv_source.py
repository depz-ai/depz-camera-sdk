# SPDX-License-Identifier: Apache-2.0
"""A recording as a source (:class:`MkvSource`) over ``depz_source_*``.

The reference's interface: ``open()`` gives a :class:`SourceInfo`, ``grab(timeout)``
a :class:`RawFrame` or ``None`` (nothing in time, or the end of a recording that does
not loop: then :attr:`MkvSource.at_eof`), ``close()`` is idempotent. The C ABI's
``end_of_stream`` (37) is that ``None``, never an exception.

The replay's metadata (``frame_count``, ``duration_us``, ``fps_measured``,
``fps_target``, the calibrations) and its control (``pause``, ``resume``,
``seek_relative_us``, ``step_one_forward`` / ``_backward``, the ``loop`` setter) are
``depz_source_replay_*`` (c_api.md section 9a).
"""
from __future__ import annotations

import json
import math
from pathlib import Path
import threading
from typing import TYPE_CHECKING, Callable, Optional

from .. import _context, _native
from ..calibration import Calibration
from ..errors import DepzError, ErrorCode
from .base import FrameSource, PumpedSource
from .recording_schema import _LOGGER as _SCHEMA_LOGGER
from ..timing.uvc_meta import _of_binding as _uvc_frame_time
from .types import CameraFrameRecord, FrameTiming, RawFrame, SourceInfo

if TYPE_CHECKING:
    from .._controls import Control

__all__: list = []          # internal: the API is the package's __all__


def _timing(d: "Optional[dict]") -> Optional[FrameTiming]:
    return None if d is None else FrameTiming(**d)

_REPLAY_MODES = ("realtime", "every_frame")


def _frame_record(d: "Optional[dict]") -> "Optional[CameraFrameRecord]":
    """The binding's frame record (``depz_frame_info_t.frame_record``) as the reference's type."""
    return None if d is None else CameraFrameRecord(**d)


def _source_info(d: dict) -> SourceInfo:
    return SourceInfo(name=d["name"], serial=d["serial"], width=d["width"], height=d["height"],
                      fps=d["fps"], is_live=d["is_live"], clock_domain=d["clock_domain"],
                      camera_family=d["camera_family"])


def _timeout_ms(timeout: "Optional[float]") -> int:
    if timeout is None:
        return -1
    if not isinstance(timeout, (int, float)) or math.isnan(timeout) or timeout < 0:
        raise DepzError(ErrorCode.INVALID_ARGUMENT, f"timeout must be seconds >= 0 or None, got {timeout!r}")
    return int(min(timeout * 1000.0, 2**31 - 1))


def _raw_frame(frame: "_native.Frame") -> RawFrame:
    info = frame.info()
    return RawFrame(payload=frame.payload(), pts_us=info["pts_us"], sequence=info["sequence"],
                    source_frame_idx=info["source_frame_index"], timing=_timing(frame.timing()),
                    frame_record=_frame_record(info.get("frame_record")),
                    device_time=_uvc_frame_time(info.get("device_time")))


class MkvSource(PumpedSource, FrameSource):
    """Replay an SDK-recorded MKV as a `FrameSource`.

    A DEPZ recording of schema 6 (``contracts/recording/FORMAT.md``; an
    older one is refused with ``DepzError`` ``recording_needs_migration`` or
    ``recording_unsupported``). On ``open()`` it reads the camera record
    (``camera.json``) and the tracks, then paces frames per ``replay_mode``
    (``"realtime"`` = wall-clock pump thread + drop-to-latest;
    ``"every_frame"`` = synchronous, blocks on the consumer). Exposes
    pause / resume, PTS seek, and exact single-step (when
    ``build_frame_index=True``). ``active_calibration`` advances during
    playback as recorded online-recal patches apply."""

    def _pump_runs(self) -> bool:
        # Only a realtime replay has a pump; every_frame is paced by the
        # pipeline, one frame per consumed frame.
        return self._replay_mode == "realtime"

    def __init__(self, path: "str | Path", replay_mode: str = "realtime", loop: bool = False,
                 build_frame_index: bool = True, pace_playback: bool = True) -> None:
        if replay_mode not in _REPLAY_MODES:
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                            f"replay_mode must be one of {_REPLAY_MODES}, got {replay_mode!r}")
        self._path = str(path)
        self._replay_mode = replay_mode
        self._loop = bool(loop)
        self._pace = bool(pace_playback)
        self._native: "Optional[_native.Source]" = None
        self._grabbed: "Optional[tuple[RawFrame, _native.Frame]]" = None     # the last grab's (_depz_grabbed)
        self._open = False
        self._info: Optional[SourceInfo] = None
        self._clock_domain = "unknown"
        self._fourcc = "MJPG"           # the recorded stream's, known at open()
        self._stream_size: Optional[tuple[int, int]] = None
        # the program's fan-out callbacks: (callback, the native one over it)
        self._fanout_lock = threading.Lock()
        self._fanout: "list[tuple[Callable[[RawFrame], None], Callable]]" = []
        self._base: "Optional[Calibration]" = None   # read once (the file's camera.json)
        self._base_read = False
        # The reference's pre-load: the native source reads the file's header (and closes it).
        # It refuses a recording of another schema or a Matroska file without the schema tag;
        # a file that is not there, cannot be read or holds no container is made, and open()
        # says why (depz_source_create_recording, c_api.md section 9a).
        self._handle()

    def _handle(self) -> "_native.Source":
        if self._native is None:
            self._native = _schema_logged(lambda: _native.Source.recording(
                _context.context(), self._path, self._replay_mode == "every_frame", self._loop,
                self._pace))
        return self._native

    def _depz_handle(self) -> "_native.Source":
        """The native source a :class:`~depz_camera_sdk.Pipeline` runs on: the library's
        replay itself (not the own-source callbacks of a program's FrameSource)."""
        return self._handle()

    def open(self) -> SourceInfo:
        h = self._handle()
        _schema_logged(h.open)
        self._open = True
        self._take_open(h, h.info())
        return self._info

    def _take_open(self, h: "_native.Source", native_info: dict) -> None:
        """What an open of the file tells."""
        r = _native.source_replay_info(h)
        self._set_eye_layout((r["eye_rotations_deg"], r["eyes_swapped"]))
        self._stream_size = (int(r["stream_width"]), int(r["stream_height"]))
        self._fourcc = native_info.get("fourcc") or "MJPG"
        info = _source_info(native_info)
        self._clock_domain = info.clock_domain
        self._info = info               # last: with it the rest is known (_learn_open, any thread)

    def _learn_open(self) -> None:
        if self._info is not None or self._native is None:
            return
        try:
            info = self._native.info()
        except DepzError as e:
            if e.code is ErrorCode.INVALID_STATE:       # not open
                return
            raise
        self._take_open(self._native, info)

    def grab(self, timeout: Optional[float] = 1.0) -> Optional[RawFrame]:
        if not self._open or self._native is None:
            raise DepzError(ErrorCode.INVALID_STATE, "MkvSource not open")
        frame, _ = self._native.grab(_timeout_ms(timeout))
        if frame is None:
            return None
        raw = _raw_frame(frame)
        self._grabbed = (raw, frame)
        return raw

    def _depz_grabbed(self, raw: RawFrame) -> "Optional[_native.Frame]":
        """The native frame behind ``raw`` when it is the very one the last :meth:`grab` gave, else ``None``
        (``SlamSession.feed`` of depz_camera_sdk_slam)."""
        last = self._grabbed
        return last[1] if last is not None and last[0] is raw else None

    def close(self) -> None:
        if self._native is not None and self._open:
            self._open = False
            self._grabbed = None
            self._native.close()

    # ---- what the reference's FrameSource says about itself ----

    @property
    def is_live(self) -> bool:
        return False

    @property
    def is_seekable(self) -> bool:
        return True

    @property
    def is_pausable(self) -> bool:
        return True

    def _replay(self) -> "Optional[dict]":
        return _native.source_replay_info(self._native) if self._native is not None else None

    @property
    def at_eof(self) -> bool:
        """True once a recording that does not loop has delivered its last frame (no
        grab needed: the replay's own state); False again after a seek or a step."""
        r = self._replay()
        return bool(r["at_eof"]) if r is not None else False

    @property
    def is_paused(self) -> bool:
        r = self._replay()
        return bool(r["is_paused"]) if r is not None else False

    @property
    def frame_count(self) -> int:
        """Number of video frames in the recording — exact, from the
        packet index built by :meth:`open`. 0 before ``open()`` and when
        the source was created with ``build_frame_index=False``."""
        r = self._replay()      # the last open's, also after close() (the reference's)
        return int(r["frame_count"]) if r is not None else 0

    @property
    def duration_us(self) -> Optional[int]:
        r = self._replay()      # the container's; 0 before open() and when it says none
        return int(r["duration_us"]) if r is not None else 0

    @property
    def fps_measured(self) -> Optional[float]:
        """Rate the file actually plays at, derived from the frame-pts
        index. ``None`` when the index was not built."""
        r = self._replay()
        return r["fps_measured"] if r is not None else None

    @property
    def fps_target(self) -> float:
        """The rate the recorded capture mode declares (its ``CAPTURE_MODE``
        slug; 30 without one). Not the rate delivered (:attr:`fps_measured`);
        playback does not use it."""
        r = self._replay()
        return float(r["fps_target"]) if r is not None else 30.0

    @property
    def base_calibration(self) -> "Optional[Calibration]":
        """Calibration parsed once at :meth:`open` from the
        recording's ``camera.json`` attachment — frozen for the
        lifetime of this source."""
        if self._base_read:
            return self._base       # one object, as the reference's (active_calibration is it before open)
        try:
            h = self._handle()
        except DepzError:
            return None             # the reference's pre-load: open() says why
        c = _native.source_base_calibration(h)
        self._base = None if c is None else Calibration._of_native(c)
        self._base_read = True
        return self._base

    @property
    def active_calibration(self) -> "Optional[Calibration]":
        """Calibration active at the most recently emitted frame's PTS.

        Walks the ``calibration`` subtitle track for the latest
        full-state entry with ``rel_us <= pts_us``. Each entry is a
        complete cereal-shape calibration (not a delta) — random
        access is O(N) walk + O(1) build, no replay-from-base needed.
        Falls back to :attr:`base_calibration` when no entries precede
        the current PTS.

        Maintained inside :meth:`grab` / :meth:`seek_relative_us` /
        the step methods — consumers read it after those calls."""
        r = self._replay()
        if r is None or r["current_frame"] < 0:
            return self.base_calibration    # the reference's and the C ABI's: the base before
        c = _native.source_active_calibration(self._native)
        return None if c is None else Calibration._of_native(c)

    # The library's replay itself (a pipeline's start opens it, not open() here): it refuses a
    # seek or a step while it is not open (invalid_state).

    def pause(self) -> None:
        """No frame until :meth:`resume` (a seek or a step lets one through); before
        :meth:`open` or a pipeline's start too."""
        _native.source_pause(self._handle())

    def resume(self) -> None:
        _native.source_resume(self._handle())

    def seek_relative_us(self, pts_us: int) -> None:
        """To the frame at or before ``pts_us`` (from the recording's start); a paused
        replay hands out that one frame."""
        _native.source_seek_us(self._handle(), max(0, int(pts_us)))

    def step_one_forward(self) -> None:
        """Advance to frame at ``_current_idx + 1``.

        Looks up the next frame's pts in the eager frame index built
        at open(), seeks libav to it. Exact: every packet in MJPG /
        rawvideo is a keyframe, so libav's "seek to keyframe ≤ target"
        lands precisely on that frame. No fps-jitter or pts arithmetic.

        Caller must pause the source first; the bypass flag emits one
        packet through the paused gate. No-op at end of file.

        Raises if the source was opened with ``build_frame_index=False``."""
        _native.source_step(self._handle(), 1)

    def step_one_backward(self) -> None:
        """Move to frame at ``_current_idx - 1``. No-op at frame 0.

        Raises if the source was opened with ``build_frame_index=False``."""
        _native.source_step(self._handle(), -1)

    @property
    def is_mono(self) -> bool:
        """One eye per frame: the recorded capture mode is a one-eye mode
        (its slug without ``/stereo``: a mono camera, or a single-eye mode
        of a stereo camera, whose calibration has two eyes); without the
        tag, the calibration's (one camera)."""
        try:
            h = self._handle()
        except DepzError:
            return False            # the reference's pre-load: open() says why
        return bool(_native.source_replay_info(h)["is_mono"])

    @property
    def replay_mode(self) -> str:
        """``"realtime"`` or ``"every_frame"`` — fixed at construction."""
        return self._replay_mode

    @property
    def loop(self) -> bool:
        """Whether playback rewinds to the first frame at end-of-file
        instead of stopping there. May be switched while playing; it is
        read each time the end is reached."""
        return self._loop

    @loop.setter
    def loop(self, enabled: bool) -> None:
        self._loop = bool(enabled)
        if self._native is not None:
            _native.source_set_loop(self._native, self._loop)

    @property
    def clock_domain(self) -> str:
        """The clock the recording's times are on (its ``CLOCK_DOMAIN`` tag, known at
        :meth:`open`; ``"unknown"`` before)."""
        self._learn_open()
        return self._clock_domain

    @property
    def embedded_camera_info(self) -> Optional[dict]:
        """A copy of the recording's camera record (``camera.json``: the
        serial, the name, the firmware, the calibration's number, scheme,
        crc and source, ``base_calibration``, ``stored_correction``), or
        ``None`` when the file carries none."""
        if self._native is None:
            return None
        info = json.loads(self._native.embedded_camera_json())
        return info if isinstance(info, dict) else None

    def recording_tracks(self) -> "dict[str, list[tuple[int, dict]]]":
        """Every track of the recording as read at :meth:`open`
        (``contracts/recording/FORMAT.md`` section 4): ``{title: [(pts_us,
        packet), ...]}`` in time order - the calibration's causes and
        corrections, the recalibration's state, the camera controls, the
        pipeline settings, the frame timing, the counters, the pauses. For
        analysis; a replay applies them by itself. ``{}`` before ``open()``."""
        self._learn_open()
        if self._native is None or self._info is None:
            return {}
        tracks = json.loads(self._native.recording_tracks_json())
        return {title: [(int(pts), packet) for pts, packet in items] for title, items in tracks.items()}

    # ---- the recorded stream (known at open) ----

    @property
    def fourcc(self) -> str:
        """Wire format of the recorded video stream. Cached from codec
        metadata at open(); ``"MJPG"`` before open() (matches the ABC
        default)."""
        self._learn_open()
        return self._fourcc

    @property
    def capture_size(self) -> Optional[tuple[int, int]]:
        """``(width, height)`` of the recorded frames when they differ
        from the delivered ones (a camera with turned sensors: the file
        holds them unturned), else ``None``."""
        if not any(self.eye_rotations_deg):
            return None
        return self._stream_size

    @property
    def mode_slug(self) -> Optional[str]:
        """Capture-mode slug recorded by the producer (read from the
        ``CAPTURE_MODE`` Matroska tag). ``None`` for older
        recordings that don't carry the tag."""
        r = self._replay()
        return (r["mode_slug"] or None) if r is not None else None

    # Anchor accessors (for cross-sensor sync): the recording's, 0 before open()
    @property
    def t0_monotonic_ns(self) -> int:
        if self._native is None:
            return 0
        return int(_native.source_anchors(self._native)["t0_monotonic_ns"] or 0)

    @property
    def t0_utc_ns(self) -> int:
        if self._native is None:
            return 0
        return int(_native.source_anchors(self._native)["t0_utc_ns"] or 0)

    # ---- the recorded camera controls and pipeline settings at the position ----

    @property
    def recorded_camera_controls(self) -> dict:
        """The camera controls recorded at the current frame (advanced
        with every grab, step and seek); ``{}`` before the first packet."""
        if self._native is None:
            return {}
        return json.loads(self._native.recorded_camera_controls_json())

    @property
    def recorded_pipeline(self) -> dict:
        """The pipeline settings recorded at the current frame
        (``mono_eye``); ``{}`` before the first packet."""
        if self._native is None:
            return {}
        return json.loads(self._native.recorded_pipeline_json())

    def list_camera_controls(self) -> list[Control]:
        """Replay-time camera-control snapshot — exactly the same shape
        :class:`CameraSource.list_camera_controls` returns for live
        cameras, so consumer UIs (web-viewer's camera panel) get live-
        updating values during playback without special-casing replay.

        Built from the matched :class:`CameraSpec`'s control literals
        plus the ``camera_controls`` packet in force (advanced per frame), and, where the camera
        ran on the SDK's automatic exposure, its settings as they were recorded. Empty list
        when no SKU / spec match (recordings from cameras the SDK
        doesn't know)."""
        self._learn_open()
        if self._native is None or self._info is None or not self._info.camera_family:
            return []
        from ..pipeline.handles import _control
        return [_control(d) for d in _native.source_controls_list(self._native)]

    # ---- the pump (a realtime replay's): fan-out and its counters ----

    def add_fanout(self, cb: Callable[[RawFrame], None]) -> bool:
        """Register a callback for every frame at full source rate, run on
        the pump thread before drop-to-latest (it must be cheap, typically
        ``queue.put_nowait``). Returns whether the pump will really call
        it; when not, the recorder takes its frames from the pipeline
        worker instead."""
        def native_cb(frame: "_native.Frame") -> None:
            try:
                cb(_raw_frame(frame))   # the frame lives during the call only: RawFrame copies it
            except Exception:
                self._pump_logger.exception("fanout callback raised (non-fatal)")
        with self._fanout_lock:
            self._fanout.append((cb, native_cb))
        _native.source_add_fanout(self._handle(), native_cb)
        return self._pump_runs()

    def remove_fanout(self, cb: Callable[[RawFrame], None]) -> None:
        with self._fanout_lock:
            for i, (c, native_cb) in enumerate(self._fanout):
                if c == cb:
                    del self._fanout[i]
                    break
            else:
                return
        if self._native is not None:
            _native.source_remove_fanout(self._native, native_cb)

    def get_pump_stats(self) -> tuple[int, int]:
        """(frames grabbed, frames dropped) since the last call; both reset
        on read. Without a running pump, (1, 0) per call so the pipeline's
        metrics still tick."""
        if not self._pump_runs():
            return 1, 0
        if self._native is None:
            return 0, 0
        grabbed, dropped = _native.source_pump_stats(self._native)
        return int(grabbed), int(dropped)

def _schema_logged(call):
    """``call()``; a recording of schema 3 refused by the library is logged as the reference's
    ``_check_recording_schema`` logs it (a WARNING of ``depz_camera_sdk.sources.recording_schema``,
    the error's text) before the ``recording_needs_migration`` error goes on."""
    try:
        return call()
    except DepzError as e:
        if e.code is ErrorCode.RECORDING_NEEDS_MIGRATION:
            _SCHEMA_LOGGER.warning("%s", e)
        raise
