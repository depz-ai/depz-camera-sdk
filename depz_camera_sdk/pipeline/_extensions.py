# SPDX-License-Identifier: Apache-2.0
"""A program's own :class:`FrameSource` and :class:`Stage`, written in Python, under the
native pipeline: the adapters the C ABI's extension callbacks call
(``_native.source_custom`` / ``stage_custom``; ``src/native/extensions.cpp``).

The reference's semantics, and where the binding differs:

- Threads. The native worker thread calls ``grab`` / ``decode_to_bgr`` and
  ``process``, as the reference's worker does. Each call takes the GIL. ``open``
  and ``prepare`` run on the thread that calls ``start()``.
- Lifetimes. An adapter holds its source or stage weakly; the Python
  :class:`Pipeline` holds them (``source``, ``stages``). The library holds only the
  adapters, so no reference the garbage collector cannot see points back into
  Python. A stage refers to its pipeline weakly (``Stage._pipeline``), so a dropped
  pipeline is freed at once, without the cyclic gc; the stage adapter drops its own
  reference before ``process`` too. The worker holds a source or a stage strongly while
  it is in one of its methods (grab's wait, process), out of the collector's sight, and
  nothing it holds then leads back to the Pipeline.
  A stage or source that is gone (only while a pipeline is being freed) makes
  its callback fail with ``aborted``, and that frame is dropped quietly.
- Failures (R10-6, ``contracts/sdk/pipeline.md``). An exception in
  ``Stage.process`` or in ``StagePending.finish`` drops that frame only. It is
  logged (throttled, key ``pipeline.stage``), and :attr:`Pipeline.last_error`
  becomes ``(e.code, "Type: message")`` (``internal`` for an exception that is not a DepzError) until a later frame gets through.
  ``DepzError(aborted)`` is the stop path and drops the frame quietly. An exception
  in the source's ``grab`` ends the run: last_error, and ``get()`` raises it once
  the frames before it are taken.
- Asynchronous stages. ``process`` may return a :class:`StagePending`: the frame
  stays in flight (the C stage vtable's submit / wait / complete / cancel), as the
  reference's worker keeps it - polled (``done``, ``wait``) and finished (``finish``)
  on the worker, in frame order; up to ``pipeline_depth`` frames, by default one more
  than the stages' largest ``info()["parallel_runs"]`` (read once, when the native
  stage is made). A dropped frame's pending is dropped. An exception in ``done`` or
  ``wait`` drops that frame as one in ``finish`` does (the reference's worker would
  end on it).
- Copies. A source's picture is copied once into the native frame (the C ABI
  copies it, and a picture whose rows are not packed is made contiguous first).
  The canvases a stage gets (``StageFrame.left / right``) are read-only views of the
  pipeline's canvas buffers themselves (rule 3: the same buffer pair frame after frame,
  ``np.shares_memory``; without a calibration, the frame's eyes as captured), and the
  packet's images read-only views of the native frame, with no copy. A canvas's pixels
  are valid until ``process`` returns (the reference's rule: the next frames are
  rectified into the same buffer; copy what is needed later); the view holds a reference
  of its frame, which holds the buffer, so a view kept past ``process`` (or past the
  pipeline) stays readable and never dangles. Read-only, unlike the reference's
  writable buffers (``contracts/sdk/porting.md``: the library's memory is shared). A stream a stage sets
  (disparity, depth, point cloud, the rectified eyes) is copied once into the
  frame (float32; another dtype is converted, which is one more copy).
- Camera controls. A source's ``list_camera_controls`` and its ``camera_controls``
  handle are the pipeline's ``controls("camera")`` on it, as the reference's: the
  value goes to the handle's ``set`` as given (no rounding), a refusal is
  ``unavailable``, a storage control is refused before the handle sees it.
- Not in the C ABI: a program's source's timing (no ``FramePacket.timing``), and packet
  fields a stage sets other than images (``roi``, ``eye``, ``right_shift_px``).
"""
from __future__ import annotations

