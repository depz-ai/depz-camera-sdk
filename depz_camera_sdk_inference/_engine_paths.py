# SPDX-License-Identifier: Apache-2.0
"""The vendor runtimes of the installed engine extras, for the native engine plugins.

Python keeps the pip extras (contracts/sdk/porting.md, "Engines": "Python stays on the pip
extras"; "W8: the client wheels"): the native loader is given each installed runtime
wheel's library folder with ``depz_engine_add_search_path``, and finds the pinned file there
(the loader's rule "(b) the runtime's files directly in <dir>"). ``os.environ`` is never
changed and the shared engines directory is not added (it could shadow pip's pinned
versions).

The reference's base pre-loads the -bundled CUDA wheels in Python (cuda_runtime.py: Linux
``onnxruntime.preload_dlls``, Windows WinDLL + PATH) because its engines run ONNX Runtime and
TensorRT in Python. The client does not, on purpose: nothing is pre-loaded for the engines in
Python here; the native loader, given these folders, pre-loads each pack component's libraries by
absolute path before the runtime (and on Windows puts their folders on the process's PATH:
engines/dll_path.hpp), which is what the reference's pre-load achieves. The CUDA check of
``host_info(check_cuda_libs=True)`` (cuda_libs.missing_runtime_libs, the reference's) loads its
probe libraries (cuBLAS-Lt, cuDNN) from the same wheel folders by absolute path: the same files
the native loader is given, so no second copy.

Nothing here imports a vendor package: importing ``onnxruntime`` would load its
``libonnxruntime`` (and the GPU build's CUDA provider) through Python, the "two ONNX
Runtimes in one process" case. A folder is found from the top-level package's spec
(``importlib.util.find_spec`` of a top-level name reads the path, it does not run the
package), then by name below it.
"""
from __future__ import annotations

import importlib.util
import sys
from pathlib import Path

# (top-level package, the library folders below it). Globs: the NVIDIA runtime wheels are
# one top-level namespace package "nvidia" with a folder per library.
_WINDOWS = sys.platform == "win32"
RUNTIME_FOLDERS: tuple[tuple[str, tuple[str, ...]], ...] = (
    ("onnxruntime", ("capi",)),                       # every ONNX Runtime flavour's wheel
    ("onnxruntime_qnn", (".",)),                      # onnxruntime-qnn 2.x: the QNN plugin provider
    ("openvino", ("libs",)),                          # openvino: libopenvino_c, the plugins, TBB
    ("tensorrt_libs", (".",)),                        # tensorrt-cu12-libs / -cu13-libs: libnvinfer
    # the -bundled extras' CUDA, cuBLAS, cuDNN: per-library nvidia/<lib>/bin (CUDA 12, cuDNN), and
    # on Windows the CUDA 13 wheels' one nvidia/cu13/bin/x86_64 (cuda_libs.windows_bin_dirs)
    ("nvidia", ("*/bin", "*/bin/x86_64") if _WINDOWS else ("*/lib",)),
)


def _package_dirs(name: str) -> list[Path]:
    try:
        spec = importlib.util.find_spec(name)
    except (ImportError, ValueError):
        return []
    if spec is None:
        return []
    if spec.submodule_search_locations:
        return [Path(p) for p in spec.submodule_search_locations]
    return [Path(spec.origin).parent] if spec.origin else []


# The environment's own copy of a runtime the installer puts beside it, not a wheel:
# ``<environment>/lib/librknnrt.so`` (installer --rknn-runtime download / its kept copy;
# rknn_engine.runtime_path's rule, the reference's). Given to the loader as a search folder
# only when the file is there, before the system's paths (a board image without
# /usr/lib/librknnrt.so: Armbian, Radxa's ROCK 5C / 4D, 2026-12-13).
ENVIRONMENT_RUNTIMES: tuple[str, ...] = ("librknnrt.so",)


def _environment_dir() -> "str | None":
    lib = Path(sys.prefix) / "lib"
    if any((lib / name).is_file() for name in ENVIRONMENT_RUNTIMES):
        return str(lib.resolve())
    return None


def runtime_dirs() -> list[str]:
    """The library folders of the installed runtime wheels, in RUNTIME_FOLDERS order, each
    once, then the environment's own runtime folder (ENVIRONMENT_RUNTIMES); only folders that
    exist."""
    out: list[str] = []
    for top, subs in RUNTIME_FOLDERS:
        for base in _package_dirs(top):
            for sub in subs:
                found = sorted(base.glob(sub)) if any(c in sub for c in "*?[") else [base / sub]
                for d in found:
                    d = d.resolve()
                    if d.is_dir() and str(d) not in out:
                        out.append(str(d))
    env = _environment_dir()
    if env is not None and env not in out:
        out.append(env)
    return out


_added: set[str] = set()


def add_runtime_dirs(add_search_path) -> list[str]:
    """Gives every runtime folder not given yet to ``add_search_path`` (the binding's
    ``depz_engine_add_search_path``); returns the folders added by this call. Called before
    the first engine call of the process, and again when one finds nothing (a runtime wheel
    installed while the process runs)."""
    new = [d for d in runtime_dirs() if d not in _added]
    for d in new:
        add_search_path(d)
        _added.add(d)
    return new
