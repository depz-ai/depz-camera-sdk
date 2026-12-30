# SPDX-License-Identifier: Apache-2.0
"""The engine rules: the contract's order and its hidden list
(``contracts/models/engines.json``; the shape of a slug: ``_slug.py``)."""
from __future__ import annotations

import platform

from ._slug import parse_engine_slug


_IS_ARM = platform.machine().lower() in (
    "aarch64", "arm64", "armv7l", "armv8l", "arm")


def _order() -> "list[str]":
    """The engines in the contract's fixed order (``contracts/models/
    engines.json`` ``order``; ``order_arm`` on an ARM host)."""
    from .. import model_base as _mb
    return list(_mb._db.ENGINES["order_arm" if _IS_ARM else "order"])


def _hidden() -> "frozenset[str]":
    """Engines never offered (``engines.json`` ``hidden``)."""
    from .. import model_base as _mb
    return frozenset(_mb._db.ENGINES.get("hidden", ()))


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


def _is_hidden(slug: str) -> bool:
    """Whether `slug` is policy-hidden (the contract's ``hidden``).
    OpenVINO multi-device suffixes (``GPU.0``) match on their base name,
    consistent with :func:`_priority_rank`."""
    kind, tail = parse_engine_slug(slug)
    base = tail.split('.')[0]
    return (f"{kind}-{base}" if base else kind) in _hidden()


_SCOPES = ("available", "detected", "full", "hidden")