import json
import logging
import threading
import traceback
import weakref
from typing import Iterable

import numpy as np

from .. import _context, _native, _runtime
from ..calibration import CanvasLayout
from ..errors import DepzError, ErrorCode, details_json
from ..logging_setup import THROTTLE
from .stage import Stage, StageFrame, StageGeometry
from .types import Stream

__all__: list = []          # internal

_LOGGER = logging.getLogger("depz_camera_sdk.pipeline")

_EYE_BITS = {"left": 1, "right": 2}      # DEPZ_CANVAS_EYE_*
_STREAM_BITS = {Stream.RAW: _native.STREAM_RAW, Stream.RECTIFIED: _native.STREAM_RECTIFIED,
                Stream.DISPARITY: _native.STREAM_DISPARITY, Stream.DEPTH: _native.STREAM_DEPTH,
                Stream.CLOUD: _native.STREAM_CLOUD}

# The images a stage may set on the packet: (field, image kind, pixel type).
_OUTPUTS = (("disparity", _native.IMAGE_DISPARITY, np.float32),
            ("depth", _native.IMAGE_DEPTH, np.float32),
            ("point_cloud", _native.IMAGE_POINT_CLOUD, np.float32),
            ("rectified_left", _native.IMAGE_RECTIFIED_LEFT, np.uint8),
            ("rectified_right", _native.IMAGE_RECTIFIED_RIGHT, np.uint8))


def _code(exc: BaseException) -> ErrorCode:
    """The reference's code of a failure: a DepzError's own, any other exception ``internal``."""
    return exc.code if isinstance(exc, DepzError) else ErrorCode.INTERNAL


# The exceptions the callbacks raised, by what the library was told ((status value, message)):
# start() raises a callback's own exception as the reference does (a stage's warmup, the
# source's open), and last_error's detail is its traceback (a crash of the source's grab,
# a stage's failure). The newest few only, their frames cleared: the locals of a callback
# are stages, models and pictures, which must not outlive their pipeline here.
_RAISED_KEEP = 32
_raised: "dict[tuple[int, str], tuple[BaseException, str]]" = {}
_raised_lock = threading.Lock()


_NOT_KEPT = (ErrorCode.TIMEOUT, ErrorCode.END_OF_STREAM, ErrorCode.ABORTED)   # "nothing yet", the end, stop


def _keep_raised(number: int, message: str, exc: BaseException) -> None:
    if isinstance(exc, DepzError) and exc.code in _NOT_KEPT:
        return
    text = "".join(traceback.format_exception(type(exc), exc, exc.__traceback__))
    chained, seen = [exc], set()
    while chained:
        e = chained.pop()
        if e is not None and id(e) not in seen:
            seen.add(id(e))
            traceback.clear_frames(e.__traceback__)
            chained += [e.__cause__, e.__context__]
    with _raised_lock:
        _raised.pop((number, message), None)
        _raised[(number, message)] = (exc, text)
        while len(_raised) > _RAISED_KEEP:
            del _raised[next(iter(_raised))]


def raised(number: int, message: str) -> "tuple[BaseException, str] | None":
    """The exception (and its traceback's text) a callback raised that the library reported
    as ``(number, message)``; ``None`` when no Python callback raised it."""
    with _raised_lock:
        return _raised.get((number, message))


def _failure(exc: BaseException) -> "tuple[int, str, str]":
    """``(status value, message, details JSON)`` of an exception raised in a callback:
    the reference's ``last_error`` (the DepzError's code, otherwise ``internal``; ``"Type: message"``)."""
    code = _code(exc)
    details = exc.details if isinstance(exc, DepzError) else {}
    message = f"{type(exc).__name__}: {exc}"
    _keep_raised(code.number, message, exc)
    return code.number, message, details_json(details)


