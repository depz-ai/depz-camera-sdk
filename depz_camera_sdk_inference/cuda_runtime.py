"""The CUDA runtime of a bundled install, made findable before an engine needs it.

With a ``-bundled`` CUDA extra the NVIDIA runtime libraries are pip wheels in
site-packages, where ONNX Runtime's CUDA provider (and TensorRT) do not look by
themselves. :func:`prepare` makes them findable — Windows: the DLL search path
and a pre-load; Linux: ``onnxruntime.preload_dlls()`` — once per process, the
first time ONNX Runtime or TensorRT is imported (``engines/onnx_engine.py``
``_import_ort``, ``engines/tensorrt_engine.py`` ``_import_trt``). Importing the
SDK, or this package, loads no CUDA library (R9-05). The native SDK does the
same in its engine plugins.
"""
from __future__ import annotations

__all__: list = []          # internal


import logging
import sys
import threading

from depz_camera_sdk.logging_setup import log_step

from .cuda_libs import (
    CUDA_WINDOWS_PRELOAD_DLLS,
    DEFAULT_CUDA_MAJOR,
    installed_cuda_major,
    suffixless_wheel_majors,
    windows_bin_dirs,
)

_LOGGER = logging.getLogger("depz_camera_sdk_inference.cuda_runtime")

_lock = threading.Lock()
_prepared = False
PREPARE_CALLS = 0          # how often the work ran (once per process; tests count it)


def prepare() -> None:
    """Make the bundled CUDA runtime findable (idempotent: the work runs once
    per process; a no-op off Windows and Linux and without bundled wheels)."""
    global _prepared, PREPARE_CALLS
    with _lock:
        if _prepared:
            return
        _prepared = True
        PREPARE_CALLS += 1
    if sys.platform == "win32":
        _setup_windows()
    elif sys.platform.startswith("linux"):
        _setup_linux()


#
# When the SDK is installed with a ``-bundled`` CUDA extra, pip drops the
# CUDA runtime DLLs into site-packages — ``nvidia/<lib>/bin/`` for the
# CUDA 12 wheels, ``nvidia/cu13/bin/x86_64/`` (+ ``nvidia/cudnn/bin/``)
# for the CUDA 13 ones; see cuda_libs.windows_bin_dirs. ORT's CUDA EP
# loads its own ``onnxruntime_providers_cuda.dll`` by absolute path and
# that DLL's import table names ``cublasLt64_12.dll`` / ``cudnn64_9.dll``
# / etc. (``_13`` on the CUDA 13 line) as dependencies. Windows resolves
# those names using the
# search path active at the time ORT's load happened — and crucially,
# *transitive dependency resolution* does NOT honor user-added
# directories registered via ``os.add_dll_directory`` (it honors them
# only for direct ``LoadLibrary`` calls from Python). That's why a
# vanilla ``ctypes.WinDLL("cublasLt64_12.dll")`` sanity check after
# ``os.add_dll_directory`` succeeds, yet ``InferenceSession(...,
# providers=["CUDAExecutionProvider"])`` fails 25 seconds later with
# "cublasLt64_12.dll is missing".
#
# Three-layer setup, each with a different failure mode covered:
#
# 1. ``os.add_dll_directory`` — lets Python-level ``ctypes`` calls and
#    diagnostics find the DLLs by name. Cookie objects must be kept
#    alive (cookie ``__del__`` calls ``RemoveDllDirectory``); we stash
#    them in a module-level list so they live as long as the SDK
#    module.
# 2. ``os.environ["PATH"]`` prepend — covers transitive dependency
#    resolution that the OS-level loader does for already-loaded DLLs.
#    Process-local mutation, doesn't affect the user's system PATH.
# 3. **Pre-load** the critical CUDA runtime DLLs via ``ctypes.WinDLL``
#    before ONNX Runtime is imported. Once a DLL is in the process's loaded-modules
#    list, every subsequent ``LoadLibrary`` for the same filename
#    returns the existing handle — bypassing the search altogether.
#    This is what actually makes ORT's CUDA EP load on Windows; the
#    other two layers are defensive.
#
# All three are process-local: no system PATH change, no registry
# write, no effect on any other Python process or the user's other
# CUDA installs.
#
# No-op when the wheels aren't installed (system CUDA on PATH, or
# CPU-only setup). No-op on non-Windows.

