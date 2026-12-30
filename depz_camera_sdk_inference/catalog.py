# SPDX-License-Identifier: Apache-2.0
"""The model catalog as data: ``contracts/models.json``, the source.

A family's identity and its variants (slug, label, input size, the files to
download, the constructor arguments, the selector's metadata) are written in
the contract by hand; the SDK reads its generated copy (``_model_base.MODELS``,
``scripts/export_contracts.py``). A model class registered under a family's
slug takes its variants from here (:meth:`InferenceBase._variants`) and
keeps only its code. A program's own model, outside the catalog, declares its
variants in code (override ``_variants``).
"""
from __future__ import annotations

__all__: list = []          # internal: the API is the package's __all__


import copy
from typing import Optional

from . import _model_base as _db
from .model_file import ModelFile
from .variant import InferenceVariant


def _families() -> "dict[str, dict]":
    return {f["slug"]: f for f in _db.MODELS["families"]}


def family(slug: str) -> Optional[dict]:
    """The catalog entry of a model family (a copy), or None for a model the
    catalog does not list (a program's own)."""
    f = _families().get(slug)
    return copy.deepcopy(f) if f is not None else None


def family_slugs() -> "tuple[str, ...]":
    """Every family of the catalog, in its order."""
    return tuple(f["slug"] for f in _db.MODELS["families"])


def _tuples(value):
    """JSON lists back into the tuples the constructors take (``canvas_size``)."""
    if isinstance(value, list):
        return tuple(_tuples(v) for v in value)
    if isinstance(value, dict):
        return {k: _tuples(v) for k, v in value.items()}
    return value


def variants(slug: str) -> "tuple[InferenceVariant, ...]":
    """The variants of a catalog family, in the catalog's order, without the
    inference slug (:meth:`InferenceBase.variants` binds it); ``()`` for
    a family the catalog does not list."""
    f = _families().get(slug)
    if f is None:
        return ()
    out = []
    for v in f["variants"]:
        out.append(InferenceVariant(
            slug=v["slug"],
            label=v["label"],
            files_to_download=tuple(
                ModelFile(slug=m["slug"], filename=m["filename"], sha256=m["sha256"],
                          size_bytes=m["size_bytes"], archive_member=m["archive_member"])
                for m in v["files"]),
            input_size=(int(v["input_size"][0]), int(v["input_size"][1]))
            if v["input_size"] else None,
            inference_kwargs={k: _tuples(x) for k, x in v["inference_kwargs"].items()},
            configurations=copy.deepcopy(v["configurations"]),
        ))
    return tuple(out)