def _stage_failure(exc: BaseException) -> "tuple[int, str, str]":
    """:func:`_failure` of a stage's ``process`` / its pending's ``finish``: the library makes
    last_error's ``"Type: message"`` itself (a C stage's type: ``DepzError``), so the message
    is the exception's own and a type other than ``DepzError`` goes in the details'
    ``exception_type`` (depz.h ``depz_stage_vtable_t.process``; the library takes it out)."""
    code = _code(exc)
    _keep_raised(code.number, f"{type(exc).__name__}: {exc}", exc)   # last_error's "Type: message"
    if isinstance(exc, DepzError):
        return code.number, str(exc), details_json(exc.details)
    return code.number, str(exc), details_json({"exception_type": type(exc).__name__})


def _gone(what: str) -> DepzError:
    return DepzError(ErrorCode.ABORTED, f"the {what} is gone (its pipeline is being collected)")


def _packed(image: np.ndarray, dtype) -> np.ndarray:
    """``image`` as ``dtype`` with packed pixels in each row: itself when it is (no
    copy), else a contiguous copy."""
    a = np.asarray(image)
    if a.dtype != dtype:
        return np.ascontiguousarray(a, dtype=dtype)
    px = a.itemsize * (a.shape[2] if a.ndim == 3 else 1)
    if a.ndim >= 2 and a.strides[-1] == a.itemsize and (a.ndim == 2 or a.strides[1] == px) \
            and a.strides[0] >= px * a.shape[1]:
        return a
    return np.ascontiguousarray(a)


def _control_dict(c, value) -> dict:
    """A Control's fields for the native control callbacks, ``value`` the current one."""
    return {"name": c.name, "label": c.label, "unit": c.unit, "type": c.type,
            "min": c.min, "max": c.max, "step": c.step, "value": value,
            "default": c.default, "writable": bool(c.writable),
            "auto_companion": c.auto_companion, "updatable_by_auto": bool(c.updatable_by_auto),
            "enum_values": [(v, str(label)) for v, label in c.enum_values]}


# ---- the source ----------------------------------------------------------------------

