"""The exposure model of a DEPZ camera family: from a frame's reference event to when
each of its rows was exposed. ``contracts/camera-timing/FORMAT.md`` section 4; the
numbers are ``contracts/camera-timing/timing.json`` (read through its generated copy
:mod:`._timing_defaults`).

A family's readout, per FourCC, names its reference event:

- ``pts``        the frame's PTS = the start of its readout (Sonix: DEPZ Odin);
                 row 0 is read at ref + offset;
- ``first_data`` the STC of the frame's first data packet (Sunplus in MJPEG: Varius,
                 Minima, Clarity); row 0 at ref + offset;
- ``eof``        the STC of the frame's last data packet (Sunplus in YUYV); the LAST row
                 at ref + offset;
- ``next_pts``   (a fallback, Sunplus) the end of the frame's readout, the PTS the next
                 frame's data carries, foreseen from the frame's own buffer
                 (:class:`~.frame_timer.FrameTimer`); the LAST row at ref + the family's
                 ``next_pts`` offset;
- ``arrival``    no camera clock: when the system handed the frame over; the last row
                 at ref + the platform's fallback offset.

Rows are the captured frame's: a mode shows the sensor's whole picture at one scale
(``contracts/cameras.json``), so one row of an ``eye_h``-row frame spans
``sensor_rows / eye_h`` sensor rows, read ``row_time_ns * row_time_factor`` apart.
Rolling shutter: a row's exposure ends at its readout and lasts ``exposure_ns``.
"""
from __future__ import annotations
from ..errors import DepzError, ErrorCode

__all__: list = []          # internal: the API is the package's __all__


import copy
import math
import sys
from dataclasses import dataclass
from typing import Optional

from ..sources.types import FrameTiming
from ._timing_defaults import TIMING

REF_EVENTS = ("pts", "first_data", "eof", "next_pts", "arrival")


def _merge(base: dict, over: dict) -> dict:
    out = copy.deepcopy(base)
    for k, v in over.items():
        if isinstance(v, dict) and isinstance(out.get(k), dict):
            out[k] = _merge(out[k], v)
        else:
            out[k] = copy.deepcopy(v)
    return out


def family_table(family: str) -> Optional[dict]:
    """The contract's entry of ``family`` with its ``like`` resolved, or None
    for a family the contract does not hold."""
    fams = TIMING["families"]
    entry = fams.get(family)
    if entry is None:
        return None
    if "like" in entry:
        base = family_table(entry["like"])
        entry = _merge(base, {k: v for k, v in entry.items() if k != "like"})
    return entry


@dataclass(frozen=True, slots=True)
class TimingModel:
    """The model of one capture: a family, a FourCC, a frame height."""
    family: str
    clock_hz: int
    ref: str                     # one of REF_EVENTS but "arrival"
    offset_ns: int               # offset_ns + offset_rows * row_time_ns of the readout
    offset_uncertainty_ns: int
    rows: int                    # rows of the captured frame
    row_time_ns: float           # per row of the captured frame
    row_time_uncertainty_ns: float
    extra_uncertainty_ns: int    # eye offset (stereo) and a family's own
    exposure: dict
    next_offset_ns: Optional[int] = None         # the family's next_pts (None: none)
    next_offset_uncertainty_ns: int = 0
    fourcc: str = ""


def readout_stretch(t: Optional[dict], nominal_period_ns: Optional[int]) -> float:
    """How much slower than at its own rate the family's sensor reads out in a mode of nominal
    period ``nominal_period_ns`` (FORMAT.md section 4): ``nominal / readout_period_ns`` when the
    family's readout scales with the frame period and the mode's period is longer by more than
    0.1 ms, else 1."""
    rp = (t or {}).get("readout_period_ns")
    if not rp or not nominal_period_ns or nominal_period_ns <= rp + 100_000:
        return 1.0
    return nominal_period_ns / rp


def readout_offset_rows(ro: dict, eye_h: int) -> float:
    """A readout's ``offset_rows`` for frames of ``eye_h`` rows: its ``offset_rows_by_eye_h``
    entry for that height when it has one (a measured per-height term, FORMAT.md section 4),
    else ``offset_rows`` (0 when none)."""
    by = ro.get("offset_rows_by_eye_h") or {}
    got = by.get(str(int(eye_h)))
    return float(got) if got is not None else float(ro.get("offset_rows", 0))


