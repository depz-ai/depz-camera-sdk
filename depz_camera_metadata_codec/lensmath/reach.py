"""How far out a lens model's projection keeps moving outward before it turns back (a fold): one
test for the SDK, which checks a calibration it loads (``depz_camera_sdk.calibration``: an OpenCV
eye's reach, a wide-angle eye's), and for the tools' calibration solver, which solves again or
refuses a fit that folds (``depz_camera_tools.calibrate.solver.projection_reach``). Open, like the
lens models' maths beside it (docs/architecture/boundary.md: native ``geometry/lens``).
"""
from __future__ import annotations

import numpy as np

__all__ = ["REACH_DIRECTIONS", "REACH_STEPS", "projection_reach"]

# projection_reach: the rays it walks out along go towards this many points spread evenly along
# the image's border, plus its 4 corners; this many angles from the axis each.
REACH_DIRECTIONS = 64
REACH_STEPS = 2000


def projection_reach(project, K, image_size, *, max_angle_deg: float = 89.9) -> dict:
    """How far out a lens model's projection keeps moving outward. ``project(rays (N, 3)) ->
    pixels (N, 2)`` (NaN where the model does not reach), ``K`` the 3x3 camera matrix (its
    principal point and focal lengths), ``image_size`` (w, h). Along rays from the axis towards
    points spread along the image's border (REACH_DIRECTIONS, and its corners), up to
    ``max_angle_deg`` from the axis (89.9 for a pinhole model; more for an angular one), the share
    of the distance from the principal point to the border point the projected pixel reaches
    before it turns back. A lens maps outward all the way (1.0); a fitted model that turns back
    inside the image folds there: two directions reach one pixel, it cannot be inverted there, and
    a rectification built on it is wrong (cv2.stereoRectify places the principal point from the
    image's corners: a Minima Wide's at 18 % / 80 % of the frame, 2026-12-12). A projection that
    stops short of the border without turning back (a fisheye's dark corners past its circle) does
    not fold. → {"reach" (the smallest share; 1.0 without a fold), "folded", "toward_px" (the
    border point of the worst direction), "angle_deg" and "turn_px" (where it turns there; None
    without a fold), "turns_px" (the pixel where it turns, of every direction that does),
    "first_turn_deg" (the smallest off-axis angle at which any direction turns; None: none)}."""
    K = np.asarray(K, dtype=np.float64)
    fx, fy, cx, cy = K[0, 0], K[1, 1], K[0, 2], K[1, 2]
    w, h = image_size
    per = 2.0 * (w - 1) + 2.0 * (h - 1)
    pts = []
    for s in np.arange(REACH_DIRECTIONS) * per / REACH_DIRECTIONS:     # clockwise from (0, 0)
        if s < w - 1:
            pts.append((s, 0.0))
        elif s < w - 1 + h - 1:
            pts.append((w - 1.0, s - (w - 1)))
        elif s < 2 * (w - 1) + h - 1:
            pts.append((w - 1 - (s - (w - 1 + h - 1)), h - 1.0))
        else:
            pts.append((0.0, h - 1 - (s - (2 * (w - 1) + h - 1))))
    pts += [(0.0, 0.0), (w - 1.0, 0.0), (0.0, h - 1.0), (w - 1.0, h - 1.0)]
    th = np.radians(np.linspace(0.01, max_angle_deg, REACH_STEPS))
    worst, toward, at, turn_px, turns, first_deg = 1.0, None, None, None, [], None
    for tx, ty in pts:
        d = np.array([tx - cx, ty - cy])
        dist = float(np.hypot(d[0], d[1]))
        if dist < 1.0:
            continue
        d /= dist
        dn = np.array([d[0] / fx, d[1] / fy])
        dn /= np.hypot(dn[0], dn[1])
        rays = np.stack([np.sin(th) * dn[0], np.sin(th) * dn[1], np.cos(th)], -1)
        q = np.asarray(project(rays), dtype=np.float64).reshape(-1, 2)
        r = (q[:, 0] - cx) * d[0] + (q[:, 1] - cy) * d[1]
        bad = np.nonzero(~np.isfinite(r))[0]
        if len(bad):                    # past the model's reach (no pixel): it ends there
            r = r[:bad[0]]
        turn = np.nonzero(np.diff(r) <= 0.0)[0]
        if len(turn) and r[turn[0]] < dist:
            share = max(0.0, float(r[turn[0]]) / dist)
            px = [float(cx + r[turn[0]] * d[0]), float(cy + r[turn[0]] * d[1])]
            turns.append(px)
            deg = float(np.degrees(th[turn[0]]))
            first_deg = deg if first_deg is None else min(first_deg, deg)
            if share < worst:
                worst, toward, at = share, [round(tx, 1), round(ty, 1)], float(np.degrees(th[turn[0]]))
                turn_px = [round(px[0], 1), round(px[1], 1)]
    return {"reach": worst, "folded": worst < 1.0, "toward_px": toward, "angle_deg": at,
            "turn_px": turn_px, "turns_px": turns, "first_turn_deg": first_deg}
