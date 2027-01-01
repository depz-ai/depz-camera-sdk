# SPDX-License-Identifier: Apache-2.0
"""The pipeline: ``source`` -> decode -> rectify -> stages -> :class:`FramePacket`,
over ``depz_pipeline_*``.

The reference's interface: construction does no I/O, ``start()`` opens the source,
``get(timeout)`` gives a :class:`FramePacket` or ``None`` (nothing in time; or the end
of a recording that does not loop, then :attr:`Replay.at_eof`), ``stop()`` is
idempotent, one ``start()`` per instance. Images are read-only NumPy views of the
native frame (zero copy). The records are the reference's own (``types.py``).
"""
from __future__ import annotations

import threading
from typing import Iterable, Optional

from .. import _native
from .. import progress as _progress
from .._context import RECAL_MODE, context, tell, term_bits
from .._native_errors import _BY_NUMBER
from .._settings import current_settings
from ..calibration import Calibration, ViewGeometry
from ..errors import DepzError, ErrorCode, _choice
from ..sources.base import FrameSource
from ..sources.mkv_source import MkvSource, _source_info, _timeout_ms, _timing
from ..sources.types import SourceInfo
from . import _extensions
from ._point_time import FrameRows
from .handles import ControlSet, Recalibration, Recording, Replay
from .stage import Stage
from .types import (Correction, ErrorInfo, FramePacket, Intrinsics, PipelineConfig, PipelineInfo,
                    PipelineMetrics, RecalibrationConfig, RecalibrationProfile, Stream)

__all__: list = []          # internal: the API is the package's __all__

_STREAM_BITS = {Stream.RAW: _native.STREAM_RAW, Stream.RECTIFIED: _native.STREAM_RECTIFIED,
                Stream.DISPARITY: _native.STREAM_DISPARITY, Stream.DEPTH: _native.STREAM_DEPTH,
                Stream.CLOUD: _native.STREAM_CLOUD}


# What each stream needs (the reference's _STREAM_DEPS, transitive; its order).
_STREAM_NEEDS = {Stream.RAW: (), Stream.RECTIFIED: (), Stream.DISPARITY: (),
                 Stream.DEPTH: (Stream.DISPARITY,), Stream.CLOUD: (Stream.DISPARITY, Stream.DEPTH)}


def _stream_bits(streams: "Optional[Iterable[Stream | str]]") -> int:
    """The C bits; None (the default) is 0: depth with stages, rectified without."""
    if streams is None:
        return 0
    bits = 0
    for s in streams:
        bits |= _STREAM_BITS[Stream(s)]
    return bits


def _streams_of(bits: int) -> "frozenset[Stream]":
    return frozenset(s for s, b in _STREAM_BITS.items() if bits & b)


_PROFILE = {RecalibrationProfile.NORMAL: 1, RecalibrationProfile.LIGHT: 2}
# PipelineConfig.output_drop_policy -> depz_drop_policy (None: DEPZ_DROP_SOURCE_DEFAULT, the
# native SDK resolves it from the source as the reference does)
_DROP_POLICY = {"drop_oldest": 0, "block": 1, None: 2}


def _recal_plain(c: "RecalibrationConfig") -> dict:
    return {"mode": RECAL_MODE[c.mode.value], "profile": _PROFILE[c.profile],
            "persist": c.persist, "web_copy": c.web_copy, "held_terms": term_bits(c.held_terms)}


def _stage_config(stages) -> dict:
    """What the stages put into depz_pipeline_config_t when the native pipeline is made: the
    depth stage's region, ``disparity_offset_px`` and ``mono_eye`` (its
    ``_depz_pipeline_config()``; the C API keeps them in the pipeline's configuration)."""
    cfg = {"roi": None, "disparity_offset_px": 0, "mono_eye": "default"}
    for st in stages:
        own = getattr(st, "_depz_pipeline_config", None)
        if own is not None:
            cfg.update(own())
    return cfg


