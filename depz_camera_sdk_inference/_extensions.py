# SPDX-License-Identifier: Apache-2.0
"""A program's own model, written in Python, as a native inference: the adapter the C ABI's
own-model callbacks call (``_native.inference_custom``, ``src/native/extensions.cpp``;
``depz_inference_create_custom``). The native depth stage then runs it as a catalog model.

The model is the reference's interface: a :class:`~depz_camera_sdk_depth.DepthInferenceBase`
(or any ``InferenceBase``) subclass with ``input_size``, ``MONO``, ``OUTPUTS_DEPTH``,
``warmup``, ``set_intrinsics``, ``submit`` -> a future, ``postprocess`` and ``engine_info``.
The pipeline runs it as the reference's worker does, with frames in flight (the C vtable's
asynchronous runs): ``submit`` on the canvases gives the run (its future), the library's run
thread waits for the future and then calls ``postprocess`` on its result with the canvas's
layout (the whole canvas: the native depth stage takes the valid region itself), in submit
order; a dropped frame drops its future. The model's ``parallel_runs`` is the inference's
``max_concurrent_runs``: a pipeline without ``pipeline_depth`` keeps one more frame in flight,
as the reference. A native ``infer`` (``depz_inference_infer``) is the same pair at once.

Differences from the reference:

- The canvases ``submit`` gets are read-only views of the library's copies, valid until the
  run's future has been used (its ``postprocess``) or dropped. A model that keeps one longer
  must copy it.
- ``abort`` / ``shutdown`` are the program's (or its stage's) to call: the C vtable has
  neither.
- The model's controls (``controls()`` / ``control_get`` / ``control_set``: the scope
  ``"inference"``, ``DepthStage.fit_depth_scale`` / ``reset_depth_scale``) go through the C
  vtable's ``control_*``: their declarations are read once, when the native inference is
  made; the library coerces a value to the declaration, then calls ``control_set``. A
  model reads them in ``postprocess`` (after its ``submit``): the adapter tells the library
  the ``depth_scale`` / ``depth_offset`` each map was made with (``complete_with_scale``),
  so the fit can use every depth a packet carries, as the reference's. For that a set waits
  for a running ``postprocess`` (:class:`_ControlsLock`).

Lifetimes. The model holds its native inference (``InferenceBase._depz_native_inference``
caches it on the instance); the native inference's adapter holds the model weakly, so no
reference the garbage collector cannot see goes from the library back to the model. A
native inference whose model is gone fails its calls with ``aborted``. The depth stage
keeps the model (``DepthStage.inference``) while a pipeline runs it.
"""
from __future__ import annotations

import math
import threading
import weakref

import numpy as np

from depz_camera_sdk import _context
from depz_camera_sdk.calibration import CanvasLayout
from depz_camera_sdk.errors import DepzError, ErrorCode

from . import _native

__all__: list = []          # internal


def _layout(h: int, w: int) -> CanvasLayout:
    """The layout of a whole canvas (no padding, no region): what ``postprocess`` gets."""
    return CanvasLayout(scale=1.0, valid_w=w, valid_h=h, pad_x=0, pad_y=0, eye_h=h, eye_w=w)


class _ControlsLock:
    """A model's controls and its ``postprocess``, one at a time (the reference's worker does
    both). The wait has an end: a ``postprocess`` that itself asks the pipeline for a control
    waits for the setter, which would wait for it here; the set then goes on, and the adapter
    sees that the scale changed under it."""

    __slots__ = ("_lock", "_held")
    WAIT_S = 1.0

    def __init__(self) -> None:
        self._lock = threading.RLock()
        self._held = threading.local()

    def __enter__(self) -> None:
        got = self._lock.acquire(timeout=self.WAIT_S)
        self._held.__dict__.setdefault("stack", []).append(got)

    def __exit__(self, *exc) -> None:
        if self._held.stack.pop():
            self._lock.release()


