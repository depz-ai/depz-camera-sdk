"""The Enhanced Unified Camera Model (EUCM), in numpy.

B. Khomenko, E. Messina, V. Frémont, "An Enhanced Unified Camera Model",
IEEE Robotics and Automation Letters 1(1), 2016; the conventions of Basalt
(``basalt/camera/extended_camera.hpp``), which are the authors' own
(visgeom). Six parameters ``[fx, fy, cx, cy, alpha, beta]`` (Basalt's
order), ``alpha`` in [0, 1], ``beta`` > 0; ``alpha = 0`` is the pinhole.

A point ``(x, y, z)`` of the camera's frame (x right, y down, z forward;
any length)::

    rho = sqrt(beta (x² + y²) + z²)        d = alpha rho + (1 - alpha) z
    u = fx x / d + cx                      v = fy y / d + cy

is projected when ``z > -w rho`` with ``w = (1 - alpha) / alpha`` for
``alpha > 0.5`` and ``alpha / (1 - alpha)`` otherwise (the rays in front
of the model's ellipsoid; the same set as the earlier implementations'
``z / d >= (alpha - 1) / (2 alpha - 1)``, written so that it does not
depend on the point's distance). A pixel unprojects, in closed form, to::

    mx = (u - cx) / fx,  my = (v - cy) / fy,  r² = mx² + my²
    ray ∝ (mx, my, (1 - alpha² beta r²) / (alpha sqrt(1 - (2 alpha - 1) beta r²) + 1 - alpha))

for every pixel when ``alpha <= 0.5``, for ``r² < 1 / (beta (2 alpha - 1))``
when ``alpha > 0.5`` (exactly the image of the projected rays). Its z is
negative beyond 90° from the axis: a field of view over 180° is held.

Pixel centres at whole coordinates (OpenCV's). For another image size the
rule of every calibration applies (``f' = f s``, ``c' = (c + 0.5) s - 0.5``);
alpha and beta do not change.

The numbers agree with the company's four earlier EUCM implementations to
1e-9 px (``contracts/calibration-storage/eucm_vectors.json``). The storage
of an EUCM calibration in a camera: schemes 2 and 21
(``contracts/calibration-storage/FORMAT.md``).

For a solver: :func:`project_jacobians` gives the projection and its exact
derivatives by the point and by the six parameters.
"""
from __future__ import annotations

import numpy as np

__all__: list = []          # internal: imported by module (depz_camera_metadata_codec.lensmath.kb4 / eucm / splined)

EUCM_PARAMS = ("fx", "fy", "cx", "cy", "alpha", "beta")


def check_params(params) -> np.ndarray:
    """``params`` as a float64 array of six, checked: fx, fy > 0, alpha in
    [0, 1], beta > 0 (ValueError otherwise)."""
    p = np.asarray(params, dtype=np.float64).reshape(-1)
    if p.size != 6 or not np.all(np.isfinite(p)):
        raise ValueError("EUCM has six finite parameters fx, fy, cx, cy, alpha, beta")
    if not (p[0] > 0 and p[1] > 0):
        raise ValueError("EUCM: fx and fy must be above 0")
    if not 0.0 <= p[4] <= 1.0:
        raise ValueError(f"EUCM: alpha = {p[4]!r} is outside [0, 1]")
    if not p[5] > 0.0:
        raise ValueError(f"EUCM: beta = {p[5]!r} must be above 0")
    return p


def valid_weight(alpha: float) -> float:
    """``w`` of the projection's condition ``z > -w rho``."""
    a = float(alpha)
    return (1.0 - a) / a if a > 0.5 else a / (1.0 - a)


