"""The engines' on-disk caches: what is there, clearing, pruning.

Three engine kinds keep what they compile under the SDK's cache folder
(:func:`depz_camera_sdk.get_cache_dir`), each in a folder of its own:

``tensorrt/``  TensorRT plans, one per model content, precision, TensorRT
               version and GPU: ``<model>-<precision>-r<recipe>-trt<version>-
               <gpu>-<size>-<mtime>.engine`` (``<model>``: its folders, stem
               and content digest), with a description next to
               each (``<plan>.engine.json``: the real precision, the FP32
               layers, the builder optimization level).
``onnx-opt/``  ONNX Runtime's optimized graphs: ``<name>-<ep>-ort<version>-
               <size>-<mtime>.onnx`` (``<name>``: the model's stem and a
               digest of its content; ``<ep>`` is ``<ep>@<W>x<H>`` when the
               free input dimensions are pinned), a model with external weights also
               ``<entry>.onnx.data``.
``openvino/``  OpenVINO's compiled-model cache (names are OpenVINO's hashes).
``mnn/``       a program's own ONNX files converted to MNN on the device.
``coreml/``    ONNX Runtime's CoreML compiled models,
``migraphx/``  ONNX Runtime's MIGraphX compiled models (``engines.json`` ``provider_options``
               ``cache_dir``: every enabled provider folder is one of these kinds).

A cache hit bumps the file's modification time, so it says when an entry
was last used. These names are the SDK's: a program asks through the
functions here (:func:`engine_cache_status`, :func:`clear_engine_caches`,
:func:`prune_engine_caches`) and never reads the folders itself (R9 V-4).
"""
from __future__ import annotations

__all__: list = []          # internal: the API is the package's __all__

import logging
import os
import stat
import sys
import time
from pathlib import Path
from typing import Optional
from ._records import EngineCacheStatus  # noqa: F401  (the records: _records.py)

_LOGGER = logging.getLogger("depz_camera_sdk_inference.engines.caches")

# Engine kind -> its folder under the SDK cache root (make_engine's ``cache_dir``).
# Every folder an engine writes under the root is here: clear_engine_caches() removes them all
# (the viewer's manual clear is the only pruning; test_engine_cache_dirs.py checks the list).
ENGINE_CACHE_DIRS = {"openvino": "openvino", "onnx": "onnx-opt", "tensorrt": "tensorrt",
                     "mnn": "mnn", "coreml": "coreml", "migraphx": "migraphx"}

_PLAN_SUFFIX = ".engine"
_DESCRIPTION_SUFFIX = ".json"      # <plan>.engine.json
_TIMING_PREFIX, _TIMING_SUFFIX = "timing-", ".cache"   # the TensorRT timing caches (tensorrt_engine.timing_cache_name)
_DATA_SUFFIX = ".data"             # <entry>.onnx.data: an optimized graph's external weights


def _root(cache_dir: "str | os.PathLike | None" = None) -> Path:
    from depz_camera_sdk.cache_dir import get_cache_dir
    return Path(cache_dir) if cache_dir is not None else get_cache_dir()


def _model_file(family: str, variant: str) -> "Path | None":
    """Where the variant's model file lives (or will), without touching it;
    None for a model without a file (a classical matcher). An unknown
    family or variant raises ``DepzError`` (``not_found``)."""
    from ..registry import get_inference
    var = get_inference(family).get_variant(variant)
    files = getattr(var, "files_to_download", ()) or ()
    return var.cache_dir / files[0].filename if files else None


def _plan_level(plan: Path) -> int:
    """The builder optimization level a plan was built with (its description)."""
    import json
    from .tensorrt_engine import TENSORRT_BUILTIN_OPT_LEVEL
    try:
        d = json.loads(plan.with_name(plan.name + _DESCRIPTION_SUFFIX).read_text(encoding="utf-8"))
        level = d.get("opt_level")
        return int(level) if level is not None else TENSORRT_BUILTIN_OPT_LEVEL
    except (OSError, ValueError, TypeError, AttributeError):
        return TENSORRT_BUILTIN_OPT_LEVEL


def _size(path: Path) -> int:
    try:
        return path.stat().st_size
    except OSError:
        return 0


def _mtime(path: Path) -> float:
    try:
        return path.stat().st_mtime
    except OSError:
        return 0.0


