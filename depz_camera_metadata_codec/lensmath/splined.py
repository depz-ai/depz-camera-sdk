"""mrcal's splined stereographic lens model, in numpy (no mrcal).

``LENSMODEL_SPLINED_STEREOGRAPHIC_order=<2|3>_Nx=<Nx>_Ny=<Ny>_fov_x_deg=<fov>``
as mrcal defines it (https://mrcal.secretsauce.net/lensmodels.html):

1. A point ``p = (x, y, z)`` of the camera's frame goes to the
   stereographic plane: ``u = 2 (x, y) / (|p| + z)``
   (``|u| = 2 tan(θ / 2)``, θ the angle off the optical axis).
2. A B-spline surface on that plane adds a correction: ``u' = u + Δu(u)``.
   The control points lie on a uniform grid of ``Nx × Ny`` knots centred
   on the optical axis, ``segments_per_u = (Nx - 1 - margin) / (2 u_edge)``
   knots per unit of ``u``, ``u_edge = 2 tan(fov_x_deg / 4)`` (the edge of
   the horizontal field of view), ``margin`` 2 for cubic (order 3) and 1
   for quadratic (order 2) splines. A point's grid coordinate is
   ``g = segments_per_u · u + (N - 1) / 2``; a cubic segment uses the 4 × 4
   control points around it (``ix = floor(gx)``, points ``ix - 1 … ix + 2``,
   ``t = gx - ix``), a quadratic one the 3 × 3 around the nearest knot
   (``ix = round(gx)``, ``t = gx - ix`` in [-1/2, 1/2]). Outside the grid
   the edge segment is extended (``ix`` clamped), as mrcal does.
3. ``q = (fx u'x + cx, fy u'y + cy)``.

The intrinsics are mrcal's: ``[fx, fy, cx, cy, then 2 · Nx · Ny control
point values]`` in mrcal's order — row by row (y outer, x inner), the
x and y correction of a knot side by side.

:func:`project` reproduces ``mrcal.project`` to rounding (verified against
mrcal 2.5: ≤ 4e-12 px over random points, orders 2 and 3, and over mrcal's
own splined solve of its tour; the vectors in
``contracts/calibration-storage/projection_vectors.json``).
:func:`unproject` inverts it by Newton's method on the spline (an exact
Jacobian); its rays reproject through ``mrcal.project`` to ≤ 1e-9 px
(mrcal's own ``unproject`` is looser, about 1e-8 px).
:func:`project_jac` and :func:`spline_basis` are what the calibration
solver (:mod:`depz_camera_tools.calibrate`) needs: the derivatives of the
projection by the point and by ``fx fy cx cy``, and the weights of the
control points (the projection is linear in them). This is the only splined
projection of the reference SDK and the tools: the runtime and the solver share it.

Pixel centres at whole coordinates, as in OpenCV and mrcal.
"""
from __future__ import annotations

import math
import re
from dataclasses import dataclass

import numpy as np

__all__: list = []          # internal: imported by module (depz_camera_metadata_codec.lensmath.kb4 / eucm / splined)

_NAME_RE = re.compile(
    r"LENSMODEL_SPLINED_STEREOGRAPHIC_order=(\d+)_Nx=(\d+)_Ny=(\d+)_fov_x_deg=([0-9.eE+-]+)")


