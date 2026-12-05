"""The pipeline's stock filter chain (internal: the standard filters are reached by
their slug, ``"filter:<slug>"``)."""
from __future__ import annotations

from .base import Filter
from .cloud_filters import BoundingBoxFilter, StatisticalOutlierFilter
from .depth_filters import EdgeFilter, TemporalEmaFilter, ZClipFilter
from .disparity_filters import ReliabilityFilter, SpeckleFilter

__all__: list = []          # internal: the API is the package's __all__


def default_filter_chain() -> list[Filter]:
    """The pipeline's stock filter chain. Construction order matches
    application order — ``OPERATES_ON`` is the only thing the worker
    looks at when partitioning into the disparity / depth / point-cloud
    domains."""
    return [
        ReliabilityFilter(), SpeckleFilter(),
        ZClipFilter(), EdgeFilter(), TemporalEmaFilter(),
        BoundingBoxFilter(), StatisticalOutlierFilter(),
    ]