def project(points, params, with_valid: bool = False):
    """Pixels ``(..., 2)`` of points ``(..., 3)``; with ``with_valid`` also
    a boolean mask of the points the model projects (elsewhere the pixel
    is NaN)."""
    fx, fy, cx, cy, a, b = check_params(params)
    p = np.asarray(points, dtype=np.float64)
    x, y, z = p[..., 0], p[..., 1], p[..., 2]
    rho = np.sqrt(b * (x * x + y * y) + z * z)
    d = a * rho + (1.0 - a) * z
    valid = (z > -valid_weight(a) * rho) & (d > 0)
    with np.errstate(divide="ignore", invalid="ignore"):
        out = np.stack([fx * x / d + cx, fy * y / d + cy], axis=-1)
    out[~valid] = np.nan
    return (out, valid) if with_valid else out


def unproject(pixels, params, with_valid: bool = False):
    """Unit rays ``(..., 3)`` of pixels ``(..., 2)`` (closed form); with
    ``with_valid`` also the mask of the pixels inside the model's image
    (elsewhere the ray is NaN)."""
    fx, fy, cx, cy, a, b = check_params(params)
    q = np.asarray(pixels, dtype=np.float64)
    mx = (q[..., 0] - cx) / fx
    my = (q[..., 1] - cy) / fy
    r2 = mx * mx + my * my
    disc = 1.0 - (2.0 * a - 1.0) * b * r2
    valid = disc > 0 if a > 0.5 else np.ones(r2.shape, dtype=bool)
    with np.errstate(invalid="ignore"):
        k = (1.0 - a * a * b * r2) / (a * np.sqrt(np.where(valid, disc, np.nan)) + 1.0 - a)
    ray = np.stack([mx, my, k], axis=-1)
    ray /= np.linalg.norm(ray, axis=-1, keepdims=True)
    ray[~valid] = np.nan
    return (ray, valid) if with_valid else ray


def project_jacobians(points, params):
    """``(pixels (N, 2), d pixel / d point (N, 2, 3), d pixel / d params
    (N, 2, 6), valid (N,))`` — the projection and its exact derivatives, by
    the point (camera frame) and by ``[fx, fy, cx, cy, alpha, beta]``. Rows
    of invalid points are NaN. What a least-squares solver of EUCM needs per
    observation (the pose's chain rule goes through d pixel / d point)."""
    fx, fy, cx, cy, a, b = check_params(params)
    p = np.asarray(points, dtype=np.float64).reshape(-1, 3)
    x, y, z = p[:, 0], p[:, 1], p[:, 2]
    r2 = x * x + y * y
    rho = np.sqrt(b * r2 + z * z)
    d = a * rho + (1.0 - a) * z
    valid = (z > -valid_weight(a) * rho) & (d > 0)
    n = len(p)
    with np.errstate(divide="ignore", invalid="ignore"):
        mx, my = x / d, y / d
        pix = np.stack([fx * mx + cx, fy * my + cy], axis=-1)
        # d d / d (x, y, z), d d / d (alpha, beta)
        dd = np.stack([a * b * x / rho, a * b * y / rho, a * z / rho + (1.0 - a)], axis=-1)
        dda = rho - z
        ddb = a * r2 / (2.0 * rho)
        jp = np.zeros((n, 2, 3))
        jp[:, 0, 0] = fx / d
        jp[:, 1, 1] = fy / d
        jp[:, 0, :] -= (fx * mx / d)[:, None] * dd
        jp[:, 1, :] -= (fy * my / d)[:, None] * dd
        jk = np.zeros((n, 2, 6))
        jk[:, 0, 0] = mx
        jk[:, 1, 1] = my
        jk[:, 0, 2] = 1.0
        jk[:, 1, 3] = 1.0
        jk[:, 0, 4] = -fx * mx * dda / d
        jk[:, 1, 4] = -fy * my * dda / d
        jk[:, 0, 5] = -fx * mx * ddb / d
        jk[:, 1, 5] = -fy * my * ddb / d
    pix[~valid] = np.nan
    jp[~valid] = np.nan
    jk[~valid] = np.nan
    return pix, jp, jk, valid
