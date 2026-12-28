"""Engine packs: the vendor runtimes an engine needs, installed once per machine into the shared
engines folder (``contracts/models/engines.json`` ``packs`` and ``components``; the native SDK's
fetcher, ``depz engines install``, installs the same pinned files into the same folder under the
same lock, so either finds what the other installed).

The folder (the native ``shared_engines_dir``)::

    <engines>/
      _runtimes/<name>-<version>-<sha256[:16]>/   a component: its files and .depz-component.json
                                                  (and .depz-verified.json: integrity, below)
      _refs/<ref id>.json                         an SDK install's components (prune keeps them)
      _downloads/<sha256>.part                    a download in progress (resumed)
      _tmp/                                       extraction, renamed into _runtimes/ when checked
      .lock                                       held by every change (flock / LockFileEx)

Integrity (``engines.json`` ``integrity_about``, F-arm-pi5-01): a component's file is used only
while its bytes are those its record's ``files`` says were unpacked (SHA-256); one cut short or
replaced is "runtime damaged" and the install makes it again. A file is hashed once per size and
modification time: ``.depz-verified.json`` in the component's folder keeps ``{rel: {size,
mtime_ns, sha256}}`` (the install writes it; a check that hashes a file adds it), so later
processes trust a file whose stamp is unchanged. ``verify_engine_packs`` hashes every file again.

What a pack serves in this process: the reference loads the RKNN2 runtime (``rknn``) from the
folder, so after :func:`install_engines` the ``rknn-npu`` engine serves without a restart (the
engines are probed again). ONNX Runtime, OpenVINO, TensorRT and MNN are the Python packages of
the pip extras (``pip install 'depz-camera-sdk[<pack>]'``): their packs here are for the native
SDK and the language bindings in the same folder; a new Python package needs a new process.
"""
from __future__ import annotations

__all__ = ["EngineInstallOptions", "install_engines", "install_engines_from", "list_engine_packs",
           "prune_engine_packs", "verify_engine_packs"]

import fnmatch
import re
import hashlib
import http.client
import json
import logging
import os
import platform as _platform
import shutil
import stat
import sys
import tarfile
import threading
import time
import urllib.error
import urllib.parse
import urllib.request
import zipfile
from dataclasses import dataclass, field
from pathlib import Path, PurePosixPath
from typing import Iterator, Mapping, Optional, Sequence

from depz_camera_sdk import progress as _progress
from depz_camera_sdk.errors import DepzError, ErrorCode

from .. import _engine_packs
from .._download import disk_errors, try_lock

_LOGGER = logging.getLogger("depz_camera_sdk_inference.engines.packs")

COMPONENT_RECORD = ".depz-component.json"
VERIFIED_RECORD = ".depz-verified.json"
# a writer's temporary of VERIFIED_RECORD older than this is a crash's leftover (removed)
_STALE_TMP_S = 3600
PACK_ABOUT = "depz-engines-pack.json"
PACK_FORMAT = "depz-engines-pack/2"
_CHUNK = 1 << 20
_TIMEOUT_S = 30.0
_USER_AGENT = "depz-camera-sdk"
# The waits before the 2nd..6th try of a download that broke on the way (porting.md, the engine
# packs; the native fetcher's kDownloadRetryDelaysMs): 6 tries in all.
_RETRY_DELAYS_S: "tuple[float, ...]" = (2.0, 4.0, 8.0, 16.0, 30.0)
_WAIT_SLICE_S = 0.25


def _retryable(url: str, e: DepzError) -> bool:
    """An http(s) try that broke on the way (no answer, a cut, a 5xx, 408 or 429) is tried again;
    another 4xx, a server that ignores the Range and a file:// mirror are not (the native
    ``download_retryable``)."""
    if not url.startswith(("http://", "https://")):
        return False
    if "error" not in e.details:                     # the server does not resume downloads
        return False
    status = e.details.get("http_status") or 0
    return status < 400 or status in (408, 429) or status >= 500


def _wait(seconds: float, have: int, size: int) -> None:
    """The wait before the next try, in slices: the progress function is asked between them, so
    a cancel is seen during the wait (``aborted``; the part stays)."""
    end = time.monotonic() + seconds
    while True:
        left = end - time.monotonic()
        if left <= 0:
            return
        time.sleep(min(_WAIT_SLICE_S, left))
        _progress.report("download", have, size)


@dataclass(frozen=True)
class EngineInstallOptions:
    """Where and how :func:`install_engines` installs (the C ABI's ``depz_engines_options_t``).

    ``engines_dir``: the engines folder; None: the shared one every DEPZ SDK searches
    (``$XDG_DATA_HOME/depz/engines`` or ``~/.local/share/depz/engines``;
    ``~/Library/Application Support/depz/engines``; ``%LOCALAPPDATA%\\depz\\engines``).
    ``index_mirror``: a base URL (``https://``, ``http://``, ``file://``) or a folder serving the
    pinned files by their names (still checked against the pinned sha256 and size); None:
    :attr:`InferenceSettings.engine_index` (``DEPZ_ENGINE_INDEX``), else the files' own URLs. ``accept_licenses``: the licences accepted,
    such as ``"nvidia"`` (the cuda and tensorrt packs) or ``"rockchip"``: a pack whose licence is
    not accepted is refused before any download."""
    engines_dir: Optional[str] = None
    index_mirror: Optional[str] = None
    accept_licenses: Sequence[str] = field(default_factory=tuple)


# ---- the folder ---------------------------------------------------------------------------------

def _platform_engines_dir(platform: str, env: "Mapping[str, str]", home: Path) -> Path:
    """The shared engines folder for ``platform`` (a ``sys.platform`` value); pure (the native
    SDK's ``shared_engines_dir``)."""
    if platform == "win32":
        local = env.get("LOCALAPPDATA")
        return (Path(local) if local else home / "AppData" / "Local") / "depz" / "engines"
    if platform == "darwin":
        return home / "Library" / "Application Support" / "depz" / "engines"
    xdg = env.get("XDG_DATA_HOME")
    base = Path(xdg) if xdg and os.path.isabs(xdg) else home / ".local" / "share"
    return base / "depz" / "engines"


def shared_engines_dir() -> Path:
    """The shared engines folder of this user (the native SDK's ``shared_engines_dir``):
    ``$XDG_DATA_HOME/depz/engines`` or ``~/.local/share/depz/engines``;
    ``~/Library/Application Support/depz/engines``; ``%LOCALAPPDATA%\\depz\\engines``
    (the variables as the process had them at import)."""
    from depz_camera_sdk._settings import platform_environ
    return _platform_engines_dir(sys.platform, platform_environ(), Path.home())


