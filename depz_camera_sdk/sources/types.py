# SPDX-License-Identifier: Apache-2.0
"""Source-side value types — produced by :class:`FrameSource` and
consumed by the rest of the SDK.

:class:`RawFrame` is what a source's ``grab()`` returns each iteration
(packet bytes + timestamp). :class:`SourceInfo` is what ``open()``
returns — the geometry + identity descriptor of the configured stream.
Both live here because sources are the producers; the pipeline
imports these types downstream from sources, which keeps the
dependency direction clean.
"""

__all__: list = []          # internal: the API is the package's __all__


from dataclasses import dataclass
from typing import TYPE_CHECKING, ClassVar, Optional, Union

if TYPE_CHECKING:
    import numpy as np
    from ..timing.uvc_meta import UvcFrameTime


@dataclass(slots=True)
class RawFrame:
    """Raw frame straight from a FrameSource — packet bytes + a single
    timestamp.

    ``payload`` is the source's wire bytes — MJPEG packet for MJPG
    captures, raw YUYV frame for YUYV captures. Suitable for either
    decode (cv2.imdecode for MJPG) or fan-out to recorder (no
    re-encode).

    ``pts_us`` is microseconds since stream start on the capture
    library's clock (:attr:`SourceInfo.clock_domain`). Source-local —
    integer math, no rounding. A live camera anchors at the frame time
    the capture library gave its first frame (Linux: the kernel's V4L2
    timestamp, CLOCK_MONOTONIC: when the driver handled the frame's first
    packet, 0..4 ms late; Windows / macOS: DirectShow's / AVFoundation's
    own frame time); replay anchors at the MKV stream start (== container
    PTS, milliseconds).

    Absolute time on that clock is ``source.t0_monotonic_ns + pts_us *
    1000``; UTC ``source.t0_utc_ns + pts_us * 1000``. Neither says when
    the frame was EXPOSED (tens of ms earlier, row by row): that is
    :attr:`timing` (:class:`FrameTiming`), on a host clock a program can
    read, with its uncertainty.
    """
    payload: bytes
    """Raw wire bytes — MJPEG packet (or YUYV frame on YUYV captures).
    Suitable for ``cv2.imdecode`` or fan-out to recorder without
    re-encode."""

    pts_us: int
    """Microseconds since stream start on the source's clock domain.
    Source-local — integer math, no rounding. Combine with
    ``source.t0_monotonic_ns`` for absolute time."""

    sequence: int
    """The source's frame counter, from 1, never reset. A camera: the frames
    captured, a gap is frames this program did not take or that came damaged.
    A recording: the grabs; not the same as ``source_frame_idx``."""

    source_frame_idx: Optional[int] = None
    """Replay-only: index in the recording's frame index, set by
    ``MkvSource``. ``None`` on live."""

    timing: "Optional[FrameTiming]" = None
    """When the frame was exposed, on the host clock (:class:`FrameTiming`):
    a live camera's every frame; a recording's of schema 5. ``None`` from a
    recording of schema 4 (it holds no such record) and from a source
    that does not time its frames."""

    device_time: "Optional[UvcFrameTime]" = None
    """The raw camera-clock record the frame's timing was made from (Linux:
    the frame's UVC payload headers summed up,
    :class:`~depz_camera_sdk.timing.uvc_meta.UvcFrameTime`); ``None`` when the
    system gave none. For recording and diagnostics."""

    frame_record: "Optional[CameraFrameRecord]" = None
    """The camera's own record the frame's exposure was taken from
    (:class:`CameraFrameRecord`: a DEPZ Odin with the firmware feature
    frame-info, Linux) - this frame's, or a neighbour's when this frame's had
    not been read yet - or the block a stereo camera writes into its MJPG
    pictures (a Varius from firmware 6 on, a Varius V from 7, a Minima from 5, a Clarity from 4);
    ``None`` when the exposure came from the controls.
    For recording and diagnostics."""


@dataclass(frozen=True, slots=True)
class CameraFrameRecord:
    """What a camera recorded itself about one frame of its sensor
    (``contracts/frame-info``: a DEPZ Odin with the firmware feature
    frame-info keeps it for every frame; ``contracts/frame-block``: a Varius
    writes it into its pictures): the exposure and the frame length
    in sensor lines. ``contracts/camera-timing/timing.json`` gives the line
    time of each mode."""

    frame: int
    """The number of the stream's frame this record belongs to (the frame
    timer's sequence: the driver's, from 0 at the stream's start)."""

    counter: int
    """The camera's frame counter of the record (frames since it started
    streaming after power-up; the low 16 bits kept on the camera,
    unwrapped by the reader)."""

    exposure_lines: int
    """The exposure of that frame, sensor lines."""

    frame_length_lines: int
    """The frame length (VTS) of that frame, sensor lines."""


