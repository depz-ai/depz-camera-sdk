"""Factory + enumeration of the inference engines: facts, no choice.

Engines are identified by a **slug string** like `"openvino-CPU"` or
`"onnx-cuda"` — `f"{kind}-{device or ep}"`, or the bare kind of a kind
with one engine. Five kinds exist:
`openvino-*`, `onnx-*`, `tensorrt-*` (NVIDIA TensorRT used directly; the
tail is the precision, `fp16` / `fp32`), `rknn-npu` (Rockchip NPU) and
`mnn` (MNN, ARM boards without an accelerator; its device is the engine
option `device`, today only `cpu`). There's no descriptor
class; the slug is the identity.

Public API:
    describe_engines()       → list[EngineInfo] — every engine the SDK
                               knows, in the contract's fixed order, with
                               whether this host can run it and why not
    list_engines(scope=...)  → list[str] — the slugs ("available" /
                               "detected" / "full" / "hidden"), in the
                               same order
    make_engine(slug, model) → construct + return InferenceEngine
    parse_engine_slug(slug)  → (kind, device_or_ep)
    priority_rank(slug)      → int — the slug's place in the fixed order

The order is ``contracts/models/engines.json`` ``order``. Which engine a
program prefers on a host (the viewer: CUDA first, TensorRT per model) is
the program's: the SDK only lists, and ``build_inference`` without an
engine takes the first of the order that may run the model.
"""

__all__: list = []          # internal: the API is the package's __all__


import logging
import re
import threading
import platform
from typing import Optional

from .. import _model_base as _db   # the contracts' data (plain data, imports only json)
from .base import InferenceEngine, keep_signal_stack
from ._records import EngineInfo  # noqa: F401  (the records: _records.py)
from depz_camera_sdk.errors import DepzError, ErrorCode


_LOGGER = logging.getLogger("depz_camera_sdk_inference.engines.registry")


# ── The fixed order ─────────────────────────────────────────────────
#
# The order is data: ``contracts/models/engines.json`` ``order`` (and
# ``order_arm``: on ARM ONNX Runtime comes before OpenVINO on the CPU,
# whose ARM plugin is feature-limited). It is what :func:`list_engines`
# and :func:`describe_engines` sort by and what ``build_inference`` without an
# engine walks; preferences of a program on top of it (the viewer's "CUDA
# first, TensorRT per model") are the program's own.
_IS_ARM = platform.machine().lower() in (
    "aarch64", "arm64", "armv7l", "armv8l", "arm")


def _order() -> "list[str]":
    """The engines in the contract's fixed order (``contracts/models/
    engines.json`` ``order``; ``order_arm`` on an ARM host)."""
    from .. import model_base as _mb
    return list(_mb._db.ENGINES["order_arm" if _IS_ARM else "order"])


def _explicit_only() -> "frozenset[str]":
    """Engines the default rule never picks (``engines.json``
    ``explicit_only``): they run only when asked for by name."""
    from .. import model_base as _mb
    return frozenset(_mb._db.ENGINES.get("explicit_only", ()))


# ── Hidden engines ─────────────────────────────────────────────────────
#
# The engines kept out of sight are the contract's ``hidden`` (engines.json, next to
# ``explicit_only``, which it contains): never surfaced through enumeration
# (``list_engines("available")`` and every dropdown built on it), still built by
# ``make_engine()`` when asked for by name (it validates against the backend's raw
# capability list). Why each one: engines.json ``hidden_about``.


def _hidden() -> "frozenset[str]":
    """Engines never offered (``engines.json`` ``hidden``)."""
    from .. import model_base as _mb
    return frozenset(_mb._db.ENGINES.get("hidden", ()))


# ── Engine classes ─────────────────────────────────────────────────────
#
# Coarse hardware classes: model metadata declares requirements as a class
# ("this variant needs at least igpu", "recommended on nvidia"), not as
# engine slugs, so hosts and models can be matched without either knowing
# the other's specifics. The classes and each engine's class are data:
# ``contracts/models/engines.json`` ``engine_classes`` (frozen ids, an
# explicit rank) and ``engine_class``; EngineInfo.engine_class carries it.
# The classes' ranking is the viewer's display policy (its model_selector),
# not the SDK's: only the class of a slug is here, internal.
_ENGINE_CLASS: dict[str, str] = dict(_db.ENGINES["engine_class"])


def classify_engine(slug: str) -> str:
    """Coarse hardware class (``engines.json`` ``engine_class``) of an engine
    slug, for EngineInfo.engine_class. OpenVINO multi-device suffixes
    (``GPU.0``) strip before lookup; unknown slugs default to ``"cpu"`` —
    the conservative floor for capability matching."""
    base = slug.split(".", 1)[0]
    return _ENGINE_CLASS.get(base, "cpu")


# A bare slug (no device_or_ep): ASCII letters, digits and underscores.
_BARE_KIND = re.compile(r"[A-Za-z0-9_]+")


