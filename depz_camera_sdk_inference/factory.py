# SPDX-License-Identifier: Apache-2.0
"""Building an inference from its slugs: :func:`build_inference` (``depz_model_download`` then
``depz_inference_create_with_options``), :func:`download_model`, :func:`is_model_cached`,
:func:`input_size_support` (``depz_model_input_sizes``) and the :func:`stderr_progress` console
display."""
from __future__ import annotations

import json
import sys
import time
from pathlib import Path
from typing import Optional

from depz_camera_sdk import _context
from depz_camera_sdk import progress as _progress
from depz_camera_sdk.errors import DepzError, ErrorCode

from . import _calls, _native
from .base import InferenceBase, _NativeInference

__all__ = ["build_inference", "download_model", "input_size_support", "is_model_cached", "stderr_progress"]

# engine_options -> depz_engine_options_t: the fields (cpus DEPZ_CPUS_*, num_threads,
# max_concurrent_runs) where C holds the value, every other option as an item.
_CPUS = {"big": 1, "little": 2, "all": 3}
_CPUS_LIST = 4
_INT32_MAX = 2**31 - 1


def stderr_progress() -> "_progress.Progress":
    """A ``progress`` function (:mod:`depz_camera_sdk.progress`) that draws a one-line display
    on stderr: for scripts and CLIs; the library itself never prints. A download shows its
    bytes (throttled to ~10 Hz, the line ends when it completes); the other stages print their
    name when they start. Make a fresh one per call::

        build_inference(slug, variant, progress=stderr_progress())
    """
    state = {"last": 0.0}

    def _cb(stage: str, done: int, total: int) -> None:
        if stage != "download":
            if done == 0:
                print(f"  {stage}…", file=sys.stderr, flush=True)
            return
        now = time.monotonic()
        if total > 0 and done < total and (now - state["last"]) < 0.1:
            return
        state["last"] = now
        if total > 0:
            pct = 100.0 * done / total
            mb_d, mb_t = done / (1 << 20), total / (1 << 20)
            line = f"  {pct:5.1f}%  {mb_d:7.1f} / {mb_t:7.1f} MB"
        else:
            line = f"  {done / (1 << 20):7.1f} MB"
        end = "\n" if (total > 0 and done >= total) else ""
        print(f"\r{line}", end=end, file=sys.stderr, flush=True)

    return _cb


def _catalog_model(slug: str):
    from ._catalog import native_models
    return next((m for m in native_models() if m.slug == slug), None)


def _whole(value) -> bool:
    return isinstance(value, int) and not isinstance(value, bool)


def _engine_options(options: "Optional[dict]") -> dict:
    """``engine_options`` -> the keyword arguments of the native create (cpus, cpu_list,
    num_threads, max_concurrent_runs, items). The library checks them all against engines.json,
    as the reference's ``_check_engine_takes``: an option the engine does not take, then each
    value in order (``invalid_argument`` ``{engine, options}`` / ``{engine, option}``). A field's
    value C cannot hold (``num_threads=0``, ``cpus="middle"``) goes as an item, which the library
    refuses as that option's wrong value after the check that the engine takes it; the other
    options are items, the value as JSON text."""
    if options is None:
        return {}
    if not isinstance(options, dict) or not all(isinstance(k, str) for k in options):
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"engine_options must be a dict of option names, got {options!r}")
    out: dict = {}
    items: list = []
    for name, value in options.items():
        if name in ("num_threads", "max_concurrent_runs") and _whole(value) and 1 <= value <= _INT32_MAX:
            out[name] = value
        elif name == "cpus" and isinstance(value, str) and value in _CPUS:
            out["cpus"] = _CPUS[value]
        elif (name == "cpus" and isinstance(value, (list, tuple)) and 0 < len(value) <= 64
              and all(_whole(c) and 0 <= c <= _INT32_MAX for c in value)):
            out["cpus"], out["cpu_list"] = _CPUS_LIST, [int(c) for c in value]
        else:
            try:
                text = json.dumps(value, allow_nan=False)
            except (TypeError, ValueError):
                text = ""           # no JSON: the library refuses it as a wrong value
            items.append((name, text))
    if items:
        out["items"] = items
    return out


