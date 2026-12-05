"""What the CUDA 12 and CUDA 13 lines of ONNX Runtime's CUDA execution
provider need from the host: runtime library file names, where NVIDIA's
wheels put them, and the driver / GPU floors.

Two lines are supported side by side, one per environment:

* **CUDA 12** — ``onnxruntime-gpu`` 1.19–1.26, the ``cuda12`` /
  ``cuda12-bundled`` extras. Runs on every GPU the CUDA EP supports.
* **CUDA 13** — ``onnxruntime-gpu`` 1.27+, the ``cuda13`` /
  ``cuda13-bundled`` extras. Turing-or-newer GPUs, driver 580+.

Which line an environment is on is decided by the installed onnxruntime
wheel alone — :func:`installed_cuda_major` reads it back, so nothing else
has to be configured or kept in sync.

The facts themselves are contract data: ``contracts/models/engines.json``'s
``cuda_lines``, which this module serves (from its generated copy
``_cuda_lines.py``) and from which the native SDK's onnx plugin table is
generated. Installed code reads them from here: the SDK's Windows DLL
pre-load (:mod:`.windows`), the viewer's "is a system CUDA runtime
present?" probe and its driver-trouble checks, so a CUDA or cuDNN version
bump is a contract edit and ``scripts/export_contracts.py``.

``installer/bootstrap_core.py`` carries its own copy of the probe-library
and driver-floor tables — it runs before the SDK is installed and cannot
import this module. Tests keep the copies equal.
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

# Everything the CUDA EP needs on Windows, in the order it must be
# loaded (the contract names the NVIDIA wheel each comes from).
#
# nvJitLink must load before cuBLAS — cuBLAS imports it. Note the wheel
# ships it as `nvJitLink_1X0_0.dll` (not the `*64_1X` soversion naming the
# other libs use), so load it by that exact name first; otherwise cuBLAS's
# transitive dependency resolution can miss it and the whole CUDA EP fails
# with a misleading "cublasLt64_1X.dll missing".
#
# The library versions inside one toolkit are NOT all the toolkit's major:
# cuFFT is 11 in CUDA 12 and 12 in CUDA 13, cuRAND is 10 in both.
CUDA_WINDOWS_PRELOAD_DLLS: dict[int, tuple[str, ...]] = {
    ln["major"]: tuple(dll for dll, _wheel in ln["windows_preload"]) for ln in _LINES}

# Oldest NVIDIA driver each line's runtime accepts, as (major, minor).
# CUDA 12: the 12.0 GA floors. CUDA 13: NVIDIA documents ">= 580" for the
# whole 13.x family and 580.65.06 as the Linux driver of 13.0 GA; it
# publishes no separate Windows number, so the branch start is the floor.
CUDA_MIN_DRIVER: dict[int, dict[str, tuple[int, int]]] = {
    ln["major"]: {os_name: (int(v[0]), int(v[1])) for os_name, v in ln["min_driver"].items()}
    for ln in _LINES}

# Oldest GPU compute capability each line runs on. CUDA 13 removed library
# support for Maxwell (5.x), Pascal (6.x) and Volta (7.0): Turing (7.5) is
# the floor. The CUDA 12 figure is the ORT CUDA EP's own floor (Pascal).
CUDA_MIN_COMPUTE_CAPABILITY: dict[int, tuple[int, int]] = {
    ln["major"]: (int(ln["min_compute_capability"][0]), int(ln["min_compute_capability"][1]))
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


def suffixless_wheel_majors(nvidia_root: Path) -> list[int]:
    """CUDA majors whose suffix-less runtime wheels (the ``nvidia/cuNN/``
    layout NVIDIA introduced with CUDA 13) are present under one
    ``site-packages/nvidia``, ascending."""
    if not nvidia_root.is_dir():
        return []
    found = []
    for d in nvidia_root.iterdir():
        m = re.fullmatch(r"cu(\d+)", d.name)
        if m and d.is_dir():
            found.append(int(m.group(1)))
    return sorted(found)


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


def missing_runtime_libs(major: Optional[int] = None) -> list[str]:
    """The :data:`CUDA_SYSTEM_PROBE_LIBS` of CUDA line ``major`` (default:
    the installed onnxruntime's) that this process cannot load — ``[]``
    when all load or there is nothing to check (no CUDA onnxruntime, an
    OS without CUDA).

    A library is there when it loads by name (a system CUDA Toolkit / cuDNN,
    or a copy a ``-bundled`` install already pre-loaded), or from this
    environment's NVIDIA runtime wheels by absolute path
    (:func:`wheel_lib_dirs`: the ``-bundled`` extras, whether or not
    anything pre-loaded them - the client SDK's base does not). What is
    left missing is a lean ``cudaNN`` install on a host without that CUDA
    line's cuBLAS / cuDNN — where onnxruntime 1.27+ still creates the CUDA
    session and fails only at the first convolution, with a message that
    does not say what to install."""
    import ctypes

    major = major if major is not None else installed_cuda_major()
    os_key = _os_key()
    if major is None or os_key is None:
        return []
    def loads(name: str, **kw) -> bool:
        try:
            if os_key == "windows":
                ctypes.WinDLL(name, **kw)  # type: ignore[attr-defined]
            else:
                ctypes.CDLL(name)
        except OSError:
            return False
        return True

    missing = []
    wheels: Optional[list[Path]] = None
    for lib in CUDA_SYSTEM_PROBE_LIBS.get(major, {}).get(os_key, ()):
        # winmode=0: also search PATH, where the CUDA Toolkit and cuDNN
        # installers put their DLLs (ctypes' default skips it).
        if loads(lib, winmode=0):
            continue
        if wheels is None:
            wheels = wheel_lib_dirs(major, os_key)
        if not any((d / lib).is_file() and loads(str(d / lib)) for d in wheels):
            missing.append(lib)
    return missing
