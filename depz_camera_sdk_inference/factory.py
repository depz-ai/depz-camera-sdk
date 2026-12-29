"""Building an inference from its slugs: :func:`build_inference` (the
engine asked for or the rule of the data, model files, engine construction),
:func:`download_model` (only the files), :func:`input_size_support`,
:func:`is_model_cached` and the :func:`stderr_progress` console display.

Re-exported by :mod:`.base` for code that imports from there."""

import logging
import re
import sys
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Optional

from . import _model_base as _db
from .base import InferenceBase
from depz_camera_sdk import progress as _progress
from depz_camera_sdk.errors import DepzError, ErrorCode

_LOGGER = logging.getLogger(__name__)

__all__ = [
    "build_inference",
    "download_model",
    "is_model_cached",
    "input_size_support",
    "stderr_progress",
]


def stderr_progress() -> "_progress.Progress":
    """A ``progress`` function (:mod:`depz_camera_sdk.progress`)
    that draws a one-line display on stderr — for scripts and CLIs; the
    library itself never prints. A download shows its bytes (throttled to
    ~10 Hz, the line ends when it completes); the other stages print their
    name when they start. Make a fresh one per call::

        build_inference(slug, variant, progress=stderr_progress())
    """
    state = {"last": 0.0}

    def _cb(stage: str, done: int, total: int) -> None:
        if stage != "download":
            if done == 0:
                print(f"  {stage}…", file=sys.stderr, flush=True)
            return
        now = time.monotonic()
        if total > 0 and done < total and (now - state["last"]) < 0.1:
            return
        state["last"] = now
        if total > 0:
            pct = 100.0 * done / total
            mb_d, mb_t = done / (1 << 20), total / (1 << 20)
            line = f"  {pct:5.1f}%  {mb_d:7.1f} / {mb_t:7.1f} MB"
        else:
            line = f"  {done / (1 << 20):7.1f} MB"
        end = "\n" if (total > 0 and done >= total) else ""
        print(f"\r{line}", end=end, file=sys.stderr, flush=True)

    return _cb

# Model inputs must be whole multiples of this (the networks halve the
# image five times): engines.json region_limits input_multiple.
INPUT_SIZE_MULTIPLE = _db.ENGINES["region_limits"]["input_multiple"]


def _engine_pins_shapes(engine_slug: "Optional[str]") -> bool:
    """The engine runs one free-size file at a size chosen when it loads
    (size policy ``any`` / ``per-size-on-demand``, contracts/models/engines.json)."""
    from .model_base import size_policy
    return bool(engine_slug) and size_policy(engine_slug) in ("any", "per-size-on-demand")


def _check_engine_options(options) -> dict:
    """``engine_options`` as a dict (None: none); not a dict with string
    keys is ``invalid_argument``."""
    from depz_camera_sdk.errors import DepzError, ErrorCode
    if options is None:
        return {}
    if not isinstance(options, dict) or not all(isinstance(k, str) for k in options):
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"engine_options must be a dict of option names, got {options!r}")
    return dict(options)


def _check_engine_takes(engine_slug, options: dict) -> None:
    """Every option is one the engine takes (engines.json ``options``)."""
    from depz_camera_sdk.errors import DepzError, ErrorCode
    from .engines.registry import _check_option_value, _engine_options_schema
    takes = _engine_options_schema(engine_slug) if engine_slug else {}
    wrong = sorted(set(options) - set(takes))
    if wrong:
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"engine {engine_slug or '(none: a classical matcher)'} takes no option "
                        f"{', '.join(wrong)} (it takes: {', '.join(sorted(takes)) or 'none'})",
                        {"engine": engine_slug, "options": wrong})
    for name, value in options.items():
        _check_option_value(engine_slug, name, value, takes[name])


def _mb_engine_kind(engine_slug):
    from .model_base import engine_kind
    return engine_kind(engine_slug)


def _board_id() -> "Optional[str]":
    """The ``contracts/boards.json`` id of this single-board computer
    (``rpi5``), or None (the base's one board rule, :func:`depz_camera_sdk.system.board_entry`)."""
    from depz_camera_sdk import system
    board = system.board_entry()
    return board["id"] if board else None


def _mnn_precision(family: str, variant: "Optional[str]" = None,
                   device: "Optional[str]" = None,
                   input_size: "Optional[tuple[int, int]]" = None) -> str:
    """The precision MNN runs ``family`` in on this device at ``input_size``
    ``(H, W)`` (default: the variant's own): the compat.json entry's
    ``precision_by_device`` for the device (a board id of devices.json - a
    Rockchip board by its processor, ``rk3588``, any other board by its
    boards.json id, ``rpi5``; default: this computer's) when it lists the size,
    else the entry's ``precision``, else FP32. FP16 (MNN's
    ``precision=low``: half-precision arithmetic of an ARMv8.2 CPU such as
    the Cortex-A76) where it was measured within tolerance for the family
    and size on that device, or by the owner's decision with the measured
    distance in the entry's evidence (``rpi5`` S 320x192, 2026-12-05)."""
    from . import model_base
    e = model_base.compat_entry(family, "mnn", variant) or {}
    base = e.get("precision") or "fp32"
    if e.get("status") != "offered":
        return "fp32"
    if device is None:
        device = model_base.rknn_platform() or _board_id()
    rule = (e.get("precision_by_device") or {}).get(device)
    if not rule:
        return base
    if input_size is None and variant:
        from .registry import get_inference
        input_size = get_inference(family).get_variant(variant).input_size
    if input_size is None:
        return base
    size = f"{input_size[1]}x{input_size[0]}"
    return rule["precision"] if size in rule.get("sizes", ()) else base