def parse_engine_slug(slug: str) -> tuple[str, str]:
    """Split an engine slug into (kind, device_or_ep). A slug is
    ``<kind>-<device_or_ep>`` (both parts not empty) or a bare ``<kind>``
    (ASCII letters, digits and ``_``; its device_or_ep is ``""``: ``mnn``).
    The kind is lowercased — user input is accepted in any case; the tail is
    returned verbatim and normalized later by :func:`make_engine`
    per-kind. Raises ``DepzError`` ``invalid_argument`` if the slug has
    neither shape, or is not ASCII (every engine slug is: one lowercasing
    everywhere, the native library's too). Whether the slug names an engine
    of the SDK is not this function's question: a well-formed unknown slug
    (``bogus``) is ``unknown_engine`` where an engine is looked up.

    >>> parse_engine_slug("openvino-CPU")
    ('openvino', 'CPU')
    >>> parse_engine_slug("onnx-cuda")
    ('onnx', 'cuda')
    >>> parse_engine_slug("OPENVINO-CPU")
    ('openvino', 'CPU')
    >>> parse_engine_slug("MNN")
    ('mnn', '')
    >>> parse_engine_slug("onnx-")
    Traceback (most recent call last):
        ...
    depz_camera_sdk.DepzError: engine slug must look like '<kind>' or '<kind>-<device_or_ep>', got 'onnx-'
    """
    kind, dash, tail = slug.partition("-") if isinstance(slug, str) else ("", "", "")
    if not kind or (dash and not tail) or (not dash and not _BARE_KIND.fullmatch(kind)):
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"engine slug must look like '<kind>' or '<kind>-<device_or_ep>', "
                        f"got {slug!r}", {"engine": str(slug)})
    if not slug.isascii():
        raise DepzError(ErrorCode.INVALID_ARGUMENT, f"engine slug must be ASCII, got {slug!r}",
                        {"engine": slug})
    return kind.lower(), tail


def _priority_rank(slug: str) -> int:
    """Sort key of the fixed order (lower = earlier): the slug's place in
    ``engines.json`` ``order`` (``order_arm`` on ARM). OpenVINO's
    ``GPU.0`` / ``GPU.1`` take their base's (``GPU``) place; a slug the
    order does not name sorts last rather than raising."""
    kind, tail = parse_engine_slug(slug)
    base = (kind, tail.split(".")[0].lower())
    order = _order()
    for i, s in enumerate(order):
        k, _, rest = s.partition("-")
        if (k, rest.lower()) == base:
            return i
    return len(order)


def priority_rank(slug: str) -> int:
    """A slug's place in the contract's fixed order
    (``contracts/models/engines.json`` ``order`` / ``order_arm``): a sort
    key, lower = earlier; only relative order matters."""
    return _priority_rank(slug)


# Process-scoped cache for the OpenVINO probe. The engine list is asked
# for repeatedly; without caching each call would construct ov.Core(),
# query FULL_DEVICE_NAME for every device and re-log the "hiding GPU.X"
# line.
_OV_DEVICE_CACHE: Optional[list[tuple[str, str]]] = None

# Last engine list logged as a "runtimes" milestone — dedupes the STEP
# line across the many list_engines() calls per session.
_LAST_LOGGED_ENGINES: Optional[list[str]] = None


@keep_signal_stack()
def _ov_device_list() -> list[tuple[str, str]]:
    """``(dev_name, full_device_name)`` for the OpenVINO devices the SDK
    exposes. Probed once per process — hardware does not change while
    it runs.

    Non-Intel GPUs are filtered out. OpenVINO's GPU plugin enumerates
    **every OpenCL device** on the host — including NVIDIA cards when
    NVIDIA's OpenCL driver is installed (the default on any Windows box
    with a working CUDA setup) — but it can only compile kernels for
    **Intel** hardware, so a non-Intel ``GPU.N`` silently falls back to
    CPU at ``core.compile_model`` time. Surfacing those slugs is worse
    than not having them: the user clicks "NVIDIA" and inference runs
    on CPU with no error. Real NVIDIA acceleration lives under
    ``onnx-cuda`` / ``onnx-tensorrt`` (``onnxruntime-gpu``), AMD under
    ``onnx-migraphx`` (Linux) / ``onnx-dml`` (Windows); Intel iGPU/dGPU/NPU stay under OpenVINO."""
    global _OV_DEVICE_CACHE
    if _OV_DEVICE_CACHE is not None:
        return _OV_DEVICE_CACHE
    out: list[tuple[str, str]] = []
    try:
        import openvino as ov
    except Exception:
        # No OpenVINO in this env — a NORMAL state now that openvino is
        # an optional extra (ARM, macOS, and "pure" installs never have
        # it). DEBUG keeps it diagnosable without opening every session
        # log with a traceback.
        _LOGGER.debug("openvino not importable — no OpenVINO engines")
        _OV_DEVICE_CACHE = out
        return out
    try:
        core = ov.Core()
        devices = list(core.available_devices)
    except Exception:
        _LOGGER.warning("OpenVINO cannot list its devices — no OpenVINO engines", exc_info=True)
        _OV_DEVICE_CACHE = out
        return out
    for dev in devices:
        base = dev.split(".")[0].upper()
        try:
            full = str(core.get_property(dev, "FULL_DEVICE_NAME"))
        except Exception:
            _LOGGER.debug("FULL_DEVICE_NAME query failed for %s",
                          dev, exc_info=True)
            full = dev
        if base == "GPU" and "intel" not in full.lower():
            _LOGGER.info(
                "Hiding OpenVINO device %r (%s): OV's GPU plugin "
                "only compiles for Intel hardware; selecting it "
                "would silently fall back to CPU. Use onnx-cuda "
                "/ onnx-tensorrt for real NVIDIA acceleration "
                "(requires onnxruntime-gpu).",
                dev, full)
            continue
        out.append((dev, full))
    _OV_DEVICE_CACHE = out
    return out


