"""Which model may run on which engine: :func:`model_support` — facts
from ``contracts/models/compat.json``, no choice.

An NVIDIA GPU can run a model two ways: ONNX Runtime's CUDA provider
(``onnx-cuda`` — runs everything, in TF32: ONNX Runtime's default for
convolutions and matrix products, 1.6-1.9x faster than FP32 and within
0.15 px / 3.5 % of pixels > 1 px of it, the ``compat.json`` tolerance
entry ``*`` / ``onnx-cuda``) or TensorRT used directly
(``tensorrt-fp16`` / ``tensorrt-fp32`` — three to four times less GPU
time per frame). TensorRT is not safe to assume: one model cannot be read
by it, another loses accuracy in half precision. So every model family
has an explicit, measured entry in the contract, and :func:`model_support`
says for a family, variant, engine and size whether it may run (or the
refusal code and reason), the precision it computes in and whether the
contract has a decision at all (``verified``).

Half precision is the usual way a model goes wrong without anybody seeing
it, so the precision is data too: ``build_inference`` tells OpenVINO and
MNN to compute in :attr:`ModelSupport.precision` (FP32 on OpenVINO's CPU
plugin, whose ARM default FP16 is out of tolerance; FP32 for Metric3D and
C-Fast-FoundationStereo on the Intel GPU), and an engine that cannot
compute a model within tolerance at all, or not at a size, does not offer
it (Metric3D and C-FFS on the Intel NPU, C-FFS on TensorRT FP16 at 960 px
and wider, Rockchip files measured outside the tolerance on a board).
Half precision on TensorRT also depends on the GPU generation: a TensorRT
precision is verified only on the GPU archs it was measured on
(``compat.json`` ``verified_on``, compared with this host's GPU 0:
:func:`~depz_camera_sdk_inference.model_base.gpu_arch`); elsewhere the
family's verified precision is the entry's ``precision_elsewhere`` (FP32),
so the rule without an engine takes ``tensorrt-fp32`` there.

Which engine to use is the caller's choice. ``build_inference`` without
an engine takes the first engine of the contract's fixed order
(``engines.json`` ``order``) that is available and for which
:func:`model_support` is ok and verified: TensorRT before CUDA where it is
verified, as the data says. A program's own preference (the viewer's
NVIDIA card: "TensorRT where verified, else CUDA", its "TensorRT off"
setting) lives in the program.

The tables are data: ``contracts/models/compat.json``, read through
:mod:`depz_camera_sdk_inference.model_base`. Changing or adding a model:

1. run ``tools/tensorrt/verify_models.py`` on a machine with an NVIDIA
   GPU and TensorRT — it compares each entry with ``onnx-cuda``;
2. put the result in ``tools/tensorrt/results/`` and the entry in
   ``contracts/models/compat.json``, then ``scripts/export_contracts.py``.

``tests/test_model_policy.py`` fails while a catalog family has no entry.
"""

__all__: list = []          # internal: the API is the package's __all__


from typing import Optional

from depz_camera_sdk.errors import DepzError, ErrorCode

from .. import model_base as _mb
from ._records import ModelSupport, RegionLimits  # noqa: F401  (the records: _records.py)


# Inference family → the lowest TensorRT precision it is verified for on
# some GPU, or None when it must stay on ``onnx-cuda`` (compat.json, engine
# "tensorrt"); on this host's GPU: :func:`tensorrt_precision`.
TENSORRT_PRECISION: "dict[str, Optional[str]]" = {
    e["family"]: (e.get("precision") if e.get("status") == "offered" else None)
    for e in _mb._db.COMPAT["entries"]
    if e["engine"] == "tensorrt" and e["family"] != "*"}


_Refusal = "Optional[tuple[str, str]]"     # (code, reason) or None


def _variant_size(family: str, variant: "Optional[str]") -> "Optional[tuple[int, int]]":
    if variant is None:
        return None
    from ..registry import get_inference
    try:
        v = get_inference(family).get_variant(variant)
    except Exception:
        return None
    return tuple(v.input_size) if v.input_size else None