def engine_cache_status(family: str, variant: str) -> EngineCacheStatus:
    """What the engine caches hold for one model variant: its TensorRT
    plans, their size and the optimization level of the newest one (a
    settings panel shows it, and offers :func:`clear_engine_caches` for the
    variant after a GPU or power-mode change). Reads file names and the
    plans' descriptions only. An unknown family or variant raises
    ``DepzError`` (``not_found``)."""
    from .tensorrt_engine import plan_files
    path = _model_file(family, variant)
    plans = plan_files(path) if path is not None else []
    if not plans:
        return EngineCacheStatus(family, variant, 0, 0, None)
    size = sum(_size(p) + _size(p.with_name(p.name + _DESCRIPTION_SUFFIX)) for p in plans)
    return EngineCacheStatus(family, variant, len(plans), size,
                             _plan_level(max(plans, key=_mtime)))


def _wipe_tree(folder: Path) -> None:
    def _clear_ro(func, path, exc):
        try:
            os.chmod(path, stat.S_IWRITE)
            func(path)
        except Exception:
            _LOGGER.debug("cache wipe leftover: %s", path, exc_info=True)

    import shutil
    # ``onexc`` exists from Python 3.12; ``onerror`` gets the same three arguments.
    if sys.version_info >= (3, 12):
        shutil.rmtree(folder, onexc=_clear_ro)
    else:
        shutil.rmtree(folder, onerror=_clear_ro)


def _unlink(path: Path) -> bool:
    """Delete one file; a read-only one (OpenVINO writes some on Windows)
    has its attribute cleared and the delete retried. False when it stays."""
    try:
        try:
            path.unlink()
        except PermissionError:
            os.chmod(path, stat.S_IWRITE)
            path.unlink()
        return True
    except FileNotFoundError:
        return False
    except Exception:
        _LOGGER.debug("cache delete failed: %s", path, exc_info=True)
        return False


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
    from depz_camera_sdk.errors import DepzError, ErrorCode
    unknown = sorted(set(kinds or ()) - set(ENGINE_CACHE_DIRS))
    if unknown:
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"unknown engine kind(s) {unknown}; known: {sorted(ENGINE_CACHE_DIRS)}",
                        {"kinds": unknown})
    if (family is None) != (variant is None):
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        "clear_engine_caches: give both family and variant, or neither",
                        {"family": family, "variant": variant})
    if family is not None:
        if kinds is not None and set(kinds) != {"tensorrt"}:
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                            "only the TensorRT plans are kept per model variant",
                            {"kinds": list(kinds)})
        from .tensorrt_engine import plan_files
        path = _model_file(family, variant)
        deleted = []
        for plan in (plan_files(path) if path is not None else []):
            for f in (plan, plan.with_name(plan.name + _DESCRIPTION_SUFFIX)):
                if _unlink(f):
                    deleted.append(str(f))
        if deleted:
            _LOGGER.info("cleared the TensorRT plans of %s/%s: %d file(s)",
                         family, variant, len(deleted))
        return deleted

    cleared = []
    for kind in (kinds or tuple(ENGINE_CACHE_DIRS)):
        folder = _root() / ENGINE_CACHE_DIRS[kind]
        try:
            if not folder.is_dir():
                continue
            _wipe_tree(folder)
            _LOGGER.warning("engine cache wiped: %s", folder)
            cleared.append(str(folder))
        except Exception:
            _LOGGER.exception("engine cache wipe failed for %s", folder)
    return cleared


def _ort_version_tag() -> "str | None":
    """``ort<version>`` of the ONNX Runtime the optimized graphs of this
    environment are named with, None when it cannot be told (nothing is
    imported for it)."""
    loaded = sys.modules.get("onnxruntime")
    version = getattr(loaded, "__version__", None)
    if version is None:
        from .registry import runtime_facts
        version = runtime_facts("onnx")[1]
    return f"ort{version}" if version else None