class _DirLock:
    """The engines folder's lock (<dir>/.lock): an exclusive flock, LockFileEx on Windows (a
    byte-range lock that overlaps the native SDK's whole-file one): the native installer and this
    one exclude each other. ``wait`` (the API's, as the native C functions'): another holder is waited
    for; False (tests, the native fetcher's wait_for_lock false): it gives ``busy`` at once."""

    def __init__(self, folder: Path, wait: bool = True):
        folder.mkdir(parents=True, exist_ok=True)
        self.path = folder / ".lock"
        try:
            self._f = open(self.path, "a+b")
        except OSError as e:
            raise DepzError(ErrorCode.IO_ERROR, "the engines folder cannot be locked",
                            {"path": str(self.path), "error": str(e)}) from e
        try:
            self._lock(wait)
        except BaseException:
            self._f.close()
            raise

    def _lock(self, wait: bool) -> None:
        if sys.platform == "win32":
            while True:
                with disk_errors("the engines folder cannot be locked", self.path):
                    if try_lock(self._f):
                        return
                if not wait:
                    raise DepzError(ErrorCode.BUSY, "another install holds the engines folder's lock",
                                    {"path": str(self.path)})
                time.sleep(0.2)
        import fcntl
        try:
            fcntl.flock(self._f.fileno(), fcntl.LOCK_EX | (0 if wait else fcntl.LOCK_NB))
        except BlockingIOError:
            raise DepzError(ErrorCode.BUSY, "another install holds the engines folder's lock",
                            {"path": str(self.path)}) from None
        except OSError as e:
            raise DepzError(ErrorCode.IO_ERROR, "the engines folder cannot be locked",
                            {"path": str(self.path), "error": str(e)}) from e

    def close(self) -> None:
        if sys.platform == "win32":
            import msvcrt
            try:
                self._f.seek(0)
                msvcrt.locking(self._f.fileno(), msvcrt.LK_UNLCK, 1)
            except OSError:
                pass
        self._f.close()              # closing releases the flock

    def __enter__(self) -> "_DirLock":
        return self

    def __exit__(self, *exc) -> None:
        self.close()


def _write_atomic(path: Path, text: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_name(f"{path.name}.tmp{os.getpid()}")
    tmp.write_text(text, encoding="utf-8")
    os.replace(tmp, path)


def _read_json(path: Path) -> dict:
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except OSError as e:
        raise DepzError(ErrorCode.IO_ERROR, "a file cannot be read", {"path": str(path), "error": str(e)}) from e
    except ValueError as e:
        raise DepzError(ErrorCode.IO_ERROR, "a file is not valid JSON", {"path": str(path), "error": str(e)}) from e


def _read_record(folder: Path) -> Optional[dict]:
    """The record of an installed component (``_runtimes/<name>``), None when there is none or it is
    damaged (cut short, not a JSON object): the component is not installed then."""
    try:
        rec = _read_json(folder / COMPONENT_RECORD)
    except DepzError:
        return None
    return rec if isinstance(rec, dict) else None


def _dump(obj) -> str:
    return json.dumps(obj, indent=1, ensure_ascii=False) + "\n"


def _files_under(root: Path) -> "list[str]":
    if not root.exists():
        return []
    return sorted(p.relative_to(root).as_posix() for p in root.rglob("*") if p.is_file())


def _damaged_files(folder: Path) -> "list[str]":
    """The files of an installed component (``_runtimes/<name>``) whose bytes are not those its
    record (``.depz-component.json`` ``files``) says were unpacked: missing, cut short, replaced;
    or the record itself when it cannot be read. Each is hashed once per size and mtime
    (:func:`_intact`)."""
    rec = _read_record(folder)
    if rec is None:
        return [COMPONENT_RECORD]
    files = rec.get("files")
    if not isinstance(files, dict):
        return []
    return sorted(rel for rel, sha in files.items() if isinstance(sha, str) and not _intact(folder, rel, sha))


def _sha256_file(path: Path) -> "tuple[str, int]":
    h = hashlib.sha256()
    n = 0
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(_CHUNK), b""):
            h.update(chunk)
            n += len(chunk)
    return h.hexdigest(), n


def _plain_name(name: str) -> bool:
    return bool(name) and name[0] not in "._" and "/" not in name and "\\" not in name and ".." not in name


# ---- the manifest --------------------------------------------------------------------------------

def _version_of(comp: dict, row: dict) -> str:
    return row.get("version") or comp["version"]


def _dir_name(name: str, comp: dict, row: dict) -> str:
    return f"{name}-{_version_of(comp, row)}-{row['sha256'][:16]}"


def _file_version(comp: dict, library: str) -> str:
    """The version a runtime's file names, read without loading it (the native file_version): the
    text after the manifest's marker, or the version in a dynamic symbol's or a version
    definition's name (read from the file's strings); "" when none says."""
    try:
        data = Path(library).read_bytes()
    except OSError:
        return ""
    if comp.get("version_marker"):
        for m in re.finditer(re.escape(comp["version_marker"].encode()) + rb"([0-9][A-Za-z0-9.+-]{0,63})", data):
            return m.group(1).decode()
        return ""
    for key, sep in (("version_definition", b"."), ("version_symbol", b"_")):
        prefix = comp.get(key)
        if prefix:
            digits = rb"[0-9]+(?:" + re.escape(sep) + rb"[0-9]+)*"
            m = re.search(rb"(?<![A-Za-z0-9_])" + re.escape(prefix.encode()) + rb"(" + digits + rb")\x00", data)
            return m.group(1).decode().replace("_", ".") if m else ""
    return ""


def _glibc() -> str:
    lib, version = _platform.libc_ver()
    return version if lib == "glibc" else ""


def _versions_lt(a: str, b: str) -> bool:
    return _version_parts(a) < _version_parts(b)


def _version_parts(version: str) -> "list[int]":
    return [int(p) if p.isdigit() else 0 for p in version.split(".")]


def _host_gpu_generations() -> "Optional[list[str]]":
    """Every NVIDIA GPU's ``sm<major><minor>`` from the driver (cuInit, cuDeviceGetAttribute), or
    None when the driver cannot be asked (the native ``host_gpu_generations``)."""
    import ctypes
    for name in (("nvcuda.dll",) if sys.platform == "win32" else ("libcuda.so.1", "libcuda.so")):
        try:
            cuda = ctypes.CDLL(name)
            break
        except OSError:
            continue
    else:
        return None
    try:
        if cuda.cuInit(0) != 0:
            return None
        n = ctypes.c_int(0)
        if cuda.cuDeviceGetCount(ctypes.byref(n)) != 0 or n.value <= 0:
            return None
        out = set()
        for i in range(n.value):
            dev, major, minor = ctypes.c_int(0), ctypes.c_int(0), ctypes.c_int(0)
            if cuda.cuDeviceGet(ctypes.byref(dev), i) != 0:
                return None
            cuda.cuDeviceGetAttribute(ctypes.byref(major), 75, dev)   # COMPUTE_CAPABILITY_MAJOR
            cuda.cuDeviceGetAttribute(ctypes.byref(minor), 76, dev)   # COMPUTE_CAPABILITY_MINOR
            out.add(f"sm{major.value}{minor.value}")
        return sorted(out)
    except (OSError, AttributeError):
        return None


