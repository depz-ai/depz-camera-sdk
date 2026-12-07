"""Postprocessor — turns one inference output into the depth stage's maps.

Pure function with explicit dependencies (calibration, filter list,
stream-enabled map) injected at construction. No threading, no
command queue, no source — easy to unit-test in isolation.

Lives outside the depth stage so the stage stays a coordinator
(submit → wait → finish) and the math is testable on synthetic
disparity inputs.
"""

__all__: list = []          # internal: the API is the package's __all__


import dataclasses
from typing import Callable, Optional

import cv2
import numpy as np

from depz_camera_sdk import Stream
from depz_camera_sdk.calibration import Calibration, CanvasLayout
from depz_camera_sdk.calibration.base import DISPARITY_VALID_PX

from .filters import Filter
from .models.base import DepthInferenceBase, StereoPairOutput


class Postprocessor:
    """Maps one raw network output to the depth stage's maps.

    Filter chain: the stage supplies one ordered ``list[Filter]``.
    Filters with ``OPERATES_ON == "disparity"`` run first (on the
    raw model output); then disparity → depth via the calibration;
    then ``OPERATES_ON == "depth"`` filters run on the depth map.

    Thread-safety: instance is owned by one worker thread. Don't share.
    """

    def __init__(self,
                 calibration_provider: Callable[[], Calibration],
                 inference: DepthInferenceBase,
                 filters: list[Filter]) -> None:
        # Calibration is read lazily per call so the postprocessor sees
        # the pipeline's current ``active_calibration`` (initial vs.
        # override). The stage passes a thunk; the postprocessor never
        # holds the calibration ref directly.
        self._cal_provider = calibration_provider
        self._inference = inference
        # Partition once at construction — the OPERATES_ON tag is
        # immutable per filter class, so this is safe to cache.
        self._disparity_filters = [f for f in filters if f.OPERATES_ON == "disparity"]
        self._depth_filters = [f for f in filters if f.OPERATES_ON == "depth"]
        self._cloud_filters = [f for f in filters if f.OPERATES_ON == "point_cloud"]
        # A monocular model's depth map of the last frame, before the filters,
        # with the controls depth_scale / depth_offset it was made with: what
        # DepthStage.fit_depth_scale reads. Replaced whole (one assignment).
        self.last_model_depth: "Optional[tuple[np.ndarray, float, float]]" = None

    def process(self, raw_output: np.ndarray, wanted: "frozenset[Stream]"
                ) -> "Optional[tuple[Optional[np.ndarray], Optional[np.ndarray], Optional[np.ndarray]]]":
        """``(disparity, depth, point_cloud)`` of one model output, each
        ``None`` when it is neither wanted nor needed by a wanted one (the
        disparity of a monocular model: always ``None``). ``None`` when the
        calibration's canvas has not been built yet (the frame is dropped).

        ``raw_output`` is whatever the inference's future returned; the
        inference's ``postprocess`` turns it into a 2D canvas-pixel map.
        """
        calibration = self._cal_provider()
        canvas_layout = calibration._canvas_layout
        if canvas_layout is None:
            return None

        # 1. Inference-specific postprocess (squeeze + crop + cast). A
        # network that ran twice for the left-right check hands back both
        # outputs; the check happens here, on whole canvases.
        if isinstance(raw_output, StereoPairOutput):
            out = _checked_disparity(self._inference, raw_output,
                                     canvas_layout)
        else:
            out = self._inference.postprocess(raw_output, canvas_layout)
        # A model's map is finite and positive, or 0 = no value (contract:
        # porting.md N6a): no engine checks its output, and a NaN / infinity
        # / negative value would reach depth and the cloud on the mono path
        # (the stereo path's depth drops them, its disparity did not).
        out = np.where(np.isfinite(out) & (out > 0), out,
                       np.float32(0.0)).astype(np.float32, copy=False)
        # (getattr: callers may pass their own layout object.)
        shift = getattr(canvas_layout, "right_shift_px", 0)
        if shift and not self._inference.OUTPUTS_DEPTH:
            # The network saw every disparity reduced by the offset.
            out = np.where(out > DISPARITY_VALID_PX,
                           out + np.float32(shift),
                           np.float32(0.0)).astype(np.float32, copy=False)

        want_cloud = Stream.CLOUD in wanted
        disp: Optional[np.ndarray]
        depth: Optional[np.ndarray] = None
        cloud: Optional[np.ndarray] = None

        if self._inference.OUTPUTS_DEPTH:
            # Mono path: inference returns depth directly. Skip
            # disparity filters and the calibration's
            # disparity_to_depth (which would raise on a mono
            # calibration anyway). Run depth filters + cloud as usual.
            disp = None
            depth = out
            view = getattr(calibration, "_view_geometry", None)
            if view is not None and depth.shape == view.mask.shape:
                # a wide-angle camera's view window: no depth where the eye sees nothing
                depth = np.where(view.mask, depth, np.float32(0.0)).astype(np.float32, copy=False)
            self.last_model_depth = (      # (a copy: the packet's map is the caller's)
                out.copy(), float(getattr(self._inference, "depth_scale", 1.0)),
                float(getattr(self._inference, "depth_offset", 0.0)))
            for f in self._depth_filters:
                depth = f.apply(depth)
            if want_cloud:
                cloud = calibration.depth_to_point_cloud(depth)
                for f in self._cloud_filters:
                    cloud = f.apply(cloud)
        else:
            # Stereo path: inference returns disparity. Run disparity
            # filters → calibration disparity_to_depth → depth filters
            # → optional cloud projection + cloud filters.
            disp = out
            for f in self._disparity_filters:
                disp = f.apply(disp)
            if Stream.DEPTH in wanted or want_cloud:
                depth = calibration.disparity_to_depth(disp)
                for f in self._depth_filters:
                    depth = f.apply(depth)
                if want_cloud:
                    cloud = calibration.depth_to_point_cloud(depth)
                    for f in self._cloud_filters:
                        cloud = f.apply(cloud)
        return disp, depth, cloud


