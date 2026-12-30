# SPDX-License-Identifier: Apache-2.0
"""What the CUDA 12 and CUDA 13 lines of ONNX Runtime's CUDA execution
provider need from the host: runtime library file names, where NVIDIA's
wheels put them, and the driver / GPU floors.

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
generated. Installed code reads them from here: the SDK's Windows DLL
pre-load (``cuda_runtime``), the viewer's "is a system CUDA runtime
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


def driver_library() -> str:
    """The NVIDIA driver's library this OS loads CUDA through."""
    import sys
    return "nvcuda.dll" if sys.platform == "win32" else "libcuda.so.1"


@functools.lru_cache(maxsize=1)
def driver_cuda_version() -> int:
    """The CUDA version the NVIDIA driver supports (cuDriverGetVersion: 12080 = CUDA 12.8; no
    GPU is initialised), 0 when the driver does not load or answer. Asked once per process:
    installing or updating a driver takes a new one. (The native loader asks on every
    describe; the library stays loaded either way, so the two agree except after a driver
    install inside a running process.)"""
    import ctypes
    import sys
    try:
        lib = ctypes.WinDLL(driver_library()) if sys.platform == "win32" else ctypes.CDLL(driver_library())  # type: ignore[attr-defined]
        version = ctypes.c_int(0)
        if lib.cuDriverGetVersion(ctypes.byref(version)) == 0 and version.value > 0:
            return int(version.value)
    except (OSError, AttributeError):
        pass
    return 0


def driver_refusal() -> Optional[str]:
    """Why CUDA cannot run on this host for want of the NVIDIA driver (the native onnx and
    tensorrt plugins' words: ``"no NVIDIA driver: libcuda.so.1 does not load"``), or None when
    it loads and reports a CUDA version."""
    return None if driver_cuda_version() > 0 else f"no NVIDIA driver: {driver_library()} does not load"


def min_driver_text(major: int) -> str:
    """The oldest driver of CUDA line ``major`` on this OS as the engines print it ("580.65"),
    "" for a line the table lacks."""
    import sys
    v = CUDA_MIN_DRIVER.get(major, {}).get("windows" if sys.platform == "win32" else "linux")
    return f"{v[0]}.{v[1]:02d}" if v else ""


def driver_line_refusal(major: int) -> Optional[str]:
    """Why the NVIDIA driver cannot run CUDA line ``major`` (older than the line: driver 575 =
    CUDA 12.9 under a CUDA 13 build), the native plugins' words: ``"the NVIDIA driver supports
    CUDA 12.9; CUDA 13 needs driver 580.65 or newer"``; None when it can or no driver answers
    (:func:`driver_refusal` says that)."""
    v = driver_cuda_version()
    if v <= 0 or v // 1000 >= major:
        return None
    m = min_driver_text(major)
    return (f"the NVIDIA driver supports CUDA {v // 1000}.{v % 1000 // 10}; CUDA {major} "
            + (f"needs driver {m} or newer" if m else "needs a newer driver"))


def tensorrt_refusal(cuda_line: Optional[int]) -> Optional[str]:
    """Why TensorRT of CUDA line ``cuda_line`` (None: the default line, JetPack's system
    TensorRT) cannot run here: no driver, or a driver older than the line; the native
    tensorrt plugin's words (rules.hpp cuda_driver_refusal), a non-default line adding the
    default line's pack, which runs on that driver. None when it can."""
    why = driver_refusal()
    line = cuda_line or DEFAULT_CUDA_MAJOR
    if why is None and (why := driver_line_refusal(line)) is not None and line != DEFAULT_CUDA_MAJOR:
        pack = f"tensorrt{DEFAULT_CUDA_MAJOR}"
        why += f": install the {pack} pack (depz engines install {pack}) or update the driver"
    return why


