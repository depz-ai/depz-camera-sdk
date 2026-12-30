# SPDX-License-Identifier: Apache-2.0
"""The sub-objects of a :class:`~depz_camera_sdk.pipeline.Pipeline` (the reference's
``pipeline/handles.py``): :class:`Recording`, :class:`Replay`, :class:`ControlSet` and
:class:`Recalibration`. Each is a thin view of its pipeline."""
from __future__ import annotations

import json
import logging
import math
import time
import weakref
from pathlib import Path
from typing import TYPE_CHECKING, Any, Mapping, Optional

from .. import _native
from .._controls import Control
from ..errors import DepzError, ErrorCode
from ..sources.mkv_source import _timeout_ms
from .types import (Correction, RecalibrationConfig, RecalibrationDistance, RecalibrationEvent,
                    RecalibrationGrade,
                    RecalibrationMode, RecalibrationProfile, RecalibrationReason,
                    RecalibrationSample,
                    RecalibrationState, RecalibrationStatus, RecalibrationUnavailable,
                    RecordingOptions, RecordingResult, RecordingStatus)

if TYPE_CHECKING:
    from .pipeline import Pipeline

__all__: list = []          # internal: the API is the package's __all__

_LOGGER = logging.getLogger("depz_camera_sdk.pipeline.handles")


class _PipelineView:
    """A sub-object the pipeline holds (``pipeline.recording``, ``pipeline.replay``,
    ``pipeline.recalibration``; the reference's ``_PipelineView``): it refers to its pipeline
    weakly, so the two make no reference cycle and a stopped pipeline that is no longer used
    is freed at once with its native pipeline, source, stages and models (not at the next
    cyclic garbage collection). Used after its pipeline is gone: ``DepzError`` ``invalid_state``."""

    __slots__ = ("_pipeline_ref",)

    def __init__(self, pipeline: "Pipeline") -> None:
        self._pipeline_ref = weakref.ref(pipeline)

    @property
    def _p(self) -> "Pipeline":
        p = self._pipeline_ref()
        if p is None:
            raise DepzError(ErrorCode.INVALID_STATE,
                            f"{type(self).__name__}: its pipeline is gone (keep the pipeline while you use it)")
        return p


class Recording(_PipelineView):
    """Recording what the camera delivers to an MKV file
    (``pipeline.recording``): the raw stream as it came, the camera's
    identity and calibration, the calibration changes and the camera's
    settings over time — a file that replays through a pipeline like the
    camera itself. One recording at a time."""

    __slots__ = ()

    def start(self, path: "str | Path", options: Optional[RecordingOptions] = None) -> None:
        """Start recording to ``path`` (``DepzError`` ``invalid_state``
        when a recording runs)."""
        if options is not None and not isinstance(options, RecordingOptions):
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "options must be a RecordingOptions or None")
        controls = None if options is None or options.camera_controls is None \
            else json.dumps(options.camera_controls)
        self._p._handle().recording_start(str(path), controls)

    def stop(self) -> RecordingResult:
        """Finish the recording and return its summary (a writer failure in
        :attr:`RecordingResult.error`). ``DepzError`` ``invalid_state`` when
        nothing is being recorded."""
        return RecordingResult(**self._p._handle().recording_stop())

    def pause(self) -> None:
        """Stop writing frames, keeping the file open (no-op when not
        recording)."""
        self._p._handle().recording_pause()

    def resume(self) -> None:
        """Write frames again into the same file."""
        self._p._handle().recording_resume()

    def status(self) -> Optional[RecordingStatus]:
        """The recording's progress; ``None`` when nothing is recorded."""
        s = self._p._handle().recording_status()
        if not s["path"]:
            return None
        return RecordingStatus(**s)

    def capture_still(self, path: "str | Path", *, timeout: float = 2.0) -> RecordingResult:
        """Save the next frame as a one-frame MKV at ``path``: a still with
        the calibration, replayable like any recording. Blocks until it is
        written or ``timeout`` seconds pass (then ``frames == 0``).
        ``DepzError`` ``invalid_state`` while a recording runs."""
        return RecordingResult(**self._p._handle().capture_still(str(path), _timeout_ms(timeout)))


