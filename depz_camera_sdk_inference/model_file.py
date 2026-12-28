"""Model files: one file an inference variant needs, and how it gets
into the cache — slug → URL resolution, download with integrity checks,
the ``<file>.meta.json`` sidecar, zip-member extraction.

The HTTP transfer and the cross-process lock are in :mod:`._download`.
Re-exported by :mod:`.base` for code that imports from there."""

import hashlib
import json
import logging
import time
import urllib.error
import urllib.parse
import urllib.request
import zipfile
import zlib
from dataclasses import dataclass
from pathlib import Path
from typing import Callable, Optional

from depz_camera_sdk.errors import DepzError, ErrorCode

from ._download import (
    DEFAULT_TIMEOUT_S as _DOWNLOAD_TIMEOUT_S,
    HTTP_USER_AGENT as _HTTP_USER_AGENT,
    NO_CONNECTION,
    FileLock,
    disk_errors,
    download_error,
    http_download,
    no_connection,
    no_connection_message,
    remove_stale_parts,
    unique_temp_path,
)
from ._settings import current_inference_settings

__all__ = ["ModelFile"]


_LOGGER = logging.getLogger("depz_camera_sdk_inference.model_file")


# ───────────────────────── Slug → URL resolver ────────────────────────
# The catalog endpoint + per-process slug cache. ``ModelFile._resolve_url``
# reads/writes ``_slug_cache`` so a slug only round-trips once per
# session. Tests patch :data:`_SLUG_RESOLVER_URL` (or seed
# ``_slug_cache`` directly) to bypass the network. A mirror
# (``InferenceSettings.model_index``, DEPZ_MODEL_INDEX) replaces the resolver.


_SLUG_RESOLVER_URL = "https://depz.ai/api/public/get-model-file-link"


_slug_cache: dict[str, str] = {}


# The waits between the tries of one download (native: kModelRetryDelaysMs): a name lookup or a
# server that fails once must not cost a board its engine (build_inference takes the next one).
# Short: without a network, each engine's file is waited for so long.
_RETRY_DELAYS_S: "tuple[float, ...]" = (1.0, 3.0)


# Model grade/tag metadata lives inline next to each variant
# (``configurations["selector_meta"]`` of the catalog, contracts/models.json) and
# is read directly by the viewer's model selector — there is no metadata
# API. (Model *files* resolve via ``get-model-file-link`` above; grades do
# not.)

_NOT_WRITTEN = "a file of the model cache cannot be written"

# What zipfile raises for a damaged or unreadable member (not a disk error: OSError passes).
_DAMAGED_MEMBER = (zlib.error, EOFError, NotImplementedError, RuntimeError)


def _meta_path(target: Path) -> Path:
    """Sidecar written next to every file the SDK downloads."""
    return target.with_name(target.name + ".meta.json")


