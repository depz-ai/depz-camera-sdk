# SPDX-License-Identifier: Apache-2.0
"""The inference engines: what this host runs (:func:`describe_engines`), what an engine may
run (:func:`model_support`), their caches; and the base classes of a program's own engine
(:class:`InferenceEngine`, the futures). The engines themselves are the native library's
plugins (``depz/inference.h``)."""
from __future__ import annotations

import sys
from typing import Optional

from depz_camera_sdk._native_errors import engine_reason_text
from depz_camera_sdk.errors import DepzError, ErrorCode

from .. import _calls, _model_base, _native
from ._session import make_engine
from .packs import (EngineInstallOptions, install_engines, install_engines_from, list_engine_packs,
                    prune_engine_packs, verify_engine_packs)
from ._records import EngineCacheStatus, EngineInfo, ModelSupport, RegionLimits, RunningEngineInfo
from ._rules import _SCOPES, _hidden, _is_hidden, _order, _priority_rank
from ._slug import canonical_slug, parse_engine_slug
from .base import EventFuture, InferenceEngine, InferenceFuture

__all__ = [
    "EngineCacheStatus", "EngineInfo", "ModelSupport", "RegionLimits", "RunningEngineInfo",
    "EventFuture", "InferenceEngine", "InferenceFuture",
    "install_engines", "install_engines_from", "EngineInstallOptions", "list_engine_packs", "verify_engine_packs", "prune_engine_packs",
    "clear_engine_caches", "describe_engines", "engine_cache_status",
    "list_engines", "make_engine", "model_support", "parse_engine_slug", "tensorrt_precision",
]

# depz_engine_class_t's frozen ids -> the names (engines.json engine_classes)
_CLASS_NAMES = {c["id"]: c["name"] for c in _model_base.ENGINES["engine_classes"]}


def _engine_info(d: dict) -> EngineInfo:
    usable = d["usable"]
    return EngineInfo(
        slug=d["slug"], kind=d["kind"], device=d["device"], available=d["available"],
        unavailable_reason=engine_reason_text(d["unavailable_reason"], sys.version_info[:2]) or None, precisions=d["precisions"],
        explicit_only=d["explicit_only"], options=d["options"], installed=d["installed"],
        usable=None if usable < 0 else bool(usable), runtime_version=d["runtime_version"] or None,
        untested=d["untested"], hidden=d["hidden"], engine_class=_CLASS_NAMES.get(d["engine_class"], "cpu"))


def describe_engines() -> "list[EngineInfo]":
    """Every engine the SDK knows, in the contract's fixed order
    (``contracts/models/engines.json`` ``order``), each with whether this
    host can run it (:class:`EngineInfo`). An OpenVINO device the host has
    several of is listed once per device (``openvino-GPU.0``,
    ``openvino-GPU.1``); a detected engine the order does not name comes
    last. Facts only: which one to use is the caller's choice
    (``build_inference`` without an engine takes the first of these that
    is available, not ``explicit_only`` and may run the model:
    :func:`~depz_camera_sdk_inference.model_support`). The C API's
    ``depz_describe_engines``."""
    from .. import _runtime_paths
    _runtime_paths()
    return [_engine_info(d) for d in _native.describe_engines(_calls.context())]


def list_engines(scope: str = "available") -> list[str]:
    """Engine slugs for the requested `scope`, in the contract's fixed
    order (``contracts/models/engines.json`` ``order``).

    scope="available" (default)
        Loadable on this host right now, minus policy-hidden engines —
        what UIs should offer.
    scope="detected"
        Loadable on this host *including* hidden engines — for
        diagnostics ("what did the probe actually see?").
    scope="full"
        Every (kind, device/EP) combination the SDK supports, straight
        from the contract's order — static, no host probing. Includes
        hidden entries; a slug's absence here means the SDK has no code
        path for it at all.
    scope="hidden"
        The policy-hidden slugs (the contract's ``hidden``) — what
        separates "detected" from "available"."""
    if scope not in _SCOPES:
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
            f"unknown engine-list scope {scope!r}; expected one of {_SCOPES}")
    if scope == "full":
        return _order()
    if scope == "hidden":
        return sorted(_hidden(), key=_priority_rank)
    out = [e.slug for e in describe_engines() if e.available]
    if scope == "available":
        out = [s for s in out if not _is_hidden(s)]
    out.sort(key=_priority_rank)
    return out


