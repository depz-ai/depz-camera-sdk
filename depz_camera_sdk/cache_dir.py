"""SDK-wide cache directory.

The SDK and components built on it persist on-disk state across runs
under one root: downloaded models, the engines' compiled-model caches
(which turn a 30–60 s GPU compile into a <1 s load). Nothing about a
camera is kept here: a camera carries its calibration itself.

Resolution order for :func:`get_cache_dir`:

  1. :attr:`Settings.cache_dir` (:func:`configure`).
  2. The platform's per-user cache location (:func:`default_cache_dir`):

     - Linux:   ``$XDG_CACHE_HOME/depz``, else ``~/.cache/depz``
     - macOS:   ``~/Library/Caches/depz``
     - Windows: ``%LOCALAPPDATA%\\depz\\Cache``

The default never depends on the current working directory: the same
cache is found wherever a script is started from, and a read-only
working directory is not a problem.

Consumers subdivide the root by purpose:

    cache_root = get_cache_dir()
    models = cache_root / "models"
    openvino_cache = cache_root / "openvino"
"""

import os
import sys
from pathlib import Path
from typing import Mapping

from ._settings import current_settings, platform_environ

__all__ = ["get_cache_dir"]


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