def input_size_support(inference_slug: str,
                       engine: "Optional[str]" = None,
                       ) -> "tuple[str, tuple[tuple[int, int], ...]]":
    """Which model input sizes ``input_size=`` of :func:`build_inference`
    accepts for an inference, as ``(kind, sizes)``, on ``engine`` - for
    None the engine :func:`build_inference` would take for the family
    (its recommended variant, else its first) on this host:

    * ``("any", sizes)`` — any ``(H, W)`` whose sides are multiples of
      :data:`INPUT_SIZE_MULTIPLE`: a classical matcher, or a network
      that ships a file for free sizes and an engine that can use it
      (``engine`` given and one of ONNX Runtime, OpenVINO,
      MNN, TensorRT);
    * ``("listed", sizes)`` — only the listed sizes: the catalog's
      variants; on an engine that runs only files built ahead for the
      device (the Rockchip NPU, ``rknn-npu``) the sizes DEPZ built for
      this board's processor (``contracts/models/artifacts.json``) —
      empty when the model is not offered there.

    ``sizes`` is the catalog's own ``(H, W)`` list, or the prebuilt list
    (without the sizes whose files were measured on a board of this
    processor outside the tolerance). Pure — no downloads."""
    if _catalog_model(inference_slug) is None:
        return _own_size_support(inference_slug, engine)
    kind, sizes = _native.model_input_sizes(_calls.context(), inference_slug, engine)
    return kind, tuple(sizes)


def _own_size_support(slug: str, engine: "Optional[str]") -> "tuple[str, tuple[tuple[int, int], ...]]":
    """input_size_support of a program's own model (registered, not in the native catalog): the
    reference's rule for a family the model base does not know - no free-size file, nothing
    built for a board. An unknown slug: the registry's ``not_found``."""
    from . import _model_base
    from .registry import get_inference
    cls = get_inference(slug)
    sizes = tuple(dict.fromkeys(tuple(v.input_size) for v in cls.variants() if v.input_size))
    if not cls.NEURAL:
        return "any", sizes
    kind = str(engine).partition("-")[0].lower() if engine else None
    policy = next((e["size_policy"] for e in _model_base.ENGINES["engines"] if e["kind"] == kind), None)
    if policy == "prebuilt-list":
        return "listed", ()
    return "listed", sizes


def download_model(
    inference_slug: str,
    inference_variant_slug: str,
    *,
    engine: "Optional[str]" = None,
    input_size: "Optional[tuple[int, int]]" = None,
    progress: "Optional[_progress.Progress]" = None,
) -> "list[Path]":
    """Download (and check) the files :func:`build_inference` would run for
    the same arguments, without loading anything; the paths, the entry
    point first (empty for a classical matcher, which has none). Files
    already in the cache are not fetched again (a cache hit is a few
    ``stat()`` calls).

    The engine and the size are checked first, as in
    :func:`build_inference`: a model the engine may not run raises
    ``DepzError`` (``model_not_offered``) before any byte is fetched; with
    no ``engine`` the engine :func:`build_inference` would take decides the
    file (on a Rockchip board the NPU's own file). A failed download raises
    ``download_failed``. ``progress(stage, done, total)`` is told the
    ``"download"`` bytes on the caller's thread; a true return cancels
    (``aborted``) — :mod:`depz_camera_sdk.progress`."""
    in_w, in_h = _calls.size_args(input_size)
    with _progress.reporting(progress):
        _native.model_download(_calls.context(), inference_slug, inference_variant_slug, engine,
                               in_w, in_h, _context.progress_fn())
    return [Path(p) for p in json.loads(_native.model_files(
        _calls.context(), inference_slug, inference_variant_slug, engine, in_w, in_h))]


def is_model_cached(
    inference_slug: str,
    variant_slug: str,
    *,
    engine: "Optional[str]" = None,
    input_size: "Optional[tuple[int, int]]" = None,
) -> bool:
    """Whether :func:`build_inference` with the same arguments starts from
    the cache, without the network: the file the engine would run is there
    (on the Rockchip NPU the file DEPZ built for this board and size, at
    a size that is not the variant's own the family's free-size file or
    the catalog file of that size, else the variant's files). With no
    ``engine`` every engine :func:`build_inference` would try is asked in
    its order: an engine whose file cannot be had gives way to the next, so
    one with its file here is enough (with the network the first engine's
    file is still downloaded then).
    Read-only: ``stat()`` calls, no download, no hashing. A model that
    cannot run on the engine (or at the size) is ``False``."""
    in_w, in_h = _calls.size_args(input_size)
    return _native.model_is_cached(_calls.context(), inference_slug, variant_slug, engine,
                                   in_w, in_h)