def _gpu_to_keep(row_keys: "list[str]", host: "Optional[list[str]]") -> "list[str]":
    """The native ``gpu_generations_to_keep``: the host's when each is listed, else all."""
    if not host or any(g not in row_keys for g in host):
        return list(row_keys)
    return list(host)


class _Fetcher:
    """The native fetcher's install and install --from, for this host."""

    def __init__(self, options: Optional[EngineInstallOptions], *, wait_for_lock: bool = True,
                 platform: Optional[str] = None, glibc: Optional[str] = None,
                 gpu_generations: "Optional[list[str]] | str" = "ask",
                 packs: Optional[dict] = None, components: Optional[dict] = None,
                 ref_id: Optional[str] = None, bundled_dirs: "Sequence[Path]" = ()):
        from .model_policy import host_platform
        o = options or EngineInstallOptions()
        self.dir = Path(o.engines_dir) if o.engines_dir else shared_engines_dir()
        from .._settings import current_inference_settings
        mirror = o.index_mirror or current_inference_settings().engine_index or ""
        self.mirror = mirror
        licences = o.accept_licenses
        if isinstance(licences, str):
            licences = [x.strip() for x in licences.split(",")]
        self.licences = {x for x in licences if x}
        self.platform = platform or host_platform()
        self.glibc = _glibc() if glibc is None else glibc
        self.wait = wait_for_lock
        self.packs = _engine_packs.PACKS if packs is None else packs
        self.components = _engine_packs.COMPONENTS if components is None else components
        from .. import __version__
        self.ref_id = ref_id or f"depz-python-{__version__}"
        self._gpu = gpu_generations
        # Where the runtimes that ship with an SDK package are (<dir>/<name>-<version>/): the native
        # SDK's plugin folder. The reference ships none: none (tests give one).
        self.bundled_dirs = [Path(d) for d in bundled_dirs]
        self.installed: "list[str]" = []      # the components this call installed (or completed)

    # what to download
    def plan(self, names: "Sequence[str]") -> "list[tuple[str, dict, dict]]":
        if not names:
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "name at least one pack", {"packs": []})
        out, seen = [], set()
        for name in names:
            pack = self.packs.get(name)
            if pack is None:
                raise DepzError(ErrorCode.NOT_FOUND, "no engine pack of this name",
                                {"pack": name, "packs": list(self.packs)})
            for cn in pack["components"]:
                if cn in seen:
                    continue
                seen.add(cn)
                comp = self.components[cn]
                row = comp["platforms"].get(self.platform)
                if row is None:
                    raise DepzError(ErrorCode.UNSUPPORTED_PLATFORM, "the pack has no runtime for this platform",
                                    {"pack": name, "component": cn, "platform": self.platform})
                source = row.get("source", "download")
                if source == "system":
                    paths = row.get("system_paths", [])
                    if not any(Path(p).is_file() for p in paths):
                        package = row.get("system_package") or "the system"
                        raise DepzError(ErrorCode.NOT_FOUND,
                                        f"the {name} engine's runtime comes with {package}: install it with the "
                                        "system's package manager",
                                        {"pack": name, "component": cn, "library": row.get("library"),
                                         "looked_in": paths})
                    continue
                if source == "bundled":     # ships inside the native SDK's package: nothing to download
                    continue
                glibc_min = row.get("glibc_min")
                if glibc_min:
                    why = ""
                    if not self.glibc:
                        why = f"the component needs glibc {glibc_min}; this host has no glibc"
                    elif _versions_lt(self.glibc, glibc_min):
                        why = f"the component needs glibc {glibc_min} or newer; this host has glibc {self.glibc}"
                    if why:
                        raise DepzError(ErrorCode.UNSUPPORTED_PLATFORM, why,
                                        {"pack": name, "component": cn, "glibc_min": glibc_min, "glibc": self.glibc})
                lic = comp.get("licence") or {}
                if lic.get("acceptance") and lic.get("id") not in self.licences:
                    raise DepzError(ErrorCode.INVALID_ARGUMENT, "the component's licence must be accepted first",
                                    {"component": cn, "licence": lic.get("id"), "url": lic.get("url")})
                out.append((cn, comp, row))
        return out

    def url_of(self, row: dict) -> str:
        if not self.mirror:
            return row["url"]
        base = self.mirror
        if "://" not in base:
            base = Path(base).absolute().as_uri()
        if not base.endswith("/"):
            base += "/"
        name = urllib.parse.urlsplit(row["url"]).path.rsplit("/", 1)[-1]
        return base + name

    # one file
    def download(self, row: dict) -> Path:
        downloads = self.dir / "_downloads"
        downloads.mkdir(parents=True, exist_ok=True)
        part = downloads / f"{row['sha256']}.part"
        done = downloads / f"{row['sha256']}.download"
        size = int(row["size"])
        if done.is_file() and done.stat().st_size == size and _sha256_file(done)[0] == row["sha256"]:
            return done
        have = part.stat().st_size if part.is_file() else 0
        if have > size:
            part.unlink()
            have = 0
        url = self.url_of(row)
        tries = 0
        while have < size:
            tries += 1
            try:
                self._fetch(url, part, have, size)
                break
            except DepzError as e:
                if e.code is not ErrorCode.DOWNLOAD_FAILED or not _retryable(url, e):
                    raise
                have = part.stat().st_size if part.is_file() else 0
                if tries > len(_RETRY_DELAYS_S):
                    raise DepzError(ErrorCode.DOWNLOAD_FAILED,
                                    f"the download failed {tries} times; {have} of {size} bytes are kept for "
                                    "the next install",
                                    {**e.details, "tries": tries, "have": have, "size": size,
                                     "resume": "the next install continues from the bytes already downloaded"}
                                    ) from e
                _LOGGER.info("download of %s broke (%s): try %d in %s s from byte %d", url, e,
                             tries + 1, _RETRY_DELAYS_S[tries - 1], have)
                _wait(_RETRY_DELAYS_S[tries - 1], have, size)
        sha, got = _sha256_file(part)
        if got != size or sha != row["sha256"]:
            part.unlink(missing_ok=True)        # a wrong file is never resumed
            raise DepzError(ErrorCode.DOWNLOAD_FAILED, "the downloaded file is not the pinned one",
                            {"url": url, "size": got, "expected_size": size, "sha256": sha,
                             "expected_sha256": row["sha256"]})
        os.replace(part, done)
        return done

    def _fetch(self, url: str, part: Path, have: int, size: int) -> None:
        """One try: appends url's bytes from ``have`` on to part (the native fetcher's ``one_try``;
        what arrived stays in the part when it breaks). Failures are ``download_failed`` with
        details ``url``, ``http_status`` (0: no answer) and ``error``."""
        def failed(message: str, status: int, error: str, cause: BaseException) -> DepzError:
            err = DepzError(ErrorCode.DOWNLOAD_FAILED, message, {"url": url, "http_status": status, "error": error})
            err.__cause__ = cause
            return err

        def chunks() -> Iterator[bytes]:
            if url.startswith("file:"):
                path = Path(urllib.request.url2pathname(urllib.parse.urlsplit(url).path))
                try:
                    f = open(path, "rb")
                except OSError as e:
                    raise failed(f"a file of the mirror cannot be read: {e}", 0, str(e), e) from e
                with f:
                    f.seek(have)
                    yield from iter(lambda: f.read(_CHUNK), b"")
                return
            headers = {"User-Agent": _USER_AGENT}
            if have:
                headers["Range"] = f"bytes={have}-"
            req = urllib.request.Request(url, headers=headers)
            status = 0
            try:
                with urllib.request.urlopen(req, timeout=_TIMEOUT_S) as resp:
                    status = resp.status
                    if have and status != 206:
                        raise DepzError(ErrorCode.DOWNLOAD_FAILED, "the server does not resume downloads",
                                        {"url": url, "http_status": status})
                    announced = resp.headers.get("Content-Length")
                    got = 0
                    while True:
                        chunk = resp.read(_CHUNK)
                        if not chunk:
                            break
                        got += len(chunk)
                        yield chunk
                    if announced is not None and announced.isdigit() and got < int(announced):
                        raise http.client.IncompleteRead(b"", int(announced) - got)
            except urllib.error.HTTPError as e:
                raise failed("the download failed", e.code, f"HTTP {e.code} {e.reason}", e) from e
            except (urllib.error.URLError, OSError, http.client.HTTPException) as e:
                raise failed("the download failed", status, str(e) or type(e).__name__, e) from e

        with open(part, "ab" if have else "wb") as out:
            done = have
            for chunk in chunks():
                out.write(chunk)
                done += len(chunk)
                if done > size:
                    break                  # more than pinned: refused by the check
                out.flush()
                _progress.report("download", done, size)      # a cancel leaves the part: resumed next time

    # one component
    def extract(self, cn: str, comp: dict, row: dict, archive: Path, gpu: "list[str]") -> None:
        name = _dir_name(cn, comp, row)
        final = self.dir / "_runtimes" / name
        tmp = self.dir / "_tmp" / f"{name}.{os.getpid()}"
        shutil.rmtree(tmp, ignore_errors=True)
        tmp.mkdir(parents=True)
        try:
            if row.get("format", "zip") == "file":      # the download is the library (librknnrt.so)
                lib = row.get("library", "")
                if not _plain_name(lib):
                    raise DepzError(ErrorCode.INVALID_ARGUMENT, "a single-file component names no plain library file",
                                    {"component": cn, "library": lib})
                shutil.copyfile(archive, tmp / lib)
                os.chmod(tmp / lib, 0o755)
                written = [lib]
            else:
                globs = list(row.get("files", []))
                for k in gpu:
                    globs += row["gpu_sm"][k]["files"]
                written = _zip_extract(archive, globs, row.get("strip", ""), tmp)
            if not written:
                raise DepzError(ErrorCode.DOWNLOAD_FAILED, "the archive holds none of the component's files",
                                {"component": cn, "files": row.get("files", [])})
            files = {rel: _sha256_file(tmp / rel)[0] for rel in _files_under(tmp)}
            for want in row.get("preload", []):
                if want not in files:
                    raise DepzError(ErrorCode.DOWNLOAD_FAILED, "a library the manifest preloads is not in the archive",
                                    {"component": cn, "file": want})
            record = {"name": cn, "kind": comp.get("kind", ""), "version": _version_of(comp, row),
                      "platform": self.platform, "archive_sha256": row["sha256"], "library": row.get("library", ""),
                      "version_file": row.get("version_file", ""), "preload": row.get("preload", []),
                      "arch": row.get("arch", ""), "glibc_min": row.get("glibc_min", ""),
                      "macos_min": row.get("macos_min", ""), "files": files}
            if row.get("gpu_sm"):
                record["gpu_sm"] = gpu
            _write_atomic(tmp / COMPONENT_RECORD, _dump(record))
            final.parent.mkdir(parents=True, exist_ok=True)
            os.replace(tmp, final)
            _record_verified(final)
        finally:
            shutil.rmtree(tmp, ignore_errors=True)

    def gpu_to_keep(self, row: dict) -> "list[str]":
        keys = sorted(row.get("gpu_sm") or {})
        if not keys:
            return []
        if self._gpu == "ask":
            self._gpu = _host_gpu_generations()
        return _gpu_to_keep(keys, self._gpu)

    def gpu_missing(self, cn: str, comp: dict, row: dict, keep: "list[str]") -> "list[str]":
        if not keep:
            return []
        rec = _read_json(self.dir / "_runtimes" / _dir_name(cn, comp, row) / COMPONENT_RECORD)
        have = {k for k in rec.get("gpu_sm", []) if isinstance(k, str)}
        return [k for k in keep if k not in have]

    def add_gpu_files(self, cn: str, comp: dict, row: dict, archive: Path, gpu: "list[str]") -> None:
        final = self.dir / "_runtimes" / _dir_name(cn, comp, row)
        tmp = self.dir / "_tmp" / f"{_dir_name(cn, comp, row)}.gpu.{os.getpid()}"
        shutil.rmtree(tmp, ignore_errors=True)
        tmp.mkdir(parents=True)
        try:
            globs = [g for k in gpu for g in row["gpu_sm"][k]["files"]]
            _zip_extract(archive, globs, row.get("strip", ""), tmp)
            record = _read_json(final / COMPONENT_RECORD)
            for rel in _files_under(tmp):
                record.setdefault("files", {})[rel] = _sha256_file(tmp / rel)[0]
                (final / rel).parent.mkdir(parents=True, exist_ok=True)
                os.replace(tmp / rel, final / rel)
            record["gpu_sm"] = sorted(set(record.get("gpu_sm", [])) | set(gpu))
            _write_atomic(final / COMPONENT_RECORD, _dump(record))
            _record_verified(final)
        finally:
            shutil.rmtree(tmp, ignore_errors=True)

    def place(self, cn: str, comp: dict, row: dict, archive_of) -> str:
        """Installs one component (``archive_of()``: its checked archive), or completes its GPU
        files; returns its folder name."""
        name = _dir_name(cn, comp, row)
        gpu = self.gpu_to_keep(row)
        final = self.dir / "_runtimes" / name
        damaged = _damaged_files(final) if final.exists() else []
        if damaged:
            # A file cut short or replaced since (F-arm-pi5-01: the native loader refuses it as
            # "runtime damaged" and names this install), or a folder without its record (its removal was
            # cut off: the record is what says installed): the folder goes, the install makes it again.
            _LOGGER.warning("engines: %s is damaged (%s): installing it again", name, ", ".join(damaged))
            shutil.rmtree(final)
        if (final / COMPONENT_RECORD).is_file():
            missing = self.gpu_missing(cn, comp, row, gpu)
            if missing:
                archive, owned = archive_of()
                self.add_gpu_files(cn, comp, row, archive, missing)
                if owned:
                    archive.unlink(missing_ok=True)
                self.installed.append(name)
            return name
        archive, owned = archive_of()
        self.extract(cn, comp, row, archive, gpu)
        if owned:
            archive.unlink(missing_ok=True)
        self.installed.append(name)
        return name

    def write_ref(self, dirs: "list[str]") -> None:
        from .. import __version__
        ref = self.dir / "_refs" / f"{self.ref_id}.json"
        keep = set(dirs)
        if ref.is_file():
            keep |= set(_read_json(ref).get("components", []))
        _write_atomic(ref, _dump({"ref_id": self.ref_id, "sdk": "depz-python", "sdk_version": __version__,
                                  "components": sorted(keep)}))

    def check_host(self) -> None:
        from .model_policy import host_platform
        if self.platform != host_platform():
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "install is for this host",
                            {"platform": self.platform, "host": host_platform()})

    def install(self, names: "Sequence[str]") -> None:
        self.check_host()
        planned = self.plan(names)                  # every refusal before any download
        with _DirLock(self.dir, self.wait):
            dirs = [self.place(cn, comp, row, lambda row=row: (self.download(row), True))
                    for cn, comp, row in planned]
            if dirs:
                self.write_ref(dirs)

    def install_from(self, archive: Path) -> None:
        self.check_host()
        with _DirLock(self.dir, self.wait):
            staging = self.dir / "_tmp" / f"from.{os.getpid()}"
            shutil.rmtree(staging, ignore_errors=True)
            staging.mkdir(parents=True)
            try:
                self._install_from(archive, staging)
            finally:
                shutil.rmtree(staging, ignore_errors=True)

    # the native fetcher's list, verify and prune
    @staticmethod
    def system_library(row: dict) -> str:
        return next((p for p in row.get("system_paths", []) if Path(p).is_file()), "")

    def bundled_library(self, cn: str, comp: dict, row: dict) -> str:
        for plugins in self.bundled_dirs:
            d = plugins / f"{cn}-{_version_of(comp, row)}"
            if (d / row["library"]).is_file() and all((d / p).is_file() for p in row.get("preload", [])):
                return str(d / row["library"])
        return ""

    def list(self) -> dict:
        packs = []
        for pname, pack in sorted(self.packs.items()):     # by name, as the native manifest's
            installed = offered = True
            dl = disk = 0
            comps = []
            for cn in pack["components"]:
                comp = self.components[cn]
                row = comp["platforms"].get(self.platform)
                lic = comp.get("licence") or {}
                if row is None:
                    offered = installed = False
                    comps.append({"name": cn, "offered": False})
                    continue
                source = row.get("source", "download")
                if source == "system":         # the operating system's: installed when the system has it
                    lib = self.system_library(row)
                    installed = installed and bool(lib)
                    comps.append({"name": cn, "version": _file_version(comp, lib) if lib else "",
                                  "source": "system", "system_package": row.get("system_package", ""),
                                  "installed": bool(lib), "library": lib, "download_size": 0, "disk_size": 0,
                                  "licence": lic.get("id", ""), "licence_acceptance": False})
                    continue
                if source == "bundled":        # comes with the SDK: installed when its file is there
                    lib = self.bundled_library(cn, comp, row)
                    installed = installed and bool(lib)
                    disk += row.get("disk_size", 0)
                    comps.append({"name": cn, "version": _version_of(comp, row), "source": "bundled",
                                  "installed": bool(lib), "library": lib, "download_size": 0,
                                  "disk_size": row.get("disk_size", 0), "licence": lic.get("id", ""),
                                  "licence_acceptance": False})
                    continue
                name = _dir_name(cn, comp, row)
                rec = _read_record(self.dir / "_runtimes" / name)
                here = rec is not None
                installed = installed and here
                dl += row["size"]
                # per-generation files (gpu_sm): installed, the ones kept; else the largest one's
                gpu_sm = row.get("gpu_sm") or {}
                gpu_sizes = {k: g["disk_size"] for k, g in sorted(gpu_sm.items())}
                gpu_disk = max(gpu_sizes.values(), default=0)
                kept: list = []
                if rec is not None and gpu_sm and isinstance(rec.get("gpu_sm"), list):
                    kept = rec["gpu_sm"]
                    gpu_disk = sum(gpu_sm[k]["disk_size"] for k in kept if isinstance(k, str) and k in gpu_sm)
                comp_disk = row.get("disk_size", 0) + gpu_disk
                disk += comp_disk
                entry = {"name": cn, "version": _version_of(comp, row), "dir": name, "source": "download",
                         "installed": here, "download_size": row["size"], "disk_size": comp_disk,
                         "licence": lic.get("id", ""), "licence_acceptance": bool(lic.get("acceptance"))}
                if gpu_sm:
                    entry["gpu_sm"] = gpu_sizes
                    if here:
                        entry["gpu_sm_installed"] = kept
                comps.append(entry)
            packs.append({"name": pname, "engines": list(pack.get("engines", [])), "offered": offered,
                          "installed": installed, "download_size": dl, "disk_size": disk, "components": comps})
        return {"engines_dir": str(self.dir), "platform": self.platform, "packs": packs}

    def verify(self) -> int:
        with _DirLock(self.dir, self.wait):
            checked = 0
            bad: "list[str]" = []
            for cn, comp in self.components.items():       # the bundled runtimes: their library is the pin
                row = comp["platforms"].get(self.platform)
                if not row or row.get("source") != "bundled":
                    continue
                lib = self.bundled_library(cn, comp, row)
                if lib:
                    checked += 1
                    if _sha256_file(Path(lib))[0] != row["sha256"]:
                        bad.append(lib)
            runtimes = self.dir / "_runtimes"
            for d in sorted(runtimes.iterdir()) if runtimes.is_dir() else ():
                if not d.is_dir():
                    continue
                rec = _read_record(d)
                if rec is None:
                    bad.append(f"{d.name}/{COMPONENT_RECORD}")
                    continue
                for rel, sha in rec.get("files", {}).items():
                    f = d / rel
                    checked += 1
                    if not f.is_file() or _sha256_file(f)[0] != sha:
                        bad.append(f"{d.name}/{rel}")
            if bad:
                raise DepzError(ErrorCode.IO_ERROR, "installed engine files differ from what was installed",
                                {"mismatched": bad, "engines_dir": str(self.dir)})
            return checked

    def prune(self) -> int:
        with _DirLock(self.dir, self.wait):
            referenced: "set[str]" = set()
            refs = self.dir / "_refs"
            for r in sorted(refs.glob("*.json")) if refs.is_dir() else ():
                referenced.update(_read_json(r).get("components", []))
            # completed downloads: every component made from one was extracted (a .part stays: resumed)
            downloads = self.dir / "_downloads"
            for f in sorted(downloads.glob("*.download")) if downloads.is_dir() else ():
                if f.is_file():
                    f.unlink()
            # what a run that was killed left half unpacked (the folder's lock is held: no run is at work)
            left = self.dir / "_tmp"
            if left.is_dir() and not left.is_symlink():
                shutil.rmtree(left, ignore_errors=True)
            runtimes = self.dir / "_runtimes"
            if not runtimes.is_dir():
                return 0
            gone = [d for d in sorted(runtimes.iterdir())
                    if d.is_dir() and _plain_name(d.name) and d.name not in referenced]
            for d in gone:
                # renamed out of _runtimes/ first: a loader never sees half a component
                trash = self.dir / "_tmp" / f"prune.{d.name}.{os.getpid()}"
                trash.parent.mkdir(parents=True, exist_ok=True)
                d.rename(trash)
                shutil.rmtree(trash)
            return len(gone)

    def _install_from(self, archive: Path, staging: Path) -> None:
        _tar_extract(archive, staging)
        try:
            about = json.loads((staging / PACK_ABOUT).read_text(encoding="utf-8"))
        except (OSError, ValueError):
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "not an archive of `depz engines pack`",
                            {"path": str(archive)}) from None
        if (not isinstance(about, dict) or about.get("format") != PACK_FORMAT
                or not isinstance(about.get("packs"), list) or not isinstance(about.get("files"), list)):
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "not an archive of this SDK's `depz engines pack`",
                            {"path": str(archive), "format": about.get("format", "") if isinstance(about, dict) else ""})
        if about.get("platform", "") != self.platform:
            raise DepzError(ErrorCode.UNSUPPORTED_PLATFORM, "the archive is for another platform",
                            {"platform": about.get("platform", ""), "host": self.platform})
        packs = about["packs"]
        if not all(isinstance(p, str) for p in packs):
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "a malformed pack name in the archive", {"path": str(archive)})
        planned = self.plan(packs)
        by_member = {"files/" + urllib.parse.urlsplit(row["url"]).path.rsplit("/", 1)[-1]: (cn, comp, row)
                     for cn, comp, row in planned}
        names = {cn for cn, _, _ in planned}
        for e in about["files"]:
            c = e.get("component", "") if isinstance(e, dict) else ""
            if c not in names:
                raise DepzError(ErrorCode.INVALID_ARGUMENT,
                                "the archive names a component this SDK's manifest does not pin for its packs",
                                {"component": c, "packs": packs})
        for rel in _files_under(staging):
            if rel != PACK_ABOUT and rel not in by_member:
                raise DepzError(ErrorCode.INVALID_ARGUMENT, "the archive holds a file this SDK's manifest does not pin",
                                {"file": rel})
        for rel, (cn, _comp, row) in sorted(by_member.items()):
            path = staging / rel
            if not path.is_file():
                raise DepzError(ErrorCode.NOT_FOUND, "the archive lacks a file of its packs",
                                {"file": rel, "component": cn})
            sha, size = _sha256_file(path)
            if size != int(row["size"]) or sha != row["sha256"]:
                raise DepzError(ErrorCode.IO_ERROR, "a file of the archive is not the pinned one",
                                {"file": rel, "component": cn, "size": size, "expected_size": int(row["size"]),
                                 "sha256": sha, "expected_sha256": row["sha256"]})
        dirs = [self.place(cn, comp, row, lambda rel=rel: (staging / rel, False))
                for rel, (cn, comp, row) in sorted(by_member.items())]
        self.write_ref(dirs)


