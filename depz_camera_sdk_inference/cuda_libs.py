# SPDX-License-Identifier: Apache-2.0
"""What the CUDA 12 and CUDA 13 lines of ONNX Runtime's CUDA execution
provider need from the host: runtime library file names and where NVIDIA's
wheels put them.

Two lines are supported side by side, one per environment:

* **CUDA 12** — ``onnxruntime-gpu`` 1.19–1.26, the ``cuda12`` /
  ``cuda12-bundled`` extras. Runs on every GPU the CUDA EP supports.
* **CUDA 13** — ``onnxruntime-gpu`` 1.27+, the ``cuda13`` /
  ``cuda13-bundled`` extras (which install 1.28+: 1.27 puts two LightStereo
  nodes on the CPU). Turing-or-newer GPUs, driver 580+.

Which line an environment is on is decided by the installed onnxruntime
wheel alone — :func:`installed_cuda_major` reads it back, so nothing else
has to be configured or kept in sync.

The facts themselves are contract data: ``contracts/models/engines.json``'s
``cuda_lines``, which this module serves (from its generated copy
``_cuda_lines.py``) and from which the native SDK's onnx plugin table is
generated: a CUDA or cuDNN version bump is a contract edit and
``scripts/export_contracts.py``. The driver and GPU floors, which the native
SDK checks, are in the programs' table (``depz_camera_tools.cuda_lines``).
"""

from __future__ import annotations

__all__: list = []          # internal: the API is the package's __all__


import functools
import importlib.util
import re
from pathlib import Path
from typing import Optional

from ._cuda_lines import CUDA_LINES as _CONTRACT

# The tables below are contracts/models/engines.json's cuda_lines (its
# cuda_lines_about says what each holds), through the generated copy
# _cuda_lines.py; the native onnx plugin's table is generated from the
# same contract.
_LINES = sorted(_CONTRACT["lines"], key=lambda ln: ln["major"])

# CUDA majors with an extras pair, oldest first.
SUPPORTED_CUDA_MAJORS: tuple[int, ...] = tuple(ln["major"] for ln in _LINES)

# What "NVIDIA" means when nothing says otherwise: auto-detect installs it
# and it is the answer for an environment whose line cannot be read.
DEFAULT_CUDA_MAJOR: int = _CONTRACT["default"]

# The two libraries whose loadability answers "can the CUDA EP start
# here?" — cuBLAS-Lt is the first import the provider DLL fails on, and
# cuDNN is the piece a plain CUDA Toolkit install does not include.
# Both lines use cuDNN 9. Keyed by CUDA major, then the viewer's OS names.
CUDA_SYSTEM_PROBE_LIBS: dict[int, dict[str, tuple[str, ...]]] = {
    ln["major"]: {os_name: tuple(libs) for os_name, libs in ln["probe_libs"].items()}
    for ln in _LINES}

# First onnxruntime-gpu minor built against each CUDA major on PyPI, newest
# first — the fallback when the wheel's build info does not state its CUDA
# version.
_FIRST_ORT_MINOR: tuple[tuple[int, int], ...] = tuple(
    (ln["first_ort_minor"], ln["major"]) for ln in reversed(_LINES))


def _onnxruntime_dir() -> Optional[Path]:
    """Directory of the installed ``onnxruntime`` package, WITHOUT
    importing it (the import loads native code; on Windows that must not
    happen before the CUDA DLLs are pre-loaded)."""
    try:
        spec = importlib.util.find_spec("onnxruntime")
    except (ImportError, ValueError):
        return None
    if spec is None:
        return None
    if spec.origin:
        return Path(spec.origin).parent
    for loc in spec.submodule_search_locations or ():
        return Path(loc)
    return None


def parse_cuda_major(build_info: str) -> Optional[int]:
    """CUDA major from the text of onnxruntime's
    ``capi/build_and_package_info.py`` (``cuda_version = '12.8'``), or
    None for a wheel that is not a CUDA build."""
    m = re.search(r"""^cuda_version\s*=\s*['"](\d+)""", build_info, re.M)
    if m:
        return int(m.group(1))
    # No cuda_version line. Only onnxruntime-gpu is a CUDA build; derive
    # its line from the release number.
    if not re.search(r"""^package_name\s*=\s*['"]onnxruntime-gpu['"]""",
                     build_info, re.M):
        return None
    v = re.search(r"""^__version__\s*=\s*['"](\d+)\.(\d+)""", build_info, re.M)
    if not v or int(v.group(1)) != 1:
        return None
    for first_minor, major in _FIRST_ORT_MINOR:
        if int(v.group(2)) >= first_minor:
            return major
    return None


