# SPDX-License-Identifier: Apache-2.0
"""What this computer can run models on: :func:`host_info` -> :class:`HostInfo` (the NVIDIA
GPU through NVML, the CUDA line of the installed ONNX Runtime and its missing libraries, WSL,
NVIDIA Jetson, the Rockchip processor and its NPU runtime, the CPU clusters). The board, the
operating system and the attached cameras are the base's (``depz_camera_sdk.system_info``). One place
instead of copies in every program; facts only - what to do with them (engine choice, health
probes, wording) is the caller's.

Standard library only (NVML through the optional ``pynvml`` package, imported when asked), cheap
file reads, never raises, nothing cached here: a fact is read when it is asked for.
"""
from __future__ import annotations

import os
import sys
import warnings
from pathlib import Path
from typing import Optional
from ._records import GpuInfo, HostInfo  # noqa: F401  (the records: _records.py)

# The files the facts are read from (a test points them elsewhere).
OSRELEASE = "/proc/sys/kernel/osrelease"
PROC_VERSION = "/proc/version"
TEGRA_RELEASE = "/etc/nv_tegra_release"


def _read(path: str) -> Optional[str]:
    try:
        return Path(path).read_text(encoding="utf-8", errors="replace")
    except OSError:
        return None


def is_wsl() -> bool:
    """Linux under WSL (the kernel's release or version names Microsoft / WSL)."""
    if not sys.platform.startswith("linux"):
        return False
    text = ((_read(OSRELEASE) or "") + " " + (_read(PROC_VERSION) or "")).lower()
    return "microsoft" in text or "wsl" in text


def wsl_has_gpu() -> bool:
    """Inside WSL: the GPU paravirtualisation device (/dev/dxg) exists."""
    return os.path.exists("/dev/dxg")


def jetson_model() -> Optional[str]:
    """The NVIDIA Jetson board's name ("NVIDIA Jetson" when only L4T says so), or None off-Jetson."""
    if not sys.platform.startswith("linux"):
        return None
    from depz_camera_sdk import system
    model = system.read_device_tree(system.DT_MODEL)
    if "jetson" in model.lower():
        return model.strip("\x00 \n")
    return "NVIDIA Jetson" if os.path.exists(TEGRA_RELEASE) else None


def is_jetson() -> bool:
    return jetson_model() is not None