def model_support(family: str, variant: "Optional[str]", engine: str,
                  input_size: "Optional[tuple[int, int]]" = None,
                  window: "Optional[tuple[str, float]]" = None) -> ModelSupport:
    """Whether ``engine`` may run ``family`` / ``variant`` (at
    ``input_size`` ``(H, W)``, else the variant's own size), from
    ``contracts/models/compat.json`` and the size data. Not ok: a
    ``never`` entry (C-Fast-FoundationStereo on the Rockchip NPU and the
    Intel NPU, Depth Anything on TensorRT, Metric3D on the Intel NPU), a
    TensorRT precision below the lowest verified one (Metric3D on
    ``tensorrt-fp16``), a size below the engine's ``min_input`` (the Intel
    NPU on small Lite Any Stereo inputs) or at one of its ``refused_from``
    sizes (C-FFS on TensorRT at 1920x1088, on ``tensorrt-fp16`` from 960
    px), or — on the Rockchip NPU — a size DEPZ did not build for this
    board, or whose file was measured on such a board outside the
    tolerance (``contracts/models/artifacts.json``). ``window`` ``(projection, h_fov_deg)``, the
    view window of a wide-angle camera, never makes it not ok: on a window wider than the family is
    accurate on (``compat.json`` ``window_limits``: C-Fast-FoundationStereo on a sphere window above
    120 degrees across) :attr:`ModelSupport.warning` says so. OpenVINO device suffixes
    (``NPU.0``) are ignored; the slug is taken in any case (``openvino-npu``
    is ``openvino-NPU``), and one that is not an engine of the SDK is not
    ok (``unknown_engine``). Says nothing about whether this host has the
    engine (:func:`~depz_camera_sdk_inference.describe_engines`). Pure — no download.
    On TensorRT, :attr:`ModelSupport.precision` is the one verified on this
    host's GPU arch, and a lower precision verified on other archs only
    (``tensorrt-fp16`` of C-Fast-FoundationStereo or LightStereo off an
    sm_120 GPU) is ok but not verified.

    ``build_inference(..., engine=engine)`` raises
    ``DepzError`` (``model_not_offered``) with :attr:`ModelSupport.reason` exactly
    when this is not ok. A ``family`` that is not a ``str`` is ``DepzError``
    ``invalid_argument`` (details: ``family``, its repr)."""
    if not isinstance(family, str):
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"model_support: family must be a str (a catalog family slug), "
                        f"not {type(family).__name__}",
                        details={"family": repr(family)})
    in_w, in_h = _calls.size_args(input_size)
    d = _native.model_support(_calls.context(), family, variant, engine, in_w, in_h)
    ok, code, reason = d["ok"], d["code"], d["reason"]
    warning = None
    if window is not None and family and code != "unknown_engine":        # the contract's window_limits (advisory), as the reference
        lim = next((e for e in _model_base.COMPAT.get("window_limits", ()) if e["family"] == family), None)
        h_fov = float(window[1])
        if lim is not None and str(window[0]) == lim["projection"] and h_fov > float(lim["max_h_fov_deg"]):
            warning = f"{lim['warning']} (this window: {window[0]}, {h_fov:.0f} degrees across)"
    return ModelSupport(
        family=family, variant=variant, engine=canonical_slug(engine) or engine,
        input_size=None if input_size is None else (int(input_size[0]), int(input_size[1])),
        ok=ok, code=code, reason=reason, precision=d["precision"],
        verified=d["verified"], region_kind=d["region_kind"] or "any",
        region_sizes=tuple((int(h), int(w)) for h, w in d["region_sizes"]),
        region_limits=RegionLimits(*(int(v) for v in d["region_limits"])),
        min_input=None if d["min_input"] is None else (int(d["min_input"][0]), int(d["min_input"][1])),
        warning=warning)


