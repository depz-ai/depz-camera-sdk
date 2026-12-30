# SPDX-License-Identifier: Apache-2.0
"""The view window of a wide-angle camera (the reference's
``depz_camera_sdk.calibration.view``: :class:`ViewGeometry`) over the C ABI's
``depz/base/view.h``: a frame's window (``depz_frame_view``, its mask and outline), a
calibration canvas's (``depz_calibration_view``, ``_mask``, ``_outline``)
and the window's formulas (``depz_view_pixel_to_ray``, ``depz_view_ray_to_pixel``,
``depz_view_disparity_to_range``)."""
from __future__ import annotations

import math
from dataclasses import dataclass, field
from typing import Optional

import numpy as np

from .. import _native
from ..errors import DepzError, ErrorCode
from ._view_defaults import VIEW

EDGE_ACCURACY_WARN = float(VIEW["edge_accuracy_warn"])
PROJECTION_CHOICES: "tuple[str, ...]" = tuple(VIEW["controls"]["projection"]["values"])


@dataclass(frozen=True)
class ViewRequest:
    """What the user asks for (the pipeline's ``view`` scope): the window's
    size and direction and the projection (``"auto"`` or one of
    :data:`PROJECTION_CHOICES`). The reference's, field for field; the library
    solves the window (``depz_canvas_options_t.view_*``)."""

    coverage: float = float(VIEW["controls"]["coverage"]["default"])
    azimuth_deg: float = float(VIEW["controls"]["azimuth_deg"]["default"])
    elevation_deg: float = float(VIEW["controls"]["elevation_deg"]["default"])
    projection: str = str(VIEW["controls"]["projection"]["default"])

    def __post_init__(self) -> None:
        for name in ("coverage", "azimuth_deg", "elevation_deg"):
            v = float(getattr(self, name))
            if not math.isfinite(v):
                raise DepzError(ErrorCode.INVALID_ARGUMENT, f"view {name} must be a number")
            object.__setattr__(self, name, v)
        if self.projection not in PROJECTION_CHOICES:
            raise DepzError(ErrorCode.INVALID_ARGUMENT,
                            f"view projection must be one of {', '.join(PROJECTION_CHOICES)}, "
                            f"got {self.projection!r}")
        object.__setattr__(self, "coverage", min(1.0, max(0.0, self.coverage)))


class Window:
    """A solved view window: its projection, canvas size, centre angles
    (radians) and angular pitch at the centre (radians per pixel). The
    formulas are the native library's."""

    __slots__ = ("projection", "stereo", "width", "height", "theta0", "phi0", "pitch", "coverage",
                 "h_rad", "v_rad", "frame_width", "frame_height", "x0", "y0")

    def __init__(self, d: dict):
        for k in self.__slots__:
            setattr(self, k, d[k])

    @property
    def cx(self) -> float:
        """The window centre's column on the canvas (a region's canvas: its pixels of the whole
        window from x0 on)."""
        return (self.frame_width - 1) / 2.0 - self.x0

    @property
    def cy(self) -> float:
        """The window centre's row on the canvas."""
        return (self.frame_height - 1) / 2.0 - self.y0

    def axes(self) -> np.ndarray:
        """Rows: the window frame's x, y, z axes in the camera / rectified frame (the
        reference's). Stereo: x stays the baseline, z = (0, -sin phi0, cos phi0). Mono: z the
        centre ray, x along d(ray)/d(theta), y = z x x. A plane's depth is along z."""
        st, ct = math.sin(self.theta0), math.cos(self.theta0)
        sp, cp = math.sin(self.phi0), math.cos(self.phi0)
        if self.stereo:
            return np.array([[1.0, 0.0, 0.0], [0.0, cp, sp], [0.0, -sp, cp]])
        z = np.array([st, -sp * ct, cp * ct])
        x = np.array([ct, sp * st, -cp * st])
        return np.stack([x, np.cross(z, x), z])

    def to_dict(self) -> dict:
        return {k: getattr(self, k) for k in self.__slots__}

    def __repr__(self) -> str:
        return f"Window({self.to_dict()!r})"