@dataclass(frozen=True, slots=True)
class FrameTiming:
    """When a frame was exposed, row by row, on the host clock.

    A DEPZ camera has a rolling shutter: sensor row ``y`` (``y`` = 0 at the top of
    the captured frame, before any turn of a Varius V's eyes) was exposed from
    ``exposure_start_ns + y * row_time_ns`` for ``exposure_ns``. :attr:`exposure_end_ns`
    is the end of the last row's.

    These rows are those of the CAPTURED frame (:attr:`rows` of them, per eye), not of a
    picture you hold: that one may be scaled, turned or rectified. When a pixel of it was
    exposed says :meth:`FramePacket.point_time_ns`.

    Times are integer nanoseconds on the host clock :attr:`clock_domain`
    (:func:`depz_camera_sdk.host_clock_ns` reads it now); UTC is
    ``t + utc_offset_ns``. How good they are says
    :attr:`timestamp_uncertainty_ns` (when rows were read out) and
    :attr:`exposure_uncertainty_ns` (how long they were exposed), honestly:
    a camera clock read through the Linux metadata node gives tens of
    microseconds, a frame timed by its arrival milliseconds.
    The model and its constants: ``contracts/camera-timing/``.
    """

    exposure_start_ns: int
    """Start of the exposure of the frame's first row (host clock, ns)."""

    exposure_end_ns: int
    """End of the exposure of the frame's last row = its readout (host clock, ns)."""

    exposure_ns: int
    """How long each row was exposed (the best estimate, ns)."""

    row_time_ns: int
    """Time from one row's readout to the next's (ns; rows of the captured frame)."""

    timestamp_uncertainty_ns: int
    """How far the end of any row's exposure (its readout) may be off (ns): the
    root sum square of the clock sync, the camera's packet grid and the
    model's constants (each provisional constant with its stated half-range);
    for a stereo camera it includes the unknown offset of the right eye."""

    exposure_uncertainty_ns: int
    """How far :attr:`exposure_ns` may be off (ns); 0 when exactly known. The
    start of a row's exposure is off by both uncertainties."""

    clock_domain: str
    """The host clock of the times: ``"linux_monotonic"``,
    ``"windows_qpc"`` (QueryPerformanceCounter: ``time.perf_counter_ns``),
    ``"macos_mach"``."""

    utc_offset_ns: Optional[int]
    """UTC (Unix epoch ns) = host time + this, as taken at capture; ``None``
    when unknown."""

    time_source: str
    """What the times come from: ``"device_clock"`` (the camera's own clock,
    put on the host clock) or ``"arrival"`` (when the system handed the
    frame over; no camera clock available)."""

    rows: int = 0
    """Rows (per eye) of the captured frame the row times count; ``0`` when
    not known (a recording written before 2026-12-04 does not carry it)."""

    gain: Optional[float] = None
    """The camera's ``gain`` control this frame was taken with (its value, not a factor), when it is
    certain: written by this program in manual exposure or by the SDK's automatic, and in force for
    this frame; or said by the camera in the picture (MJPG; a Varius from firmware 6 on,
    a Varius V from 7, a Minima from 5, a Clarity from 4), then in the camera's own automatic too. ``None``:
    not known - the camera's own automatic runs, the value was only read back, or the frame lies between two values."""

    @property
    def mid_exposure_ns(self) -> int:
        """The middle of the frame's exposure (middle row, middle of its
        exposure): one number for those who need one."""
        return (self.exposure_start_ns + self.exposure_end_ns) // 2

    def row_exposure_ns(self, row: int, rows: Optional[int] = None) -> "tuple[int, int]":
        """``(start, end)`` of the exposure of row ``row`` (host clock, ns) of the captured sensor rows;
        for a point of a picture use ``FramePacket.point_time_ns(..., picture=...)``: a picture may be
        turned or rectified, and its rows are then not these. With ``rows``: a row of a frame of
        ``rows`` rows that shows the same picture only smaller (``output_eye``), its centre on the
        captured rows."""
        r = float(row)
        if rows and self.rows and int(rows) != self.rows:
            r = (r + 0.5) * self.rows / int(rows) - 0.5
        start = self.exposure_start_ns + int(round(r * self.row_time_ns))
        return start, start + self.exposure_ns


