# SPDX-License-Identifier: Apache-2.0
"""The depth filters, the client: the reference's :class:`Filter` ABC and its three kinds
(``base.py``, the reference's own file) for a program's own filters.

The standard filters (reliability, speckle, zclip, edge, temporal_ema, bbox, stat_outlier) run
natively in the depth stage (depz/depth.h ``depz_filter_*``) and are reached by slug: the
pipeline's controls ``"filter:<slug>"`` and ``Pipeline.info().filters``. Their classes and
``default_filter_chain`` are internal in the reference too (R11-D1).
"""

from .base import Control, DepthFilter, DisparityFilter, Filter, FilterContext, PointCloudFilter

__all__ = [
    "Filter", "FilterContext", "Control",
    "DisparityFilter", "DepthFilter", "PointCloudFilter",
]


# Every public class and function names this public path as its __module__ (_public_path).
from depz_camera_sdk._public_path import publish as _publish  # noqa: E402
_publish(__name__, globals(), __all__)
del _publish