def cuda_refusal() -> Optional[str]:
    """Why ONNX Runtime's CUDA (and TensorRT) provider cannot run here though it is in the
    build, in the order the native onnx plugin checks (cuda_usable): no driver; a driver
    older than the installed build's CUDA line. None when it can. The engine's build asks it
    of the driver (onnx-cuda then checks the line's runtime libraries,
    :func:`missing_runtime_message`); describe_engines says the same from files
    (:func:`installed_cuda_refusal`)."""
    why = driver_refusal()
    major = installed_cuda_major()
    if why is None and major:
        why = driver_line_refusal(major)
    return why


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


def unlisted_install_dirs(major: int, missing: "list[str]", program_files: Optional[str] = None,
                          path: Optional[str] = None) -> list[Path]:
    """Windows: the folders of NVIDIA's CUDA ``major`` Toolkit and cuDNN 9 installers
    that hold one of ``missing`` but are not among ``path``'s searched folders
    (:func:`path_search_dirs`; default: PATH as the package was imported with it,
    :func:`._settings.os_variable`) - an install
    the libraries' search does not see (cuDNN's installer adds no folder to PATH).
    The installers' places under ``program_files`` (default: ProgramW6432, else
    ProgramFiles): ``NVIDIA GPU Computing Toolkit\\CUDA\\v<major>.*\\bin[\\x64]``
    and ``NVIDIA\\CUDNN\\v9.*\\bin\\<major>.*[\\x64]``; sorted by their text.
    ``[]`` elsewhere or when nothing is found. The native onnx plugin looks in the
    same places (``cuda_lines.hpp``)."""
    import os
    import sys
    if sys.platform != "win32" or not missing:
        return []
    from ._settings import os_variable
    pf = program_files or os_variable("ProgramW6432") or os_variable("ProgramFiles")
    if not pf:
        return []
    root = Path(pf)
    patterns = (f"NVIDIA GPU Computing Toolkit/CUDA/v{major}.*/bin",
                f"NVIDIA GPU Computing Toolkit/CUDA/v{major}.*/bin/x64",
                f"NVIDIA/CUDNN/v9.*/bin/{major}.*",
                f"NVIDIA/CUDNN/v9.*/bin/{major}.*/x64")
    listed = {os.path.normcase(os.path.normpath(d))
              for d in path_search_dirs(os_variable("PATH") if path is None else path, os.pathsep,
                                        os.name == "nt")}
    found = {d for pat in patterns for d in root.glob(pat)
             if d.is_dir() and any((d / lib).is_file() for lib in missing)
             and os.path.normcase(os.path.normpath(str(d))) not in listed}
    return sorted(found, key=str)


def missing_runtime_message(major: int, missing: "list[str]", os_key: str, install: str,
                            unlisted: "list[Path]") -> str:
    """The unavailable reason of onnx-cuda when :func:`missing_runtime_libs` names
    ``missing``: what is missing, the engine pack that brings them (``install``, each
    language's way: the reference's pip extra, the native ``depz engines install``),
    NVIDIA's own installers as the other way, and the installed folders the search
    does not see (:func:`unlisted_install_dirs`). The native onnx plugin says the same."""
    where = ("DLL folders on PATH" if os_key == "windows"
             else "library folders on the loader's path (ldconfig or LD_LIBRARY_PATH)")
    text = (f"CUDA {major} runtime libraries not loadable: {', '.join(missing)}; install them with "
            f"{install}, or install NVIDIA's CUDA {major} Toolkit and cuDNN 9 for CUDA {major} "
            f"with their {where}")
    if unlisted:
        text += f" (installed but not on PATH: {'; '.join(str(d) for d in unlisted)})"
    return text