class _ModelAdapter:
    """What the native own-model callbacks call (the inference's thread, the GIL held)."""

    __slots__ = ("_ref", "_mono", "_controls_lock", "__weakref__")

    def __init__(self, model) -> None:
        self._ref = weakref.ref(model)
        self._mono = bool(getattr(model, "MONO", False))
        self._controls_lock = _ControlsLock()
        if hasattr(model, "__dict__"):               # InferenceBase.control_set takes it too
            model.__dict__["_depz_controls_lock"] = self._controls_lock

    @property
    def _model(self):
        m = self._ref()
        if m is None:
            raise DepzError(ErrorCode.ABORTED, "the model is gone (its native inference outlived it)")
        return m

    def warmup(self) -> None:
        self._model.warmup()

    def set_intrinsics(self, fx: float, fy: float, cx: float, cy: float) -> None:
        self._model.set_intrinsics(fx, fy, cx, cy)

    def infer(self, left: np.ndarray, right) -> np.ndarray:
        run = self.submit(left, right)
        while not self.wait(run, 0.1):
            pass
        return self.complete(run)[0]

    # ── the asynchronous runs (the pipeline's path): a run is (future, canvas height, width) ──

    def submit(self, left: np.ndarray, right):
        # as the reference's depth stage: the right canvas, None for a mono model
        future = self._model.submit(left, None if self._mono else right)
        return (future, left.shape[0], left.shape[1])

    @staticmethod
    def wait(run, timeout: float) -> bool:
        return bool(run[0].wait(timeout))

    def _scale(self) -> "tuple[float, float]":
        """The model's ``depth_scale`` and ``depth_offset`` now (NaN: it has none)."""
        m = self._model
        try:
            names = {c.name for c in m.controls()}
            return tuple(float(m.control_get(n)) if n in names else math.nan
                         for n in ("depth_scale", "depth_offset"))
        except Exception:                            # a model without (readable) controls
            return (math.nan, math.nan)

    def complete(self, run) -> "tuple[np.ndarray, float, float]":
        """The run's map, and the ``depth_scale`` / ``depth_offset`` it was made with (NaN: not
        known: the model has none, or its own ``postprocess`` changed them)."""
        with self._controls_lock:
            before = self._scale()
            out = self._map(run)
            scale, offset = before if self._scale() == before else (math.nan, math.nan)
        return out, scale, offset

    def _map(self, run) -> np.ndarray:
        future, h, w = run
        m = self._model
        raw = future.result()
        # a depth base's own step (the left-right check of a model that ran twice), else its postprocess
        post = getattr(m, "_depz_postprocess", None) or getattr(m, "postprocess", None)
        out = post(raw, _layout(h, w)) if post is not None else raw
        out = np.asarray(out)
        if out.ndim != 2:
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "a model's output is an (H, W) map",
                            {"shape": list(out.shape)})
        return np.ascontiguousarray(out, dtype=np.float32)

    @staticmethod
    def cancel(run) -> None:
        """The frame was dropped: its future is dropped, as the reference's worker does."""

    # ── the controls (the model's ControlOwner; the C vtable's control_*) ──

    def _control(self, i: int):
        return self._model.controls()[i]

    def control_count(self) -> int:
        return len(self._model.controls())

    def control_at(self, i: int) -> dict:
        c = self._control(i)
        is_text = c.type == "enum" and bool(c.enum_values) and all(isinstance(v, str) for v, _ in c.enum_values)
        value = self._model.control_get(c.name)

        def plain(v):
            if v is None:
                return None
            return str(v) if is_text else float(v)

        return {"name": c.name, "label": c.label, "unit": c.unit, "type": c.type, "is_text": is_text,
                "min": _plain_number(c.min), "max": _plain_number(c.max), "step": _plain_number(c.step),
                "value": plain(value), "default": plain(c.default), "enum_count": len(c.enum_values),
                "writable": bool(c.writable), "auto_companion": c.auto_companion,
                "updatable_by_auto": bool(c.updatable_by_auto)}

    def control_member(self, name: str, i: int):
        c = next(c for c in self._model.controls() if c.name == name)
        value, label = c.enum_values[i]
        return (value if isinstance(value, str) else float(value), str(label))

    def control_set(self, name: str, value) -> None:
        with self._controls_lock:                    # (a model whose own control_set does not take it)
            self._model.control_set(name, value)

    def engine_info(self):
        info = self._model.engine_info()
        if info is None:
            return None
        return {"slug": str(info.slug), "precision": info.precision, "fp32_layers": info.fp32_layers,
                "total_layers": info.total_layers, "opt_level": info.opt_level,
                "max_concurrent_runs": int(info.max_concurrent_runs)}


