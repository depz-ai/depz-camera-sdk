# SPDX-License-Identifier: Apache-2.0
"""A live camera as a source (the reference's ``CameraSource``) over
``depz_source_create_camera``. The library opens the device and times the frames;
``grab`` gives the camera's bytes as a :class:`RawFrame`, ``decode_to_bgr`` its picture."""
from __future__ import annotations

import json
import logging
import math
import threading
import weakref
from collections import deque
from typing import TYPE_CHECKING, Any, Callable, Optional

import numpy as np

from .. import _native, _runtime
from ..errors import DepzError, ErrorCode
from .base import FrameSource
from ..timing.uvc_meta import _of_binding as _uvc_frame_time
from .mkv_source import _frame_record, _source_info, _timeout_ms, _timing
from .types import RawFrame, SourceInfo, SourceStats

if TYPE_CHECKING:
    from .._controls import Control
    from ..calibration import Calibration
    from ..cameras import CameraInfo
    from ..cameras._modes import CaptureMode

__all__: list = []          # internal: the API is the package's __all__


def _json_value(v: Any) -> Any:
    """A value of initial_controls as JSON: what the library reads with float() at open
    (a number, a bool, a text); another object as its float(), None when it has none (the
    library then warns of it and skips it, as the reference's float() failing). A NaN or an
    infinity is no JSON: its text ("nan"), which the library reads as the number."""
    if v is None or isinstance(v, (bool, int, str)):
        return v
    try:
        number = float(v)
    except (TypeError, ValueError):
        return None
    return number if math.isfinite(number) else str(number)


class _CameraControls:
    """A live camera's control handle (the reference's ``CameraSource.camera_controls``:
    ``get`` / ``set`` by canonical name) over ``depz_source_control_get / _set_number``."""

    def __init__(self, source: "_native.Source") -> None:
        self._source = source

    def get(self, name: str) -> Optional[float]:
        """The control's value read from the device, or ``None`` when it could not be read."""
        return _native.source_control_get(self._source, str(name))

    def set(self, name: str, value: float) -> bool:
        """Writes the value (as a whole number); ``False`` when the camera refused it. A
        storage control (the stored calibration correction) is read-only here:
        :class:`DepzError` ``invalid_argument``."""
        return _native.source_control_set(self._source, str(name), float(value))


_pump_logger = logging.getLogger("depz_camera_sdk.sources.base")   # the reference's PumpedSource._pump_logger


def _raw_frame(frame: "_native.Frame") -> RawFrame:
    """A library frame (grabbed, or the pump's for a fan-out) as a :class:`RawFrame`."""
    info = frame.info()
    return RawFrame(payload=frame.payload(), pts_us=info["pts_us"], sequence=info["sequence"],
                    source_frame_idx=info["source_frame_index"], timing=_timing(frame.timing()),
                    frame_record=_frame_record(info.get("frame_record")),
                    device_time=_uvc_frame_time(info.get("device_time")))


_opened: "weakref.WeakSet[CameraSource]" = weakref.WeakSet()    # by open(), not closed yet


def _close_the_opened() -> None:
    """A program that ends without closing its camera: the exposure settings the camera had go back
    all the same (the reference's _finish_the_running)."""
    for source in list(_opened):
        try:
            source.close()
        except Exception:
            logging.getLogger(__name__).warning("closing a camera at exit failed", exc_info=True)


_runtime.before_exit(_close_the_opened)


