# SPDX-License-Identifier: Apache-2.0
"""The pipeline description and the one factory that builds a pipeline from it.

A description says which stages a pipeline runs, as data (JSON)::

    {"stages": [{"kind": "depth", "model": "lite-any-stereo",
                 "variant": "v2-s-640x384", "engine": "onnx-cpu"}]}

Its rule is ``contracts/sdk/pipeline_description.schema.json`` (the source;
:data:`SCHEMA` is its copy, ``tests/test_pipeline_description.py`` keeps the
two equal). :func:`build_pipeline` refuses a description the schema refuses
and builds each stage with the builder the module that provides its kind
registered (:func:`register_stage_kind`): the base knows only the schema.
A builder gets its stage's part of the description and a
:class:`StageBuildContext` (the source, the progress function).
"""

__all__: list = []          # internal: the API is the package's __all__


import dataclasses
import logging
import threading
from dataclasses import dataclass
from typing import TYPE_CHECKING, Any, Callable, Optional

from .. import progress as _progress
from ..errors import DepzError, ErrorCode

_LOGGER = logging.getLogger("depz_camera_sdk.pipeline.description")

if TYPE_CHECKING:
    from ..sources import FrameSource
    from .pipeline import Pipeline
    from .stage import Stage
    from .types import PipelineConfig


# The copy of contracts/sdk/pipeline_description.schema.json (its rule; the
# descriptions are its "description" texts there).
SCHEMA: dict = {
    "type": "object",
    "required": ["stages"],
    "additionalProperties": False,
    "properties": {
        "stages": {"type": "array", "items": {"$ref": "#/$defs/stage"}},
        "canvas": {"type": ["array", "null"], "items": {"type": "integer", "minimum": 1},
                   "minItems": 2, "maxItems": 2},
    },
    "$defs": {
        "stage": {
            "type": "object",
            "required": ["kind"],
            "properties": {"kind": {"type": "string", "enum": ["depth"]}},
            "oneOf": [{"$ref": "#/$defs/depth"}],
        },
        "region": {
            "type": "object",
            "required": ["x", "y", "w", "h", "frame_width"],
            "additionalProperties": False,
            "properties": {
                "x": {"type": "number", "minimum": 0, "maximum": 1},
                "y": {"type": "number", "minimum": 0, "maximum": 1},
                "w": {"type": "number", "exclusiveMinimum": 0, "maximum": 1},
                "h": {"type": "number", "exclusiveMinimum": 0, "maximum": 1},
                "frame_width": {"type": "integer", "minimum": 1},
            },
        },
        "depth": {
            "type": "object",
            "required": ["kind", "model", "variant"],
            "additionalProperties": False,
            "properties": {
                "kind": {"const": "depth"},
                "model": {"type": "string", "minLength": 1},
                "variant": {"type": "string", "minLength": 1},
                "engine": {"type": ["string", "null"]},
                "engine_options": {"type": ["object", "null"]},
                "input_size": {"type": ["array", "null"], "items": {"type": "integer", "minimum": 1},
                               "minItems": 2, "maxItems": 2},
                "region": {"anyOf": [{"$ref": "#/$defs/region"}, {"type": "null"}]},
                "mono_eye": {"enum": ["left", "right", None]},
                "disparity_offset_px": {"type": "integer", "minimum": 0},
            },
        },
    },
}


class _Invalid(Exception):
    def __init__(self, path: str, message: str) -> None:
        super().__init__(message)
        self.path = path
        self.message = message


def _is_type(value: Any, name: str) -> bool:
    if name == "object":
        return isinstance(value, dict)
    if name == "array":
        return isinstance(value, (list, tuple))
    if name == "string":
        return isinstance(value, str)
    if name == "integer":
        return isinstance(value, int) and not isinstance(value, bool)
    if name == "number":
        return isinstance(value, (int, float)) and not isinstance(value, bool)
    if name == "boolean":
        return isinstance(value, bool)
    if name == "null":
        return value is None
    raise DepzError(ErrorCode.INVALID_ARGUMENT, f"schema type {name!r} not supported")


def _resolve(schema: dict) -> dict:
    ref = schema.get("$ref")
    if ref is None:
        return schema
    return SCHEMA["$defs"][ref.rsplit("/", 1)[-1]]


