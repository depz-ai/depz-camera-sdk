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


# The damped Newton of :func:`unproject`: a step moves ``u`` by at most this much (max norm; about
# 30° on the stereographic plane near the axis), and a step that makes the residual larger than
# the point it started from is halved until it does not (it is taken from that point again).
# A steep lens near its domain's edge (a Varius V eye: 50° -> x 720 px, 60° -> 776, 70° -> 2805)
# sent full Newton steps from ``u = target`` into the extrapolation, where they diverged (NaN for
# 1 % of the corners of a hand-held set) or settled on a root far behind the camera. Points whose
# full steps already shrink the residual — every point of a usual lens — take the same steps as
# before, so their rays are the same bits.
UNPROJECT_MAX_STEP = 0.5
_RESIDUAL_FLOOR = 1e-12          # a residual below this is rounding: never "worse"
# A pixel the Newton from ``u = target`` does not solve is solved again by continuation from the
# image's centre: the target moves from Δu(0) (where u = 0 is the root) to the pixel's in this
# many stages, each solved from the last. Where the spline folds (a dense grid fitted to few
# corners near the edge: two roots) this follows the root joined to the centre, the lens's.
UNPROJECT_STAGES = 16


def _damped_newton(u, target, cp, lens, iterations, tolerance):
    """u + Δu(u) = target from ``u`` (both (n, 2)), damped (UNPROJECT_MAX_STEP, halving)."""
    u = u.copy()
    n = len(u)
    done = np.zeros(n, dtype=bool)
    u_from = u.copy()                       # the point the last step started from
    last = np.zeros((n, 2))                 # that step (scaled by `scale`)
    scale = np.ones(n)
    r_from = np.full(n, np.inf)             # the residual at u_from
    steps = np.zeros(n, dtype=np.int64)
    halvings = np.zeros(n, dtype=np.int64)
    for _ in range(2 * iterations):
        d, ddx, ddy = _spline(u, cp, lens, jacobian=True)
        r = u + d - target
        with np.errstate(invalid="ignore"):
            rn = np.max(np.abs(r), axis=-1)
            worse = ~done & np.isfinite(r_from) & ~(rn <= r_from) & ~(rn <= _RESIDUAL_FLOOR)
        if worse.any():                     # back to where the step started, half as far
            halvings[worse] += 1
            scale[worse] *= 0.5
            u[worse] = u_from[worse] - scale[worse, None] * last[worse]
            done |= worse & (halvings >= iterations)
        go = ~done & ~worse
        if go.any():
            a, b = 1.0 + ddx[go, 0], ddy[go, 0]
            c, e = ddx[go, 1], 1.0 + ddy[go, 1]
            det = a * e - b * c
            rg = r[go]
            with np.errstate(divide="ignore", invalid="ignore"):
                step = np.stack([(e * rg[:, 0] - b * rg[:, 1]) / det,
                                 (a * rg[:, 1] - c * rg[:, 0]) / det], axis=-1)
                size = np.max(np.abs(step), axis=-1)
                big = size > UNPROJECT_MAX_STEP
            if big.any():
                step[big] *= (UNPROJECT_MAX_STEP / size[big])[:, None]
            ug = u[go]
            u_from[go], r_from[go], last[go], scale[go] = ug, rn[go], step, 1.0
            ug = ug - step
            u[go] = ug
            steps[go] += 1
            with np.errstate(invalid="ignore"):
                settled = np.max(np.abs(step), axis=-1) <= tolerance * np.maximum(1.0, np.max(np.abs(ug), axis=-1))
            idx = np.nonzero(go)[0]
            done[idx[settled]] = True
            done[idx[steps[idx] >= iterations]] = True
        if done.all():
            break
    return u


def _unsolved(u, target, cp, lens):
    with np.errstate(invalid="ignore"):
        return ~np.isfinite(u).all(axis=-1) | ~(np.max(np.abs(u + _spline(u, cp, lens) - target), axis=-1) <= 1e-9)


def unproject(pixels, intrinsics, lens: SplinedLens, *, iterations: int = 40,
              tolerance: float = 1e-14):
    """Unit rays ``(…, 3)`` of the pixels ``(…, 2)``: Newton's method on
    ``u + Δu(u) = ((qx - cx) / fx, (qy - cy) / fy)`` from ``u = target``, damped
    (:data:`UNPROJECT_MAX_STEP`, a step that makes the residual larger is halved; ``iterations``
    Newton steps and as many halvings at most); a pixel that does not settle so is solved again
    by continuation from the centre (:data:`UNPROJECT_STAGES`). Then the inverse stereographic
    map ``(u, 1 - |u|² / 4)``, normalised. A pixel whose iteration does not settle gives NaN."""
    q = np.asarray(pixels, dtype=np.float64)
    fx, fy, cx, cy, cp = _split(intrinsics, lens)
    flat = q.reshape(-1, 2)
    target = np.stack([(flat[:, 0] - cx) / fx, (flat[:, 1] - cy) / fy], axis=-1)
    u = _damped_newton(target, target, cp, lens, iterations, tolerance)
    bad = _unsolved(u, target, cp, lens)
    if bad.any():
        t = target[bad]
        start = _spline(np.zeros_like(t), cp, lens)          # u = 0 solves u + Δu(u) = Δu(0)
        v = np.zeros_like(t)
        for k in range(1, UNPROJECT_STAGES + 1):
            s = k / UNPROJECT_STAGES
            v = _damped_newton(v, s * t + (1.0 - s) * start, cp, lens, iterations, tolerance)
        u[bad] = v
        bad = _unsolved(u, target, cp, lens)
    ray = np.concatenate([u, (1.0 - np.sum(u * u, axis=-1) / 4.0)[:, None]], axis=-1)
    ray /= np.linalg.norm(ray, axis=-1, keepdims=True)
    ray[bad] = np.nan
    return ray.reshape(q.shape[:-1] + (3,))
