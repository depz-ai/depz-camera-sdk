# SPDX-License-Identifier: Apache-2.0
"""The inference package's settings: one record, :class:`InferenceSettings`,
and the one place the package reads its environment.

The base's :class:`depz_camera_sdk.Settings` holds what every installation
needs (the cache, the calibration web, recalibration, the logs); this record
holds what only the engines need. At import the package takes a copy of its
``DEPZ_*`` variables; the first :func:`current_inference_settings` turns that
copy into an :class:`InferenceSettings` (:meth:`InferenceSettings.from_env`).
Nothing in the package reads ``os.environ`` after that: a program changes a
setting with :func:`configure_inference`. ``contracts/settings.json``
``inference_settings`` is this record for other implementations
(``scripts/export_contracts.py``); the C API's ``depz_inference_config_t``
(``depz/inference.h``) has its fields except :attr:`InferenceSettings.rknn_runtime`,
which is the Python reference's only.
"""
from __future__ import annotations

import os
import threading
from dataclasses import dataclass, field, fields, replace
from typing import Mapping, Optional
from depz_camera_sdk.errors import DepzError, ErrorCode

__all__ = ["InferenceSettings", "configure_inference", "current_inference_settings"]

DEFAULT_TENSORRT_OPT_LEVEL = 1
TENSORRT_OPT_LEVELS = range(0, 6)

# The variables of this record (copied at import).
VARIABLES = ("DEPZ_TENSORRT_OPT_LEVEL", "DEPZ_RKNN_RUNTIME", "DEPZ_LITERT_ACCELERATOR", "DEPZ_OPENCL_LIBRARY",
             "DEPZ_MODEL_INDEX", "DEPZ_ENGINE_INDEX")


def _setting(default, env: Optional[str], kind: str, meaning: str, *, c: bool = True):
    return field(default=default, metadata={"env": env, "kind": kind, "meaning": meaning,
                                            "c": c})


@dataclass(frozen=True)
class InferenceSettings:
    """Everything the engines would otherwise take from the environment.

    The package starts with :meth:`from_env` of the environment it was
    imported in; :func:`configure_inference` replaces the settings for the
    process. Each field names its ``DEPZ_*`` variable
    (``contracts/settings.json`` ``inference_settings``)."""

    tensorrt_opt_level: int = _setting(
        DEFAULT_TENSORRT_OPT_LEVEL, "DEPZ_TENSORRT_OPT_LEVEL", "integer 0-5",
        "TensorRT builder optimization level of the plans built from now on; the variable not a "
        "number: the default; clamped to 0-5")
    """TensorRT builder optimization level (0-5) of the plans built from
    now on."""

    rknn_runtime: Optional[str] = _setting(
        None, "DEPZ_RKNN_RUNTIME", "path",
        "the RKNN2 runtime library the rknn-npu engine loads; None: librknnrt.so of the "
        "environment, then the system's. Process-wide: the library is loaded once, by the first "
        "engine probe or rknn-npu model, and stays; a later change does not load another. Python "
        "reference only (the native SDK reads DEPZ_RKNN_RUNTIME itself, also process-wide)",
        c=False)
    """The RKNN2 runtime library the ``rknn-npu`` engine loads; ``None``:
    the environment's ``librknnrt.so``, then the system's.

    Process-wide: the library is loaded once (the first engine probe, e.g.
    :func:`~depz_camera_sdk_inference.describe_engines`, or the first
    ``rknn-npu`` model) and stays loaded, so set it with
    :func:`configure_inference` before that; a later change has no effect
    in the same process. Not in the C API's ``depz_inference_config_t``."""

    litert_accelerator: Optional[str] = _setting(
        None, "DEPZ_LITERT_ACCELERATOR", "path",
        "the folder holding LiteRT's GPU accelerator as libLiteRtGpuAccelerator.so for the litert-gpu "
        "engine; None: the engines folder's copy (install_engines(['litert'])). Python reference (the "
        "native SDK reads DEPZ_LITERT_ACCELERATOR itself, process-wide: that folder, or file, in place "
        "of the litert pack's accelerator)",
        c=False)
    """The folder holding LiteRT's GPU accelerator (``libLiteRtGpuAccelerator.so``) for the
    ``litert-gpu`` engine; ``None``: the engines folder's copy
    (``install_engines(["litert"])``). Not in the C API's ``depz_inference_config_t``."""

    opencl_library: Optional[str] = _setting(
        None, "DEPZ_OPENCL_LIBRARY", "path",
        "the OpenCL library the litert-gpu engine's accelerator opens; None: the system's libOpenCL, "
        "then the GPU vendor paths of engines.json (litert-gpu-cl opencl_paths). Process-wide: the "
        "accelerator opens it once, with the first litert-gpu engine. Python reference (the native "
        "litert plugin reads DEPZ_OPENCL_LIBRARY itself, also process-wide)",
        c=False)
    """The OpenCL library LiteRT's GPU accelerator opens (``litert-gpu``); ``None``: the
    system's ``libOpenCL``, then the vendor paths of the component (the RK3588's Mali blob).
    Process-wide: opened once, by the first ``litert-gpu`` engine. Not in the C API."""

    model_index: Optional[str] = _setting(
        None, "DEPZ_MODEL_INDEX", "url",
        "a mirror of the model files: a base URL (https:// or file://) serving each file at "
        "<base>/<its registry slug>, asked instead of the depz.ai resolver; None (the variable "
        "unset or blank): the resolver. The files are checked by the same sizes and hashes")
    """A mirror of the model files: a base URL serving each file at
    ``<base>/<registry slug>``, used instead of the depz.ai resolver
    (hosts without that service, tests). ``None``: the resolver. What is
    downloaded is checked against the catalog's size and SHA-256 either
    way."""

    engine_index: Optional[str] = _setting(
        None, "DEPZ_ENGINE_INDEX", "url",
        "a mirror of the engine packs' files: a base URL (https://, http://, file://) or a folder "
        "serving each pinned file by its name, asked by install_engines instead of the manifest's "
        "URLs when its options name no index_mirror; None (the variable unset or blank): the "
        "manifest's URLs. The files are checked by the same sizes and hashes. The native SDK reads "
        "DEPZ_ENGINE_INDEX itself (depz_engines_options_t.index_mirror NULL)",
        c=False)
    """A mirror of the engine packs' files for
    :func:`~depz_camera_sdk_inference.install_engines` (its options'
    ``index_mirror`` wins). ``None``: the manifest's URLs."""

    def __post_init__(self) -> None:
        level = self.tensorrt_opt_level
        if isinstance(level, bool) or not isinstance(level, int) or level not in TENSORRT_OPT_LEVELS:
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                f"InferenceSettings.tensorrt_opt_level must be an integer 0-5, got {level!r}")
        for name in ("rknn_runtime", "litert_accelerator", "opencl_library"):
            if getattr(self, name) is not None:
                object.__setattr__(self, name, os.fspath(getattr(self, name)) or None)
        if self.model_index is not None:
            if not isinstance(self.model_index, str):
                raise DepzError(ErrorCode.INVALID_ARGUMENT,
                    f"InferenceSettings.model_index must be a URL or None, got {self.model_index!r}")
            object.__setattr__(self, "model_index", self.model_index.strip() or None)
        if self.engine_index is not None:
            if not isinstance(self.engine_index, (str, os.PathLike)):
                raise DepzError(ErrorCode.INVALID_ARGUMENT,
                    f"InferenceSettings.engine_index must be a URL, a folder or None, got {self.engine_index!r}")
            object.__setattr__(self, "engine_index", os.fspath(self.engine_index).strip() or None)

    @classmethod
    def from_env(cls, environ: Optional[Mapping[str, str]] = None) -> "InferenceSettings":
        """The settings ``environ`` (default: this process's environment
        now) gives; a variable that is not set leaves its field's default."""
        env = os.environ if environ is None else environ
        values: dict = {}
        if "DEPZ_TENSORRT_OPT_LEVEL" in env:
            try:
                level = int(env["DEPZ_TENSORRT_OPT_LEVEL"])
            except ValueError:
                level = DEFAULT_TENSORRT_OPT_LEVEL
            values["tensorrt_opt_level"] = max(0, min(5, level))
        if env.get("DEPZ_RKNN_RUNTIME", "").strip():
            values["rknn_runtime"] = env["DEPZ_RKNN_RUNTIME"].strip()
        if env.get("DEPZ_LITERT_ACCELERATOR", "").strip():
            values["litert_accelerator"] = env["DEPZ_LITERT_ACCELERATOR"].strip()
        if env.get("DEPZ_OPENCL_LIBRARY", "").strip():
            values["opencl_library"] = env["DEPZ_OPENCL_LIBRARY"].strip()
        if env.get("DEPZ_MODEL_INDEX", "").strip():
            values["model_index"] = env["DEPZ_MODEL_INDEX"].strip()
        if env.get("DEPZ_ENGINE_INDEX", "").strip():
            values["engine_index"] = env["DEPZ_ENGINE_INDEX"].strip()
        return cls(**values)