def engine_cache_status(family: str, variant: str) -> EngineCacheStatus:
    """What the engine caches hold for one model variant: its TensorRT
    plans, their size and the optimization level of the newest one (a
    settings panel shows it, and offers :func:`clear_engine_caches` for the
    variant after a GPU or power-mode change). Reads file names and the
    plans' descriptions only. An unknown family or variant raises
    ``DepzError`` (``not_found``)."""
    plans, size, level = _native.engine_cache_status(_calls.context_at_cache_root(), family, variant)
    return EngineCacheStatus(family, variant, int(plans), int(size), level)


def clear_engine_caches(kinds: "tuple[str, ...] | list[str] | None" = None, *,
                        family: Optional[str] = None,
                        variant: Optional[str] = None) -> "list[str]":
    """Delete the engines' on-disk caches under :func:`depz_camera_sdk.get_cache_dir`:
    ``openvino`` (compiled blobs), ``onnx`` (optimized graphs), ``tensorrt`` (built plans),
    ``mnn`` (a program's own ONNX files converted on the device; the catalog's MNN files are
    downloads, kept with the models), ``coreml`` (ONNX Runtime's CoreML compiled models),
    ``migraphx`` (ONNX Runtime's MIGraphX compiled models).
    ``kinds``: the engine kinds to clear (None: all). The next start of a model on such an
    engine compiles (TensorRT: builds) again - slower once. Downloaded models are kept.

    With ``family`` and ``variant``: only that model variant's TensorRT plans (and their
    descriptions), so the next start builds one for the GPU as it is now; ``kinds`` must
    then be None or ``("tensorrt",)`` (the other caches cannot be told apart per model).
    An unknown family or variant raises ``DepzError`` (``not_found``).

    Returns what was deleted: the folders, or for one variant its files. A file that
    cannot be deleted (read-only on Windows: its attribute is cleared and the delete
    retried) does not stop the rest. Call it with no engine running."""
    import json
    joined = None if kinds is None else ",".join(str(k) for k in kinds)
    if kinds is not None and not joined:                # an empty list: all, as the reference's
        if family is not None and variant is not None:  # ... which with a variant keeps TensorRT's only
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                            "only the TensorRT plans are kept per model variant", {"kinds": []})
        joined = None
    deleted = json.loads(_native.engine_caches_clear(_calls.context_at_cache_root(), joined, family, variant) or "[]")
    return [str(p) for p in deleted]


# Inference family -> the lowest TensorRT precision it is verified for on some GPU, or None when
# it must stay on onnx-cuda (compat.json, engine "tensorrt"): the reference's
# model_policy.TENSORRT_PRECISION.
_TENSORRT_PRECISION: "dict[str, Optional[str]]" = {
    e["family"]: (e.get("precision") if e.get("status") == "offered" else None)
    for e in _model_base.COMPAT["entries"]
    if e["engine"] == "tensorrt" and e["family"] != "*"}


def tensorrt_precision(inference_slug: str,
                       variant_slug: "Optional[str]" = None) -> Optional[str]:
    """The precision ``inference_slug`` is verified for on TensorRT on
    this host's GPU (``"fp16"`` / ``"fp32"``), or None: not verified, stay
    on CUDA. A precision ``compat.json`` verified on other GPU archs only
    (``verified_on``: C-Fast-FoundationStereo and LightStereo in FP16 on
    an RTX 5070 Ti, sm_120) gives way to the entry's
    ``precision_elsewhere`` (FP32) on any other GPU or none. Families
    missing from the table (a user's own model) are None."""
    key = f"{inference_slug}/{variant_slug}"
    verified = (_TENSORRT_PRECISION[key] if variant_slug is not None and key in _TENSORRT_PRECISION
                else _TENSORRT_PRECISION.get(inference_slug))
    if verified is None:
        return None
    return model_support(inference_slug, variant_slug, "tensorrt-fp32").precision


from depz_camera_sdk._public_path import publish as _publish  # noqa: E402

_publish(__name__, globals(), __all__)
del _publish