@dataclass(frozen=True, slots=True)
class PointTime:
    """When points of a picture were exposed (:meth:`FramePacket.point_time_ns`), on the host clock
    of the frame's timing (:attr:`FrameTiming.clock_domain`; UTC: ``+ timing.utc_offset_ns``). One
    point asked: numbers; arrays asked: int64 arrays of their shape."""

    NO_TIME_NS: ClassVar[int] = -2 ** 63
    """What the times of a point without one hold (-2^63, numpy's NaT; :attr:`valid` is False)."""

    start_ns: "Union[int, np.ndarray]"
    """Start of the point's exposure (ns)."""

    middle_ns: "Union[int, np.ndarray]"
    """Middle of the point's exposure (ns): the one to use for a moving camera."""

    end_ns: "Union[int, np.ndarray]"
    """End of the point's exposure = the readout of its row (ns)."""

    valid: "Union[bool, np.ndarray]"
    """False where the point has no time: it is outside the picture (or not a number), outside the lens
    circle, on a pixel of a rectified picture that shows nothing of the eye, or a depth pixel without
    disparity asked in the other eye."""

    uncertainty_ns: int
    """How far :attr:`middle_ns` may be off (ns): the frame's ``timestamp_uncertainty_ns`` and half
    its ``exposure_uncertainty_ns``. Mostly common to all points of a frame: differences between
    its rows are far better."""


@dataclass(frozen=True, slots=True)
class SourceInfo:
    """Geometry + identity descriptor for a live or replayed source (a
    frame source's; the attached camera itself is
    :class:`~depz_camera_sdk.cameras.CameraInfo`)."""

    name: str
    """The camera's name as people see it (kernel-reported on live,
    recorder-stamped on replay)."""

    serial: str
    """DEPZ camera serial. Empty string if unrecognized."""

    width: int
    """Frame width as delivered by the source — full SBS for stereo
    captures (both eyes), single-eye width for mono captures. Use
    :attr:`CaptureMode.eye_w` if you need the per-eye width regardless
    of family."""

    height: int
    """Frame height in pixels (SBS doesn't split height, so this is
    the per-eye height for both stereo and mono)."""

    fps: float
    """The capture rate the mode declares (fractional: 7.5, 12.5, ...) -
    the rate ASKED for, not the one delivered: a DEPZ camera runs slower
    (an Odin 29.35 fps at "30", a Varius 30.0 or 24.9; under auto
    exposure in dim light down to 14-20 fps). Never compute a frame's time
    as ``n / fps``: use ``RawFrame.timing`` (or ``pts_us``)."""

    is_live: bool
    """True for `CameraSource`; False for `MkvSource`. Drives UI flow
    gating."""

    clock_domain: str
    """The clock of ``pts_us`` and ``t0_monotonic_ns`` (the capture
    library's frame times): ``"linux_monotonic"`` (comparable with
    ``time.monotonic_ns()``), ``"windows_dshow"`` (DirectShow's stream time
    in the reference, QPC in the native library: compare only within one
    implementation), ``"macos_avfoundation"`` (not a clock a program can
    read), or, for a recording, what it was
    recorded with (``"unknown"`` when the file does not say): the recording's
    time scale (``CAPTURE_CLOCK_DOMAIN``). Not :attr:`FrameTiming.clock_domain`,
    the host clock a frame's timing is on - when a frame was exposed is
    ``RawFrame.timing``."""

    camera_family: Optional[str] = None
    """The camera family (``"varius"``, ...) of the camera model the
    serial names; ``None`` when unknown. :func:`spec_by_camera_family`
    gives its :class:`CameraSpec`."""


@dataclass(frozen=True, slots=True)
class SourceStats:
    """A frame source's counters (:meth:`FrameSource.stats`), read at one
    moment. All zero for a source that counts nothing (a recording, a
    mock)."""

    frames_captured: int = 0
    """Frames the capture thread has read from the device since the source
    was created. Advances at the camera's own rate whether or not anything
    consumes the frames: a liveness signal independent of a slow or
    stalled pipeline."""

    frames_lost: int = 0
    """Frames the camera sent that the capture did not deliver in the
    current stream: gaps in the driver's frame sequence (Linux only), and
    JPEGs that came with a part of the picture missing."""

    packets_without_time: int = 0
    """Packets the capture library gave without a timestamp (skipped)."""

    frames_skipped_at_start: int = 0
    """Pictures of the current stream that carried the camera's calibration
    as a strip over the first lines: a Varius from firmware 8
    on, a Varius V from 7 on, a Clarity from 2 on, a Minima from 5 on; else 0. Nobody gets them (the pipeline, a recording, the automatic
    exposure). They are not lost: they count in :attr:`frames_captured`,
    not in :attr:`frames_lost`, and take no :attr:`RawFrame.sequence`."""
