# SPDX-License-Identifier: Apache-2.0
"""The schema of DEPZ recordings: what this SDK writes and what it opens.

A recording (``.mkv``, written by :class:`~depz_camera_sdk.recording.recorder.MkvRecorder`;
``contracts/recording/FORMAT.md``) is of schema 6. The SDK opens schema 6 only. A recording
of schema 3 is not opened: ``DepzError`` ``recording_needs_migration`` - the migration
(``depz_camera_tools.recording_migration``; the DEPZ Camera Viewer offers it) rewrites it in
schema 6. Every other schema (1, 2, 4, 5, one newer than this SDK's) and a file without the
schema tag are neither opened nor migrated: ``recording_unsupported``.

Public (a reader's view): :data:`RECORDING_SCHEMA`, the names of the tracks
(:class:`RecordingTrack`) and of the attachment (:class:`RecordingAttachment`), and
:func:`read_recording_info` - the tags and the camera record as :class:`RecordingInfo` and
:class:`RecordedCamera`. ``MkvSource.recording_tracks()`` gives the tracks' packets. The
keys of every packet, the JSON rule and the refusals are internal (one table shared by the
writer, the reader and the vectors tool).
"""
from __future__ import annotations

import json
import logging
import math
from pathlib import Path
from dataclasses import dataclass, field
from enum import Enum
from typing import TYPE_CHECKING, Optional

from ..errors import DepzError, ErrorCode

if TYPE_CHECKING:
    from ..pipeline.types import Correction

# A public module (contracts/sdk/public_surface.json): what a reader of a recording needs - the
# schema, the names of its tracks and attachment, and its tags and camera record as records. The
# rest of the layout (the keys of every packet, the JSON rule, the refusals) is internal.
__all__ = ["RECORDING_SCHEMA", "RecordingTrack", "RecordingAttachment", "RecordedCamera",
           "RecordingInfo", "read_recording_info", "recording_json"]

_LOGGER = logging.getLogger("depz_camera_sdk.sources.recording_schema")

RECORDING_SCHEMA = 6
"""The schema of the recordings this SDK writes - and the only one it opens."""
_MIGRATED_SCHEMAS = (3,)
"""The schemas the migration rewrites in schema 6 (``depz_camera_tools.recording_migration``).
Schemas 4 and 5 (2026-12-02 / 2026-12-03) are not migrated: the owner's decision."""
_SCHEMA_TAG = "RECORDING_SCHEMA_VERSION"


class RecordingTrack(str, Enum):
    """The tracks of a recording (subtitle streams found by this ``title``;
    ``contracts/recording/FORMAT.md`` section 4), in the order the writer
    declares them. A ``str``: it compares with its value."""

    CALIBRATION = "calibration"
    """The calibration in force from a frame on, its cause and correction."""
    RECALIBRATION = "recalibration"
    """The online recalibration's settings and state."""
    CAMERA_CONTROLS = "camera_controls"
    """The camera's controls at the start and after each change."""
    PIPELINE = "pipeline"
    """The pipeline settings a replay reuses (``mono_eye``)."""
    FRAME_TIMING = "frame_timing"
    """Every frame's exposure times (ns) and the camera-clock record they came from."""
    STATS = "stats"
    """The source's lost frames and the writer's drops."""
    RECORDING = "recording"
    """Pause and resume of the recording."""


class RecordingAttachment(str, Enum):
    """The attachments of a recording (FORMAT.md section 3). A ``str``."""

    CAMERA = "camera.json"
    """The camera record (:class:`RecordedCamera`); ``camera_info.json`` before schema 6."""


_CAMERA_ATTACHMENT = RecordingAttachment.CAMERA.value

# The layout of schema 6, one table for the writer, the reader, the migration, the vectors
# tool and the check of contracts/recording/FORMAT.md (which names every key below).
_TAGS = ("RECORDING_SCHEMA_VERSION", "CAPTURE_MODE", "CLOCK_DOMAIN", "TIMING_CLOCK_DOMAIN",
        "T0_HOST_NS", "T0_UTC_NS", "SDK_VERSION", "TIMING_MODEL", "MIGRATED_FROM_SCHEMA")
"""The global tags (FORMAT.md section 2); every one but the schema may be absent."""
_CAMERA_KEYS = ("serial", "name", "firmware", "calibration_number", "calibration_scheme",
               "calibration_crc", "calibration_source", "base_calibration", "stored_correction")
"""The keys of ``camera.json`` (FORMAT.md section 3)."""
_CORRECTION_KEYS = ("pitch", "roll", "yaw", "ty")
"""A correction (``pipeline.types.Correction``), radians."""


