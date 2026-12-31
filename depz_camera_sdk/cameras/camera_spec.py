# SPDX-License-Identifier: Apache-2.0
"""The camera families' specifications (the reference's ``cameras.camera_spec``) over
``depz_camera_family_modes_count`` / ``_at``: each family's offered capture modes, without
a camera, and its controls (``depz_camera_family_controls_count`` / ``_at`` /
``_enum_member``).
The modes the firmware advertises but the SDK does not offer (the reference's
``removed_modes``) come from ``depz_camera_family_mode``: ``get_mode`` gives
``mode_not_offered`` for them, ``not_found`` for an unknown slug."""
from __future__ import annotations

from dataclasses import dataclass
from typing import Optional

from .. import _native
from .._controls import Control
from ..errors import DepzError, ErrorCode
from ._modes import MODE_KINDS, OFFERED_KINDS, CaptureMode, ModeGeometry

__all__: list = []          # internal, as the reference's

_ = (MODE_KINDS, OFFERED_KINDS, ModeGeometry)   # the reference's names, here too


def _mode(d: dict) -> CaptureMode:
    from . import _capture_mode
    return _capture_mode(d)


# what the SDK's automatic exposure adds to a camera's controls
_AUTOMATIC_EXPOSURE = frozenset({"exposure_ms", "exposure_min_ms", "exposure_max_ms", "gain_min", "gain_max",
                                 "exposure_priority", "exposure_lock"})


@dataclass(frozen=True, slots=True)
class CameraSpec:
    """A camera family's capture modes (and controls, see the module)."""

    camera_family: str
    modes: "tuple[CaptureMode, ...]"
    mono: bool = False

    @property
    def controls(self):
        """The camera's own controls on this host: :func:`camera_family_controls` without the settings
        of the SDK's automatic exposure."""
        return tuple(c for c in camera_family_controls(self.camera_family)
                     if c.name not in _AUTOMATIC_EXPOSURE)

    @property
    def platform_controls(self):
        return self.controls

    @property
    def default_mode(self) -> CaptureMode:
        defaults = [m for m in self.modes if m.is_default]
        if len(defaults) != 1:
            raise DepzError(ErrorCode.INTERNAL,
                            f"CameraSpec must have exactly one default mode; found {len(defaults)} "
                            f"(model={self.camera_family!r})",
                            {"camera_family": self.camera_family, "defaults": len(defaults)})
        return defaults[0]

    def get_mode(self, slug: str) -> CaptureMode:
        """The offered mode of this slug; :class:`DepzError` ``mode_not_offered`` for a mode
        the firmware advertises but the SDK does not offer (``depz_camera_family_mode``),
        ``not_found`` (details ``mode``, ``camera_family``, as the reference) if no mode matches."""
        for m in self.modes:
            if m.slug == slug:
                return m
        try:
            return _mode(_native.family_mode(self.camera_family, str(slug)))
        except DepzError as e:
            if e.code is not ErrorCode.NOT_FOUND:
                raise
        raise DepzError(ErrorCode.NOT_FOUND,
                        f"no mode {slug!r} in spec {self.camera_family!r}; "
                        f"available slugs: {[m.slug for m in self.modes]}",
                        {"mode": str(slug), "camera_family": self.camera_family})


def spec_by_camera_family(camera_family: Optional[str]) -> Optional[CameraSpec]:
    """The spec of a camera family (``"varius"``, ...), or ``None`` for another."""
    if not camera_family:
        return None
    modes = tuple(_mode(d) for d in _native.family_modes(str(camera_family)))
    if not modes:
        return None
    return CameraSpec(camera_family=str(camera_family), modes=modes,
                      mono=not any(m.stereo for m in modes))


def camera_family_controls(camera_family: str) -> "tuple[Control, ...]":
    """The controls of a camera family on this host (names, ranges,
    defaults, automatic switches; ``value`` is ``None``) — what
    :attr:`CameraInfo.controls` has, without a camera attached, and where the SDK runs the
    automatic exposure its settings (``exposure_max_ms`` ...), with the exposures of its default
    mode (an open camera's ``list_camera_controls`` has those of the mode it runs in). ``()`` for an unknown family."""
    from ..pipeline.handles import _control
    return tuple(_control(d) for d in _native.camera_family_controls(str(camera_family)))


DEPZ_VARIUS = spec_by_camera_family("varius")
DEPZ_MINIMA = spec_by_camera_family("minima")
DEPZ_CLARITY = spec_by_camera_family("clarity")
DEPZ_ODIN = spec_by_camera_family("odin")
DEPZ_ODIN_MINI = spec_by_camera_family("odin_mini")