def _glob_match(pattern: str, name: str) -> bool:
    """The manifest's globs: '*' and '?' never cross '/' (the native ``glob_match``)."""
    return fnmatch.fnmatchcase(name, pattern) and \
        len(PurePosixPath(name).parts) == len(PurePosixPath(pattern).parts)


def _safe_relative(rel: str) -> bool:
    if not rel or rel[0] in "/\\" or ":" in rel:
        return False
    return ".." not in PurePosixPath(rel.replace("\\", "/")).parts


def _zip_extract(archive: Path, globs: "list[str]", strip: str, folder: Path) -> "list[str]":
    written = []
    try:
        z = zipfile.ZipFile(archive)
    except (OSError, zipfile.BadZipFile) as e:
        raise DepzError(ErrorCode.IO_ERROR, "an archive cannot be read", {"path": str(archive), "error": str(e)}) from e
    with z:
        for info in z.infolist():
            if info.is_dir() or not any(_glob_match(g, info.filename) for g in globs):
                continue
            rel = info.filename[len(strip):] if strip and info.filename.startswith(strip) else info.filename
            if not _safe_relative(rel):
                raise DepzError(ErrorCode.IO_ERROR, "an archive member would leave the folder",
                                {"member": info.filename})
            out = folder / rel
            out.parent.mkdir(parents=True, exist_ok=True)
            with z.open(info) as src, open(out, "wb") as dst:
                shutil.copyfileobj(src, dst, _CHUNK)
            os.chmod(out, stat.S_IRWXU | stat.S_IRGRP | stat.S_IXGRP | stat.S_IROTH | stat.S_IXOTH)
            written.append(rel)
    return written