class Replay(_PipelineView):
    """Moving through a recording (``pipeline.replay``; ``None`` for a live
    camera). Seeking and stepping need a running pipeline
    (``DepzError`` ``invalid_state`` otherwise)."""

    __slots__ = ()

    @property
    def is_paused(self) -> bool:
        """The replay is paused (also when it paused itself at its end)."""
        if self._p._native is not None and self._p.is_running:
            return bool(_native.pipeline_replay_status(self._p._native)["is_paused"])
        return bool(self._p._source.is_paused)

    @property
    def at_eof(self) -> bool:
        """The recording has been played to its end (without ``loop``) and
        every packet it produced has been taken. False again after a seek
        or a step."""
        if self._p._native is None:
            return False
        return bool(_native.pipeline_replay_status(self._p._native)["at_eof"])

    def pause(self) -> None:
        """Pause: no new frames until :meth:`resume` (a seek or a step
        still shows the frame it lands on)."""
        # A running pipeline's source is opened by the library, not by the MkvSource object
        # (whose pause() before its own open() only notes the wish): depz_replay_pause, which
        # pauses the source at once and holds the pipeline's metrics (the reference's worker).
        if self._p._native is not None and self._p.is_running:
            _native.pipeline_replay_pause(self._p._native)
        else:
            self._p._source.pause()

    def resume(self) -> None:
        """Play on from where it is."""
        if self._p._native is not None and self._p.is_running:
            _native.pipeline_replay_resume(self._p._native)
        else:
            self._p._source.resume()

    def _running(self) -> "_native.Pipeline":
        if self._p._native is None or not self._p.is_running:
            raise DepzError(ErrorCode.INVALID_STATE, "the pipeline is not running")
        return self._p._native

    def seek(self, pts_us: Optional[int] = None, *, frame: Optional[int] = None) -> None:
        """Go to a time (``pts_us``, microseconds from the first frame:
        :attr:`FramePacket.pts_us`) or to a frame by its index (``frame``,
        0-based). Give exactly one. Stateful filters start over."""
        if (pts_us is None) == (frame is None):
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "seek takes exactly one of pts_us and frame")
        if frame is not None:
            frame = int(frame)
            if self._p._native is not None and self._p.is_running:
                # the library's replay (it opens its own: the MkvSource object is not open)
                # refuses a frame outside its index, with the reference's code and words
                _native.pipeline_replay_seek_frame(self._p._native, frame)
                return
            count = int(getattr(self._p._source, "frame_count", 0) or 0)
            if not 0 <= frame < count:
                raise DepzError(ErrorCode.INVALID_ARGUMENT, f"frame {frame} is outside the recording's {count} frames",
                                {"frame": frame, "frame_count": count})
            _native.pipeline_replay_seek_frame(self._running(), frame)
        else:
            _native.pipeline_replay_seek_us(self._running(), max(0, int(pts_us)))

    def step(self, direction: int) -> None:
        """Exactly one frame forward (``+1``) or back (``-1``); pause
        first, or playing on moves past it. Stateful filters keep their
        state."""
        if direction not in (1, -1):
            raise DepzError(ErrorCode.INVALID_ARGUMENT, f"step takes +1 or -1, got {direction!r}")
        _native.pipeline_replay_step(self._running(), direction)

    def __repr__(self) -> str:
        return "Replay()"


# ── controls ────────────────────────────────────────────────────────────────────