# Cookie objects returned by os.add_dll_directory — must stay alive
# (their __del__ calls RemoveDllDirectory).
_CUDA_DLL_DIR_COOKIES: list = []
# ctypes.WinDLL handles for pre-loaded CUDA DLLs — must stay alive so
# the DLLs remain in the process's loaded-modules list.
_CUDA_PRELOADED_HANDLES: list = []

# Runtime libs that ORT's CUDA EP needs, in load order, per CUDA major
# (names live in cuda_libs.py, shared with the viewer's probe). Missing
# entries are skipped — wheel version skew between releases is normal and
# we don't want to fail SDK import over an optional lib.
_CUDA_PRELOAD_DLLS = CUDA_WINDOWS_PRELOAD_DLLS


def _setup_windows() -> None:
    import os
    from pathlib import Path

    if not hasattr(os, "add_dll_directory"):
        return  # Python <3.8 — shouldn't happen given requires-python >=3.10
    import site
    candidate_roots: list[Path] = []
    for sp in site.getsitepackages():
        candidate_roots.append(Path(sp) / "nvidia")
    user_site = site.getusersitepackages()
    if user_site:
        candidate_roots.append(Path(user_site) / "nvidia")

    # Which CUDA line is this environment on? The installed onnxruntime
    # wheel says (read from its build info, without importing it). Only
    # that line's directories and DLL names are used, so leftovers of the
    # other line in the same site-packages cannot be pre-loaded by mistake.
    major = installed_cuda_major()
    if major is None:
        # No CUDA onnxruntime to ask (not installed, or unreadable): go by
        # the runtime wheels that are there — the newest suffix-less
        # generation if any, else the per-library CUDA 12 layout.
        present = [m for root in candidate_roots
                   for m in suffixless_wheel_majors(root)]
        major = max(present) if present else DEFAULT_CUDA_MAJOR
    preload_dlls = _CUDA_PRELOAD_DLLS.get(
        major, _CUDA_PRELOAD_DLLS[DEFAULT_CUDA_MAJOR])

    bindirs: list[str] = []
    seen: set[str] = set()
    for root in candidate_roots:
        for bindir in windows_bin_dirs(root, major):
            key = str(bindir).lower()
            if key in seen:
                continue
            seen.add(key)
            bindirs.append(str(bindir))

    if not bindirs:
        _LOGGER.debug("no bundled nvidia bin dirs found — skipping CUDA "
                      "DLL preload (system CUDA or CPU-only host)")
        return  # no bundled wheels — user must have system CUDA or no GPU

    # Layer 1: AddDllDirectory. Cookie refs kept in the module.
    for bindir in bindirs:
        try:
            cookie = os.add_dll_directory(bindir)
        except (OSError, ValueError):
            _LOGGER.debug("add_dll_directory failed for %s",
                          bindir, exc_info=True)
            continue
        _CUDA_DLL_DIR_COOKIES.append(cookie)

    # Layer 2: PATH prepend (process-local). Belt-and-suspenders for
    # cases where the OS loader doesn't honor AddDllDirectory paths
    # during transitive dependency resolution.
    existing = os.environ.get("PATH", "")
    os.environ["PATH"] = os.pathsep.join(bindirs) + (
        os.pathsep + existing if existing else "")

    # Layer 3: pre-load. The one that actually works around ORT's
    # dependency-resolution quirk. Each successful WinDLL handle is
    # kept in a list so the DLL stays in the process even if some
    # downstream code (PyInstaller, importlib reloads, …) tries to
    # unload it.
    import ctypes
    loaded: list = []
    missing: list = []
    for dll in preload_dlls:
        try:
            handle = ctypes.WinDLL(dll)  # type: ignore[attr-defined]
        except OSError:
            # Lib not present in this wheel version — fine. Common
            # examples: cufft soversion bumps from 11 to 12; nvrtc
            # versioning changes between minor releases. ORT's CUDA
            # EP itself only hard-requires cudart + cublas + cudnn;
            # the rest are nice-to-have.
            missing.append(dll)
            continue
        loaded.append(dll)
        _CUDA_PRELOADED_HANDLES.append(handle)
    if loaded:
        log_step(_LOGGER, "cuda-preload", cuda=major,
                 loaded=len(loaded), missing=len(missing),
                 dirs=len(bindirs))
        if missing:
            _LOGGER.debug("cuda DLLs not present (ok if optional): %s",
                          missing)
    else:
        # Bundled dirs exist but nothing loaded — the CUDA EP will
        # silently fall back to CPU later; this is the early warning.
        _LOGGER.warning(
            "found %d nvidia bin dir(s) but preloaded 0 CUDA DLLs "
            "(tried %s) — onnx-cuda will likely fall back to CPU",
            len(bindirs), list(preload_dlls))


