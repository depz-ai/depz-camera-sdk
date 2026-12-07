"""The Kannala-Brandt fisheye model (OpenCV's ``cv2.fisheye``, "KB4"), in numpy.

J. Kannala, S. S. Brandt, "A Generic Camera Model and Calibration Method for
Conventional, Wide-Angle, and Fish-Eye Lenses", IEEE PAMI 28(8), 2006; OpenCV's
four-coefficient form. Eight parameters ``[fx, fy, cx, cy, k1, k2, k3, k4]``
(no skew: the SDK's calibrations have none). A point ``(x, y, z)`` of the
camera's frame (x right, y down, z forward; any length)::

    θ = atan2(√(x² + y²), z)                      (the angle from the optical axis)
    θd = θ (1 + k1 θ² + k2 θ⁴ + k3 θ⁶ + k4 θ⁸)
    u = fx θd x / √(x² + y²) + cx                 v = fy θd y / √(x² + y²) + cy

Unlike ``cv2.fisheye.projectPoints`` (which takes θ = atan(r / z) and so covers
only z > 0), θ runs up to 180°: a lens over 180° is held. The model covers a
ray while θd still grows with θ, up to :func:`theta_max` (beyond it pixels
repeat); in front of the camera the numbers are OpenCV's (to 1e-12 px).

The one implementation of the model in the SDK and its tools: the runtime's
view-window rectification (``calibration/opencv_fisheye.py``: its coverage), the
recalibration's rays (``recalibration/sphere.py``) and the calibration
solver (``depz_camera_tools.calibrate.lensmodels``: :func:`project_jacobians`).
The storage of such a calibration in a camera: scheme 41
(``contracts/calibration-storage/FORMAT.md``).
"""
from __future__ import annotations

import math
from functools import lru_cache

import numpy as np

__all__: list = []          # internal: imported by module (depz_camera_metadata_codec.lensmath.kb4 / eucm / splined)

KB4_PARAMS = ("fx", "fy", "cx", "cy", "k1", "k2", "k3", "k4")


def params_of(K, D) -> np.ndarray:
    """The eight parameters of a camera matrix ``K`` (3 x 3) and the
    distortion ``D`` (k1 ... k4; fewer are zero-filled)."""
    K = np.asarray(K, dtype=np.float64)
    d = np.asarray(D, dtype=np.float64).reshape(-1)[:4]
    d = np.concatenate([d, np.zeros(4 - d.size)])
    return np.array([K[0, 0], K[1, 1], K[0, 2], K[1, 2], *d], dtype=np.float64)


def theta_d(theta, k):
    """The distorted angle θd of the angle θ from the axis (``k``: k1 ... k4)."""
    t2 = theta * theta
    return theta * (1.0 + t2 * (k[0] + t2 * (k[1] + t2 * (k[2] + t2 * k[3]))))


@lru_cache(maxsize=64)
def _theta_max(k: tuple) -> float:
    th = np.linspace(0.0, math.pi, 2001)
    d = np.diff(theta_d(th, np.asarray(k)))
    bad = np.flatnonzero(d <= 0.0)
    return float(th[bad[0]]) if len(bad) else math.pi


def theta_max(k) -> float:
    """The largest angle from the axis up to which θd still grows (beyond it
    pixels repeat), at most π: sampled at 2001 angles over [0, π]."""
    return _theta_max(tuple(float(v) for v in np.asarray(k, dtype=np.float64).reshape(-1)[:4]))


def project(points, params, with_valid: bool = False):
    """Pixels ``(N, 2)`` of points ``(N, 3)``; with ``with_valid`` also the
    mask of the points the model covers (θ up to :func:`theta_max`, not
    straight behind the camera). Pixels of points it does not cover are
    still computed (the polynomial's continuation, finite), so that a
    solver sees finite values: use the mask."""
    p = np.asarray(params, dtype=np.float64).reshape(-1)
    k = p[4:8]
    pts = np.asarray(points, dtype=np.float64).reshape(-1, 3)
    x, y, z = pts[:, 0], pts[:, 1], pts[:, 2]
    rxy = np.hypot(x, y)
    th = np.arctan2(rxy, z)
    s = np.where(rxy > 1e-12, theta_d(th, k) / np.maximum(rxy, 1e-12), 1.0 / np.maximum(z, 1e-12))
    mx, my = x * s, y * s
    pix = np.stack([p[0] * mx + p[2], p[1] * my + p[3]], axis=-1)
    if not with_valid:
        return pix
    valid = (th <= theta_max(k)) & ((rxy > 1e-12) | (z > 0))
    return pix, valid