def _checked_disparity(inference: DepthInferenceBase,
                       pair: "StereoPairOutput",
                       layout: CanvasLayout) -> np.ndarray:
    """Left-right check: disparity of the valid region with the pixels
    the two passes disagree on set to 0."""
    canvas_h, canvas_w = inference.input_size
    whole = dataclasses.replace(layout, valid_w=canvas_w, valid_h=canvas_h,
                                pad_x=0, pad_y=0)
    left = inference.postprocess(pair.left, whole)
    # The second pass ran on the mirrored pair, so its map is the right
    # eye's disparity, mirrored.
    right = inference.postprocess(pair.mirrored, whole)[:, ::-1]
    keep = left_right_consistent(left, right, pair.tolerance_px)
    left = np.where(keep, left, np.float32(0.0)).astype(np.float32, copy=False)
    y, x = layout.pad_y, layout.pad_x
    return np.ascontiguousarray(
        left[y: y + layout.valid_h, x: x + layout.valid_w])


def left_right_consistent(left: np.ndarray, right: np.ndarray,
                          tolerance_px: float = 1.0) -> np.ndarray:
    """Boolean map: the left-eye disparity agrees with the right eye's.

    ``left[y, x]`` says the pixel is seen ``left[y, x]`` columns further
    left in the right eye; ``right`` is the right eye's own disparity map
    on the same canvas. A pixel passes when the right eye, at that place,
    reports the same disparity within ``tolerance_px``. Pixels whose
    match falls outside the canvas fail."""
    h, w = left.shape
    xs = np.arange(w, dtype=np.float32)[None, :] - left
    ys = np.broadcast_to(np.arange(h, dtype=np.float32)[:, None], (h, w))
    seen = cv2.remap(np.ascontiguousarray(right, dtype=np.float32),
                     np.ascontiguousarray(xs),
                     np.ascontiguousarray(ys), cv2.INTER_LINEAR,
                     borderMode=cv2.BORDER_CONSTANT, borderValue=-1e6)
    return np.abs(seen - left) <= np.float32(tolerance_px)