class _SourceAdapter:
    """What the native own-source callbacks call (the worker's thread, the GIL held)."""

    __slots__ = ("_ref", "_payload", "_cal", "__weakref__")

    def __init__(self, source) -> None:
        self._ref = weakref.ref(source)
        self._payload = b""  # the last grab's RawFrame.payload (the native payload callback's)
        # the calibration the calibration callback gave last, weakly: the adapter lives as long
        # as the native source, which may outlive the interpreter's objects (a strong
        # reference kept its native handle alive past the binding's shutdown)
        self._cal = None

    def _source(self):
        s = self._ref()
        if s is None:
            raise _gone("source")
        return s

    def open(self) -> dict:
        s = self._source()
        info = s.open()
        return {"name": str(info.name), "serial": str(info.serial),
                "camera_family": getattr(info, "camera_family", None),
                "width": int(info.width), "height": int(info.height), "fps": float(info.fps),
                "is_live": bool(info.is_live), "is_stereo": not s.is_mono,
                # its clock (SourceInfo.clock_domain; the library: "unknown" when empty)
                "clock_domain": str(getattr(info, "clock_domain", "") or ""),
                # the payload's format, known at open (the library upper-cases it)
                "fourcc": str(s.fourcc)}

    def grab(self, timeout_ms: int):
        s = self._source()
        raw = s.grab(None if timeout_ms < 0 else timeout_ms / 1000.0)
        if raw is None:
            if s.at_eof:
                raise DepzError(ErrorCode.END_OF_STREAM, "the end of the source")
            raise DepzError(ErrorCode.TIMEOUT, "no frame within the time")
        self._payload = bytes(raw.payload)
        bgr = s.decode_to_bgr(raw)
        if bgr is None:   # the reference skips a frame that does not decode
            raise DepzError(ErrorCode.TIMEOUT, "a frame that does not decode (dropped)")
        if bgr.ndim != 3 or bgr.shape[2] != 3:
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "decode_to_bgr gives (h, w, 3) uint8",
                            {"shape": list(bgr.shape)})
        return _packed(bgr, np.uint8), int(raw.pts_us)

    def payload(self) -> bytes:
        """The bytes of the frame the last grab gave (RawFrame.payload), recorded as
        they are while a recording runs."""
        return self._payload

    def t0(self) -> tuple:
        """The anchors of pts_us = 0: (t0_monotonic_ns, t0_utc_ns), each None when
        not known."""
        s = self._source()
        mono, utc = s.t0_monotonic_ns, s.t0_utc_ns
        return (None if mono is None else int(mono), None if utc is None else int(utc))

    def calibration(self):
        """The source's calibration in force (FrameSource.active_calibration), asked after
        its open and after every grab: the calibration when it is another object than the
        one given last (the reference's pipeline compares identities:
        _sync_calibration_to_source), else None (unchanged). The calibration goes as
        its native handle; the library takes a copy of it."""
        cal = self._source().active_calibration
        if cal is None or (self._cal is not None and self._cal() is cal):
            return None
        handle = getattr(cal, "_handle", None)
        if handle is None:
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                            "a source's active_calibration is a depz_camera_sdk Calibration",
                            {"type": type(cal).__name__})
        native = handle()
        self._cal = weakref.ref(cal)
        return native

    def close(self) -> None:
        self._payload = b""
        s = self._ref()
        if s is not None:
            s.close()

    # The camera controls (the pipeline's controls("camera") on this source; the
    # reference's Pipeline._camera_control_get / _set on FrameSource.list_camera_controls
    # and camera_controls).

    def has_control_handle(self) -> bool:
        """Whether the source's class gives a control handle (overrides
        FrameSource.camera_controls): the library's write path then calls
        control_get / control_set."""
        from ..sources.base import FrameSource
        return type(self._source()).camera_controls is not FrameSource.camera_controls

    def controls_list(self) -> list:
        """FrameSource.list_camera_controls, each a dict of the Control's fields."""
        return [_control_dict(c, c.value) for c in self._source().list_camera_controls()]

    def control_get(self, name: str):
        """The handle's read (Pipeline._camera_control_get); a source whose handle is
        None now: the value its list gives."""
        s = self._source()
        handle = s.camera_controls
        if handle is not None:
            return handle.get(name)
        for c in s.list_camera_controls():
            if c.name == name:
                return c.value
        return None

    def control_set(self, name: str, value: float) -> bool:
        """The handle's write of the value as given (Pipeline._camera_control_set):
        whether the camera took it."""
        handle = self._source().camera_controls
        if handle is None:
            raise DepzError(ErrorCode.UNAVAILABLE,
                            "this source has no camera controls to write (a program's frames)",
                            {"name": name})
        return bool(handle.set(name, float(value)))


def native_source(source) -> "_native.Source":
    """The native source over a program's :class:`FrameSource`."""
    return _native.source_custom(_context.context(), _SourceAdapter(source))


# ---- stages --------------------------------------------------------------------------