@dataclass(frozen=True)
class SplinedLens:
    """The configuration of a splined stereographic model (not its numbers)."""

    order: int
    nx: int
    ny: int
    fov_x_deg: float

    def __post_init__(self) -> None:
        if self.order not in (2, 3):
            raise ValueError("a splined stereographic model has order 2 or 3")
        low = 4 if self.order == 3 else 3
        if self.nx < low or self.ny < low:
            raise ValueError(f"order {self.order} needs at least {low} control points "
                             f"each way (Nx = {self.nx}, Ny = {self.ny})")
        if not 0.0 < float(self.fov_x_deg) < 360.0:
            raise ValueError("fov_x_deg must be between 0 and 360")

    @property
    def name(self) -> str:
        """mrcal's name of the model."""
        fov = float(self.fov_x_deg)
        text = str(int(fov)) if fov == int(fov) else repr(fov)
        return (f"LENSMODEL_SPLINED_STEREOGRAPHIC_order={self.order}_Nx={self.nx}"
                f"_Ny={self.ny}_fov_x_deg={text}")

    @property
    def n_control_values(self) -> int:
        return 2 * self.nx * self.ny

    @property
    def margin(self) -> int:
        return 2 if self.order == 3 else 1

    @property
    def segments_per_u(self) -> float:
        u_edge = 2.0 * math.tan(math.radians(float(self.fov_x_deg)) / 4.0)
        return (self.nx - 1 - self.margin) / (2.0 * u_edge)

    def domain_u(self) -> tuple[float, float]:
        """Half-widths (x, y) on the stereographic plane where the spline is
        interpolated rather than extended: the knots its segments span."""
        spu = self.segments_per_u
        if self.order == 3:        # segments ix = 1 … N - 3 cover grid 1 … N - 2
            gx, gy = (self.nx - 3) / 2.0, (self.ny - 3) / 2.0
        else:                      # knots ix = 1 … N - 2, half a segment each side
            gx, gy = (self.nx - 2) / 2.0, (self.ny - 2) / 2.0
        return gx / spu, gy / spu

    def knots(self) -> tuple[np.ndarray, np.ndarray]:
        """The knot positions on the stereographic plane (x, y) —
        ``mrcal.knots_for_splined_models``."""
        s = 1.0 / self.segments_per_u
        return ((np.arange(self.nx) - (self.nx - 1) / 2.0) * s,
                (np.arange(self.ny) - (self.ny - 1) / 2.0) * s)


def lens_from_name(name: str) -> SplinedLens:
    """The configuration named by mrcal's lens-model string."""
    m = _NAME_RE.fullmatch(name)
    if m is None:
        raise ValueError(f"not a splined stereographic model: {name!r}")
    return SplinedLens(int(m.group(1)), int(m.group(2)), int(m.group(3)), float(m.group(4)))


def _basis(order: int, t: np.ndarray) -> tuple[list, list]:
    """The B-spline weights of the 4 (cubic) or 3 (quadratic) control
    points of a segment at ``t``, and their derivatives."""
    if order == 3:
        t2, t3, s = t * t, t * t * t, 1.0 - t
        w = [s * s * s / 6.0, (3.0 * t3 - 6.0 * t2 + 4.0) / 6.0,
             (-3.0 * t3 + 3.0 * t2 + 3.0 * t + 1.0) / 6.0, t3 / 6.0]
        d = [-s * s / 2.0, (9.0 * t2 - 12.0 * t) / 6.0, (-9.0 * t2 + 6.0 * t + 3.0) / 6.0, t2 / 2.0]
        return w, d
    a, b = 0.5 - t, 0.5 + t
    return [a * a / 2.0, 0.75 - t * t, b * b / 2.0], [-a, -2.0 * t, b]


def _segment(gx: np.ndarray, gy: np.ndarray, lens: SplinedLens):
    """The segment (its knot ``ix``, ``iy``) of grid coordinates ``g``:
    ``floor(g)`` for cubic, the nearest knot for quadratic, clamped so that
    the edge segment is extended outside the grid."""
    if lens.order == 3:
        return (np.clip(np.floor(gx), 1, lens.nx - 3).astype(np.intp),
                np.clip(np.floor(gy), 1, lens.ny - 3).astype(np.intp))
    return (np.clip(np.floor(gx + 0.5), 1, lens.nx - 2).astype(np.intp),
            np.clip(np.floor(gy + 0.5), 1, lens.ny - 2).astype(np.intp))


def _spline(u: np.ndarray, cp: np.ndarray, lens: SplinedLens, jacobian: bool = False):
    """Δu at ``u`` (…, 2) and, with ``jacobian``, ∂Δu/∂ux and ∂Δu/∂uy."""
    spu = lens.segments_per_u
    gx = spu * u[..., 0] + (lens.nx - 1) / 2.0
    gy = spu * u[..., 1] + (lens.ny - 1) / 2.0
    ix, iy = _segment(gx, gy, lens)
    wx, dx = _basis(lens.order, gx - ix)
    wy, dy = _basis(lens.order, gy - iy)
    k = lens.order + 1
    out = np.zeros(u.shape, dtype=np.float64)
    ddx = np.zeros(u.shape, dtype=np.float64) if jacobian else None
    ddy = np.zeros(u.shape, dtype=np.float64) if jacobian else None
    for j in range(k):
        rows = iy - 1 + j
        # the x interpolation of this row first, then y: mrcal's order of
        # evaluation (the same sums, so the same rounding)
        along = np.zeros(u.shape, dtype=np.float64)
        along_d = np.zeros(u.shape, dtype=np.float64) if jacobian else None
        for i in range(k):
            c = cp[rows, ix - 1 + i]                           # (…, 2)
            along += wx[i][..., None] * c
            if jacobian:
                along_d += dx[i][..., None] * c
        out += wy[j][..., None] * along
        if jacobian:
            ddx += wy[j][..., None] * along_d
            ddy += dy[j][..., None] * along
    if jacobian:
        return out, ddx * spu, ddy * spu
    return out


