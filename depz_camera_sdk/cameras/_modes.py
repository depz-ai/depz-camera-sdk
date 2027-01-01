# SPDX-License-Identifier: Apache-2.0
"""The capture modes' records: :class:`CaptureMode` and :class:`ModeGeometry`."""
from __future__ import annotations

from dataclasses import dataclass


MODE_KINDS = ("native", "scale", "anisotropic", "crop", "crop_anisotropic")
"""How an eye of a capture mode relates to the sensor's whole picture
(:meth:`ModeGeometry.kind`). Only ``native`` and ``scale`` are offered."""


OFFERED_KINDS = ("native", "scale")


@dataclass(frozen=True, slots=True)
class ModeGeometry:
    """Which part of the sensor's picture one eye of a capture mode shows,
    and at what scale. The sensor's picture is the eye image the camera's
    calibration is for (:attr:`CameraSpec.sensor_eye`). With pixel centres
    at whole coordinates (``contracts/calibration-storage/FORMAT.md`` 2.4),
    the eye's pixel ``(x, y)`` shows the sensor's point::

        X = crop_x + (x + 0.5) * scale_x - 0.5
        Y = crop_y + (y + 0.5) * scale_y - 0.5

    A mode the camera offers has ``scale_x == scale_y`` and no crop: the
    calibration maps onto it with ``f' = f / s``, ``c' = (c + 0.5) / s - 0.5``.
    The crops and uneven squeezes the firmware also advertises were
    measured on the cameras (image registration against the native mode,
    2026-12-03, to about ±2 sensor pixels); they are kept as data for a
    later firmware change, not for use."""

    scale_x: float
    """Sensor pixels per frame pixel, across."""

    scale_y: float
    """Sensor pixels per frame pixel, down."""

    crop_x: float = 0.0
    """Left edge of the part shown, in sensor pixels (0: from the left edge)."""

    crop_y: float = 0.0
    """Top edge of the part shown, in sensor pixels (0: from the top)."""

    eye: str = ""
    """For a single-eye mode of a two-eye camera: the eye it shows,
    ``"left"`` or ``"right"`` (of the family; the other one on an Ultra Short Varius V,
    whose :attr:`CameraModel.eyes_swapped` is set). Its packets are that eye's
    (:attr:`FramePacket.eye`). Empty otherwise."""

    def kind(self, eye_w: int, eye_h: int,
             sensor_w: int, sensor_h: int) -> str:
        """One of :data:`MODE_KINDS` for an eye of ``eye_w × eye_h`` on a
        sensor picture of ``sensor_w × sensor_h``: ``native`` (the whole
        picture, 1:1), ``scale`` (the whole picture at one scale),
        ``anisotropic`` (the whole picture, squeezed more one way than the
        other), ``crop`` (a part of it at one scale), ``crop_anisotropic``."""
        whole = (abs(self.crop_x) < 1e-9 and abs(self.crop_y) < 1e-9
                 and abs(eye_w * self.scale_x - sensor_w) < 1e-6
                 and abs(eye_h * self.scale_y - sensor_h) < 1e-6)
        even = abs(self.scale_x - self.scale_y) < 1e-9
        if whole:
            if not even:
                return "anisotropic"
            return "native" if abs(self.scale_x - 1.0) < 1e-9 else "scale"
        return "crop" if even else "crop_anisotropic"


