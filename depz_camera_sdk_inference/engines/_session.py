# SPDX-License-Identifier: Apache-2.0
""":func:`make_engine`: a model file on one of the SDK's engines, as the reference's
(``engines/registry.py``), over the native library's engine sessions
(``depz_engine_open_with_options``): an :class:`InferenceEngine` whose runs go to its own pool,
one native slot per run in flight. A model whose outputs have a dimension only the run knows (a
data-dependent one; or an engine that learns every output's shape at a run, mnn) runs with
outputs the library allocates (``depz_engine_session_run_outputs``)."""
from __future__ import annotations

import json
import queue
from typing import Optional

import numpy as np

from depz_camera_sdk.errors import DepzError, ErrorCode

from .. import _model_base, _native
from ._slug import parse_engine_slug
from .base import InferenceEngine, PooledEngine, RunningEngineInfo, checked_output

__all__: list = []          # make_engine is the package's (engines/__init__.py)

# DEPZ_TENSOR_* -> numpy
_DTYPES = {1: np.float32, 2: np.float16, 3: np.uint8, 4: np.int32, 5: np.int64}


def _kind_entry(kind: str) -> "Optional[dict]":
    return next((e for e in _model_base.ENGINES["engines"] if e["kind"] == kind), None)


def _accepted(entry: dict) -> "frozenset[str]":
    """The options a kind's engine takes (the reference's ``OPTIONS``): engines.json's
    ``options`` and ``make_engine_options``."""
    return frozenset(entry.get("options") or {}) | frozenset(entry.get("make_engine_options") or ())


def _canonical(kind: str, tail: str, slug: str) -> str:
    """The reference's ``_construct``: the tail normalized per kind, an unknown kind or device
    refused (``invalid_argument``)."""
    entry = _kind_entry(kind)
    if entry is None:
        raise DepzError(ErrorCode.INVALID_ARGUMENT, f"unknown engine kind in slug {slug!r}: {kind!r}")
    if not tail and kind in ("openvino", "onnx", "tensorrt", "rknn", "litert"):
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"engine slug {slug!r} names no device: {kind} engines are '{kind}-<device>'",
                        {"engine": slug})
    tail = tail.upper() if entry.get("tail_case") == "upper" else tail.lower()
    if kind == "rknn" and tail != "npu":
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"unknown RKNN device in slug {slug!r}: expected 'rknn-npu'")
    if kind == "litert" and tail != "gpu":
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"unknown LiteRT device in slug {slug!r}: expected 'litert-gpu'")
    if kind == "mnn" and tail:
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"unknown MNN engine slug {slug!r}: expected 'mnn' (the device is the engine option 'device')")
    return f"{kind}-{tail}" if tail else kind


def _value_ok(spec: dict, value) -> bool:
    """An engine option's value against its engines.json spec (the reference's
    ``_check_option_value``)."""
    kind = spec.get("type")
    if kind == "int":
        return (isinstance(value, int) and not isinstance(value, bool)
                and value >= int(spec.get("min", 0))
                and (spec.get("max") is None or value <= int(spec["max"])))
    if kind == "bool":
        return isinstance(value, bool)
    if kind == "choice":
        return isinstance(value, str) and value in spec.get("values", ())
    if kind == "cpus":
        return (value in spec.get("values", ()) if isinstance(value, str) else
                isinstance(value, (list, tuple)) and len(value) > 0 and all(
                    isinstance(c, int) and not isinstance(c, bool) and c >= 0 for c in value))
    return True


def _check_options(kind: str, canonical: str, entry: dict, kwargs: dict) -> None:
    """The reference's ``_check_engine_options``: an option the kind does not take is
    ``invalid_argument`` naming it and listing the ones that apply; an engine option's value
    (engines.json ``options`` of the kind; None: the engine's default) is checked as
    build_inference's, ``invalid_argument`` ``{engine, option}``."""
    accepted = _accepted(entry)
    unknown = sorted(set(kwargs) - accepted)
    if unknown:
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"{kind} engines do not take the option(s) {', '.join(unknown)}; "
                        f"accepted: {', '.join(sorted(accepted))}",
                        {"engine": kind, "options": unknown, "accepted": sorted(accepted)})
    specs = entry.get("options") or {}
    for name, value in kwargs.items():
        if name in specs and value is not None and not _value_ok(specs[name], value):
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                            f"engine option {name}={value!r} is not valid for {canonical}: "
                            f"{specs[name].get('about', '')}", {"engine": canonical, "option": name})


def _options_json(kind: str, entry: dict, kwargs: dict) -> str:
    """The options the native engine takes, as its JSON object: the reference-only ones
    (engines.json ``reference_only``: a cache the native engine does not keep) are left out;
    the engines that keep a compile cache get the SDK's cache root when no ``cache_dir`` is
    given, as the reference's (:func:`depz_camera_sdk.get_cache_dir`); TensorRT without
    ``builder_optimization_level`` the settings' ``tensorrt_opt_level``."""
    out = {k: v for k, v in kwargs.items() if k not in set(entry.get("reference_only") or ())}
    if kind == "tensorrt" and out.get("builder_optimization_level") is None:
        # the reference's resolve_opt_level(None): the settings' level (DEPZ_TENSORRT_OPT_LEVEL, 1)
        from .._settings import current_inference_settings
        out["builder_optimization_level"] = int(current_inference_settings().tensorrt_opt_level)
    if "cache_dir" in _accepted(entry) and "cache_dir" not in set(entry.get("reference_only") or ()):
        if out.get("cache_dir") is None:
            from depz_camera_sdk import get_cache_dir
            out["cache_dir"] = get_cache_dir()
        out["cache_dir"] = str(out["cache_dir"])
    if out.get("input_shape") is not None:
        out["input_shape"] = [int(d) for d in out["input_shape"]]
    return json.dumps({k: v for k, v in out.items() if v is not None})