def _packet(frame: "_native.Frame", source) -> FramePacket:
    """The packet of a frame of the library; ``source``: the pipeline's."""
    i = frame.info()
    img = frame.image
    packet = FramePacket(
        frame_number=i["frame_number"], pts_us=i["pts_us"], source_frame_idx=i["source_frame_index"],
        timing=_timing(frame.timing()),
        left=img(_native.IMAGE_LEFT), right=img(_native.IMAGE_RIGHT),
        rectified_left=img(_native.IMAGE_RECTIFIED_LEFT), rectified_right=img(_native.IMAGE_RECTIFIED_RIGHT),
        disparity=img(_native.IMAGE_DISPARITY), depth=img(_native.IMAGE_DEPTH),
        point_cloud=img(_native.IMAGE_POINT_CLOUD), roi=i["roi"], right_shift_px=i["right_shift_px"],
        is_snapshot=i["is_snapshot"], eye=i["eye"],
        intrinsics=None if i["intrinsics"] is None else Intrinsics(*i["intrinsics"]),
        calibration=None if (c := _native.frame_calibration(frame)) is None else Calibration._of_native(c, read_only=True),
        view=None if (v := _native.frame_view(frame)) is None else ViewGeometry._of_record(v))
    if packet.calibration is not None:
        packet.calibration._picture_rows = FrameRows(frame, packet, source)
    return packet


