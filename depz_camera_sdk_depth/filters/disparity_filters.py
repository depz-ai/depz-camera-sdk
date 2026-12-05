"""Disparity-domain filters: Reliability, Speckle.

Run on the raw disparity map produced by the model, before
disparity → depth projection. Stateless — :meth:`Filter.reset` is
the inherited no-op.
"""

__all__: list = []          # internal: the API is the package's __all__


import cv2
import numpy as np

from .base import (
    BoolControl, DisparityFilter, FilterContext, FloatControl, IntControl,
)


# ── Reliability ───────────────────────────────────────────────────────

class ReliabilityFilter(DisparityFilter):
    """Drops the pixels a stereo network could not have measured.

    Two cases, both decided from the geometry alone (no extra inference):

    * **No match in view** (``no_match``). A left-eye pixel in column
      ``x`` with disparity ``d`` has its match ``d`` columns to the left
      in the right eye. When that is outside what the model was shown,
      the value is a guess from the surroundings. On Middlebury crops
      this removes a third to two thirds of all wrong pixels at the cost
      of well under 0.1 % of the correct ones whose match was in view.
    * **At the edge of the model's range** (``range_margin``). A network
      outputs disparities up to a fixed ceiling; anything nearer comes
      out as a wrong value, usually close to the ceiling. Pixels within
      ``range_margin`` of the ceiling are dropped — and, when the
      pipeline runs with a disparity offset, pixels within the margin of
      the floor too. With 8 px this catches about half of the
      too-near pixels of Lite Any Stereo and three quarters of
      C-Fast-FoundationStereo's; the rest look like ordinary depth and
      cannot be told apart in one pass.

    Dropped pixels become 0 (= no depth), like every filter here.
    """

    SLUG = "reliability"
    LABEL = "Unreliable pixels (no match / out of range)"

    enabled = BoolControl(default=False, label="Enable")
    no_match = BoolControl(default=True, label="Drop pixels with no match in view")
    range_margin = FloatControl(default=8.0, min=0.0, max=64.0,
                                step=1.0, label="Range margin", unit="px")

    def __init__(self) -> None:
        super().__init__()
        self._context = FilterContext()
        self._limit: "np.ndarray | None" = None      # per-column max disparity

    def set_context(self, context: FilterContext) -> None:
        self._context = context
        self._limit = None

    def reset(self) -> None:
        self._limit = None

    def apply(self, frame: np.ndarray) -> np.ndarray:
        if not self.enabled:
            return frame
        ctx = self._context
        drop = None
        if self.no_match:
            w = frame.shape[1]
            if self._limit is None or self._limit.shape[0] != w:
                self._limit = (np.arange(w, dtype=np.float32)
                               + np.float32(ctx.left_room_px))
            drop = frame > self._limit[None, :]
        margin = float(self.range_margin)
        if margin > 0:
            if ctx.disparity_ceiling_px is not None:
                high = frame >= np.float32(ctx.disparity_ceiling_px - margin)
                drop = high if drop is None else (drop | high)
            if ctx.disparity_floor_px > 0:
                low = frame <= np.float32(ctx.disparity_floor_px + margin)
                drop = low if drop is None else (drop | low)
        if drop is None:
            return frame
        out = frame.copy()
        out[drop] = np.float32(0.0)
        return out


# ── Speckle ───────────────────────────────────────────────────────────

# filterSpeckles requires int16; we scale float disparity by 16 (4
# fractional bits) for the round-trip — matches OpenCV StereoBM
# convention.
_SPECKLE_SCALE = 16


class SpeckleFilter(DisparityFilter):
    """OpenCV's filterSpeckles — drops tiny disconnected components.

    `max_size` is the largest island (in pixels) that gets zeroed.
    `max_diff` is the connectivity threshold in disparity units.
    """

    SLUG = "speckle"
    LABEL = "Speckle (disparity)"

    # Controls declared once as typed descriptors. Reading e.g.
    # ``self.max_size`` is typed (int) and read-only; ControlOwner seeds
    # the defaults and collects these into the catalog.
    enabled = BoolControl(default=False, label="Enable")
    max_size = IntControl(default=50, min=1, max=2000, step=1,
                       label="Max island size", unit="px")
    max_diff = FloatControl(default=1.0, min=0.0, max=10.0, step=0.1,
                         label="Max neighbor Δ", unit="disp")

    def apply(self, frame: np.ndarray) -> np.ndarray:
        if not self.enabled:
            return frame
        scale = _SPECKLE_SCALE
        scaled = np.clip(frame * scale, -32767, 32767).astype(np.int16)
        cv2.filterSpeckles(
            scaled, 0, self.max_size, int(round(self.max_diff * scale)),
        )
        out = frame.copy()
        out[scaled == 0] = np.float32(0.0)
        return out
