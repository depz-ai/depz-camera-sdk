# SPDX-License-Identifier: Apache-2.0
"""The model catalog (:func:`list_models` → :class:`ModelInfo`), the
inference registry behind it and the cache-root helper.

:data:`_INFERENCE_REGISTRY` — slug → concrete :class:`InferenceBase`
subclass. Populated by ``@register_inference("slug")`` decorators on
the model modules of the packages that bring models (the depth package's
``depz_camera_sdk_depth.models``, through the entry points below) and on a
program's own. Each inference declares its own catalog
(:meth:`~InferenceBase._variants`, :attr:`LABEL`, :attr:`NEURAL`,
:attr:`MONO`) as classmethods / class attributes.

Re-registration of the *same class object* is a no-op (notebook
hot-reload); re-registering a *different* class under an
already-claimed slug raises so the operator notices the collision.
"""

__all__: list = []          # internal: the API is the package's __all__


import logging
import threading
from pathlib import Path
from typing import Optional, Type

from depz_camera_sdk.errors import DepzError, ErrorCode
from .base import InferenceBase
from ._records import ModelVariantInfo, ModelInfo  # noqa: F401  (the records: _records.py)

_LOGGER = logging.getLogger("depz_camera_sdk_inference.registry")

_INFERENCE_REGISTRY: dict[str, Type[InferenceBase]] = {}


# ── Model providers: other packages' model classes ─────────────────────
#
# A package that brings model classes (the depth package) names a module in
# the entry-point group below; importing it registers its classes
# (@register_inference). The group is read once per process, the first time
# the registry is asked (a lookup, the catalog), never at import: this package
# names no provider. A provider that fails to load is logged once and kept in
# provider_errors(); the others load.

ENTRY_POINT_GROUP = "depz_camera_sdk_inference.models"
_providers_lock = threading.RLock()
_providers_loaded = False          # set when every provider has loaded (the fast path reads it)
_providers_loading = False         # inside the lock: a provider asking the registry while it loads
PROVIDER_SCANS = 0                  # importlib.metadata scans so far (tests count them)
_PROVIDER_ERRORS: "list[DepzError]" = []


def _load_providers() -> None:
    """Import every module of :data:`ENTRY_POINT_GROUP` (once per process).

    Another thread asking meanwhile waits on the lock until all have loaded
    (it never sees a partial registry); the loading thread itself, re-entering
    from a provider's import, gets what is registered so far."""
    if _providers_loaded:
        return
    with _providers_lock:
        if _providers_loaded or _providers_loading:
            return
        _load_providers_locked()


def _load_providers_locked() -> None:
    global _providers_loaded, _providers_loading, PROVIDER_SCANS
    _providers_loading = True
    try:
        PROVIDER_SCANS += 1
        from importlib.metadata import entry_points
        try:
            found = list(entry_points(group=ENTRY_POINT_GROUP))
        except Exception as e:      # broken metadata of some distribution
            found = []
            _PROVIDER_ERRORS.append(DepzError(
                ErrorCode.UNAVAILABLE, f"the model providers could not be listed: {e}",
                {"group": ENTRY_POINT_GROUP}))
            _LOGGER.warning("model providers not listed (%s): %s", ErrorCode.UNAVAILABLE.value, e)
        for ep in sorted(found, key=lambda e: e.name):
            try:
                ep.load()
            except Exception as e:
                err = DepzError(ErrorCode.UNAVAILABLE,
                                f"the model provider {ep.name!r} ({ep.value}) failed to load: {e}",
                                {"group": ENTRY_POINT_GROUP, "provider": ep.name, "module": ep.value})
                _PROVIDER_ERRORS.append(err)
                _LOGGER.warning("model provider %s (%s) not loaded (%s): %s",
                                ep.name, ep.value, err.code.value, e)
    finally:
        _providers_loaded = True
        _providers_loading = False


def provider_errors() -> "tuple[DepzError, ...]":
    """The model providers that failed to load (each a ``DepzError`` with the code
    ``unavailable``, the provider in its details); empty when all loaded."""
    _load_providers()
    return tuple(_PROVIDER_ERRORS)


def register_inference(slug: str):
    """Decorator: register a concrete :class:`InferenceBase`
    subclass under ``slug`` and set its :attr:`SLUG`. Nothing is
    changed on the class if registration is refused."""
    def _wrap(cls: Type[InferenceBase]) -> Type[InferenceBase]:
        if not issubclass(cls, InferenceBase):
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                f"{cls.__name__} must inherit from InferenceBase "
                f"to register")
        if "variants" in vars(cls):
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                f"{cls.__name__} overrides variants(); declare the "
                f"catalog in _variants() instead — variants() is the "
                f"base-class method that binds the inference slug")
        existing = _INFERENCE_REGISTRY.get(slug)
        if existing is not None and existing is not cls:
            raise DepzError(
                ErrorCode.INVALID_ARGUMENT,
                f"inference {slug!r} already registered to "
                f"{existing.__module__}.{existing.__name__}",
                {"inference": slug,
                 "registered": f"{existing.__module__}.{existing.__name__}"})
        cls.SLUG = slug
        _INFERENCE_REGISTRY[slug] = cls
        return cls
    return _wrap


