# SPDX-License-Identifier: Apache-2.0
"""Progress of a blocking call: ``progress=`` of :func:`~depz_camera_sdk_inference.build_inference`,
:func:`~depz_camera_sdk_inference.download_model` and :meth:`Pipeline.start
<depz_camera_sdk.Pipeline.start>`.

A progress function is called as ``progress(stage, done, total)`` on the CALLER's thread,
inside the call (C: ``depz_progress_fn``). ``stage`` is a short code:

* ``"download"`` - a model file is being downloaded; ``done`` / ``total`` in bytes
  (``total`` < 0 when the server does not say);
* ``"prepare"`` - an engine is being created for the model (ONNX Runtime sessions, OpenVINO
  compiles, TensorRT loading a plan): ``(0, 1)`` when it starts, ``(1, 1)`` when it ends; a
  first run can take a minute or more;
* ``"build"`` - TensorRT has no plan for this model, GPU and size and builds one (minutes,
  once), inside ``"prepare"``: ``(0, 1)`` / ``(1, 1)``;
* ``"warmup"`` - :meth:`Pipeline.start` warms the engine up: ``(0, 1)`` / ``(1, 1)``.

A function that returns a true value cancels the call: it raises ``DepzError`` with the code
``aborted`` at the next point it can stop (between download chunks, before a stage). A function
that raises is ignored (logged): reporting never breaks a call.

There is no process-wide listener: the function is the one passed to the call, held for the
call's duration in a context variable (so a thread the call starts does not see it).
"""
from __future__ import annotations

__all__: list = []          # internal: the API is the package's __all__


import contextlib
import contextvars
import logging
from typing import Callable, Iterator, Optional

from .errors import DepzError, ErrorCode

_LOGGER = logging.getLogger(__name__)

Progress = Callable[[str, int, int], Optional[bool]]
"""``progress(stage, done, total) -> cancel``: see the module."""

_current: "contextvars.ContextVar[Optional[Progress]]" = contextvars.ContextVar(
    "depz_progress", default=None)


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


def report(stage: str, done: int, total: int, *, may_cancel: bool = True) -> None:
    """Tell the current progress function; a cancel (a true return) raises ``aborted``."""
    fn = _current.get()
    if fn is None:
        return
    try:
        cancel = fn(stage, int(done), int(total))
    except Exception:
        _LOGGER.debug("progress function raised (ignored)", exc_info=True)
        return
    if cancel and may_cancel:
        raise DepzError(ErrorCode.ABORTED, f"cancelled by the progress function ({stage})",
                        {"stage": stage})


def download_callback() -> "Optional[Callable[[int, int], None]]":
    """The ``(done, total)`` callback of a download for the current progress function, or None."""
    if _current.get() is None:
        return None
    return lambda done, total: report("download", done, total if total else -1)


@contextlib.contextmanager
def stage(name: str) -> Iterator[None]:
    """Report ``name`` as ``(0, 1)`` on entry (may cancel) and ``(1, 1)`` on exit, also on
    error (never cancels: the work is done)."""
    report(name, 0, 1)
    try:
        yield
    finally:
        report(name, 1, 1, may_cancel=False)