class CameraSource(FrameSource):
    """Live camera capture. Constructor parameters describe the desired
    capture mode; `open()` actually grabs the device."""

    def __init__(self, camera_info: "CameraInfo", mode: "Optional[CaptureMode]" = None,
                 initial_controls: "Optional[dict[str, float]]" = None,
                 output_eye: "Optional[tuple[int, int]]" = None,
                 exposure_poll_s: float = 1.0) -> None:
        from ..cameras import CameraInfo
        if not isinstance(camera_info, CameraInfo):
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                            f"camera_info must be a CameraInfo, got {type(camera_info).__name__}")
        if mode is not None and mode.slug not in {m.slug for m in camera_info.modes}:
            raise DepzError(ErrorCode.MODE_NOT_OFFERED,
                            f"{camera_info.camera_family} does not offer {mode.slug}",
                            {"mode": mode.slug, "camera_family": camera_info.camera_family})
        self._camera_info = camera_info
        self._mode = mode if mode is not None else next(m for m in camera_info.modes if m.is_default)
        self._output_eye = tuple(output_eye) if output_eye is not None else None
        # how often the library reads the timing controls back (the reference's
        # _exposure_poll_ns; 0: only at the open)
        self._exposure_poll_ns = int(max(0.0, float(exposure_poll_s)) * 1e9)
        self._initial_controls: dict = dict(initial_controls or {})
        self._native: "Optional[_native.Source]" = None
        self._open = False
        self._info: Optional[SourceInfo] = None
        # The last frames grab() gave, each with the library's: decode_to_bgr takes its picture from
        # there, once (metered by the automatic exposure, counted when damaged); an older one's bytes
        # are decoded by themselves. Few: each keeps the frame's bytes.
        self._grabbed: "deque[tuple[RawFrame, _native.Frame]]" = deque(maxlen=4)
        self._grabbed_lock = threading.Lock()
        # add_fanout's callbacks: (the program's, the library's wrapper of it)
        self._fanout: list = []
        self._fanout_lock = threading.Lock()
        self._eye_rotations_deg: "tuple[int, int]" = (0, 0)
        self._eyes_swapped = False
        self._camera_layout: "tuple[tuple[int, int], bool]" = ((0, 0), False)

    def _handle(self) -> "_native.Source":
        if self._native is None:
            w, h = self._output_eye if self._output_eye is not None else (0, 0)
            from ..calibration import Calibration as _Calibration
            camera, given = self._library_camera()
            facts = camera.info()
            self._camera_layout = (facts["eye_rotations_deg"], facts["eyes_swapped"])
            native = _native.source_camera(camera, self._mode.slug, int(w), int(h))
            cal = self._camera_info.base_calibration
            # (a CameraInfo without a loaded calibration of its own: the camera's)
            if given and isinstance(cal, _Calibration) and cal._native is not None:
                _native.source_set_base_calibration(native, cal._native,
                                                    self._camera_info._base_record is not None)
            if self._initial_controls:
                _native.source_set_initial_controls_json(native, json.dumps(
                    {str(k): _json_value(v) for k, v in self._initial_controls.items()}))
            _native.source_set_exposure_poll_ns(native, self._exposure_poll_ns)
            self._native = native
        return self._native

    def _library_camera(self) -> "tuple[_native.Camera, bool]":
        """The library's camera of this source and whether its base calibration is given
        by the program. The camera discovery resolved, when the CameraInfo is its (its
        base_calibration the very object resolved), else the camera attached now with its
        serial, as the reference opens every camera by its serial (``camera_not_found``
        when it is not attached); then the CameraInfo's own base_calibration is the
        source's (``depz_source_set_base_calibration``), with the camera's correction store
        while ``_base_record`` is set (the reference's ``correction_store_for``)."""
        from ..cameras import _resolved_camera
        from .. import _context
        info = self._camera_info
        if not (info.serial or "").strip() and info._usb_port and info._camera_model is not None:
            # a camera opened by its USB port (camera_on_usb_port): the library's, found on the
            # port again at every open; no calibration of its own to give
            return _native.camera_on_usb_port(_context.context(), info._usb_port, info._camera_model.id), False
        resolved = _resolved_camera(info)
        if resolved is not None:
            return resolved, info._base_record is None
        serial = (info.serial or "").strip()
        if not serial:
            raise DepzError(ErrorCode.CAMERA_NOT_FOUND,
                            "a CameraInfo without a serial names no attached camera",
                            {"serial": ""})
        return _native.find_camera(_context.context(), serial), True

    def _depz_handle(self) -> "_native.Source":
        """The native source a :class:`~depz_camera_sdk.Pipeline` runs on: this camera's."""
        return self._handle()

    def open(self) -> SourceInfo:
        h = self._handle()
        h.open()
        self._open = True
        _opened.add(self)
        self._opened(h.info())
        return self._info

    def _opened(self, info: dict) -> None:
        """What an open tells: the source's info, and the eye layout a decode applies
        (eye_rotations_deg, eyes_swapped), the library's camera's: by its model and its firmware
        (``depz_camera_info_t``; the reference's at open; no turn before)."""
        self._set_eye_layout(self._camera_layout)
        self._info = _source_info(info)

    def _learn_open(self) -> None:
        if self._info is None:
            self._live()

    def _live(self) -> "Optional[dict]":
        """The library's info of this camera's source while it is open, by :meth:`open` or
        by a :class:`~depz_camera_sdk.Pipeline` that runs on it (its start opens the
        library's source itself); ``None`` while it is not open."""
        if self._native is None:
            return None
        try:
            info = self._native.info()
        except DepzError as e:
            if e.code is ErrorCode.INVALID_STATE:   # not open
                return None
            raise
        if self._info is None:
            self._opened(info)
        return info

    def grab(self, timeout: Optional[float] = 1.0) -> Optional[RawFrame]:
        """Pop the latest available frame (drops older ones).

        Blocks up to `timeout` seconds for a frame to appear if buffer
        empty. Returns None on timeout (camera momentarily silent).

        Raises :class:`DepzError` (``capture_stopped``) once the capture thread has died (device
        error, stream ended) and its last frame has been handed out —
        the camera will not produce another frame until it is reopened,
        and a silent ``None`` forever would look like a healthy but idle
        pipeline.

        During a :meth:`Pipeline.reset_camera_source` reopen gap the
        source is transiently closed — grab() returns ``None`` then, so
        the pipeline worker rides through the reset. A never-opened
        source raises — that's a caller bug, not a transient state.

        A stream whose first frames come without a JPEG header (the camera
        sends such a one now and then, for as long as it runs) is stopped
        and started again here, up to three times in a
        row: this call then takes as long as the open. An open that fails raises."""
        if self._native is None:
            raise DepzError(ErrorCode.INVALID_STATE, "CameraSource not open")
        try:
            frame, _ = self._native.grab(_timeout_ms(timeout))
        except DepzError as e:
            if e.code is ErrorCode.INVALID_STATE:       # never opened
                raise DepzError(ErrorCode.INVALID_STATE, "CameraSource not open") from None
            raise
        if frame is None:
            return None
        raw = _raw_frame(frame)
        with self._grabbed_lock:
            self._grabbed.append((raw, frame))
        return raw

    def close(self) -> None:
        with self._grabbed_lock:
            self._grabbed.clear()
        if self._native is not None and self._open:
            self._open = False
            _opened.discard(self)
            self._native.close()

    # ---- what it says about itself ----

    @property
    def frame_records_active(self) -> bool:
        """Whether this stream's exposures come from the camera's own record
        of each frame (a DEPZ Odin with the firmware feature frame-info, on
        Linux) - while the thread that reads them runs; a Varius that writes
        them into its MJPG pictures: when the last picture had one."""
        info = self._live()
        return bool(info.get("frame_records_active", False)) if info is not None else False

    @property
    def camera_info(self) -> "CameraInfo":
        """The resolved camera identity bound to this source. Always
        non-None: :meth:`__init__` rejects raw paths so this is
        guaranteed to carry path + sku + spec + calibration. Read by
        :meth:`Pipeline.start_recording` to embed the camera-info
        payload as an MKV attachment without the caller having to
        plumb anything separately."""
        return self._camera_info

    @property
    def mode(self) -> "CaptureMode":
        return self._mode

    @property
    def mode_slug(self) -> str:
        """Round-trip identifier for the capture mode (see
        :attr:`CaptureMode.slug`). Live source returns its bound mode's
        slug; recorder embeds it as a Matroska tag so replay can pick
        the same :class:`CaptureMode` from the matched
        :class:`CameraSpec`."""
        return self._mode.slug

    @property
    def fourcc(self) -> str:
        """The bytes of the frames: while open what the system delivers (macOS: ``NV12``
        for a camera's MJPEG), else the mode's."""
        info = self._live()
        return str(info.get("fourcc") or self._mode.fourcc) if info is not None else self._mode.fourcc

    @property
    def is_live(self) -> bool:
        return True

    @property
    def is_seekable(self) -> bool:
        return False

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
        # the reference's FrameSource.is_mono: the mode's, or a mono base calibration
        # (a live camera's active calibration is its base one)
        """True when the source delivers a single-eye frame (no SBS
        split). Live cameras read this from the active
        :class:`CaptureMode`; replay sources read it from the embedded
        calibration's :attr:`Calibration.is_stereo` (inverted). Default
        False keeps existing stereo sources unaffected."""
        if not self._mode.stereo:
            return True
        cal = self._camera_info.base_calibration
        return cal is not None and not getattr(cal, "is_stereo", True)

    @property
    def capture_size(self) -> "Optional[tuple[int, int]]":
        """``(width, height)`` the device actually streams — the size of
        every :attr:`RawFrame.payload`, and therefore of a recording.
        With ``output_eye`` the delivered frames (and the
        :class:`SourceInfo` from :meth:`open`) are smaller. ``None``
        until the source has been opened."""
        info = self._live()
        return None if info is None else (int(info["width"]), int(info["height"]))

    @property
    def base_calibration(self) -> "Calibration":
        """Bound calibration — same object as
        :attr:`camera_info.base_calibration`. Live cameras have no
        playback timeline so :attr:`active_calibration` returns the
        same instance."""
        return self._camera_info.base_calibration

    @property
    def active_calibration(self) -> "Calibration":
        """Same as :attr:`base_calibration` for live sources — no
        replay timeline, no history catch-up."""
        return self.base_calibration

    @property
    def t0_monotonic_ns(self) -> Optional[int]:
        """CLOCK_MONOTONIC anchor of the first emitted frame, or None
        until the pump has produced its first packet. Once set, stays
        constant for the lifetime of the source. `pts_us=0` corresponds
        to this anchor."""
        if self._native is None:
            return None
        return _native.source_anchors(self._native)["t0_monotonic_ns"]

    @property
    def t0_utc_ns(self) -> Optional[int]:
        """UTC (Unix epoch ns) of ``pts_us = 0``: on Linux exact to the host's
        wall clock (the kernel's frame time is on CLOCK_MONOTONIC, whose
        offset to UTC the source takes); on Windows and macOS the first
        frame's arrival (the capture library's clock cannot be read).
        ``None`` until the first frame. Taken again at the first frame after
        each :meth:`open` (``pts_us`` goes on across a reopen): it stays the
        UTC of ``pts_us = 0``, with the UTC offset of the current stream."""
        if self._native is None:
            return None
        return _native.source_anchors(self._native)["t0_utc_ns"]

    def stats(self) -> SourceStats:
        """The capture's counters now (:class:`SourceStats`): frames read
        from the device since the source was created, frames lost in the
        current stream (gaps in the driver's frame sequence; a frame without
        a camera-clock record counts a gap in the kernel's frame times only
        by the period the camera clock measured, never by the mode's nominal
        one; Linux only; and, on every system, a JPEG that came with a part
        missing: seen before anyone gets the frame, or when it is
        decoded), packets without a timestamp (skipped), pictures left out at
        the current stream's start."""
        if self._native is None:
            return SourceStats()
        return SourceStats(**_native.source_stats(self._native))

    # ---- the pump: fan-out and its counters (the reference's PumpedSource) ----

    def add_fanout(self, cb: Callable[[RawFrame], None]) -> bool:
        """Register a callback for every frame at full source rate, run on
        the pump thread before drop-to-latest (it must be cheap, typically
        ``queue.put_nowait``). Returns whether the pump will really call
        it; when not, the recorder takes its frames from the pipeline
        worker instead."""
        def fan(frame: "_native.Frame") -> None:
            try:
                cb(_raw_frame(frame))
            except Exception:
                _pump_logger.exception("fanout callback raised (non-fatal)")
        with self._fanout_lock:
            self._fanout.append((cb, fan))
        return bool(_native.source_add_fanout(self._handle(), fan))

    def remove_fanout(self, cb: Callable[[RawFrame], None]) -> None:
        with self._fanout_lock:
            for i, (c, fan) in enumerate(self._fanout):
                if c == cb:
                    del self._fanout[i]
                    break
            else:
                return
        if self._native is not None:
            _native.source_remove_fanout(self._native, fan)

    def get_pump_stats(self) -> tuple[int, int]:
        """(frames grabbed, frames dropped) since the last call; both reset
        on read. Without a running pump, (1, 0) per call so the pipeline's
        metrics still tick."""
        if self._native is None:
            return 0, 0
        return _native.source_pump_stats(self._native)

    # ---- decode: the captured size, output_eye, the eyes turned ----

    def decode_to_bgr(self, raw: RawFrame) -> "Optional[np.ndarray]":
        """Decode wire bytes to BGR, then resize to the delivered size
        when an ``output_eye`` target is set, then turn each eye by
        :attr:`eye_rotations_deg` (from its half: :attr:`eyes_swapped`). Overrides the base impl
        because a raw (YUYV / NV12) reshape must use the CAPTURED dims (``_info`` may
        already report the scaled size)."""
        with self._grabbed_lock:
            own = next((entry for entry in self._grabbed if entry[0] is raw), None)
            if own is not None:         # its picture becomes the caller's array: given once
                self._grabbed = deque((e for e in self._grabbed if e is not own), maxlen=self._grabbed.maxlen)
        if own is not None:
            return _native.frame_decode_bgr(own[1])
        return _native.source_decode_bgr(self._handle(), bytes(raw.payload))

    def decode_to_gray(self, raw: RawFrame, reduce: int = 1
                       ) -> "Optional[np.ndarray]":
        """Grayscale frame at the CAPTURED size divided by ``reduce`` —
        never the ``output_eye`` size. See :meth:`FrameSource.decode_to_gray`."""
        if reduce not in self._GRAY_REDUCE:
            raise DepzError(ErrorCode.INVALID_ARGUMENT, f"reduce must be 1, 2, 4 or 8, got {reduce!r}")
        return _native.source_decode_gray(self._handle(), bytes(raw.payload), int(reduce))

    @property
    def camera_controls(self) -> "Optional[_CameraControls]":
        """The camera's control handle while the source is open (``get`` / ``set`` by
        canonical name); ``None`` while it is not open or the system gave none."""
        if self._live() is None or _native.source_controls_count(self._native) == 0:
            return None
        return _CameraControls(self._native)

    def list_camera_controls(self) -> list[Control]:
        """Snapshot of every camera control on this device: the camera's
        :attr:`CameraInfo.controls` (what controls exist, their type, range
        or members, default, automatic switch; the exposures those of the
        open mode) with ``value`` read from the device now (``None`` for
        one that could not be read).

        Returns ``[]`` when the source isn't open or gave no control
        handle."""
        if self._live() is None:
            return []
        from ..pipeline.handles import _control
        return [_control(d) for d in
                _native.source_controls_list(self._native)]