def _is_hidden(slug: str) -> bool:
    """Whether `slug` is policy-hidden (the contract's ``hidden``).
    OpenVINO multi-device suffixes (``GPU.0``) match on their base name,
    consistent with :func:`_priority_rank`."""
    kind, tail = parse_engine_slug(slug)
    base = tail.split('.')[0]
    return (f"{kind}-{base}" if base else kind) in _hidden()


_PROBED: "Optional[tuple[str, ...]]" = None
_PROBE_LOCK = threading.Lock()


def _probe_engines() -> list[str]:
    """Every loadable backend × device/EP on this host, unfiltered and
    unsorted: probed once, then the same answer (the runtimes are imported
    and the devices enumerated the first time). :func:`install_engines`
    forgets it (``packs._reprobe``): a runtime the reference loads from the
    engines folder (RKNN2) serves without a restart; a new Python package
    (a pip extra) or driver still takes a new process. Non-Intel OV GPUs are
    already excluded at the probe level — see :func:`_ov_device_list` for
    why they can never work; that's capability, not policy, so no scope
    returns them."""
    global _PROBED
    with _PROBE_LOCK:
        if _PROBED is None:
            _PROBED = tuple(_probe_engines_now())
        return list(_PROBED)


def _probe_engines_now() -> list[str]:
    out: list[str] = []

    for dev, _full in _ov_device_list():
        out.append(f"openvino-{dev}")

    # ONNX Runtime EPs (an NVIDIA one only where the driver and the CUDA line's libraries are:
    # onnxruntime-gpu offers its providers on a host without them, F-win-17)
    try:
        from .onnx_engine import list_available_eps
        for ep in list_available_eps():
            slug = f"onnx-{ep}"
            # engine_runtime_min: not on this runtime; NVIDIA's: no driver / libraries here
            if _below_runtime_min(slug) is None and _nvidia_refusal(slug) is None \
                    and _hardware_refusal(slug) is None:
                out.append(slug)
        # A provider that is a plugin library (onnxruntime-qnn): its library registered and its
        # device of the contract's type there (the Snapdragon's GPU), on a runtime new enough.
        from .onnx_engine import plugin_eps, plugin_refusal
        for ep in plugin_eps():
            slug = f"onnx-{ep}"
            if _platform_unoffered_reason(slug) is None and _below_runtime_min(slug) is None \
                    and plugin_refusal(ep) is None:
                out.append(slug)
    except Exception:
        # onnxruntime absent or broken — the onnx-* family vanishes from
        # the engine dropdown; say why.
        _LOGGER.warning("ONNX Runtime EP probe failed — no onnx-* engines",
                        exc_info=True)

    # TensorRT used directly (NVIDIA Jetson, or a desktop with the
    # tensorrt package). Empty when the package, the CUDA runtime or the
    # GPU is missing.
    try:
        from .tensorrt_engine import list_available_precisions
        for precision in list_available_precisions():
            out.append(f"tensorrt-{precision}")
    except Exception:
        _LOGGER.debug("TensorRT probe failed — no tensorrt-* engines",
                      exc_info=True)

    # Rockchip NPU (RKNN2 runtime). Empty off Rockchip boards.
    try:
        from .rknn_engine import rknn_available
        if rknn_available():
            out.append("rknn-npu")
    except Exception:
        _LOGGER.debug("RKNN probe failed — no rknn-* engine", exc_info=True)

    # LiteRT on a GPU through OpenCL (the 'litert' extra + pack; RK3588's Mali). Found from
    # files: nothing is loaded until an engine is made.
    try:
        from .litert_engine import litert_available
        if litert_available():
            out.append("litert-gpu")
    except Exception:
        _LOGGER.debug("LiteRT probe failed — no litert engine", exc_info=True)

    # MNN on the CPU (the 'mnn' extra; ARM boards without an accelerator).
    try:
        from .mnn_engine import mnn_available
        if mnn_available():
            out.append("mnn")
    except Exception:
        _LOGGER.debug("MNN probe failed — no mnn engine", exc_info=True)
    return out


_SCOPES = ("available", "detected", "full", "hidden")


