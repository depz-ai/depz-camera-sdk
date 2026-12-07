"""The per-frame records of a DEPZ Odin with the firmware feature "frame-info" (contracts/frame-info).

The firmware (depz_camera_tools.flasher.sonix_features) writes, on every frame interrupt of the sensor, one entry
into a ring in the controller's memory (XDATA), which the host reads through the controller's own
extension unit (selector 1: one byte per SET [addr lo, addr hi, 0, 0xFF] + GET 4 bytes, byte 2):

    head   XDATA 0x0FC6        the next slot the firmware writes (0 .. 63)
    ring   XDATA 0x1640 ..     64 entries of 10 bytes:
             0..1  counter      frames since the camera started, low 16 bits, big-endian
             2..4  tick         the firmware's millisecond count at the frame interrupt, low 24
                                bits (MEASURED: about 1 per ms, but it misses ~8 per frame while
                                the firmware masks interrupts - not a clock; a coarse check only)
             5..6  exposure     the exposure of THIS frame in sensor lines (the firmware delays the
                                value it wrote to the sensor by the sensor's latency, 3 frames)
             7..8  VTS          the frame length of this frame in sensor lines
             9     check        (0x5A + bytes 0..8) mod 256

64 entries are 2.1 s at 30 frames per second: polling once a second loses nothing. The entries
carry no PTS; a frame of the stream is paired with its entry by the counter: one per sensor frame
while streaming (no frame interrupts when idle), like the V4L2 sequence. MEASURED on the test unit
(exposure steps 30..200 ms): an entry's exposure and frame length are of one frame (VTS = exposure +
4 lines whenever the exposure is the longer) - the firmware's delay of 3 frames is right; the entry is
written two frames after that frame (below).

Pairing (MEASURED 3 Dec 2026, the SDK's live check against the UVC metadata's PTS): frame 0 of a
stream is NOT the first entry after STREAMON - 10..12 entries come first (by mode and run) - and under
a heavy extension-unit load (the ring read without pause) the firmware can miss a frame interrupt (the
counter slips one frame behind the V4L2 sequence). The entry of frame f is written 0..9 ms before the
kernel timestamp (the start of the first packet) of frame f + 2 (``lag``: the frame whose PTS period
first shows a new frame length has it in the entry written two frames later). So
:class:`CounterPairing` pairs by time: a head read at a known host time between two frames' interrupt
windows says which frame the newest entry is; the offset counter - frame is taken when ``agree`` such
samples in a row say the same, and taken again (a slip) when ``agree`` in a row say another. :class:`FrameRecordPoller` is the source's thread that
reads the ring (one head read and the newest entry per poll; the camera's lock per read) and hands
each paired record to the frame timer.
"""
from __future__ import annotations
from ..errors import DepzError, ErrorCode

__all__: list = []          # internal: the API is the package's __all__


import contextlib
import logging
import os
import threading
from collections import deque
from dataclasses import dataclass
from typing import Callable, Iterator, Optional

_LOGGER = logging.getLogger("depz_camera_sdk.cameras.frame_info")

HEAD = 0x0FC6
RING = 0x1640
SLOTS = 64
ENTRY = 10
CHECK_SEED = 0x5A
ALLOWED = frozenset([HEAD]) | frozenset(range(RING, RING + SLOTS * ENTRY))


@dataclass(frozen=True)
class FrameRecord:
    counter: int               # low 16 bits of the frame counter
    tick: int                  # low 24 bits of the firmware's timer-0 count
    exposure_lines: int        # exposure of this frame, sensor lines
    frame_length_lines: int    # frame length (VTS) of this frame, sensor lines

    def exposure_ns(self, row_time_ns: float, row_time_uncertainty_ns: float = 0.0) -> "tuple[int, int]":
        """``(exposure_ns, uncertainty_ns)`` for FrameTiming (contracts/camera-timing ``row_time_ns``
        and its uncertainty): whole lines times the line time; the uncertainty is the line time's over
        those lines plus half a line (the sensor's sub-line start of the exposure is not known)."""
        e = self.exposure_lines * row_time_ns
        u = self.exposure_lines * row_time_uncertainty_ns + row_time_ns / 2
        return int(round(e)), int(round(u))


