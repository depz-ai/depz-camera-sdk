"""HTTP download + cross-process locking primitives for the model cache.

Kept apart from :mod:`.base` so the catalog types there stay about
*what* a variant needs, and this module about *how* bytes get onto disk
safely: streamed with a socket timeout, counted against what the server
promised, and serialized across processes that want the same file.
"""

import contextlib
import errno
import hashlib
import os
import socket
import sys
import time
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path
from typing import Callable, Iterator, Optional
from depz_camera_sdk.errors import DepzError, ErrorCode

# Some catalog hosts (depz.ai behind a WAF) reject the default
# ``Python-urllib/x.y`` agent with 403 — send an explicit one.
HTTP_USER_AGENT = "depz-camera-sdk"

# Socket timeout: the longest a connect or a single read may stall. Not
# a cap on the whole transfer — a large model on a slow link is fine as
# long as bytes keep arriving.
DEFAULT_TIMEOUT_S = 30.0

_CHUNK_BYTES = 1 << 20


# The message of a download that reached no server (the native SDK's net::kNoConnection):
# "no connection to depz.ai (proxy 127.0.0.1:9)". A request that fetches a model says so
# (factory: the model's name, what to do).
NO_CONNECTION = "no connection to "

# Why a connection was not made: the name did not resolve (socket.gaierror), the host or
# the proxy refused or did not answer, the network is down. An HTTP answer, a TLS failure, a
# transfer cut after it began are not (the native SDK: libcurl 5, 6, 7 and 28 before an
# answer; WinHTTP 12007, 12029).
_UNREACHABLE_ERRNOS = {getattr(errno, n) for n in ("ENETUNREACH", "EHOSTUNREACH", "ENETDOWN", "EHOSTDOWN")
                       if hasattr(errno, n)}


def no_connection(exc: BaseException) -> bool:
    """Whether ``exc`` (what ``urlopen`` raised) says no connection was made."""
    if isinstance(exc, urllib.error.HTTPError) or not isinstance(exc, urllib.error.URLError):
        return False
    reason = exc.reason
    # the OS's own errors exactly: a subclass means something else (the tests' site guard
    # refuses a connection with its own reason, which stays the message)
    return (type(reason) in (socket.gaierror, ConnectionRefusedError, ConnectionAbortedError, TimeoutError)
            or (type(reason) is OSError and reason.errno in _UNREACHABLE_ERRNOS))


def no_connection_message(url: str) -> str:
    """``"no connection to <host>"``, with `` (proxy <host:port>)`` when the environment
    names a proxy for ``url`` (urllib's: ``getproxies``, ``proxy_bypass``); a proxy's user
    and password are left out."""
    parts = urllib.parse.urlsplit(url)
    host = (parts.hostname or "").lower()
    text = NO_CONNECTION + host
    proxy = urllib.request.getproxies().get(parts.scheme)
    if proxy and not urllib.request.proxy_bypass(host):
        where = urllib.parse.urlsplit(proxy if "://" in proxy else "//" + proxy).netloc.rpartition("@")[2]
        if where:
            text += f" (proxy {where})"
    return text


def download_error(message: str, *, status: Optional[int] = None) -> DepzError:
    """A download failed (code ``download_failed``). ``details["status"]`` is the HTTP status
    code when the server answered with an error, else ``None`` (network failure, timeout,
    truncated body)."""
    return DepzError(ErrorCode.DOWNLOAD_FAILED, message, {"status": status})


@contextlib.contextmanager
def disk_errors(message: str, path: Path) -> Iterator[None]:
    """A failure of the disk in the block (no permission, a full disk, a read-only one) is
    ``io_error``: ``message``, the details ``path`` and ``error``."""
    try:
        yield
    except OSError as e:
        raise DepzError(ErrorCode.IO_ERROR, f"{message}: {e}", {"path": str(path), "error": str(e)}) from e


NOT_WRITTEN = "a file of the model cache cannot be written"


class _ReadFailed(Exception):
    """The connection failed while the body was read; its cause is the error."""