def list_engines(scope: str = "available") -> list[str]:
    """Engine slugs for the requested `scope`, in the contract's fixed
    order (``contracts/models/engines.json`` ``order``).

    scope="available" (default)
        Loadable on this host right now, minus policy-hidden engines —
        what UIs should offer.
    scope="detected"
        Loadable on this host *including* hidden engines — for
        diagnostics ("what did the probe actually see?").
    scope="full"
        Every (kind, device/EP) combination the SDK supports, straight
        from the contract's order — static, no host probing. Includes
        hidden entries; a slug's absence here means the SDK has no code
        path for it at all.
    scope="hidden"
        The policy-hidden slugs (the contract's ``hidden``) — what
        separates "detected" from "available".
    """
    if scope not in _SCOPES:
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
            f"unknown engine-list scope {scope!r}; expected one of {_SCOPES}")
    if scope == "full":
        return _order()
    if scope == "hidden":
        return sorted(_hidden(), key=_priority_rank)

    out = _probe_engines()
    if scope == "available":
        out = [s for s in out if not _is_hidden(s)]
    out.sort(key=_priority_rank)
    if scope == "available":
        # Milestone once per distinct result — the available list is hit
        # repeatedly (every state build), and the engine set only changes
        # on driver/install events.
        global _LAST_LOGGED_ENGINES
        if out != _LAST_LOGGED_ENGINES:
            _LAST_LOGGED_ENGINES = list(out)
            from depz_camera_sdk.logging_setup import log_step
            log_step(_LOGGER, "runtimes", engines=out)
    return out


_RUNTIME_NAME = {"onnx": "ONNX Runtime", "mnn": "MNN", "openvino": "OpenVINO",
                 "tensorrt": "TensorRT", "litert": "LiteRT"}


_NVIDIA_ONNX = ("onnx-cuda", "onnx-tensorrt")


def _nvidia_refusal(slug: str) -> "Optional[str]":
    """Why an ONNX Runtime engine on NVIDIA's CUDA cannot run here though the provider is in
    the build: no NVIDIA driver, or (onnx-cuda) the CUDA line's runtime libraries missing (a
    lean cudaNN install without the system's cuBLAS / cuDNN), or a driver older than the
    line. Found from files: listing loads no NVIDIA library (cuda_libs.installed_cuda_refusal;
    the native loader's describe, its words). The engine, when it is made, asks the driver
    (cuda_libs.cuda_refusal). None otherwise."""
    if slug not in _NVIDIA_ONNX:
        return None
    from ..cuda_libs import installed_cuda_refusal
    return installed_cuda_refusal(check_libs=slug == "onnx-cuda")


def _hardware_refusal(slug: str) -> "Optional[str]":
    """Why this computer lacks the hardware an ONNX Runtime engine's row names in ``requires``
    (``engines.json`` ``provider_options``) and the provider would do without in silence, or
    None: ``onnx-coreml-npu`` without a Neural Engine is Core ML on the CPU."""
    need = (_db.ENGINES["provider_options"].get(slug) or {}).get("requires")
    if need is None:
        return None
    from .placement import apple_neural_engine_refusal
    return apple_neural_engine_refusal()


def _cuda_not_offered_here() -> "Optional[str]":
    """Why no ONNX Runtime engine on NVIDIA's CUDA exists on this platform: no engine pack
    serves onnx-cuda here (``engines.json`` install routes: linux-x86_64, windows-amd64). The
    native loader's words for a CUDA pack without a file for the platform. None where the packs
    exist. A platform with an ``engine_platform_unoffered`` row of the engine says that row's
    reason first (:func:`_unavailable_reason`); both are the build lacking the engine, no
    refusal of this host (:func:`build_lacks_engine`)."""
    from .. import model_base as _mb
    from .model_policy import host_platform
    plat = host_platform()
    if any("onnx-cuda" in r["engines"] and plat in r["size"]
           for r in _mb._db.ENGINES.get("install_routes", {}).values()):
        return None
    return f"CUDA engines are not offered on {plat}"


def build_lacks_engine(slug: str, reason: str) -> bool:
    """Whether ``reason`` (an installed engine's unavailable reason) says the runtime's build
    for this platform lacks the engine rather than that this host refuses it: the contract's
    ``engine_platform_unoffered`` reason, CUDA engines not offered on this platform, or the
    runtime not offering it. The default pick lists only the others as engines this host
    refuses (factory; the native loader describes the first two not installed)."""
    if reason == _platform_unoffered_reason(slug):
        return True
    if slug.split(".", 1)[0].lower() in _NVIDIA_ONNX and reason == _cuda_not_offered_here():
        return True
    return "is installed but does not offer" in reason


def _below_runtime_min(slug: str) -> "Optional[str]":
    """Why `slug` cannot run on the installed runtime (``engines.json`` ``engine_runtime_min``:
    an engine that needs a newer one than its kind's minimum), or None. An unknown version is
    not refused here."""
    need = _db.ENGINES["engine_runtime_min"].get(slug.split(".", 1)[0])
    if need is None:
        return None
    _, version, _ = _runtime_facts_full(need["kind"])
    if version is None or _version_tuple(version) >= _version_tuple(need["version"]):
        return None
    return f"{_RUNTIME_NAME.get(need['kind'], need['kind'])} {version} {need['reason']}"


def _offered_by_ort(slug: str) -> bool:
    """Whether this host's ONNX Runtime has the provider of an onnx engine (False when it cannot
    be asked: the probe says why)."""
    try:
        from .onnx_engine import list_available_eps, plugin_eps
        ep = slug.split("-", 1)[1]
        return ep in list_available_eps() or ep in plugin_eps()
    except Exception:
        return False