def timing_model(family: str, fourcc: str, eye_h: int, stereo: bool,
                 nominal_period_ns: Optional[int] = None) -> Optional[TimingModel]:
    """The model of a capture, or None when the contract has no readout for
    ``family`` / ``fourcc``. ``nominal_period_ns``: the mode's (1 / its frame rate; None:
    unknown) - a family whose readout scales with the frame period (``readout_period_ns``)
    reads out slower in a slower mode: its row time, offset and their uncertainties scale."""
    t = family_table(family)
    if t is None or eye_h <= 0:
        return None
    ro = (t.get("readout") or {}).get(fourcc.upper())
    if ro is None:
        return None
    k = readout_stretch(t, nominal_period_ns)
    scale = t["sensor_rows"] / eye_h * ro.get("row_time_factor", 1) * k
    row_time = t["row_time_ns"] * scale
    eye = t.get("eye_offset_uncertainty_ns", 0) if stereo else 0
    extra = int(math.hypot(eye, t.get("extra_uncertainty_ns", 0)))
    nxt = t.get("next_pts") or {}
    nxt_offset = None
    if nxt:
        nxt_offset = nxt["offset_ns"]
        if k != 1.0:
            nxt_offset += nxt.get("offset_per_period", 0.0) * (nominal_period_ns - t["readout_period_ns"])
        nxt_offset = int(round(nxt_offset))
    return TimingModel(
        family=family, clock_hz=int(t["device_clock_hz"]), ref=ro["ref"],
        offset_ns=int(round(ro["offset_ns"] * k + readout_offset_rows(ro, eye_h) * row_time)),
        offset_uncertainty_ns=int(round(ro["offset_uncertainty_ns"] * k)),
        rows=int(eye_h), row_time_ns=row_time,
        row_time_uncertainty_ns=t.get("row_time_uncertainty_ns", 0) * scale,
        extra_uncertainty_ns=extra, exposure=dict(t.get("exposure") or {}),
        next_offset_ns=nxt_offset,
        next_offset_uncertainty_ns=int(nxt.get("offset_uncertainty_ns", 0)),
        fourcc=fourcc.upper())


def frame_record_config(model: Optional[TimingModel]) -> Optional[dict]:
    """The family's ``exposure.frame_record`` (the camera's own per-frame records: a DEPZ Odin
    with the firmware feature frame-info) when it has a line time for this capture's FourCC
    and height, else None."""
    if model is None:
        return None
    fr = model.exposure.get("frame_record")
    if not fr or record_line_time(model) is None:
        return None
    return fr


def record_line_time(model: TimingModel) -> "Optional[tuple[float, float]]":
    """``(line_time_ns, uncertainty_ns)`` of a frame record's lines in this capture (FORMAT.md
    section 4: ``frame_record.line_time_ns[fourcc][eye_h]``), or None."""
    fr = model.exposure.get("frame_record") or {}
    lt = (fr.get("line_time_ns") or {}).get(model.fourcc, {}).get(str(model.rows))
    if lt is None:
        return None
    unc = (fr.get("line_time_uncertainty_ns") or {}).get(model.fourcc, {}).get(str(model.rows), 0)
    return float(lt), float(unc)


def record_exposure(model: TimingModel, exposure_lines: int) -> "tuple[int, int]":
    """``(exposure_ns, uncertainty_ns)`` of a frame whose record says ``exposure_lines``: whole
    lines times the line time; the uncertainty is the line time's over those lines plus half a
    line (where in its line the exposure started is not known). ``DepzError`` ``internal`` without a line time."""
    got = record_line_time(model)
    if got is None:
        raise DepzError(ErrorCode.INTERNAL, f"no frame-record line time for {model.family} {model.fourcc} {model.rows} rows")
    lt, unc = got
    return int(round(exposure_lines * lt)), int(round(exposure_lines * unc + lt / 2))