def _free_size_file(cls):
    """The family's free-size file (dynamic H / W: ``input: "any"`` in
    ``contracts/models/catalog.json``), or None: what runs a size that is
    not a catalog variant's on the engines that pin a shape."""
    from .model_base import free_size_source
    return free_size_source(cls.SLUG)


def _engine_runs_artifacts(engine_slug: "Optional[str]") -> bool:
    """The engine runs only files DEPZ built ahead (``files``
    ``artifacts`` in engines.json: the Rockchip NPU, MNN) - never a catalog
    ONNX file."""
    from .model_base import engine_files
    return bool(engine_slug) and engine_files(engine_slug) == "artifacts"


def _engine_runs_fp16_file(engine_slug: "Optional[str]") -> bool:
    """``tensorrt-fp16`` on a TensorRT that takes the precision from the
    model file (TensorRT 11: :func:`.engines.tensorrt_engine.precision_from_file`):
    it runs the family's FP16 file DEPZ built (``artifacts.json``, engine
    ``tensorrt``), pinned to the size when it builds the plan - never the
    catalog's FP32 file."""
    if engine_slug != "tensorrt-fp16":
        return False
    from .engines.tensorrt_engine import runtime_precision_from_file
    return runtime_precision_from_file()


def _lacks_fp16_file(cls, variant_slug: str, engine_slug: str,
                     input_size: "Optional[tuple[int, int]]") -> bool:
    """The engine runs the family's FP16 file (:func:`_engine_runs_fp16_file`) and DEPZ built
    none for this family and size: the automatic choice takes the next engine."""
    if not _engine_runs_fp16_file(engine_slug):
        return False
    from .model_base import engine_artifact
    size = input_size or cls.get_variant(variant_slug).input_size
    return not size or engine_artifact(cls.SLUG, engine_slug, tuple(size)) is None


def _engine_prebuilt(engine_slug: "Optional[str]") -> bool:
    """The engine runs only files DEPZ built ahead for this device
    (size policy ``prebuilt-list``: the Rockchip NPU)."""
    from .model_base import size_policy
    return bool(engine_slug) and size_policy(engine_slug) == "prebuilt-list"


def _resolve_engine(cls, variant_slug: str, engine: "Optional[str]",
                    input_size: "Optional[tuple[int, int]]" = None) -> "Optional[str]":
    """``engine``, or for None the engine :func:`build_inference` would
    take for the variant (:func:`_default_engine`); None for a classical
    matcher or when no installed engine may run it (then nothing is
    known about an engine). A given engine in its canonical form
    (``openvino-npu`` is ``openvino-NPU``)."""
    if engine or not cls.NEURAL:
        from .model_base import canonical_engine_slug
        return (canonical_engine_slug(engine) or engine) if engine else engine
    try:
        return _default_engine(cls, variant_slug, input_size)
    except DepzError:
        return None


def _family_variant(cls) -> str:
    """The variant that speaks for a family when none is named: the
    catalog's ``default_variant``, else the first."""
    from .model_base import family_default
    own = family_default(cls.SLUG)[1]
    return own if own is not None else cls.variants()[0].slug


def input_size_support(inference_slug: str,
                       engine: "Optional[str]" = None,
                       ) -> "tuple[str, tuple[tuple[int, int], ...]]":
    """Which model input sizes ``input_size=`` of :func:`build_inference`
    accepts for an inference, as ``(kind, sizes)``, on ``engine`` - for
    None the engine :func:`build_inference` would take for the family
    (its recommended variant, else its first) on this host:

    * ``("any", sizes)`` — any ``(H, W)`` whose sides are multiples of
      :data:`INPUT_SIZE_MULTIPLE`: a classical matcher, or a network
      that ships a file for free sizes and an engine that can use it
      (``engine`` given and one of ONNX Runtime, OpenVINO,
      MNN, TensorRT);
    * ``("listed", sizes)`` — only the listed sizes: the catalog's
      variants; on an engine that runs only files built ahead for the
      device (the Rockchip NPU, ``rknn-npu``) the sizes DEPZ built for
      this board's processor (``contracts/models/artifacts.json``) —
      empty when the model is not offered there.

    ``sizes`` is the catalog's own ``(H, W)`` list, or the prebuilt list
    (without the sizes whose files were measured on a board of this
    processor outside the tolerance). Pure — no downloads."""
    from .registry import get_inference
    cls = get_inference(inference_slug)
    sizes = tuple(dict.fromkeys(
        tuple(v.input_size) for v in cls.variants() if v.input_size))
    if not cls.NEURAL:
        return "any", sizes
    engine = _resolve_engine(cls, _family_variant(cls), engine)
    if _engine_prebuilt(engine):
        from .model_base import canonical_engine_slug, prebuilt_platform, prebuilt_sizes
        slug = canonical_engine_slug(engine) or engine
        return "listed", prebuilt_sizes(cls.SLUG, prebuilt_platform(slug), slug)
    if _free_size_file(cls) is not None and _engine_pins_shapes(engine):
        return "any", sizes
    return "listed", sizes


def _counterpart_at_size(cls, variant, input_size, engine_slug):
    """The catalog variant that runs ``variant``'s recipe at ``input_size``
    (H, W), for a family without a free-size file. A family can list several
    variants per size (CREStereo with 2 and with 20 iterations): the one
    whose slug differs from ``variant``'s only in the size is taken."""
    same = [v for v in cls.variants()
            if v.input_size and tuple(v.input_size) == tuple(input_size)]
    if not same:
        sizes = ", ".join(
            f"{s[1]}×{s[0]}" for s in input_size_support(cls.SLUG)[1])
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
            f"{cls.SLUG} on {engine_slug} runs only at its catalog "
            f"sizes ({sizes}); {input_size[1]}×{input_size[0]} is "
            f"not one of them")
    recipe = lambda v: re.sub(r"\d+x\d+", "", v.slug)       # noqa: E731
    siblings = [v for v in same if recipe(v) == recipe(variant)]
    if len(siblings) == 1:
        return siblings[0]
    if len(same) == 1:
        return same[0]
    raise DepzError(ErrorCode.INVALID_ARGUMENT,
        f"{cls.SLUG}/{variant.slug} has no single counterpart at "
        f"{input_size[1]}×{input_size[0]} ({', '.join(v.slug for v in same)})")


