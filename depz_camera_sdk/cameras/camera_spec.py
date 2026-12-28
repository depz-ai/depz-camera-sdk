"""CameraSpec — firmware-class description + per-class registry +
the value types it composes.

A :class:`CameraSpec` (internal to the SDK: a program sees
:attr:`CameraInfo.modes` and :attr:`CameraInfo.controls`) describes one
camera firmware class: its :class:`CaptureMode`'s and its camera controls
(:class:`~depz_camera_sdk._controls.Control` rows). Per-class instances
live in the sibling ``depz_*.py`` files (``DEPZ_VARIUS`` etc.) and are
stitched into :data:`REGISTRY` here for family → spec lookup at runtime.

Per-platform IDs (V4L2 CIDs on Linux, DirectShow property keys on
Win32, AVFoundation keys on macOS) live in each platform backend's
own canonical-name → id map — *not* on these dataclasses. New
backends add a new map; the spec stays platform-neutral.

Calibration is NOT in :class:`CameraSpec` — calibration is per-instance,
lives on each :class:`CameraInfo`, read from the camera itself. Spec describes the firmware class only.
"""

__all__: list = []          # internal: the API is the package's __all__


from dataclasses import dataclass, replace
from typing import TYPE_CHECKING, Optional

from .._controls import Control
from ..errors import DepzError, ErrorCode

if TYPE_CHECKING:
    from depz_camera_metadata_codec.codec import CameraModel


# ───────────────────────────── Mode geometry ─────────────────────────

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
    """For a single-eye mode of a two-eye camera: which sensor it shows,
    ``"left"`` or ``"right"``. Empty otherwise."""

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


# ───────────────────────────── Errors ────────────────────────────────


# ───────────────────────────── Capture mode ──────────────────────────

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

    geometry: "ModeGeometry | None" = None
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


@dataclass(frozen=True, slots=True)
class HiddenMode:
    """A mode the firmware has for ONE kind of program outside the SDK (:attr:`reason`). The SDK and the viewer
    never offer or open it: its picture is not an image as it stands.

    The camera codes a normal pair (:attr:`pair`, both eyes side by side, each the sensor's whole picture at one
    scale) and only the size in the JPEG header says ``width × height``. A decoder then lays the pair's
    :attr:`tile` blocks out in lines of the wrong length. In reading order tile ``k`` stands at column
    ``k % (width / tile_w)``, row ``k // (width / tile_w)`` of the picture and belongs at column
    ``k % (pair_w / tile_w)``, row ``k // (pair_w / tile_w)`` of the pair; what is left over at the end is blank."""
    width: int
    height: int
    fps: float
    fourcc: str
    pair: tuple[int, int]
    tile: tuple[int, int]
    reason: str
    """Who it is for. ``"firefox_linux"``: Firefox on Linux opens a camera only in a fixed list of sizes,
    and none of them holds both eyes."""

    @property
    def slug(self) -> str:
        return f"{self.pair[0] // 2}x{self.pair[1]}@{self.fps:g}/{self.fourcc}/stereo/tiles"


FIREFOX_LINUX = HiddenMode(960, 720, 30, "MJPG", pair=(1536, 432), tile=(16, 8), reason="firefox_linux")
"""768×432 per eye. No camera lists a 960×720 of its own, so a page knows the mode by its size."""


# ───────────────────────────── CameraSpec ────────────────────────────