#
# With a ``-bundled`` CUDA extra, pip drops the CUDA + cuDNN 9 shared
# objects into ``<venv>/.../site-packages/nvidia/`` — ``<lib>/lib/`` for the
# CUDA 12 wheels, ``cu13/lib/`` (+ ``cudnn/lib/``) for the CUDA 13 ones.
# Unlike Windows there is no Python-level loader-search call that makes
# ORT's ``libonnxruntime_providers_cuda.so`` resolve its
# ``libcudnn.so.9`` / ``libcublas.so.1X`` dependencies, and we don't
# want to mutate the user's ``LD_LIBRARY_PATH``. onnxruntime ships
# ``preload_dlls()``, which ``dlopen()``s cuda+cudnn straight from the
# NVIDIA wheels in this env — it knows the names and layout of the CUDA
# major it was built for (the CUDA 13 wheels' nvidia/cu13/lib from 1.28 on:
# 1.27.0 looked in the CUDA 12 per-library folders, hence the cuda13
# extras' floor 1.28, F-libdisc-03), so this hook is the same for both
# lines; once loaded, ORT's CUDA EP resolves them by handle.
#
# Gated on the cudnn wheel actually being present (both lines install it
# to ``nvidia/cudnn/lib``), so this is a true no-op for CPU-only installs
# and for hosts using a system CUDA on the ld path (the lean ``cuda12`` /
# ``cuda13`` extras). No-op on non-Linux.

def _setup_linux() -> None:
    import site
    from pathlib import Path

    roots = [Path(sp) / "nvidia" for sp in site.getsitepackages()]
    user_site = site.getusersitepackages()
    if user_site:
        roots.append(Path(user_site) / "nvidia")
    if not any((root / "cudnn" / "lib").is_dir() for root in roots):
        return  # no bundled wheels — system CUDA or CPU-only setup

    try:
        from .engines.onnx_engine import _import_ort   # its import-time noise to the log
        ort = _import_ort()
        ort.preload_dlls(cuda=True, cudnn=True)
        log_step(_LOGGER, "cuda-preload", "onnxruntime preload_dlls ok")
    except Exception:
        # onnxruntime may be the CPU-only wheel, an older build without
        # preload_dlls, or absent in a test env. Best-effort — falls back
        # to ORT's own resolution (system ld path) exactly as before,
        # but if CUDA later "mysteriously" runs on CPU this line is why.
        _LOGGER.warning(
            "CUDA preload failed — onnx-cuda may fall back to CPU",
            exc_info=True)