def _tar_extract(archive: Path, folder: Path) -> "list[str]":
    """Regular files and folders only; an absolute path or '..' is refused (the native tar_extract)."""
    try:
        t = tarfile.open(archive, "r:")
    except (OSError, tarfile.TarError) as e:
        raise DepzError(ErrorCode.INVALID_ARGUMENT, "not an archive of `depz engines pack`",
                        {"path": str(archive), "error": str(e)}) from e
    out = []
    with t:
        for m in t.getmembers():
            if not _safe_relative(m.name):
                raise DepzError(ErrorCode.INVALID_ARGUMENT, "an archive member would leave the folder",
                                {"member": m.name})
            if m.isdir():
                (folder / m.name).mkdir(parents=True, exist_ok=True)
                continue
            if not m.isfile():
                raise DepzError(ErrorCode.INVALID_ARGUMENT, "the archive holds something that is not a file",
                                {"member": m.name})
            dest = folder / m.name
            dest.parent.mkdir(parents=True, exist_ok=True)
            src = t.extractfile(m)
            with src, open(dest, "wb") as dst:
                shutil.copyfileobj(src, dst, _CHUNK)
            out.append(m.name)
    return out


# ---- after an install: this process sees it -----------------------------------------------------

_REPROBE_LOCK = threading.Lock()


