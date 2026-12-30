# SPDX-License-Identifier: Apache-2.0
"""Model files: one file an inference variant needs (the reference's
``depz_camera_sdk_inference.model_file.ModelFile``: the same fields and the same cache
check).

How the binding differs: a catalog model's files are downloaded by the native library
(:func:`~depz_camera_sdk_inference.download_model`, ``depz_model_download``), so
:meth:`ModelFile.resolve` and :meth:`ModelFile.download` of a program's own model's file
raise ``not_implemented`` (the C ABI downloads catalog slugs only); a program places
its own files in the variant's cache folder itself."""

import json
from dataclasses import dataclass
from pathlib import Path
from typing import Callable, Optional

from depz_camera_sdk.errors import DepzError, ErrorCode

__all__ = ["ModelFile"]

_DOWNLOAD_TIMEOUT_S = 30.0       # the reference's _download.DEFAULT_TIMEOUT_S


def _meta_path(target: Path) -> Path:
    """Sidecar written next to every file the SDK downloads."""
    return target.with_name(target.name + ".meta.json")


def _read_meta(target: Path) -> Optional[dict]:
    try:
        meta = json.loads(_meta_path(target).read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None
    return meta if isinstance(meta, dict) else None



def _not_in_the_c_abi(what: str, slug: str) -> DepzError:
    return DepzError(ErrorCode.NOT_IMPLEMENTED,
                     f"{what}: the native library downloads the catalog's model files only",
                     {"function": what, "slug": slug})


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
        """Make sure the file is on disk at ``target``: nothing to do when :meth:`is_cached`.
        The SDK does not download a program's own model file: one that is not there raises
        :class:`~depz_camera_sdk.DepzError` (``not_implemented``); put the file there first. The files of the
        catalog's models are fetched by :func:`~depz_camera_sdk_inference.download_model` and
        :func:`~depz_camera_sdk_inference.build_inference`."""
        if self.is_cached(target):
            return
        raise _not_in_the_c_abi("ModelFile.resolve", self.slug)

    def download(
            self,
            target: Path,
            download_progress_cb: "Optional[Callable[[int, int], None]]" = None,
            *,
            timeout: float = _DOWNLOAD_TIMEOUT_S,
    ) -> None:
        """Raises :class:`~depz_camera_sdk.DepzError` (``not_implemented``): the SDK downloads the
        files of the catalog's models only (:func:`~depz_camera_sdk_inference.download_model`), not a
        program's own."""
        raise _not_in_the_c_abi("ModelFile.download", self.slug)