def anti_banding_of(model: Optional[TimingModel], *, platform: str, stereo: bool,
                    nominal_period_ns: Optional[int]) -> Optional[dict]:
    """The family's ``exposure.anti_banding`` when this capture is one of its ``modes``
    (platform, FourCC, rows, stereo, frame rate: the mode's nominal period within 0.1 ms of
    1 / fps), else None (FORMAT.md section 4, step 1)."""
    ab = model.exposure.get("anti_banding") if model is not None else None
    if not ab or not nominal_period_ns:
        return None
    for m in ab["modes"]:
        if (platform.startswith(m["platform"]) and m["fourcc"] == model.fourcc and m["eye_h"] == model.rows
                and bool(m["stereo"]) == bool(stereo) and abs(nominal_period_ns - 1e9 / m["fps"]) < 100_000):
            return ab
    return None


def mode_latency_frames(model: Optional[TimingModel], *, platform: str, stereo: bool,
                        nominal_period_ns: Optional[int]) -> int:
    """How many frames after the frame being read out a new exposure is in force in this
    capture: the family's ``exposure.latency_modes`` entry of the mode (matched like the
    anti-banding modes: platform, FourCC, rows, stereo, the nominal period within 0.1 ms of
    1 / fps), else its ``latency_frames`` (3 when none; FORMAT.md section 5 step 3)."""
    if model is None:
        return 3
    ex = model.exposure
    if nominal_period_ns:
        for m in ex.get("latency_modes") or ():
            if (platform.startswith(m["platform"]) and m["fourcc"] == model.fourcc and m["eye_h"] == model.rows
                    and bool(m["stereo"]) == bool(stereo) and abs(nominal_period_ns - 1e9 / m["fps"]) < 100_000):
                return int(m["latency_frames"])
    return int(ex.get("latency_frames", 3))


def anti_banding_exposure(ab: Optional[dict], control_value: Optional[float],
                          filter_value: Optional[int]) -> "Optional[tuple[str, int, int]]":
    """What the mains filter ``filter_value`` (the one in force when ``control_value`` was
    written) makes of the manual exposure ``control_value`` (FORMAT.md section 4, step 1):
    ``("level", E, U)`` - the level holding the value times the filter's flicker half period, ``U``
    its ``level_uncertainty_ns`` (0: none given, the linear model's), or a value below the first
    level that the filter's ``below_levels`` hold (their ``exposure_ns``, ``below_uncertainty_ns``);
    ``("below", E, U)`` - another value below the first level: not longer than the first level's
    exposure, so ``E = U`` = half of it; ``("above", 0, 0)`` - a value above the last level:
    the camera stretches the frame to the exposure, timed by the family's ``period_rule``.
    None for a filter without a half period or when either is not known."""
    if ab is None or control_value is None or filter_value is None:
        return None
    half = ab["half_period_ns"].get(str(int(filter_value)))
    if half is None or control_value != int(control_value):
        return None
    v = int(control_value)
    levels = ab["levels"]
    for lv in levels:
        if lv["from"] <= v <= lv["to"]:
            return "level", int(round(lv["half_periods"] * half)), int(ab.get("level_uncertainty_ns", 0))
    if levels and v < levels[0]["from"]:
        for lv in ((ab.get("below_levels") or {}).get(str(int(filter_value))) or ()):
            if lv["from"] <= v <= lv["to"]:
                return "level", int(lv["exposure_ns"]), int(ab.get("below_uncertainty_ns", 0))
        first = int(round(levels[0]["half_periods"] * half))
        return "below", first // 2, first - first // 2
    if levels and v > levels[-1]["to"]:
        return "above", 0, 0
    return None


def _mode_matches(m: dict, model: TimingModel, platform: str, stereo: bool, nominal_period_ns: Optional[int]) -> bool:
    return (bool(nominal_period_ns) and platform.startswith(m["platform"]) and m["fourcc"] == model.fourcc
            and m["eye_h"] == model.rows and bool(m["stereo"]) == bool(stereo)
            and abs(nominal_period_ns - 1e9 / m["fps"]) < 100_000)


def period_rule_uncertainty(model: Optional[TimingModel], *, platform: str, stereo: bool,
                            nominal_period_ns: Optional[int]) -> Optional[int]:
    """The ``overhead_uncertainty_ns`` of the family's period rule in this capture: its
    ``measured_modes`` entry of the mode (matched like the anti-banding modes), else the rule's
    own; None without a period rule (FORMAT.md section 4)."""
    rule = model.exposure.get("period_rule") if model is not None else None
    if not rule:
        return None
    for m in rule.get("measured_modes") or ():
        if _mode_matches(m, model, platform, stereo, nominal_period_ns):
            return int(m["overhead_uncertainty_ns"])
    return int(rule["overhead_uncertainty_ns"])