def _platform_unoffered_reason(slug: str, platform_name: "Optional[str]" = None) -> Optional[str]:
    """``engines.json`` ``engine_platform_unoffered``: the reason an engine is not offered on this
    host's platform (``platform_name``, else :func:`~.model_policy.host_platform`), or ``None``
    (``onnx-cuda`` on ``linux-aarch64``: the CUDA extras and packs are for x86-64 only; OpenVINO
    on Android). Only for an engine that is not available anyway: a working one is never refused
    by it, and such an engine is hidden (:func:`describe_engines`). The rows name engines in
    their canonical spelling (``openvino-GPU``); a slug matches in any case."""
    base = slug.split(".", 1)[0].lower()
    row = next((r for name, r in _db.ENGINES.get("engine_platform_unoffered", {}).items()
                if name.lower() == base), None)
    if row is None:
        return None
    if platform_name is None:
        from .model_policy import host_platform
        platform_name = host_platform()
    return row["reason"] if platform_name in row["platforms"] else None


def _refuse_if_unoffered(slug: str) -> None:
    """``DepzError`` ``unavailable`` with the contract's reason (:func:`_platform_unoffered_reason`,
    details ``engine_platform_unoffered``) when the engine is not offered on this platform and not
    detected here; one that runs passes (make_engine, build_inference with the engine named: the
    native SDK's loader refuses it so before anything is loaded)."""
    why = _platform_unoffered_reason(slug)
    if why is None or slug.lower() in {s.lower() for s in list_engines("detected")}:
        return
    raise DepzError(ErrorCode.UNAVAILABLE, why,
                    {"engine": slug, "reason": why, "engine_platform_unoffered": True})


def _unavailable_reason(kind: str, slug: str, installed: bool, ort=None) -> str:
    """``ort``: :func:`ort_distributions`' answer when the caller has it (once per call of
    :func:`describe_engines`), else asked here. An engine not offered on this platform
    (:func:`_platform_unoffered_reason`) says that instead of what its runtime lacks."""
    unoffered = _platform_unoffered_reason(slug)
    if unoffered is not None:
        return unoffered
    if kind == "rknn":
        from .rknn_engine import damaged_reason, damaged_runtime
        damaged = damaged_runtime()
        if damaged:
            return damaged_reason(damaged)
        return ("no Rockchip NPU runtime (librknnrt.so) on this host, or not a "
                "supported Rockchip board")
    if kind == "litert":
        from .litert_engine import unavailable_reason
        return unavailable_reason()
    name = _RUNTIME_NAME.get(kind, kind)
    if not installed:
        return f"{name} is not installed"
    if kind == "tensorrt" and installed:
        from ..cuda_libs import installed_tensorrt_refusal
        from .tensorrt_engine import _trt_cuda_line
        if why := installed_tensorrt_refusal(_trt_cuda_line()):
            return why  # the native loader's words, from files: no driver, or one older than the line
    if kind == "onnx":
        offered = _offered_by_ort(slug)
        if offered and (below := _below_runtime_min(slug)):
            return below    # offered, but this runtime is too old for it (engine_runtime_min)
        from .onnx_engine import plugin_eps, plugin_refusal
        if slug.split("-", 1)[1] in plugin_eps() and (why := plugin_refusal(slug.split("-", 1)[1])):
            return why      # a plugin provider: its package, its registration or its device
        if offered and (why := _hardware_refusal(slug)):
            return why
        if slug in _NVIDIA_ONNX:
            if offered and (why := _nvidia_refusal(slug)):
                return why
            if not offered and (why := _cuda_not_offered_here()):
                return why
    reason = f"{name} is installed but does not offer {slug} on this host"
    if kind == "onnx":
        owner, replaced = ort if ort is not None else ort_distributions()
        if owner and replaced:
            reason += f" (installed by {owner} over {', '.join(replaced)})"
    return reason


def _canonical_distribution(name: str) -> str:
    """A distribution's name as PEP 503 compares it: lower case, every run of ``-``, ``_``,
    ``.`` one ``-`` (``"onnxruntime_directml"`` -> ``"onnxruntime-directml"``)."""
    return re.sub(r"[-_.]+", "-", name).lower()


_RECORD_HASHES: dict = {}       # path -> (size, mtime_ns, RECORD's sha256 form)


def _record_hash(path) -> str:
    """A file's SHA-256 in RECORD's form (urlsafe base64, no padding), once per path, size
    and time."""
    import base64
    import hashlib
    st = path.stat()
    key = str(path)
    cached = _RECORD_HASHES.get(key)
    if cached and cached[:2] == (st.st_size, st.st_mtime_ns):
        return cached[2]
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    value = base64.urlsafe_b64encode(h.digest()).rstrip(b"=").decode("ascii")
    _RECORD_HASHES[key] = (st.st_size, st.st_mtime_ns, value)
    return value


