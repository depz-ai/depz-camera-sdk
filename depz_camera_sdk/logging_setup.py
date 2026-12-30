# SPDX-License-Identifier: Apache-2.0
"""SDK-wide logging bootstrap — console + per-session rotating log files.

Plain-.py module (NOT in ``_compile_manifest.COMPILE``). Nothing here runs
at import time — the SDK stays a well-behaved library. Entry points opt in:

- a program calls :func:`configure_logging` once, naming its process
  (``component``; the viewer: ``"server"``),
- a child process it starts calls it first thing, joining the parent's
  session (:func:`get_child_log_config`),
- SDK-standalone users call :func:`enable_default_logging`.

Log directory resolution (:func:`resolve_log_dir`), first match wins:

  1. explicit argument (``--log-dir`` CLI flag)
  2. ``$DEPZ_LOG_DIR`` environment variable
  3. ``<cwd>/logs`` when ``<cwd>/.git`` exists — running from a repo
     checkout; the repo's ``.gitignore`` already ignores ``logs``
  4. per-OS user log dir (installed wheels / one-click installers, where
     cwd is the app install dir and — on Linux .desktop launches — no
     console is visible at all):

       Windows  %LOCALAPPDATA%\\depz\\Logs
       macOS    ~/Library/Logs/depz
       Linux    $XDG_STATE_HOME/depz/logs  (or ~/.local/state/depz/logs)

Session layout — one directory per app run, one file per process (a shared
FileHandler across processes is unsafe on Windows):

    <log_root>/<session>/
        <component>.log          the process that started the session
        <component>-<pid>.log    each process that joined it (pid-suffixed:
                                 several may run at once)
        <file>                   a logger given a file of its own
                                 (:func:`attach_logger_file`)
        sdk.log                  standalone-SDK runs

(What a program names its files is the program's: the viewer, for
example, writes ``server.log``, ``pipeline-host-<pid>.log`` and ``ui.log``.)

Console keeps the pre-existing format; files add process/thread names and
always capture DEBUG regardless of the console level. Old sessions are
pruned (newest :data:`KEEP_SESSIONS` kept). ``sys.excepthook`` /
``threading.excepthook`` are installed so no uncaught exception can die
invisibly, and ``logging.captureWarnings`` routes warnings into the logs.
"""

import logging
import logging.handlers
import os
import re
import sys
import threading
import time
from pathlib import Path
from typing import Optional, Union

from ._settings import platform_environ

__all__ = ["configure_logging", "enable_default_logging", "get_child_log_config",
           "active_session_dir", "attach_logger_file", "resolve_log_dir",
           "THROTTLE", "ThrottledLogger", "log_once", "log_step"]


CONSOLE_FORMAT = "%(asctime)s %(levelname)s %(name)s: %(message)s"
FILE_FORMAT = ("%(asctime)s %(levelname)s [%(processName)s %(threadName)s] "
               "%(name)s: %(message)s")

#: Newest N session directories kept by the best-effort prune.
KEEP_SESSIONS = 15

_FILE_MAX_BYTES = 20_000_000  # per-file cap; runaway loops can't fill disk
_FILE_BACKUPS = 2

# Active configuration — set once by configure_logging (first call wins),
# read by get_child_log_config so the pipeline-host child can join the
# parent's session directory.
_ACTIVE: Optional[dict] = None
_LOCK = threading.Lock()

_LOGGER = logging.getLogger("depz_camera_sdk.logging_setup")


def _user_log_dir() -> Path:
    """Per-platform user log directory, mirroring the cache-dir convention
    the viewer already uses (``%LOCALAPPDATA%\\depz\\Cache`` etc.)."""
    if sys.platform == "darwin":
        return Path.home() / "Library" / "Logs" / "depz"
    if os.name == "nt":
        local_app_data = Path(platform_environ().get("LOCALAPPDATA")
                              or Path.home() / "AppData" / "Local")
        return local_app_data / "depz" / "Logs"
    state_home = platform_environ().get("XDG_STATE_HOME")
    base = Path(state_home) if state_home else Path.home() / ".local" / "state"
    return base / "depz" / "logs"


