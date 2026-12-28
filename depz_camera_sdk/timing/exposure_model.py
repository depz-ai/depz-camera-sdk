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


def mode_table(family: str, eye_h: int, nominal_period_ns: Optional[int]) -> Optional[dict]:
    """:func:`family_table` for a mode: with the ``entry`` of the ``fast_modes`` row of that height
    and rate (the nominal period within 0.1 ms) merged over it, where the family has one
    (FORMAT.md section 4: in a fast mode the sensor runs on another clock, line and frame)."""
    t = family_table(family)
    if t is not None and nominal_period_ns:
        for m in t.get("fast_modes") or ():
            if m["eye_h"] == eye_h and abs(nominal_period_ns - 1e9 / m["fps"]) < 100_000:
                return _merge(t, m["entry"])
    return t


@dataclass(frozen=True, slots=True)
class TimingModel:
    """The model of one capture: a family, a FourCC, a frame height."""
    family: str
    clock_hz: int
    ref: str                     # "pts", "first_data", "eof" or "next_pts"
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
    readout_stretch: float = 1.0                 # how much slower this mode's readout is (readout_stretch)
    sensor_row_ns: float = 0.0                   # per row of the SENSOR in this mode
    mains_line_ns: float = 0.0                   # the line the firmware counts a mains half period with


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


def _mains_line_ns(exposure: Optional[dict], sensor_row_ns: float, eye_h: int, stereo: bool,
                   nominal_period_ns: Optional[int], turned_eyes: bool) -> float:
    """The line time the firmware counts the rows of a mains half period with: the sensor's row
    time, but for a firmware that turns one sensor's picture in the modes of
    ``anti_banding.mains_rows.turned_eyes_lines`` (their ``line_ns``; FORMAT.md section 4)."""
    mr = ((exposure or {}).get("anti_banding") or {}).get("mains_rows") or {}
    if turned_eyes and nominal_period_ns:
        for m in mr.get("turned_eyes_lines") or ():
            if (m["eye_h"] == eye_h and bool(m["stereo"]) == bool(stereo)
                    and abs(nominal_period_ns - 1e9 / m["fps"]) < 100_000):
                return float(m["line_ns"])
    return sensor_row_ns


def timing_model(family: str, fourcc: str, eye_h: int, stereo: bool,
                 nominal_period_ns: Optional[int] = None, turned_eyes: bool = False) -> Optional[TimingModel]:
    """The model of a capture, or None when the contract has no readout for
    ``family`` / ``fourcc``. ``nominal_period_ns``: the mode's (1 / its frame rate; None:
    unknown) - a family whose readout scales with the frame period (``readout_period_ns``)
    reads out slower in a slower mode: its row time, offset and their uncertainties scale. A fast
    mode has numbers of its own (:func:`mode_table`).
    ``turned_eyes``: the camera's firmware turns one sensor's picture (a Varius V on firmware 3 and
    later)."""
    t = mode_table(family, eye_h, nominal_period_ns)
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
    nxt_unc = nxt.get("offset_uncertainty_ns", 0)
    if nxt:
        nxt_offset = nxt["offset_ns"]
        if k != 1.0:
            longer = nominal_period_ns - t["readout_period_ns"]
            nxt_offset += nxt.get("offset_per_period", 0.0) * longer
            nxt_unc += nxt.get("offset_uncertainty_per_period", 0.0) * longer
        nxt_offset = int(round(nxt_offset))
    sensor_row = t["row_time_ns"] * ro.get("row_time_factor", 1) * k
    return TimingModel(
        family=family, clock_hz=int(t["device_clock_hz"]), ref=ro["ref"],
        offset_ns=int(round(ro["offset_ns"] * k + readout_offset_rows(ro, eye_h) * row_time)),
        offset_uncertainty_ns=int(round(ro["offset_uncertainty_ns"] * k)),
        rows=int(eye_h), row_time_ns=row_time,
        row_time_uncertainty_ns=t.get("row_time_uncertainty_ns", 0) * scale,
        extra_uncertainty_ns=extra, exposure=dict(t.get("exposure") or {}),
        next_offset_ns=nxt_offset,
        next_offset_uncertainty_ns=int(round(nxt_unc)),
        fourcc=fourcc.upper(), readout_stretch=k,
        sensor_row_ns=sensor_row,
        mains_line_ns=_mains_line_ns(t.get("exposure"), sensor_row, int(eye_h), stereo, nominal_period_ns, turned_eyes))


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


def anti_banding_of(model: Optional[TimingModel], nominal_period_ns: Optional[int]) -> Optional[dict]:
    """The family's ``exposure.anti_banding`` (the firmware's arithmetic, the same in every mode)
    when the mode's rate is known, else None (FORMAT.md section 4, step 1)."""
    ab = model.exposure.get("anti_banding") if model is not None else None
    return ab if ab and nominal_period_ns else None