def entry_bytes(rec: FrameRecord) -> bytes:
    """The 10 bytes of an entry (as the firmware writes them)."""
    body = ((rec.counter & 0xFFFF).to_bytes(2, "big") + (rec.tick & 0xFFFFFF).to_bytes(3, "big")
            + (rec.exposure_lines & 0xFFFF).to_bytes(2, "big") + (rec.frame_length_lines & 0xFFFF).to_bytes(2, "big"))
    return body + bytes([(CHECK_SEED + sum(body)) & 0xFF])


def parse_entry(data: bytes) -> FrameRecord | None:
    """The record of one entry, or None (a wrong check: never written, or torn by the read)."""
    if len(data) != ENTRY or (CHECK_SEED + sum(data[:9])) & 0xFF != data[9]:
        return None
    return FrameRecord(counter=int.from_bytes(data[0:2], "big"), tick=int.from_bytes(data[2:5], "big"),
                       exposure_lines=int.from_bytes(data[5:7], "big"),
                       frame_length_lines=int.from_bytes(data[7:9], "big"))


class FrameRingReader:
    """Reads the entries written since the last poll. ``read_byte(addr)`` reads one XDATA byte; only
    the head and the ring are ever asked for. The first poll returns the newest SLOTS - 1 entries.

    The reader keeps the frame counter across polls (:meth:`poll_counted`: unwrapped, the 16-bit
    wrap between two polls taken out) and sees a ring lapped between two polls (more than
    SLOTS - 1 frames: the head alone undercounts by 64): it then reads the whole ring and counts
    the entries already overwritten in :attr:`lost`."""

    def __init__(self, read_byte: Callable[[int], int], *,
                 guard: Optional[Callable[[], "contextlib.AbstractContextManager"]] = None,
                 clock: Optional[Callable[[], int]] = None) -> None:
        self._read = read_byte
        self._guard = guard or contextlib.nullcontext   # held around one head read / one entry read
        self._clock = clock
        self._last = None          # the head of the previous poll
        self._counter = None       # the unwrapped counter of the newest entry returned
        self.lost = 0
        """Entries the reader never returned: overwritten before a poll (a lapped ring) or torn."""
        self.head_read_ns: Optional[tuple[int, int]] = None
        """Host times (``clock``) just before and just after the last poll's head read."""
        self.newest: Optional[int] = None
        """The unwrapped counter of the entry before the head at the last poll (the newest the
        firmware had written when the head was read), or None (not read, or torn)."""

    def seed(self, head: int, counter: int) -> None:
        """Continue from a ring read before (:func:`probe`): the head then and the counter of the
        newest entry; the first poll returns only what came after."""
        self._last = head % SLOTS
        self._counter = counter

    def _head(self) -> int:
        a = self._clock() if self._clock else 0
        with self._guard():
            head = self._byte(HEAD)
        if self._clock:
            self.head_read_ns = (a, self._clock())
        return head % SLOTS

    def _byte(self, addr: int) -> int:
        if addr not in ALLOWED:
            raise DepzError(ErrorCode.INVALID_ARGUMENT, f"XDATA {addr:#06x} is not the frame ring")
        return self._read(addr)

    def _entry(self, slot: int) -> FrameRecord | None:
        at = RING + slot * ENTRY
        for _ in range(2):                       # once more when torn by the firmware's write
            with self._guard():
                rec = parse_entry(bytes(self._byte(at + i) for i in range(ENTRY)))
            if rec is not None:
                return rec
        return None

    def poll_newest(self) -> "list[tuple[int, FrameRecord]]":
        """The newest entry, with its unwrapped counter, when it is new since the last poll (else
        ``[]``): one head read and one entry (11 bytes) - what a poll under auto exposure needs.
        The entries in between are skipped on purpose (not counted in :attr:`lost`). Sets
        :attr:`newest` and :attr:`head_read_ns`."""
        head = self._head()
        self._last = head
        self.newest = None
        rec = self._entry((head - 1) % SLOTS)
        if rec is None:
            return []
        if self._counter is None:
            c = rec.counter
        else:
            d = self._ahead(rec)
            if d == 0:
                self.newest = self._counter if rec.counter == self._counter & 0xFFFF else None
                return []
            c = self._counter + d
        self._counter = c
        self.newest = c
        return [(c, rec)]

    def poll(self) -> "list[FrameRecord]":
        """The entries written since the last poll, oldest first."""
        return [rec for _, rec in self.poll_counted()]

    def _ahead(self, rec: FrameRecord) -> int:
        """How many frames ``rec`` is after the newest entry returned (0: that one or older)."""
        d = (rec.counter - self._counter) % (1 << 16)
        return 0 if d >= 1 << 15 else d

    def poll_counted(self) -> "list[tuple[int, FrameRecord]]":
        """Like :meth:`poll`, each entry with its unwrapped counter (continued across polls)."""
        head = self._head()
        self.newest = None
        if self._last is None:
            n = SLOTS - 1
        else:
            n = (head - self._last) % SLOTS
        self._last = head
        recs, top = self._read_slots(head, n)
        if self._counter is not None:
            if n == 0:                           # nothing new - or exactly one lap: the newest says
                top = self._entry((head - 1) % SLOTS)
                lapped = top is not None and self._ahead(top) > 0
            else:                                # the oldest new one is further on than n frames
                lapped = bool(recs) and self._ahead(recs[0]) > n
            if lapped:
                recs, top = self._read_slots(head, SLOTS - 1)
        out = []
        for rec in recs:
            if self._counter is None:
                c = rec.counter
            else:
                d = self._ahead(rec)
                if d == 0:
                    continue                     # returned before
                self.lost += d - 1
                c = self._counter + d
            self._counter = c
            out.append((c, rec))
        if top is not None and self._counter is not None and top.counter == self._counter & 0xFFFF:
            self.newest = self._counter
        return out

    def _read_slots(self, head: int, n: int) -> "tuple[list[FrameRecord], FrameRecord | None]":
        """The valid entries of the ``n`` slots before ``head``, oldest first (the slot being
        written next is skipped), and the entry of slot head - 1 (None: not read or torn)."""
        out = []
        top = None
        for k in range(n, 0, -1):
            rec = self._entry((head - k) % SLOTS)
            if rec is not None:
                out.append(rec)
                if k == 1:
                    top = rec
        return out, top


