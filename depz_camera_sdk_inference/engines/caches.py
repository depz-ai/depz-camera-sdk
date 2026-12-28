"""The engines' on-disk caches: what is there, clearing, what goes by itself.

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
functions here (:func:`engine_cache_status`, :func:`clear_engine_caches`)
and never reads the folders itself (R9 V-4). What an earlier version prepared
goes by itself (:func:`drop_old_versions`).
"""
from __future__ import annotations

__all__: list = []          # internal: the API is the package's __all__

import logging
import os
import re
import stat
import sys
from pathlib import Path
from typing import Optional
from ._records import EngineCacheStatus  # noqa: F401  (the records: _records.py)

_LOGGER = logging.getLogger("depz_camera_sdk_inference.engines.caches")

# Engine kind -> its folder under the SDK cache root (make_engine's ``cache_dir``).
# Every folder an engine writes under the root is here: clear_engine_caches() removes them all
# (clear_engine_caches empties them all; test_engine_caches.py checks the list).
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


# The files of each folder whose name is the SDK's and carries the runtime's version. The other
# folders' names are the runtimes' own (openvino, coreml, migraphx): only the manual clear empties those.
_TMP = r"(?:(?:\.\d+)+\.tmp)?"          # what a killed build left
_VERSIONED = {
    "tensorrt": (re.compile(r".+-fp(?:16|32)-r(?P<recipe>\d+)-trt(?P<version>[^-]+)(?:-cu\d+)?-.+-\d+-\d+\.engine" + _TMP),
                 re.compile(r"timing-trt(?P<version>[^-]+)(?:-cu\d+)?-.+\.cache" + _TMP)),
    "onnx": (re.compile(r".+-ort(?P<version>[^-]+)-\d+-\d+\.onnx"),),
    "mnn": (re.compile(r".+-[0-9a-f]{16}-mnn(?P<version>[^-]+)\.mnn" + _TMP),),
}
_COMPANION = {"tensorrt": _DESCRIPTION_SUFFIX, "onnx": _DATA_SUFFIX, "mnn": ""}


def _of_another_version(kind: str, name: str, version: str) -> bool:
    """Whether ``name`` is a file this SDK's ``kind`` engine wrote with another runtime version
    than ``version`` (TensorRT: or with another build recipe)."""
    from .tensorrt_engine import BUILD_RECIPE
    for rx in _VERSIONED[kind]:
        m = rx.fullmatch(name)
        if m is not None:
            return m["version"] != version or int(m.groupdict().get("recipe") or BUILD_RECIPE) != BUILD_RECIPE
    return False


def drop_old_versions(kind: str, folder: Path, version: str) -> int:
    """After an engine stored a new file in ``folder``: delete what it prepared for another version
    and nobody has used for 30 days (``cache_dir._drop_unused``). Files of the running
    ``version`` stay, whatever their age: making one again can take minutes."""
    from depz_camera_sdk.cache_dir import _drop_unused
    return _drop_unused(folder, lambda name: _of_another_version(kind, name, version), _COMPANION[kind])
