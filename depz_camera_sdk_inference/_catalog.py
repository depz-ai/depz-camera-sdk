# SPDX-License-Identifier: Apache-2.0
"""The model catalog of the native library (``depz_model_count`` / ``_at`` /
``_variant_at``): :func:`list_models`."""
from __future__ import annotations

from . import _calls, _native
from ._records import ModelInfo, ModelVariantInfo

__all__ = ["list_models"]


def list_models() -> "list[ModelInfo]":
    """Every model the SDK can build (:func:`~depz_camera_sdk_inference.build_inference`),
    sorted by slug: the registered inference classes, the catalog's and a
    program's own (:func:`register_inference`). Pure: nothing is
    downloaded."""
    from ._extensions import own_model_infos
    out = native_models()
    out.extend(own_model_infos(m.slug for m in out))
    return sorted(out, key=lambda m: m.slug)


def native_models() -> "list[ModelInfo]":
    """The catalog's models alone: what the library can build."""
    out = []
    for d in _native.list_models(_calls.context()):
        variants = tuple(ModelVariantInfo(**v) for v in d.pop("variants"))
        out.append(ModelInfo(variants=variants, **d))
    return out