def _rows_exposure_ns(model: TimingModel, ab: dict, half_period_ns: int, units: int) -> int:
    """``units`` / ``units_per_half_period`` mains half periods as the firmware makes them: whole
    sensor rows out of the whole rows of one half period."""
    mr = ab["mains_rows"]
    rows_per_half = int(half_period_ns / model.mains_line_ns)
    rows = max(int(mr["min_rows"]), units * rows_per_half // mr["units_per_half_period"])
    return int(round(rows * model.sensor_row_ns))


def anti_banding_exposure(model: Optional[TimingModel], ab: Optional[dict], control_value: Optional[float],
                          filter_value: Optional[int]) -> "Optional[tuple[int, int]]":
    """``(exposure_ns, uncertainty_ns)``: what the camera makes of the manual exposure
    ``control_value`` under the mains filter ``filter_value`` (the one in force when the value was
    written) by the firmware's arithmetic (``anti_banding.mains_rows``, FORMAT.md section 4 step 1):
    steps of the filter's flicker half period, in sensor rows. None when either is not known, for a
    filter without a half period, a value that is not whole, below 1 or one the firmware ignores
    (the exposure before it stays)."""
    if model is None or ab is None or control_value is None or filter_value is None:
        return None
    half = ab["half_period_ns"].get(str(int(filter_value)))
    if half is None or control_value != int(control_value):
        return None
    mr = ab["mains_rows"]
    v = int(control_value)
    if v < 1 or v in mr["ignored_values"]:
        return None
    if v <= mr["one_half_period_to"]:
        units = 1 << (v.bit_length() - 1)          # the power of two not above the value
    else:
        halvings = 0
        while v > mr["one_half_period_to"]:
            v >>= 1
            halvings += 1
        units = mr["units_per_half_period"] * (1 + halvings)
    return _rows_exposure_ns(model, ab, half, units), int(round(ab["level_uncertainty_ns"] + model.sensor_row_ns))


def period_rule_of(model: Optional[TimingModel]) -> Optional[dict]:
    """The family's ``exposure.period_rule`` in this capture, or None. A rule with
    ``scales_with_readout`` is one in sensor rows: its times grow with the mode's row time
    (FORMAT.md section 4), so it holds in the slower modes too."""
    rule = model.exposure.get("period_rule") if model is not None else None
    if not rule or not rule.get("scales_with_readout") or model.readout_stretch == 1.0:
        return rule or None
    k = model.readout_stretch
    return {**rule, **{n: int(round(rule[n] * k)) for n in (
        "nominal_period_ns", "overhead_ns", "overhead_uncertainty_ns", "max_in_frame_ns")}}


def uvc_exposure_value(value: float, platform: str) -> Optional[float]:
    """The UVC value (``exposure_time_absolute``) behind a value of the exposure control of
    ``platform``: DirectShow gives log2 seconds, made by the UVC spec's unit (not the family's),
    and sends the nearest whole number, -5 (312.5) as the even one, 312 (MEASURED for -13 to 3).
    None: a value the control cannot mean (below 1 or above 2^31 - 1 there, or no number): not known."""
    if platform == "win32":
        if not value < 31:                      # 2^31 s, far above the largest there is (no overflow)
            return None
        value = round(2.0 ** float(value) * 1e9 / TIMING["directshow_exposure"]["uvc_unit_ns"])
    return float(value) if 1 <= value < 2**31 else None


def exposure_latency(model: Optional[TimingModel], *, stereo: bool, nominal_period_ns: Optional[int],
                     before: "Optional[tuple[int, int]]" = None) -> "tuple[int, int]":
    """``(frames, first)``: how many frames after the frame being read out a write of the exposure (or
    the gain) is in force in the whole picture, and in its first eye (FORMAT.md section 5 step 3).
    With the family's ``exposure.write_latency``: by whether the camera's write to its sensors fits
    the blanking of the running frame - the frame of the exposure ``before`` it
    (:func:`anti_banding_exposure`; None: one that does not stretch the frame) less the readout of its
    rows. ``first`` is less than ``frames`` only on a family with ``both_eyes.first_eye_needs_ns`` (the
    Minima), where that much blanking takes the write of one of the two sensors: the eyes then differ
    for the frames between. Else, or in a mode of unknown rate, the
    family's ``latency_frames``."""
    if model is None:
        return 3, 3
    w = model.exposure.get("write_latency")
    rule = period_rule_of(model)
    if not w or not rule or not nominal_period_ns:
        n = int(model.exposure.get("latency_frames", 3))
        return n, n
    frame = rule["nominal_period_ns"]
    if before is not None:
        frame = max(frame, before[0] + rule["overhead_ns"])
    blanking = frame - model.rows * model.row_time_ns
    eyes = w["both_eyes" if stereo else "one_eye"]
    n = int(eyes["frames_fit" if blanking >= eyes["needs_ns"] else "frames"])
    one = eyes.get("first_eye_needs_ns")
    return n, int(eyes["frames_fit"]) if one is not None and blanking >= one else n


def auto_longest_exposure(model: Optional[TimingModel], filter_value: Optional[int]) -> "Optional[tuple[int, int]]":
    """``(exposure_ns, uncertainty_ns)``: the longest exposure the family's auto exposure takes
    with the mains filter ``filter_value`` in force (``mains_rows.auto_longest_half_periods``), or
    None when the family or the filter has none (FORMAT.md section 4)."""
    ex = model.exposure if model is not None else {}
    ab = ex.get("anti_banding")
    if not ab or filter_value is None:
        return None
    key = str(int(filter_value))
    n = ab["mains_rows"]["auto_longest_half_periods"].get(key)
    if n is None:
        return None
    return (_rows_exposure_ns(model, ab, ab["half_period_ns"][key], n * ab["mains_rows"]["units_per_half_period"]),
            int(ex.get("auto_longest_uncertainty_ns", 0)))


def auto_frame_period_ns(model: Optional[TimingModel], filter_value: Optional[int],
                         nominal_period_ns: Optional[int]) -> Optional[int]:
    """The frame period of a capture whose auto exposure is at its longest (a dim scene): the
    longest exposure plus the period rule's overhead when that is longer than the mode's nominal
    period (the camera stretches the frame), else the nominal period; None when not known."""
    longest = auto_longest_exposure(model, filter_value)
    rule = period_rule_of(model)
    if longest is None or not nominal_period_ns:
        return None
    if not rule:
        return int(nominal_period_ns)
    return int(max(nominal_period_ns, longest[0] + rule["overhead_ns"]))


def exposure_estimate(model: Optional[TimingModel], *, auto: Optional[bool],
                      control_value: Optional[float],
                      period_ns: Optional[int],
                      mode_period_ns: Optional[int] = None,
                      snapped: "Optional[tuple[int, int]]" = None,
                      auto_longest: "Optional[tuple[int, int]]" = None) -> "tuple[int, int]":
    """``(exposure_ns, uncertainty_ns)`` of a frame: from the exposure control
    in force for it (``control_value``; ``auto`` = auto exposure on, ``None``
    unknown), its frame period (``period_ns``: measured by the camera clock, else
    the mode's nominal one - never between arrivals, whose jitter a period rule
    would turn into an exposure; None unknown) and the mode's nominal period
    (``mode_period_ns``: 1 / its frame rate; None unknown). An exposure never
    exceeds the frame period. Unknown: half the period, +- half. A family's
    period rule times an exposure the controls do not say (auto exposure, or a manual value with no
    unit and no snap) by the frame it stretched; one that does not scale with the readout holds only
    in a mode at the sensor's own frame: a mode with a longer nominal period sets the period itself.
    ``snapped``: what the camera makes of a manual value (:func:`anti_banding_exposure`) - the
    exposure whatever the period: the camera stretches the frame to it.
    ``auto_longest``: the auto exposure's longest with the filter in force
    (:func:`auto_longest_exposure`) - an auto exposure in a frame the period rule does not time
    is at most this."""
    ex = model.exposure if model is not None else {}
    unit = ex.get("unit_ns")
    row = model.row_time_ns if model is not None else 0.0
    limit = period_ns
    rule = period_rule_of(model)
    if auto is False and snapped is not None:
        return snapped
    longer = 2 * row                             # than the rule's own frame by more than this: another frame
    if rule and mode_period_ns and mode_period_ns < rule["nominal_period_ns"] + 100_000:
        longer = max(longer, mode_period_ns - rule["nominal_period_ns"])     # "90 fps" is 90.7 in the camera
    if rule and mode_period_ns and mode_period_ns > rule["nominal_period_ns"] + longer:
        rule, limit = None, mode_period_ns       # the mode sets the period
    e = u = None
    if control_value is not None and unit and (auto is False or (auto is True and ex.get("readback_under_auto"))):
        e = control_value * unit
        u = e * ex.get("unit_rel_uncertainty", 0.0) + row / 2
    elif rule and auto is not None and period_ns:
        if period_ns > rule["nominal_period_ns"] + longer:
            e = period_ns - rule["overhead_ns"]
            u = rule["overhead_uncertainty_ns"]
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
                 platform: str = sys.platform, gain: Optional[float] = None) -> FrameTiming:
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
        rows=model.rows if model is not None else 0, gain=gain)
