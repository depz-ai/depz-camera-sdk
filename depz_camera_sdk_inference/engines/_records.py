"""The engines' records: plain frozen dataclasses, no behaviour. The client binding
carries this file as it is and fills the records from the C structs (contracts/sdk/
porting.md, "Vendored Python modules"). Each is public where its module re-exports it
(__module__: its public path)."""
from dataclasses import dataclass, field
from typing import Optional

from .._model_base import ENGINES as _ENGINES

_LIMITS = _ENGINES["region_limits"]


@dataclass(frozen=True, slots=True)
class EngineInfo:
    """One inference engine and whether this host can run it — a fact,
    no recommendation (:func:`describe_engines`)."""

    slug: str
    """The engine's slug, what ``build_inference(..., engine=)`` takes
    (``"onnx-cuda"``, ``"openvino-GPU.0"``, ``"tensorrt-fp16"``)."""
    kind: str
    """The runtime: ``onnx``, ``openvino``, ``tensorrt``, ``rknn`` or ``mnn``."""
    device: str
    """The slug's tail: the device or execution provider (``CPU``,
    ``GPU.0``, ``cuda``, ``npu``); for TensorRT the precision it builds
    in (``fp16`` / ``fp32``), on the NVIDIA GPU; ``""`` for a bare slug
    (``mnn``: its device is the engine option ``device``)."""
    available: bool
    """This host can run it now (the runtime is installed and sees the
    device)."""
    unavailable_reason: Optional[str]
    """Why not, for people (None when available)."""
    precisions: "tuple[str, ...]"
    """The precisions it computes in (``engines.json``; TensorRT: the
    one of its slug)."""
    explicit_only: bool = False
    """Runs only when asked for by name: ``build_inference`` without an
    engine never picks it (``engines.json`` ``explicit_only``)."""
    options: "tuple[str, ...]" = ()
    """The options ``build_inference(..., engine_options={...})`` takes for
    this engine (``engines.json`` ``options``: ``("device", "cpus",
    "num_threads")`` for ``mnn``, ``("max_concurrent_runs",)`` for ``rknn-npu``,
    ``("num_threads", "max_concurrent_runs", "do_models_cache")`` for
    OpenVINO)."""
    installed: bool = False
    """Its runtime is installed (the Python package, or the RKNN2 library
    file, is there; nothing is loaded to tell). ``available`` needs more:
    the runtime must also see a device it runs on."""
    usable: Optional[bool] = None
    """Whether it was probed and runs here: True / False, None when not
    probed yet. :func:`describe_engines` probes every engine (the first
    call of a process loads the runtimes), so here it is never None and
    equals ``available``; the native SDK's describe does not load runtimes
    and leaves it unknown until ``depz_engine_probe`` or the first model."""
    runtime_version: Optional[str] = None
    """The vendor runtime's version as ``"major.minor.patch"`` (``"1.26.0"``;
    TensorRT 10.3.0.30 is ``"10.3.0"``: :func:`registry.runtime_version_form`,
    ``contracts/engines/runtime_version_vectors.json``), None when none is
    installed or it does not say: read from the pip distribution's metadata
    (``engines.json`` ``python_runtimes``), the RKNN2 library's file, or a
    loaded module's ``__version__``. ``untested`` is decided on the full version."""
    untested: bool = False
    """The runtime is newer than the release line this SDK was tested with
    (``engines.json`` ``python_runtimes``: ``1.26`` for ONNX Runtime from
    the ``cpu`` extra): the engine runs, but its results were not checked
    with that version."""
    hidden: bool = False
    """Left out of what a host offers (``list_engines("available")``, the
    dropdowns; ``engines.json`` ``hidden``), still built when asked for by
    name, and the rule may still pick one that is not ``explicit_only``
    (``tensorrt-fp32`` for a model TensorRT runs in FP32 only). Also an
    engine that is not available on a platform where it cannot exist
    (``engines.json`` ``engine_platform_unoffered``: OpenVINO on Android),
    so no list shows it as one to install. A list of what to offer is the
    available engines that are not hidden."""
    engine_class: str = "cpu"
    """The engine's coarse hardware class: ``"cpu"``, ``"igpu"`` or ``"nvidia"``
    (``engines.json`` ``engine_class``; the classes and their ranks are its
    ``engine_classes``). What a model's recommended and minimum
    engine class are matched against; ``"cpu"`` for an engine the contract does
    not name (a program's own)."""


@dataclass(frozen=True, slots=True)
class RegionLimits:
    """The limits of a region of the frame and of a model input, in pixels at
    the model's density (:attr:`ModelSupport.region_limits`; ``engines.json``
    ``region_limits``: the same for every model and engine today)."""

    min_width: int = _LIMITS["min_width"]
    """The narrowest region the helpers produce."""
    min_height: int = _LIMITS["min_height"]
    """The lowest region the helpers produce."""
    good_width: int = _LIMITS["good_width"]
    """Below this width the networks measurably lose accuracy."""
    good_height: int = _LIMITS["good_height"]
    """Below this height the networks measurably lose accuracy."""
    input_multiple: int = _LIMITS["input_multiple"]
    """A network's input sides are multiples of this (a region plus its
    margin is rounded up to it)."""
    left_margin_max_px: int = _LIMITS["left_margin_max_px"]
    """The most columns of real scene kept to the left of a region inside the
    model input (the right eye's match of a pixel lies left of it)."""
    left_margin_share: int = _LIMITS["left_margin_share"]
    """The margin is at most the region's width divided by this:
    ``min(left_margin_max_px, region_width // left_margin_share)``."""