def _recorded_correction(d) -> "Optional[Correction]":
    """A correction as a recording holds it (FORMAT.md section 4.1: a ``calibration``
    packet's ``correction``, ``camera.json``'s ``stored_correction``): an object whose
    terms present are JSON numbers, a term left out 0. Anything else is no correction
    (``None``), never a failure of the reader: not an object, or a term that is not a
    number - ``null``, as section 6 writes a term that is not finite, a text, a bool
    (``vectors.json`` ``correction_rule``)."""
    from ..pipeline.types import Correction
    if not isinstance(d, dict):
        return None
    terms = [d.get(k, 0.0) for k in _CORRECTION_KEYS]
    if not all(isinstance(t, (int, float)) and not isinstance(t, bool) for t in terms):
        return None
    return Correction(*(float(t) for t in terms))


_EVENT_KEYS = ("kind", "before_px", "after_px", "correction")
"""The ``event`` of a ``calibration`` packet of cause ``recalibration``
(``RecalibrationEvent``)."""
_TIMING_FIELDS = ("exposure_start_ns", "exposure_end_ns", "exposure_ns", "row_time_ns",
                 "timestamp_uncertainty_ns", "exposure_uncertainty_ns", "utc_offset_ns",
                 "time_source", "rows", "gain")
"""The ``FrameTiming`` fields of a ``frame_timing`` packet (its ``clock_domain`` is the
``TIMING_CLOCK_DOMAIN`` tag)."""
_TIMING_OPTIONAL = {"rows": 0, "gain": None}
"""The fields of :data:`_TIMING_FIELDS` a packet may lack, with the value read then: ``rows``
is written since 2026-12-04 (a file of before reads ``0``, not known), ``gain`` since 0.7.0 (``None``)."""
_DEVICE_FIELDS = ("sequence", "buffer_ns", "headers", "complete", "pts", "first_data_stc",
                 "eof_stc", "sync_stc", "sync_host_ns")
"""``device`` of a ``frame_timing`` packet (``UvcFrameTime``)."""
_RECORD_FIELDS = ("frame", "counter", "exposure_lines", "frame_length_lines")
"""``frame_record`` of a ``frame_timing`` packet (``CameraFrameRecord``)."""
_STATS_FIELDS = ("frames_captured", "frames_lost", "packets_without_time", "writer_dropped",
                "metadata_dropped")
"""A ``stats`` packet."""
_T = RecordingTrack
_TRACK_KEYS = {
    _T.CALIBRATION.value: ("cause", "calibration", "correction", "event"),
    _T.RECALIBRATION.value: ("config", "state", "reason", "shape_grade", "row_misalignment_px",
                             "row_uncertainty_px", "distance", "distance_shift_px",
                             "distance_uncertainty_px", "points", "coverage", "px_basis"),
    _T.CAMERA_CONTROLS.value: (),     # {control name: value} (contracts/controls.json names)
    _T.PIPELINE.value: ("mono_eye",),
    _T.FRAME_TIMING.value: ("sequence",) + _TIMING_FIELDS + ("clock_domain", "device",
                                                             "frame_record"),
    _T.STATS.value: _STATS_FIELDS,
    _T.RECORDING.value: ("paused",),
}
"""The subtitle tracks by ``title`` (FORMAT.md section 4), each with its packet's keys."""
assert tuple(_TRACK_KEYS) == tuple(t.value for t in RecordingTrack)
_TRACKS = tuple(_TRACK_KEYS)
_CALIBRATION_CAUSES = ("start", "recalibration", "user")


def _finite(value):
    """``value`` with every float that is not finite (NaN, +-Infinity)
    replaced by ``None``; dicts, lists and tuples are walked."""
    if isinstance(value, float):
        return value if math.isfinite(value) else None
    if isinstance(value, dict):
        return {k: _finite(v) for k, v in value.items()}
    if isinstance(value, (list, tuple)):
        return [_finite(v) for v in value]
    return value


def recording_json(value, *, indent: "int | None" = None) -> bytes:
    """The UTF-8 JSON of a recording's metadata (the ``camera.json``
    attachment, with ``indent=2``; one packet of a track, compact). A float that is not finite is written
    as ``null``: JSON has no NaN or Infinity, and a reader of another
    language refuses them (``contracts/recording/FORMAT.md``)."""
    return json.dumps(_finite(value), allow_nan=False, indent=indent,
                      separators=None if indent else (",", ":")).encode("utf-8")


_MAX_JSON_DEPTH = 256
"""Lists and objects inside each other in a recording's JSON, far more than any of ours has (8)."""


def _read_json(data: bytes):
    """A recording's JSON (the attachment, a packet), written by anybody: ``ValueError`` for what is
    none, also for lists and objects nested without end (else a ``RecursionError`` here or later)."""
    try:
        doc = json.loads(data.decode("utf-8"))
    except RecursionError:
        raise ValueError("JSON nested without end") from None
    level = [doc]
    for _ in range(_MAX_JSON_DEPTH):
        level = [v for x in level if isinstance(x, (dict, list))
                 for v in (x.values() if isinstance(x, dict) else x)]
        if not level:
            return doc
    if any(isinstance(x, (dict, list)) for x in level):
        raise ValueError(f"JSON nested deeper than {_MAX_JSON_DEPTH} levels")
    return doc