def ort_distributions(package_dir=None, distributions=None) -> "tuple[str | None, list[str]]":
    """``(owner, replaced)``: the pip distribution whose files the ``onnxruntime`` package's
    core is (its ``capi/onnxruntime_pybind11_state`` module: the RECORD that lists the file
    with the hash of the file there now; ``"onnxruntime-directml"``), and the other
    ``onnxruntime*`` distributions whose RECORD lists that file with another hash (sorted:
    their files were replaced by the owner's - two ONNX Runtime builds share the package, the
    one installed last is the one that runs). Names in PEP 503 form; ``(None, [])`` when no
    RECORD says (no onnxruntime, installed another way). ``package_dir`` / ``distributions``:
    the package's folder and the distributions to read (default: this environment's)."""
    import importlib.metadata
    from pathlib import Path
    if package_dir is None:
        import importlib.util
        try:
            spec = importlib.util.find_spec("onnxruntime")
        except (ImportError, ValueError):
            spec = None
        if spec is None or not spec.submodule_search_locations:
            return None, []
        package_dir = next(iter(spec.submodule_search_locations))
    try:
        cores = {p.resolve() for p in (Path(package_dir) / "capi").glob("onnxruntime_pybind11_state*")}
    except (OSError, RuntimeError):     # an unreadable folder, a symlink loop
        return None, []
    if not cores:
        return None, []
    if distributions is None:
        distributions = importlib.metadata.distributions()
    owner, replaced = None, set()
    for dist in distributions:
        name = _canonical_distribution(dist.metadata.get("Name") or "")
        if not name.startswith("onnxruntime"):
            continue
        for f in dist.files or ():
            if (not f.name.startswith("onnxruntime_pybind11_state")
                    or tuple(f.parts[:2]) != ("onnxruntime", "capi")):
                continue
            try:
                path = Path(dist.locate_file(f)).resolve()
            except (OSError, RuntimeError):     # a path that cannot be resolved (a symlink loop)
                continue
            if path not in cores:
                continue
            try:
                mine = f.hash is not None and f.hash.mode == "sha256" and f.hash.value == _record_hash(path)
            except OSError:
                mine = False
            if mine and owner is None:
                owner = name
            elif not mine:
                replaced.add(name)
            break
    replaced.discard(owner)
    return owner, sorted(replaced)


def _python_runtimes() -> dict:
    """``engines.json`` ``python_runtimes``: engine kind -> how the reference
    finds its runtime and the release line it was tested with."""
    from .. import model_base as _mb
    return _mb._db.ENGINES.get("python_runtimes", {})


def _version_tuple(text: "str | None") -> "tuple[int, ...]":
    """The leading numbers of a version (``"1.26.0.dev1"`` -> ``(1, 26, 0)``)."""
    import re
    m = re.match(r"\d+(?:\.\d+)*", text or "")
    return tuple(int(p) for p in m.group(0).split(".")) if m else ()


def is_untested(version: "str | None", max_tested: "str | None") -> bool:
    """``version`` is above the release line ``max_tested`` (a prefix:
    ``"1.26"`` covers every 1.26.x); False when either is unknown."""
    v, line = _version_tuple(version), _version_tuple(max_tested)
    if not v or not line:
        return False
    return v[:len(line)] > line


def runtime_version_form(text: "str | None") -> "str | None":
    """The form ``EngineInfo.runtime_version`` gives a runtime's version in: its leading
    numbers, at most three, joined by ``.`` (``"10.3.0.30"`` -> ``"10.3.0"``,
    ``"1.26.0.dev20251201"`` -> ``"1.26.0"``, ``"2.5.0b0"`` -> ``"2.5.0"``, ``"10.3"`` as it
    is); a text without a leading number as it is; None stays None. The full version still
    decides ``untested`` (contracts/engines/runtime_version_vectors.json; the native SDK
    gives the same form)."""
    import re
    if text is None:
        return None
    m = re.match(r"\d+(?:\.\d+){0,2}", text.strip())
    return m.group(0) if m else text


def runtime_facts(kind: str) -> "tuple[bool, str | None, bool]":
    """``(installed, runtime_version, untested)`` of an engine kind's runtime,
    found without importing it (``engines.json`` ``python_runtimes``);
    the version in :func:`runtime_version_form`, ``untested`` from the full one."""
    installed, version, untested = _runtime_facts_full(kind)
    return installed, runtime_version_form(version), untested


def _runtime_facts_full(kind: str) -> "tuple[bool, str | None, bool]":
    import importlib.metadata
    import importlib.util
    import sys
    spec = _python_runtimes().get(kind)
    if spec is None:
        return False, None, False
    if "library" in spec:                       # rknn: a shared library, no Python package
        from . import rknn_engine
        path, version = rknn_engine.runtime_path(), rknn_engine.runtime_version()
        return path is not None, version, is_untested(version, spec.get("max_tested"))
    module = spec["module"]
    try:
        installed = importlib.util.find_spec(module) is not None
    except (ImportError, ValueError):
        installed = False
    if not installed:
        return False, None, False
    for dist, line in spec.get("distributions", {}).items():
        try:
            version = importlib.metadata.version(dist)
        except importlib.metadata.PackageNotFoundError:
            continue
        return True, version, is_untested(version, line)
    # Installed some other way (JetPack's TensorRT): the module's own word, once it is loaded.
    version = getattr(sys.modules.get(module), "__version__", None)
    version = str(version) if version is not None else None
    return True, version, is_untested(version, spec.get("max_tested"))


def _precisions(kind: str, tail: str) -> "tuple[str, ...]":
    if kind == "tensorrt":
        return (tail.lower(),)
    from .. import model_base as _mb
    own = (_mb._db.ENGINES["provider_options"].get(f"{kind}-{tail.lower()}") or {}).get("precisions")
    if own:
        return tuple(own)
    for e in _mb._db.ENGINES["engines"]:
        if e["kind"] == kind:
            return tuple(e.get("precisions", ()))
    return ()