def build_inference(
    inference_slug: str,
    inference_variant_slug: str,
    *,
    engine: "Optional[str]" = None,
    input_size: "Optional[tuple[int, int]]" = None,
    progress: "Optional[_progress.Progress]" = None,
    engine_options: "Optional[dict]" = None,
) -> "InferenceBase":
    """One-shot: ``(inference_slug, variant_slug)`` → fully-initialized
    :class:`InferenceBase`.

    1. :func:`~depz_camera_sdk_inference.get_inference` resolves the
       inference class (an unknown slug: ``not_found``), then
       :meth:`get_variant` looks up the variant.
    2. The files are fetched as :func:`download_model` does (downloads on
       first use; a cache hit is read-only ``stat()`` calls).
    3. Classical inferences (``cls.NEURAL = False``) are constructed
       directly with ``variant.inference_kwargs``. Neural ones get an
       :class:`InferenceEngine` built around the entry-point file and
       passed via ``engine=``.

    ``engine`` — the engine slug (:func:`~depz_camera_sdk_inference.describe_engines`), in
    any case (``openvino-npu`` is ``openvino-NPU``); one that is not listed there
    raises ``DepzError`` ``invalid_argument`` before anything is downloaded. Given,
    the model runs on EXACTLY that engine, never another: an engine that
    must not run this model at this size raises ``DepzError`` with the code
    ``model_not_offered`` (:func:`~depz_camera_sdk_inference.model_support` — today:
    Depth Anything on TensorRT, Metric3D on ``tensorrt-fp16``, Metric3D
    and C-Fast-FoundationStereo on the Intel NPU, C-FFS on TensorRT at
    1920x1088 and on ``tensorrt-fp16`` from 960 px, some Lite Any Stereo
    sizes on the Intel NPU; on the Rockchip NPU, a model or a size DEPZ did
    not build for the board, or whose file is outside the tolerance on
    it); an engine this host does not have raises ``unavailable`` as the
    engine is constructed, before the model is loaded — its message names
    what is missing (the Rockchip NPU off a supported board: before the
    size is looked at). The precision the engine computes in is the
    contract's (:attr:`~depz_camera_sdk_inference.ModelSupport.precision`). Omitted, the
    rule of the data applies: the first engine of the contract's fixed
    order (``contracts/models/engines.json`` ``order``: TensorRT, CUDA, …,
    the CPU) that the host has, that is not ``explicit_only`` and for which
    :func:`~depz_camera_sdk_inference.model_support` is ok and verified — on an
    NVIDIA GPU with TensorRT ``tensorrt-fp16`` / ``-fp32`` for the models
    verified for it, CUDA for the others; on a Rockchip board the NPU for
    the models and sizes DEPZ built for it, the CPU for the rest. No engine
    installed raises ``unavailable``. All of these are raised before
    anything is downloaded; a failed download raises ``download_failed``.

    ``progress(stage, done, total)`` — told, on the caller's thread, the
    ``"download"`` bytes, ``"prepare"`` (the engine is created for the
    model) and ``"build"`` (TensorRT builds a plan: minutes, once); a true
    return cancels the call (``aborted``) —
    :mod:`depz_camera_sdk.progress`. Silent without one.

    ``input_size`` — ``(H, W)`` of the model input when it should differ
    from the variant's own, e.g. the canvas of a region of interest
    (``depz_camera_sdk_depth.plan_region``). A classical matcher takes any size. A
    network needs sides that are multiples of
    :data:`INPUT_SIZE_MULTIPLE`; it takes any such size when its family
    ships a file for free sizes
    and the engine can pin one (ONNX Runtime, OpenVINO, TensorRT);
    otherwise the size must be one of the catalog's — the file of the
    variant with that size is used. On the Rockchip NPU (``rknn-npu``)
    the size — ``input_size`` or the variant's own — must be one DEPZ
    built for the board's processor; that file is downloaded. :func:`input_size_support` tells
    which case applies. The variant still names the model and what is
    known about it; the engine is built for ``input_size``.

    ``engine_options`` — options of the engine that runs the model, as
    ``engines.json`` ``options`` lists them for its kind and
    :attr:`EngineInfo.options` names them. ``num_threads`` is the threads
    inside one run (ONNX Runtime, OpenVINO, MNN; default: the CPUs this
    process may use - a container's quota, the affinity, the fast cores of
    a big.LITTLE CPU - at most ``engines.json`` ``default_threads.max``),
    ``max_concurrent_runs`` the runs in flight at once (ONNX Runtime,
    OpenVINO, RKNN); ``mnn`` also takes ``device`` = ``"cpu"`` (the only
    device today) and ``cpus`` = ``"big"`` /
    ``"little"`` / ``"all"`` / a list of core numbers, OpenVINO
    ``do_models_cache``, TensorRT ``builder_optimization_level``. A classical
    matcher (``sgbm``, ``stereo_bm``) has no engine and takes ``num_threads``
    alone: the threads of the SDK's OpenCV, one number for the process
    (decoding and rectifying take it too; the last one given counts; the
    disparity does not change; default: the board's, else one a core). An option
    that engine does not take, or a wrong value, is ``DepzError``
    ``invalid_argument`` (before anything is downloaded). What
    ``build_inference`` sets itself (``engines.json`` ``make_engine_options``
    of the kind: the input shape, the output, the precision,
    the board's processor, ``cache_dir``) is not an option here: build the
    engine yourself for those: ``cls(engine=make_engine(slug, path, **options))``."""
    options = _engine_options(engine_options)
    model = _catalog_model(inference_slug)
    if model is None:
        return _build_own(inference_slug, inference_variant_slug, engine, input_size, engine_options)
    in_w, in_h = _calls.size_args(input_size)
    with _progress.reporting(progress):
        ctx = _calls.context()
        fn = _context.progress_fn()
        # create checks the options, then fetches the files (the download's bytes to progress)
        native = _native.Inference.create(ctx, inference_slug, inference_variant_slug, engine,
                                          in_w, in_h, progress=fn, **options)
    return _instance_of(inference_slug, native, model)