def auto_longest_exposure(model: Optional[TimingModel], filter_value: Optional[int]) -> "Optional[tuple[int, int]]":
    """``(exposure_ns, uncertainty_ns)``: the longest exposure the family's auto exposure takes
    with the mains filter ``filter_value`` in force (``exposure.auto_longest_ns``), or None when
    the family or the filter has none (FORMAT.md section 4)."""
    ex = model.exposure if model is not None else {}
    got = (ex.get("auto_longest_ns") or {}).get(str(int(filter_value))) if filter_value is not None else None
    if got is None:
        return None
    return int(got), int(ex.get("auto_longest_uncertainty_ns", 0))


def auto_frame_period_ns(model: Optional[TimingModel], filter_value: Optional[int],
                         nominal_period_ns: Optional[int]) -> Optional[int]:
    """The frame period of a capture whose auto exposure is at its longest (a dim scene): the
    longest exposure plus the period rule's overhead when that is longer than the mode's nominal
    period (the camera stretches the frame), else the nominal period; None when not known."""
    longest = auto_longest_exposure(model, filter_value)
    rule = model.exposure.get("period_rule") if model is not None else None
    if longest is None or not nominal_period_ns:
        return None
    if not rule:
        return int(nominal_period_ns)
    return int(max(nominal_period_ns, longest[0] + rule["overhead_ns"]))


def gain_latency_frames(model: Optional[TimingModel], *, in_anti_banding_mode: bool, mode_latency: int) -> int:
    """How many frames after the frame being read out a gain write is in force: the family's
    ``gain.latency_frames`` in its anti-banding modes (where it was measured), else the mode's
    exposure latency ``mode_latency`` (FORMAT.md section 5 step 3)."""
    fam = family_table(model.family) if model is not None else None
    g = (fam or {}).get("gain") or {}
    if in_anti_banding_mode and g.get("latency_frames") is not None:
        return int(g["latency_frames"])
    return int(mode_latency)


def stretches_frame(model: Optional[TimingModel], snapped: "Optional[tuple[str, int, int]]") -> bool:
    """Whether a manual exposure (:func:`anti_banding_exposure`'s result) is longer than the
    frame can hold, so the camera stretches the frame (FORMAT.md section 5 step 3): above
    the last level, or a level longer than the family's ``period_rule.max_in_frame_ns``."""
    if snapped is None:
        return False
    if snapped[0] == "above":
        return True
    rule = model.exposure.get("period_rule") if model is not None else None
    return bool(rule) and snapped[0] == "level" and snapped[1] > rule["max_in_frame_ns"]