def _scope(scope: str) -> "tuple[int, Optional[str]]":
    """``(depz_scope, owner)`` of a scope name (``DepzError`` ``not_found`` for an unknown one)."""
    from .. import _native
    fixed = {"pipeline": _native.SCOPE_PIPELINE, "calibration": _native.SCOPE_CALIBRATION,
             "camera": _native.SCOPE_CAMERA, "inference": _native.SCOPE_INFERENCE, "view": _native.SCOPE_VIEW}
    if isinstance(scope, str):
        if scope in fixed:
            return fixed[scope], None
        if scope.startswith("filter:"):
            return _native.SCOPE_FILTER, scope[len("filter:"):]
        if scope.startswith("stage:"):
            return _native.SCOPE_STAGE, scope[len("stage:"):]
    raise DepzError(ErrorCode.NOT_FOUND,
                    f"unknown control scope {scope!r}; valid: pipeline, calibration, view, camera, "
                    f"stage:<name>, inference, filter:<slug>", {"scope": str(scope)})


def _plain(value: Any) -> Any:
    """A value json does not know (a numpy scalar): its Python number; anything else its text
    (the library refuses it as the control's wrong kind, a name not applied)."""
    item = getattr(value, "item", None)
    return item() if callable(item) else str(value)


def _json_value(value: Any) -> Any:
    """A control value as JSON takes it: a numpy scalar its Python number; a NaN or an infinity
    its text ("nan", "inf": bare NaN / Infinity are not JSON; the library reads the word as the
    number, so that one name goes as the reference's set() of it does - an int control refuses NaN -
    and the others are applied)."""
    if value is None or isinstance(value, (bool, int, str)):
        return value
    if not isinstance(value, float):
        value = _plain(value)
    if isinstance(value, float) and not math.isfinite(value):
        return str(value)
    return value


def _control(d: dict) -> Control:
    return Control(type=d["type"], default=d["default"], label=d["label"], min=d["min"],
                   max=d["max"], step=d["step"], enum_values=tuple(d["enum_values"]),
                   unit=d["unit"], name=d["name"], value=d["value"], writable=d["writable"],
                   auto_companion=d["auto_companion"], updatable_by_auto=d["updatable_by_auto"])


