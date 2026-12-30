# SPDX-License-Identifier: Apache-2.0
"""InferenceEngine + InferenceFuture ABCs.

Common contract for OpenVINO and ONNX backends. Both engines submit
work asynchronously and return a Future-like handle that the pipeline
worker polls between iterations. Designed to map 1:1 to std::future
in a future C++ port.
"""

__all__: list = []          # internal: the API is the package's __all__


import contextlib
import ctypes
import os
import threading
import time
from abc import ABC, abstractmethod
from typing import Callable, ClassVar, Optional

import numpy as np

from depz_camera_sdk import _runtime
from depz_camera_sdk.errors import DepzError, ErrorCode

from ._records import RunningEngineInfo  # noqa: F401  (the records: _records.py)


def _runtime_code(exc: BaseException) -> ErrorCode:
    """The code of an exception a third-party runtime raised (onnxruntime,
    openvino, tensorrt, librknnrt, numpy): the engines' boundary with them,
    the only place that maps built-in exception types to codes."""
    if isinstance(exc, DepzError):
        return exc.code
    if isinstance(exc, TimeoutError):
        return ErrorCode.TIMEOUT
    if isinstance(exc, (FileNotFoundError, LookupError)):
        return ErrorCode.NOT_FOUND
    if isinstance(exc, OSError):
        return ErrorCode.IO_ERROR
    if isinstance(exc, (ValueError, TypeError)):
        return ErrorCode.INVALID_ARGUMENT
    return ErrorCode.INTERNAL


_STACK_T_BYTES = 64     # room for any platform's stack_t (24 bytes on 64-bit Linux and macOS)


@contextlib.contextmanager
def keep_signal_stack():
    """Leave the calling thread's alternate signal stack as it was (POSIX; nothing to do on
    Windows). A context manager and a decorator, for every piece of code that uses an
    ``openvino.Core`` (tests/test_openvino_signal_stack.py checks that each does; the viewer,
    which uses only the public API, has its own copy for its probes).

    OpenVINO (seen with 2026.2.1, CPU plugin) gives the calling thread an alternate signal
    stack of its own the first time a core loads the device's plugin (``available_devices``,
    ``get_property``, ``compile_model``), remembers the one that was there, and when the core
    goes it sets the remembered one on whichever thread releases it and frees its own. With two
    cores alive at once and not released in reverse order, or a core used on one thread and
    released on another, a thread is left with a FREED alternate stack. CPython runs its signal
    handlers there (``SA_ONSTACK``), so the next Ctrl-C or SIGTERM is not handled: the kernel
    cannot write the signal frame and ends the process with SIGSEGV (no traceback, no clean
    stop - also in the middle of a camera write).

    Put back at once, what OpenVINO remembers is always a stack that is still there, and the
    thread never runs a handler on OpenVINO's."""
    if os.name != "posix":
        yield
        return
    libc = ctypes.CDLL(None, use_errno=True)
    before = ctypes.create_string_buffer(_STACK_T_BYTES)
    known = libc.sigaltstack(None, before) == 0
    try:
        yield
    finally:
        if known:
            # The same bytes back: no knowledge of stack_t's layout. It can only fail while a
            # handler is running on that very stack, and then nothing has replaced it.
            libc.sigaltstack(before, None)


def _engine_error(exc: BaseException, engine: str,
                 code: "ErrorCode | None" = None,
                 message: "str | None" = None) -> DepzError:
    """``exc`` as the :class:`DepzError` a caller of an engine sees: itself
    when it is one, otherwise a ``DepzError`` with ``code`` (default: the
    code of the exception, :func:`_runtime_code`) and
    the runtime's exception as its ``__cause__`` - an exception of a
    third-party runtime (onnxruntime, openvino, tensorrt, librknnrt) never
    leaves an engine as it is."""
    if isinstance(exc, DepzError):
        return exc
    err = DepzError(code or _runtime_code(exc), message or str(exc) or type(exc).__name__,
                    {"engine": engine, "exception": type(exc).__name__})
    err.__cause__ = exc
    return err