def _reprobe() -> None:
    """Forget every 'not installed' this process cached, so the next describe_engines /
    build_inference looks again (the native SDK never caches a miss: loader.cpp). A runtime already
    loaded stays (a library is never unloaded); one that was missing is looked for again."""
    with _REPROBE_LOCK:
        from . import registry, rknn_engine, tensorrt_engine
        from .. import cuda_libs
        with registry._PROBE_LOCK:
            registry._PROBED = None
        registry._OV_DEVICE_CACHE = None
        if rknn_engine._LIB is None:
            rknn_engine._AVAILABLE = None
        if tensorrt_engine._CUDA is None:
            tensorrt_engine._PROBE = None
        cuda_libs.installed_cuda_major.cache_clear()


def _installed_copies(name: str, file: str, folder: Optional[Path]) -> "list[tuple[Path, bool]]":
    """The installed copies of a component's file in the engines folder (newest version first),
    each with whether it is still the file installed (:func:`_intact`)."""
    try:
        root = (folder or shared_engines_dir()) / "_runtimes"
    except DepzError:
        return []
    try:
        # <name>-<version>-<hash>
        dirs = sorted(root.glob(f"{name}-*"), reverse=True, key=lambda d: (
            _version_parts(d.name[len(name) + 1:].rpartition("-")[0]), d.name))
    except OSError:
        return []
    out = []
    for d in dirs:
        lib = d / file
        if lib.is_file():
            record = _read_record(d)
            if record is not None and record.get("name") == name:
                out.append((lib, _intact(d, file, (record.get("files") or {}).get(file))))
    return out