def _split(intrinsics, lens: SplinedLens):
    v = np.asarray(intrinsics, dtype=np.float64).reshape(-1)
    if v.size != 4 + lens.n_control_values:
        raise ValueError(f"{lens.name} has {4 + lens.n_control_values} intrinsics, "
                         f"got {v.size}")
    return v[0], v[1], v[2], v[3], v[4:].reshape(lens.ny, lens.nx, 2)


def _stereographic(p: np.ndarray):
    """``u`` (n, 2) of the points (n, 3) and the mask of those straight
    behind the camera (the pole; their ``u`` is set to 0)."""
    norm = np.sqrt(np.sum(p * p, axis=-1))
    den = norm + p[:, 2]
    behind = ~(den > 1e-12 * norm)
    with np.errstate(divide="ignore", invalid="ignore"):
        u = 2.0 * p[:, :2] / den[:, None]
    u[behind] = 0.0
    return u, behind


def stereographic(points) -> np.ndarray:
    """The stereographic plane's ``u = 2 (x, y) / (|p| + z)`` of points
    ``(…, 3)`` → ``(…, 2)`` (0 for a point straight behind the camera)."""
    p = np.asarray(points, dtype=np.float64)
    return _stereographic(p.reshape(-1, 3))[0].reshape(p.shape[:-1] + (2,))


def unstereographic(u) -> np.ndarray:
    """The unit directions ``(…, 3)`` of stereographic ``u`` ``(…, 2)``."""
    u = np.asarray(u, dtype=np.float64)
    r2 = np.sum(u * u, axis=-1) / 4.0
    out = np.empty(u.shape[:-1] + (3,))
    out[..., :2] = u / (1.0 + r2)[..., None]
    out[..., 2] = (1.0 - r2) / (1.0 + r2)
    return out


def spline_basis(u, lens: SplinedLens):
    """For ``u`` (n, 2): the first control point ``(x0, y0)`` of each
    point's patch of ``(order + 1)²`` control points and the (n, order + 1)
    weights along x and y; Δu is ``Σ wy[j] wx[i] · c[y0 + j, x0 + i]``."""
    u = np.asarray(u, dtype=np.float64).reshape(-1, 2)
    spu = lens.segments_per_u
    gx = spu * u[:, 0] + (lens.nx - 1) / 2.0
    gy = spu * u[:, 1] + (lens.ny - 1) / 2.0
    ix, iy = _segment(gx, gy, lens)
    wx, _ = _basis(lens.order, gx - ix)
    wy, _ = _basis(lens.order, gy - iy)
    return ix - 1, iy - 1, np.stack(wx, -1), np.stack(wy, -1)


