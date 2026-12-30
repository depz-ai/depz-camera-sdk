# SPDX-License-Identifier: Apache-2.0
"""Where the SDK keeps files: its cache directory, and its data directory.

The SDK and components built on it persist on-disk state across runs
under one root: downloaded models and the engines' compiled-model caches
(which turn a 30–60 s GPU compile into a <1 s load). All of it can
be had again: whoever empties the cache loses time only.

Resolution order for :func:`get_cache_dir`:

  1. :attr:`Settings.cache_dir` (:func:`configure`).
  2. The platform's per-user cache location (:func:`default_cache_dir`):

     - Linux:   ``$XDG_CACHE_HOME/depz``, else ``~/.cache/depz``
     - macOS:   ``~/Library/Caches/depz``
     - Windows: ``%LOCALAPPDATA%\\depz\\Cache``

The default never depends on the current working directory: the same
cache is found wherever a script is started from, and a read-only
working directory is not a problem.

What this computer keeps of the cameras is not in the cache but in the
data directory: ``calibrations/``, base calibrations that came from the
website or a camera's first pictures, which let a camera open without a
network (contracts/calibration-storage/FORMAT.md 5.5), and ``corrections/``,
the cameras' corrections; one of a camera that cannot take it may exist nowhere
else (6.6). :func:`data_dir` is :attr:`Settings.data_dir`, else

     - Linux:   ``$XDG_DATA_HOME/depz``, else ``~/.local/share/depz``
     - macOS:   ``~/Library/Application Support/depz``
     - Windows: ``%LOCALAPPDATA%\\depz``

Consumers subdivide the cache root by purpose:

    cache_root = get_cache_dir()
    models = cache_root / "models"
    openvino_cache = cache_root / "openvino"
"""

import logging
import os
import stat
import sys
import time
from pathlib import Path
from typing import Callable, Mapping

from ._settings import current_settings, platform_environ

__all__ = ["get_cache_dir"]

_LOG = logging.getLogger(__name__)


def _platform_cache_dir(platform: str, env: Mapping[str, str],
                        home: Path) -> Path:
    """Per-user cache root for ``platform`` (a ``sys.platform`` value).
    Pure — everything it depends on is passed in."""
    if platform == "darwin":
        return home / "Library" / "Caches" / "depz"
    if platform == "win32":
        local_app_data = env.get("LOCALAPPDATA")
        base = Path(local_app_data) if local_app_data else (
            home / "AppData" / "Local")
        return base / "depz" / "Cache"
    # Linux and everything else that follows the XDG base-directory
    # spec, which says a relative XDG_CACHE_HOME must be ignored.
    xdg = env.get("XDG_CACHE_HOME")
    base = Path(xdg) if xdg and os.path.isabs(xdg) else home / ".cache"
    return base / "depz"


def default_cache_dir() -> Path:
    """The per-user cache root of this platform (where the cache is when
    :attr:`Settings.cache_dir` is ``None``) — see the module docstring."""
    return _platform_cache_dir(sys.platform, platform_environ(), Path.home())


def get_cache_dir() -> Path:
    """Return the active SDK cache root (always an absolute path):
    :attr:`Settings.cache_dir` of :func:`current_settings`, else
    :func:`default_cache_dir`. The directory is not created here —
    whoever writes into it creates it."""
    chosen = current_settings().cache_dir
    return Path(os.path.abspath(chosen)) if chosen else default_cache_dir()


def _platform_data_dir(platform: str, env: Mapping[str, str],
                       home: Path) -> Path:
    """Per-user data root for ``platform``, as :func:`_platform_cache_dir`."""
    if platform == "darwin":
        return home / "Library" / "Application Support" / "depz"
    if platform == "win32":
        local_app_data = env.get("LOCALAPPDATA")
        base = Path(local_app_data) if local_app_data else (
            home / "AppData" / "Local")
        return base / "depz"
    xdg = env.get("XDG_DATA_HOME")
    base = Path(xdg) if xdg and os.path.isabs(xdg) else home / ".local" / "share"
    return base / "depz"


def data_dir() -> Path:
    """The SDK's data root (always an absolute path): :attr:`Settings.data_dir`
    of :func:`current_settings`, else this platform's per-user data folder.
    Not created here. :attr:`Settings.cache_dir` does not move it."""
    chosen = current_settings().data_dir
    return Path(os.path.abspath(chosen)) if chosen else \
        _platform_data_dir(sys.platform, platform_environ(), Path.home())


# What the SDK prepares and can make again (view tables, optimized graphs, plans) goes when nobody
# has used it for this long. Unused, not "of another version": two environments with different SDK
# versions may take turns on one cache, and a use renews the file's time.
UNUSED_S = 30 * 86400.0
_AT_ONCE = 16           # files per call: it follows a build and must not hold a start up


def _drop_unused(folder: Path, ours: Callable[[str], bool], companion: str = "") -> int:
    """Delete the files of ``folder`` whose name ``ours`` accepts and that were last used (their
    modification time) more than :data:`UNUSED_S` ago, the oldest first, with each its
    ``<name><companion>``. Files only, of this folder only; a link is neither deleted nor followed.
    Called after a new file was put there. Returns how many went; never raises."""
    dropped = 0
    try:
        st = os.lstat(folder)
        # (0x400: a reparse point, a Windows junction)
        if not stat.S_ISDIR(st.st_mode) or getattr(st, "st_file_attributes", 0) & 0x400:
            return 0
        before = time.time() - UNUSED_S
        old = []
        with os.scandir(folder) as entries:
            for e in entries:
                if ours(e.name) and e.is_file(follow_symlinks=False):
                    used = e.stat(follow_symlinks=False).st_mtime
                    if used < before:
                        old.append((used, e.name))
        for _used, name in sorted(old)[:_AT_ONCE]:
            try:
                os.unlink(folder / name)
                dropped += 1
                if companion:
                    os.unlink(folder / (name + companion))
            except FileNotFoundError:
                pass
            except OSError as e:            # in use (Windows), read-only: it stays
                _LOG.debug("not deleted: %s", e)
        if dropped:
            _LOG.info("%s: %d file(s) not used for 30 days deleted", folder, dropped)
    except Exception:
        _LOG.debug("clean-up of %s failed", folder, exc_info=True)
    return dropped