def _check(value: Any, schema: dict, path: str) -> None:
    """Validate ``value`` against the subset of JSON Schema the description
    uses; raise :class:`_Invalid` with the JSON pointer of the fault."""
    schema = _resolve(schema)
    if "type" in schema:
        types = schema["type"] if isinstance(schema["type"], list) else [schema["type"]]
        if not any(_is_type(value, t) for t in types):
            raise _Invalid(path, f"must be {' or '.join(types)}")
    if "const" in schema and value != schema["const"]:
        raise _Invalid(path, f"must be {schema['const']!r}")
    if "enum" in schema and not any(value == e and type(value) is type(e)
                                    for e in schema["enum"]):
        raise _Invalid(path, f"must be one of {schema['enum']}")
    if isinstance(value, str) and len(value) < schema.get("minLength", 0):
        raise _Invalid(path, "must not be empty")
    if _is_type(value, "number"):
        if "minimum" in schema and value < schema["minimum"]:
            raise _Invalid(path, f"must be >= {schema['minimum']}")
        if "maximum" in schema and value > schema["maximum"]:
            raise _Invalid(path, f"must be <= {schema['maximum']}")
        if "exclusiveMinimum" in schema and not value > schema["exclusiveMinimum"]:
            raise _Invalid(path, f"must be > {schema['exclusiveMinimum']}")
    if isinstance(value, (list, tuple)):
        if len(value) < schema.get("minItems", 0) or len(value) > schema.get("maxItems", len(value)):
            raise _Invalid(path, "has the wrong number of items")
        if "items" in schema:
            for i, item in enumerate(value):
                _check(item, schema["items"], f"{path}/{i}")
    if isinstance(value, dict):
        props = schema.get("properties", {})
        for key in schema.get("required", ()):
            if key not in value:
                raise _Invalid(f"{path}/{key}", "is required")
        for key, item in value.items():
            if key in props:
                _check(item, props[key], f"{path}/{key}")
            elif schema.get("additionalProperties") is False:
                raise _Invalid(f"{path}/{key}", "is not allowed")
    if "anyOf" in schema:
        errors = []
        for branch in schema["anyOf"]:
            try:
                _check(value, branch, path)
                break
            except _Invalid as e:
                errors.append(e)
        else:
            raise max(errors, key=lambda e: len(e.path))
    if "oneOf" in schema:
        passed, errors = 0, []
        for branch in schema["oneOf"]:
            try:
                _check(value, branch, path)
                passed += 1
            except _Invalid as e:
                errors.append(e)
        if passed != 1:
            raise (max(errors, key=lambda e: len(e.path)) if errors
                   else _Invalid(path, "matches more than one kind"))


# The kinds the contract's schema describes (its "stage" enum: "depth"); a
# kind a program registers (register_stage_kind) is checked by the schema it
# registers with it, or by its builder alone.
_CONTRACT_KINDS: "tuple[str, ...]" = tuple(SCHEMA["$defs"]["stage"]["properties"]["kind"]["enum"])
# The description without the contract's kind enum: any stage with a kind.
_ANY_STAGE: dict = {"type": "object", "required": ["kind"],
                    "properties": {"kind": {"type": "string", "minLength": 1}}}
_OUTER: dict = {**SCHEMA, "properties": {**SCHEMA["properties"],
                                         "stages": {"type": "array", "items": _ANY_STAGE}}}


def _check_stage(stage: dict, path: str) -> None:
    """One stage: a kind of the contract by its schema, a registered one by
    the schema registered with it (if any); any other kind is refused."""
    kind = stage["kind"]
    if kind in _CONTRACT_KINDS:
        _check(stage, SCHEMA["$defs"]["stage"], path)
        return
    with _KINDS_LOCK:
        known = kind in _KINDS
    if not known:
        _load_providers()
        with _KINDS_LOCK:
            known = kind in _KINDS
    if not known:
        with _KINDS_LOCK:
            kinds = sorted(set(_CONTRACT_KINDS) | set(_KINDS))
        raise _Invalid(f"{path}/kind", f"must be one of {kinds}")
    with _KINDS_LOCK:
        schema = _KIND_SCHEMAS.get(kind)
    if schema is not None:
        _check(stage, schema, path)