# ---- the installed level: files only ----------------------------------------------------
#
# describe_engines reads files and loads nothing (no NVIDIA driver, no CUDA library: the
# native loader's rule, parity_engines_cuda "describe maps no vendor library"). The build's
# checks above load the driver and ask it; these find the same libraries as files where the
# loader would (Linux: LD_LIBRARY_PATH, /etc/ld.so.cache, the default folders; Windows: the
# DLL search of the build that loads them) and read the driver's version from files. A version
# no file gives (a Jetson, WSL: no /proc/driver/nvidia, a libcuda.so.1 without a version in its
# name) never refuses here: the build then refuses with the driver's own answer.

_LD_CACHE_MAGIC = b"glibc-ld.so.cache1.1"


def _root(root: Optional[Path]) -> Path:
    return Path("/") if root is None else Path(root)


def _under(root: Path, path: str) -> Path:
    return root / path.lstrip("/")


def ld_cache_paths(name: str, root: Optional[Path] = None) -> list[str]:
    """The paths ``/etc/ld.so.cache`` gives for the library ``name`` (glibc's
    ``glibc-ld.so.cache1.1`` format, alone or after the old ``ld.so-1.7.0`` table; its string
    offsets count from the new header), in the cache's order; ``[]`` when the cache is not
    there or cannot be read. Never raises."""
    import struct
    try:
        data = _under(_root(root), "/etc/ld.so.cache").read_bytes()
    except OSError:
        return []
    base = data.find(_LD_CACHE_MAGIC)
    if base < 0 or len(data) < base + 48:
        return []

    def string(off: int) -> bytes:
        at = base + off
        end = data.find(b"\0", at)
        return data[at:end] if 0 <= at < len(data) and end >= 0 else b""

    import platform
    # the entry's architecture (flags & 0xff00): x86-64 0x0300, AArch64 0x0a00; an i386 copy
    # of the same name is not this process's
    arch = {"x86_64": 0x0300, "aarch64": 0x0A00}.get(platform.machine())
    nlibs = struct.unpack_from("<I", data, base + 20)[0]
    want = name.encode()
    out = []
    for i in range(nlibs):
        at = base + 48 + 24 * i
        if at + 24 > len(data):
            break
        flags, key, value = struct.unpack_from("<iII", data, at)
        if string(key) == want and (arch is None or flags & 0xFF00 == arch):
            path = string(value).decode(errors="replace")
            if path and path not in out:
                out.append(path)
    return out


def _linux_default_dirs() -> list[str]:
    import platform
    triplet = {"x86_64": "x86_64-linux-gnu", "aarch64": "aarch64-linux-gnu"}.get(platform.machine())
    dirs = [f"/lib/{triplet}", f"/usr/lib/{triplet}"] if triplet else []
    return dirs + ["/lib64", "/usr/lib64", "/lib", "/usr/lib"]


def mapped_library(name: str, root: Optional[Path] = None) -> Optional[str]:
    """The file of library ``name`` already mapped into this process (``/proc/self/maps``: the
    name itself or a longer version of it, libcublasLt.so.12 for libcublasLt.so.12.8.4.1),
    None when none is."""
    try:
        text = _under(_root(root), "/proc/self/maps").read_text(errors="replace")
    except OSError:
        return None
    for line in text.splitlines():
        path = line.split(None, 5)[5] if len(line.split(None, 5)) == 6 else ""
        base = path.rsplit("/", 1)[-1]
        if base == name or base.startswith(name + "."):
            return path
    return None