def _refuse_unless_supported(cls, variant_slug: str, engine_slug: str,
                             input_size: "Optional[tuple[int, int]]" = None,
                             what: "Optional[str]" = None) -> None:
    """``DepzError`` ``model_not_offered`` (the reason as message) when
    :func:`~depz_camera_sdk_inference.model_support` says the engine must not run
    the model at this size."""
    from .engines import (model_support)
    s = model_support(cls.SLUG, variant_slug, engine_slug, input_size)
    if not s.ok:
        raise DepzError(ErrorCode.MODEL_NOT_OFFERED,
            f"{what or f'{cls.SLUG}/{variant_slug}'} on {engine_slug}: {s.reason}",
            {"model": cls.SLUG, "variant": variant_slug, "engine": engine_slug, "code": s.code,
             "input_size": list(input_size) if input_size is not None else None})


def _host_engine(engine_slug: str) -> str:
    """``engine_slug`` in its canonical form (``engines.json``
    ``slug_about``: ``openvino-npu`` is ``openvino-NPU``), so the compat
    entries and the precision apply whatever the case; ``DepzError``
    ``invalid_argument`` when it is not one of
    :func:`~depz_camera_sdk_inference.describe_engines`, the name a device
    number follows there (``openvino-GPU`` where ``openvino-GPU.0`` and
    ``.1`` are listed) or a numbered device of a name listed without one
    (``openvino-GPU.0`` where ``openvino-GPU`` is: one such device or none)."""
    from .engines.registry import _listed_engines
    from .model_base import canonical_engine_slug
    canonical = canonical_engine_slug(engine_slug) if isinstance(engine_slug, str) else None
    listed = [slug for slug, _ in _listed_engines()]
    known = set(listed) | {s.split(".", 1)[0] for s in listed}
    head, dot, number = (canonical or "").partition(".")
    if canonical not in known and not (dot and number.isdigit() and head in listed):
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"{engine_slug!r} is not an engine of this SDK; describe_engines() lists: "
                        + ", ".join(listed), {"engine": engine_slug, "engines": listed})
    return canonical


def _refuse_unless_available(engine_slug: str) -> None:
    """``DepzError`` ``unavailable`` when this host cannot run the engine
    (:func:`~depz_camera_sdk_inference.describe_engines`), with its reason."""
    from .engines.registry import describe_engines, _platform_unoffered_reason
    info = next((e for e in describe_engines() if e.slug.lower() == engine_slug.lower()), None)
    if info is None or not info.available:
        reason = info.unavailable_reason if info is not None else "not an engine of this SDK"
        details = {"engine": engine_slug, "reason": reason}
        if info is not None and reason == _platform_unoffered_reason(info.slug):
            details["engine_platform_unoffered"] = True   # engines.json: no install hint
        raise DepzError(ErrorCode.UNAVAILABLE, f"{engine_slug} is not available on this host: {reason}",
                        details)


def _candidate_engines(cls, variant_slug: str, input_size: "Optional[tuple[int, int]]",
                       skip: "frozenset[str]") -> "list[str]":
    """The engines this host has, in the order :func:`_default_engine` asks them."""
    from . import model_base
    from .engines.registry import _is_explicit_only, _listed_engines
    usable = [slug for slug, available in _listed_engines() if available and slug not in skip]
    candidates = [slug for slug in usable if not _is_explicit_only(slug)]
    first = model_base.first_engine(cls.SLUG, variant_slug, input_size)
    if first in usable:
        candidates = [first] + [slug for slug in candidates if slug != first]
    return candidates


def _default_engine(cls, variant_slug: str,
                    input_size: "Optional[tuple[int, int]]",
                    skip: "frozenset[str]" = frozenset()) -> str:
    """The engine a neural model runs on when none was asked for — one
    rule, from data: the first engine of the contract's fixed order
    (``contracts/models/engines.json`` ``order``,
    :func:`~depz_camera_sdk_inference.describe_engines`) that this host has, that is not
    ``explicit_only`` and for which
    :func:`~depz_camera_sdk_inference.model_support` is ok and verified. On an
    NVIDIA GPU with TensorRT that is ``tensorrt-fp16`` / ``-fp32`` for
    the models verified for it and CUDA for the others; on a Rockchip
    board the NPU for the models and sizes DEPZ built for it, the CPU for
    the rest. ``skip``: engines :func:`build_inference` found unusable
    for this request (their runtime did not start, their file could not be
    had); the next in the order is taken. On a device with a chip measured for it
    (``devices.json`` ``apple``) the engine named there goes first,
    ``explicit_only`` or not."""
    from .engines import (model_support)
    from .engines.model_policy import host_platform, install_command, install_route
    from .engines.registry import describe_engines
    candidates = _candidate_engines(cls, variant_slug, input_size, skip)
    if not candidates:
        # The engines installed here that this host refuses (no NVIDIA driver, a driver older
        # than the CUDA line, a device node this process cannot open): their reasons, not a
        # bare "none installed" (F-cloud-06: [tensorrt13] alone on driver 575). Described only
        # here, on the way to the error: the candidates above need no description.
        # (the runtime's build lacking the engine is no refusal of this host: registry.
        # build_lacks_engine; the native loader describes those not installed or lists none)
        from .engines.registry import build_lacks_engine
        refused = {e.slug: e.unavailable_reason for e in describe_engines()
                   if e.installed and not e.available and not e.explicit_only and not e.hidden
                   and e.unavailable_reason and not build_lacks_engine(e.slug, e.unavailable_reason)}
        message = (f"no inference engine is installed for the neural model {cls.SLUG!r}" if not refused
                   else f"no installed inference engine runs here for the neural model {cls.SLUG!r} ("
                   + "; ".join(f"{slug}: {why}" for slug, why in refused.items()) + ")")
        details: dict = {"model": cls.SLUG}
        if refused:
            details["refused"] = refused
        # One clause: the fix, when a pack serves the model here (model_policy.install_route).
        pack = install_route(cls.SLUG, variant_slug, input_size, host_platform())
        if pack is not None:
            details["install"] = command = install_command(pack)
            message += f"; install one: {command}"
        raise DepzError(ErrorCode.UNAVAILABLE, message, details)
    refused = []
    no_file = None
    for slug in candidates:
        s = model_support(cls.SLUG, variant_slug, slug, input_size)
        if s.ok and s.verified:
            if not _lacks_fp16_file(cls, variant_slug, slug, input_size):
                return slug
            no_file = no_file or slug
            continue
        refused.append(f"{slug}: {s.reason or 'not verified for this model'}")
    if no_file is not None:
        return no_file                      # nothing else runs it: _plan says what is missing
    raise DepzError(ErrorCode.MODEL_NOT_OFFERED,
        f"{cls.SLUG}/{variant_slug} is not offered on any installed engine ("
        + "; ".join(refused) + ")",
        {"model": cls.SLUG, "variant": variant_slug, "engines": list(candidates)})