def checked_output(out: np.ndarray, declared: "Optional[tuple[Optional[int], ...]]",
                   engine: str, output: str) -> np.ndarray:
    """``out`` when it is what the model declares, else ``DepzError``
    ``internal`` (contracts/sdk/porting.md "An engine's output is the
    model's"): never empty, the declared rank, every static declared
    dimension (``declared``: the output's dimensions, None for one of any
    size; None for a rank nobody knows). A runtime can hand back an empty
    or misshapen tensor instead of raising - OpenVINO 2026.2.1's CPU plugin
    returns [0, 0, 0, 0] for a run-time shape error on 1 or 2 threads."""
    got = tuple(int(d) for d in out.shape)
    why = None
    if out.size == 0:
        why = "it is empty"
    elif declared is not None and len(got) != len(declared):
        why = f"its rank is {len(got)}, the model declares {len(declared)}"
    elif declared is not None and any(d is not None and d != g for d, g in zip(declared, got)):
        why = "its shape is not the declared one"
    if why is None:
        return out
    raise DepzError(
        ErrorCode.INTERNAL,
        f"the {engine} run gave output {output!r} of shape {list(got)}, "
        f"which is not the model's {_shape_text(declared)}: {why}",
        {"engine": engine, "output": output, "shape": list(got),
         "declared": None if declared is None else [d if d is not None else -1 for d in declared]})


def _shape_text(declared) -> str:
    if declared is None:
        return "(any shape)"
    return "[" + ", ".join("?" if d is None else str(d) for d in declared) + "]"


class InferenceFuture(ABC):
    """Result handle for one in-flight inference."""

    @abstractmethod
    def done(self) -> bool: ...

    @abstractmethod
    def wait(self, timeout: Optional[float] = None) -> bool:
        """Block up to `timeout` seconds. Return True if completed."""

    @abstractmethod
    def result(self) -> np.ndarray:
        """Return raw disparity output (h_canvas × w_canvas float32).
        Raises if errored or not yet done."""


class InferenceEngine(ABC):
    """Stereo inference backend.

    Lifecycle:
        engine = SomeEngine(model_path, ...)
        engine.warmup()
        future = engine.submit(*blobs)
        ...
        if future.done(): disp = future.result()
        ...
        engine.shutdown()

    Most stereo nets have 2 image inputs (L, R). Multi-stage variants
    (e.g. CREStereo "combined" with init/next pairs at two resolutions)
    declare 4 inputs. The architecture's `preprocess` produces blobs in
    the order the model declares them; the engine just forwards them.

    Thread-safety:
        - submit() / shutdown() called from the pipeline worker thread only.
        - InferenceFuture.done()/result() may be called from the same
          worker — no other thread should touch them.
    """

    # Set by :func:`make_engine` after construction (the registry knows
    # the canonical slug; the engine subclass only knows its device/EP).
    # Empty string when constructed directly (test mocks, custom code
    # bypassing the registry).
    slug: str = ""

    # Keyword options the constructor accepts besides the model path and
    # the device / execution provider. :func:`make_engine` checks caller
    # kwargs against this so an option meant for another engine kind is
    # reported by name instead of surfacing as a bare ``TypeError``.
    OPTIONS: ClassVar[frozenset] = frozenset()

    def __init__(self, model_path: str) -> None:
        # Public attribute — ``NeuralInferenceBase.model_path`` reads it
        # through. Subclasses must call ``super().__init__(model_path)``.
        self.model_path: str = model_path

    @property
    @abstractmethod
    def input_shapes(self) -> tuple[tuple[int, ...], ...]:
        """Per-input NCHW shapes in declared model order. The single
        engine-introspection primitive: warmup uses it to allocate
        zero-filled blobs, and :attr:`input_size` derives the canvas
        H×W from it."""

    @property
    def input_size(self) -> tuple[int, int]:
        """(canvas_h, canvas_w) of the *largest* model input — the
        architecture's canvas size. Multi-resolution models report
        the full-res input; downsampled inputs are produced by the
        architecture's preprocess from the same canvas."""
        h, w = max((s[-2], s[-1]) for s in self.input_shapes)
        return h, w

    @property
    def parallel_runs(self) -> int:
        """How many submitted frames the engine computes at the same time
        (1; a Rockchip NPU with several cores runs one per core). A
        pipeline keeps one more than this in flight by default."""
        return 1

    def engine_info(self) -> RunningEngineInfo:
        """What this engine runs as (:class:`RunningEngineInfo`). The
        default: the slug and the ``precision`` attribute an engine sets
        when it was asked for one."""
        precision = self.__dict__.get("precision")
        return RunningEngineInfo(slug=self.slug,
                                 precision=precision if isinstance(precision, str) else None,
                                 max_concurrent_runs=self.parallel_runs)

    @abstractmethod
    def submit(self, *blobs: np.ndarray) -> InferenceFuture:
        """Submit one inference. The number/shape of blobs must match
        :attr:`input_shapes` in declared order."""

    def abort(self) -> None:
        """Abort the in-flight inference NOW (milliseconds, not minutes).
        Terminal for the engine instance — only the stop/cancel path
        calls it, right before :meth:`shutdown`. The aborted future
        fails with :class:`AbortedInference`. Default no-op (classical
        backends run synchronously and have nothing in flight)."""

    @abstractmethod
    def shutdown(self, abandon: bool = False) -> None:
        """Release resources. ``abandon=True`` (the stop path, after
        :meth:`abort`) must NOT block on in-flight work — the process
        is about to exit and any straggler native thread dies with it."""

    def warmup(self) -> None:
        """Pre-compile + first inference. Submits one all-zeros tensor
        per declared input. GPU/NPU first-compile can take 30–60 s;
        OpenVINO caches the result on disk so subsequent loads are
        sub-second. Override only if a backend has a cheaper warmup."""
        zeros = tuple(np.zeros(s, dtype=np.float32) for s in self.input_shapes)
        fut = self.submit(*zeros)
        # In slices: once the engine is aborted (a stop during warmup) its
        # futures are finished by abort(); one a backend still leaves
        # pending is given up on rather than waited for for ever.
        while not fut.wait(0.1):
            if getattr(self, "_aborted", False) and not fut.wait(1.0):
                raise DepzError(ErrorCode.ABORTED, "engine aborted during warmup")
        fut.result()

    # ── futures in flight (engine side) ──────────────────────────────

    def _track(self, future: "EventFuture") -> "EventFuture":
        """Remember a future until it is finished (:meth:`_untrack`), so
        :meth:`_abort_outstanding` can finish it when the backend will
        not (a cancelled request, a cancelled pool task)."""
        futures = self.__dict__.setdefault("_outstanding", set())
        futures.add(future)
        return future

    def _untrack(self, future: "EventFuture") -> None:
        self.__dict__.get("_outstanding", set()).discard(future)

    def _abort_outstanding(self) -> None:
        """Finish every remembered future with :class:`AbortedInference`
        (a no-op for one that completed meanwhile)."""
        futures = self.__dict__.get("_outstanding", set())
        for future in list(futures):
            future.set_error(DepzError(ErrorCode.ABORTED, "engine aborted"))
            futures.discard(future)