class Pipeline:
    """The SDK's pipeline: ``source`` → decode → rectify → ``stages`` →
    :class:`FramePacket`. Captures from any :class:`FrameSource` (a live
    camera, ``CameraSource(find_camera(serial), mode)``, or a recording,
    ``MkvSource(path)``), rectifies each frame once with the unit's
    calibration, keeps the calibration aligned (:attr:`recalibration`),
    records (:attr:`recording`) and replays (:attr:`replay`); its stages add
    their streams (``Pipeline(source, [DepthStage(build_inference(...))])``:
    depth). Without stages it hands out the rectified and raw frames.
    :func:`build_pipeline` builds one from a description (data).

    Construction does no I/O: the source and the stages are built by the
    caller, and ``config`` (:class:`PipelineConfig`) says how it runs. The
    source is opened and the stages warmed up in :meth:`start`; frames come
    out of :meth:`get`; :meth:`stop` ends it.

    Single-shot: one ``start()`` … ``stop()`` per instance — ``stop()``
    shuts the stages down, and so does a ``start()`` that fails; a second
    ``start()`` raises ``DepzError`` (``invalid_state``). To change the
    source or a model, build a new pipeline. ``stop()`` is the thread
    boundary: once it returns, no thread of the SDK touches the pipeline.

    Runtime changes: :meth:`controls` (per scope), :meth:`set_stream_enabled`,
    :meth:`set_calibration`, :meth:`apply_correction`, a stage's own
    (:meth:`stage`); a running pipeline applies them between frames.
    :meth:`info` and :attr:`metrics` describe it."""

    def __init__(self, source: FrameSource, stages: "Iterable[Stage]" = (),
                 config: Optional[PipelineConfig] = None) -> None:
        from ..sources.camera_source import CameraSource
        if not isinstance(source, (FrameSource, MkvSource, CameraSource)):
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                            f"source must be a FrameSource (MkvSource(path), ...), got "
                            f"{type(source).__name__}")
        if config is None:
            config = PipelineConfig()
        elif not isinstance(config, PipelineConfig):
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "config must be a PipelineConfig or None")
        self._source = source
        self._config = config
        # bound once the pipeline has its source and config, as the reference: a stage's
        # _bind may read them (DepthStage._bind: pipeline.source)
        self._stages: "tuple[Stage, ...]" = _extensions.bind_stages(self, stages)
        # The streams a frame wants (StageFrame.wanted): the native pipeline's, kept
        # here so a stage's callback never asks the library for them.
        self._wanted: "frozenset[Stream]" = self._streams_asked()
        self._native: "Optional[_native.Pipeline]" = None
        self._started = False
        self._stopped = False
        # the source's SourceInfo as of its open (the reference's _info): read at start, again
        # while it runs (a reopen), kept after stop (the closed source has none to give)
        self._source_info_now: Optional[SourceInfo] = None
        self._recording = Recording(self)
        self._replay = Replay(self) if getattr(source, "is_seekable", False) else None
        self._recal = Recalibration(self, config.recalibration if config.recalibration is not None
                                    else current_settings().recalibration_config(
                                        live=bool(source.is_live)))
        # Made now, as the reference checks at construction: a recording that
        # cannot be read (not_found, ...) or carries no calibration
        # (no_calibration) is refused here.
        self._handle()

    def _handle(self) -> "_native.Pipeline":
        if self._native is None:
            c = self._config
            source = self._source._depz_handle() if isinstance(self._source, FrameSource) \
                else self._source._handle()
            self._native = _native.Pipeline.create(
                source, _stream_bits(self._streams_asked()), c.max_output_queue,
                c.pipeline_depth or 0, _DROP_POLICY[c.output_drop_policy], c.photo_mode,
                _recal_plain(self._recal.config),
                -1.0 if c.no_frames_after_s is None else float(c.no_frames_after_s),
                *(c.canvas_size[::-1] if c.canvas_size is not None else (0, 0)),
                stages=_extensions.native_stages(self, self._stages),
                engine_stall_after_s=-1.0 if c.engine_stall_after_s is None else float(c.engine_stall_after_s),
                **_stage_config(self._stages))
            self._take_source_controls(source)
        return self._native

    def _take_source_controls(self, source: "_native.Source") -> None:
        """The controls the program changed on the source's calibration object before it made this
        pipeline (``source.base_calibration.control_set("rectify_alpha", -1)``): the reference's
        pipeline starts from a copy of that object. The library reads the source's calibration
        itself and knows nothing of the object, so what differs is set on the pipeline."""
        given, own = self._source.active_calibration, _native.source_base_calibration(source)
        if own is None or getattr(given, "_native", None) is None:
            return                      # a program's own source gives the library its object itself
        now = {d["name"]: d["value"] for d in own.controls()}
        changed = {d["name"]: d["value"] for d in given._native.controls()
                   if d["name"] in now and d["value"] != now[d["name"]]}
        if changed:
            self.controls("calibration").set_many(changed)

    def _streams_asked(self) -> "frozenset[Stream]":
        """``PipelineConfig.streams``; ``None`` (the reference from R10-5): the depth with
        stages, the rectified eyes without."""
        streams = getattr(self._config, "streams", None)
        if streams is not None:
            return frozenset(streams)
        return frozenset({Stream.DEPTH} if self.stages else {Stream.RECTIFIED})

    # ---- lifecycle ----

    def start(self, progress: Optional[_progress.Progress] = None) -> None:
        """Open source, warm the stages up, spawn worker.

        ``progress(event)`` is told, on the caller's thread, the steps ``"camera"``
        (the source is opened) and ``"prepare"`` (the ``"warmup"`` of the stages' engines: a
        first compile on some engines takes a minute); a true return cancels the start (``DepzError`` ``aborted``) —
        :mod:`depz_camera_sdk.progress`. Without one: the function of
        :func:`~depz_camera_sdk.set_progress`, else a line in a terminal.

        If any step fails the pipeline is torn down exactly as
        :meth:`stop` would (source closed, warmup joined, stages shut
        down) before the error propagates — a failed start holds no
        resources, and the instance is spent like a stopped one.

        A pipeline is started once: stop(), a failed start and a crashed
        worker abort and shut down its stages, which cannot run again. A
        second start() raises ``DepzError`` (``invalid_state``); build a new pipeline."""
        handle = self._handle()
        if self._started:
            # the refusals are the library's (the reference's: already running, a worker stop()
            # gave up on still alive, a stopped pipeline cannot be started again)
            handle.start()
            raise DepzError(ErrorCode.INVALID_STATE, "a stopped pipeline cannot be started again")
        _extensions.before_start(self)
        self._started = True
        try:
            with _progress.reporting(progress):
                handle.start(tell, context(), own_display=_progress.own() is not None)
        except BaseException as e:
            if handle.info()["is_running"]:
                handle.stop()           # Ctrl+C at the very end: the library had started it
            self._stopped = True
            _extensions.after_stop(self)
            kept = _extensions.raised(e.code.number, e.message) if isinstance(e, DepzError) else None
            if kept is not None and kept[0] is not e:
                raise kept[0] from None
            raise
        self._source_info()

    def stop(self) -> None:
        """Stop the worker and release the source, the engine and any
        recording. Idempotent. Also the cleanup call after a worker
        crash (:attr:`is_running` already False, :attr:`last_error` set):
        the device and the engine stay held until this runs. Called on the
        pipeline's own worker (inside a stage's ``process``) it does not wait
        for the worker, which ends after that call; called inside
        :meth:`start` (a stage's ``warmup`` or ``prepare``, a source's
        ``open``) that start ends with ``DepzError`` ``aborted``."""
        if self._native is None or not self._started:
            return
        first, self._stopped = not self._stopped, True
        if first:
            _extensions.abort(self)
        try:
            self._native.stop()     # also after a stop in a stage's call: this one waits for its end
        finally:
            _extensions.after_stop(self, shutdown=first)

    def __del__(self) -> None:
        # Dropped while it runs, and the last reference went on the library's own thread (a
        # stage's callback held the pipeline for a moment): the worker cannot wait for its own
        # end. A thread of ours stops the pipeline and holds it, its source and its stages
        # until they are closed. Elsewhere the native handle's release stops it, at once.
        if getattr(self, "_native", None) is not None and self._started and not self._stopped \
                and isinstance(threading.current_thread(), threading._DummyThread):
            threading.Thread(target=self.stop, name="depz-pipeline-end", daemon=True).start()

    def reset_camera_source(self) -> bool:
        """Close and reopen the underlying capture device in place.

        Recovers a wedged camera — e.g. the UVC auto-exposure fault that
        emits uniform frames until the device is power-cycled (the
        "unplugging fixes it" bug). Live sources only; a no-op (returns
        ``False``) for replay/mock sources. The worker keeps running: its
        ``grab()`` returns ``None`` during the brief reopen gap, which it
        already tolerates, so this is safe to call on a running pipeline.

        Frame geometry is unchanged across a same-device reopen, so no
        calibration rebuild is needed. Returns ``True`` if a reopen was
        performed; ``False``, touching nothing, before :meth:`start` and
        after :meth:`stop` (the source stays closed).

        The pipeline also calls it by itself, on a thread of its own, when a
        live source delivers no frames (:attr:`PipelineConfig.no_frames_after_s`,
        :meth:`_auto_reopen`). The open may hang (a camera that sends nothing):
        a call here then waits as long; :meth:`stop` does not (the automatic
        reopen's thread closes the source when its open returns)."""
        if self._native is None or not self._started or self._stopped:
            return False
        return self._native.reset_camera_source()

    def get(self, timeout: Optional[float] = None) -> Optional[FramePacket]:
        """Pop the next :class:`FramePacket` from the output queue.

        Default ``timeout=None`` blocks until a packet arrives; it
        returns ``None`` only when there is nothing more to wait for —
        the pipeline is not running, or a replay reached end-of-file
        (:attr:`Replay.at_eof`). A camera the pipeline has given up on
        (no frames, also after it reopened it:
        :attr:`PipelineConfig.no_frames_after_s`) raises ``DepzError``
        ``no_frames`` (details ``seconds``, ``camera_resets``) instead of
        waiting for ever. Pass an explicit ``timeout=<seconds>`` to
        treat a slow / hung worker as a watchdog event — the call
        returns ``None`` when no packet shows up in that window.
        One consumer: call it from one thread."""
        # Not whether the worker still runs (is_running): a worker that failed has left its
        # last frames in the queue, and the library gives them, then the failure.
        if self._native is None or not self._started or self._stopped:
            return None
        try:
            frame, _ = self._native.get(_timeout_ms(timeout))
        except DepzError as e:
            if e.code is ErrorCode.INVALID_STATE:  # the run ended with no failure, or stopped meanwhile
                return None
            raise
        return None if frame is None else _packet(frame, self._source)

    # ---- photo mode ----

    def request_photo(self) -> None:
        """Photo mode (the ``pipeline`` control ``photo_mode``): run the
        model on the next frame. The packet that carries its result has
        :attr:`FramePacket.is_snapshot` set (:meth:`wait_photo` waits for
        it). Outside photo mode the model runs on every frame and this
        does nothing.

        Repeated requests before the photo is taken ask for one photo.
        Returns at once: a burst of requests during a slow inference lands
        in the command queue together and is merged there."""
        self._handle().request_photo()

    def wait_photo(self, timeout: Optional[float] = None) -> Optional[FramePacket]:
        """The packet of the photo :meth:`request_photo` asked for: the next
        one with :attr:`FramePacket.is_snapshot`, dropping the preview
        packets before it. ``None`` when ``timeout`` seconds pass (``None``:
        no limit) or the pipeline stops. Outside photo mode no packet is a
        photo — use :meth:`get`."""
        if not self.is_running:
            return None
        try:
            frame, _ = self._native.wait_photo(_timeout_ms(timeout))
        except DepzError as e:
            if e.code is ErrorCode.INVALID_STATE:   # stopped while waiting: the reference's None
                return None
            raise
        return None if frame is None else _packet(frame, self._source)

    def __enter__(self) -> "Pipeline":
        self.start()
        return self

    def __exit__(self, exc_type, exc_val, exc_tb) -> None:
        self.stop()

    def __iter__(self):
        if not self.is_running:
            raise DepzError(ErrorCode.INVALID_STATE, "the pipeline is not running")
        while True:
            pkt = self.get()
            if pkt is None:
                return
            yield pkt

    # ---- what it is doing ----

    @property
    def is_running(self) -> bool:
        """True while the worker thread is alive. False after a worker
        crash (see :attr:`last_error`) — :meth:`stop` must still be
        called then to release the source and the engine."""
        return self._native is not None and self._started and not self._stopped \
            and self._native.info()["is_running"]

    @property
    def source(self) -> FrameSource:
        """The frame source this pipeline reads from — for querying it
        (``duration_us``, ``is_mono``, …). The pipeline owns its lifecycle
        once started: do not ``open()`` / ``close()`` it or call ``grab()``
        on it while the pipeline is running."""
        return self._source

    @property
    def stages(self) -> "tuple[Stage, ...]":
        """The stages, in the order they run on every frame."""
        return self._stages

    def stage(self, name: str) -> Stage:
        """The stage named ``name``; ``DepzError`` ``not_found`` when there is none."""
        for st in self._stages:
            if st.name == name:
                return st
        raise DepzError(ErrorCode.NOT_FOUND, f"no stage {name!r}; stages: {[st.name for st in self._stages]}",
                        {"stage": str(name)})

    @property
    def last_error(self) -> Optional[ErrorInfo]:
        """What went wrong (:class:`ErrorInfo`), or ``None`` while healthy.
        Set when the worker dies on an unhandled exception (:attr:`is_running`
        then False; :attr:`ErrorInfo.detail` has the traceback); while it
        runs, when a stage raises in ``process`` or in its pending's
        ``finish`` (that frame is dropped; the code is the exception's
        ``DepzError`` code, ``internal`` for any other exception (a bug), the
        message ``"Type: message"``; cleared when a
        later frame gets through its stages), or with the code ``no_frames`` when a live source has delivered no
        frame for :attr:`PipelineConfig.no_frames_after_s` seconds (a camera is
        then reopened once, and the pipeline gives up on it when that does not
        help either; cleared when frames come again); cleared by :meth:`start`. Poll together
        with :attr:`is_running` to tell "stopped on request", "stalled" and
        "crashed" apart."""
        if self._native is None:
            return None
        e = self._native.last_error()
        if e is None:
            return None
        # detail: the traceback of what a program's own callback raised (the source's grab
        # that ended the run, a stage's failure), as the reference's; None otherwise
        kept = _extensions.raised(e[0], e[1])
        return ErrorInfo(code=_BY_NUMBER.get(e[0], ErrorCode.INTERNAL), message=e[1],
                         detail=kept[1] if kept is not None else None)

    @property
    def active_calibration(self) -> Calibration:
        """The calibration in effect right now: the source's, with every
        change made since (controls, :meth:`set_calibration`,
        :meth:`apply_correction`, recalibration's corrections, a replay's
        recorded history). What the worker rectifies each frame with, and
        what to use for any geometry question."""
        return Calibration._of_native(self._handle().calibration())

    def info(self) -> PipelineInfo:
        """What the pipeline runs, as of now (:class:`PipelineInfo`): the
        source, the stages (each one's :meth:`Stage.info`), the streams, the
        canvas fit; the model, its engine and input, the region and the
        filters of a depth stage."""
        i = self._handle().info()
        cal = self.active_calibration
        h, w = (int(v) for v in i["input_size"])  # before the first canvas: the size it will have
        k = i["canvas_intrinsics"]
        fields: dict = dict(
            source=self._source_info(),
            model=str(i["model"]),
            model_label=str(i["model_label"]),       # the C info's (the depth stage's, as Stage.info names it)
            engine=i["engine"] or None,
            input_size=(h, w),
            max_disparity_px=None,
            disparity_offset_verified=False,
            roi=None,
            streams=_streams_of(i["streams"]),
            filters=(),
            canvas_fit_mode=cal.canvas_fit_mode,
            mono_eye_applies=False,
            canvas_layout=cal._canvas_layout,
            canvas_intrinsics=None if k is None else Intrinsics(*(float(v) for v in k)),
            stages=tuple(st.info() for st in self._stages),
            depth_scale_kind=str(i["depth_scale_kind"]),   # the C info's (the depth stage's)
            eyes_view=str(i["eyes_view"]),
            nearest_m=i["nearest_m"],
        )
        for st in self._stages:
            fields.update(st._pipeline_info())
        return PipelineInfo(**fields)

    @property
    def metrics(self) -> PipelineMetrics:
        """The live performance counters (a snapshot)."""
        return PipelineMetrics(**self._handle().metrics())

    def _source_info(self) -> Optional[SourceInfo]:
        """The library's SourceInfo of the open source (its clock_domain: the source's own,
        a program's source included, else "unknown"); after stop, the last one read."""
        if self._started and not self._stopped:
            self._source_info_now = _source_info(self._handle().source_info())
        return self._source_info_now

    @property
    def streams(self) -> "frozenset[Stream]":
        """Every :class:`Stream` the packets carry now (:meth:`set_stream_enabled` switches one)."""
        return _streams_of(self._handle().info()["streams"])

    def set_stream_enabled(self, stream: "Stream | str", enabled: bool,
                           *, cascade: bool = False) -> "tuple[bool, str]":
        """Switch one :class:`Stream` of the packets on or off.

        Switching on also switches on what it needs (``depth`` needs
        ``disparity``). Switching off is refused while a stream that
        needs this one is on, unless ``cascade=True`` — then those go off
        with it.

        Returns ``(applied, reason)``: ``(True, "")`` when the change was
        made, ``(False, "depended on by: …")`` when it was refused.
        :meth:`info` has the resulting set (``streams``)."""
        name = _choice(Stream, stream, "stream")
        bit = _STREAM_BITS[name]
        now = self._handle().info()["streams"]
        want = now | bit                       # what it needs too, also when it is on already
        for s in _STREAM_NEEDS[name]:
            want |= _STREAM_BITS[s]
        if not enabled:
            # The reference's _apply_stream_enabled: off is refused while a stream that is on
            # needs this one, whether or not this one is on itself (the C call takes the whole
            # set, in which a stream's needs are implied: the per-stream rule is here).
            downstream = [s for s, needs in _STREAM_NEEDS.items()
                          if name in needs and now & _STREAM_BITS[s]]
            if downstream and not cascade:
                return False, "depended on by: " + ", ".join(s.value for s in downstream)
            want = now & ~bit
            for s in downstream:
                want &= ~_STREAM_BITS[s]
        try:
            self._native.set_streams(want, cascade)
        except DepzError as e:
            by = e.details.get("depended_on_by")
            if e.code is not ErrorCode.INVALID_ARGUMENT or not isinstance(by, int):
                raise
            # the reference's words, its streams in its order (raw ... cloud)
            return False, "depended on by: " + ", ".join(
                s.value for s, b in _STREAM_BITS.items() if by & b)
        self._wanted = _streams_of(self._native.info()["streams"])
        return True, ""

    def set_calibration(self, calibration: Calibration) -> None:
        """Rectify with ``calibration`` from now on (the camera's own one
        is left as it is). It is the calibration online recalibration
        corrects from then on, starting from no correction, and a camera's
        stored correction no longer applies to it. A recording notes the
        change with its next frame.

        A stereo source needs a stereo calibration, and a calibration of
        another lens model than the one in force (its class: an OpenCV one,
        5 or 8 terms, is one model here) is not taken either (``DepzError``
        ``invalid_argument``; nothing changes)."""
        if not isinstance(calibration, Calibration):
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "calibration must be a Calibration")
        self._handle().set_calibration(calibration._handle())

    def apply_correction(self, correction: Correction) -> None:
        """Correct the source's calibration by ``correction`` (the eyes
        turned by its angles; :class:`Correction`) — absolute against the
        source's calibration, so applying it twice changes nothing. Like
        :meth:`set_calibration`, the result is what recalibration corrects
        from then on. Stereo only (``DepzError`` ``unavailable``
        otherwise); terms that are not finite numbers are refused
        (``invalid_argument``; nothing changes)."""
        if not isinstance(correction, Correction):
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "correction must be a Correction")
        self._handle().apply_correction(float(correction.pitch), float(correction.roll), float(correction.yaw),
                                        float(correction.ty))

    @property
    def recording(self) -> Recording:
        """Record the camera to an MKV file (:class:`Recording`)."""
        return self._recording

    @property
    def replay(self) -> Optional[Replay]:
        """Pause, seek and step a recording (:class:`Replay`); ``None`` for
        a live camera."""
        return self._replay

    @property
    def recalibration(self) -> Recalibration:
        """Online recalibration of the stereo calibration: its settings
        (``config`` / ``configure``), ``status()``, ``history()``,
        ``samples()``, ``trigger()``, ``reset_correction()`` and
        ``set_reference_distance()``. Always present;
        ``recalibration.status().available`` is False for a mono camera."""
        return self._recal

    def controls(self, scope: str) -> ControlSet:
        """The controls of one ``scope`` (:class:`ControlSet`):
        ``"pipeline"``, ``"calibration"``, ``"camera"``, ``"view"`` (the view
        window of a wide-angle calibration), ``"stage:<name>"``
        (a stage's own) and the scopes a stage adds (the depth stage:
        ``"inference"``, ``"filter:<slug>"``, :attr:`PipelineInfo.filters`).
        An unknown scope raises ``DepzError`` ``not_found``."""
        return ControlSet(self, scope)