def unwrap(records: "list[FrameRecord]", counter_bits: int = 16, tick_bits: int = 24) -> Iterator[tuple]:
    """``(counter, tick)`` of each record with the wraps of the low bits taken out (records in order,
    within this list only: across polls :meth:`FrameRingReader.poll_counted` keeps the count)."""
    c0 = t0 = None
    cw = tw = 0
    for r in records:
        if c0 is not None and r.counter < c0:
            cw += 1 << counter_bits
        if t0 is not None and r.tick < t0:
            tw += 1 << tick_bits
        c0, t0 = r.counter, r.tick
        yield r.counter + cw, r.tick + tw


def open_reader_linux(dev_path: str, unit: int, *, ioctl, opener: Callable = os.open,
                      guard: Optional[Callable] = None, clock: Optional[Callable[[], int]] = None):
    """``(reader, close)`` for the Odin behind the video node ``dev_path`` with its Sonix extension
    unit ``unit``: read-only, the head and the ring only. Without ``guard`` the caller holds the
    camera's lock (depz_camera_metadata_codec._xulock.lock_usb_device) while it polls; with it the reader holds
    ``guard()`` around each head read and each entry read."""
    from ._flash_read_sonix import _V4l2Unit
    fd = opener(dev_path, os.O_RDWR | os.O_NONBLOCK)
    xu = _V4l2Unit(fd, ioctl, unit)

    def read_byte(addr: int) -> int:
        if addr not in ALLOWED:
            raise DepzError(ErrorCode.INVALID_ARGUMENT, f"XDATA {addr:#06x} is not the frame ring")
        xu.set(1, bytes([addr & 0xFF, addr >> 8, 0, 0xFF]))
        return xu.get(1, 4)[2]

    def close() -> None:
        try:
            os.close(fd)
        except OSError:
            pass
    return FrameRingReader(read_byte, guard=guard, clock=clock), close


