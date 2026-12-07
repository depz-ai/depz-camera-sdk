"""Worker-queue command objects.

Every public Pipeline method that mutates worker-owned state
(filters, inference controls, calibration, streams, photo mode, seek)
enqueues one of these. The pipeline's worker thread drains the queue
between frames and dispatches each command to a ``_handle_*`` method.

Pulled out of ``pipeline.py`` so the command vocabulary is
visible at a glance — adding a new RPC mutation is "add a dataclass
here, add a handler in the pipeline, add the dispatch entry". The
pipeline file stays focused on the worker loop + handlers; the command
shapes themselves are inert data.

All names are leading-underscore — these are pipeline-internal, not
part of the public API. Direct callers should go through the
:class:`Pipeline` methods that build and enqueue them.
"""

__all__: list = []          # internal: the API is the package's __all__


import threading
from dataclasses import dataclass, field
from typing import Any, Optional


# ── Command object hierarchy (enqueued from any thread) ────────────────


@dataclass
class _Command:
    event: threading.Event = field(default_factory=threading.Event)
    error: Optional[BaseException] = None
    # "queued" → "running" (worker took it) or "cancelled" (the caller
    # gave up waiting). The transition is exclusive, so a command the
    # caller was told timed out can never be applied afterwards.
    _state: str = field(default="queued", repr=False)
    _state_lock: threading.Lock = field(
        default_factory=threading.Lock, repr=False)

    def claim(self) -> bool:
        """Worker side: take the command for execution. False when the
        caller already cancelled it — skip it."""
        with self._state_lock:
            if self._state != "queued":
                return False
            self._state = "running"
            return True

    def cancel(self) -> bool:
        """Caller side: withdraw a command that is still queued. False
        when the worker already took it (it is executing, or done)."""
        with self._state_lock:
            if self._state != "queued":
                return False
            self._state = "cancelled"
            return True


@dataclass
class _SetCalibrationControlCommand(_Command):
    """Generic calibration-control update. Replaces the old per-param
    ``_SetRectifyAlphaCommand``. Concrete :class:`Calibration` impl
    decides which control names it understands (e.g. opencv_basic accepts
    ``'rectify_alpha'``)."""
    name: str = ""
    value: Any = None
    applied_value: Any = None


@dataclass
class _UpdateCalibrationCommand(_Command):
    """Online-recalibrator hook. ``patch`` is forwarded verbatim to
    :meth:`Calibration._apply_update` — opaque to the SDK."""
    patch: dict = field(default_factory=dict)
    # apply_correction: the Correction the patch puts in force against the
    # source's calibration (a recording's calibration packet says so); None
    # for set_calibration (a whole calibration).
    correction: Any = None


@dataclass
class _SetScopedControlCommand(_Command):
    """One control of a scope a stage adds (``"inference"``,
    ``"filter:<slug>"``): applied on the worker, where the owner may rebuild
    its state (the SGBM matcher)."""
    scope: str = ""
    name: str = ""
    value: Any = None
    applied_value: Any = None


@dataclass
class _SetViewControlsCommand(_Command):
    """Controls of the ``view`` scope (the view window of a wide-angle
    calibration), several in one step: stored, then the rectification maps
    rebuilt once (nothing else restarts). ``applied``: name → value applied;
    ``refused``: the names not applied. ``state``: the maps of the new window,
    built off the worker (``WideAngleCalibration._canvas_state``) for the
    canvas ``inputs`` - installed as they are when they still fit, else the
    worker builds them."""
    values: dict = field(default_factory=dict)
    applied: dict = field(default_factory=dict)
    refused: list = field(default_factory=list)
    state: Any = None
    inputs: Any = None


@dataclass
class _SetStageControlCommand(_Command):
    """One control of a stage's own scope (``"stage:<name>"``): applied on
    the worker; when the stage's canvas request changes with it, the
    geometry is rebuilt (and the value taken back if refused)."""
    stage: str = ""
    name: str = ""
    value: Any = None
    applied_value: Any = None


@dataclass
class _ReconfigureStageCommand(_Command):
    """Run ``apply`` (a stage's change, e.g. a new region) on the worker,
    then rebuild the geometry when the stage's canvas request changed; on a
    refused geometry ``undo`` runs and the old geometry is rebuilt."""
    stage: str = ""
    apply: Any = None
    undo: Any = None


@dataclass
class _SetControlsCommand(_Command):
    """Several controls of one worker scope (``"calibration"``,
    ``"stage:<name>"``, ``"inference"``, ``"filter:<slug>"``) in one worker step
    (:meth:`ControlSet.set_many`): one wait for the worker instead of one
    per control. ``refused``: the names not applied."""
    scope: str = ""
    values: dict = field(default_factory=dict)
    refused: list = field(default_factory=list)


@dataclass
class _SetStreamEnabledCommand(_Command):
    name: str = ""
    enabled: bool = True
    cascade: bool = False
    applied: bool = False
    # Why a disable was refused (``applied`` False); "" otherwise.
    reason: str = ""


@dataclass
class _SeekCommand(_Command):
    target_us: int = 0
    frame: Optional[int] = None     # a frame index instead of target_us


@dataclass
class _StepReplayCommand(_Command):
    """Step exactly one frame forward / backward in MKV replay.
    Distinct from :class:`_SeekCommand` because it doesn't reset
    stateful filters or ``frame_number`` — temporal continuity is
    preserved across a single-frame step."""
    direction: str = "forward"      # "forward" | "backward"


@dataclass
class _TriggerSnapshotCommand(_Command):
    """Arm a one-shot inference for the next frame. Idempotent —
    setting ``_snapshot_pending = True`` (boolean, not a counter) so
    repeated triggers before the snapshot fires don't queue extra
    work. No-op outside photo mode (inference runs every frame)."""


@dataclass
class _ApplyRecalibrationCommand(_Command):
    """A correction from the recalibration thread. ``patch`` is a partial
    calibration (see ``recalibration.estimator.build_patch``): absolute
    against the factory calibration, so applying it again changes nothing.
    The handler raises ``RecalibrationDeferred`` while a photo is being
    taken; the recalibration thread then retries later. ``generation``: the
    replacement count of the calibration the patch was built on — a patch
    of an older calibration than the one in force is refused."""
    patch: dict = field(default_factory=dict)
    generation: int = 0
    # What a recording's calibration packet says of it: ``correction``
    # (Correction), ``kind``, ``before_px``, ``after_px`` (RecalibrationEvent).
    record: Optional[dict] = None


@dataclass
class _SetPipelineControlCommand(_Command):
    """Generic pipeline-control mutation. Worker resolves ``name`` against
    :meth:`Pipeline.controls`, coerces via the descriptor, stores,
    and dispatches the per-control side effect. Mirrors the
    filter / inference / calibration command pattern.

    Carries ``photo_mode`` and ``output_drop_policy`` today; future
    controls (rate-limits, worker-level toggles, ...) plug into the same
    path without growing more command types."""
    name: str = ""
    value: Any = None
    applied_value: Any = None       # filled by worker on success
