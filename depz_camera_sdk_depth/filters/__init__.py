"""Depth/disparity/cloud post-processing filters: the :class:`Filter` ABC
and its three kinds, for a program's own filters. Each filter is
self-describing (declares its own parameters via :class:`Control`) so the
UI can build itself from server introspection without hardcoding any
filter controls.

The standard filters run in the depth stage in this order and are reached
by their slug only: the pipeline's controls ``"filter:<slug>"`` and
``Pipeline.info().filters`` (the native library's ``depz_filter_*``).
Their classes are internal (``disparity_filters``, ``depth_filters``,
``cloud_filters``, the chain ``_chain``). The pipeline applies all
``OPERATES_ON="disparity"`` filters before depth conversion, then all
``OPERATES_ON="depth"`` filters after, then all ``OPERATES_ON="point_cloud"``
filters after the depth → cloud projection:

  1. ``reliability``, ``speckle`` — disparity, stateless
  2. ``disparity → depth``        (calibration step, lives outside this module)
  3. ``zclip``                    — depth, stateless
  4. ``edge``                     — depth, scratch buffers
  5. ``temporal_ema``             — depth, holds prev-frame state
  6. ``depth → point_cloud``      (calibration step, lives outside this module)
  7. ``bbox``                     — point_cloud, stateless
  8. ``stat_outlier``             — point_cloud, stateless
"""

from .base import (
    DepthFilter, DisparityFilter, Filter, FilterContext, Control,
    PointCloudFilter,
)

__all__ = [
    "Filter", "FilterContext", "Control",
    "DisparityFilter", "DepthFilter", "PointCloudFilter",
]

# Every public class and function names this public path as its __module__ (_public_path).
from depz_camera_sdk._public_path import publish as _publish  # noqa: E402
_publish(__name__, globals(), __all__)
del _publish