def _min_input_refusal(family: str, variant: "Optional[str]", engine_slug: str,
                       input_size: "Optional[tuple[int, int]]") -> _Refusal:
    """An input below the engine's minimum for the family (the size
    ``input_size``, else the variant's own), or None."""
    floor = _mb.min_input(family, engine_slug, variant)
    if floor is None:
        return None
    size = input_size if input_size is not None else _variant_size(family, variant)
    if size is None or (size[0] >= floor[0] and size[1] >= floor[1]):
        return None
    e = _mb.compat_entry(family, engine_slug, variant)
    return "below_min_input", (e or {}).get("reason") or (
        f"{size[1]}x{size[0]} is below the smallest input this engine computes "
        f"correctly for this model ({floor[1]}x{floor[0]})")


def _max_input_refusal(family: str, variant: "Optional[str]", engine_slug: str,
                       input_size: "Optional[tuple[int, int]]",
                       precision: "Optional[str]") -> _Refusal:
    """An input with a side at or above one of the entry's ``refused_from``
    sizes that applies to the precision the engine computes in, or None."""
    limits = _mb.refused_from(family, engine_slug, variant)
    if not limits:
        return None
    size = input_size if input_size is not None else _variant_size(family, variant)
    if size is None:
        return None
    for lim in limits:
        if lim["precision"] not in (None, precision):
            continue
        if size[0] >= lim["size"][0] or size[1] >= lim["size"][1]:
            return "input_too_large", lim["reason"] or (
                f"{size[1]}x{size[0]} is too large for this engine "
                f"({lim['size'][1]}x{lim['size'][0]} and up are not offered)")
    return None


def _rknn_refusal(family: str, variant: "Optional[str]",
                  input_size: "Optional[tuple[int, int]]") -> _Refusal:
    """The Rockchip NPU must not run this: a family not offered there, a
    size whose file runs layers on the board's CPU (``artifacts.json``
    ``cpu_ops``), a size DEPZ did not build for this board's processor, or
    one whose file was measured on such a board outside the tolerance
    (``artifacts.json`` ``accuracy_device``)."""
    why = _mb.refusal(family, "rknn-npu", variant)
    if why:
        return "not_offered", why
    size = input_size if input_size is not None else _variant_size(family, variant)
    if size is None:
        return None
    platform = _mb.rknn_platform()
    cpu = _mb.rknn_cpu_ops(family, platform, size)
    if cpu:
        return "cpu_layers", (
            f"{size[1]}x{size[0]} is not offered on the Rockchip NPU ({platform}): its file runs "
            f"{sum(cpu.values())} layer(s) on the board's CPU "
            f"({', '.join(f'{op} {n}' for op, n in cpu.items())}), not the NPU. Use another engine.")
    sizes = _mb.prebuilt_sizes(family, platform)
    if tuple(size) in sizes:
        return None
    measured = _mb.board_accuracy(family, platform, size)
    if measured is not None and not measured.get("within_tolerance", True):
        return "out_of_tolerance", (
            f"{size[1]}x{size[0]} is not offered on the Rockchip NPU ({platform}): measured on "
            f"a board ({measured['board']}, {measured['date']}) its result is "
            f"{measured['mean_px']} px on average from full precision, "
            f"{measured['gt1px_pct']} % of pixels off by more than 1 px - outside the "
            f"tolerance. Use another size.")
    if not sizes:
        return "no_files_for_device", (
            f"No model files are built for this Rockchip NPU ({platform or 'unknown processor'}).")
    return "size_not_built", (
        f"{size[1]}x{size[0]} is not built for the Rockchip NPU ({platform}).")