def validate_description(description: Any) -> None:
    """Raise ``DepzError`` ``invalid_argument`` (details: ``path``, the JSON
    pointer of the fault, and ``reason``) unless ``description`` is a valid
    pipeline description; one stage of each kind (stage names are unique).
    A stage of a kind the contract's schema does not know is valid when a
    module registered the kind (:func:`register_stage_kind`), by the schema
    registered with it."""
    try:
        _check(description, _OUTER, "")
        kinds: set = set()
        for i, stage in enumerate(description["stages"]):
            _check_stage(stage, f"/stages/{i}")
            if stage["kind"] in kinds:
                raise _Invalid(f"/stages/{i}", f"a second stage of kind {stage['kind']!r}")
            kinds.add(stage["kind"])
    except _Invalid as e:
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"pipeline description: {e.path or '(the whole)'} {e.message}",
                        {"path": e.path, "reason": e.message}) from None


@dataclass(frozen=True)
class StageBuildContext:
    """What a stage's builder (:func:`register_stage_kind`) gets besides its
    part of the description."""

    source: "FrameSource"
    """The source the pipeline will run on, not yet open: its calibration and
    camera facts are readable (``base_calibration``, ``eye_rotations_deg``),
    nothing is read from the device."""
    progress: "Optional[_progress.Progress]" = None
    """The ``progress`` function passed to :func:`build_pipeline`
    (:mod:`depz_camera_sdk.progress`), or ``None``. The builders already run
    inside ``progress.reporting(progress)``: a model's download and engine
    preparation report to it without passing it on."""


# kind → builder(stage description, context) -> Stage
_KINDS: "dict[str, Callable[[dict, StageBuildContext], Stage]]" = {}
# kind → the JSON schema (the subset :func:`validate_description` reads) its
# part of a description must meet; for a kind the contract's schema does not know
_KIND_SCHEMAS: "dict[str, dict]" = {}
_KINDS_LOCK = threading.Lock()

# The packages that provide stage kinds (the depth package: "depth") name a
# module in this entry-point group; importing it calls register_stage_kind.
# The group is read once per process, the first time a description names a
# kind nobody registered - never at import: the base names no provider.
ENTRY_POINT_GROUP = "depz_camera_sdk.stage_kinds"
_providers_lock = threading.RLock()
_providers_loaded = False          # set when every provider has loaded (the fast path reads it)
_providers_loading = False         # inside the lock: a provider asking while it loads
PROVIDER_SCANS = 0                  # importlib.metadata scans so far (tests count them)
_PROVIDER_ERRORS: "list[DepzError]" = []


def _load_providers() -> None:
    """Import every module of :data:`ENTRY_POINT_GROUP` (once per process). One that
    fails is logged once and kept (:func:`provider_errors`); the others load."""
    if _providers_loaded:
        return
    with _providers_lock:
        if _providers_loaded or _providers_loading:
            return
        _load_providers_locked()


def _load_providers_locked() -> None:
    # Another thread waits on the lock until every provider has loaded (never a
    # partial set); the loading thread re-entering from a provider's import
    # gets what is registered so far.
    global _providers_loaded, _providers_loading, PROVIDER_SCANS
    _providers_loading = True
    try:
        PROVIDER_SCANS += 1
        from importlib.metadata import entry_points
        try:
            found = list(entry_points(group=ENTRY_POINT_GROUP))
        except Exception as e:      # broken metadata of some distribution
            found = []
            _PROVIDER_ERRORS.append(DepzError(
                ErrorCode.UNAVAILABLE, f"the stage kind providers could not be listed: {e}",
                {"group": ENTRY_POINT_GROUP}))
            _LOGGER.warning("stage kind providers not listed (%s): %s", ErrorCode.UNAVAILABLE.value, e)
        for ep in sorted(found, key=lambda e: e.name):
            try:
                ep.load()
            except Exception as e:
                err = DepzError(ErrorCode.UNAVAILABLE,
                                f"the stage kind provider {ep.name!r} ({ep.value}) failed to load: {e}",
                                {"group": ENTRY_POINT_GROUP, "provider": ep.name, "module": ep.value})
                _PROVIDER_ERRORS.append(err)
                _LOGGER.warning("stage kind provider %s (%s) not loaded (%s): %s",
                                ep.name, ep.value, err.code.value, e)
    finally:
        _providers_loaded = True
        _providers_loading = False


def provider_errors() -> "tuple[DepzError, ...]":
    """The stage kind providers that failed to load (each a ``DepzError`` with the code
    ``unavailable``, the provider in its details); empty when all loaded."""
    _load_providers()
    return tuple(_PROVIDER_ERRORS)