def _dynamic_target(cls):
    """Where the family's free-size file is cached: ``<models>/<family>/dynamic/``."""
    from .registry import cache_root
    return cache_root() / cls.SLUG / "dynamic" / _free_size_file(cls).filename


def _own_size_or(variant, input_size):
    """``input_size`` as ``(H, W)`` ints, or None when it is the variant's own."""
    if input_size is None:
        return None
    input_size = (int(input_size[0]), int(input_size[1]))
    if variant.input_size and tuple(variant.input_size) == input_size:
        return None
    return input_size


def is_model_cached(inference_slug: str, variant_slug: str, *,
                    engine: "Optional[str]" = None,
                    input_size: "Optional[tuple[int, int]]" = None) -> bool:
    """Whether :func:`build_inference` with the same arguments starts from
    the cache, without the network: the file the engine would run is there
    (on the Rockchip NPU the file DEPZ built for this board and size, at
    a size that is not the variant's own the family's free-size file or
    the catalog file of that size, else the variant's files). With no
    ``engine`` every engine :func:`build_inference` would try is asked in
    its order: an engine whose file cannot be had gives way to the next, so
    one with its file here is enough (with the network the first engine's
    file is still downloaded then).
    Read-only: ``stat()`` calls, no download, no hashing. A model that
    cannot run on the engine (or at the size) is ``False``."""
    from .registry import get_inference
    cls = get_inference(inference_slug)
    variant = cls.get_variant(variant_slug)
    if not cls.NEURAL:
        return variant.is_cached
    input_size = _own_size_or(variant, input_size)
    if engine is not None:
        return _is_file_cached(cls, variant, _resolve_engine(cls, variant.slug, engine), input_size)
    tried: "set[str]" = set()
    while True:
        try:
            slug = _default_engine(cls, variant.slug, input_size, frozenset(tried))
        except Exception:
            return False if tried else variant.is_cached
        if _is_file_cached(cls, variant, slug, input_size):
            return True
        tried.add(slug)
        if not _candidate_engines(cls, variant.slug, input_size, frozenset(tried)):
            return False                    # asked no further: that error describes every engine


def _is_file_cached(cls, variant, engine: str, input_size: "Optional[tuple[int, int]]") -> bool:
    """The file this engine runs for the variant (``input_size``: a size not its own) is in the cache."""
    if _engine_runs_artifacts(engine) or _engine_runs_fp16_file(engine):
        from .model_base import artifact_dir, artifact_file, engine_artifact
        size = input_size or (tuple(variant.input_size) if variant.input_size else None)
        art = engine_artifact(cls.SLUG, engine, size) if size else None
        if art is None:
            return False
        mf = artifact_file(art)
        return mf.is_cached(artifact_dir(art) / mf.filename)
    if input_size is not None:
        if (_free_size_file(cls) is not None
                and _engine_pins_shapes(engine)):
            return _free_size_file(cls).is_cached(_dynamic_target(cls))
        try:
            variant = _counterpart_at_size(cls, variant, input_size, engine)
        except DepzError:
            return False
    return variant.is_cached


