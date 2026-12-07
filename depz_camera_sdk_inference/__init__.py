"""DEPZ Camera SDK — inference (``depz-camera-sdk-inference``): the model
catalog, model downloads, the inference engines and what this computer can
run them on.

    from depz_camera_sdk_inference import build_inference, describe_engines, list_models

    model = build_inference("lite-any-stereo", "v2-s-640x384")   # downloads once, picks an engine

The pieces, each importable from here:

    build_inference(slug, variant, engine=None, engine_options=None)   a model on an engine
    list_models() / download_model() / is_model_cached()   the catalog (contracts/models.json)
    input_size_support(slug, engine)                         which input sizes a model takes
    describe_engines() / model_support()                     the engines here, what they may run
    default_model(engine=None, *, mono=False)                this device's recommended model (data only; mono: the catalog's)
    engine_cache_status() / clear_engine_caches()            the engines' compile caches
    install_engines(packs) / install_engines_from(archive)   engine packs into the shared engines folder
    list_engine_packs() / verify_engine_packs() / prune_engine_packs()   what the engines folder holds
    host_info()                                              GPU, CUDA, Jetson, NPU, CPU clusters
    InferenceSettings / configure_inference()                the engines' settings (DEPZ_* at import)
    register_inference / get_inference / InferenceBase       a program's own models

Depends on the base (``depz_camera_sdk``); knows nothing about depth: a model
is an input, an output, an engine and a file. The model classes of other
packages (the depth models) register themselves through the entry-point group
``depz_camera_sdk_inference.models``, read on the first lookup. Importing this
package loads no engine runtime: an engine is imported when a model is built
on it, or when the engines are described.
"""

# The package's version (scripts/set_version.py writes it with the pyprojects').
__version__ = "0.4.3"

from ._settings import InferenceSettings, configure_inference, current_inference_settings
from .base import InferenceBase
from .factory import build_inference, download_model, input_size_support, is_model_cached
from .model_file import ModelFile
from .variant import InferenceVariant
from .registry import (
    ModelInfo,
    ModelVariantInfo,
    get_inference,
    list_models,
    register_inference,
)
from .engines import (
    EngineCacheStatus,
    EngineInfo,
    ModelSupport,
    RegionLimits,
    RunningEngineInfo,
    clear_engine_caches,
    describe_engines,
    engine_cache_status,
    EngineInstallOptions,
    install_engines,
    install_engines_from,
    list_engine_packs,
    list_engines,
    model_support,
    prune_engine_packs,
    verify_engine_packs,
)
from .engines.model_policy import default_model
from .host import GpuInfo, HostInfo, host_info

__all__ = [
    "__version__",
    # Settings (the engines' DEPZ_* variables, read once, at import)
    "InferenceSettings", "configure_inference", "current_inference_settings",
    # Building a model; its files
    "build_inference", "download_model", "is_model_cached",
    "input_size_support",
    # The catalog and the registry (the extension surface: a program's own models)
    "list_models", "ModelInfo", "ModelVariantInfo", "get_inference", "register_inference",
    "InferenceVariant", "ModelFile",
    # The model base class (the depth models' bases are depz_camera_sdk_depth's)
    "InferenceBase",
    # Inference engines: facts, no choice (InferenceEngine and make_engine are in
    # depz_camera_sdk_inference.engines for advanced users and tests)
    "describe_engines", "list_engines", "EngineInfo", "model_support", "ModelSupport", "RegionLimits",
    "RunningEngineInfo",
    # This device's recommended model per engine (data only: never applied by the SDK)
    "default_model",
    # Their on-disk caches
    "engine_cache_status", "EngineCacheStatus", "clear_engine_caches",
    # Engine packs (the runtimes, once per machine, shared with the native SDK)
    "install_engines", "install_engines_from", "EngineInstallOptions",
    "list_engine_packs", "verify_engine_packs", "prune_engine_packs",
    # This computer: GPU, CUDA line, WSL, Jetson, Rockchip NPU, CPU clusters
    "host_info", "HostInfo", "GpuInfo",
]

# Every public class and function names this public path as its __module__ (_public_path).
from depz_camera_sdk._public_path import publish as _publish  # noqa: E402
_publish(__name__, globals(), __all__)
del _publish
