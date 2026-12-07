"""The inference package's records: plain frozen dataclasses, no behaviour. The client binding
carries this file as it is and fills the records from the C structs (contracts/sdk/
porting.md, "Vendored Python modules"). Each is public where its module re-exports it
(__module__: its public path)."""
from dataclasses import dataclass
from typing import Optional


@dataclass(frozen=True, slots=True)
class ModelVariantInfo:
    """One variant of a model (:attr:`ModelInfo.variants`)."""

    slug: str
    """The variant slug, e.g. ``"v2-s-640x384"``; never changes."""
    label: str
    """A short display name (data, English)."""
    input_size: "Optional[tuple[int, int]]"
    """The variant's own model input ``(H, W)`` - the default
    ``input_size`` of :func:`~depz_camera_sdk_inference.build_inference`; None when
    the variant does not pin one."""
    disparity_error_px: "Optional[float]" = None
    """A stereo model's typical disparity error at this size, in input pixels
    (measured on public benchmarks: ``tools/model_eval``); with a camera's range
    factor it gives the usable distance. None: not measured."""


@dataclass(frozen=True, slots=True)
class ModelInfo:
    """One model of the catalog (:func:`list_models`)."""

    slug: str
    """The model slug, e.g. ``"lite-any-stereo"`` (the first argument of
    :func:`~depz_camera_sdk_inference.build_inference`)."""
    label: str
    """A short display name (data, English)."""
    neural: bool
    """A network that runs on an inference engine (False: a classical
    matcher, no engine and no download)."""
    mono: bool
    """A monocular depth model: it sees one eye (the only kind a source
    with one eye runs)."""
    outputs_depth: bool
    """It gives depth itself (monocular models), not disparity."""
    licence: Optional[str]
    """The licence of the model's weights, e.g. ``"MIT"``,
    ``"non-commercial"``."""
    licence_url: Optional[str]
    """Where the licence is written, or None."""
    default_for: Optional[str]
    """``"stereo"`` / ``"mono"``: the recommended model for a source with
    two eyes / one eye (``contracts/models/catalog.json``), or None. Data
    for programs and examples: the SDK itself has no default model."""
    default_variant: Optional[str]
    """With :attr:`default_for`: the recommended variant."""
    variants: "tuple[ModelVariantInfo, ...]"
    """The variants, in the catalog's order."""
    max_disparity_px: "Optional[float]" = None
    """The largest disparity, in input pixels, a stereo model can output at
    any input size; None when it has no such fixed ceiling or it is not
    known. Objects nearer than the matching distance come out wrong."""
    disparity_offset_verified: bool = False
    """A disparity offset (the depth stage's ``disparity_offset_px``) was
    measured to work with this model: the measurable range moves as expected
    and the pixels that stay in range keep their accuracy."""
    consistency_check: bool = False
    """The model has the left-right consistency check (its control
    ``consistency_check``)."""
    depth_output: str = "metric"
    """What the model's depth is (``contracts/models.json``): ``"metric"``,
    metres (every stereo model; Metric3D, given the canvas's focal length:
    :attr:`~depz_camera_sdk.PipelineInfo.depth_scale_kind` says whether a run
    gets them), or ``"relative_inverse"``, an affine function of the inverse
    depth (Depth Anything: right order, no metres until its two controls are
    set, :meth:`~depz_camera_sdk_depth.DepthStage.fit_depth_scale`). A program's
    own model declares it in ``DEPTH_OUTPUT``."""


@dataclass(frozen=True, slots=True)
class GpuInfo:
    """The first NVIDIA GPU as NVML reports it; a field is None when NVML does not tell it."""

    name: Optional[str]
    """The GPU's name, e.g. ``"NVIDIA GeForce RTX 4070"``."""
    driver: Optional[str]
    """The driver version, e.g. ``"580.95.05"``."""
    compute_capability: "Optional[tuple[int, int]]"
    """``(major, minor)``."""
    vram_mb: Optional[int]
    """The GPU's memory in MB (10^6 bytes)."""


@dataclass(frozen=True, slots=True)
class HostInfo:
    """Facts about this computer (:func:`host_info`), read at the time of the call."""

    gpu: Optional[GpuInfo]
    """The first NVIDIA GPU through NVML (the optional ``pynvml`` package), or None when NVML
    or a GPU is not there."""
    cuda_major: Optional[int]
    """The CUDA major version the installed ONNX Runtime was built for (12, 13), or None
    without a CUDA build of ONNX Runtime."""
    cuda_line: int
    """:attr:`cuda_major` when it is a supported line, else the default line (12): the line
    whose driver and GPU floors apply."""
    cuda_libs_missing: "Optional[tuple[str, ...]]"
    """The CUDA libraries of :attr:`cuda_major` (cuBLAS, cuDNN) this process cannot load -
    empty when all load or there is nothing to check; None when not checked
    (``host_info(check_cuda_libs=False)``, the default: the check loads the libraries)."""
    wsl: bool
    """Linux under WSL."""
    wsl_gpu: bool
    """WSL's GPU device (``/dev/dxg``) exists (meaningful under WSL only)."""
    jetson_model: Optional[str]
    """The NVIDIA Jetson board's name (``"NVIDIA Jetson"`` when only L4T says so), or None."""
    rockchip_soc: Optional[str]
    """The RKNN platform of this Rockchip processor (``"rk3588"``) when it is one the SDK
    supports (``contracts/models/devices.json``), else None."""
    rknn_runtime: Optional[str]
    """The file of the Rockchip NPU runtime library (``librknnrt.so``) that loads, or None."""
    rknn_runtime_version: Optional[str]
    """The NPU runtime's version as the library names itself (``"2.3.2"``), or None."""
    cpu_clusters: "tuple[tuple[int, ...], ...]" = ()
    """The CPU cores this process may run on, grouped by speed, fastest group first
    (an RK3588: ``((4, 5, 6, 7), (0, 1, 2, 3))`` - four Cortex-A76, four A55); one group
    on a CPU of equal cores or where the kernel does not tell (``cpu_capacity``, else the
    highest frequency). What the ``mnn`` engine's ``cpus`` option chooses among."""