def project_jac(points, intrinsics, lens: SplinedLens):
    """Pixels ``q`` (n, 2) of the points (n, 3), ``∂q/∂p`` (n, 2, 3) and
    ``∂q/∂(fx, fy, cx, cy)`` (n, 2, 4). The derivatives by the control
    points are :func:`spline_basis` times ``fx`` (x) or ``fy`` (y)."""
    p = np.asarray(points, dtype=np.float64).reshape(-1, 3)
    fx, fy, cx, cy, cp = _split(intrinsics, lens)
    u, behind = _stereographic(p)
    # ∂u/∂p = 2 / D (I₂ | 0) - 2 p_xy ⊗ ∂D/∂p / D², D = |p| + z
    n = np.sqrt(np.sum(p * p, axis=-1))
    n = np.where(n < 1e-300, 1e-300, n)
    D = n + p[:, 2]
    D = np.where(np.abs(D) < 1e-300, 1e-300, D)
    dD = p / n[:, None]
    dD[:, 2] += 1.0
    du = -2.0 * p[:, :2, None] * dD[:, None, :] / (D * D)[:, None, None]
    du[:, 0, 0] += 2.0 / D
    du[:, 1, 1] += 2.0 / D
    du[behind] = 0.0
    d, ddx, ddy = _spline(u, cp, lens, jacobian=True)
    v = u + d
    q = np.stack([v[:, 0] * fx + cx, v[:, 1] * fy + cy], axis=-1)
    A = np.stack([ddx, ddy], axis=-1)                       # (n, 2, 2): ∂v/∂u - I
    A[:, 0, 0] += 1.0
    A[:, 1, 1] += 1.0
    dq_dp = (A @ du) * np.array([fx, fy])[None, :, None]
    dk = np.zeros((len(p), 2, 4))
    dk[:, 0, 0], dk[:, 1, 1] = v[:, 0], v[:, 1]
    dk[:, 0, 2] = dk[:, 1, 3] = 1.0
    return q, dq_dp, dk


def project(points, intrinsics, lens: SplinedLens, *, with_valid: bool = False):
    """Pixels ``(…, 2)`` of the points ``(…, 3)`` of the camera's frame.

    ``with_valid``: also return a boolean mask — the point is in front of
    the stereographic plane's pole (not straight behind the camera) and
    inside the spline's domain (:meth:`SplinedLens.domain_u`), where the
    model was fitted rather than extended."""
    p = np.asarray(points, dtype=np.float64)
    shape = p.shape[:-1]
    p = p.reshape(-1, 3)
    fx, fy, cx, cy, cp = _split(intrinsics, lens)
    u, behind = _stereographic(p)
    v = u + _spline(u, cp, lens)
    q = np.stack([v[:, 0] * fx + cx, v[:, 1] * fy + cy], axis=-1).reshape(shape + (2,))
    if not with_valid:
        return q
    hx, hy = lens.domain_u()
    valid = (~behind) & (np.abs(u[:, 0]) <= hx) & (np.abs(u[:, 1]) <= hy)
    return q, valid.reshape(shape)


def unproject(pixels, intrinsics, lens: SplinedLens, *, iterations: int = 40,
              tolerance: float = 1e-14):
    """Unit rays ``(…, 3)`` of the pixels ``(…, 2)``: Newton's method on
    ``u + Δu(u) = ((qx - cx) / fx, (qy - cy) / fy)``, then the inverse
    stereographic map ``(u, 1 - |u|² / 4)``, normalised. A pixel whose
    iteration does not settle gives NaN."""
    q = np.asarray(pixels, dtype=np.float64)
    fx, fy, cx, cy, cp = _split(intrinsics, lens)
    flat = q.reshape(-1, 2)
    target = np.stack([(flat[:, 0] - cx) / fx, (flat[:, 1] - cy) / fy], axis=-1)
    u = target.copy()
    done = np.zeros(len(u), dtype=bool)
    for _ in range(iterations):
        d, ddx, ddy = _spline(u, cp, lens, jacobian=True)
        r = u + d - target
        a, b = 1.0 + ddx[:, 0], ddy[:, 0]
        c, e = ddx[:, 1], 1.0 + ddy[:, 1]
        det = a * e - b * c
        with np.errstate(divide="ignore", invalid="ignore"):
            step = np.stack([(e * r[:, 0] - b * r[:, 1]) / det,
                             (a * r[:, 1] - c * r[:, 0]) / det], axis=-1)
        step[done] = 0.0
        u = u - step
        done |= np.max(np.abs(step), axis=-1) <= tolerance * np.maximum(1.0, np.max(np.abs(u), axis=-1))
        if done.all():
            break
    d = _spline(u, cp, lens)
    bad = ~np.isfinite(u).all(axis=-1) | (np.max(np.abs(u + d - target), axis=-1) > 1e-9)
    ray = np.concatenate([u, (1.0 - np.sum(u * u, axis=-1) / 4.0)[:, None]], axis=-1)
    ray /= np.linalg.norm(ray, axis=-1, keepdims=True)
    ray[bad] = np.nan
    return ray.reshape(q.shape[:-1] + (3,))