@dataclass
class _Plan:
    """What :func:`build_inference` / :func:`download_model` do for one
    request: the class, the variant whose file runs, the engine, and the
    file(s) to fetch."""

    cls: Any
    variant: Any
    engine: Optional[str]
    input_size: "Optional[tuple[int, int]]"     # None = the variant's own
    pin_shape: "Optional[tuple[int, int]]" = None
    artifact: Optional[dict] = None             # prebuilt (Rockchip NPU, MNN)

    def downloads(self) -> "list[tuple[Any, Path]]":
        """The files the request runs and where each goes in the cache,
        the entry point first; nothing is touched (the native SDK's
        ``depz_model_files``: ``tools/native/make_model_cache_vectors.py``)."""
        if not self.cls.NEURAL:
            return [(f, self.variant.cache_dir / f.filename) for f in self.variant.files_to_download]
        if self.artifact is not None:
            from .model_base import artifact_dir, artifact_file
            mf = artifact_file(self.artifact)
            return [(mf, artifact_dir(self.artifact) / mf.filename)]
        if self.pin_shape is not None:
            return [(_free_size_file(self.cls), _dynamic_target(self.cls))]
        files = [(f, self.variant.cache_dir / f.filename) for f in self.variant.files_to_download]
        if not files:
            raise DepzError(
                ErrorCode.INTERNAL,
                f"variant {self.variant.slug!r} is neural ({self.cls.SLUG!r}) but "
                f"declares no files_to_download — no .onnx for the engine",
                {"inference": self.cls.SLUG, "variant": self.variant.slug})
        return files

    def fetch(self) -> "list[Path]":
        """Download what is missing (silent unless a progress function is
        current); the paths, the entry point first (:meth:`downloads`). A
        download that fails (``download_failed``) names the model; when no
        connection could be made it says what to do (:func:`_not_downloaded`)."""
        try:
            return self._fetch()
        except DepzError as e:
            if e.code is not ErrorCode.DOWNLOAD_FAILED:
                raise
            raise _not_downloaded(e, self.cls, self.variant) from e

    def _fetch(self) -> "list[Path]":
        cb = _progress.download_callback()
        downloads = self.downloads()
        if not self.cls.NEURAL or (self.artifact is None and self.pin_shape is None):
            # the variant's own files: the variant fetches them (the same paths)
            return list(self.variant.resolve_files(download_progress_cb=cb))
        for mf, target in downloads:
            mf.resolve(target, cb)
        return [target for _mf, target in downloads]


def _not_downloaded(e: DepzError, cls: Any, variant: Any) -> DepzError:
    """A model's download that failed, said for the person: the model as the catalog names it
    (its label and its variant's: "Lite Any Stereo V2 S / 320×192"), then why; when no
    connection was made (``_download.NO_CONNECTION``), what to do: connect once, or copy the
    model cache from another computer. The details are the download's. Short: the C ABI's
    message holds 255 bytes (depz_error_t). The native SDK's hooks.cpp ``fetch_plan`` says the
    same."""
    from depz_camera_sdk.cache_dir import get_cache_dir
    from ._download import NO_CONNECTION
    name = f"{cls.LABEL or cls.SLUG} {variant.label or variant.slug}"
    text = f"{name} is not downloaded yet: {e.message}"
    if e.message.startswith(NO_CONNECTION):
        text += f". Connect to the internet once, or copy {get_cache_dir() / 'models'} from another computer"
    return DepzError(ErrorCode.DOWNLOAD_FAILED, text, e.details)


def _plan(inference_slug: str, variant_slug: str, engine_slug: Optional[str],
          input_size: "Optional[tuple[int, int]]",
          skip: "frozenset[str]" = frozenset()) -> _Plan:
    """Check the request and decide the engine and the file — before
    anything is downloaded (a neural model's download, up to ~150 MB,
    would be for nothing on an engine that may not run it)."""
    from .registry import get_inference
    cls = get_inference(inference_slug)
    variant = cls.get_variant(variant_slug)
    if engine_slug is not None:
        engine_slug = _host_engine(engine_slug)
    if input_size is not None:
        input_size = (int(input_size[0]), int(input_size[1]))
        if min(input_size) <= 0:
            raise DepzError(ErrorCode.INVALID_ARGUMENT, f"input_size must be positive, got {input_size}")
        # (a catalog size is one a file was made for: CREStereo's 360x640, whatever it divides by)
        if cls.NEURAL and any(v % INPUT_SIZE_MULTIPLE for v in input_size) and not any(
                v.input_size and tuple(v.input_size) == input_size for v in cls.variants()):
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                f"input_size of a network must be (H, W) in multiples of "
                f"{INPUT_SIZE_MULTIPLE}, got {input_size}")
        if variant.input_size and tuple(variant.input_size) == input_size:
            input_size = None           # the variant's own size
    if not cls.NEURAL:
        return _Plan(cls, variant, None, input_size)

    engine_chosen = engine_slug is None
    if engine_chosen:
        engine_slug = _default_engine(cls, variant.slug, input_size, skip)
    else:
        from .engines.registry import _platform_unoffered_reason
        if _platform_unoffered_reason(engine_slug) is not None:
            # not offered on this platform (onnx-cuda on linux-aarch64): said before any download
            _refuse_unless_available(engine_slug)

    if _engine_prebuilt(engine_slug):
        # An engine that runs only files built ahead (the Rockchip NPU):
        # the file of contracts/models/artifacts.json for this board's
        # processor and the size (input_size, else the variant's own).
        # What is offered depends on the board's processor, so a host
        # without the engine is told so first, not "no file of this size".
        from .model_base import artifact_for, engine_kind, prebuilt_platform
        _refuse_unless_available(engine_slug)
        size = input_size or (tuple(variant.input_size) if variant.input_size else None)
        _refuse_unless_supported(cls, variant.slug, engine_slug, size)
        platform = prebuilt_platform(engine_slug)
        art = artifact_for(cls.SLUG, platform, size, engine_kind(engine_slug)) if size else None
        if art is None:
            raise DepzError(ErrorCode.MODEL_NOT_OFFERED,
                f"{cls.SLUG} has no file for {engine_slug}"
                + (f" on {platform or 'this board'}" if platform != "any" else "")
                + (f" at {size[1]}x{size[0]}" if size else ""),
                {"model": cls.SLUG, "variant": variant.slug, "engine": engine_slug,
                 "platform": platform, "input_size": list(size) if size else None})
        plan = _Plan(cls, variant, engine_slug, input_size, artifact=art)
        plan.pin_shape = size
        return plan

    if _engine_runs_fp16_file(engine_slug):
        # TensorRT 11's tensorrt-fp16: the family's FP16 file
        # (contracts/models/artifacts.json, engine "tensorrt"), pinned to
        # the size when the plan is built. A family without one runs on
        # tensorrt-fp32 there (an automatic choice takes the next engine).
        from .model_base import engine_artifact
        size = input_size or (tuple(variant.input_size) if variant.input_size else None)
        _refuse_unless_supported(cls, variant.slug, engine_slug, size)
        art = engine_artifact(cls.SLUG, engine_slug, size) if size else None
        if art is None:
            raise DepzError(ErrorCode.MODEL_NOT_OFFERED,
                            f"{cls.SLUG} has no FP16 file for TensorRT 11, which takes the precision "
                            f"from the model file; try tensorrt-fp32",
                            {"model": cls.SLUG, "variant": variant.slug, "engine": engine_slug,
                             "input_size": list(size) if size else None,
                             "suggestion": "tensorrt-fp32"})
        plan = _Plan(cls, variant, engine_slug, input_size, artifact=art)
        plan.pin_shape = size
        return plan

    if _engine_runs_artifacts(engine_slug):
        # MNN: the family's one file DEPZ built from its free-size source
        # (contracts/models/artifacts.json, engine "mnn"), pinned to the
        # size when it loads - never a conversion on the device.
        from .model_base import engine_artifact
        size = input_size or (tuple(variant.input_size) if variant.input_size else None)
        if size is None:
            raise DepzError(ErrorCode.MODEL_NOT_OFFERED,
                            f"{cls.SLUG}/{variant.slug} has no input size for {engine_slug}",
                            {"model": cls.SLUG, "variant": variant.slug, "engine": engine_slug})
        _refuse_unless_supported(cls, variant.slug, engine_slug, size,
                                 what=f"{cls.SLUG} at {size[1]}×{size[0]}")
        art = engine_artifact(cls.SLUG, engine_slug, size)
        if art is None:
            raise DepzError(ErrorCode.MODEL_NOT_OFFERED,
                            f"{cls.SLUG} has no prebuilt file for {engine_slug}",
                            {"model": cls.SLUG, "variant": variant.slug, "engine": engine_slug,
                             "input_size": list(size)})
        plan = _Plan(cls, variant, engine_slug, input_size, artifact=art)
        plan.pin_shape = size
        return plan

    # An engine known to compute this model wrongly is refused
    # (engines.model_support), judged at the size that will run:
    # input_size when given, else the variant's own (model_support's rule).
    _refuse_unless_supported(
        cls, variant.slug, engine_slug, input_size,
        what=None if input_size is None else f"{cls.SLUG} at {input_size[1]}×{input_size[0]}")
    # Which file runs a size that is not the variant's own: the family's
    # free-size file pinned by the engine, else the catalog file of
    # exactly that size.
    if input_size is not None:
        if _free_size_file(cls) is not None and _engine_pins_shapes(engine_slug):
            return _Plan(cls, variant, engine_slug, input_size, pin_shape=input_size)
        counterpart = _counterpart_at_size(cls, variant, input_size, engine_slug)
        if engine_chosen and counterpart.slug != variant.slug:
            # The policy speaks of the file that runs: the variant at
            # this size, not the one asked for.
            engine_slug = _default_engine(cls, counterpart.slug, None, skip)
        variant = counterpart
        _refuse_unless_supported(cls, variant.slug, engine_slug)
    return _Plan(cls, variant, engine_slug, input_size)