def register_stage_kind(kind: str,
                        build: "Callable[[dict, StageBuildContext], Stage]",
                        schema: "Optional[dict]" = None) -> None:
    """Register the builder of one kind of stage: ``build(spec, context)`` gets
    the stage's part of a description (``{"kind": kind, ...}``, valid by the
    schema) and a :class:`StageBuildContext`, and returns the
    :class:`Stage`. Called by the module that provides the kind (the depth
    stage: ``"depth"``), or by a program for a stage of its own; registering
    a kind again replaces its builder (and schema).

    ``schema``: what the stage's part of a description must meet, a JSON
    Schema (``type``, ``required``, ``properties``, ``additionalProperties``,
    ``const``, ``enum``, ``minimum`` / ``maximum`` / ``exclusiveMinimum``,
    ``minLength``, ``items`` / ``minItems`` / ``maxItems``, ``anyOf``,
    ``oneOf``); a description it refuses raises ``invalid_argument`` with the
    path of the fault. ``None``: only ``kind`` is checked, the builder checks
    the rest. A kind of the contract's schema (``"depth"``) keeps the
    contract's: a ``schema`` for it raises ``DepzError`` ``invalid_argument``."""
    if not isinstance(kind, str) or not kind:
        raise DepzError(ErrorCode.INVALID_ARGUMENT, "kind must be a non-empty string")
    if not callable(build):
        raise DepzError(ErrorCode.INVALID_ARGUMENT, "build must be callable")
    if schema is not None:
        if not isinstance(schema, dict):
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "schema must be a dict (a JSON schema) or None")
        if kind in _CONTRACT_KINDS:
            raise DepzError(ErrorCode.INVALID_ARGUMENT, f"the stage kind {kind!r} is described by the contract's schema")
    with _KINDS_LOCK:
        _KINDS[kind] = build
        if schema is None:
            _KIND_SCHEMAS.pop(kind, None)
        else:
            _KIND_SCHEMAS[kind] = schema


def build_pipeline(source: "FrameSource", description: dict,
                   config: "Optional[PipelineConfig]" = None, *,
                   progress: "Optional[_progress.Progress]" = None) -> "Pipeline":
    """THE factory: a :class:`Pipeline` on ``source`` running the stages
    ``description`` lists (``contracts/sdk/pipeline_description.schema.json``)
    with ``config``. A description the schema refuses raises ``DepzError``
    ``invalid_argument`` (details ``path``: where); a kind no installed
    module provides, ``unavailable``. The description's ``canvas`` is
    :attr:`PipelineConfig.canvas_size` (a config naming another size:
    ``invalid_argument``, path ``/canvas``). Building a stage may download and
    load its model (the depth stage: ``build_inference``), reported to
    ``progress`` (``progress(stage, done, total)``,
    :mod:`depz_camera_sdk.progress`; a cancel raises ``aborted``). Does no
    other I/O: :meth:`Pipeline.start` opens the source."""
    from .pipeline import Pipeline
    from .types import PipelineConfig
    validate_description(description)
    if config is not None and not isinstance(config, PipelineConfig):
        raise DepzError(ErrorCode.INVALID_ARGUMENT, "config must be a PipelineConfig or None")
    canvas = description.get("canvas")
    if canvas is not None:
        canvas = (int(canvas[0]), int(canvas[1]))
        if config is None:
            config = PipelineConfig(canvas_size=canvas)
        elif config.canvas_size is None:
            config = dataclasses.replace(config, canvas_size=canvas)
        elif config.canvas_size != canvas:
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                            f"pipeline description: /canvas {list(canvas)} differs from the "
                            f"config's canvas_size {list(config.canvas_size)}",
                            {"path": "/canvas", "reason": "differs from the config's canvas_size"})
    context = StageBuildContext(source=source, progress=progress)
    stages = []
    try:
        with _progress.reporting(progress):
            for spec in description["stages"]:
                stages.append(_build_stage(spec, context))
        return Pipeline(source, stages, config)
    except BaseException:
        for st in stages:
            try:
                st.shutdown(abandon=True)
            except Exception:
                pass
        raise


def _build_stage(spec: dict, context: StageBuildContext) -> "Stage":
    """One stage of a valid description, by its kind's builder."""
    with _KINDS_LOCK:
        build = _KINDS.get(spec["kind"])
    if build is None:
        _load_providers()
        with _KINDS_LOCK:
            build = _KINDS.get(spec["kind"])
    if build is None:
        raise DepzError(ErrorCode.UNAVAILABLE,
                        f"no module provides the stage kind {spec['kind']!r}",
                        {"kind": spec["kind"]})
    return build(dict(spec), context)
