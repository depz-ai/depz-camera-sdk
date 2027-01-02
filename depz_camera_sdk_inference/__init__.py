# SPDX-License-Identifier: Apache-2.0
"""DEPZ Camera SDK, inference (``depz-camera-sdk-inference``), the client: the model catalog,
the downloads, the inference engines (native plugins) and what this computer runs, over the
native library ``libdepz_inference``.

The reference's interface (``depz_camera_sdk_inference`` of the reference SDK), bound to the
C ABI (``depz/inference.h``): the catalog, the downloads, building a model on an engine, the
engines' facts. The native library and its engine plugins come with the wheel; the runtimes of
the installed engine extras are given to them (``_engine_paths``). The names the reference
will drop after M3 (R11-D1) are not bound. :func:`host_info` is the reference's own Python
(``host.py``, carried as it is: the host's facts have no C form yet).
"""
from __future__ import annotations

import os
import sys

import depz_camera_sdk  # libdepz first: _native and libdepz_inference link it

if sys.platform == "win32":
    # No RPATH on Windows: libdepz (depz.dll) is in the base package's folder. Kept open for
    # the process (the handle's lifetime is the directory's).
    _DLL_DIRS = [os.add_dll_directory(os.path.dirname(depz_camera_sdk.__file__))]

from . import _engine_paths, _native  # noqa: E402

# The package's version (scripts/set_version.py writes it with the pyprojects').
__version__ = "0.9.10"


def _runtime_paths() -> list[str]:
    """The installed engine extras' library folders, given to the native loader once."""
    return _engine_paths.add_runtime_dirs(_native.engine_add_search_path)


# At import, before any engine call of the process: build_inference, a pipeline's depth stage and
# the engine listing all reach the native loader, which finds the pip extras' runtimes only in the
# folders given here (finding them reads paths, it imports no vendor package). Without this, the
# listing (which gave them) said "available" and a create before it "engine pack not installed".
_runtime_paths()


# _describe_engines / _probe_engine: the wheels' smoke (scripts/client_wheels/smoke.py), private.
def _describe_engines() -> list[dict]:
    """Every engine with what this host has of it (the native ``depz_describe_engines``: files
    only, no runtime loaded)."""
    _runtime_paths()
    return _native.describe_engines()


def _probe_engine(slug: str) -> dict:
    """Whether ``slug`` runs here (``depz_engine_probe``: loads its runtime once)."""
    _runtime_paths()
    return _native.engine_probe(slug)


from ._settings import InferenceSettings, configure_inference, current_inference_settings  # noqa: E402
from .base import InferenceBase  # noqa: E402
from ._check import check  # noqa: E402
from .factory import build_inference, download_model, input_size_support, is_model_cached, prepare_model  # noqa: E402
from ._catalog import list_models  # noqa: E402
from .engines.model_policy import default_model  # noqa: E402
from ._records import ModelInfo, ModelVariantInfo  # noqa: E402
from .model_file import ModelFile  # noqa: E402
from .host import GpuInfo, HostInfo, host_info  # noqa: E402
from .registry import get_inference, register_inference  # noqa: E402
from .variant import InferenceVariant  # noqa: E402
from .engines import (  # noqa: E402
    EngineCacheStatus,
    EngineInfo,
    EngineInstallOptions,
    ModelSupport,
    RegionLimits,
    RunningEngineInfo,
    clear_engine_caches,
    describe_engines,
    engine_cache_status,
    install_engines,
    install_engines_from,
    list_engine_packs,
    list_engines,
    model_support,
    prune_engine_packs,
    verify_engine_packs,
)

__all__ = [
    "__version__",
    "InferenceSettings", "configure_inference", "current_inference_settings",
    "build_inference", "download_model", "input_size_support", "is_model_cached", "prepare_model", "check",
    "list_models", "ModelInfo", "ModelVariantInfo",
    "InferenceBase",
    "get_inference", "register_inference", "InferenceVariant", "ModelFile",
    "describe_engines", "list_engines", "EngineInfo", "model_support", "ModelSupport", "RegionLimits", "RunningEngineInfo",
    "default_model",
    "host_info", "HostInfo", "GpuInfo",
    "engine_cache_status", "EngineCacheStatus", "clear_engine_caches",
    "install_engines", "install_engines_from", "EngineInstallOptions",
    "list_engine_packs", "verify_engine_packs", "prune_engine_packs",
]

from depz_camera_sdk._public_path import publish as _publish  # noqa: E402

_publish(__name__, globals(), __all__)
del _publish