def exposure_estimate(model: Optional[TimingModel], *, auto: Optional[bool],
                      control_value: Optional[float],
                      period_ns: Optional[int],
                      mode_period_ns: Optional[int] = None,
                      snapped: "Optional[tuple[str, int, int]]" = None,
                      rule_uncertainty_ns: Optional[int] = None,
                      auto_longest: "Optional[tuple[int, int]]" = None) -> "tuple[int, int]":
    """``(exposure_ns, uncertainty_ns)`` of a frame: from the exposure control
    in force for it (``control_value``; ``auto`` = auto exposure on, ``None``
    unknown), its frame period (``period_ns``: measured by the camera clock, else
    the mode's nominal one - never between arrivals, whose jitter a period rule
    would turn into an exposure; None unknown) and the mode's nominal period
    (``mode_period_ns``: 1 / its frame rate; None unknown). An exposure never
    exceeds the frame period. Unknown: half the period, +- half. A family's
    period rule holds only in a mode at the sensor's own frame: a mode with a
    longer nominal period sets the period itself. ``snapped``: what the family's
    anti-banding makes of a manual value (:func:`anti_banding_exposure`) - a level replaces
    ``value x unit_ns`` (its uncertainty the level's when given, else the linear model's), a value below the first
    level is half the first level's exposure +- the same, a value above the last level is
    timed like auto exposure by the period rule. ``rule_uncertainty_ns``: the period rule's
    overhead uncertainty in this mode (:func:`period_rule_uncertainty`; None: the rule's own).
    ``auto_longest``: the auto exposure's longest with the filter in force
    (:func:`auto_longest_exposure`) - an auto exposure in a frame the period rule does not time
    is at most this."""
    ex = model.exposure if model is not None else {}
    unit = ex.get("unit_ns")
    row = model.row_time_ns if model is not None else 0.0
    limit = period_ns
    rule = ex.get("period_rule")
    if rule and mode_period_ns and mode_period_ns > rule["nominal_period_ns"] + 2 * row:
        rule, limit = None, mode_period_ns       # the mode sets the period
    e = u = None
    manual_snap = snapped if auto is False else None
    by_period = auto is True or (manual_snap is not None and manual_snap[0] == "above")
    readable = control_value is not None and unit and (
        (auto is False and (manual_snap is None or manual_snap[0] != "above"))
        or (auto is True and ex.get("readback_under_auto")))
    if readable:
        e = control_value * unit
        u = e * ex.get("unit_rel_uncertainty", 0.0) + row / 2
        if manual_snap is not None and manual_snap[0] == "level":
            e = manual_snap[1]
            if manual_snap[2]:
                u = manual_snap[2]
        elif manual_snap is not None and manual_snap[0] == "below":
            e, u = manual_snap[1], manual_snap[2]
    elif rule and by_period and period_ns:
        if period_ns > rule["nominal_period_ns"] + 2 * row:
            e = period_ns - rule["overhead_ns"]
            u = rule["overhead_uncertainty_ns"] if rule_uncertainty_ns is None else rule_uncertainty_ns
        else:
            limit = rule["max_in_frame_ns"]
    if e is None:
        if limit is None and rule:
            limit = rule["max_in_frame_ns"]
        if auto is True and auto_longest is not None and limit is not None and auto_longest[0] + auto_longest[1] < limit:
            limit = auto_longest[0] + auto_longest[1]
        if limit is None:
            return 0, 0
        e = u = limit / 2
    if period_ns:
        e = min(e, period_ns)
        u = min(u, period_ns)
    return int(round(e)), int(round(u))


def frame_timing(model: Optional[TimingModel], *, ref: str, ref_host_ns: int,
                 ref_uncertainty_ns: int, exposure_ns: int, exposure_uncertainty_ns: int,
                 clock_domain: str, utc_offset_ns: Optional[int],
                 platform: str = sys.platform) -> FrameTiming:
    """The :class:`FrameTiming` of a frame whose reference event ``ref`` was at
    ``ref_host_ns`` on the host clock (with ``ref_uncertainty_ns``: the clock
    sync and the packet grid). ``ref="arrival"`` uses the platform's fallback."""
    rows = model.rows if model is not None else 1
    rt = model.row_time_ns if model is not None else 0.0
    span = (rows - 1) * rt
    parts = [ref_uncertainty_ns]
    if ref == "arrival":
        fb = TIMING["fallback"].get(platform, TIMING["fallback"]["linux"])
        last = ref_host_ns + fb["last_row_offset_ns"]
        row0 = last - span
        parts.append(fb["uncertainty_ns"])
        source = "arrival"
    else:
        if model is None:
            raise DepzError(ErrorCode.INTERNAL, "a camera-clock reference needs the family's model")
        if ref == "next_pts":
            if model.next_offset_ns is None:
                raise DepzError(ErrorCode.INTERNAL, f"camera family {model.family!r} has no next_pts")
            row0 = ref_host_ns + model.next_offset_ns - span
            parts.append(model.next_offset_uncertainty_ns)
        else:
            if ref == "eof":
                row0 = ref_host_ns + model.offset_ns - span
            else:
                row0 = ref_host_ns + model.offset_ns
            parts.append(model.offset_uncertainty_ns)
        source = "device_clock"
    if model is not None:
        parts += [(rows - 1) * model.row_time_uncertainty_ns, model.extra_uncertainty_ns]
    row0 = int(round(row0))
    return FrameTiming(
        exposure_start_ns=row0 - int(exposure_ns),
        exposure_end_ns=row0 + int(round(span)),
        exposure_ns=int(exposure_ns),
        row_time_ns=int(round(rt)),
        timestamp_uncertainty_ns=int(round(math.sqrt(sum(float(p) ** 2 for p in parts)))),
        exposure_uncertainty_ns=int(exposure_uncertainty_ns),
        clock_domain=clock_domain, utc_offset_ns=utc_offset_ns, time_source=source,
        rows=model.rows if model is not None else 0)