def _instance_of(slug: str, native, model) -> InferenceBase:
    """The family's class over the library's model (the depth package's classes,
    ``_from_native``: the reference's ``build_inference`` returns an instance of the family's
    class); a family whose class is not installed (the inference package alone): the record's
    facts on a plain :class:`InferenceBase`."""
    from . import registry
    registry._load_providers()
    cls = registry._INFERENCE_REGISTRY.get(slug)
    from_native = getattr(cls, "_from_native", None)
    if from_native is not None:
        return from_native(native)
    return _NativeInference(native, model)


def _refuse_unknown_engine(engine: str) -> None:
    """``invalid_argument`` for a name that is not an engine of this SDK on this host (the
    reference's _host_engine)."""
    from .engines import describe_engines
    from .engines._slug import canonical_slug
    canonical = canonical_slug(engine) if isinstance(engine, str) else None
    listed = [e.slug for e in describe_engines()]
    head, dot, number = (canonical or "").partition(".")
    if canonical not in {*listed, *(s.split(".", 1)[0] for s in listed)} and not (
            dot and number.isdigit() and head in listed):
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"{engine!r} is not an engine of this SDK; describe_engines() lists: "
                        + ", ".join(listed), {"engine": engine, "engines": listed})


def _build_own(slug: str, variant_slug: str, engine: "Optional[str]",
               input_size: "Optional[tuple[int, int]]",
               engine_options: "Optional[dict]" = None) -> "InferenceBase":
    """A program's own model (registered, not in the catalog): constructed as the reference
    does; the native library runs it through its adapter on first use."""
    from .registry import get_inference
    cls = get_inference(slug)
    variant = cls.get_variant(variant_slug)
    if engine is not None:
        _refuse_unknown_engine(engine)
    if input_size is not None:
        input_size = (int(input_size[0]), int(input_size[1]))
        if min(input_size) <= 0:
            raise DepzError(ErrorCode.INVALID_ARGUMENT, f"input_size must be positive, got {input_size}")
        if variant.input_size and tuple(variant.input_size) == input_size:
            input_size = None           # the variant's own size
    if engine_options and not cls.NEURAL:
        # a program's own classical matcher takes no option (the catalog's take num_threads)
        wrong = sorted(engine_options)
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"engine (none: a classical matcher) takes no option {', '.join(wrong)} "
                        f"(it takes: none)", {"engine": None, "options": wrong})
    if cls.NEURAL:
        _calls._not_yet("build_inference of a program's own network",
                        "make_engine: the engines of a program's own model file")
    kwargs = dict(variant.inference_kwargs)
    if input_size is not None:
        kwargs["canvas_size"] = input_size
    return cls(**kwargs)