def library_file(name: str, root: Optional[Path] = None, extra_dirs=()) -> Optional[str]:
    """Where the system library ``name`` is as a file, found as the loader would find it by
    name, without loading it; None when it is nowhere. Linux: already mapped, then
    LD_LIBRARY_PATH, /etc/ld.so.cache (:func:`ld_cache_paths`), the default folders, then
    ``extra_dirs``. Windows: already loaded, the program's folder, System32 (ctypes' default
    search), PATH's absolute folders (the build's probe after it, :func:`path_search_dirs`), then
    ``extra_dirs``. The
    variables as the package read them at import (:func:`._settings.os_variable`)."""
    import os
    import sys
    from ._settings import os_variable
    r = _root(root)
    if sys.platform == "win32":
        import ctypes
        if ctypes.windll.kernel32.GetModuleHandleW(name):  # type: ignore[attr-defined]
            return name
        system32 = os.path.join(os_variable("SystemRoot") or r"C:\Windows", "System32")
        # the safe search's (the program's folder, System32), then PATH's absolute folders
        dirs = [os.path.dirname(sys.executable), system32,
                *path_search_dirs(os_variable("PATH"), os.pathsep, True)]
        for d in [*dirs, *map(str, extra_dirs)]:
            if os.path.isfile(os.path.join(d, name)):
                return os.path.join(d, name)
        return None
    if (hit := mapped_library(name, root)) is not None:
        return hit
    env = [d for d in os_variable("LD_LIBRARY_PATH").split(":") if d]
    for p in [os.path.join(d, name) for d in env] + ld_cache_paths(name, root) + [
            os.path.join(d, name) for d in _linux_default_dirs()]:
        if _under(r, p).is_file():
            return p
    for d in extra_dirs:
        if (Path(d) / name).is_file():
            return str(Path(d) / name)
    return None


def _version_of(text: str) -> Optional[str]:
    """A driver version ("580.65.06", "576.52") at the start of ``text``: a first number of
    100 or more (Jetson's libcuda.so.1.1 is no driver version), None otherwise."""
    m = re.match(r"(\d{1,6})\.(\d{1,6})(?:\.(\d{1,6}))?$", text)   # the native one's: no field over 6 digits
    return text if m and int(m.group(1)) >= 100 else None


def windows_driver_version(file_version: str) -> Optional[str]:
    """The NVIDIA driver version of nvcuda.dll's file version: the last five digits of its third
    and fourth fields (32.0.15.7652 -> "576.52"); None for anything else."""
    parts = file_version.split(".")
    if len(parts) != 4 or not all(p.isdigit() for p in parts):
        return None
    n = int(parts[2]) % 10 * 10000 + int(parts[3])
    return f"{n // 100}.{n % 100:02d}" if int(parts[3]) < 10000 and n >= 10000 else None


def _windows_file_version(path: str) -> str:
    import ctypes
    from ctypes import wintypes
    ver = ctypes.WinDLL("version")  # type: ignore[attr-defined]
    size = ver.GetFileVersionInfoSizeW(path, None)
    if not size:
        return ""
    buf = ctypes.create_string_buffer(size)
    if not ver.GetFileVersionInfoW(path, 0, size, buf):
        return ""
    info = ctypes.c_void_p()
    n = wintypes.UINT()
    if not ver.VerQueryValueW(buf, "\\", ctypes.byref(info), ctypes.byref(n)) or n.value < 52:
        return ""
    ms, ls = ctypes.cast(info, ctypes.POINTER(wintypes.DWORD * 13)).contents[2:4]
    return f"{ms >> 16}.{ms & 0xFFFF}.{ls >> 16}.{ls & 0xFFFF}"


def driver_version_from_files(driver: str, root: Optional[Path] = None) -> Optional[str]:
    """The NVIDIA driver's version from files, the found driver library ``driver`` (a path):
    Linux: /proc/driver/nvidia/version ("... Kernel Module  580.65.06 ..."), else the name the
    library's link resolves to (libcuda.so.580.65.06); Windows: nvcuda.dll's file version
    (:func:`windows_driver_version`). None when no file says (a Jetson, WSL)."""
    import sys
    if sys.platform == "win32":
        try:
            return windows_driver_version(_windows_file_version(driver))
        except (OSError, AttributeError, ValueError):
            return None
    r = _root(root)
    try:
        text = _under(r, "/proc/driver/nvidia/version").read_text(errors="replace")
        for line in text.splitlines():
            if "Kernel Module" in line:   # "... Kernel Module  580.65.06  ...", "... Open Kernel Module for x86_64  580.65.06 ..."
                for token in line.split("Kernel Module", 1)[1].split():
                    if v := _version_of(token):
                        return v
    except OSError:
        pass
    try:
        real = _under(r, driver).resolve().name
    except OSError:
        return None
    return _version_of(real[len("libcuda.so."):]) if real.startswith("libcuda.so.") else None