def _litert_refusal(family: str, variant: "Optional[str]", engine_slug: str,
                    input_size: "Optional[tuple[int, int]]") -> _Refusal:
    """LiteRT's GPU must not run this: a family not offered there, a family DEPZ built no
    file of, or a size it did not build (one ``.tflite`` file per size, ``artifacts.json``
    engine ``litert``) or measured on a board outside the tolerance."""
    why = _mb.refusal(family, engine_slug, variant)
    if why:
        return "not_offered", why
    if _mb.family_neural(family) is not False and not _mb.prebuilt_artifacts(family, "any", "litert"):
        return "no_files_for_device", (
            f"No model files of this model are built for {engine_slug}: it runs only the models "
            f"DEPZ built files for.")
    size = input_size if input_size is not None else _variant_size(family, variant)
    if size is None:
        return None
    if tuple(size) in _mb.prebuilt_sizes(family, "any", engine_slug):
        return None
    measured = _mb.board_accuracy(family, "any", size, "litert")
    if measured is not None and not measured.get("within_tolerance", True):
        return "out_of_tolerance", (
            f"{size[1]}x{size[0]} is not offered on {engine_slug}: measured on a board "
            f"({measured['board']}, {measured['date']}) its result is {measured['mean_px']} px on "
            f"average from full precision, {measured['gt1px_pct']} % of pixels off by more than "
            f"1 px - outside the tolerance. Use another size.")
    return "size_not_built", f"{size[1]}x{size[0]} is not built for {engine_slug}."


# Lower precision first: a model verified in a precision may run in that
# one or a higher one.
_PRECISION_ORDER = ("fp16", "fp32")


def _has_tensorrt_entry(family: str, variant: "Optional[str]") -> bool:
    return family in TENSORRT_PRECISION or f"{family}/{variant}" in TENSORRT_PRECISION


def _table_precision(family: str, variant: "Optional[str]") -> Optional[str]:
    """:data:`TENSORRT_PRECISION` of the variant, else of the family."""
    if variant is not None and f"{family}/{variant}" in TENSORRT_PRECISION:
        return TENSORRT_PRECISION[f"{family}/{variant}"]
    return TENSORRT_PRECISION.get(family)


def _below(asked: str, verified: "Optional[str]") -> bool:
    """``asked`` is a lower precision than ``verified``."""
    return (verified in _PRECISION_ORDER and asked in _PRECISION_ORDER
            and _PRECISION_ORDER.index(asked) < _PRECISION_ORDER.index(verified))


def _tensorrt_refusal(family: str, variant: "Optional[str]",
                      engine_slug: str) -> _Refusal:
    """TensorRT used directly must not run this model: a ``never`` entry
    (it cannot read the file), or a precision below the lowest one the
    model is verified for on any GPU (Metric3D: FP32 only). A precision
    verified on other GPU archs only is not refused, just not verified here
    (:func:`model_support`). A family without an entry (a user's own model)
    is not refused (it is not verified either)."""
    if not _has_tensorrt_entry(family, variant):
        return None
    verified = _table_precision(family, variant)
    if verified is None:
        return "not_offered", (_mb.refusal(family, engine_slug, variant)
                               or "Not verified on TensorRT.")
    asked = engine_slug.partition("-")[2].lower()
    if _below(asked, verified):
        return "precision_not_verified", (
            f"Verified on TensorRT in {verified.upper()} only: "
            f"{asked.upper()} computes this model less accurately.")
    return None


def _refusal(family: str, variant: "Optional[str]", engine_slug: str,
             input_size: "Optional[tuple[int, int]]" = None,
             precision: "Optional[str]" = None) -> _Refusal:
    """Why the engine must not run the model at the size (``precision``:
    what it computes in), or None."""
    kind = _mb.engine_kind(engine_slug)
    if kind == "rknn":
        return _rknn_refusal(family, variant, input_size)
    if kind == "litert":
        return _litert_refusal(family, variant, engine_slug, input_size)
    if kind == "tensorrt":
        return (_tensorrt_refusal(family, variant, engine_slug)
                or _max_input_refusal(family, variant, engine_slug, input_size,
                                      engine_slug.partition("-")[2].lower()))
    if (_mb.engine_files(engine_slug) == "artifacts" and _mb.family_neural(family) is not False
            and not _mb.has_engine_artifact(family, engine_slug)):
        # MNN runs only the files DEPZ built (artifacts.json); a classical
        # matcher runs on no engine and is not refused.
        return "no_prebuilt_file", (
            f"DEPZ built no file of this model for {engine_slug}: it runs only "
            f"the models DEPZ built files for.")
    why = _mb.refusal(family, engine_slug, variant)
    if why:
        return "not_offered", why
    return (_min_input_refusal(family, variant, engine_slug, input_size)
            or _max_input_refusal(family, variant, engine_slug, input_size, precision))