class _StageAdapter:
    """What the native stage callbacks call (``prepare``: the thread of ``start()``;
    ``process``: the worker; the GIL held)."""

    __slots__ = ("_ref", "_pipeline", "_name", "_stall_aborted", "__weakref__")

    def __init__(self, stage: Stage, pipeline) -> None:
        self._ref = weakref.ref(stage)
        self._pipeline = weakref.ref(pipeline)
        self._name = stage.name
        self._stall_aborted = False  # cancel(): the stage's abort after engine_stalled, once

    def _stage(self) -> Stage:
        st = self._ref()
        if st is None:
            raise _gone("stage")
        return st

    def prepare(self, g: dict) -> None:
        layout = g.pop("layout")
        self._stage().prepare(StageGeometry(layout=None if layout is None else CanvasLayout(**layout), **g))

    def requested_canvas(self):
        """Stage.requested_canvas: None, or ``(width, height, eye bits, region, shift)``."""
        r = self._stage().requested_canvas()
        if r is None:
            return None
        g = r.region
        return (r.width, r.height, sum(_EYE_BITS[e] for e in r.eyes),
                None if g is None else (g.x, g.y, g.w, g.h, g.frame_width), r.right_shift_px)

    def reset(self) -> None:
        """Stage._reset: the frames lost their continuity (a seek)."""
        try:
            self._stage()._reset()
        except Exception:
            _LOGGER.exception("stage %s reset failed (non-fatal)", self._name)

    def controls_list(self) -> list:
        """The stage's controls (ControlOwner), each a dict of the Control's fields."""
        st = self._stage()
        return [_control_dict(c, st.control_get(c.name)) for c in st.controls()]

    def control_set(self, name: str, value) -> None:
        """ControlOwner.control_set (on the worker, between two frames, while it runs)."""
        self._stage().control_set(name, value)

    def _log_failure(self, exc: BaseException) -> None:
        if not (isinstance(exc, DepzError) and exc.code is ErrorCode.ABORTED):
            THROTTLE.log_exception(_LOGGER, "pipeline.stage", "stage %s failed - frame dropped", self._name)

    @staticmethod
    def _put_outputs(frame: "_native.Frame", packet, before) -> None:
        for (name, kind, dtype), was in zip(_OUTPUTS, before):
            now = getattr(packet, name)
            if now is not None and now is not was:
                frame.put_image(kind, _packed(now, dtype))

    def submit(self, frame: "_native.Frame"):
        """Stage.process on the frame: None when the frame is done (its streams in the
        frame), else its run ``(pending, packet, before)``, kept by the library until
        :meth:`complete` or :meth:`cancel`."""
        from .pipeline import _packet
        st = self._stage()
        # The pipeline's canvases themselves (rule 3), read-only views, for every stage of the
        # frame (one after an asynchronous stage too: the library gives them back then); None
        # for an eye no stage reads, as the reference's.
        left = frame.image(_native.IMAGE_CANVAS_LEFT)
        right = frame.image(_native.IMAGE_CANVAS_RIGHT)
        p = self._pipeline()
        packet = _packet(frame, None if p is None else p._source)
        wanted = p._wanted if p is not None else frozenset()
        del p      # never held across the stage's process(): see Stage._pipeline
        before = [getattr(packet, name) for name, _, _ in _OUTPUTS]
        try:
            pending = st.process(StageFrame(packet, left, right, wanted))
        except Exception as e:
            self._log_failure(e)
            raise
        if pending is not None:
            return (pending, packet, before)
        self._put_outputs(frame, packet, before)
        return None

    def wait(self, run, timeout: float) -> bool:
        """StagePending.done (timeout 0, the reference's poll) or .wait(timeout)."""
        pending = run[0]
        try:
            return bool(pending.done() if timeout <= 0 else pending.wait(timeout))
        except Exception as e:
            self._log_failure(e)
            raise

    def complete(self, run, frame: "_native.Frame") -> None:
        """StagePending.finish, then the streams it set into the frame."""
        pending, packet, before = run
        try:
            pending.finish()
        except Exception as e:
            self._log_failure(e)
            raise
        self._put_outputs(frame, packet, before)

    def cancel(self, run) -> None:
        """The frame was dropped (a seek, a rebuild, stop, a failed wait): its pending is
        dropped, as the reference's worker drops its frames in flight. When the pipeline
        ended on an engine that stopped answering (``engine_stalled``, set before the worker's
        end cancels its runs), the stage's ``abort()`` is called once, on a thread of its own
        (a hung driver may block it too), as the reference's ``_check_engine_stall``."""
        p = self._pipeline()
        native = getattr(p, "_native", None) if p is not None else None
        e = native.last_error() if native is not None else None
        if e is None or e[0] != ErrorCode.ENGINE_STALLED.number or self._stall_aborted:
            return
        self._stall_aborted = True
        st = self._ref()
        if st is None:
            return

        def abort() -> None:
            try:
                st.abort()
            except Exception:
                _LOGGER.exception("stage %s abort after a stall failed (non-fatal)", self._name)
        threading.Thread(target=abort, name="depz-stall-cancel", daemon=True).start()

    def process(self, frame: "_native.Frame") -> None:
        """The synchronous form (depz_stage_vtable_t.process; the pipeline calls submit):
        the frame's pending, when there is one, waited for and finished at once."""
        run = self.submit(frame)
        if run is not None:
            while not self.wait(run, 0.1):
                pass
            self.complete(run, frame)

    def info(self) -> str:
        return json.dumps(self._stage().info(), default=str, allow_nan=False)

    def warmup(self) -> None:
        self._stage().warmup()