def _plain_number(v) -> "float | None":
    return None if v is None else float(v)


_DEPTH_OUTPUTS = {"metric": _native.DEPTH_OUTPUT_METRIC, "relative_inverse": _native.DEPTH_OUTPUT_RELATIVE_INVERSE}


def _depth_output(model) -> int:
    """The model's ``depth_output`` (``DepthInferenceBase.depth_output``: the catalog's for a
    slug of the catalog, else its ``DEPTH_OUTPUT``) as the C value; another word: -1, which
    the library refuses (``invalid_argument``)."""
    value = getattr(model, "depth_output", None) or getattr(model, "DEPTH_OUTPUT", "metric")
    return _DEPTH_OUTPUTS.get(str(value), -1)


def _ceiling(model) -> float:
    """The model's disparity ceiling for the native depth stage (the reference's
    ``max_disparity_px``: the catalog's for a slug of the catalog, else the model's own;
    ``None``: 0, no ceiling)."""
    value = getattr(model, "max_disparity_px", None)
    return float(value) if value is not None else 0.0


def native_inference(model, *, variant: str = "", engine: str = "") -> "_native.Inference":
    """The native inference over a program's own model instance (``depz_inference_create_custom``):
    what the native depth stage runs; the caller keeps ``model`` alive (the adapter holds it
    weakly). ``variant`` / ``engine``: for information (``info()``, and the pipeline's
    ``depz_pipeline_info``: its engine and model_label); without ``engine``, the model's own
    ``engine_slug`` (a model on an engine, NeuralInferenceBase: the reference's label
    "<slug> on <engine>")."""
    if not engine:
        try:
            own = getattr(model, "engine_slug", None)
        except Exception:        # an engine not built yet: none to name
            own = None
        engine = own if isinstance(own, str) else ""
    h, w = model.input_size
    slug = getattr(model, "SLUG", "") or type(model).__name__
    try:
        label = model.label           # the reference's PipelineInfo.model_label: the model's own
    except Exception:
        label = ""
    return _native.inference_custom(
        _context.address(), slug, variant, engine, label if isinstance(label, str) else "", int(w), int(h),
        bool(getattr(model, "MONO", False)), bool(getattr(model, "OUTPUTS_DEPTH", False)),
        _parallel_runs(model), _ModelAdapter(model), max_disparity_px=_ceiling(model),
        depth_output=_depth_output(model),
        metric_needs_intrinsics=bool(getattr(model, "METRIC_NEEDS_INTRINSICS", False)),
        with_controls=callable(getattr(model, "controls", None)))


def _parallel_runs(model) -> int:
    """The runs the model's engine computes at once (``InferenceBase.parallel_runs``), at least 1."""
    return max(1, int(getattr(model, "parallel_runs", 1) or 1))


def own_model_infos(native_slugs) -> list:
    """The :class:`ModelInfo` of every registered model the native catalog does not list
    (a program's own, :func:`register_inference`), for ``list_models`` to merge with the
    catalog's (the reference lists both, sorted by slug)."""
    from .registry import _registered, model_info
    known = set(native_slugs)
    return [model_info(cls) for cls in _registered() if cls.SLUG not in known]