def _engine_options_schema(slug: str) -> dict:
    """The options an engine takes (``engines.json`` ``options`` of its
    kind): name -> {type, default, about, ...}; empty for none."""
    from .. import model_base as _mb
    kind = parse_engine_slug(slug)[0] if slug else None
    for e in _mb._db.ENGINES["engines"]:
        if e["kind"] == kind:
            return dict(e.get("options") or {})
    return {}


def describe_engines() -> "list[EngineInfo]":
    """Every engine the SDK knows, in the contract's fixed order
    (``contracts/models/engines.json`` ``order``), each with whether this
    host can run it (:class:`EngineInfo`). An OpenVINO device the host has
    several of is listed once per device (``openvino-GPU.0``,
    ``openvino-GPU.1``); a detected engine the order does not name comes
    last. Facts only: which one to use is the caller's choice
    (``build_inference`` without an engine takes the first of these that
    is available, not ``explicit_only`` and may run the model:
    :func:`~depz_camera_sdk_inference.model_support`). The C API's
    ``depz_describe_engines``."""
    runtimes: dict = {}         # kind -> runtime_facts, once per call
    ort: list = []              # ort_distributions(), once per call

    def ort_once():
        if not ort:
            ort.append(ort_distributions())
        return ort[0]

    def info(slug: str, available: bool) -> EngineInfo:
        kind, tail = parse_engine_slug(slug)
        if kind not in runtimes:
            runtimes[kind] = runtime_facts(kind)
        installed, version, untested = runtimes[kind]
        return EngineInfo(
            slug=slug, kind=kind, device=tail, available=available,
            unavailable_reason=None if available else _unavailable_reason(
                kind, slug, installed, ort=ort_once() if kind == "onnx" and installed else None),
            precisions=_precisions(kind, tail),
            explicit_only=_is_explicit_only(slug),
            options=tuple(_engine_options_schema(slug)),
            installed=installed or available, usable=available,
            runtime_version=version, untested=untested,
            hidden=_is_hidden(slug) or (not available and _platform_unoffered_reason(slug) is not None),
            engine_class=classify_engine(slug))

    return [info(slug, available) for slug, available in _listed_engines()]


def _listed_engines() -> "list[tuple[str, bool]]":
    """:func:`describe_engines`' entries as ``(slug, available)``, in its order, without their
    facts (runtime versions, reasons): from the per-process probe and the contract alone, no
    installed package looked at. What the default rule and the engine-name check need: they ask
    it once per call (``list_inferences`` asks per model variant), where describing every
    engine read every runtime's package metadata each time."""
    detected = list_engines("detected")
    out: "list[tuple[str, bool]]" = []
    seen: set[str] = set()
    for slug in _order():
        here = [s for s in detected if _priority_rank(s) == _priority_rank(slug)
                and s not in seen]
        for s in here:
            out.append((s, True))
            seen.add(s)
        if not here:
            out.append((slug, False))
    for s in detected:
        if s not in seen:
            out.append((s, True))
            seen.add(s)
    return out


def _is_explicit_only(slug: str) -> bool:
    """Whether the default rule never picks ``slug`` (:func:`_explicit_only`, a numbered
    OpenVINO device by its name)."""
    return slug.split(".")[0] in _explicit_only()


def _check_option_value(engine_slug, name: str, value, spec: dict) -> None:
    """One engine option's value against its ``engines.json`` spec (``type``: ``int`` a whole
    number in ``min``..``max``, ``bool``, ``choice`` one of the words of ``values``, ``cpus`` one of
    ``values`` or a list of core numbers);
    a wrong one is ``DepzError`` ``invalid_argument`` ``{engine, option}``. build_inference's
    engine_options and make_engine's options are checked the same way."""
    kind = spec.get("type")
    if kind == "int":
        ok = (isinstance(value, int) and not isinstance(value, bool)
              and value >= int(spec.get("min", 0))
              and (spec.get("max") is None or value <= int(spec["max"])))
    elif kind == "bool":
        ok = isinstance(value, bool)
    elif kind == "choice":
        ok = isinstance(value, str) and value in spec.get("values", ())
    elif kind == "cpus":
        ok = (value in spec.get("values", ()) if isinstance(value, str) else
              isinstance(value, (list, tuple)) and len(value) > 0 and all(
                  isinstance(c, int) and not isinstance(c, bool) and c >= 0 for c in value))
    else:
        ok = True
    if not ok:
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"engine option {name}={value!r} is not valid for {engine_slug}: "
                        f"{spec.get('about', '')}", {"engine": engine_slug, "option": name})


