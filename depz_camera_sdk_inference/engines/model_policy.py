# SPDX-License-Identifier: Apache-2.0
"""The model policy's public part on the client: :func:`default_model`, the native
library's (``depz_model_default``)."""
from __future__ import annotations

from typing import Optional

from .. import _calls, _native

__all__ = ["default_model"]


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
    layers on the board's CPU (``artifacts.json`` ``cpu_ops``: not offered).
    On a CPU board of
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
    return _native.default_model(_calls.context(), engine_slug, bool(mono))