@dataclass(frozen=True, slots=True)
class CaptureMode:
    """One capture configuration for a camera (a row in
    :attr:`CameraSpec.modes`).

    ``width × height`` is the **raw frame** the driver delivers. For
    mono modes that's the single eye; for stereo modes it's the SBS
    composite (per-eye is ``width // 2 × height``). Use the
    :attr:`eye_w` / :attr:`eye_h` properties when you want per-eye
    dimensions regardless of family — that's also what the slug
    encodes (so mono and stereo slugs read uniformly as the eye size
    every user reasons about).

    fps is float because V4L2 advertises fractional rates (7.5, 12.5,
    ...); integer values pass through unchanged.

    Per-spec, exactly one mode should have ``is_default=True``. UI uses
    this to preselect the dropdown entry on first load.

    ``geometry`` says which part of the sensor's picture an eye of the
    mode shows (:class:`ModeGeometry`). A camera offers only the modes
    whose eye is the WHOLE picture at ONE scale (:attr:`CameraSpec.modes`):
    the camera's calibration maps onto them by the plain rescaling rule.
    The firmware advertises more (cropped or unevenly squeezed pictures);
    those are listed in :attr:`CameraSpec.removed_modes` and refused
    (:class:`DepzError` (``mode_not_offered``)).
    """
    width: int
    """Raw frame width in pixels — full SBS for stereo, single-eye for
    mono. Use :attr:`eye_w` for per-eye width regardless of family."""

    height: int
    """Frame height in pixels (SBS doesn't split height; same for mono
    and stereo)."""

    fps: float
    """Declared frame rate. Float to allow V4L2 fractional rates."""

    fourcc: str
    """Wire format: ``"MJPG"`` (compressed) or ``"YUYV"`` (raw 16-bpp)."""

    stereo: bool
    """**Required** — ``True`` for the usual side-by-side stereo case
    (driver delivers a 2-eye SBS frame; pipeline splits at
    ``width // 2``), ``False`` when the driver delivers a single-eye
    frame at this mode (no SBS to split). Required (no default) so
    spec authors can't forget it: forgetting silently routes a mono
    frame through the SBS-split path and corrupts every downstream
    stage."""

    is_default: bool = False
    """Exactly one mode per spec carries ``True`` — UI preselects this
    on first load."""

    geometry: ModeGeometry | None = None
    """Where an eye of this mode lies on the sensor's picture (measured
    per frame size; the same for every rate and format). ``None`` on a
    mode a caller builds by hand: :meth:`CameraSpec.geometry_of` then
    takes the spec's mode of the same frame size."""

    # ── Derived: per-eye dimensions (uniform across mono/stereo) ────

    @property
    def mono(self) -> bool:
        """Convenience inverse of :attr:`stereo`. Most code branches on
        the mono case (the special path); the field stays ``stereo``
        because that's how spec authors think about the common one."""
        return not self.stereo

    @property
    def eye_w(self) -> int:
        """Per-eye width — :attr:`width` for mono modes (the whole
        frame is one eye), ``width // 2`` for stereo SBS."""
        return self.width // 2 if self.stereo else self.width

    @property
    def eye_h(self) -> int:
        """Per-eye height — equals :attr:`height` (SBS doesn't split
        vertically). Provided as a sibling of :attr:`eye_w` so callers
        can write ``mode.eye_w, mode.eye_h`` symmetrically."""
        return self.height

    @property
    def slug(self) -> str:
        """Compact wire identifier: ``"{eye_w}x{eye_h}@{fps}/{FOURCC}"``,
        with ``/stereo`` appended when :attr:`stereo` is ``True``.

        **Per-eye semantics**: the W×H in the slug is the dimension a
        user actually sees in the UI label and reasons about (the
        rectified canvas / per-eye crop), not the raw SBS frame from
        the driver. Mono and stereo slugs read uniformly:

            "1280x720@30/MJPG/stereo"   # stereo, eye 1280×720 (raw SBS 2560×720)
            "640x360@7.5/YUYV/stereo"   # stereo, eye 640×360  (raw SBS 1280×360)
            "1280x720@10/MJPG"          # mono,   eye 1280×720 (raw 1280×720)

        The ``/stereo`` suffix disambiguates families with the same
        eye size — `1280x720@10/MJPG` (mono single-eye) is a different
        mode from `1280x720@10/MJPG/stereo` (SBS where each eye is
        1280×720, raw frame 2560×720). Stable across SDK versions —
        :meth:`CameraSpec.get_mode` parses it back, so UI dropdown
        values double as round-trip keys without a separate id table.
        """
        # `:g` strips trailing zeros: 30.0 → "30", 7.5 → "7.5".
        fps_str = f"{self.fps:g}"
        base = f"{self.eye_w}x{self.eye_h}@{fps_str}/{self.fourcc}"
        return f"{base}/stereo" if self.stereo else base