def _read_meta(target: Path) -> Optional[dict]:
    try:
        meta = json.loads(_meta_path(target).read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None
    return meta if isinstance(meta, dict) else None


def _write_meta(target: Path, *, size: int, sha256: str, slug: str) -> None:
    path = _meta_path(target)
    tmp = unique_temp_path(path)
    try:
        tmp.write_text(json.dumps(
            {"size": size, "sha256": sha256, "slug": slug}), encoding="utf-8")
        tmp.replace(path)
    except BaseException:
        tmp.unlink(missing_ok=True)
        raise


# Folders an earlier SDK left in a model's cache folder when a zipped
# download was killed: ``depz-archive-<random>/archive``.
_OLD_ARCHIVE_DIR_PREFIX = "depz-archive-"
_OLD_ARCHIVE_MIN_AGE_S = 3600.0


def _remove_stale_archive_dirs(folder: Path) -> None:
    """Delete the ``depz-archive-*`` leftovers of killed zipped downloads
    in ``folder``: only inside the SDK's own cache folder, only folders
    of that name holding nothing but their ``archive`` file untouched
    for an hour (no download of an older SDK is still writing it).
    Never raises."""
    import time
    try:
        from depz_camera_sdk.cache_dir import get_cache_dir
        root = get_cache_dir().resolve()
        here = folder.resolve()
        if here == root or root not in here.parents:
            return
        now = time.time()
        for d in here.glob(_OLD_ARCHIVE_DIR_PREFIX + "*"):
            if not d.is_dir() or d.is_symlink():
                continue
            inside = list(d.iterdir())
            if any(p.name != "archive" or not p.is_file() or p.is_symlink()
                   for p in inside):
                continue
            if any(now - p.stat().st_mtime < _OLD_ARCHIVE_MIN_AGE_S
                   for p in inside):
                continue
            for p in inside:
                p.unlink()
            d.rmdir()
            _LOGGER.info("removed a killed download's leftover %s", d)
    except Exception:
        _LOGGER.debug("stale archive cleanup failed in %s", folder,
                      exc_info=True)


# ──────────────────────────────── ModelFile ───────────────────────────


@dataclass(frozen=True, slots=True)
class ModelFile:
    """One file an :class:`InferenceVariant` needs at runtime.

    ``slug`` is the model-registry identifier; the SDK resolves it
    to a public download URL at fetch time via the catalog service.
    Slugs are stable — moving a model between mirrors / CDNs / buckets
    is a server-side edit, not a client-side code change.

    ``filename`` is the on-disk basename inside the variant cache
    directory. For archive downloads (``archive_member`` set), this
    is the *extracted* filename — the archive itself is discarded.

    ``sha256`` and ``size_bytes`` are optional declarations of what the
    stored file must be; both are verified when the file is downloaded
    (a mismatch fails the download and caches nothing). ``size_bytes``
    also gives the UI a progress total before the HTTP response is read.

    ``archive_member`` extracts a single file from an archive payload
    (zip currently supported). The resolved URL points at an archive,
    we open it in-memory / via tempfile, copy the named member into
    ``filename``, and discard the archive — variant cache stays small.
    ``archive_sha256``, when declared, is checked on the downloaded
    archive itself before anything is extracted (``sha256`` remains the
    extracted file's).
    """

    slug: str
    filename: str
    sha256: Optional[str] = None
    size_bytes: Optional[int] = None
    archive_member: Optional[str] = None
    archive_sha256: Optional[str] = None

    def is_cached(self, target: Path) -> bool:
        """True iff ``target`` is on disk and passes the cheap integrity
        checks. Read-only — never opens a socket, never hashes.

        Checked: the file exists; its size equals :attr:`size_bytes`
        (when declared); and, when the SDK's ``<file>.meta.json`` sidecar
        is present, the size equals the one recorded at download time
        and the sidecar was written for this same :attr:`slug`. A file
        without a sidecar (placed by hand, or cached by an older SDK) is
        accepted on the size check alone.

        sha256 is NOT recomputed here — it is verified once, at download
        time, before the file enters the cache."""
        try:
            st = target.stat()
        except OSError:
            return False
        if not target.is_file():
            return False
        if self.size_bytes is not None and st.st_size != self.size_bytes:
            return False
        meta = _read_meta(target)
        if meta is not None:
            if meta.get("size") != st.st_size:
                return False
            if meta.get("slug") not in (None, self.slug):
                return False
        return True

    def resolve(
            self,
            target: Path,
            download_progress_cb: "Optional[Callable[[int, int], None]]" = None,
    ) -> None:
        """Ensure the file is on disk at ``target``: no-op if
        :meth:`is_cached`, otherwise download it. Safe to call from
        several processes at once — one downloads, the others wait and
        then find the file cached."""
        if self.is_cached(target):
            return
        with FileLock(self._lock_path(target)):
            if self.is_cached(target):
                return      # another process fetched it while we waited
            self._download_locked(target, download_progress_cb,
                                  _DOWNLOAD_TIMEOUT_S)

    @staticmethod
    def _lock_path(target: Path) -> Path:
        return target.with_name(target.name + ".lock")

    def _resolve_url(self, *, timeout: float = 10.0) -> str:
        """Resolve :attr:`slug` to its public download URL via the SDK
        catalog service. Cached per process in :data:`_slug_cache`.
        With :attr:`InferenceSettings.model_index` set: ``<index>/<slug>``,
        nothing asked."""
        index = current_inference_settings().model_index
        if index:
            return f"{index.rstrip('/')}/{urllib.parse.quote(self.slug, safe='')}"
        cached = _slug_cache.get(self.slug)
        if cached is not None:
            return cached
        qs = urllib.parse.quote(self.slug, safe="")
        url = f"{_SLUG_RESOLVER_URL}?slug={qs}"
        req = urllib.request.Request(url, headers={"User-Agent": _HTTP_USER_AGENT})
        try:
            with urllib.request.urlopen(req, timeout=timeout) as resp:
                body = json.loads(resp.read().decode("utf-8"))
        except urllib.error.HTTPError as e:
            raise download_error(
                f"failed to resolve slug {self.slug!r}: "
                f"HTTP {e.code} {e.reason}", status=e.code) from e
        except Exception as e:
            if no_connection(e):
                raise download_error(no_connection_message(url)) from e
            raise download_error(
                f"failed to resolve slug {self.slug!r}: {e}") from e
        link = body.get("link") if isinstance(body, dict) else None
        if not isinstance(link, str) or not link:
            raise download_error(
                f"failed to resolve slug {self.slug!r}: no link in {body!r}")
        _slug_cache[self.slug] = link
        return link

    def download(
            self,
            target: Path,
            download_progress_cb: "Optional[Callable[[int, int], None]]" = None,
            *,
            timeout: float = _DOWNLOAD_TIMEOUT_S,
    ) -> None:
        """Fetch the file and land it at ``target`` atomically, replacing
        whatever is there. Direct download by default; archive-extract
        flow when :attr:`archive_member` is set.

        The stored file is verified against :attr:`size_bytes` and
        :attr:`sha256` (when declared) and, for direct downloads,
        against the server's Content-Length; on any mismatch nothing is
        cached and :class:`DownloadError` (a ``RuntimeError``, code
        ``download_failed``) is raised — as for a slug that does not
        resolve or a failed transfer. ``timeout`` bounds each
        connect / read, not the whole transfer. Concurrent downloads of
        the same target — other threads or other processes — are
        serialized by a lock file next to it."""
        with FileLock(self._lock_path(target)):
            self._download_locked(target, download_progress_cb, timeout)

    def _download_locked(
            self, target: Path,
            progress_cb: "Optional[Callable[[int, int], None]]",
            timeout: float) -> None:
        remove_stale_parts(target)
        _remove_stale_archive_dirs(target.parent)
        tmp = unique_temp_path(target)
        # The archive is a <target>.<random>.part file too: what a killed
        # download leaves is removed by remove_stale_parts next time.
        arch_path = unique_temp_path(target) if self.archive_member else None
        try:
            if arch_path is None:
                size, digest = self._fetch(tmp, progress_cb, timeout)
            else:
                _, arch_digest = self._fetch(arch_path, progress_cb, timeout)
                if (self.archive_sha256 is not None
                        and arch_digest != self.archive_sha256):
                    raise download_error(
                        f"archive sha256 mismatch for slug {self.slug!r}: "
                        f"expected {self.archive_sha256}, got {arch_digest}")
                try:
                    with disk_errors(_NOT_WRITTEN, target):
                        size, digest = self._extract_member(arch_path, tmp)
                except DepzError:
                    raise                               # no such member: already download_failed
                except zipfile.BadZipFile as e:
                    raise download_error(
                        f"archive for slug {self.slug!r} is not a "
                        f"readable ZIP: {e}") from e
                except _DAMAGED_MEMBER as e:
                    # A stream damaged at the same length (no archive_sha256
                    # declared to catch it first): zlib.error, EOFError (cut
                    # short), NotImplementedError (an unknown method),
                    # RuntimeError (encrypted). Native: zip_extract_member.
                    raise download_error(
                        f"archive for slug {self.slug!r}: the member "
                        f"{self.archive_member!r} cannot be extracted "
                        f"({type(e).__name__}: {e})") from e
                arch_path.unlink(missing_ok=True)
            if self.size_bytes is not None and size != self.size_bytes:
                raise download_error(
                    f"size mismatch for slug {self.slug!r}: expected "
                    f"{self.size_bytes} bytes, got {size}")
            if self.sha256 is not None and digest != self.sha256:
                raise download_error(
                    f"sha256 mismatch for slug {self.slug!r}: "
                    f"expected {self.sha256}, got {digest}")
            # Drop the old sidecar first: if the process dies between the
            # two replaces, the new file is merely "no sidecar" (accepted
            # on size) rather than contradicted by a stale one.
            with disk_errors(_NOT_WRITTEN, target):
                _meta_path(target).unlink(missing_ok=True)
                tmp.replace(target)
                _write_meta(target, size=size, sha256=digest, slug=self.slug)
        finally:
            tmp.unlink(missing_ok=True)
            if arch_path is not None:
                arch_path.unlink(missing_ok=True)

    def _fetch(self, dest: Path,
               progress_cb: "Optional[Callable[[int, int], None]]",
               timeout: float) -> tuple[int, str]:
        """:meth:`_fetch_once`, tried again after each of :data:`_RETRY_DELAYS_S` when it broke
        on the way: no answer, a cut, a 5xx, 408 or 429 (another 4xx is the answer)."""
        for delay in _RETRY_DELAYS_S:
            try:
                return self._fetch_once(dest, progress_cb, timeout)
            except DepzError as e:
                status = e.details.get("status")
                if e.code is not ErrorCode.DOWNLOAD_FAILED or (
                        status is not None and status < 500 and status not in (408, 429)):
                    raise
                _LOGGER.info("%s: trying again in %g s", e.message, delay)
            time.sleep(delay)
        return self._fetch_once(dest, progress_cb, timeout)

    def _fetch_once(self, dest: Path,
                    progress_cb: "Optional[Callable[[int, int], None]]",
                    timeout: float) -> tuple[int, str]:
        """Resolve the slug and stream the payload into ``dest``;
        returns ``(size, sha256)`` of what was written. A link taken
        from the per-process cache that answers 403/404 (expired signed
        URL, file moved) is re-resolved once."""
        link_was_cached = self.slug in _slug_cache
        url = self._resolve_url()
        # Without the query: a signed link's signature does not belong in a
        # log file (the viewer's diagnostics upload sends the logs).
        _LOGGER.info("downloading %s (slug=%s) → %s", url.split("?", 1)[0], self.slug, dest)
        try:
            try:
                return http_download(
                    url, dest, progress_cb=progress_cb,
                    expected_size=self.size_bytes, timeout=timeout)
            except DepzError as e:
                status = e.details.get("status")
                if not (e.code is ErrorCode.DOWNLOAD_FAILED and link_was_cached
                        and status in (403, 404)):
                    raise
                _LOGGER.info(
                    "cached link for slug %s answered HTTP %s — resolving "
                    "it again", self.slug, status)
                _slug_cache.pop(self.slug, None)
                url = self._resolve_url()
                return http_download(
                    url, dest, progress_cb=progress_cb,
                    expected_size=self.size_bytes, timeout=timeout)
        except DepzError as e:
            if e.code is not ErrorCode.DOWNLOAD_FAILED:
                raise
            if e.message.startswith(NO_CONNECTION):
                raise                   # said as it is: the request names the model
            raise download_error(
                f"download of slug {self.slug!r} failed: {e}",
                status=e.details.get("status")) from e

    def _extract_member(self, archive: Path, dest: Path) -> tuple[int, str]:
        """Copy :attr:`archive_member` out of the zip at ``archive`` into
        ``dest``; returns ``(size, sha256)`` of the extracted file. The
        member is matched by full path first, then by basename."""
        member = self.archive_member
        with zipfile.ZipFile(archive) as zf:
            try:
                info = zf.getinfo(member)
            except KeyError:
                info = next(
                    (i for i in zf.infolist()
                     if Path(i.filename).name == member),
                    None)
                if info is None:
                    raise download_error(
                        f"archive for slug {self.slug!r} has no member "
                        f"{member!r}; available: "
                        f"{[i.filename for i in zf.infolist() if not i.is_dir()]}"
                    ) from None
            digest = hashlib.sha256()
            size = 0
            with zf.open(info) as src, dest.open("wb") as dst:
                for chunk in iter(lambda: src.read(1 << 20), b""):
                    dst.write(chunk)
                    digest.update(chunk)
                    size += len(chunk)
        return size, digest.hexdigest()
