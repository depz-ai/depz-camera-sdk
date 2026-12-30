# SPDX-License-Identifier: Apache-2.0
"""The model base's facts that a program's own model and the registry read: the catalog's
source files (:func:`~depz_camera_sdk_inference.variant.onnx_variant` takes a known file's SHA-256,
size and ZIP member from there) and a family's recommendation (``ModelInfo.default_for``).

The binding's subset of the reference's ``model_base``: data reads of the generated catalog
(``_model_base``) only. The support and engine-choice rules (``model_support``, the compat
rule) are the native library's (``depz_model_support``), not carried here."""
from __future__ import annotations

from typing import Optional

from . import _model_base as _db
from .model_file import ModelFile

__all__: list = []          # internal

_SOURCES = {s["slug"]: dict(s, family=f["family"])
            for f in _db.CATALOG["families"] for s in f["sources"]}


def source(slug: str) -> dict:
    """The catalog entry of a source file (``KeyError`` when unknown)."""
    return _SOURCES[slug]


def source_file(slug: str, filename: Optional[str] = None) -> ModelFile:
    """The :class:`ModelFile` of a catalog source, by registry slug."""
    s = _SOURCES[slug]
    return ModelFile(slug=slug, filename=filename or s["file"],
                     sha256=s.get("sha256"), size_bytes=s.get("size_bytes"),
                     archive_member=s.get("archive_member"))


def family_default(family: str) -> "tuple[Optional[str], Optional[str]]":
    """``(default_for, default_variant)`` of a family in ``catalog.json``: ``"stereo"`` /
    ``"mono"`` when it is the recommended model for a source with two eyes / one eye, and
    the variant; ``(None, None)`` otherwise."""
    for f in _db.CATALOG["families"]:
        if f["family"] == family:
            return f.get("default_for"), f.get("default_variant")
    return None, None