@dataclass(frozen=True, slots=True)
class ModelSupport:
    """Whether an engine may run a model at a size: the answer of
    :func:`model_support` (``contracts/models/engines.json``
    ``model_support`` documents the shape and the codes)."""

    family: str
    """The model family (inference slug)."""
    variant: Optional[str]
    """The variant slug."""
    engine: str
    """The engine slug asked about, in its canonical form (``openvino-npu``
    is ``openvino-NPU``: ``engines.json`` ``slug_about``)."""
    input_size: "Optional[tuple[int, int]]"
    """``(H, W)`` asked about; None = the variant's own size."""
    ok: bool
    """The engine may run the model at this size."""
    code: Optional[str]
    """None when ok, else why not: ``unknown_engine`` (the slug is not an
    engine of the SDK, in any case), ``no_prebuilt_file`` (MNN: DEPZ built
    no file of the model for it), ``not_offered`` (a ``never`` entry of
    ``compat.json``), ``precision_not_verified`` (TensorRT below the
    verified precision), ``below_min_input`` (a side below the entry's
    ``min_input``), ``input_too_large`` (a side at or above one of its
    ``refused_from`` sizes), ``size_not_built`` / ``no_files_for_device``
    (the Rockchip NPU: no file DEPZ built for this size / for this board),
    ``out_of_tolerance`` (the Rockchip NPU: the file of this size was
    measured on a board outside the tolerance)."""
    reason: Optional[str]
    """None when ok, else the sentence for people."""
    precision: Optional[str]
    """The precision the engine computes the family in, from
    ``compat.json``: what ``build_inference`` tells OpenVINO and MNN to
    compute in (``fp32`` on OpenVINO's CPU; MNN per device), TensorRT's
    verified one (also when the asked precision is refused), ``tf32`` on
    ``onnx-cuda``; None: the engine's own default."""
    verified: bool = True
    """False only on an engine that needs a decision per family
    (``engines.json`` ``verified_per_family``: TensorRT, MNN;
    ``verified_per_family_engines``: the ONNX Runtime providers nobody has
    measured - CoreML, DirectML, MIGraphX, QNN) for a family the
    contract has none for (a user's own model): it runs when asked for by
    name; ``build_inference`` without an engine never picks it."""
    region_kind: str = "any"
    """What sizes a region of the model's whole frame (the variant's own
    size) may run at on this engine: ``"any"`` (any input in multiples of 32:
    the region plus its margin, rounded up) or ``"listed"`` (only
    :attr:`region_sizes`: an engine that runs prebuilt files - the Rockchip
    NPU - a family with fixed-size files only, or an engine that builds per
    size and so snaps a region to a ladder - TensorRT, the Intel NPU,
    ``engines.json`` ``region_ladder``)."""
    region_sizes: "tuple[tuple[int, int], ...]" = ()
    """With ``region_kind`` ``"listed"``: the ``(H, W)`` inputs a region may
    use, every one smaller than the whole frame on a side and larger on none,
    smallest first (empty: no region mode on this engine); empty for ``"any"``."""
    region_limits: RegionLimits = field(default_factory=RegionLimits)
    """The limits of a region and of a model input (:class:`RegionLimits`)."""
    min_input: "Optional[tuple[int, int]]" = None
    """The smallest input ``(H, W)`` the engine computes the model correctly at
    (``compat.json`` ``min_input`` of the entry that decides the model on the engine:
    the Intel NPU on Lite Any Stereo); an input with a side below it is refused
    (``below_min_input``). None: no such floor. A region editor snaps to it."""
    warning: Optional[str] = None
    """Advice that does not stop the model, for people: asked with a ``window`` that is wider than
    the family is accurate on (``compat.json`` ``window_limits``: C-Fast-FoundationStereo on a
    sphere window above 120 degrees across), the sentence saying so; else None. Independent of
    :attr:`ok`: the model runs on any window."""


@dataclass(frozen=True, slots=True)
class RunningEngineInfo:
    """The engine a built model runs on, as it really runs
    (:meth:`~depz_camera_sdk_inference.InferenceBase.engine_info`):
    what a TensorRT plan was built as, which the slug alone does not say."""

    slug: str
    """The engine's slug (``"tensorrt-fp16"``)."""
    precision: Optional[str] = None
    """What it computes in: ``"fp16"`` / ``"fp32"``; None when the engine
    leaves it to the runtime's default for the device (OpenVINO without a
    precision, ONNX Runtime). A TensorRT FP16 build that failed its check
    runs in ``"fp32"``."""
    fp32_layers: Optional[int] = None
    """TensorRT: the layers an FP16 build kept in FP32 (mixed precision);
    None for other engines."""
    total_layers: Optional[int] = None
    """TensorRT: the plan's layers; None for other engines."""
    opt_level: Optional[int] = None
    """TensorRT: the builder optimization level (0-5) the plan was built
    with; None for other engines."""
    max_concurrent_runs: int = 1
    """How many runs of the model are in flight at once (the engine option
    ``max_concurrent_runs``: the engine's pool; :attr:`InferenceEngine.parallel_runs`)."""


@dataclass(frozen=True, slots=True)
class EngineCacheStatus:
    """What the engine caches hold for one model variant
    (:func:`engine_cache_status`)."""

    family: str
    """The model family (``"lite-any-stereo"``)."""
    variant: str
    """The variant (``"v2-s-640x384"``)."""
    tensorrt_plans: int
    """TensorRT plans built from the variant's model file (any precision,
    TensorRT version or GPU)."""
    tensorrt_bytes: int
    """Their size on disk, descriptions included."""
    tensorrt_opt_level: Optional[int]
    """The TensorRT builder optimization level (0-5) the newest of them was
    built with; None without a plan. A plan whose description does not
    record it was built at TensorRT's own default (3)."""