def probe(reader: FrameRingReader) -> "tuple[int, int] | None":
    """``(head, counter of the newest entry)`` when the camera keeps the ring (the firmware feature
    frame-info): the head is a slot and the two newest entries pass their checks and follow each
    other; else None (no such firmware - or a camera whose ring holds nothing yet: none of its
    streams since power-up has run). Read it BEFORE the stream starts and :meth:`~FrameRingReader.seed`
    the reader with it: the first poll then reads only what the stream wrote."""
    head = reader._head()
    if not 0 <= head < SLOTS:
        return None
    newest = reader._entry((head - 1) % SLOTS)
    before = reader._entry((head - 2) % SLOTS)
    if newest is None or before is None or (newest.counter - before.counter) % (1 << 16) != 1:
        return None
    return head, newest.counter


class LinuxFrameRecords:
    """The ring of one Odin, read beside its stream (:meth:`PlatformBackend.open_frame_records`):
    :attr:`reader` is seeded with the ring as it was before the stream; the camera's lock is held
    around each single read."""

    def __init__(self, reader: FrameRingReader, close: Callable[[], None], head: int, counter: int) -> None:
        self.reader = reader
        self.head = head
        self.counter = counter
        self._close = close

    def close(self) -> None:
        self._close()


def open_records_linux(dev_path: str, *, sysfs: str = "/sys/class/video4linux",
                       opener: Callable = os.open, ioctl: Optional[Callable] = None,
                       lock_timeout: float = 0.0, clock: Optional[Callable[[], int]] = None,
                       ) -> Optional[LinuxFrameRecords]:
    """The frame ring of the Odin behind ``dev_path`` - opened, probed (:func:`probe`) and seeded -
    or None: not a camera with the Sonix extension unit, a firmware without frame-info, a ring
    with nothing yet, the camera's lock taken, or any failure of the system. Call it before the
    stream starts. Every head read and entry read holds the camera's lock
    (``depz_camera_metadata_codec._xulock``, for at most ``lock_timeout`` s to take it: a poll that cannot have it is
    skipped by the poller), never a whole poll: a correction written meanwhile waits ~12 ms."""
    from depz_camera_metadata_codec._xulock import lock_usb_device, unlock
    from ._flash_read import _usb_device_dir, extension_units
    from ._flash_read_sonix import sonix_unit
    if ioctl is None:
        try:
            import fcntl
        except ImportError:
            return None
        ioctl = fcntl.ioctl
    usb = _usb_device_dir(dev_path, sysfs)
    if usb is None:
        return None
    try:
        unit = sonix_unit(extension_units((usb / "descriptors").read_bytes()))
    except OSError:
        return None
    if unit is None:
        return None

    @contextlib.contextmanager
    def guard():
        fd = lock_usb_device(str(usb), lock_timeout)
        try:
            yield
        finally:
            unlock(fd)
    try:
        reader, close = open_reader_linux(dev_path, unit, ioctl=ioctl, opener=opener, guard=guard, clock=clock)
    except OSError:
        return None
    try:
        got = probe(reader)
    except OSError as e:
        _LOGGER.debug("frame ring of %s not read: %s", dev_path, e)
        got = None
    if got is None:
        close()
        return None
    reader.seed(*got)
    return LinuxFrameRecords(reader, close, *got)


# ─── pairing the counter with the stream's frames ───────────────────────────────────────