def unproject(pixels, params, with_valid: bool = False, *, iterations: int = 20):
    """Unit rays ``(N, 3)`` of pixels ``(N, 2)``: Newton's method on
    θd(θ) = |m| (m: the pixel's normalised coordinates), θ kept in
    [0, :func:`theta_max`]. Pixels outside the model's image, or where the
    iteration does not settle (to 1e-9 rad), give NaN; ``with_valid`` also
    returns their mask."""
    p = np.asarray(params, dtype=np.float64).reshape(-1)
    k = p[4:8]
    q = np.asarray(pixels, dtype=np.float64).reshape(-1, 2)
    th_max = theta_max(k)
    my = (q[:, 1] - p[3]) / p[1]
    mx = (q[:, 0] - p[2]) / p[0]
    td = np.hypot(mx, my)
    valid = td <= theta_d(th_max, k)
    th = np.minimum(td, th_max)
    for _ in range(iterations):
        t2 = th * th
        g = theta_d(th, k) - td
        dg = 1.0 + t2 * (3 * k[0] + t2 * (5 * k[1] + t2 * (7 * k[2] + t2 * 9 * k[3])))
        th = np.clip(th - g / np.where(np.abs(dg) > 1e-12, dg, 1e-12), 0.0, th_max)
    s = np.where(td > 1e-12, np.sin(th) / np.maximum(td, 1e-12), 1.0)
    ray = np.stack([mx * s, my * s, np.cos(th)], axis=-1)
    valid &= np.abs(theta_d(th, k) - td) < 1e-9
    if with_valid:
        return ray, valid
    ray = ray.copy()
    ray[~valid] = np.nan
    return ray


def project_jacobians(points, params):
    """``(pixels (N, 2), d pixel / d point (N, 2, 3), d pixel / d params
    (N, 2, 8), valid (N,))`` - the projection (as :func:`project`, finite
    everywhere) and its exact derivatives by the point (camera frame) and by
    ``[fx, fy, cx, cy, k1, k2, k3, k4]``. What a least-squares solver of the
    model needs per observation."""
    p = np.asarray(params, dtype=np.float64).reshape(-1)
    fx, fy = p[0], p[1]
    k = p[4:8]
    pts = np.asarray(points, dtype=np.float64).reshape(-1, 3)
    x, y, z = pts[:, 0], pts[:, 1], pts[:, 2]
    n = len(pts)
    r2 = x * x + y * y
    r = np.sqrt(r2)
    rho2 = r2 + z * z
    th = np.arctan2(r, z)
    t2 = th * th
    thd = theta_d(th, k)
    dthd = 1.0 + t2 * (3 * k[0] + t2 * (5 * k[1] + t2 * (7 * k[2] + t2 * 9 * k[3])))
    small = r < 1e-9
    rs = np.where(small, 1.0, r)
    zs = np.where(np.abs(z) > 0, z, 1e-300)
    s = np.where(small, 1.0 / zs, thd / rs)
    dth = np.stack([z * x / (rs * rho2), z * y / (rs * rho2), -r / rho2], -1)
    ds = dthd[:, None] * dth / rs[:, None]
    ds[:, 0] -= thd * x / rs ** 3
    ds[:, 1] -= thd * y / rs ** 3
    ds = np.where(small[:, None], np.stack([0 * z, 0 * z, -1.0 / (zs * zs)], -1), ds)
    xd, yd = s * x, s * y
    dxd = x[:, None] * ds
    dxd[:, 0] += s
    dyd = y[:, None] * ds
    dyd[:, 1] += s
    jp = np.stack([fx * dxd, fy * dyd], 1)
    jk = np.zeros((n, 2, 8))
    jk[:, 0, 0], jk[:, 1, 1] = xd, yd
    jk[:, 0, 2] = jk[:, 1, 3] = 1.0
    for j in range(4):
        g = np.where(small, 0.0, th ** (2 * j + 3) / rs)
        jk[:, 0, 4 + j], jk[:, 1, 4 + j] = fx * g * x, fy * g * y
    pix = np.stack([fx * xd + p[2], fy * yd + p[3]], -1)
    valid = (th <= theta_max(k)) & ((r > 1e-12) | (z > 0))
    return pix, jp, jk, valid
