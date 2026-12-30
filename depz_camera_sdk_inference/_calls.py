# SPDX-License-Identifier: Apache-2.0
"""What the client's calls into ``libdepz_inference`` share: the context of the settings in
force and the not-yet-bound refusal."""
from __future__ import annotations

from typing import Optional

from depz_camera_sdk import _context
from depz_camera_sdk.errors import DepzError, ErrorCode

from . import _native
from ._settings import current_inference_settings


def _with_inference_settings(address: "_context.Address") -> "_context.Address":
    s = current_inference_settings()
    _native.configure(address, s.tensorrt_opt_level, s.model_index)
    return address


def context() -> "_context.Address":
    """The address of the base package's context of the settings in force, with the inference
    settings in force put on it (``depz_inference_configure``: the context copies them; a
    model created from then on uses them)."""
    return _with_inference_settings(_context.address())


def context_at_cache_root() -> "_context.Address":
    """The address of a context whose cache root is the SDK's now
    (:func:`depz_camera_sdk.cache_dir.get_cache_dir`, read at the call as the reference's
    engine caches read it). The context of the settings in force when its root is that one;
    else one made for the call."""
    import os
    from pathlib import Path

    from depz_camera_sdk import _native as _base
    from depz_camera_sdk import cache_dir as _cache_dir
    from depz_camera_sdk._settings import current_settings

    root = Path(_cache_dir.get_cache_dir())
    chosen = current_settings().cache_dir
    settings_root = Path(os.path.abspath(chosen)) if chosen else _cache_dir.default_cache_dir()
    if root == settings_root:
        return context()
    return _with_inference_settings(_context.Address(_base.Context.create(cache_dir=str(root))))


def size_args(input_size: "Optional[tuple[int, int]]") -> "tuple[int, int]":
    """``(H, W)`` or None -> the C ABI's ``in_w, in_h`` (0, 0: the variant's own size)."""
    if input_size is None:
        return 0, 0
    h, w = input_size
    return int(w), int(h)


def _not_yet(function: str, needs: str):
    """The binding has no implementation of ``function`` yet; ``needs``: what it waits for."""
    raise DepzError(ErrorCode.NOT_IMPLEMENTED,
                    f"{function} is not in the client binding yet ({needs})",
                    {"function": function, "needs": needs})