def _check_engine_options(kind: str, tail: str, engine_cls: type, kwargs: dict) -> None:
    """make_engine's options: one the kind does not take is ``invalid_argument`` ``{engine,
    options, accepted}``; an engine option's value (``engines.json`` ``options`` of the kind) is
    checked as build_inference's (:func:`_check_option_value`; None: the engine's default)."""
    unknown = sorted(set(kwargs) - engine_cls.OPTIONS)
    if unknown:
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"{kind} engines do not take the option(s) {', '.join(unknown)}; "
                        f"accepted: {', '.join(sorted(engine_cls.OPTIONS))}",
                        {"engine": kind, "options": unknown, "accepted": sorted(engine_cls.OPTIONS)})
    slug = f"{kind}-{tail}" if tail else kind
    specs = _engine_options_schema(slug)
    for name, value in kwargs.items():
        if name in specs and value is not None:
            _check_option_value(slug, name, value, specs[name])


def make_engine(slug: str, model_path: str, **kwargs) -> InferenceEngine:
    """Construct the engine identified by `slug` against `model_path`.
    `slug` is one of the strings returned by :func:`list_engines`,
    e.g. ``"openvino-CPU"`` or ``"onnx-cuda"``. User input is accepted
    in any case — both kind and device/EP tail are normalized to the
    canonical form each backend expects (OpenVINO devices uppercase,
    ONNX EPs lowercase).

    Keyword options go to the engine constructor. Every kind accepts
    ``input_shape`` (pin a dynamic-shape model), ``output_name`` (pick
    one output of a multi-head model) and ``cache_dir`` (override
    :func:`depz_camera_sdk.get_cache_dir` for the engine's on-disk
    cache: ``<cache_dir>/openvino/`` compiled blobs,
    ``<cache_dir>/onnx-opt/`` optimized graphs, ``<cache_dir>/tensorrt/``
    TensorRT plans; the RKNN engine keeps no cache). ``num_threads`` (the
    threads inside one run) is ONNX Runtime's, OpenVINO's and MNN's;
    ``max_concurrent_runs`` (the runs in flight at once) ONNX Runtime's,
    OpenVINO's and RKNN's; ``do_models_cache`` is OpenVINO-only;
    ``builder_optimization_level`` is TensorRT-only; ``soc`` is RKNN-only
    (``engines.json``: ``options`` and ``make_engine_options`` per kind).
    An option the chosen kind does not have is ``DepzError``
    ``invalid_argument`` naming it and listing the ones that apply.
    """
    kind, tail = parse_engine_slug(slug)
    _refuse_if_unoffered(slug)
    from depz_camera_sdk.progress import stage
    try:
        with stage("prepare"):
            engine, tail = _construct(kind, tail, slug, model_path, kwargs)
    except Exception as e:
        # too little memory on the device: said as such, whatever step of the engine met it
        from .placement import as_out_of_memory
        name = f"{kind}-{tail.upper() if kind == 'openvino' else tail.lower()}" if tail else kind
        short = as_out_of_memory(name, e, str(model_path))
        if short is None:
            raise
        raise short from e
    # Stamp the canonical slug on the engine so callers don't have to
    # carry it separately.
    engine.slug = f"{kind}-{tail}" if tail else kind
    return engine


def _construct(kind: str, tail: str, slug: str, model_path: str,
               kwargs: dict) -> "tuple[InferenceEngine, str]":
    """The engine of ``kind`` for ``model_path`` and its normalized device
    tail (see :func:`make_engine`)."""
    if not tail and kind in ("openvino", "onnx", "tensorrt", "rknn", "litert"):
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"engine slug {slug!r} names no device: {kind} engines are '{kind}-<device>'",
                        {"engine": slug})
    if kind == "openvino":
        from .openvino_engine import OpenVINOEngine
        tail = tail.upper()
        _check_engine_options(kind, tail, OpenVINOEngine, kwargs)
        engine: InferenceEngine = OpenVINOEngine(
            model_path, device=tail, **kwargs)
    elif kind == "onnx":
        from .onnx_engine import OnnxEngine
        tail = tail.lower()
        _check_engine_options(kind, tail, OnnxEngine, kwargs)
        engine = OnnxEngine(model_path, ep=tail, **kwargs)
    elif kind == "tensorrt":
        from .tensorrt_engine import TensorRTEngine
        tail = tail.lower()
        _check_engine_options(kind, tail, TensorRTEngine, kwargs)
        engine = TensorRTEngine(model_path, precision=tail, **kwargs)
    elif kind == "rknn":
        from .rknn_engine import RknnEngine
        tail = tail.lower()
        if tail != "npu":
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                f"unknown RKNN device in slug {slug!r}: expected 'rknn-npu'")
        _check_engine_options(kind, tail, RknnEngine, kwargs)
        engine = RknnEngine(model_path, **kwargs)
    elif kind == "litert":
        from .litert_engine import LiteRtEngine
        tail = tail.lower()
        if tail != "gpu":
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                f"unknown LiteRT device in slug {slug!r}: expected 'litert-gpu'")
        _check_engine_options(kind, tail, LiteRtEngine, kwargs)
        engine = LiteRtEngine(model_path, **kwargs)
    elif kind == "mnn":
        from .mnn_engine import MnnEngine
        if tail:
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                f"unknown MNN engine slug {slug!r}: expected 'mnn' (the device is the engine option 'device')")
        _check_engine_options(kind, tail, MnnEngine, kwargs)
        engine = MnnEngine(model_path, **kwargs)
    else:
        raise DepzError(ErrorCode.INVALID_ARGUMENT, f"unknown engine kind in slug {slug!r}: {kind!r}")
    return engine, tail