# ── Common simple Future built around a threading.Event ──

_FINISH_LOCK = threading.Lock()

class EventFuture(InferenceFuture):
    """Generic Future for engines that fire a callback on completion
    (OpenVINO AsyncInferQueue, ThreadPoolExecutor.submit's wrapper).

    Two-sided contract:
    - **Consumer side** (pipeline) sees only the
      :class:`InferenceFuture` interface (`done` / `wait` / `result`).
    - **Engine side** (subclass / engine implementer) calls exactly one
      of :meth:`set_result` / :meth:`set_error` when inference
      completes. The first call wins; a later one is a no-op (an
      engine that aborts finishes its futures itself, and a backend
      callback may still come after that).
    """

    def __init__(self) -> None:
        self._event = threading.Event()
        self._result: Optional[np.ndarray] = None
        self._error: Optional[BaseException] = None

    def done(self) -> bool:
        return self._event.is_set()

    def wait(self, timeout: Optional[float] = None) -> bool:
        return self._event.wait(timeout=timeout)

    def result(self) -> np.ndarray:
        if not self._event.is_set():
            raise DepzError(ErrorCode.INVALID_STATE, "future not yet complete")
        if self._error is not None:
            raise self._error
        assert self._result is not None
        return self._result

    # ── Engine-side completion API ──────────────────────────────

    def set_result(self, result: np.ndarray) -> None:
        """Mark the future complete with a result. Engine-side."""
        with _FINISH_LOCK:
            if self._event.is_set():
                return
            self._result = result
            self._event.set()

    def set_error(self, exc: BaseException) -> None:
        """Mark the future failed. Engine-side."""
        with _FINISH_LOCK:
            if self._event.is_set():
                return
            self._error = exc
            self._event.set()


# ── Engines that run each inference on a private thread pool ──

# How long a program that is ending waits for the release of an abandoned engine's runtime
# (seconds, all engines together). The release runs on a daemon thread, so that a runtime that
# never comes back from it (a driver, a GPU plugin) cannot keep a program from ending; but a
# program that ends while the thread is inside the runtime's destructors races the process's own
# exit with them - with OpenVINO 2026.2.1 nine of ten such exits ended in SIGSEGV or in
# "terminate called without an active exception". A release takes well under a second.
EXIT_RELEASE_WAIT_S = 10.0