class ControlSet:
    """The controls of one scope of a pipeline (:meth:`Pipeline.controls`):

    - ``"pipeline"`` — the pipeline's own (``photo_mode``,
      ``output_drop_policy``, ``replay_calibration_mode``);
    - ``"stage:<name>"`` — a stage's own (the depth stage's
      ``disparity_offset_px``, ``mono_eye``);
    - ``"inference"`` — the depth model's (a classical matcher's block size,
      a network's left-right check, …);
    - ``"calibration"`` — the rectification's (``rectify_alpha``,
      ``canvas_fit_mode``, …);
    - ``"view"`` — the view window's of a wide-angle camera (where it looks,
      its field of view, …);
    - ``"filter:<slug>"`` — one filter's (:attr:`PipelineInfo.filters`);
    - ``"camera"`` — the camera's own (exposure, gain, …): written to the
      device directly; a recording has its recorded values and no writes.

    :meth:`list` describes them with their current values
    (:class:`~depz_camera_sdk.Control`, ``value`` filled in). :meth:`set`
    coerces a value to the control (clamped to its range, snapped to its
    step) and returns what was applied; an unknown name raises
    ``DepzError`` ``not_found``, a value of the wrong kind ``invalid_argument``. A change of a
    running pipeline is applied between frames."""

    def __init__(self, pipeline: "Pipeline", scope: str) -> None:
        self._p = pipeline
        self._scope = scope
        self._sc, self._owner = _scope(scope)
        from .. import _native
        _native.controls_list(pipeline._handle(), self._sc, self._owner)  # unknown owner

    @property
    def scope(self) -> str:
        """The scope this set belongs to."""
        return self._scope

    def list(self) -> "list[Control]":
        """Every control of the scope, its current value in ``value``. For
        the camera: the live values (a recording: the values recorded at
        the frame played last); a control the device could not read has
        ``value`` ``None``."""
        from .. import _native
        return [_control(d) for d in
                _native.controls_list(self._p._handle(), self._sc, self._owner)]

    def get(self, name: str) -> Any:
        """The current value of one control (``DepzError`` ``not_found`` for an unknown
        name). For the camera: the value read from the device, ``None``
        when it cannot be read or the camera has no such control."""
        from .. import _native
        return _native.control_get(self._p._handle(), self._sc, self._owner, name)["value"]

    def set(self, name: str, value: Any) -> Any:
        """Change one control; returns the value applied (after coercion).
        For the camera: written to the device at once; returns the value
        read back (``None`` when it cannot be read back); ``DepzError``
        ``unavailable`` when the camera refuses it or the source has no
        writable controls (a recording); ``invalid_argument`` (``details``
        ``{"name", "reason": "storage_control"}``) for the controls that hold
        the stored calibration correction (``pan_absolute``, ``tilt_absolute``,
        ``focus_absolute``, ``zoom_absolute``): read-only here, the
        recalibration's correction store writes them."""
        from .. import _native
        h = self._p._handle()
        current = _native.control_get(h, self._sc, self._owner, name)
        if isinstance(value, str) and not current["type"] == "enum":
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                            f"{self._scope} control {name} takes a number, got {value!r}",
                            {"control": name})
        if isinstance(value, str):
            _native.control_set_text(h, self._sc, self._owner, name, value)
        else:
            try:
                number = float(value)
            except (TypeError, ValueError, OverflowError):
                raise DepzError(ErrorCode.INVALID_ARGUMENT,
                                f"{self._scope} control {name}: {value!r} is not a number",
                                {"control": name}) from None
            _native.control_set_number(h, self._sc, self._owner, name, number)
        if self._sc == _native.SCOPE_STAGE:
            self._p.stage(self._owner)._pin(name)
        return _native.control_get(h, self._sc, self._owner, name)["value"]

    def set_many(self, values: "Mapping[str, Any]") -> "list[str]":
        """Change several controls. Returns the names not applied (unknown,
        refused, a bad value: each is logged), ``[]`` when all were.

        The model's, the rectification's and a filter's are applied in one
        step of a running pipeline, in the order given (one wait, not one
        per control). For the camera the order is the one a camera needs:
        the automatic switches first (a control gated by one is not
        writable while it is on), then the rest in the camera's own order,
        unknown names last; a control that already reads the value asked
        for is not written again, unless its switch is changed here too (what
        the automatic had set by then may be another value). With
        ``exposure_ms``, ``exposure`` is ignored: the same setting twice."""
        from .. import _native
        payload = json.dumps({k: _json_value(v) for k, v in dict(values).items()}, default=_plain,
                             allow_nan=False)
        refused = json.loads(_native.controls_set_many(self._p._handle(), self._sc, self._owner, payload))
        if self._sc == _native.SCOPE_STAGE:
            for name in values:
                if name not in refused:
                    self._p.stage(self._owner)._pin(name)
        for name in refused:
            _LOGGER.warning("%s control %s=%r not applied", self._scope, name, dict(values).get(name))
        return refused

    def reset(self) -> "list[str]":
        """Every control of the scope back to its default. Returns the
        names not applied (``[]``: all were). For the camera (UVC cameras
        keep their settings across a replug): the automatic switches off
        first, so what they gate is writable, then every other control to
        its default, then the switches to theirs."""
        if self._scope == "camera":
            from .. import _native
            return json.loads(_native.controls_reset(self._p._handle(), self._sc, self._owner))
        return self.set_many({c.name: c.default for c in self.list()
                              if c.writable and c.default is not None})

    def __repr__(self) -> str:
        return f"ControlSet({self._scope!r})"


# ── recalibration ───────────────────────────────────────────────────────────────

def _ms(timeout: float) -> int:
    return max(1, int(round(float(timeout) * 1000)))