def bind_stages(pipeline, stages: Iterable) -> "tuple[Stage, ...]":
    """The pipeline's stages, each bound to it (``Stage._bind``, as the reference's
    constructor); a stage of another pipeline is refused (``DepzError(invalid_argument)``)."""
    stages = tuple(stages)
    for st in stages:
        if not isinstance(st, Stage):
            raise DepzError(ErrorCode.INVALID_ARGUMENT, f"a stage is a Stage, got {type(st).__name__}")
        if not st.name:
            raise DepzError(ErrorCode.INVALID_ARGUMENT, f"{type(st).__name__} has no name")
    bound = []
    try:
        for st in stages:
            st._bind(pipeline)
            bound.append(st)
    except BaseException:
        for st in bound:
            st._pipeline = None
        raise
    return stages


def _parallel_runs(stage: Stage) -> int:
    """The frames the stage computes at once: its ``info()["parallel_runs"]`` when that is
    an int above 1 (the reference's pipeline_depth rule), else 1."""
    r = stage.info().get("parallel_runs", 1)
    return r if isinstance(r, int) and not isinstance(r, bool) and r > 1 else 1


def native_stages(pipeline, stages: "tuple[Stage, ...]") -> list:
    """The native stages of the pipeline's stages: a stage the SDK runs natively
    (``_depz_native_stage``: the depth package's) as it is, a Python one over the
    stage callbacks."""
    out = []
    for st in stages:
        own = getattr(st, "_depz_native_stage", None)
        if own is not None:
            out.append(own())
            continue
        bits = 0
        for s in st.streams:
            bits |= _STREAM_BITS[Stream(s)]
        out.append(_native.stage_custom(st.name, bits, _parallel_runs(st), _StageAdapter(st, pipeline)))
    return out


# ---- the lifecycle around the native start / stop -------------------------------------

_live: "weakref.WeakSet" = weakref.WeakSet()
_live_lock = threading.Lock()


def before_start(pipeline) -> None:
    """Before the native start (the caller's thread): the pipeline is stopped at exit."""
    with _live_lock:
        _live.add(pipeline)


def abort(pipeline) -> None:
    """Before the native stop: each stage cancels its work in flight (Stage.abort)."""
    for st in pipeline._stages:
        try:
            st.abort()
        except Exception:
            _LOGGER.exception("stage %s abort failed (non-fatal)", st.name)


def after_stop(pipeline, shutdown: bool = True) -> None:
    """After the native stop: Stage.shutdown(abandon=True), once (``shutdown``). A stop made in a
    callback on the library's own thread has not ended yet: that pipeline is still stopped at exit."""
    if not isinstance(threading.current_thread(), threading._DummyThread):
        with _live_lock:
            _live.discard(pipeline)
    for st in pipeline._stages if shutdown else ():
        try:
            st.shutdown(abandon=True)
        except Exception:
            _LOGGER.exception("stage %s shutdown failed (non-fatal)", st.name)


def _stop_at_exit() -> None:
    """Stop the running pipelines when the program begins to end, while its thread pools still
    take work (the reference's _stop_the_running_pipelines): a worker left running would call a
    Python stage after concurrent.futures has closed its pools ("cannot schedule new futures
    after shutdown"), and must not wait for the GIL of an interpreter that is going away."""
    with _live_lock:
        running = list(_live)
    for p in running:
        try:
            p.stop()
        except Exception:
            _LOGGER.exception("stopping a pipeline at exit failed")


# the interpreter's earlier exit hook, before the thread pools close (not atexit: too late)
_runtime.before_exit(_stop_at_exit)
