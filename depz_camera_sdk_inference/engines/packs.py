# SPDX-License-Identifier: Apache-2.0
"""Engine packs (the reference's ``engines.packs``) over ``depz_engines_install`` /
``depz_engines_install_from`` / ``_list`` / ``_verify`` / ``_prune``: the vendor runtimes, installed once per machine into the shared
engines folder every DEPZ SDK searches."""
from __future__ import annotations

__all__ = ["EngineInstallOptions", "install_engines", "install_engines_from", "list_engine_packs",
           "prune_engine_packs", "verify_engine_packs"]

import json
import os
from dataclasses import dataclass, field
from typing import Optional, Sequence

from depz_camera_sdk import progress as _progress
from depz_camera_sdk.errors import DepzError, ErrorCode

from depz_camera_sdk import _context, _native_errors

from .. import _native


def _engines_folder_packs() -> "frozenset[str]":
    """The packs whose engines' runtime is a library loaded from the engines folder
    (``engines.json`` ``python_runtimes`` with a ``library``: RKNN2): no pip extra installs
    them, :func:`install_engines` does (the reference's ``install_command``)."""
    from .._model_base import ENGINES
    kinds = {k for k, r in ENGINES["python_runtimes"].items() if "library" in r}

    def of_kind(engine: str) -> bool:
        return any(engine == k or engine.startswith(k + "-") for k in kinds)

    return frozenset(p for p, route in ENGINES["install_routes"].items()
                     if route["engines"] and all(of_kind(e) for e in route["engines"]))


_native_errors._set_engines_folder_packs(_engines_folder_packs())


@dataclass(frozen=True)
class EngineInstallOptions:
    r"""Where and how :func:`install_engines` installs (the C ABI's ``depz_engines_options_t``).

    ``engines_dir``: the engines folder; None: the shared one every DEPZ SDK searches
    (``$XDG_DATA_HOME/depz/engines`` or ``~/.local/share/depz/engines``;
    ``~/Library/Application Support/depz/engines``; ``%LOCALAPPDATA%\depz\engines``).
    ``index_mirror``: a base URL (``https://``, ``http://``, ``file://``) or a folder serving the
    pinned files by their names (still checked against the pinned sha256 and size); None:
    :attr:`InferenceSettings.engine_index` (``DEPZ_ENGINE_INDEX``), else the files' own URLs. ``accept_licenses``: the licences accepted,
    such as ``"nvidia"`` (the cuda and tensorrt packs) or ``"rockchip"``: a pack whose licence is
    not accepted is refused before any download."""
    engines_dir: Optional[str] = None
    index_mirror: Optional[str] = None
    accept_licenses: Sequence[str] = field(default_factory=tuple)


def _options(options: Optional[EngineInstallOptions]) -> "tuple[Optional[str], Optional[str], Optional[str]]":
    o = options or EngineInstallOptions()
    licences = o.accept_licenses
    if isinstance(licences, str):
        licences = [licences]
    joined = ",".join(x.strip() for x in licences if x and x.strip())
    from .._settings import current_inference_settings
    mirror = o.index_mirror or current_inference_settings().engine_index      # None: the library's own
    return o.engines_dir, mirror, joined or None


def install_engines(packs: Sequence[str], progress: Optional[_progress.Progress] = None,
                    options: Optional[EngineInstallOptions] = None) -> None:
    """Installs engine packs (the runtimes the neural engines need: ``"cpu"``, ``"openvino"``,
    ``"cuda12-bundled"``, ``"rknn"``, ...; ``contracts/models/engines.json`` ``packs``) once per
    machine into the engines folder, as ``depz engines install`` does: downloads each pinned file
    (an interrupted download is resumed), checks its sha256 and size, and extracts it, under the
    folder's lock. Blocks; an installed pack is not downloaded again.

    ``progress(event)``: the step ``"engines"``, which of how many files, its bytes; a true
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
    if isinstance(packs, str) or not isinstance(packs, (list, tuple)):
        raise DepzError(ErrorCode.INVALID_ARGUMENT, "packs is a list of pack names",
                        {"packs": packs if isinstance(packs, str) else type(packs).__name__})
    for p in packs:
        if not isinstance(p, str) or not p.strip() or "," in p:
            raise DepzError(ErrorCode.INVALID_ARGUMENT, "a pack name is empty or holds a comma", {"pack": p})
    if not packs:
        raise DepzError(ErrorCode.INVALID_ARGUMENT, "name at least one pack", {"packs": []})
    engines_dir, mirror, licences = _options(options)
    with _progress.reporting(progress):
        _native.engines_install(_context.address(), engines_dir, mirror, licences, ",".join(p.strip() for p in packs), None,
                                _context.tell)


def install_engines_from(archive: str, progress: Optional[_progress.Progress] = None,
                         options: Optional[EngineInstallOptions] = None) -> None:
    """Installs the packs of an archive written by ``depz engines pack`` (a machine without a
    network): every file must be one this SDK pins for those packs on this host, anything else is
    refused before anything is installed. No network; blocks; the engines are probed again after."""
    if not isinstance(archive, (str, os.PathLike)) or not str(archive):
        raise DepzError(ErrorCode.INVALID_ARGUMENT, "archive is the path of a `depz engines pack` archive",
                        {"archive": str(archive)})
    if not os.path.isfile(archive):
        raise DepzError(ErrorCode.NOT_FOUND, "no such archive", {"path": str(archive)})
    engines_dir, mirror, licences = _options(options)
    with _progress.reporting(progress):
        _native.engines_install(_context.address(), engines_dir, mirror, licences, None, os.fspath(archive),
                                _context.tell)


def _engines_dir(options: Optional[EngineInstallOptions]) -> Optional[str]:
    return (options or EngineInstallOptions()).engines_dir


def list_engine_packs(options: Optional[EngineInstallOptions] = None) -> dict:
    """Every engine pack of this SDK for this host, as ``depz engines list`` (the native
    ``depz_engines_list``'s JSON): ``{"engines_dir", "platform", "packs": [{"name", "engines",
    "offered" (the pack has files for this host), "installed", "download_size", "disk_size",
    "components": [{"name", "version", "source" ("download", "bundled", "system"), "installed",
    ...}]}]}``. Reads the folder only; no lock, no network."""
    return json.loads(_native.engines_list(_engines_dir(options)))


def verify_engine_packs(options: Optional[EngineInstallOptions] = None) -> int:
    """Hashes every installed file again (``depz engines verify``) and returns how many were
    checked. A file that differs from what was installed, or is gone: ``io_error`` with details
    ``mismatched`` (``<component folder>/<file>``) and ``engines_dir``. Under the folder's lock
    (another install is waited for)."""
    return _native.engines_verify(_engines_dir(options))


def prune_engine_packs(options: Optional[EngineInstallOptions] = None) -> int:
    """Removes the installed components no SDK install references (``_refs/``: another SDK's
    reference keeps them) and the completed downloads (an unfinished one stays, to be resumed), as
    ``depz engines prune``; returns how many components were removed. Only when called; under the
    folder's lock (another install is waited for)."""
    return _native.engines_prune(_engines_dir(options))
