# SPDX-License-Identifier: Apache-2.0
"""The depth package's records: plain frozen dataclasses, no behaviour, filled from the
C structs. Each is public where its module re-exports it (__module__: its public path)."""
from dataclasses import dataclass

import numpy as np


@dataclass(frozen=True, slots=True)
class StereoPairOutput:
    """What a stereo network returns for one frame when the left-right
    check is on: the ordinary output and the output for the mirrored
    pair (right eye mirrored as "left", left eye mirrored as "right"),
    which is the right eye's disparity map, mirrored. The pipeline
    compares the two and drops the pixels they disagree on."""

    left: np.ndarray
    mirrored: np.ndarray
    tolerance_px: float = 1.0