class _SessionEngine(PooledEngine):
    """A model file on a native engine session (:func:`make_engine`)."""

    _REFUSE_AFTER_ABORT = True

    def __init__(self, model_path: str, slug: str, kind: str, options_json: str,
                 precision: "Optional[str]") -> None:
        super().__init__(model_path)
        self._ENGINE_NAME = kind
        self.slug = slug
        if precision is not None:
            self.precision = precision
        self._session = _native.EngineSession.open(slug, str(model_path), options_json)
        inputs = self._session.inputs()
        shapes = []
        for i, (_, shape) in enumerate(inputs):
            if any(d < 0 for d in shape):
                raise DepzError(ErrorCode.INVALID_ARGUMENT,
                                f"model input {i} has a dynamic shape and no input_shape fits it",
                                {"input": i, "shape": list(shape), "input_shape": None})
            shapes.append(tuple(int(d) for d in shape))
        self._in_shapes = tuple(shapes)
        self._in_dtypes = tuple(_DTYPES.get(t, np.float32) for t, _ in inputs)
        self._outputs = [(_DTYPES.get(t, np.float32), tuple(int(d) for d in shape))
                         for t, shape in self._session.outputs()]
        if not self._outputs:
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "model must have ≥1 input and ≥1 output",
                            {"inputs": len(shapes), "outputs": 0})
        # An output whose shape the engine learns only at a run takes no buffer of ours: such a
        # session runs with outputs the library allocates.
        self._run_outputs = any(not shape or any(d < 0 for d in shape) for _, shape in self._outputs)
        # The first output's declared shape for checked_output: None for a free dimension, None
        # for a rank the engine knows only after a run.
        first = self._outputs[0][1]
        self._declared = tuple(None if d < 0 else d for d in first) if first else None
        slots = max(1, int(self._session.parallel_runs()))
        self._slots: "queue.SimpleQueue[int]" = queue.SimpleQueue()
        for s in range(slots):
            self._slots.put(s)
        self._start_pool(slots, f"{kind}-engine")

    @property
    def input_shapes(self) -> tuple[tuple[int, ...], ...]:
        return self._in_shapes

    def engine_info(self) -> RunningEngineInfo:
        return RunningEngineInfo(**self._session.running_info())

    def _infer(self, blobs: tuple[np.ndarray, ...]) -> np.ndarray:
        ins = [np.ascontiguousarray(b, dtype=t) for b, t in zip(blobs, self._in_dtypes)]
        slot = self._slots.get()
        try:
            if self._run_outputs:
                outs = self._session.run_outputs(ins)
            else:
                outs = [np.empty(shape, dtype=t) for t, shape in self._outputs]
                self._session.run(slot, ins, outs)
        except DepzError as e:
            # The reference's failed run names its engine (engine slug, device or provider).
            if "engine" in (e.details or {}):
                raise
            _, device = parse_engine_slug(self.slug)
            raise DepzError(e.code, e.message,
                            {**(e.details or {}), "engine": self.slug, "device": device}) from e
        finally:
            self._slots.put(slot)
        return checked_output(outs[0], self._declared, self.slug, "0")

    def _release(self, abandon: bool) -> None:
        session = self._session
        if abandon:
            self._release_when_idle(session.close)
        else:
            session.close()


def make_engine(slug: str, model_path: str, **kwargs) -> InferenceEngine:
    """Construct the engine identified by `slug` against `model_path`.
    `slug` is one of the strings returned by :func:`list_engines`,
    e.g. ``"openvino-CPU"`` or ``"onnx-cuda"``. User input is accepted
    in any case — both kind and device/EP tail are normalized to the
    canonical form each backend expects (OpenVINO devices uppercase,
    ONNX EPs lowercase).

    Keyword options go to the engine constructor. Every kind accepts
    ``input_shape`` (pin a dynamic-shape model), ``output_name`` (pick
    one output of a multi-head model) and ``cache_dir`` (override
    :func:`depz_camera_sdk.get_cache_dir` for the engine's on-disk
    cache: ``<cache_dir>/openvino/`` compiled blobs,
    ``<cache_dir>/onnx-opt/`` optimized graphs, ``<cache_dir>/tensorrt/``
    TensorRT plans; the RKNN engine keeps no cache). ``num_threads`` (the
    threads inside one run) is ONNX Runtime's, OpenVINO's and MNN's;
    ``max_concurrent_runs`` (the runs in flight at once) ONNX Runtime's,
    OpenVINO's and RKNN's; ``do_models_cache`` is OpenVINO-only;
    ``builder_optimization_level`` is TensorRT-only; ``soc`` is RKNN-only
    (``engines.json``: ``options`` and ``make_engine_options`` per kind).
    An option the chosen kind does not have is ``DepzError``
    ``invalid_argument`` naming it and listing the ones that apply."""
    kind, tail = parse_engine_slug(slug)
    canonical = _canonical(kind, tail, slug)
    entry = _kind_entry(kind)
    _check_options(kind, canonical, entry, kwargs)
    from depz_camera_sdk.progress import step
    from .. import _runtime_paths
    _runtime_paths()
    with step("prepare", canonical):
        engine = _SessionEngine(model_path, canonical, kind, _options_json(kind, entry, kwargs),
                                kwargs.get("precision"))
    return engine