@functools.lru_cache(maxsize=1)
def installed_cuda_major() -> Optional[int]:
    """CUDA major the installed onnxruntime was built against (12 or 13),
    or None when no CUDA build of onnxruntime is installed."""
    pkg = _onnxruntime_dir()
    if pkg is None:
        return None
    try:
        text = (pkg / "capi" / "build_and_package_info.py").read_text(
            encoding="utf-8", errors="ignore")
    except OSError:
        return None
    return parse_cuda_major(text)


def cuda_major_or_default() -> int:
    """:func:`installed_cuda_major`, falling back to the default line —
    for callers that need *a* table row even on a non-CUDA install."""
    major = installed_cuda_major()
    return major if major in SUPPORTED_CUDA_MAJORS else DEFAULT_CUDA_MAJOR


def windows_bin_dirs(nvidia_root: Path, major: int) -> list[Path]:
    """Directories under one ``site-packages/nvidia`` that hold the DLLs
    of CUDA line ``major``.

    The two generations of NVIDIA wheels lay their DLLs out differently::

        CUDA 12   nvidia/<lib>/bin/                (cublas, cudnn, cufft, …)
        CUDA 13   nvidia/cu13/bin/x86_64/          (everything but cuDNN)
                  nvidia/cudnn/bin/                (cuDNN, unchanged)

    Only the line's own directories are returned, so an environment that
    still carries the other line's leftovers cannot pre-load the wrong
    cuBLAS."""
    if not nvidia_root.is_dir():
        return []
    own = nvidia_root / f"cu{major}"
    if own.is_dir():
        # Suffix-less generation: its own dir plus cuDNN's.
        dirs = [d for d in (own / "bin" / "x86_64", own / "bin") if d.is_dir()][:1]
        cudnn = nvidia_root / "cudnn" / "bin"
        if cudnn.is_dir():
            dirs.append(cudnn)
        return dirs
    # Per-library generation: nvidia/<lib>/bin, skipping any cuNN tree.
    return [lib_dir / "bin" for lib_dir in sorted(nvidia_root.iterdir())
            if not re.fullmatch(r"cu\d+", lib_dir.name)
            and (lib_dir / "bin").is_dir()]


def linux_lib_dirs(nvidia_root: Path, major: int) -> list[Path]:
    """Directories under one ``site-packages/nvidia`` that hold the shared
    libraries of CUDA line ``major`` on Linux - the layouts of
    :func:`windows_bin_dirs` with ``lib`` for ``bin``::

        CUDA 12   nvidia/<lib>/lib/                (cublas, cudnn, cufft, …)
        CUDA 13   nvidia/cu13/lib/                 (everything but cuDNN)
                  nvidia/cudnn/lib/                (cuDNN, unchanged)
    """
    if not nvidia_root.is_dir():
        return []
    own = nvidia_root / f"cu{major}"
    if own.is_dir():
        dirs = [own / "lib"] if (own / "lib").is_dir() else []
        cudnn = nvidia_root / "cudnn" / "lib"
        if cudnn.is_dir():
            dirs.append(cudnn)
        return dirs
    return [lib_dir / "lib" for lib_dir in sorted(nvidia_root.iterdir())
            if not re.fullmatch(r"cu\d+", lib_dir.name)
            and (lib_dir / "lib").is_dir()]


def nvidia_roots() -> list[Path]:
    """The ``nvidia`` folders of this environment (the namespace package of
    NVIDIA's runtime wheels: the ``-bundled`` extras), found without
    importing anything; ``[]`` without them."""
    try:
        spec = importlib.util.find_spec("nvidia")
    except (ImportError, ValueError):
        return []
    if spec is None or not spec.submodule_search_locations:
        return []
    return [Path(p) for p in spec.submodule_search_locations]


