# SPDX-License-Identifier: Apache-2.0
"""Progress of a blocking call: ``progress=`` of :func:`~depz_camera_sdk_inference.build_inference`,
:func:`~depz_camera_sdk_inference.download_model` and :meth:`Pipeline.start
<depz_camera_sdk.Pipeline.start>`, or :func:`~depz_camera_sdk.set_progress` for the whole program.

In a terminal nothing is needed: a call that is given no function shows itself, one line on standard
error for each step that takes more than a second. Not where standard error is no terminal (a pipe, a
service, a notebook). ``DEPZ_PROGRESS`` or :attr:`Settings.progress
<depz_camera_sdk.Settings.progress>` says otherwise: ``off``, ``plain``, ``json``.

A progress function is called as ``progress(event)`` on the CALLER's thread, inside the call, at
least once a second, with a :class:`ProgressEvent`: what the call is at, the bytes, the speed, the
time left, what is waited for (C: ``depz_progress_event_t``; the words and the rules:
``contracts/sdk/progress.json``). The steps:

* ``"camera"`` - :meth:`Pipeline.start` opens the source (not told for a recording; ``"starting_again"``:
  one eye of the camera sent no picture, so its stream is started again; in the dark this cannot be judged);
* ``"download"`` - the files of a model that are not there;
* ``"prepare"`` - the model on its engine: opened, built (``"building"``: TensorRT makes the model's
  plan, minutes, once per model, GPU and size), run once (``"warmup"``, in :meth:`Pipeline.start`);
* ``"picture"`` - the wait for a pipeline's first frame, told by the first :meth:`Pipeline.get
  <depz_camera_sdk.Pipeline.get>`, and only to the function of ``set_progress``;
* ``"engines"`` - the files of engine packs.

A function that returns a true value cancels the call: it raises ``DepzError`` with the code
``aborted``. One that raises cancels it too, and the call raises that exception. At the end of a step
(``"end"``, ``"stopped"``) there is nothing left to cancel: the answer is not looked at, an exception is
logged, and the finished result stays. Ctrl+C ends the call with or without a function
(``KeyboardInterrupt``).

The function passed to a call wins over the program's; it is held for the call's duration in a
context variable (so a thread the call starts does not see it). :func:`~depz_camera_sdk.set_progress`
during a call takes effect at the call's next event.
"""
from __future__ import annotations

__all__: list = []          # internal: the API is the package's __all__


import contextlib
import contextvars
import logging
import time
from dataclasses import dataclass
from typing import Callable, Iterator, Optional

from .errors import DepzError, ErrorCode

_LOGGER = logging.getLogger(__name__)

STEPS = ("camera", "download", "prepare", "picture", "engines")
STATES = ("begin", "going", "end", "stopped")
DETAILS = ("", "waiting_for_other", "checking", "unpacking", "building", "warmup", "starting_again")


@dataclass(frozen=True)
class ProgressEvent:
    """One event of what takes time. A number that is not known is ``None``; none is a guess:
    ``seconds_left`` is what is left of the bytes at the speed of the last seconds."""

    step: str
    """``"camera"``, ``"download"``, ``"prepare"``, ``"picture"``, ``"engines"``. Here, in ``state`` and in
    ``detail``: a word this version does not have yet is ``"unknown(7)"``, with the library's number."""
    state: str
    """``"begin"``, ``"going"``, ``"end"``; ``"stopped"``: it did not do what it is for (the call says
    why, or goes on with another engine)."""
    detail: str = ""
    """``""``, ``"waiting_for_other"``, ``"checking"``, ``"unpacking"``, ``"building"``, ``"warmup"``,
    ``"starting_again"`` (one eye of the camera sent no picture: its stream is started again)."""
    name: str = ""
    """The file, the engine, the component or the camera's serial."""
    item: int = 1
    """Which of ``items`` files, from 1."""
    items: int = 1
    """How many files."""
    done: Optional[int] = None
    """Bytes of this file so far."""
    total: Optional[int] = None
    """Bytes of this file."""
    bytes_per_s: Optional[float] = None
    """Over the last 5 seconds."""
    seconds_left: Optional[float] = None
    """Only while bytes arrive."""
    quiet_s: Optional[float] = None
    """How long no byte has come, while some are awaited."""
    elapsed_s: float = 0.0
    """Since the step began."""
    earlier_s: Optional[float] = None
    """How long the same preparation took on this machine before."""
    earlier_other_model: bool = False
    """``earlier_s`` is another model's on this engine."""


