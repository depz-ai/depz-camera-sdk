"""Stereo inference engines (OpenVINO, ONNX Runtime, TensorRT, RKNN, MNN) with a
unified async API — and the facts about them: :func:`describe_engines`
(which engines exist and whether this host can run them) and
:func:`model_support` (whether an engine may run a model at a size); their
on-disk caches (:func:`engine_cache_status`, :func:`clear_engine_caches`); their runtimes'
packs (:func:`install_engines`). The progress of a blocking call is the
base's (:mod:`depz_camera_sdk.progress`).
"""

from .base import EventFuture, InferenceEngine, InferenceFuture, RunningEngineInfo
from .caches import EngineCacheStatus, clear_engine_caches, engine_cache_status
from .packs import (EngineInstallOptions, install_engines, install_engines_from, list_engine_packs,
                    prune_engine_packs, verify_engine_packs)
from .model_policy import ModelSupport, RegionLimits, model_support, tensorrt_precision
from .registry import (
    EngineInfo, describe_engines, list_engines, make_engine, parse_engine_slug, priority_rank,
)

__all__ = [
    "InferenceEngine", "InferenceFuture", "EventFuture", "RunningEngineInfo",
    "describe_engines", "EngineInfo", "list_engines", "make_engine",
    "parse_engine_slug", "priority_rank",
    "model_support", "ModelSupport", "RegionLimits", "tensorrt_precision",
    "clear_engine_caches", "engine_cache_status", "EngineCacheStatus",
    "install_engines", "install_engines_from", "EngineInstallOptions", "list_engine_packs", "verify_engine_packs", "prune_engine_packs",
]

# Every public class and function names this public path as its __module__ (_public_path).
from depz_camera_sdk._public_path import publish as _publish  # noqa: E402
_publish(__name__, globals(), __all__)
del _publish