class CounterPairing:
    """Which frame of the stream (its number, the source's ``sequence``) an entry belongs to:
    ``frame = counter - offset``. The offset is found from samples - a head read between host
    times ``a`` and ``b`` (the frames' kernel timestamps' clock) and the counter of the newest
    entry then - against the frames' kernel timestamps: the entry of frame ``f`` is written in the
    window ``[t - before_ns, t + after_ns]`` of the timestamp ``t`` of frame ``f + lag``. A sample
    whose read touches no window says the newest entry is that of the last frame whose window ended
    before ``a``, less ``lag``; one that touches a window, or whose neighbours are not both known (a
    lost frame), says nothing. The
    offset is taken when ``agree`` samples in a row say the same; once taken, ``agree`` samples
    in a row that say another one take that (a slip of the firmware's counter: :attr:`slips`).
    No thread: the poller calls it under its own lock."""

    def __init__(self, before_ns: int, after_ns: int, agree: int = 3, lag: int = 0, keep_frames: int = 256,
                 max_wait_ns: int = 3_000_000_000) -> None:
        self.before_ns = int(before_ns)
        self.after_ns = int(after_ns)
        self.lag = int(lag)
        self.agree = max(1, int(agree))
        self.max_wait_ns = int(max_wait_ns)
        self._frames: "dict[int, int]" = {}
        self._order: "deque[int]" = deque()
        self._keep = keep_frames
        self._pending: "deque[tuple[int, int, int]]" = deque(maxlen=64)
        self._run: "list[int]" = []
        self.offset: Optional[int] = None
        self.slips = 0
        self.samples_used = 0

    def note_frame(self, frame: int, t_ns: int) -> None:
        """Frame number ``frame`` of the stream has the kernel timestamp ``t_ns``."""
        if frame in self._frames:
            return
        self._frames[frame] = int(t_ns)
        self._order.append(frame)
        while len(self._order) > self._keep:
            self._frames.pop(self._order.popleft(), None)

    def note_sample(self, a_ns: int, b_ns: int, counter: int) -> None:
        """The head was read between ``a_ns`` and ``b_ns``; the newest entry then had ``counter``."""
        self._pending.append((int(a_ns), int(b_ns), int(counter)))

    def _place(self, a: int, b: int) -> "int | None | bool":
        """The frame the newest entry at a head read in [a, b] belongs to; None: the sample says
        nothing; False: not yet (the frames after it have not come)."""
        if not self._frames:
            return False
        latest = max(self._frames.values())
        if latest - self.before_ns <= b:
            return False                         # a frame whose window may hold b is still to come
        best = None
        for f, t in self._frames.items():
            if t - self.before_ns <= b and t + self.after_ns >= a:
                return None                      # the read touches a frame's window
            if t + self.after_ns < a and (best is None or f > best):
                best = f
        if best is None or best + 1 not in self._frames:
            return None                          # before the first frame known, or a lost frame next
        return best - self.lag

    def resolve(self, now_ns: int) -> str:
        """Place the samples that can be placed. Returns ``"anchored"`` when the offset was taken
        for the first time, ``"slipped"`` when it changed, else ``""``."""
        event = ""
        keep = deque(maxlen=self._pending.maxlen)
        while self._pending:
            a, b, c = self._pending.popleft()
            f = self._place(a, b)
            if f is False:
                if now_ns - b < self.max_wait_ns:
                    keep.append((a, b, c))
                continue
            if f is None:
                continue
            self.samples_used += 1
            cand = c - f
            if cand == self.offset:
                self._run = []
                continue
            if self._run and self._run[-1] != cand:
                self._run = []
            self._run.append(cand)
            if len(self._run) >= self.agree:
                event = "anchored" if self.offset is None else "slipped"
                if self.offset is not None:
                    self.slips += 1
                self.offset = cand
                self._run = []
        self._pending = keep
        return event