def nvml_gpu() -> Optional[GpuInfo]:
    """The first NVIDIA GPU through NVML (the optional ``pynvml`` package), or None when NVML or
    a GPU is not there. Each field is None when NVML does not tell it."""
    try:
        with warnings.catch_warnings():
            warnings.simplefilter("ignore")
            import pynvml  # type: ignore
        pynvml.nvmlInit()
    except Exception:
        return None
    try:
        def text(value):
            return value.decode("utf-8", "replace") if isinstance(value, bytes) else str(value)
        handle = pynvml.nvmlDeviceGetHandleByIndex(0)
        fields = {}
        for key, ask in (("name", lambda: text(pynvml.nvmlDeviceGetName(handle))),
                         ("driver", lambda: text(pynvml.nvmlSystemGetDriverVersion())),
                         ("compute_capability",
                          lambda: tuple(int(v) for v in pynvml.nvmlDeviceGetCudaComputeCapability(handle))),
                         ("vram_mb", lambda: int(pynvml.nvmlDeviceGetMemoryInfo(handle).total // 1_000_000))):
            try:
                fields[key] = ask()
            except Exception:
                fields[key] = None
        return GpuInfo(**fields)
    except Exception:
        return None
    finally:
        try:
            pynvml.nvmlShutdown()
        except Exception:
            pass


def _safe(fn, default):
    try:
        return fn()
    except Exception:
        return default


def host_info(*, check_cuda_libs: bool = False) -> HostInfo:
    """The facts about this computer (:class:`HostInfo`), read now; never raises (a fact that
    cannot be read is None / False). ``check_cuda_libs``: also try to load the CUDA libraries
    of the installed ONNX Runtime's line (:attr:`HostInfo.cuda_libs_missing`) - this loads them
    into the process. Facts only: which engine to use, what to tell a user, is the caller's.
    The board, the operating system and the attached cameras are the base's
    (``depz_camera_sdk.system_info``)."""
    from . import cuda_libs
    from .engines import rknn_engine
    cuda_major = _safe(cuda_libs.installed_cuda_major, None)
    missing = (_safe(lambda: tuple(cuda_libs.missing_runtime_libs(cuda_major)), ())
               if check_cuda_libs else None)
    soc = _safe(rknn_engine.soc_target, None)
    return HostInfo(
        gpu=nvml_gpu(),
        cuda_major=cuda_major,
        cuda_line=_safe(cuda_libs.cuda_major_or_default, cuda_libs.DEFAULT_CUDA_MAJOR),
        cuda_libs_missing=missing,
        wsl=_safe(is_wsl, False),
        wsl_gpu=_safe(wsl_has_gpu, False),
        jetson_model=_safe(jetson_model, None),
        rockchip_soc=soc,
        rknn_runtime=_safe(rknn_engine.runtime_path, None) if soc else None,
        rknn_runtime_version=_safe(rknn_engine.runtime_version, None) if soc else None,
        cpu_clusters=_safe(_cpu_clusters, ()),
    )


_CPU_SYSFS = "/sys/devices/system/cpu"


def _cpu_speed(cpu: int, root: str = _CPU_SYSFS) -> Optional[int]:
    """How fast a core is, for telling clusters apart: the kernel's ``cpu_capacity``
    (arm64 big.LITTLE), else its highest frequency; None when neither is readable."""
    for name in ("cpu_capacity", "cpufreq/cpuinfo_max_freq"):
        try:
            return int(open(os.path.join(root, f"cpu{cpu}", name)).read().split()[0])
        except (OSError, ValueError, IndexError):
            continue
    return None


def _cpu_clusters(cpus=None, root: str = _CPU_SYSFS) -> "tuple[tuple[int, ...], ...]":
    """``cpus`` (default: the cores this process may use) grouped by speed, fastest
    first; one group when the speeds are equal or unknown. Cores nearly as fast as a
    group's fastest (``engines.json`` ``default_threads.same_speed_within``) are of it: a
    desktop processor's few favoured cores are a little faster than its other big ones.
    On Android three groups or more are two, the slowest and the rest: a phone's processor
    has one fastest core and three or more nearly as useful (:func:`_phone_clusters`)."""
    if cpus is None:
        cpus = _affinity()
    cpus = sorted(cpus)
    speed = {c: _cpu_speed(c, root) for c in cpus}
    if not cpus or any(v is None for v in speed.values()):
        return (tuple(cpus),) if cpus else ()
    from . import _model_base as _mb
    within = 1.0 - float(_mb.ENGINES["default_threads"]["same_speed_within"])
    fastest: "list[int]" = []               # of each group
    for v in sorted(set(speed.values()), reverse=True):
        if not fastest or v < fastest[-1] * within:
            fastest.append(v)
    below = [f * within for f in fastest]
    groups = tuple(tuple(c for c in cpus if low <= speed[c] <= top) for top, low in zip(fastest, below))
    return _phone_clusters(groups) if sys.platform == "android" else groups


def _phone_clusters(groups: "tuple[tuple[int, ...], ...]") -> "tuple[tuple[int, ...], ...]":
    """A phone's core groups: of three or more (1 + 3 + 4 cores) every one but the slowest is
    one group. Snapdragon 8 Gen 1 (2026-12-28, Lite Any Stereo S 320x192, the fastest core
    alone against the fast ones Android left the app, three of four): MNN 106 -> 78 ms,
    ONNX Runtime 227 -> 123 ms. Boards and PCs: not measured, unchanged."""
    if len(groups) < 3:
        return groups
    return (tuple(sorted(c for g in groups[:-1] for c in g)), groups[-1])


def _affinity() -> "set[int]":
    """The cores this process may run on (Linux: its affinity; elsewhere every
    logical CPU, numbered from 0)."""
    try:
        return set(os.sched_getaffinity(0))
    except (AttributeError, OSError):
        return set(range(os.cpu_count() or 1))