def _word(words: "tuple[str, ...]", number: int) -> str:
    return words[number] if 0 <= number < len(words) else f"unknown({number})"


def event_of(step: int, state: int, detail: int, name: str, item: int, items: int, *numbers) -> ProgressEvent:
    """The event of a ``depz_progress_event_t``'s fields, in their order. Internal."""
    *known, elapsed, earlier, other = numbers
    done, total, speed, left, quiet = (None if v < 0 else v for v in known)
    return ProgressEvent(_word(STEPS, step), _word(STATES, state), _word(DETAILS, detail), name, item, items, done, total, speed, left,
                         quiet, elapsed, None if earlier < 0 else earlier, bool(other))


Progress = Callable[[ProgressEvent], Optional[bool]]
"""``progress(event) -> cancel``: see the module."""

_current: "contextvars.ContextVar[Optional[Progress]]" = contextvars.ContextVar(
    "depz_progress", default=None)
_program: "Optional[Progress]" = None          # set_progress's


def set_progress(progress: "Optional[Progress]") -> None:
    """Tell ``progress(event)`` (a :class:`~depz_camera_sdk.ProgressEvent`) of every call that takes
    time and is given no function of its own - a model's download, its preparation, a pipeline's
    start, an engine pack's installation - and of the wait for a pipeline's first picture::

        set_progress(lambda e: print(e.step, e.state, e.done, e.total))

    It is called on the thread of the call, inside it, at least once a second; a true return cancels
    the call (``DepzError`` ``aborted``), an exception too, see :mod:`depz_camera_sdk.progress`. For the whole program,
    whatever :func:`configure` changes later; a call under way is told from its next event. ``None``: the SDK's own line in a terminal again, as at the
    start of the program; for silence set ``Settings(progress="off")`` or ``DEPZ_PROGRESS=off``."""
    if progress is not None and not callable(progress):
        raise DepzError(ErrorCode.INVALID_ARGUMENT, f"progress must be a function or None, got {progress!r}")
    global _program
    _program = progress


def own() -> "Optional[Progress]":
    """The call's own function. Internal."""
    return _current.get()


def listener() -> "Optional[Progress]":
    """Who is told of an event now: the call's own function, else the program's. Internal."""
    return _current.get() or _program


@contextlib.contextmanager
def reporting(progress: Optional[Progress]) -> Iterator[None]:
    """Report to ``progress`` for the duration of the block (None: keep the caller's: a call
    made inside another one reports to the outer one's function)."""
    if progress is None:
        yield
        return
    token = _current.set(progress)
    try:
        yield
    finally:
        _current.reset(token)


def ask(listener: Progress, event: ProgressEvent) -> bool:
    """Tell ``listener`` -> whether to cancel; its exception goes on. At the end of a step neither:
    the work is done, or its own error is on the way. Internal."""
    if event.state not in ("end", "stopped"):
        return bool(listener(event))
    try:
        listener(event)
    except Exception:
        _LOGGER.warning("the progress function failed at the end of the step %s (ignored)", event.step,
                        exc_info=True)
    return False


def report(event: ProgressEvent) -> None:
    """Tell who listens of a step Python does itself; a cancel raises ``aborted``, an exception of
    the function goes on. Internal."""
    fn = listener()
    if fn is not None and ask(fn, event):
        raise DepzError(ErrorCode.ABORTED, f"cancelled by the progress function ({event.step})",
                        {"stage": event.step})


@contextlib.contextmanager
def step(word: str, name: str = "") -> Iterator[None]:
    """Report the step's begin (may cancel) and its end, or ``stopped`` when the block raises. Internal."""
    report(ProgressEvent(word, "begin", name=name))
    began = time.monotonic()
    state = "stopped"
    try:
        yield
        state = "end"
    finally:
        report(ProgressEvent(word, state, name=name, elapsed_s=time.monotonic() - began))