# ── the process's settings ─────────────────────────────────────────────

# What the environment held at import: the only read of it.
_ENVIRON_AT_IMPORT: dict[str, str] = {k: v for k, v in os.environ.items() if k in VARIABLES}

# The operating system's own variables the engines' messages and the files-level search name
# places by (not settings): where Windows' DLL search looks (PATH, SystemRoot; as at import: the
# package's own additions are wheel folders), where the dynamic loader looks (LD_LIBRARY_PATH,
# which the loader itself reads once, when the process starts) and where installers put
# programs. cuda_libs.unlisted_install_dirs and the files-level search behind describe_engines.
OS_VARIABLES = ("PATH", "ProgramW6432", "ProgramFiles", "LD_LIBRARY_PATH", "SystemRoot")
_OS_AT_IMPORT: dict[str, str] = {k: os.environ.get(k, "") for k in OS_VARIABLES}


def os_variable(name: str) -> str:
    """An :data:`OS_VARIABLES` value as the package was imported with it ("" when unset)."""
    return _OS_AT_IMPORT[name]

_lock = threading.Lock()
_current: Optional[InferenceSettings] = None


def current_inference_settings() -> InferenceSettings:
    """The inference settings in force: the last :func:`configure_inference`'s,
    else :meth:`InferenceSettings.from_env` of the environment the package
    was imported in."""
    global _current
    with _lock:
        if _current is None:
            _current = InferenceSettings.from_env(_ENVIRON_AT_IMPORT)
        return _current


def configure_inference(settings: InferenceSettings) -> None:
    """Replace the inference settings for this process. Child processes do
    not inherit them: give a child the record (it is picklable) and call
    ``configure_inference`` there."""
    global _current
    if not isinstance(settings, InferenceSettings):
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
            f"configure_inference expects an InferenceSettings, got {type(settings).__name__}")
    with _lock:
        _current = replace(settings)


def setting_fields():
    """The fields of :class:`InferenceSettings` with their variable, kind,
    meaning and whether the C API has them (for ``contracts/settings.json``)."""
    return fields(InferenceSettings)