def _flat(a) -> "tuple[np.ndarray, tuple]":
    arr = np.asarray(a, dtype=np.float64)
    return np.ascontiguousarray(arr.reshape(-1)), arr.shape


@dataclass(frozen=True, eq=False)
class ViewGeometry:
    """The view window of a packet (:attr:`~depz_camera_sdk.FramePacket.view`)
    on a wide-angle camera: which part of the lens's field the rectified
    images, the disparity, the depth and the point cloud cover, and how
    their pixels map to directions. ``None`` on a pinhole calibration
    (no window: its region of interest is a part of its rectified frame).

    Directions are rays of the **camera frame**, which the window does not
    move: for a stereo pair its rectified frame (the left camera's centre,
    X along the baseline towards the right camera, Y down, Z forward), for a
    mono camera the camera's own frame. The point cloud is in the same frame
    (the right eye's centre for a mono model on the right eye)."""

    projection: str
    """``"plane"``, ``"cylinder"``, ``"sphere"`` (stereo) or ``"plane"``,
    ``"stereographic"`` (mono): what the canvas is."""
    azimuth_deg: float
    """The window centre's azimuth, degrees (towards +X; a stereo window's
    is kept within ±``max_azimuth_stereo_deg``)."""
    elevation_deg: float
    """The window centre's elevation, degrees (a turn about X; up is +)."""
    coverage: float
    """The size asked for: 0 the smallest window, 1 the lens's whole common field."""
    width: int
    """Canvas width, pixels."""
    height: int
    """Canvas height, pixels."""
    h_fov_deg: float
    """The window's angle across, through its centre, degrees."""
    v_fov_deg: float
    """The window's angle up-down, through its centre, degrees."""
    d_fov_deg: float
    """``sqrt(H² + V²)``, degrees: the size the coverage is linear in."""
    px_per_deg: float
    """Canvas pixels per degree at the window centre (both axes)."""
    lens_px_per_deg: float
    """The left eye's raw pixels per degree in the same direction: above
    :attr:`px_per_deg` the window magnifies beyond what the sensor resolves."""
    valid_fraction: float
    """The share of the window's pixels that every eye sees (:attr:`mask`)."""
    edge_accuracy: Optional[float]
    """Stereo: the depth accuracy at the window's worst seen pixel as a share
    of the accuracy straight ahead (cos of the angle off the plane across the
    baseline); ``None`` for a mono camera."""
    depth_kind: str
    """``"z"``: the depth is the distance along the window's axis (a plane);
    ``"range"``: the distance from the eye's centre along the pixel's ray."""
    is_stereo: bool
    baseline_m: float
    """The baseline, metres (NaN for a mono camera)."""
    right_shift_px: int
    """The disparity offset the right eye's window was moved by (0 without)."""
    mask: np.ndarray = field(repr=False)
    """``(height, width)`` bool: the pixels every eye sees; no depth outside."""
    window: Window = field(repr=False)
    outline_left_px: np.ndarray = field(repr=False)
    """The window's border in the raw left eye, ``(N, 2)`` pixels (x, y),
    NaN where the eye does not see it: what a mini map draws."""
    eye_size: "tuple[int, int]" = (0, 0)
    """``(width, height)`` of the raw eye the outline is in."""
    azimuth_range_deg: "tuple[float, float]" = (-180.0, 180.0)
    """The azimuths the window's centre can be turned to, ``(lowest, highest)`` degrees:
    the lens's common field at elevation 0 (a stereo pair's within
    ±``max_azimuth_stereo_deg``). What an Azimuth slider spans."""
    elevation_range_deg: "tuple[float, float]" = (-180.0, 180.0)
    """The elevations the window's centre can be turned to, ``(lowest, highest)``
    degrees: the lens's common field at azimuth 0. What an Elevation slider spans."""
    model_reach_deg: Optional[float] = None
    """The smallest off-axis angle (degrees, over the eyes) at which a lens model of the
    calibration turns back (maps further directions to pixels nearer the centre: a fit
    extrapolated past the corners its calibration saw); None when none does within 179.5°.
    The calibration formats do not hold the field the calibration's corners covered: this is
    what can be told from the model alone."""
    past_model_reach: bool = False
    """The window shows directions past :attr:`model_reach_deg` in that eye: its picture there
    is not mapped by the lens model (a viewer warns)."""

    @classmethod
    def _of_record(cls, d: dict) -> "ViewGeometry":
        """From ``_native.frame_view``'s record."""
        d = dict(d)
        d["mask"] = np.asarray(d["mask"]).astype(bool)
        d["window"] = Window(d["window"])
        d["eye_size"] = tuple(d["eye_size"])
        d["azimuth_range_deg"] = tuple(d["azimuth_range_deg"])
        d["elevation_range_deg"] = tuple(d["elevation_range_deg"])
        return cls(**d)

    def _native_window(self) -> dict:
        w = self.window.to_dict()
        w["baseline_m"] = float(self.baseline_m)
        return w

    @property
    def edge_warning(self) -> bool:
        """The edge accuracy is below ``edge_accuracy_warn`` of ``contracts/view/view.json``."""
        return self.edge_accuracy is not None and self.edge_accuracy < EDGE_ACCURACY_WARN

    def pixel_to_ray(self, u, v) -> np.ndarray:
        """Unit rays ``(..., 3)`` of canvas pixels ``(u, v)`` (any shape,
        broadcast; pixel centres at whole numbers), camera frame."""
        uu, vv = np.broadcast_arrays(np.asarray(u, dtype=np.float64), np.asarray(v, dtype=np.float64))
        fu, shape = _flat(uu)
        fv, _ = _flat(vv)
        return np.asarray(_native.view_pixel_to_ray(self._native_window(), fu, fv)).reshape(*shape, 3)

    def ray_to_pixel(self, rays) -> "tuple[np.ndarray, np.ndarray]":
        """Canvas pixels ``(u, v)`` of rays ``(..., 3)`` of the camera frame;
        NaN where the window's projection does not reach them (they may lie
        outside the canvas: check ``0 ≤ u < width``)."""
        r = np.asarray(rays, dtype=np.float64)
        shape = r.shape[:-1]
        r = np.ascontiguousarray(r.reshape(-1, 3))
        u, v = _native.view_ray_to_pixel(self._native_window(), np.ascontiguousarray(r[:, 0]),
                                         np.ascontiguousarray(r[:, 1]), np.ascontiguousarray(r[:, 2]))
        return np.asarray(u).reshape(shape), np.asarray(v).reshape(shape)

    def disparity_to_range(self, disparity, u, v) -> np.ndarray:
        """Range in metres from the left eye's centre along the ray of pixel
        ``(u, v)`` for a disparity in canvas pixels (the true one); NaN where
        there is none. Stereo only."""
        dd, uu, vv = np.broadcast_arrays(np.asarray(disparity, dtype=np.float64),
                                         np.asarray(u, dtype=np.float64), np.asarray(v, dtype=np.float64))
        fd, shape = _flat(dd)
        fu, _ = _flat(uu)
        fv, _ = _flat(vv)
        return np.asarray(_native.view_disparity_to_range(self._native_window(), fd, fu, fv)).reshape(shape)

    def to_dict(self) -> dict:
        """Plain numbers (no mask): what a viewer gets."""
        out = {k: getattr(self, k) for k in (
            "projection", "azimuth_deg", "elevation_deg", "coverage", "width", "height", "h_fov_deg",
            "v_fov_deg", "d_fov_deg", "px_per_deg", "lens_px_per_deg", "valid_fraction",
            "edge_accuracy", "depth_kind", "is_stereo", "right_shift_px", "baseline_m")}
        for k, v in out.items():                      # JSON: no NaN
            if isinstance(v, float) and not math.isfinite(v):
                out[k] = None
        out["edge_warning"] = self.edge_warning
        out["window"] = self.window.to_dict()
        out["eye_size"] = list(self.eye_size)
        out["azimuth_range_deg"] = [float(x) for x in self.azimuth_range_deg]
        out["elevation_range_deg"] = [float(x) for x in self.elevation_range_deg]
        out["model_reach_deg"] = self.model_reach_deg
        out["past_model_reach"] = bool(self.past_model_reach)
        out["outline_left_px"] = [[None if not math.isfinite(c) else round(float(c), 2) for c in p]
                                  for p in self.outline_left_px]
        return out