def prune_engine_caches(*, max_age_days: float = 14.0,
                        openvino_max_age_days: float = 30.0,
                        max_total_mb: float = 2048.0,
                        cache_dir: "str | os.PathLike | None" = None) -> int:
    """Keep the engine caches tidy (a program calls it once at its start,
    off its main thread). The caches are kept across sessions - that is
    their value, a warm start - but they do not grow without end:

    - ``onnx-opt`` entries no session can hit again are deleted: built by
      another ONNX Runtime version, or no model file of the cache matches
      the (name, size, mtime) they were made from. Files that are not an
      entry (half-written leftovers) go too; an entry's external weights
      (``<entry>.onnx.data``) live and die with it.
    - TensorRT: half-written leftovers go at once; a plan's description
      lives and dies with its plan; a timing cache (``timing-*.cache``, one per
      TensorRT version and GPU, rewritten by every build) is an entry like a plan.
    - Entries unused for ``max_age_days`` are deleted (a cache hit bumps a
      file's mtime). OpenVINO's blobs (opaque names) use
      ``openvino_max_age_days``.
    - The three folders together stay within ``max_total_mb``: the least
      recently used entries are deleted first.

    ``cache_dir``: another cache root than :func:`depz_camera_sdk.get_cache_dir`.
    Returns the number of files deleted. Best effort: nothing raises, a file
    that cannot be deleted stays. Call it with no engine running."""
    from .onnx_engine import opt_cache_identity
    root = _root(cache_dir)
    now = time.time()
    deleted = 0

    def _drop(p: Path) -> None:
        nonlocal deleted
        deleted += _unlink(p)

    # The models of the cache: the identity an optimized graph must still match.
    model_ids: set = set()
    models_dir = root / "models"
    try:
        if models_dir.is_dir():
            for f in models_dir.rglob("*"):
                if f.is_file():
                    model_ids.add(opt_cache_identity(f))
    except Exception:
        _LOGGER.debug("model inventory scan failed", exc_info=True)
    ort_ver = _ort_version_tag()        # None: not checked, the age and size rules only

    entries: list = []                  # (last used, size, path)

    onnx_opt = root / ENGINE_CACHE_DIRS["onnx"]
    if onnx_opt.is_dir():
        try:
            files = [f for f in onnx_opt.iterdir() if f.is_file()]
        except OSError:
            files = []
        names = {f.name for f in files}
        for f in files:
            if f.suffix == _DATA_SUFFIX and f.name[:-len(_DATA_SUFFIX)].endswith(".onnx"):
                if f.name[:-len(_DATA_SUFFIX)] not in names:
                    _drop(f)            # its graph is gone
                continue
            if f.suffix != ".onnx":
                _drop(f)                # a half-written leftover
                continue
            data = f.with_name(f.name + _DATA_SUFFIX)
            mtime = _mtime(f)
            # <name>-<ep>-ort<version>-<size>-<mtime>.onnx (<name>: see opt_cache_identity)
            parts = f.stem.rsplit("-", 4)
            valid = False
            if len(parts) == 5:
                name, _ep, ver, size_s, mtime_s = parts
                try:
                    valid = ((ort_ver is None or ver == ort_ver)
                             and (name, int(size_s), int(mtime_s)) in model_ids)
                except ValueError:
                    valid = False
            if not valid or now - mtime > max_age_days * 86400:
                _drop(f)
                if data.name in names:
                    _drop(data)
                continue
            size = _size(f) + (_size(data) if data.name in names else 0)
            entries.append((mtime, size, f))

    ov = root / ENGINE_CACHE_DIRS["openvino"]
    if ov.is_dir():
        for f in ov.rglob("*"):
            if not f.is_file():
                continue
            mtime = _mtime(f)
            if now - mtime > openvino_max_age_days * 86400:
                _drop(f)
                continue
            entries.append((mtime, _size(f), f))

    trt = root / ENGINE_CACHE_DIRS["tensorrt"]
    if trt.is_dir():
        try:
            files = [f for f in trt.iterdir() if f.is_file()]
        except OSError:
            files = []
        for f in files:
            if f.name.endswith(_PLAN_SUFFIX + _DESCRIPTION_SUFFIX):
                if not f.with_name(f.name[:-len(_DESCRIPTION_SUFFIX)]).is_file():
                    _drop(f)
                continue
            mtime = _mtime(f)
            timing = f.name.startswith(_TIMING_PREFIX) and f.suffix == _TIMING_SUFFIX
            if (f.suffix != _PLAN_SUFFIX and not timing) or now - mtime > max_age_days * 86400:
                _drop(f)
                desc = f.with_name(f.name + _DESCRIPTION_SUFFIX)
                if desc.is_file():
                    _drop(desc)
                continue
            entries.append((mtime, _size(f), f))

    # The size budget across the folders: the least recently used first.
    budget = max_total_mb * 1024 * 1024
    total = sum(size for _mt, size, _p in entries)
    for _mt, size, f in sorted(entries):
        if total <= budget:
            break
        _drop(f)
        total -= size
        desc = f.with_name(f.name + _DESCRIPTION_SUFFIX)
        if f.suffix == _PLAN_SUFFIX and desc.is_file():
            _drop(desc)
        data = f.with_name(f.name + _DATA_SUFFIX)
        if f.suffix == ".onnx" and data.is_file():
            _drop(data)
    if deleted:
        _LOGGER.info("engine-cache prune: removed %d stale file(s)", deleted)
    return deleted