def download_model(
    inference_slug: str,
    inference_variant_slug: str,
    *,
    engine: "Optional[str]" = None,
    input_size: "Optional[tuple[int, int]]" = None,
    progress: "Optional[_progress.Progress]" = None,
) -> "list[Path]":
    """Download (and check) the files :func:`build_inference` would run for
    the same arguments, without loading anything; the paths, the entry
    point first (empty for a classical matcher, which has none). Files
    already in the cache are not fetched again (a cache hit is a few
    ``stat()`` calls).

    The engine and the size are checked first, as in
    :func:`build_inference`: a model the engine may not run raises
    ``DepzError`` (``model_not_offered``) before any byte is fetched; with
    no ``engine`` the engine :func:`build_inference` would take decides the
    file (on a Rockchip board the NPU's own file). A failed download raises
    ``download_failed``. ``progress(stage, done, total)`` is told the
    ``"download"`` bytes on the caller's thread; a true return cancels
    (``aborted``) — :mod:`depz_camera_sdk.progress`."""
    with _progress.reporting(progress):
        return _plan(inference_slug, inference_variant_slug, engine, input_size).fetch()


def build_inference(
    inference_slug: str,
    inference_variant_slug: str,
    *,
    engine: "Optional[str]" = None,
    input_size: "Optional[tuple[int, int]]" = None,
    progress: "Optional[_progress.Progress]" = None,
    engine_options: "Optional[dict]" = None,
) -> "InferenceBase":
    """One-shot: ``(inference_slug, variant_slug)`` → fully-initialized
    :class:`InferenceBase`.

    1. :func:`~depz_camera_sdk_inference.get_inference` resolves the
       inference class (an unknown slug: ``not_found``), then
       :meth:`get_variant` looks up the variant.
    2. The files are fetched as :func:`download_model` does (downloads on
       first use; a cache hit is read-only ``stat()`` calls).
    3. Classical inferences (``cls.NEURAL = False``) are constructed
       directly with ``variant.inference_kwargs``. Neural ones get an
       :class:`InferenceEngine` built around the entry-point file and
       passed via ``engine=``.

    ``engine`` — the engine slug (:func:`~depz_camera_sdk_inference.describe_engines`), in
    any case (``openvino-npu`` is ``openvino-NPU``); one that is not listed there
    raises ``DepzError`` ``invalid_argument`` before anything is downloaded. Given,
    the model runs on EXACTLY that engine, never another: an engine that
    must not run this model at this size raises ``DepzError`` with the code
    ``model_not_offered`` (:func:`~depz_camera_sdk_inference.model_support` — today:
    Depth Anything on TensorRT, Metric3D on ``tensorrt-fp16``, Metric3D
    and C-Fast-FoundationStereo on the Intel NPU, C-FFS on TensorRT at
    1920x1088 and on ``tensorrt-fp16`` from 960 px, some Lite Any Stereo
    sizes on the Intel NPU; on the Rockchip NPU, a model or a size DEPZ did
    not build for the board, or whose file is outside the tolerance on
    it); an engine this host does not have raises ``unavailable`` as the
    engine is constructed, before the model is loaded — its message names
    what is missing (the Rockchip NPU off a supported board: before the
    size is looked at). The precision the engine computes in is the
    contract's (:attr:`~depz_camera_sdk_inference.ModelSupport.precision`). Omitted, the
    rule of the data applies: the first engine of the contract's fixed
    order (``contracts/models/engines.json`` ``order``: TensorRT, CUDA, …,
    the CPU) that the host has, that is not ``explicit_only`` and for which
    :func:`~depz_camera_sdk_inference.model_support` is ok and verified — on an
    NVIDIA GPU with TensorRT ``tensorrt-fp16`` / ``-fp32`` for the models
    verified for it, CUDA for the others; on a Rockchip board the NPU for
    the models and sizes DEPZ built for it, the CPU for the rest. No engine
    installed raises ``unavailable``. All of these are raised before
    anything is downloaded; a failed download raises ``download_failed``.

    ``progress(stage, done, total)`` — told, on the caller's thread, the
    ``"download"`` bytes, ``"prepare"`` (the engine is created for the
    model) and ``"build"`` (TensorRT builds a plan: minutes, once); a true
    return cancels the call (``aborted``) —
    :mod:`depz_camera_sdk.progress`. Silent without one.

    ``input_size`` — ``(H, W)`` of the model input when it should differ
    from the variant's own, e.g. the canvas of a region of interest
    (``depz_camera_sdk_depth.plan_region``). A classical matcher takes any size. A
    network needs sides that are multiples of
    :data:`INPUT_SIZE_MULTIPLE`; it takes any such size when its family
    ships a file for free sizes
    and the engine can pin one (ONNX Runtime, OpenVINO, TensorRT);
    otherwise the size must be one of the catalog's — the file of the
    variant with that size is used. On the Rockchip NPU (``rknn-npu``)
    the size — ``input_size`` or the variant's own — must be one DEPZ
    built for the board's processor; that file is downloaded. :func:`input_size_support` tells
    which case applies. The variant still names the model and what is
    known about it; the engine is built for ``input_size``.

    ``engine_options`` — options of the engine that runs the model, as
    ``engines.json`` ``options`` lists them for its kind and
    :attr:`EngineInfo.options` names them. ``num_threads`` is the threads
    inside one run (ONNX Runtime, OpenVINO, MNN; default: the CPUs this
    process may use - a container's quota, the affinity, the fast cores of
    a big.LITTLE CPU - at most ``engines.json`` ``default_threads.max``),
    ``max_concurrent_runs`` the runs in flight at once (ONNX Runtime,
    OpenVINO, RKNN); ``mnn`` also takes ``device`` = ``"cpu"`` (the only
    device today) and ``cpus`` = ``"big"`` /
    ``"little"`` / ``"all"`` / a list of core numbers, OpenVINO
    ``do_models_cache``, TensorRT ``builder_optimization_level``. An option
    that engine does not take, or a wrong value, is ``DepzError``
    ``invalid_argument`` (before anything is downloaded). What
    ``build_inference`` sets itself (``engines.json`` ``make_engine_options``
    of the kind: the input shape, the output, the precision,
    the board's processor, ``cache_dir``) is not an option here: build the
    engine yourself for those: ``cls(engine=make_engine(slug, path, **options))``.
    """
    extra = _check_engine_options(engine_options)
    with _progress.reporting(progress):
        from .registry import get_inference
        if engine is not None or not get_inference(inference_slug).NEURAL:
            return _build(_plan(inference_slug, inference_variant_slug, engine, input_size), extra)
        plans: dict = {}

        def choose(skip: "frozenset[str]") -> str:
            try:
                plan = _plan(inference_slug, inference_variant_slug, None, input_size, skip)
            except DepzError as e:
                if e.code not in _SKIPPABLE:
                    raise
                # The engine the order takes could not be planned for (no
                # file of this model for it here): its attempt is this error.
                slug = _default_engine_for(inference_slug, inference_variant_slug, input_size, skip)
                plans[slug] = e
                return slug
            plans[plan.engine] = plan
            return plan.engine

        def attempt(slug: str):
            plan = plans[slug]
            if isinstance(plan, DepzError):
                raise plan
            return _build(plan, extra)

        out = first_usable(choose, attempt)
        _hint_board_engine(inference_slug, inference_variant_slug, input_size, out.engine_slug)
        return out