def _needs_migration_error(path: "str | Path", schema: int) -> DepzError:
    """The recording is of schema 3: the SDK does not open it until it is
    migrated. Code ``recording_needs_migration``; ``details``: ``path``, ``schema``."""
    path, schema = str(path), int(schema)
    return DepzError(ErrorCode.RECORDING_NEEDS_MIGRATION,
                     f"{path}: recording schema {schema} needs a migration to schema {RECORDING_SCHEMA}",
                     {"path": path, "schema": schema})


def _unsupported_recording_error(path: "str | Path", schema: Optional[int]) -> DepzError:
    """The file is a recording of a schema the SDK can neither open nor migrate (1, 2, 4, 5, or
    a newer schema than the SDK's), or no DEPZ
    recording at all (no schema tag: ``schema`` ``None``). Code ``recording_unsupported``;
    ``details``: ``path``, ``schema``."""
    path = str(path)
    schema = None if schema is None else int(schema)
    if schema is None:
        text = f"{path} is no DEPZ recording (it carries no {_SCHEMA_TAG} tag)"
    elif schema > RECORDING_SCHEMA:
        text = (f"{path} is a recording of schema {schema}, newer than this SDK's "
                f"({RECORDING_SCHEMA}): a newer SDK opens it")
    else:
        text = (f"{path} is a recording of schema {schema}, which this SDK neither opens "
                f"(schema {RECORDING_SCHEMA}) nor migrates (schema "
                f"{', '.join(map(str, _MIGRATED_SCHEMAS))})")
    return DepzError(ErrorCode.RECORDING_UNSUPPORTED, text, {"path": path, "schema": schema})


def _recording_schema(container) -> Optional[int]:
    """The ``RECORDING_SCHEMA_VERSION`` tag of an open container, or ``None``
    when it has none (not a DEPZ recording) or it is not a number."""
    try:
        return int((container.metadata or {}).get(_SCHEMA_TAG))
    except (TypeError, ValueError):
        return None


def _check_recording_schema(container, path: "str | Path") -> None:
    """Raise ``DepzError`` ``recording_needs_migration`` (and log it) for a recording of
    schema 3, and ``recording_unsupported`` for any other schema than
    :data:`RECORDING_SCHEMA` (or none)."""
    schema = _recording_schema(container)
    if schema == RECORDING_SCHEMA:
        return
    if schema in _MIGRATED_SCHEMAS:
        err = _needs_migration_error(path, schema)
        _LOGGER.warning("%s", err)
        raise err
    raise _unsupported_recording_error(path, schema)


# ----------------------------------------------------------------------------- the records


def _int_or_none(value) -> Optional[int]:
    try:
        return None if value is None else int(value)
    except (TypeError, ValueError):
        return None


@dataclass(frozen=True)
class RecordedCamera:
    """The camera record a recording carries (its ``camera.json``, FORMAT.md
    section 3). Each field but ``serial`` and ``name`` is ``None`` when the
    file does not know it (a source that was no live camera, a migrated file)."""

    serial: str
    """The camera's serial; its prefix names the camera model."""
    name: str
    """The camera's name as people see it (its USB string)."""
    firmware: Optional[int]
    """The firmware's number the camera's name carries."""
    calibration_number: Optional[int]
    """The number of the camera's calibration (1 the factory one)."""
    calibration_scheme: Optional[int]
    """The scheme (format) of the stored calibration."""
    calibration_crc: Optional[str]
    """The camera's crc of its calibration, 4 hexadecimal digits."""
    calibration_source: Optional[str]
    """Where the calibration was read from: ``name``, ``flash``, ``web``
    (:class:`~depz_camera_sdk.cameras.CalibrationSource`'s values)."""
    base_calibration: Optional[dict] = field(repr=False)
    """The camera's calibration in the SDK's calibration JSON
    (:meth:`Calibration.from_json` reads it)."""
    stored_correction: Optional[Correction]
    """The recalibration's correction the camera held when the recording
    started (:class:`~depz_camera_sdk.Correction`)."""

    @classmethod
    def _from_json(cls, doc: dict) -> "RecordedCamera":
        stored = doc.get("stored_correction")
        cal = doc.get("base_calibration")
        crc, source = doc.get("calibration_crc"), doc.get("calibration_source")
        return cls(serial=str(doc.get("serial") or ""), name=str(doc.get("name") or ""),
                   firmware=_int_or_none(doc.get("firmware")),
                   calibration_number=_int_or_none(doc.get("calibration_number")),
                   calibration_scheme=_int_or_none(doc.get("calibration_scheme")),
                   calibration_crc=None if crc is None else str(crc),
                   calibration_source=None if source is None else str(source),
                   base_calibration=cal if isinstance(cal, dict) else None,
                   stored_correction=_recorded_correction(stored))