def _version_tuple(v: str) -> tuple[int, int]:
    a, b = v.split(".")[:2]
    return int(a), int(b)


def installed_driver_refusal(root: Optional[Path] = None) -> tuple[Optional[str], Optional[str]]:
    """The installed level's driver check: (why not, the driver's version from files). Why not:
    ``"no NVIDIA driver: libcuda.so.1 not found"``; None when the file is there."""
    lib = driver_library()
    found = library_file(lib, root)
    if found is None:
        return f"no NVIDIA driver: {lib} not found", None
    return None, driver_version_from_files(found, root)


def installed_line_refusal(version: Optional[str], major: int) -> Optional[str]:
    """Why the driver of ``version`` (from files) cannot run CUDA line ``major``: ``"the NVIDIA
    driver is 575.57.08; CUDA 13 needs driver 580.65 or newer"``. None when it can, or when
    the version or the line's floor is unknown (the build asks the driver)."""
    floor = min_driver_text(major)
    if version is None or not floor or _version_tuple(version) >= _version_tuple(floor):
        return None
    return f"the NVIDIA driver is {version}; CUDA {major} needs driver {floor} or newer"


def missing_runtime_lib_files(major: Optional[int] = None, root: Optional[Path] = None) -> list[str]:
    """:func:`missing_runtime_libs` from files: the line's probe libraries found nowhere
    :func:`library_file` looks (this environment's NVIDIA runtime wheels included)."""
    major = major if major is not None else installed_cuda_major()
    os_key = _os_key()
    if major is None or os_key is None:
        return []
    wheels = wheel_lib_dirs(major, os_key)
    return [lib for lib in CUDA_SYSTEM_PROBE_LIBS.get(major, {}).get(os_key, ())
            if library_file(lib, root, wheels) is None]


def installed_cuda_refusal(check_libs: bool = True, root: Optional[Path] = None,
                           install_command=None) -> Optional[str]:
    """:func:`cuda_refusal` at the installed level (describe_engines), from files: no driver;
    a driver older than the installed build's CUDA line; (``check_libs``) the line's runtime
    libraries not found, in the build's words (:func:`missing_runtime_message`: the
    ``cuda<line>-bundled`` pack as ``install_command`` names it - default: the reference's,
    ``engines.model_policy.install_command``, as the build's -, NVIDIA's installers, and on
    Windows their folders PATH does not list). None when nothing says it cannot run."""
    why, version = installed_driver_refusal(root)
    major = installed_cuda_major()
    if why is None and major:
        why = installed_line_refusal(version, major)
    if why is None and check_libs and major and (missing := missing_runtime_lib_files(major, root)):
        if install_command is None:
            from .engines.model_policy import install_command
        why = missing_runtime_message(major, missing, _os_key() or "linux",
                                      install_command(f"cuda{major}-bundled"),
                                      unlisted_install_dirs(major, missing))
    return why


def installed_tensorrt_refusal(cuda_line: Optional[int], root: Optional[Path] = None) -> Optional[str]:
    """:func:`tensorrt_refusal` at the installed level, from files, with the same hint."""
    why, version = installed_driver_refusal(root)
    line = cuda_line or DEFAULT_CUDA_MAJOR
    if why is None and (why := installed_line_refusal(version, line)) is not None and line != DEFAULT_CUDA_MAJOR:
        pack = f"tensorrt{DEFAULT_CUDA_MAJOR}"
        why += f": install the {pack} pack (depz engines install {pack}) or update the driver"
    return why