@dataclass(frozen=True, slots=True)
class CameraSpec:
    """Curated description of one camera firmware-class. Identified
    by its :attr:`camera_family` — a camera's serial prefix names its
    camera model, and that its family (:func:`spec_for_camera`, through the
    catalog: ``contracts/camera_models.json``).
    """
    modes: tuple[CaptureMode, ...]
    """The capture modes the SDK offers: each eye is the sensor's whole
    picture at one scale (:class:`ModeGeometry`, kind ``native`` or
    ``scale``). A spec with any other mode here is refused when built."""

    controls: tuple[Control, ...]
    """V4L2/Linux control table — the canonical one. ``min`` / ``max`` /
    ``step`` / ``default`` are in V4L2 units."""

    windows_controls: tuple[Control, ...] = ()
    """Windows/DirectShow control table — the same controls as
    :attr:`controls`, but with the units/ranges DirectShow reports.
    Notably ``exposure`` is log2(seconds) on Windows, not V4L2's 100µs
    units; ``power_line_frequency`` has no DirectShow property and is
    absent. Empty ⇒ no Windows-specific table (callers fall back to
    :attr:`controls`). Never branch on this directly — read
    :attr:`platform_controls`."""

    camera_family: str = ""
    """The camera family: ``"varius"``, ``"minima"``, ``"clarity"``,
    ``"odin"``, ``"odin_mini"`` (``depz_camera_metadata_codec.codec.CAMERA_FAMILIES``)."""

    mono: bool = False
    """``True`` for a camera with ONE eye (DEPZ Odin, Odin Mini): every
    mode is single-eye, the calibration is of one eye, there is no
    correction and no recalibration, and depth comes from a monocular
    network (``list_models()``: ``mono``; the recommended one has
    ``default_for == "mono"``). Mono or
    stereo is the model's (``depz_camera_metadata_codec.codec.MONO_FAMILIES``)."""

    sensor_eye: tuple[int, int] = (0, 0)
    """``(width, height)`` of one eye's whole picture — the image size a
    camera's calibration is for (Varius, Minima 1280×720; Clarity, Odin
    1920×1080). Every :class:`ModeGeometry` is in its pixels."""

    white_balance_settle_frames: int = 0
    """The frames the camera's automatic white balance needs in a new stream before it can be locked: both eyes
    then have the same colours, those of the present light (:mod:`..sources.white_balance`); 0: a lock holds as it
    is. MEASURED on a Varius, a Minima and a Clarity (2026-12-26): settled within 3 % after 45 frames at most (1.5 s
    at 30 fps, 2.8 s at 15 fps, 3.8 s at 5 fps: 19 frames); twice that is taken. A lock after 8 frames held the
    tint of an exposure that was still settling."""

    removed_modes: tuple[CaptureMode, ...] = ()
    """Modes the firmware advertises to the operating system (and so to
    browsers and other programs) that the SDK does NOT offer: a crop of
    the sensor's picture, or the whole picture squeezed unevenly. Their
    :attr:`CaptureMode.geometry` records what each one shows. Asking for
    one raises :class:`DepzError` (``mode_not_offered``); removing them from the
    camera's USB descriptors needs a firmware change."""

    fast_modes: tuple[CaptureMode, ...] = ()
    """Modes faster than 30 frames per second that only a newer firmware has: a camera offers them
    besides :attr:`modes` from :attr:`fast_modes_firmware` on (:func:`spec_of_camera`). The default
    mode is never one of them."""

    fast_removed_modes: tuple[CaptureMode, ...] = ()
    """What :attr:`removed_modes` are to :attr:`modes`, of the same firmware."""

    fast_modes_firmware: Optional[int] = None
    """The first firmware number of the family whose cameras have :attr:`fast_modes`; ``None``: no
    firmware has them yet, no camera offers one. The number is the flasher's (``fast_modes_from`` of
    the family's ``model.json``, by ``codec.FAST_MODES_FIRMWARE``)."""

    fast_modes_firmware_turned_eyes: Optional[int] = None
    """:attr:`fast_modes_firmware` of a camera with turned eyes (a Varius V): its firmware has numbers of
    its own, and before this one its turned sensor could not run the fast modes."""

    fast_modes_turned_eyes: tuple[CaptureMode, ...] = ()
    """Those of :attr:`fast_modes` a camera with turned eyes offers. A Varius V: 60, not 90 frames per second.
    Its firmware has 90 too, but there the picture of the turned sensor lies a quarter to a half of a pixel
    lower than the other eye's, along the baseline: a wrong distance. The sensor has no setting without it."""

    turned_eyes: bool = False
    """The spec of a camera with turned eyes that has the fast modes (:meth:`with_fast_modes`): what is left in
    :attr:`fast_modes` is what its firmware has and the SDK does not offer (``mode_not_offered``)."""

    withdrawn_modes: tuple[CaptureMode, ...] = ()
    """Modes a released SDK offered and this one no longer does: no camera offers them, but a recording made
    in one opens and keeps the exposures of its rate (:func:`spec_of_recording`)."""

    hidden_modes: tuple[HiddenMode, ...] = ()
    """Modes for programs outside the SDK (:class:`HiddenMode`): data for the contract and the web page,
    never offered, not known to :meth:`get_mode`."""

    hidden_modes_firmware: Optional[int] = None
    """The first firmware number of the family with :attr:`hidden_modes`; ``None``: no firmware has them yet."""

    calibration_strip_firmware: Optional[int] = None
    """The first firmware number of the family whose cameras send their calibration in the first pictures of a
    stream (``contracts/first-frames``); ``None``: no firmware does yet. Such a camera's calibration is never
    asked of the website."""

    def __post_init__(self) -> None:
        if not self.modes:
            return
        for m in self.modes + self.fast_modes + self.withdrawn_modes:
            kind = self.mode_kind(m)
            if kind not in OFFERED_KINDS:
                raise DepzError(ErrorCode.INVALID_ARGUMENT,
                    f"spec {self.camera_family!r}: mode {m.slug} is a {kind} of the "
                    f"sensor's picture; only {OFFERED_KINDS} may be offered "
                    f"(put it in removed_modes)")
        for m in self.removed_modes + self.fast_removed_modes:
            if self.mode_kind(m) in OFFERED_KINDS:
                raise DepzError(ErrorCode.INVALID_ARGUMENT,
                    f"spec {self.camera_family!r}: removed mode {m.slug} is a whole "
                    f"picture at one scale; offer it instead")
        for h in self.hidden_modes:
            (w, ht), (tw, th) = h.pair, h.tile
            whole = ModeGeometry(self.sensor_eye[0] / (w // 2), self.sensor_eye[1] / ht)
            if (whole.kind(w // 2, ht, *self.sensor_eye) not in OFFERED_KINDS or w % (2 * tw) or ht % th
                    or h.width % tw or h.height % th or w * ht > h.width * h.height
                    or any((m.width, m.height) == (h.width, h.height) for m in
                           self.modes + self.removed_modes + self.fast_modes + self.fast_removed_modes)):
                raise DepzError(ErrorCode.INVALID_ARGUMENT,
                    f"spec {self.camera_family!r}: hidden mode {h.slug} must hold the whole picture of both eyes "
                    f"at one scale, in whole tiles, in a frame size of its own")

    def sends_calibration_strip(self, firmware: Optional[int]) -> bool:
        """Whether a camera of this family on this firmware number (``None``: unknown, then not) sends its
        calibration in a stream's first pictures (:attr:`calibration_strip_firmware`)."""
        return self.calibration_strip_firmware is not None and firmware is not None \
            and firmware >= self.calibration_strip_firmware

    def has_fast_modes(self, model: "CameraModel", firmware: Optional[int]) -> bool:
        """Whether a camera of this family, ``model`` its catalog model, has the fast modes on this
        firmware number. An unknown firmware (``None``) has not; a camera with turned eyes (a Varius V)
        has a first number of its own (:attr:`fast_modes_firmware_turned_eyes`)."""
        since = self.fast_modes_firmware_turned_eyes if any(model.eye_rotations_deg) else self.fast_modes_firmware
        return bool(self.fast_modes) and since is not None and firmware is not None and firmware >= since

    def with_fast_modes(self, turned_eyes: bool = False) -> "CameraSpec":
        """The spec of a camera whose firmware has the fast modes: they follow the others. ``turned_eyes``: a
        camera with turned eyes offers :attr:`fast_modes_turned_eyes` of them."""
        added = self.fast_modes_turned_eyes if turned_eyes else self.fast_modes
        return replace(self, modes=self.modes + added, fast_modes=tuple(m for m in self.fast_modes if m not in added), turned_eyes=turned_eyes,
                       removed_modes=self.removed_modes + self.fast_removed_modes, fast_removed_modes=())

    def with_known_modes(self) -> "CameraSpec":
        """The spec a recording is read with: the fast modes and the withdrawn ones follow the others."""
        fast = self.with_fast_modes()
        return replace(fast, modes=fast.modes + fast.withdrawn_modes, withdrawn_modes=())

    def geometry_of(self, mode: CaptureMode) -> ModeGeometry:
        """The :class:`ModeGeometry` of ``mode``: its own, else that of the
        spec's mode (offered or removed) of the same frame size and kind
        (stereo or not); for a frame size the spec does not list, the whole
        picture scaled to the eye (which :meth:`mode_kind` then judges)."""
        if mode.geometry is not None:
            return mode.geometry
        for m in self.modes + self.removed_modes:
            if (m.width, m.height, m.stereo) == (mode.width, mode.height, mode.stereo) \
                    and m.geometry is not None:
                return m.geometry
        sw, sh = self.sensor_eye
        return ModeGeometry(sw / mode.eye_w if sw else 1.0,
                            sh / mode.eye_h if sh else 1.0)

    def mode_kind(self, mode: CaptureMode) -> str:
        """How an eye of ``mode`` relates to the sensor's whole picture:
        one of :data:`MODE_KINDS` (``ModeGeometry.kind``)."""
        sw, sh = self.sensor_eye
        if not sw:
            raise DepzError(ErrorCode.INVALID_ARGUMENT, f"spec {self.camera_family!r} has no sensor_eye")
        return self.geometry_of(mode).kind(mode.eye_w, mode.eye_h, sw, sh)

    def check_offered(self, mode: CaptureMode, what: str = "") -> None:
        """Raise :class:`DepzError` (``mode_not_offered``) unless an eye of ``mode`` is
        the sensor's whole picture at one scale, and for a fast mode this
        camera's firmware does not have (the camera would send the frame size
        at another rate). ``what`` (e.g. a recording's path) prefixes the message."""
        kind = self.mode_kind(mode)
        if any(m.slug == mode.slug for m in self.withdrawn_modes):
            raise DepzError(
                ErrorCode.MODE_NOT_OFFERED,
                f"{what + ': ' if what else ''}the SDK no longer offers the capture mode {mode.slug} of the "
                f"{self.camera_family}",
                {"mode": mode.slug, "camera_family": self.camera_family,
                 "offered": [m.slug for m in self.modes]})
        if self.turned_eyes and any(m.slug == mode.slug for m in self.fast_modes):
            raise DepzError(
                ErrorCode.MODE_NOT_OFFERED,
                f"{what + ': ' if what else ''}the SDK does not offer the capture mode {mode.slug} on a {self.camera_family} "
                "with turned eyes: the two eyes' pictures lie up to half a pixel apart in it, a wrong distance",
                {"mode": mode.slug, "camera_family": self.camera_family,
                 "offered": [m.slug for m in self.modes]})
        if self.fast_modes_firmware is not None and any(m.slug == mode.slug for m in self.fast_modes):
            raise DepzError(
                ErrorCode.MODE_NOT_OFFERED,
                f"{what + ': ' if what else ''}this {self.camera_family} does not have the capture "
                f"mode {mode.slug}: its firmware is not one with the fast modes",
                {"mode": mode.slug, "camera_family": self.camera_family,
                 "offered": [m.slug for m in self.modes]})
        if kind in OFFERED_KINDS:
            return
        why = {"anisotropic": "the whole picture squeezed unevenly",
               "crop": "a crop of the picture",
               "crop_anisotropic": "a crop of the picture, squeezed unevenly",
               }[kind]
        g = self.geometry_of(mode)
        side = f", the {g.eye} eye" if g.eye else ""
        raise DepzError(
            ErrorCode.MODE_NOT_OFFERED,
            f"{what + ': ' if what else ''}capture mode {mode.slug} of the "
            f"{self.camera_family} shows {why}{side}",
            {"mode": mode.slug, "camera_family": self.camera_family, "kind": kind,
             "eye": g.eye, "scale": [g.scale_x, g.scale_y], "crop": [g.crop_x, g.crop_y],
             "sensor_eye": list(self.sensor_eye), "offered": [m.slug for m in self.modes]})

    @property
    def platform_controls(self) -> tuple[Control, ...]:
        """Camera controls for the *current* host OS. Windows reports
        different units/ranges for some controls than V4L2 — see
        :attr:`windows_controls`. Returns :attr:`controls` on Linux, and
        on Windows when no :attr:`windows_controls` table is set.

        This is the accessor every consumer should use; :attr:`controls`
        and :attr:`windows_controls` are the raw per-platform tables."""
        import sys
        if sys.platform == "win32" and self.windows_controls:
            return self.windows_controls
        return self.controls

    @property
    def default_mode(self) -> CaptureMode:
        """The single :class:`CaptureMode` flagged ``is_default=True``
        — what the UI preselects on first load and what
        ``CameraSource(cam)`` falls back to if no explicit mode is
        passed. Spec invariant: exactly one mode must be marked
        default; raises :class:`DepzError` (``internal``) otherwise so a malformed
        spec fails loudly at use site instead of silently picking the
        first match."""
        defaults = [m for m in self.modes if m.is_default]
        if len(defaults) != 1:
            raise DepzError(
                ErrorCode.INTERNAL,
                f"CameraSpec must have exactly one default mode; "
                f"found {len(defaults)} (model={self.camera_family!r})",
                {"camera_family": self.camera_family, "defaults": len(defaults)})
        return defaults[0]

    def get_mode(self, slug: str) -> CaptureMode:
        """Look up one :class:`CaptureMode` by its :attr:`CaptureMode.slug`.

        Slug format is ``"{eye_W}x{eye_H}@{fps}/{FOURCC}"``, with
        ``/stereo`` appended for stereo modes (see
        :attr:`CaptureMode.slug`). Use this when round-tripping a mode
        through the wire (UI dropdown values, RPC params, the
        ``CAPTURE_MODE`` tag of an MKV recording) — saves
        re-introspecting the spec by matching W/H/fps/fourcc/stereo.

        Raises :class:`DepzError` (``mode_not_offered``) for a mode the firmware
        advertises but the SDK does not offer (:attr:`removed_modes`, :attr:`turned_eyes`), and
        ``not_found`` if no mode matches; the message lists every
        available slug for the spec so a typo is easy to spot."""
        for m in self.modes:
            if m.slug == slug:
                return m
        for m in self.removed_modes + (self.fast_modes if self.turned_eyes else ()):
            if m.slug == slug:
                self.check_offered(m)
        raise DepzError(ErrorCode.NOT_FOUND,
            f"no mode {slug!r} in spec {self.camera_family!r}; "
            f"available slugs: {[m.slug for m in self.modes]}",
            {"mode": str(slug), "camera_family": self.camera_family})


def split_advertised(advertised: "tuple[CaptureMode, ...] | list[CaptureMode]",
                     geometry: "dict[tuple[int, int, bool], ModeGeometry]",
                     sensor_eye: tuple[int, int],
                     ) -> tuple[tuple[CaptureMode, ...], tuple[CaptureMode, ...]]:
    """``(modes, removed_modes)`` of a spec (or its fast ones) from the modes its firmware
    advertises and the measured geometry of each frame size, keyed
    ``(width, height, stereo)`` (one geometry for every rate and format of
    a frame size). Each mode gets its geometry; the ones whose eye is the
    sensor's whole picture at one scale are offered, the others removed.
    Order is kept."""
    offered, removed = [], []
    for m in advertised:
        g = geometry[(m.width, m.height, m.stereo)]
        m = replace(m, geometry=g)
        kind = g.kind(m.eye_w, m.eye_h, *sensor_eye)
        (offered if kind in OFFERED_KINDS else removed).append(m)
    return tuple(offered), tuple(removed)


# ─────────────────────── Per-class spec registry ─────────────────────

# Imported AFTER CameraSpec so the per-class literal modules can
# `from .camera_spec import CameraSpec, CaptureMode`.
from .depz_clarity import DEPZ_CLARITY  # noqa: E402
from .depz_minima import DEPZ_MINIMA   # noqa: E402
from .depz_odin import DEPZ_ODIN       # noqa: E402
from .depz_odin_mini import DEPZ_ODIN_MINI  # noqa: E402
from .depz_varius import DEPZ_VARIUS   # noqa: E402


REGISTRY: tuple[CameraSpec, ...] = (
    DEPZ_VARIUS, DEPZ_MINIMA, DEPZ_CLARITY,
    DEPZ_ODIN, DEPZ_ODIN_MINI,
)


def spec_by_camera_family(camera_family: Optional[str],
                          registry: tuple[CameraSpec, ...] = REGISTRY,
                          ) -> Optional[CameraSpec]:
    """The spec of a camera family (``"varius"``, ...), else ``None``."""
    if not camera_family:
        return None
    return next((s for s in registry if s.camera_family == camera_family), None)


def spec_of_camera(model: "Optional[CameraModel]", firmware: Optional[int]) -> Optional[CameraSpec]:
    """The spec of a camera of this catalog model on this firmware number: its family's, with the fast
    modes when that firmware has them (:meth:`CameraSpec.has_fast_modes`). ``None`` for no model and an
    unknown family."""
    if model is None:
        return None
    spec = spec_by_camera_family(model.camera_family)
    if spec is None or not spec.has_fast_modes(model, firmware):
        return spec
    return spec.with_fast_modes(any(model.eye_rotations_deg))


def spec_of_recording(camera_family: Optional[str], mode_slug: str) -> Optional[CameraSpec]:
    """The spec a recording is read with: its camera family's, with the fast and the withdrawn modes when it
    was made in one (``mode_slug``: its ``CAPTURE_MODE``) - the file says what the camera had."""
    spec = spec_by_camera_family(camera_family)
    if spec is not None and any(m.slug == mode_slug for m in spec.fast_modes + spec.fast_removed_modes + spec.withdrawn_modes):
        return spec.with_known_modes()
    return spec


def camera_family_controls(camera_family: str) -> "tuple[Control, ...]":
    """The controls of a camera family on this host (names, ranges,
    defaults, automatic switches; ``value`` is ``None``) — what
    :attr:`CameraInfo.controls` has, without a camera attached, and where the SDK runs the
    automatic exposure its settings (``exposure_max_ms`` ...), with the exposures of its default
    mode (an open camera's ``list_camera_controls`` has those of the mode it runs in). ``()`` for an unknown family."""
    from ..timing.auto_exposure import offered
    from ..timing.exposure_controls import family_exposure_rows
    spec = spec_by_camera_family(camera_family)
    if spec is None:
        return ()
    rows = spec.platform_controls
    if not offered(camera_family):
        return rows
    mode = next(m for m in spec.modes if m.is_default)
    mains = next(c.default for c in spec.controls if c.name == "power_line_frequency")    # Windows has none
    return (*rows, *family_exposure_rows(camera_family, mode, int(mains)))


def camera_family_modes(camera_family: str) -> "tuple[CaptureMode, ...]":
    """The capture modes the SDK offers for every camera of a family (width,
    height, fps, fourcc, the default one, mono or stereo), without a camera
    attached. A camera with a newer firmware may have more:
    :attr:`CameraInfo.modes`. ``()`` for an unknown family."""
    spec = spec_by_camera_family(camera_family)
    return spec.modes if spec is not None else ()


def spec_for_camera(serial: Optional[str],
                    registry: tuple[CameraSpec, ...] = REGISTRY,
                    ) -> Optional[CameraSpec]:
    """The spec of an attached camera: by the model its ``serial`` names
    (a valid serial's prefix is the catalog variant's: ``"VRX6L1PSJ4"`` →
    ``"varius"``, ``depz_camera_metadata_codec.codec.camera_model_of_serial``). ``None`` for a
    serial that names no model. A Varius V (the Varius with the sensors
    turned, ``camera_model_of_serial(serial).eye_rotations_deg``) has the Varius spec."""
    from depz_camera_metadata_codec.codec import camera_model_of_serial
    cm = camera_model_of_serial(serial) if serial else None
    model = cm.camera_family if cm else None
    if model is None:
        return None
    return next((s for s in registry if s.camera_family == model), None)