_RELEASES: "dict[threading.Thread, str]" = {}      # the releases on their way -> the engine's name
_RELEASES_LOCK = threading.Lock()
_ENDING = [False]                                   # the program has begun to end


def _wait_for_releases(releases: "dict[threading.Thread, str]", deadline: float) -> None:
    import logging
    for thread, engine in releases.items():
        thread.join(max(0.0, deadline - time.monotonic()))
        if thread.is_alive():
            logging.getLogger(f"depz_camera_sdk_inference.engines.{engine}").warning(
                "the %s engine's release has not ended %.0f s after the program began to end: "
                "ending without it", engine, EXIT_RELEASE_WAIT_S)


def _finish_the_releases() -> None:
    """The program is ending: wait (bounded) for every release on its way. A release that
    starts later - the SDK stops a pipeline nobody stopped at this point too, in either order
    - is waited for where it starts."""
    with _RELEASES_LOCK:
        _ENDING[0] = True
        releases = dict(_RELEASES)
    _wait_for_releases(releases, time.monotonic() + EXIT_RELEASE_WAIT_S)


_runtime.before_exit(_finish_the_releases)


class PooledEngine(InferenceEngine):
    """An engine whose runs go to its own thread pool (ONNX Runtime,
    TensorRT, RKNN): :meth:`submit` returns an :class:`EventFuture` that a
    pool thread completes with :meth:`_infer`'s result.

    The shared rules: a run that fails after :meth:`abort` is a clean
    cancellation (:class:`AbortedInference`), never an engine fault;
    :meth:`shutdown` never blocks on in-flight work when abandoning. A
    subclass calls :meth:`_start_pool` from its constructor and provides
    :meth:`_infer`; :meth:`_interrupt` and :meth:`_release` are optional.
    """

    # Name in log messages ("onnx", "tensorrt", "rknn").
    _ENGINE_NAME: ClassVar[str] = "engine"
    # Refuse a queued run once aborted (engines that cannot interrupt a
    # run). An engine that can interrupt (ONNX Runtime) lets the run start
    # and fail on its terminate flag instead.
    _REFUSE_AFTER_ABORT: ClassVar[bool] = True

    def _start_pool(self, workers: int, thread_name_prefix: str) -> None:
        """The pool of ``workers`` threads the runs go to: the engine's
        ``max_concurrent_runs`` (:attr:`parallel_runs`)."""
        import concurrent.futures as cf
        self._workers = max(1, int(workers))
        self._pool = cf.ThreadPoolExecutor(max_workers=self._workers,
                                           thread_name_prefix=thread_name_prefix)
        self._aborted = False

    @property
    def parallel_runs(self) -> int:
        """How many runs this engine has in flight at once: its pool
        (``max_concurrent_runs``)."""
        return getattr(self, "_workers", 1)

    def _infer(self, blobs: tuple[np.ndarray, ...]) -> np.ndarray:
        """Run one inference on a pool thread; return the model's output."""
        raise DepzError(ErrorCode.NOT_IMPLEMENTED, f"{type(self).__name__} does not implement _infer()")

    def _input_names(self) -> "Optional[list[str]]":
        """The model's input names for error messages, if known."""
        return None

    def _interrupt(self) -> None:
        """Stop an in-flight run now, if the runtime can."""

    def _release(self, abandon: bool) -> None:
        """Free the runtime's resources after the pool has stopped. With
        ``abandon`` a run may still be in flight on a pool thread (see
        :meth:`_release_when_idle`)."""

    def _release_when_idle(self, release: "Callable[[], None]") -> None:
        """Call ``release`` once the run still in flight (if any) has ended,
        from a background thread: an abandoning shutdown must not block on
        it, nor free the runtime under it, nor keep its memory for the
        rest of the process (an SDK user may build and stop pipelines in
        one process).

        A program that ends meanwhile waits for it, up to
        :data:`EXIT_RELEASE_WAIT_S` (:func:`_finish_the_releases`)."""
        import logging

        def _wait_then_release() -> None:
            try:
                self._pool.shutdown(wait=True)
                release()
            except Exception:
                logging.getLogger(f"depz_camera_sdk_inference.engines.{self._ENGINE_NAME}").debug(
                    "%s engine release raised", self._ENGINE_NAME, exc_info=True)
            finally:
                with _RELEASES_LOCK:
                    _RELEASES.pop(threading.current_thread(), None)

        thread = threading.Thread(target=_wait_then_release, daemon=True,
                                  name=f"{self._ENGINE_NAME}-engine-release")
        with _RELEASES_LOCK:
            _RELEASES[thread] = self._ENGINE_NAME
            ending = _ENDING[0]
        thread.start()
        if ending:      # stopped by the program's end itself: nobody waits for it later
            _wait_for_releases({thread: self._ENGINE_NAME}, time.monotonic() + EXIT_RELEASE_WAIT_S)

    def _run_one(self, future: EventFuture,
                 blobs: tuple[np.ndarray, ...]) -> None:
        try:
            if self._aborted and self._REFUSE_AFTER_ABORT:
                raise DepzError(ErrorCode.ABORTED, "engine aborted")
            future.set_result(self._infer(blobs))
        except BaseException as e:
            if self._aborted and not (isinstance(e, DepzError) and e.code is ErrorCode.ABORTED):
                future.set_error(DepzError(ErrorCode.ABORTED, str(e)))
            elif isinstance(e, Exception):
                try:
                    err = self._run_error(e)
                except Exception as inner:      # the future finishes whatever goes wrong here
                    err = DepzError(ErrorCode.INTERNAL, f"{self._ENGINE_NAME}: a run failed ({e}) and "
                                    f"its error could not be built: {inner}",
                                    {"engine": self.slug or self._ENGINE_NAME})
                    err.__cause__ = e
                future.set_error(err)
            else:
                future.set_error(e)
        finally:
            self._untrack(future)

    def _run_error(self, e: Exception) -> DepzError:
        """A run's exception as the caller's error. One whose words say that the device under
        the engine failed (engines.json placement.device_lost; the runtime's words may sit in a
        DepzError's ``runtime_message`` or its ``__cause__``) is ``engine_device_lost``, and an
        engine's own ``engine_stalled`` (a run it gave up waiting for) stays too: the engine is
        lost, every later run fails the same, nothing is re-created here (the program makes a
        new engine when it chooses to). Too little memory on the device is
        ``engine_out_of_memory``, and the engine is not lost by it."""
        from . import placement
        lost = self._lost_error()
        if lost is not None:
            return lost
        engine = self.slug or self._ENGINE_NAME
        if isinstance(e, DepzError) and e.code in (ErrorCode.ENGINE_STALLED, ErrorCode.ENGINE_DEVICE_LOST):
            self._lost = e
            return DepzError(e.code, e.message, dict(e.details))
        said = next((t for t in placement.error_texts(e) if placement.device_lost(engine, t)), None)
        if said is not None:
            err = placement.device_lost_error(engine, said, getattr(self, "model_path", None))
            err.__cause__ = e
            self._lost = err
            import logging
            logging.getLogger(f"depz_camera_sdk_inference.engines.{self._ENGINE_NAME}").error(
                "%s: the device failed during a run; the engine is lost: %s", engine, err.details["cause"])
            return DepzError(err.code, err.message, dict(err.details))
        return (placement.as_out_of_memory(engine, e, getattr(self, "model_path", None))
                or _engine_error(e, self._ENGINE_NAME))

    def _lost_error(self) -> "Optional[DepzError]":
        """The error every run of a lost engine fails with (a fresh copy), or None."""
        lost = getattr(self, "_lost", None)
        return None if lost is None else DepzError(lost.code, lost.message, dict(lost.details))

    def submit(self, *blobs: np.ndarray) -> InferenceFuture:
        lost = self._lost_error()
        if lost is not None:
            # A lost engine runs nothing more: the same error at once.
            future = EventFuture()
            future.set_error(lost)
            return future
        expected = len(self.input_shapes)
        if len(blobs) != expected:
            names = self._input_names()
            model = f" (model has inputs {names})" if names is not None else ""
            raise DepzError(ErrorCode.INVALID_ARGUMENT, f"submit expected {expected} blobs{model}; got {len(blobs)}")
        future = self._track(EventFuture())
        self._pool.submit(self._run_one, future, blobs)
        return future

    def abort(self) -> None:
        self._aborted = True
        self._interrupt()

    def shutdown(self, abandon: bool = False) -> None:
        # abandon=True (the stop path, after abort()): never block on
        # in-flight work — the process is about to exit and a straggler
        # native thread dies with it.
        try:
            self._pool.shutdown(wait=not abandon, cancel_futures=abandon)
        except Exception:
            import logging
            logging.getLogger(f"depz_camera_sdk_inference.engines.{self._ENGINE_NAME}").warning(
                "%s engine pool shutdown raised", self._ENGINE_NAME, exc_info=True)
        if abandon:
            # Pool tasks cancelled above never run: finish their futures.
            self._abort_outstanding()
        self._release(abandon)