def resolve_log_dir(explicit: Union[str, Path, None] = None) -> Path:
    """Resolve the log ROOT (sessions are subdirectories of this). See
    module docstring for the precedence chain."""
    if explicit:
        return Path(explicit).expanduser()
    env = platform_environ().get("DEPZ_LOG_DIR", "").strip()
    if env:
        return Path(env).expanduser()
    cwd = Path.cwd()
    if (cwd / ".git").exists():
        return cwd / "logs"
    return _user_log_dir()


def configure_logging(*, component: str,
                      level: Union[str, int] = "INFO",
                      log_dir: Union[str, Path, None] = None,
                      session: Optional[str] = None,
                      console: bool = True) -> Path:
    """Configure root logging for this process. Idempotent — the first
    call wins; later calls return the active session dir unchanged.

    ``component`` names this process's log file (pid-suffixed when it
    joins another process's ``session``; ``"sdk"`` for a standalone run). ``level`` sets the
    CONSOLE threshold; the file handler always records DEBUG. ``session``
    lets a child process join its parent's session directory (see
    :func:`get_child_log_config`).

    Returns the session directory in use. If the log directory cannot be
    created (read-only install, exotic sandbox), logging degrades to
    console-only rather than failing startup — that failure itself is
    logged.
    """
    global _ACTIVE
    with _LOCK:
        if _ACTIVE is not None:
            return Path(_ACTIVE["session_dir"])

        if isinstance(level, str):
            level = getattr(logging, level.upper(), logging.INFO)

        root = logging.getLogger()
        # File handler records everything; console filters at `level`.
        root.setLevel(logging.DEBUG)

        if console:
            ch = logging.StreamHandler(sys.stderr)
            ch.setLevel(level)
            ch.setFormatter(logging.Formatter(CONSOLE_FORMAT))
            root.addHandler(ch)

        log_root = resolve_log_dir(log_dir)
        own_session = session is None
        session = session or (time.strftime("%Y%m%d-%H%M%S")
                              + f"-{os.getpid()}")
        session_dir = log_root / session

        filename = component
        if not own_session:
            # A process that joins another's session (a child): several
            # can run within one session — pid-suffix so they never share
            # a file (unsafe on Windows).
            filename = f"{component}-{os.getpid()}"

        try:
            session_dir.mkdir(parents=True, exist_ok=True)
            fh = logging.handlers.RotatingFileHandler(
                session_dir / f"{filename}.log",
                maxBytes=_FILE_MAX_BYTES, backupCount=_FILE_BACKUPS,
                encoding="utf-8", delay=True)
            fh.setLevel(logging.DEBUG)
            fh.setFormatter(logging.Formatter(FILE_FORMAT))
            root.addHandler(fh)
        except OSError:
            _LOGGER.exception(
                "cannot create log dir %s — continuing console-only",
                session_dir)

        logging.captureWarnings(True)
        _install_excepthooks()

        # The file handler records DEBUG for depz code — but a few
        # third-party libraries are pathologically chatty at DEBUG
        # (comtypes traces every COM AddRef/Release, hundreds of lines
        # per device scan). Cap them at INFO so the session logs stay
        # readable; real problems from these libs surface at WARNING+.
        for noisy in ("comtypes", "urllib3", "PIL", "matplotlib",
                      "asyncio", "charset_normalizer"):
            logging.getLogger(noisy).setLevel(logging.INFO)

        _ACTIVE = {
            "component": component,
            "level": logging.getLevelName(level),
            "log_root": str(log_root),
            "session": session,
            "session_dir": str(session_dir),
        }

        # Only the session OWNER prunes (children joining a session must
        # never race the parent's prune against their own mkdir).
        if own_session:
            _prune_sessions(log_root, keep=KEEP_SESSIONS,
                            current=session_dir)

    _LOGGER.info("logging to %s (component=%s, console=%s)",
                 session_dir, component, logging.getLevelName(level))
    return session_dir


def get_child_log_config() -> Optional[dict]:
    """Active config for handing to a child process:
    ``{"log_dir", "session", "level"}`` — or ``None`` when
    :func:`configure_logging` was never called. The child passes these to
    its own :func:`configure_logging` so its file lands in the same
    session directory."""
    if _ACTIVE is None:
        return None
    return {
        "log_dir": _ACTIVE["log_root"],
        "session": _ACTIVE["session"],
        "level": _ACTIVE["level"],
    }


def active_session_dir() -> Optional[Path]:
    """Session directory of the active configuration, or ``None``."""
    if _ACTIVE is None:
        return None
    return Path(_ACTIVE["session_dir"])