def _verified_per_family(engine_slug: str) -> bool:
    """A family is verified on the engine only with a compat.json entry: its
    kind needs one (``verified_per_family``: TensorRT, MNN), or nobody has
    measured the engine yet (``verified_per_family_engines``: CoreML,
    DirectML, MIGraphX)."""
    kind = _mb.engine_kind(engine_slug)
    if engine_slug.split(".", 1)[0] in _mb._db.ENGINES.get("verified_per_family_engines", ()):
        return True
    return any(e["kind"] == kind and e.get("verified_per_family")
               for e in _mb._db.ENGINES["engines"])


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
    size = None if input_size is None else (int(input_size[0]), int(input_size[1]))
    if engine:
        # One spelling for every lookup (engines.json slug_about): a slug
        # in another case must not miss the compat entries and the precision.
        canonical = _mb.canonical_engine_slug(engine)
        if canonical is None or not _mb.engine_known(canonical):
            return ModelSupport(family=family, variant=variant, engine=canonical or engine,
                                input_size=size, ok=False, code="unknown_engine",
                                reason=f"{engine!r} is not an engine of this SDK "
                                       f"(describe_engines() lists them)"
                                       + (" - renamed to 'mnn' in 0.3.0" if engine == "mnn-cpu" else ""),
                                precision=None, verified=False)
        engine = canonical
    kind = _mb.engine_kind(engine)
    if kind == "tensorrt":
        precision = tensorrt_precision(family, variant)
    else:
        e = _mb.compat_entry(family, engine, variant) if engine else None
        precision = (e or {}).get("precision") if (e or {}).get("status") == "offered" else None
        if precision and kind == "mnn":       # per device (compat.json precision_by_device)
            from ..factory import _mnn_precision
            precision = _mnn_precision(family, variant, input_size=size)
    refused = _refusal(family, variant, engine, size, precision) if (family and engine) else None
    warning = (_mb.window_warning(family, str(window[0]), float(window[1]))
               if window is not None and family else None)
    verified = True
    if engine and _verified_per_family(engine):
        e = _mb.compat_entry(family, engine, variant)
        # an entry that limits without verifying ('verified': false) leaves the family unverified
        verified = e is not None and e.get("verified", True) is not False
    if kind == "tensorrt" and refused is None and _below(engine.partition("-")[2].lower(), precision):
        # a precision verified on other GPU archs only (compat.json verified_on)
        verified = False
    code, reason = refused if refused else (None, None)
    full = _variant_size(family, variant)
    region_kind, region_sizes = (_region_input_sizes(family, variant, engine, full, precision)
                                 if (family and engine and full) else ("any", ()))
    return ModelSupport(family=family, variant=variant, engine=engine, input_size=size,
                        ok=refused is None, code=code, reason=reason,
                        precision=precision, verified=verified,
                        region_kind=region_kind, region_sizes=region_sizes,
                        min_input=_mb.min_input(family, engine, variant) if (family and engine) else None,
                        warning=warning)


def _region_sizes(sizes, full_size: "tuple[int, int]") -> "tuple[tuple[int, int], ...]":
    """The sizes of ``sizes`` a region of a whole frame of ``full_size``
    ``(H, W)`` can use: smaller on at least one side and larger on none,
    smallest first."""
    fh, fw = full_size
    return tuple(sorted(((int(h), int(w)) for h, w in sizes
                         if h <= fh and w <= fw and (h, w) != (fh, fw)),
                        key=lambda s: (s[0] * s[1], s[1])))


def _region_input_sizes(family: str, variant: "Optional[str]", engine: "Optional[str]",
                        full: "tuple[int, int]", precision: "Optional[str]" = None,
                        ) -> "tuple[str, tuple[tuple[int, int], ...]]":
    """``(kind, sizes)`` of a region of a whole frame of ``full`` ``(H, W)``
    on ``engine``: ``("any", ())``, or ``("listed", sizes)`` - the engine's
    listed sizes (the Rockchip NPU's files, a family's fixed sizes) or, on an
    engine that builds per size, its ladder (``engines.json``
    ``region_ladder``) without the sizes it must not run the model at -
    below the whole frame (:func:`_region_sizes`). The one rule of
    :attr:`ModelSupport.region_sizes` and ``plan_region``."""
    from ..factory import input_size_support
    from ..registry import get_inference
    try:
        get_inference(family)
    except Exception:
        return "any", ()                 # a model the registry does not know
    kind, sizes = input_size_support(family, engine)
    if kind == "any":
        ladder = _mb.region_ladder(engine)
        if not ladder:
            return "any", ()
        kind = "listed"
        sizes = tuple(s for s in ladder
                      if _refusal(family, variant, engine, s, precision) is None)
    return kind, _region_sizes(sizes, (int(full[0]), int(full[1])))