class FrameRecordPoller:
    """The source's thread (``depz-frame-records``) that reads an Odin's ring beside its stream and
    hands every paired entry to ``on_record(frame, counter, record)``.

    - ``records``: :class:`LinuxFrameRecords` (any object with ``reader``: a seeded
      :class:`FrameRingReader` with a clock, and ``close()``);
    - ``config``: the family's ``timing.json`` ``exposure.frame_record`` (poll periods, the
      interrupt window, ``pair_agree``);
    - ``is_auto()``: whether auto exposure is on (``None``: not known - polled as under auto);
      under auto every ``poll_ns`` the head and the newest entry only; under manual exposure (the
      control journal is exact) every ``manual_poll_ns``; ``dense``: every new entry once a second
      (for a program that needs each frame's exposure: ~36 % of the control endpoint);
    - ``on_reset()``: the pairing changed (a slip): the records handed over so far are dropped.

    The source tells it each frame (:meth:`note_frame`: number and kernel timestamp). A poll that
    cannot have the camera's lock is skipped; the thread gives up (logged once) after
    ``max_failures`` failed polls in a row. Entries read before the pairing is known are kept (up
    to 64) and handed over once it is."""

    def __init__(self, records, config: dict, *, on_record: Callable[[int, int, FrameRecord], None],
                 on_reset: Callable[[], None] = lambda: None,
                 is_auto: Callable[[], Optional[bool]] = lambda: None,
                 clock: Callable[[], int], dense: bool = False, max_failures: int = 20,
                 name: str = "depz-frame-records") -> None:
        self.records = records
        self.reader: FrameRingReader = records.reader
        self.config = config
        self.pairing = CounterPairing(config["interrupt_before_frame_ns"], config["interrupt_after_frame_ns"],
                                      config.get("pair_agree", 3), lag=config.get("record_lag_frames", 0))
        self._on_record = on_record
        self._on_reset = on_reset
        self._is_auto = is_auto
        self._clock = clock
        self.dense = dense
        self._max_failures = max_failures
        self._name = name
        self._lock = threading.Lock()
        self._stop = threading.Event()
        self._thread: Optional[threading.Thread] = None
        self._waiting: "deque[tuple[int, FrameRecord]]" = deque(maxlen=64)
        self.polls = 0
        self.failures = 0
        self.handed = 0
        self.gave_up = False

    # ── the source's side ──
    def note_frame(self, frame: int, t_ns: int) -> None:
        with self._lock:
            self.pairing.note_frame(frame, t_ns)

    def start(self) -> None:
        if self._thread is None and not self._stop.is_set():
            self._thread = threading.Thread(target=self._run, name=self._name, daemon=True)
            self._thread.start()

    def stop(self, timeout: float = 1.0) -> None:
        """Stop the thread (it finishes the read it is in: ~12 ms at most)."""
        self._stop.set()
        t = self._thread
        if t is not None and t is not threading.current_thread():
            t.join(timeout)

    @property
    def running(self) -> bool:
        return self._thread is not None and self._thread.is_alive()

    def interval_ns(self) -> int:
        if self.dense:
            return 1_000_000_000
        auto = self._is_auto()
        return int(self.config["manual_poll_ns"] if auto is False else self.config["poll_ns"])

    # ── one poll (the thread's loop; tests call it directly) ──
    def poll_once(self) -> int:
        """Read the ring once and hand over what is paired; the number of records handed over."""
        try:
            got = self.reader.poll_counted() if self.dense else self.reader.poll_newest()
        except OSError as e:
            self.failures += 1
            _LOGGER.debug("frame ring poll failed (%d in a row): %s", self.failures, e)
            return 0
        self.failures = 0
        self.polls += 1
        with self._lock:
            if self.reader.newest is not None and self.reader.head_read_ns is not None:
                a, b = self.reader.head_read_ns
                self.pairing.note_sample(a, b, self.reader.newest)
            event = self.pairing.resolve(self._clock())
            offset = self.pairing.offset
            self._waiting.extend(got)
            out = []
            if offset is not None:
                out = [(c - offset, c, rec) for c, rec in self._waiting]
                self._waiting.clear()
        if event == "slipped":
            _LOGGER.warning("frame ring: the camera's frame counter slipped against the stream "
                            "(now frame = counter - %d); records paired again", offset)
            self._on_reset()
        elif event == "anchored":
            _LOGGER.info("frame ring paired: frame = counter - %d", offset)
        for frame, c, rec in out:
            if frame >= 0:
                self._on_record(frame, c, rec)
                self.handed += 1
        return len(out)

    def _run(self) -> None:
        try:
            while not self._stop.is_set():
                self.poll_once()
                if self.failures >= self._max_failures:
                    self.gave_up = True
                    _LOGGER.warning("frame ring: %d polls in a row failed - the exposure is taken "
                                    "from the controls from now on", self.failures)
                    return
                self._stop.wait(self.interval_ns() / 1e9)
        except Exception:                            # noqa: BLE001 - a thread must not die loudly
            self.gave_up = True
            _LOGGER.exception("frame ring poller crashed - the exposure is taken from the controls")
