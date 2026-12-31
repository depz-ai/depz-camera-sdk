# SPDX-License-Identifier: Apache-2.0
"""The three ready sets of the SDK's automatic exposure (the reference's constants of the same
names; depz.hpp has them for C++)."""
from __future__ import annotations

__all__: list = []          # internal: the API is the package's __all__

EXPOSURE_LOW_NOISE: "dict[str, float]" = {
    "auto_exposure": 3, "exposure_min_ms": 0, "exposure_max_ms": 0, "gain_min": 0, "gain_max": 95,
    "exposure_priority": 0}
"""Automatic exposure for the cleanest picture, the defaults: exposure first, as long as the frame
allows, then gain. ``pipeline.controls("camera").set_many(EXPOSURE_LOW_NOISE)``."""

EXPOSURE_LOW_BLUR: "dict[str, float]" = {**EXPOSURE_LOW_NOISE, "exposure_max_ms": 10, "exposure_priority": 1}
"""Automatic exposure for motion - SLAM, robots, a camera in the hand: gain first, and no exposure
longer than one half period of the mains (10 ms at 50 Hz, 8.3 ms at 60 Hz), the shortest that has no
bands under lamps. Where there are no lamps, or bands do not matter, less blur still is one more
``set("exposure_max_ms", 5)``. It only sets these values: change any of them afterwards."""

EXPOSURE_LOW_LIGHT: "dict[str, float]" = {**EXPOSURE_LOW_NOISE, "exposure_max_ms": 80}
"""Automatic exposure for dark rooms and a camera that stands still: as :data:`EXPOSURE_LOW_NOISE`,
with the longest exposure the camera has (about 60 ms at 50 Hz mains, 50 ms at 60 Hz). That is longer
than a frame: in the dark there are fewer frames per second."""