def installed_component_files(name: str, file: str, folder: Optional[Path] = None) -> "list[Path]":
    """The installed copies of a component's file in the engines folder (newest version first):
    ``_runtimes/<name>-<version>-<hash>/<file>`` whose record names the component. A folder that
    cannot be read gives none. A copy cut short or replaced since its install
    (:func:`damaged_component_files`) is never one of them: a library mapped while cut short dies
    with SIGBUS (F-arm-pi5-01); the install makes it again."""
    found = []
    for lib, intact in _installed_copies(name, file, folder):
        if intact:
            found.append(lib)
        else:
            _LOGGER.warning("engines: %s is damaged (not the file installed): skipped; "
                            "install_engines again repairs it", lib)
    return found


def damaged_component_files(name: str, file: str, folder: Optional[Path] = None) -> "list[Path]":
    """The installed copies of a component's file whose bytes are not the SHA-256 its record
    (``.depz-component.json`` ``files``) says they were unpacked with: cut short (a full disk, an
    interrupted copy) or another file under the name. Hashed once per file, size and mtime."""
    return [lib for lib, intact in _installed_copies(name, file, folder) if not intact]


# path -> ((size, mtime_ns), sha256): a file hashed once per process while its stamp holds
_HASHED: "dict[str, tuple[tuple[int, int], str]]" = {}
_HASHED_LOCK = threading.Lock()
_VERIFIED_LOCK = threading.Lock()       # one writer of a VERIFIED_RECORD per process at a time


def _stamp(path: Path) -> "Optional[tuple[int, int]]":
    """(size, modification time in ns since the Unix epoch), or None for no file."""
    try:
        st = path.stat()
    except OSError:
        return None
    return (st.st_size, st.st_mtime_ns) if stat.S_ISREG(st.st_mode) else None


def _read_verified(folder: Path) -> dict:
    try:
        j = json.loads((folder / VERIFIED_RECORD).read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return {}
    return j if isinstance(j, dict) else {}


def _write_verified(folder: Path, entries: dict) -> None:
    """Merges ``entries`` (rel -> {size, mtime_ns, sha256}) into the folder's VERIFIED_RECORD,
    atomically; best effort (a folder that cannot be written keeps none). A temporary another
    writer left behind (a crash) and older than an hour is removed. Threads of one process take
    turns (_VERIFIED_LOCK: the read-merge-write and the per-process temporary are not shared)."""
    with _VERIFIED_LOCK:
        _write_verified_locked(folder, entries)


def _write_verified_locked(folder: Path, entries: dict) -> None:
    try:
        now = time.time()
        for t in folder.glob(VERIFIED_RECORD + ".*.tmp"):
            try:
                if now - t.stat().st_mtime > _STALE_TMP_S:
                    t.unlink()
            except OSError:
                pass
        merged = _read_verified(folder)
        merged.update(entries)
        tmp = folder / f"{VERIFIED_RECORD}.{os.getpid()}.tmp"
        try:
            with open(tmp, "w", encoding="utf-8") as f:
                f.write(json.dumps(merged, indent=1, sort_keys=True) + "\n")
                f.flush()
            os.replace(tmp, folder / VERIFIED_RECORD)
        except OSError:
            tmp.unlink(missing_ok=True)
    except OSError:
        pass


def _record_verified(folder: Path) -> None:
    """After an install: the stamps of the component's files as unpacked, with the SHA-256 its
    record has for them (just computed), so that no process hashes them again."""
    try:
        files = _read_json(folder / COMPONENT_RECORD).get("files") or {}
    except DepzError:
        return
    entries = {}
    for rel, sha in files.items():
        st = _stamp(folder / rel)
        if st is not None and isinstance(sha, str):
            entries[rel] = {"size": st[0], "mtime_ns": st[1], "sha256": sha}
            with _HASHED_LOCK:
                _HASHED[str(folder / rel)] = (st, sha)
    if entries:
        _write_verified(folder, entries)


def _intact(folder: Path, rel: str, want: "Optional[str]") -> bool:
    """Whether an installed file (``rel`` in a component's ``folder``) still has the SHA-256 its
    record says it was unpacked with (a record without it: not checked). Hashed once per size and
    mtime: kept for the process, and in the folder's VERIFIED_RECORD for the next processes (a
    replacement that keeps both is not seen: ``verify_engine_packs`` hashes every file)."""
    if not isinstance(want, str):
        return True
    path = folder / rel
    st = _stamp(path)
    if st is None:
        return False
    with _HASHED_LOCK:
        known = _HASHED.get(str(path))
    if known is not None and known[0] == st:
        return known[1] == want
    seen = _read_verified(folder).get(rel)
    if (isinstance(seen, dict) and seen.get("size") == st[0] and seen.get("mtime_ns") == st[1]
            and seen.get("sha256") == want):
        got = want
    else:
        try:
            got = _sha256_file(path)[0]
        except OSError:
            return False
        if got == want:
            _write_verified(folder, {rel: {"size": st[0], "mtime_ns": st[1], "sha256": got}})
    with _HASHED_LOCK:
        _HASHED[str(path)] = (st, got)
    return got == want


# ---- the API --------------------------------------------------------------------------------------

_NOT_CHANGED = "the engines folder cannot be written"


def _check_names(packs) -> "list[str]":
    if isinstance(packs, str) or not isinstance(packs, (list, tuple)):
        raise DepzError(ErrorCode.INVALID_ARGUMENT, "packs is a list of pack names",
                        {"packs": packs if isinstance(packs, str) else type(packs).__name__})
    for p in packs:
        if not isinstance(p, str) or not p.strip() or "," in p:
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "a pack name is empty or holds a comma", {"pack": p})
    return [p.strip() for p in packs]