def _registered() -> tuple[Type[InferenceBase], ...]:
    """Every registered inference class, sorted by slug (internal: the
    public catalog is :func:`list_models`)."""
    _load_providers()
    return tuple(_INFERENCE_REGISTRY[s] for s in sorted(_INFERENCE_REGISTRY))


def get_inference(slug: str) -> Type[InferenceBase]:
    """The registered inference class of a model slug (the extension
    surface: its variants, controls and class facts). An unknown slug
    raises ``DepzError`` with the code ``not_found``."""
    _load_providers()
    inf = _INFERENCE_REGISTRY.get(slug)
    if inf is None:
        raise DepzError(
            ErrorCode.NOT_FOUND,
            f"unknown model {slug!r}; available: "
            f"{tuple(sorted(_INFERENCE_REGISTRY))}",
            {"model": slug, "available": sorted(_INFERENCE_REGISTRY)})
    return inf


# ──────────────────────── The catalog ────────────────────────────────


def _float_or_none(value) -> "Optional[float]":
    return float(value) if value is not None else None


def model_info(cls: Type[InferenceBase]) -> ModelInfo:
    """The :class:`ModelInfo` of a registered inference class: the catalog's
    facts (``contracts/models.json``) for a family it lists; a program's own
    model's, from its class (``MAX_DISPARITY_PX``,
    ``DISPARITY_OFFSET_VERIFIED``, a control ``consistency_check``,
    ``DEPTH_OUTPUT``)."""
    from .catalog import family
    from .model_base import family_default
    variants = cls.variants()
    meta = (variants[0].configurations.get("selector_meta") or {}) if variants else {}
    default_for, default_variant = family_default(cls.SLUG)
    entry = family(cls.SLUG)
    if entry is not None:
        max_disparity = entry["max_disparity_px"]
        offset_verified = entry["disparity_offset_verified"]
        consistency = entry["consistency_check"]
        depth_output = entry["depth_output"]
    else:
        max_disparity = getattr(cls, "MAX_DISPARITY_PX", None)
        offset_verified = getattr(cls, "DISPARITY_OFFSET_VERIFIED", False)
        consistency = any(getattr(c, "name", None) == "consistency_check"
                          for c in getattr(cls, "_CONTROL_SPECS", ()))
        depth_output = getattr(cls, "DEPTH_OUTPUT", "metric")
    return ModelInfo(
        slug=cls.SLUG, label=cls.LABEL, neural=bool(cls.NEURAL),
        mono=bool(cls.MONO),
        # (a depth model's fact, read where there is one: a model of another
        # kind gives no depth)
        outputs_depth=bool(getattr(cls, "OUTPUTS_DEPTH", False)),
        licence=meta.get("license") or None,
        licence_url=meta.get("license_url") or None,
        default_for=default_for, default_variant=default_variant,
        variants=tuple(ModelVariantInfo(
            slug=v.slug, label=v.label,
            input_size=(int(v.input_size[0]), int(v.input_size[1]))
            if v.input_size else None,
            disparity_error_px=_float_or_none(
                (v.configurations.get("selector_meta") or {}).get("disparity_error_px")))
            for v in variants),
        max_disparity_px=_float_or_none(max_disparity),
        disparity_offset_verified=bool(offset_verified),
        consistency_check=bool(consistency),
        depth_output=str(depth_output))


def list_models() -> "list[ModelInfo]":
    """Every model the SDK can build (:func:`~depz_camera_sdk_inference.build_inference`),
    sorted by slug: the registered inference classes, the catalog's and a
    program's own (:func:`register_inference`). Pure: nothing is
    downloaded."""
    return [model_info(cls) for cls in _registered()]


# ──────────────────────── Cache root ─────────────────────────────────


def cache_root() -> Path:
    """Root directory of the downloaded-model cache: ``models/`` under
    the SDK-wide cache root (:func:`depz_camera_sdk.get_cache_dir`), so
    one :attr:`depz_camera_sdk.Settings.cache_dir` call moves everything.
    Created lazily by :meth:`InferenceVariant.resolve_files` when the
    first variant lands."""
    from depz_camera_sdk.cache_dir import get_cache_dir
    return get_cache_dir() / "models"