def attach_logger_file(logger_name: str, filename: str) -> Optional[Path]:
    """Give one named logger its own rotating file inside the active
    session directory (e.g. a program's forwarded browser errors in a file
    of their own). Propagation stays on, so
    records still reach the console and the component log. Returns the
    file path, or ``None`` when logging is unconfigured / console-only."""
    if _ACTIVE is None:
        return None
    session_dir = Path(_ACTIVE["session_dir"])
    path = session_dir / filename
    try:
        session_dir.mkdir(parents=True, exist_ok=True)
        fh = logging.handlers.RotatingFileHandler(
            path, maxBytes=_FILE_MAX_BYTES, backupCount=_FILE_BACKUPS,
            encoding="utf-8", delay=True)
        fh.setLevel(logging.DEBUG)
        fh.setFormatter(logging.Formatter(FILE_FORMAT))
        logging.getLogger(logger_name).addHandler(fh)
        return path
    except OSError:
        _LOGGER.exception("cannot attach %s to logger %s",
                          filename, logger_name)
        return None


def enable_default_logging(level: Union[str, int] = "INFO") -> Path:
    """Opt-in convenience for SDK-standalone users::

        import depz_camera_sdk
        depz_camera_sdk.enable_default_logging()

    Console + ``<log_root>/<session>/sdk.log``. Returns the session dir.
    Nothing is configured at import time — this call is the opt-in."""
    return configure_logging(component="sdk", level=level)


def reset_logging_for_tests() -> None:
    """Drop the active configuration and detach handlers installed by
    :func:`configure_logging`. Test helper — production code never needs
    to unconfigure."""
    global _ACTIVE
    with _LOCK:
        _ACTIVE = None
        root = logging.getLogger()
        for h in list(root.handlers):
            root.removeHandler(h)
            try:
                h.close()
            except Exception:
                pass


# ── internals ────────────────────────────────────────────────────────


# Session directories are named by configure_logging as
# ``<YYYYMMDD>-<HHMMSS>-<pid>``. The prune recognises its own by this
# shape — the log root may be a directory the user also keeps other
# things in.
_SESSION_NAME_RE = re.compile(r"^\d{8}-\d{6}-\d+$")


def _runs(pid: int) -> bool:
    """Whether a process of this number runs. Windows: False - a log file that is open there cannot
    be deleted anyway."""
    if os.name == "nt" or pid <= 0:
        return False
    try:
        os.kill(pid, 0)
    except PermissionError:                 # another user's
        return True
    except (OSError, OverflowError):
        return False
    return True


def _prune_sessions(log_root: Path, *, keep: int, current: Path) -> None:
    """Best-effort: keep the newest ``keep`` session dirs (by name — the
    timestamp prefix sorts chronologically), never touching ``current``.

    Only directories whose name matches the session pattern are
    considered, and only log files (``*.log``, rotated ``*.log.N``) are
    deleted from them; a session dir holding anything else is left in
    place with that content, and so is one whose program still runs (a
    viewer open for days). Failures are logged at DEBUG and ignored —
    pruning must never take down startup."""
    try:
        sessions = sorted(
            (d for d in log_root.iterdir()
             if _SESSION_NAME_RE.match(d.name) and d.is_dir()
             and not d.is_symlink()),
            key=lambda d: d.name, reverse=True)
    except OSError:
        return
    for stale in sessions[keep:]:
        if stale == current or _runs(int(stale.name.rsplit("-", 1)[1])):
            continue
        try:
            for f in stale.iterdir():
                if f.is_file() and ".log" in f.suffixes:
                    f.unlink()
            stale.rmdir()       # fails (and is kept) if anything remains
        except OSError:
            _LOGGER.debug("could not prune old log session %s",
                          stale, exc_info=True)


def _install_excepthooks() -> None:
    """Route uncaught exceptions (main thread + worker threads) through
    logging so they reach the log files, not just a possibly-invisible
    stderr. KeyboardInterrupt keeps the default quiet exit."""

    def _sys_hook(exc_type, exc, tb):
        if issubclass(exc_type, KeyboardInterrupt):
            sys.__excepthook__(exc_type, exc, tb)
            return
        logging.getLogger("depz_camera_sdk.uncaught").critical(
            "uncaught exception", exc_info=(exc_type, exc, tb))

    def _thread_hook(args):
        if issubclass(args.exc_type, SystemExit):
            return
        logging.getLogger("depz_camera_sdk.uncaught").critical(
            "uncaught exception in thread %r",
            args.thread.name if args.thread else "?",
            exc_info=(args.exc_type, args.exc_value, args.exc_traceback))

    sys.excepthook = _sys_hook
    threading.excepthook = _thread_hook