_board_engine_hinted = False


def _hint_board_engine(inference_slug: str, variant_slug: str,
                       input_size: "Optional[tuple[int, int]]", engine: str) -> None:
    """One WARNING a process when the default rule took ``engine`` on a board whose own engine
    (devices.json ``boards``) runs this model too but is not installed: how to install it."""
    global _board_engine_hinted
    from .engines.registry import describe_engines
    from .model_base import board_profile
    from .engines.model_policy import engine_install_hint, model_support
    board = None if _board_engine_hinted else board_profile()
    if board is None:
        return
    best = (board.get("default_engines") or (board["engine"],))[0]
    if engine == best or any(e.slug == best and e.installed for e in describe_engines()):
        return
    install = engine_install_hint(best)
    support = model_support(inference_slug, variant_slug, best, input_size)
    if install is None or not (support.ok and support.verified):
        return
    _board_engine_hinted = True
    _LOGGER.warning("this board (%s) is faster with %s, which is not installed: %s; running on %s",
                    board["id"], best, install, engine)


def _default_engine_for(inference_slug: str, variant_slug: str,
                        input_size: "Optional[tuple[int, int]]", skip: "frozenset[str]") -> str:
    """The engine :func:`_plan` takes first for a default request (its own
    first step: the size as it reads it)."""
    from .registry import get_inference
    cls = get_inference(inference_slug)
    variant = cls.get_variant(variant_slug)
    size = None if input_size is None else (int(input_size[0]), int(input_size[1]))
    if size is not None and variant.input_size and tuple(variant.input_size) == size:
        size = None
    return _default_engine(cls, variant.slug, size, skip)


