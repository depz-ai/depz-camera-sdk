# SPDX-License-Identifier: Apache-2.0
"""Frame sources (the reference's ``depz_camera_sdk.sources``): a recording
(:class:`MkvSource`) over ``depz_source_*``. The records are the reference's own
(``types.py``, vendored)."""
from __future__ import annotations

from .base import FrameSource
from .camera_source import CameraSource
from .mkv_source import MkvSource

__all__ = ["CameraSource", "FrameSource", "MkvSource"]


# Every public class and function names this public path as its __module__ (_public_path).
from depz_camera_sdk._public_path import publish as _publish  # noqa: E402
_publish(__name__, globals(), __all__)
del _publish