def host_platform() -> str:
    """This host's platform as ``engines.json`` names the packs' files
    (``linux-x86_64``, ``linux-aarch64``, ``windows-amd64``, ``macos-arm64``,
    ...; the native SDK's ``host_platform``)."""
    import platform
    import sys
    machine = platform.machine().lower()
    arch = {"amd64": "x86_64", "x64": "x86_64", "arm64": "aarch64"}.get(machine, machine)
    if sys.platform == "win32":
        return {"x86_64": "windows-amd64", "aarch64": "windows-arm64"}.get(arch, "unknown")
    if sys.platform == "darwin":
        return {"x86_64": "macos-x86_64", "aarch64": "macos-arm64"}.get(arch, "unknown")
    if sys.platform == "android":
        return {"x86_64": "android-x86_64", "aarch64": "android-arm64", "armv7l": "android-armv7"}.get(arch, "unknown")
    if sys.platform.startswith("linux") and arch in ("x86_64", "aarch64", "armv7l"):
        return f"linux-{arch}"
    return "unknown"


def install_route(family: str, variant: "Optional[str]",
                  input_size: "Optional[tuple[int, int]]", platform: str) -> Optional[str]:
    """The engine pack to install when no engine is: the cheapest one
    (``engines.json`` packs: the bytes its components download on
    ``platform``; then the first by name) that exists for ``platform`` and has
    an engine, not ``explicit_only``, for which :func:`model_support` is ok and
    verified (on this host's board, as :func:`model_support` reads it). None:
    no pack serves the model here. Each language names its own way to
    install it (the reference: the pack's pip extra; the native SDK:
    ``depz engines install <pack>``); the pack is the same."""
    explicit_only = frozenset(_mb._db.ENGINES.get("explicit_only", ()))
    best = None
    for name, route in _mb._db.ENGINES.get("install_routes", {}).items():
        size = route["size"].get(platform)
        if size is None or (best is not None and (size, name) >= best):
            continue
        for engine in route["engines"]:
            if engine in explicit_only:
                continue
            s = model_support(family, variant, engine, input_size)
            if s.ok and s.verified:
                best = (size, name)
                break
    return None if best is None else best[1]


# The published package a Python user installs an engine pack with (the same text as the
# client's): every pack is a declared extra of packages/depz-camera-sdk/pyproject.toml
# (test_build_inference_engines checks it). The reference itself is never published.
PIP_PACKAGE = "depz-camera-sdk"


def install_command(pack: str) -> str:
    """The reference's way to install an engine pack: ``install_engines([pack])`` when the
    reference loads the pack's runtime from the engines folder (``engines.json``
    ``python_runtimes``: a ``library``, RKNN2), its pip extra and then ``install_engines``
    for LiteRT (the Python package, and DEPZ's GPU accelerator from the folder), else its
    pip extra (a Python package)."""
    from .._engine_packs import PACKS
    route = _mb._db.ENGINES["install_routes"].get(pack) or {"extra": PACKS[pack]["extra"]}
    plugin = PACKS.get(pack, {}).get("plugin")
    if "library" in _mb._db.ENGINES.get("python_runtimes", {}).get(plugin, {}):
        return f"install_engines([{pack!r}])"
    if plugin == "litert":                      # the pip package, and the GPU accelerator from the folder
        return f"pip install '{PIP_PACKAGE}[{route['extra']}]', then install_engines([{pack!r}])"
    return f"pip install '{PIP_PACKAGE}[{route['extra']}]'"