@dataclass(frozen=True)
class RecordingInfo:
    """What a recording says of itself (FORMAT.md sections 2 and 3): its tags
    and its camera record. :func:`read_recording_info` reads it from a file."""

    schema: int
    """``RECORDING_SCHEMA_VERSION``: :data:`RECORDING_SCHEMA`."""
    capture_mode: Optional[str]
    """The capture mode's slug (``"640x360@30/MJPG/stereo"``), with the rate it declares."""
    clock_domain: str
    """The host clock of :attr:`t0_host_ns` and of the frames' container times
    (``"unknown"`` when the file does not say)."""
    timing_clock_domain: Optional[str]
    """The host clock of the ``frame_timing`` track's times (``FrameTiming.clock_domain``)."""
    t0_host_ns: int
    """The first recorded frame's capture on the host clock :attr:`clock_domain`, ns (0 unknown)."""
    t0_utc_ns: int
    """The first recorded frame's capture in UTC (Unix epoch), ns (0 unknown)."""
    sdk_version: Optional[str]
    """The version of the SDK that wrote the file."""
    timing_model: Optional[str]
    """Which camera-timing constants the frames were timed with
    (``"<version>:<sha256>"`` of ``contracts/camera-timing/timing.json``)."""
    migrated_from_schema: Optional[int]
    """The schema the file was migrated from (``3``), ``None`` for a file written as schema 6."""
    camera: Optional[RecordedCamera]
    """The camera record; ``None`` when the file carries none that reads."""

    @classmethod
    def _from_container(cls, container) -> "RecordingInfo":
        """From an open container of schema 6 (its schema checked by the caller)."""
        meta = container.metadata or {}
        camera = None
        for s in container.streams:
            if s.type == "attachment" and s.name == _CAMERA_ATTACHMENT and s.data:
                try:
                    doc = _read_json(bytes(s.data))
                except ValueError:
                    doc = None
                if isinstance(doc, dict):
                    camera = RecordedCamera._from_json(doc)
                break
        return cls(schema=_recording_schema(container) or 0,
                   capture_mode=meta.get("CAPTURE_MODE") or None,
                   clock_domain=meta.get("CLOCK_DOMAIN") or "unknown",
                   timing_clock_domain=meta.get("TIMING_CLOCK_DOMAIN") or None,
                   t0_host_ns=_int_or_none(meta.get("T0_HOST_NS")) or 0,
                   t0_utc_ns=_int_or_none(meta.get("T0_UTC_NS")) or 0,
                   sdk_version=meta.get("SDK_VERSION") or None,
                   timing_model=meta.get("TIMING_MODEL") or None,
                   migrated_from_schema=_int_or_none(meta.get("MIGRATED_FROM_SCHEMA")),
                   camera=camera)


def _open_recording(path: "str | Path"):
    """``av.open`` of the recording at ``path``, its failures as ``DepzError`` naming the file
    (``details``: ``path``): ``not_found`` when there is no such file, ``io_error`` when it
    cannot be read (no permission, a folder), ``recording_unsupported`` (``schema`` ``None``)
    when libav reads no container in it (not Matroska, empty, cut off in its header)."""
    import av
    path = str(path)
    try:
        return av.open(path)
    except FileNotFoundError as e:
        raise DepzError(ErrorCode.NOT_FOUND, f"{path}: no such file",
                        {"path": path}) from e
    except (PermissionError, IsADirectoryError) as e:
        raise DepzError(ErrorCode.IO_ERROR,
                        f"{path}: cannot read the file ({e.strerror or e})",
                        {"path": path}) from e
    except (av.error.FFmpegError, OSError, EOFError) as e:
        why = getattr(e, "strerror", None) or str(e) or type(e).__name__
        raise DepzError(ErrorCode.RECORDING_UNSUPPORTED,
                        f"{path} is no DEPZ recording (libav reads no container: {why})",
                        {"path": path, "schema": None}) from e


def read_recording_info(path: "str | Path") -> RecordingInfo:
    """The tags and the camera record of the recording at ``path`` (its header:
    no frame is read). Refuses a file of another schema as
    :class:`~depz_camera_sdk.MkvSource` does: ``DepzError``
    ``recording_needs_migration`` (schema 3) or ``recording_unsupported``; ``not_found`` /
    ``io_error`` for a file that is not there or cannot be read."""
    with _open_recording(path) as container:
        _check_recording_schema(container, path)
        return RecordingInfo._from_container(container)