class Recalibration(_PipelineView):
    """Online recalibration of a stereo pipeline (``pipeline.recalibration``).

    Its settings are one :class:`RecalibrationConfig` (:attr:`config`,
    :meth:`configure`); :meth:`status` and :meth:`history` /
    :meth:`samples` say what it does; :meth:`trigger`,
    :meth:`reset_correction` and :meth:`set_reference_distance` act."""

    def __init__(self, pipeline: "Pipeline", config: "RecalibrationConfig") -> None:
        _PipelineView.__init__(self, pipeline)      # weakly: no cycle with the pipeline
        self._config = config

    @property
    def config(self) -> "RecalibrationConfig":
        """The settings in force."""
        return self._config

    def configure(self, config: "RecalibrationConfig") -> None:
        """Put new settings in force; they take effect at the next
        measurement. Change one field with ``dataclasses.replace``::

            r.configure(replace(r.config, mode=RecalibrationMode.MANUAL))

        After a change of the mode to ``manual`` or ``continuous`` on a
        running stream that measurement comes 3 seconds after the change,
        whatever the mode before was waiting for (``off`` measures every 10
        or 30 seconds): the camera's automatic exposure and white balance
        settle first. A fresh acquisition phase starts with it. A
        :meth:`trigger` in those seconds measures at once.

        Switching ``persist`` on stores the correction already in force too;
        leaving ``off`` stores a web copy put in force while off."""
        from .. import _native
        from .pipeline import _recal_plain
        if not isinstance(config, RecalibrationConfig):
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                            f"configure takes a RecalibrationConfig, not {type(config).__name__}")
        r = _recal_plain(config)
        _native.recal_configure(self._p._handle(), r["mode"], r["profile"], r["persist"],
                                r["web_copy"], r["held_terms"])
        self._config = config

    def status(self) -> RecalibrationStatus:
        """Current state — cheap, callable from any thread."""
        from .. import _native
        d = _native.recal_status(self._p._handle())
        history = _native.recal_history(self._p._handle(), 0.0)
        return RecalibrationStatus(
            available=d["available"],
            code=RecalibrationUnavailable(d["code"]) if d["code"] else None,
            mode=RecalibrationMode(d["mode"]), profile=RecalibrationProfile(d["profile"]),
            state=RecalibrationState(d["state"]), shape_grade=RecalibrationGrade(d["shape_grade"]),
            reason=RecalibrationReason(d["reason"]) if d["reason"] else None,
            row_misalignment_px=d["row_misalignment_px"], row_uncertainty_px=d["row_uncertainty_px"],
            distance=RecalibrationDistance(d["distance"]), distance_shift_px=d["distance_shift_px"],
            distance_uncertainty_px=d["distance_uncertainty_px"],
            distance_error_per_m=d["distance_error_per_m"],
            points=d["points"], coverage=d["coverage"], vertical_px=d["vertical_px"],
            roll_deg=d["roll_deg"], offset_px=d["offset_px"],
            correction=Correction.from_dict(d["correction"]),
            measurements=d["measurements"], corrections_applied=d["corrections_applied"],
            busy=d["busy"], measure_ms=d["measure_ms"], interval_s=d["interval_s"],
            last_event=_event(history[-1]) if history else None, error=d["error"],
            unverified_terms=dict(d["unverified_terms"]), storage=d["storage"] or "none")

    def history(self, since: float = 0.0) -> "list[RecalibrationEvent]":
        """This run's calibration changes at or after wall-clock time
        ``since``, oldest first (:class:`RecalibrationEvent`). A run is one
        pipeline: the history is kept in memory only (the last 200)."""
        from .. import _native
        return [_event(e) for e in _native.recal_history(self._p._handle(), float(since))]

    def samples(self, since: float = 0.0) -> "list[RecalibrationSample]":
        """This run's measurements at or after wall-clock time ``since``,
        oldest first (:class:`RecalibrationSample`; the last 1200, only
        those with an estimate)."""
        from .. import _native
        return [RecalibrationSample(time=d["time"], row_misalignment_px=d["row_misalignment_px"],
                                    row_uncertainty_px=d["row_uncertainty_px"],
                                    shape_grade=RecalibrationGrade(d["shape_grade"]),
                                    distance_shift_px=d["distance_shift_px"], points=d["points"],
                                    coverage=d["coverage"])
                for d in _native.recal_samples(self._p._handle(), float(since))]

    def _last_event_after(self, t0: float) -> "Optional[RecalibrationEvent]":
        events = self.history(t0)
        return events[-1] if events else None

    def trigger(self, *, wait: bool = False, timeout: float = 10.0) -> "Optional[RecalibrationEvent]":
        """Recalibrate now: measure a short burst of stereo pairs and apply
        any significant correction, whatever the mode. A term whose
        auto-correction is off (``auto_<term>``) keeps its value here too:
        switching ``auto_yaw`` off keeps a depth scale set from a known
        distance through every recalibration.

        ``wait=False`` returns at once (watch :meth:`status`). ``wait=True``
        blocks up to ``timeout`` seconds and returns the applied
        :class:`RecalibrationEvent`, or ``None`` when no correction was
        needed or the scene gave too few matched points."""
        from .. import _native
        t0 = time.time()
        applied = _native.recal_trigger(self._p._handle(), _ms(timeout) if wait else 0)
        if not wait or not applied:
            return None
        return self._last_event_after(t0)

    def reset_correction(self, *, timeout: float = 10.0) -> "Optional[RecalibrationEvent]":
        """Reset the correction: back to the factory calibration, in force
        at once, and stored as "no correction" in the camera (and its web
        copy, when that is on) in every mode and whatever ``persist`` says -
        an explicit reset is never left for the old correction to come back
        from at the next start. The mode stays: ``continuous`` starts over
        from the factory calibration (a fresh acquisition) and will correct
        again; ``manual`` and ``off`` stay on it.

        A recording has no stored correction to reset: ``DepzError``
        ``unavailable`` (``details["source"] == "recording"``)."""
        from .. import _native
        t0 = time.time()
        _native.recal_reset(self._p._handle(), _ms(timeout))
        return self._last_event_after(t0)

    def set_reference_distance(self, true_m: float, measured_m: float, *,
                               timeout: float = 10.0) -> "Optional[RecalibrationEvent]":
        """Fix the depth scale from one known distance: a point the camera
        reports at ``measured_m`` metres really is ``true_m`` metres away.

        This sets the yaw between the eyes (toe-in), the part of the
        extrinsics that moves the depth scale and that row alignment barely
        shows. Measure near the image centre, on a far target (2–5 m): the
        same tape-measure error matters less there. To keep the tracker from
        changing the yaw afterwards, switch ``auto_yaw`` off (the viewer
        offers it).

        The correction it makes is stored at once. A patch of the tracker's
        own that is still being checked (``status().storage`` "verifying")
        is taken back first: only its yaw, which the distance was measured
        with, carries over; the other terms return to the verified ones.

        The target must be near the centre of the FULL frame: a yaw changes
        the disparity by yaw·f·(1 + x²) at horizontal position x (in focal
        lengths), so a target at the edge of a 64° lens is over-corrected by
        up to 39 %. With a region of interest off-centre, aim at the frame
        centre, not the region's."""
        from .. import _native
        t0 = time.time()
        _native.recal_set_reference_distance(self._p._handle(), float(true_m), float(measured_m),
                                             _ms(timeout))
        return self._last_event_after(t0)

    def __repr__(self) -> str:
        return f"Recalibration(mode={self._config.mode.value!r})"


def _event(d: dict) -> RecalibrationEvent:
    return RecalibrationEvent(time=d["time"], kind=d["kind"], before_px=d["before_px"],
                              after_px=d["after_px"], vertical_px=d["vertical_px"],
                              roll_deg=d["roll_deg"], offset_px=d["offset_px"],
                              correction=Correction.from_dict(d["correction"]))