# ── Structured-log helpers ──────────────────────────────────────────────
#
# Used by the SDK and by programs on it (the viewer logs the same way); one
# policy — no silent failures, no log floods:
#
# - ThrottledLogger: per-frame / hot-loop failure paths. The first occurrence
#   of a key logs at once WITH its traceback; repeats within the window are
#   counted; the window's end emits one summary (with the latest traceback)
#   with the count. A camera failing every frame at 30 fps gives ~1 line per
#   10 s, not 300.
# - log_once: one-shot degradation notices ("controls unavailable: camera
#   sliders disabled"); the first time per key, never again in the process.
# - log_step: success milestones in one greppable convention
#   (grep "STEP ok:" logs/<session>/*.log shows the whole startup ladder:
#   hardware-scan -> runtimes -> cameras-resolved -> camera-open -> ...).

class ThrottledLogger:
    """Per-key rate-limited exception logging for hot paths.

    Thread-safe; monotonic-clock based. Call :meth:`log_exception` from
    inside an ``except`` block — the active exception's traceback is
    attached to the first occurrence and to each window summary.
    """

    def __init__(self, interval_s: float = 10.0) -> None:
        self._interval = float(interval_s)
        self._lock = threading.Lock()
        # key -> [window_start_monotonic, suppressed_count]
        self._state: dict = {}

    def log_exception(self, logger: logging.Logger, key: str,
                      msg: str, *args, level: int = logging.ERROR) -> None:
        """Log ``msg % args`` at ``level`` with the current traceback —
        subject to per-``key`` throttling (see class docstring)."""
        now = time.monotonic()
        with self._lock:
            st = self._state.get(key)
            if st is None:
                self._state[key] = [now, 0]
                suffix = ""
            elif now - st[0] >= self._interval:
                elapsed = now - st[0]
                suppressed = st[1]
                self._state[key] = [now, 0]
                suffix = (f" (repeated {suppressed} more times in last "
                          f"{elapsed:.1f}s)") if suppressed else ""
            else:
                st[1] += 1
                return
        # exc_info only if we're actually inside an except block —
        # avoids the confusing "NoneType: None" trailer otherwise.
        exc_info = sys.exc_info()[0] is not None
        logger.log(level, msg + suffix, *args, exc_info=exc_info)


# Process-wide default throttle. Call sites share it with namespaced keys
# ("camera_source.grab", "ws.stats.recording_status", ...) so importing
# modules don't each need to manage an instance.
THROTTLE = ThrottledLogger()


_ONCE_LOCK = threading.Lock()
_ONCE_KEYS: set = set()


def log_once(logger: logging.Logger, key: str, msg: str, *args,
             level: int = logging.WARNING, exc_info: bool = False) -> None:
    """Log ``msg % args`` the first time ``key`` is seen in this process;
    subsequent calls are no-ops. For one-shot degradation notices where
    repeating adds noise but silence would hide real behavior change."""
    with _ONCE_LOCK:
        if key in _ONCE_KEYS:
            return
        _ONCE_KEYS.add(key)
    if exc_info and sys.exc_info()[0] is None:
        exc_info = False
    logger.log(level, msg, *args, exc_info=exc_info)


def reset_once_keys() -> None:
    """Forget all :func:`log_once` keys. Test helper."""
    with _ONCE_LOCK:
        _ONCE_KEYS.clear()


def log_step(logger: logging.Logger, area: str, detail: str = "",
             **fields) -> None:
    """Emit a success-milestone line: ``STEP ok: <area>: <detail> k=v ...``.

    One consistent, greppable convention for "this stage worked" across
    the SDK and viewer. ``fields`` are appended as ``key=value`` pairs.
    """
    parts = []
    if detail:
        parts.append(str(detail))
    parts.extend(f"{k}={v}" for k, v in fields.items())
    tail = " ".join(parts)
    if tail:
        logger.info("STEP ok: %s: %s", area, tail)
    else:
        logger.info("STEP ok: %s", area)
