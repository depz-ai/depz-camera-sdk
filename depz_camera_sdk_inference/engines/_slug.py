# SPDX-License-Identifier: Apache-2.0
"""An engine slug's two parts: the native library's ``depz_engine_parse_slug``."""
from __future__ import annotations

import json
from typing import Optional

from depz_camera_sdk.errors import DepzError, ErrorCode

from .. import _native

__all__ = ["parse_engine_slug"]


def canonical_slug(slug: str) -> Optional[str]:
    """The canonical form of an engine slug (``engines.json`` ``slug_about``): the kind in lower
    case, the tail in its kind's ``tail_case`` (``openvino-npu`` -> ``openvino-NPU``); None when
    it is not one of a kind the contract knows."""
    from .. import _model_base
    kind, sep, tail = str(slug).partition("-")
    kind = kind.lower()
    spec = next((e for e in _model_base.ENGINES["engines"] if e["kind"] == kind), None)
    if spec is None or (sep and not tail):
        return None
    if not sep:
        return kind
    return f"{kind}-{tail.upper() if spec.get('tail_case') == 'upper' else tail.lower()}"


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
    if slug is not None and not isinstance(slug, str):
        # C takes a text or NULL: any other argument gets the reference's error here (its repr)
        raise DepzError(ErrorCode.INVALID_ARGUMENT,
                        f"engine slug must look like '<kind>' or '<kind>-<device_or_ep>', "
                        f"got {slug!r}", {"engine": str(slug)})
    parts = json.loads(_native.engine_parse_slug(slug))
    return parts["kind"], parts["device_or_ep"]