def http_download(url: str, dest: Path, *,
                  progress_cb: "Optional[Callable[[int, int], None]]" = None,
                  expected_size: Optional[int] = None,
                  timeout: float = DEFAULT_TIMEOUT_S) -> tuple[int, str]:
    """Stream ``url`` into ``dest`` and return ``(bytes_written, sha256)``.

    ``progress_cb(done, total)`` is called after every chunk; ``total``
    is the server's Content-Length, falling back to ``expected_size``,
    else 0 (unknown). Raises :class:`DownloadError` on an HTTP error
    status, a network failure, or a body shorter/longer than the
    Content-Length the server announced; ``io_error`` when ``dest`` cannot
    be written (a full disk)."""
    req = urllib.request.Request(url, headers={"User-Agent": HTTP_USER_AGENT})
    digest = hashlib.sha256()
    done = 0
    announced = 0
    callback_error: Optional[BaseException] = None
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp, \
                disk_errors(NOT_WRITTEN, dest), open(dest, "wb") as out:
            try:
                announced = int(resp.headers.get("Content-Length") or 0)
            except (TypeError, ValueError):
                announced = 0
            total = announced or int(expected_size or 0)
            while True:
                try:
                    chunk = resp.read(_CHUNK_BYTES)
                except OSError as e:        # the network's, not the disk's
                    raise _ReadFailed from e
                if not chunk:
                    break
                out.write(chunk)
                digest.update(chunk)
                done += len(chunk)
                if progress_cb is not None:
                    try:
                        progress_cb(done, total)
                    except BaseException as e:  # noqa: BLE001
                        # The caller's own exception (e.g. a cancel) —
                        # must reach it unchanged, not as a DownloadError.
                        callback_error = e
                        break
    except DepzError:                       # the disk's
        raise
    except urllib.error.HTTPError as e:
        raise download_error(
            f"HTTP {e.code} {e.reason} for {url}", status=e.code) from e
    except Exception as e:
        # DNS / refused / TLS (URLError), socket timeout or reset
        # (OSError), body cut short mid-chunk (http.client.IncompleteRead).
        if isinstance(e, _ReadFailed):
            e = e.__cause__
        if no_connection(e):
            raise download_error(no_connection_message(url)) from e
        raise download_error(f"{type(e).__name__}: {e} for {url}") from e
    if callback_error is not None:
        raise callback_error
    if announced and done != announced:
        raise download_error(
            f"incomplete download: got {done} of {announced} bytes "
            f"from {url}")
    return done, digest.hexdigest()


_NO_LOCK = "a file of the model cache cannot be locked"


class FileLock:
    """Advisory cross-process mutex backed by an OS lock on ``path``.

    The operating system releases the lock when the holder exits — even
    on a crash or ``kill -9`` — so there are no stale locks to detect.
    The lock file itself is left in place on purpose: deleting it while
    another process waits on it would let two holders in.

    Use as a context manager. ``timeout=None`` waits indefinitely;
    otherwise ``DepzError`` ``timeout`` is raised after ``timeout`` seconds.
    A file that cannot be made or locked (a network folder without locks):
    ``io_error``.
    """

    def __init__(self, path: Path, *, timeout: Optional[float] = None,
                 poll_interval: float = 0.1) -> None:
        self._path = Path(path)
        self._timeout = timeout
        self._poll = poll_interval
        self._fh = None

    def __enter__(self) -> "FileLock":
        with disk_errors(_NO_LOCK, self._path):
            self._path.parent.mkdir(parents=True, exist_ok=True)
            fh = open(self._path, "a+b")
        deadline = (None if self._timeout is None
                    else time.monotonic() + self._timeout)
        try:
            while not self._try(fh):
                if deadline is not None and time.monotonic() >= deadline:
                    raise DepzError(ErrorCode.TIMEOUT,
                        f"could not lock {self._path} within "
                        f"{self._timeout:.1f}s — another process holds it")
                time.sleep(self._poll)
        except BaseException:
            fh.close()
            raise
        self._fh = fh
        return self

    def _try(self, fh) -> bool:
        with disk_errors(_NO_LOCK, self._path):
            return try_lock(fh)

    def __exit__(self, exc_type, exc_val, exc_tb) -> None:
        fh, self._fh = self._fh, None
        if fh is None:
            return
        try:
            _unlock(fh)
        finally:
            fh.close()


if sys.platform == "win32":
    import msvcrt

    def try_lock(fh) -> bool:
        """Lock ``fh`` unless another process holds it (False). OSError: it cannot be locked."""
        # Byte-range lock on the first byte (locking past EOF is legal on
        # Windows, so the file may stay empty).
        fh.seek(0)
        try:
            msvcrt.locking(fh.fileno(), msvcrt.LK_NBLCK, 1)
        except PermissionError:             # EACCES: locked by another process
            return False
        return True

    def _unlock(fh) -> None:
        fh.seek(0)
        try:
            msvcrt.locking(fh.fileno(), msvcrt.LK_UNLCK, 1)
        except OSError:
            pass
else:
    import fcntl

    def try_lock(fh) -> bool:
        """Lock ``fh`` unless another process holds it (False). OSError: it cannot be locked."""
        try:
            fcntl.flock(fh.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            return False
        return True

    def _unlock(fh) -> None:
        try:
            fcntl.flock(fh.fileno(), fcntl.LOCK_UN)
        except OSError:
            pass


def unique_temp_path(target: Path) -> Path:
    """A fresh, already-created temp file next to ``target`` (same
    filesystem, so the final ``replace`` is atomic). Named
    ``<target>.<random>.part``, with the permissions of any new file (it
    becomes the model: a cache folder two users share is read by both)."""
    import secrets
    with disk_errors(NOT_WRITTEN, target):
        while True:
            path = target.with_name(f"{target.name}.{secrets.token_hex(6)}.part")
            try:
                os.close(os.open(path, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o666))
                return path
            except FileExistsError:
                continue


def remove_stale_parts(target: Path) -> None:
    """Delete ``<target>.*.part`` leftovers. Only call while holding the
    target's :class:`FileLock` — then no live download owns them."""
    stale = list(target.parent.glob(target.name + ".*.part"))
    stale.append(target.with_name(target.name + ".part"))
    for p in stale:
        try:
            p.unlink()
        except OSError:
            pass
