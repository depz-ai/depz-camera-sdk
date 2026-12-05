"""FrameSource family: live camera + MKV file replay."""

from .base import FrameSource
from .camera_source import CameraSource
from .mkv_source import MkvSource

__all__ = ["FrameSource", "CameraSource", "MkvSource"]

# Every public class and function names this public path as its __module__ (_public_path).
from depz_camera_sdk._public_path import publish as _publish  # noqa: E402
_publish(__name__, globals(), __all__)
del _publish