# Why a default engine gives way to the next: it cannot run here now (its runtime does not
# start, its file cannot be had). Only the default rule skips: an engine asked for by name is
# the one that runs or the error. An engine that would run the model on another device
# (engine_wrong_device) never gives way: running the model on the next engine after that refusal
# would be the fallback the placement rule forbids (coordinator, 2026-12-05, owner's rule).
_SKIPPABLE = frozenset({ErrorCode.UNAVAILABLE,
                        ErrorCode.MODEL_NOT_OFFERED, ErrorCode.DOWNLOAD_FAILED, ErrorCode.NOT_FOUND})


def first_usable(choose, attempt, skippable=_SKIPPABLE):
    """The default engine's rule (contracts/models/default_fallthrough.json;
    native: inference/first_usable.hpp): ``choose(skip)`` gives the engine
    the order takes when the engines in ``skip`` are left out (``DepzError``
    when none is left), ``attempt(engine)`` builds on it. An engine whose
    attempt fails with a code of :data:`_SKIPPABLE` (its runtime does not
    start here, its file cannot be had) gives way to the next while there
    is one; any other error, or the last engine's, is raised, with
    ``details["skipped_engines"]`` (engine: why) when something was skipped.
    What was skipped is logged once: at INFO, or as a WARNING when a file was not
    downloaded (the next start may run on the faster engine). An engine asked for by name
    never comes here: it is the one that runs or the error.
    ``skippable``: another list of codes, for the contract's cases of the web SDK (its named
    exception there); the SDK itself never gives one."""
    skipped: "dict[str, str]" = {}
    while True:
        engine = choose(frozenset(skipped))
        try:
            out = attempt(engine)
        except DepzError as e:
            nxt = e.code in skippable
            if nxt:
                try:
                    choose(frozenset(skipped) | {engine})
                except DepzError:
                    nxt = False
            if not nxt:
                if skipped:
                    e.details["skipped_engines"] = dict(skipped)
                raise
            skipped[engine] = f"{e.code.value}: {e.message}"
            continue
        if skipped:
            failed = any(v.startswith(ErrorCode.DOWNLOAD_FAILED.value) for v in skipped.values())
            _LOGGER.log(logging.WARNING if failed else logging.INFO, "default engine: %s; running on %s",
                         "; ".join(f"{k} skipped ({v})" for k, v in skipped.items()), engine)
        return out


def _build(plan: _Plan, extra: dict) -> "InferenceBase":
    """The inference of a plan: its files fetched, its engine made."""
    if extra:
        _check_engine_takes(plan.engine if plan.cls.NEURAL else None, extra)
    files = plan.fetch()
    cls, variant = plan.cls, plan.variant
    if not cls.NEURAL:
        kwargs = dict(variant.inference_kwargs)
        if plan.input_size is not None:
            kwargs["canvas_size"] = plan.input_size
        return cls(**kwargs)

    # Inferences whose ONNX is dynamic-shape declare INPUT_SIZE so the
    # engine reshapes to a concrete (1, 3, H, W) before compile.
    # Multi-head exports (Metric3D V2 → predicted_depth + normals +
    # confidence) declare OUTPUT_NAME so the engine binds to the right
    # output instead of the default first-output index.
    from .engines import make_engine
    opts: dict[str, Any] = {}
    if plan.artifact is not None and plan.artifact["engine"] == "rknn":
        from .model_base import rknn_platform
        opts["input_shape"] = (1, 3, plan.pin_shape[0], plan.pin_shape[1])
        opts["soc"] = rknn_platform()
    elif plan.pin_shape is not None:
        opts["input_shape"] = (1, 3, plan.pin_shape[0], plan.pin_shape[1])
    elif cls.INPUT_SIZE is not None:
        h, w = cls.INPUT_SIZE
        opts["input_shape"] = (1, 3, h, w)
    if cls.OUTPUT_NAME is not None:
        opts["output_name"] = cls.OUTPUT_NAME
    if _mb_engine_kind(plan.engine) in ("mnn", "openvino"):
        # The precision is data (compat.json, model_support): OpenVINO's
        # CPU in FP32 (its ARM default FP16 is out of tolerance), the
        # Intel GPU in FP32 for the models half precision breaks, MNN
        # FP16 where measured within tolerance, or by the owner's decision with the
        # measured distance in compat.json's evidence (rpi5 S 320x192, 2026-12-05).
        from .engines import model_support
        precision = model_support(cls.SLUG, variant.slug, plan.engine,
                                  plan.pin_shape).precision
        if precision:
            opts["precision"] = precision
    if _mb_engine_kind(plan.engine) == "onnx":
        from .engines.model_policy import _variant_size
        from .model_base import graph_fusion_off
        shape = opts.get("input_shape")
        size = tuple(shape[-2:]) if shape else _variant_size(cls.SLUG, variant.slug)
        if graph_fusion_off(cls.SLUG, plan.engine, variant.slug, size):
            opts["graph_fusion"] = False
    opts.update(extra)
    built = make_engine(plan.engine, str(files[0]), **opts)
    try:
        return cls(engine=built, **variant.inference_kwargs)
    except BaseException:
        built.shutdown()             # nobody else holds it
        raise
