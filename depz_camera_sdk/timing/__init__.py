"""Frame timing: when each row of a frame was exposed, on the host clock.

- :mod:`.uvc_meta` - a frame's UVC payload headers (Linux metadata node) summed up;
- :mod:`.clock_sync` - the camera clock on the host clock (lower envelope + line);
- :mod:`.exposure_model` - a camera family's readout and exposure
  (``contracts/camera-timing/timing.json``);
- :mod:`.frame_timer` - all of it per frame of one stream;
- :mod:`.host_clock` - the host clock and UTC.

The public face is :class:`~depz_camera_sdk.FrameTiming` (on every ``RawFrame`` and
``FramePacket``) and :func:`~depz_camera_sdk.host_clock_ns`. The procedure:
``contracts/camera-timing/FORMAT.md``.
"""
from .host_clock import HOST_CLOCK_DOMAIN, host_clock_ns, utc_offset_ns

__all__ = ["HOST_CLOCK_DOMAIN", "host_clock_ns", "utc_offset_ns"]

# Every public class and function names this public path as its __module__ (_public_path).
from depz_camera_sdk._public_path import publish as _publish  # noqa: E402
_publish(__name__, globals(), __all__)
del _publish