def install_engines(packs: Sequence[str], progress: Optional[_progress.Progress] = None,
                    options: Optional[EngineInstallOptions] = None) -> None:
    """Installs engine packs (the runtimes the neural engines need: ``"cpu"``, ``"openvino"``,
    ``"cuda12-bundled"``, ``"rknn"``, ...; ``contracts/models/engines.json`` ``packs``) once per
    machine into the engines folder, as ``depz engines install`` does: downloads each pinned file
    (an interrupted download is resumed), checks its sha256 and size, and extracts it, under the
    folder's lock. Blocks; an installed pack is not downloaded again.

    ``progress(stage, done, total)``: the ``"download"`` stage, bytes of the current file; a true
    return cancels (``aborted``; the partial download stays, the next call resumes it).
    ``options``: :class:`EngineInstallOptions`.

    Errors (:class:`~depz_camera_sdk.DepzError`): ``invalid_argument`` (no pack, a name with a
    comma, a licence not accepted: details ``component``, ``licence``, ``url``), ``not_found`` (no
    pack of that name: details ``pack``, ``packs``; a system runtime missing), ``unsupported_platform``
    (the pack has no files for this host: details ``pack``, ``component``, ``platform``),
    ``download_failed`` (a file that is not the pinned one: details ``url``, ``size``,
    ``expected_size``, ``sha256``, ``expected_sha256``; the network: details ``url``,
    ``http_status``, ``error`` - an http(s) download that breaks on the way, with no answer, a cut,
    a 5xx, 408 or 429, is tried again from the bytes it kept after 2, 4, 8, 16 and 30 s, 6 tries in
    all, the last failure adding ``tries``, ``have``, ``size``, ``resume``), ``io_error`` (the folder), ``aborted``. Another
    install that holds the folder's lock (of this SDK or a native one) is waited for.

    After it, the engines are probed again in this process: a pack whose runtime this SDK loads
    from the folder (``rknn``) serves right away; the others' Python packages come from the pip
    extras (a new package needs a new process)."""
    names = _check_names(packs)
    with _progress.reporting(progress):
        fetcher = _Fetcher(options)
        with disk_errors(_NOT_CHANGED, fetcher.dir):
            fetcher.install(names)
    _reprobe()


def list_engine_packs(options: Optional[EngineInstallOptions] = None) -> dict:
    """Every engine pack of this SDK for this host, as ``depz engines list`` (the native
    ``depz_engines_list``'s JSON): ``{"engines_dir", "platform", "packs": [{"name", "engines",
    "offered" (the pack has files for this host), "installed", "download_size", "disk_size",
    "components": [{"name", "version", "source" ("download", "bundled", "system"), "installed",
    ...}]}]}``. Reads the folder only; no lock, no network. A ``bundled`` component ships with the
    native SDK's package (beside its plugins): the reference has none, so it is never installed
    here."""
    return _Fetcher(options).list()


def verify_engine_packs(options: Optional[EngineInstallOptions] = None) -> int:
    """Hashes every installed file again (``depz engines verify``) and returns how many were
    checked. A file that differs from what was installed, or is gone: ``io_error`` with details
    ``mismatched`` (``<component folder>/<file>``) and ``engines_dir``. Under the folder's lock
    (another install is waited for)."""
    fetcher = _Fetcher(options)
    with disk_errors("the engines folder cannot be read", fetcher.dir):
        return fetcher.verify()


def prune_engine_packs(options: Optional[EngineInstallOptions] = None) -> int:
    """Removes the installed components no SDK install references (``_refs/``: another SDK's
    reference keeps them) and the completed downloads (an unfinished one stays, to be resumed), as
    ``depz engines prune``; returns how many components were removed. Only when called; under the
    folder's lock (another install is waited for)."""
    fetcher = _Fetcher(options)
    with disk_errors(_NOT_CHANGED, fetcher.dir):
        n = fetcher.prune()
    _reprobe()
    return n


def install_engines_from(archive: str, progress: Optional[_progress.Progress] = None,
                         options: Optional[EngineInstallOptions] = None) -> None:
    """Installs the packs of an archive written by ``depz engines pack`` (a machine without a
    network): every file must be one this SDK pins for those packs on this host, anything else is
    refused before anything is installed. No network; blocks; the engines are probed again after."""
    if not isinstance(archive, (str, os.PathLike)) or not str(archive):
        raise DepzError(ErrorCode.INVALID_ARGUMENT, "archive is the path of a `depz engines pack` archive",
                        {"archive": str(archive)})
    path = Path(archive)
    if not path.is_file():
        raise DepzError(ErrorCode.NOT_FOUND, "no such archive", {"path": str(path)})
    with _progress.reporting(progress):
        fetcher = _Fetcher(options)
        with disk_errors(_NOT_CHANGED, fetcher.dir):
            fetcher.install_from(path)
    _reprobe()