def engine_install_hint(engine_slug: str, platform: "Optional[str]" = None) -> "Optional[str]":
    """How to install the runtime of one engine (an engine's "not installed" error,
    ``details["install"]``): the :func:`install_command` of the cheapest pack (``engines.json``
    install routes: the bytes its components download on ``platform``, then the name) that
    exists for ``platform`` (default: :func:`host_platform`) and has the engine
    (``openvino-GPU.1`` is ``openvino-GPU``; case ignored). None: no pack has it there. The
    native SDK names the same pack its own way (``depz engines install <pack>``)."""
    platform = platform or host_platform()
    base = engine_slug.split(".", 1)[0].lower()
    best = None
    for name, route in _mb._db.ENGINES.get("install_routes", {}).items():
        size = route["size"].get(platform)
        if size is None or base not in (e.lower() for e in route["engines"]):
            continue
        if best is None or (size, name) < best:
            best = (size, name)
    if best is None:
        # A reference_only pack (engines.json packs_about: LiteRT) has no install route.
        from .._engine_packs import PACKS
        own = sorted(n for n, p in PACKS.items() if p.get("reference_only")
                     and base in (e.lower() for e in p["engines"]))
        return install_command(own[0]) if own else None
    return install_command(best[1])


def default_model(engine_slug: "Optional[str]" = None, *,
                  mono: bool = False) -> "Optional[tuple[str, str]]":
    """The model ``(family, variant)`` to run on ``engine_slug`` when
    nobody chooses one, or None when the engine has no default of its own
    (the caller's applies: the catalog's recommended model,
    :attr:`ModelInfo.default_for <depz_camera_sdk_inference.ModelInfo.default_for>`,
    the viewer's preset order). On the Rockchip NPU it is the board's
    ``default`` of ``contracts/models/prebuilt_sizes.json``: a whole frame
    at the PC size - Lite Any Stereo M on the strong NPUs (RK3588 / RK3576),
    S on the weak ones - never a strip or a region; None when that file runs
    layers on the board's CPU (``artifacts.json`` ``cpu_ops``: not offered,
    RK3568 / RK3566). On a CPU board of
    ``devices.json`` ``boards`` (Raspberry Pi 4) it is the board's
    ``default`` on the engines it names: a whole frame at the size the
    board runs at a usable frame rate.

    Pure data, a recommendation for a program to show or offer: the SDK
    never applies it. A pipeline, :func:`~depz_camera_sdk_inference.build_inference`
    and :class:`~depz_camera_sdk_depth.DepthStage` always take the model
    the program names (there is no default model); a program (the viewer)
    decides whether to use this one.

    ``mono=True``: the model for a depth source of one eye (a mono camera,
    or a monocular model on one eye of a stereo camera) - the catalog's
    ``default_for`` ``"mono"`` family and its ``default_variant``
    (``contracts/models/catalog.json``: Metric3D), whatever the engine: the
    engines' and boards' own defaults are stereo models. None when the
    catalog names none."""
    if mono:
        return _mb.catalog_default("mono")
    if _mb.engine_kind(engine_slug) == "rknn":
        platform = _mb.rknn_platform()
        d = _mb.device_default(platform)
        size = None if d is None else _variant_size(d[0], d[1])
        # a default whose file runs layers on the board's CPU is not offered: no default here
        return None if size is not None and _mb.rknn_cpu_ops(d[0], platform, size) else d
    return _mb.board_default(engine_slug)


def tensorrt_precision(inference_slug: str,
                       variant_slug: "Optional[str]" = None) -> Optional[str]:
    """The precision ``inference_slug`` is verified for on TensorRT on
    this host's GPU (``"fp16"`` / ``"fp32"``), or None: not verified, stay
    on CUDA. A precision ``compat.json`` verified on other GPU archs only
    (``verified_on``: C-Fast-FoundationStereo and LightStereo in FP16 on
    an RTX 5070 Ti, sm_120) gives way to the entry's
    ``precision_elsewhere`` (FP32) on any other GPU or none. Families
    missing from the table (a user's own model) are None."""
    verified = _table_precision(inference_slug, variant_slug)
    if verified is None:
        return None
    e = _mb.compat_entry(inference_slug, "tensorrt", variant_slug)
    if e is None or e.get("precision") != verified:
        return verified
    return _mb.precision_on_gpu(e)