def wheel_lib_dirs(major: int, os_key: str) -> list[Path]:
    """The folders of CUDA line ``major``'s libraries in this environment's
    NVIDIA runtime wheels (``os_key``: "linux" or "windows"), each once."""
    pick = windows_bin_dirs if os_key == "windows" else linux_lib_dirs
    out: list[Path] = []
    for root in nvidia_roots():
        for d in pick(root, major):
            if d not in out:
                out.append(d)
    return out


def _os_key() -> Optional[str]:
    import sys
    if sys.platform == "win32":
        return "windows"
    if sys.platform.startswith("linux"):
        return "linux"
    return None


def _absolute_dir(entry: str, windows: bool) -> bool:
    """Whether a PATH entry names a folder by itself: Windows, a drive and its root
    (``C:\\``, ``C:/``) or a UNC share (``\\\\server\\share``); elsewhere, from ``/``.
    The native onnx plugin's rule (``cuda_lines.hpp``)."""
    if windows:
        return ((len(entry) >= 3 and entry[0].isascii() and entry[0].isalpha() and entry[1] == ":"
                 and entry[2] in "\\/") or entry[:2] in ("\\\\", "//"))
    return entry.startswith("/")


def path_search_dirs(path: str, sep: str, windows: bool) -> list[str]:
    """The folders of a PATH text the CUDA probe looks in, in order: its absolute
    entries (:func:`_absolute_dir`; surrounding double quotes dropped). An empty, ``.``
    or other relative entry names the current folder of whatever program the SDK is
    in, where anyone may have put a DLL: never searched."""
    out = []
    for entry in path.split(sep):
        entry = entry.strip(" \t")
        if len(entry) >= 2 and entry[0] == entry[-1] == '"':
            entry = entry[1:-1]
        if _absolute_dir(entry, windows):
            out.append(entry)
    return out


def missing_runtime_libs(major: Optional[int] = None) -> list[str]:
    """The :data:`CUDA_SYSTEM_PROBE_LIBS` of CUDA line ``major`` (default:
    the installed onnxruntime's) that this process cannot load — ``[]``
    when all load or there is nothing to check (no CUDA onnxruntime, an
    OS without CUDA).

    A library is there when it loads by name (Linux: the loader's search;
    Windows: the safe search - the program's folder, System32, the folders
    added for DLLs - or a copy a ``-bundled`` install already pre-loaded),
    on Windows from the first absolute PATH folder that holds it
    (:func:`path_search_dirs`: where NVIDIA's CUDA Toolkit puts its DLLs and
    a cuDNN install is put; never the current folder), or from this
    environment's NVIDIA runtime wheels by absolute path
    (:func:`wheel_lib_dirs`: the ``-bundled`` extras, whether or not
    anything pre-loaded them - the client SDK's base does not). What is
    left missing is a lean ``cudaNN`` install on a host without that CUDA
    line's cuBLAS / cuDNN — where onnxruntime 1.27+ still creates the CUDA
    session and fails only at the first convolution, with a message that
    does not say what to install. Loaded by name or from PATH, the
    provider's own load of that name then gets this module."""
    import ctypes
    import os

    major = major if major is not None else installed_cuda_major()
    os_key = _os_key()
    if major is None or os_key is None:
        return []
    # A full path's own folder first for its dependencies, then the safe search:
    # LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS.
    beside = 0x00000100 | 0x00001000

    def loads(name: str, **kw) -> bool:
        try:
            if os_key == "windows":
                ctypes.WinDLL(name, **kw)  # type: ignore[attr-defined]
            else:
                ctypes.CDLL(name)
        except OSError:
            return False
        return True

    def on_path(lib: str) -> bool:
        from ._settings import os_variable
        for d in path_search_dirs(os_variable("PATH"), os.pathsep, os.name == "nt"):
            if (Path(d) / lib).is_file():
                return loads(str(Path(d) / lib), winmode=beside)
        return False

    missing = []
    wheels: Optional[list[Path]] = None
    for lib in CUDA_SYSTEM_PROBE_LIBS.get(major, {}).get(os_key, ()):
        if loads(lib) or (os_key == "windows" and on_path(lib)):
            continue
        if wheels is None:
            wheels = wheel_lib_dirs(major, os_key)
        if not any((d / lib).is_file() and loads(str(d / lib)) for d in wheels):
            missing.append(lib)
    return missing
