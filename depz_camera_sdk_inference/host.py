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
from pathlib import Path, PurePosixPath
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


# ── the CPUs this process may use (contracts/models/engines.json "default_threads") ──

CGROUP_ROOT = "/sys/fs/cgroup"
PROC_SELF_CGROUP = "/proc/self/cgroup"


def _affinity() -> "set[int]":
    """The cores this process may run on (Linux: its affinity; elsewhere every
    logical CPU, numbered from 0)."""
    try:
        return set(os.sched_getaffinity(0))
    except (AttributeError, OSError):
        return set(range(os.cpu_count() or 1))


def _quota(path: Path, v2: bool) -> Optional[float]:
    """The CPUs one cgroup directory's quota allows (None: no quota there)."""
    try:
        if v2:
            quota, period = (path / "cpu.max").read_text().split()[:2]
            if quota == "max":
                return None
            q, p = float(quota), float(period)
        else:
            q = float((path / "cpu.cfs_quota_us").read_text().split()[0])
            p = float((path / "cpu.cfs_period_us").read_text().split()[0])
    except (OSError, ValueError, IndexError):
        return None
    return q / p if q > 0 and p > 0 else None


def cgroup_cpu_quota(root: str = CGROUP_ROOT, proc_cgroup: str = PROC_SELF_CGROUP) -> Optional[float]:
    """The CPUs this process's cgroup lets it use (a container's limit: 20.4 for
    ``cpu.max`` = ``2040000 100000``): the smallest quota of its cgroup and the
    cgroups above it, cgroup v2 (``cpu.max``) or v1 (``cpu.cfs_quota_us`` /
    ``cpu.cfs_period_us``); None when there is none (or not on Linux)."""
    try:
        lines = Path(proc_cgroup).read_text().splitlines()
    except OSError:
        return None
    found: "list[float]" = []
    for line in lines:
        parts = line.split(":", 2)
        if len(parts) != 3:
            continue
        hid, controllers, rel = parts
        v2 = hid == "0" and controllers == ""
        if v2:
            bases = [Path(root)]
        elif "cpu" in controllers.split(","):
            bases = [Path(root) / controllers, Path(root) / "cpu", Path(root) / "cpu,cpuacct"]
        else:
            continue
        for base in bases:
            if not base.is_dir():
                continue
            # the process's own cgroup, then each one above it up to the mount's root (a cgroup
            # path is POSIX whatever the OS that reads it: a WindowsPath("/") is "\\", not stripped)
            here = PurePosixPath(rel.strip() or "/")
            while True:
                q = _quota(base / str(here).lstrip("/"), v2)
                if q is not None:
                    found.append(q)
                if here == here.parent:
                    break
                here = here.parent
            break
    return min(found) if found else None


def _windows_affinity_count() -> Optional[int]:
    """The CPUs of this process's affinity mask (Windows); None when unknown."""
    import ctypes
    try:
        from ctypes import wintypes
        k32 = ctypes.WinDLL("kernel32")
        proc, system = ctypes.c_size_t(), ctypes.c_size_t()
        k32.GetCurrentProcess.restype = wintypes.HANDLE
        # The pseudo-handle is (HANDLE)-1: without argtypes ctypes passes it as a C int and refuses
        # it ("int too long to convert") on every 64-bit Windows.
        k32.GetProcessAffinityMask.argtypes = [
            wintypes.HANDLE, ctypes.POINTER(ctypes.c_size_t), ctypes.POINTER(ctypes.c_size_t)]
        k32.GetProcessAffinityMask.restype = wintypes.BOOL
        if not k32.GetProcessAffinityMask(k32.GetCurrentProcess(), ctypes.byref(proc), ctypes.byref(system)):
            return None
        return bin(proc.value).count("1") or None
    except (OSError, AttributeError, ImportError, ctypes.ArgumentError):
        return None


def _usable_cpus(*, root: str = CGROUP_ROOT, proc_cgroup: str = PROC_SELF_CGROUP) -> int:
    """How many CPUs this process can use, at least 1 - never the host's core count
    (a container's 20 CPUs on a 96-core host are 20): Linux, the cgroup's CPU quota
    (:func:`cgroup_cpu_quota`, whole CPUs) and the affinity together; Windows, the
    affinity mask; macOS, the logical CPUs."""
    if sys.platform == "win32":
        return max(1, _windows_affinity_count() or os.cpu_count() or 1)
    n = len(_affinity())
    if sys.platform in ("linux", "android"):
        q = cgroup_cpu_quota(root, proc_cgroup)
        if q is not None:
            n = min(n, int(q))
    return max(1, n)


def _default_threads(cpus=None, *, fastest: bool = True, root: str = CGROUP_ROOT,
                    proc_cgroup: str = PROC_SELF_CGROUP, sysfs: str = _CPU_SYSFS) -> int:
    """The default of an engine's ``num_threads`` (the threads inside one run;
    ``contracts/models/engines.json`` ``default_threads``): of ``cpus`` (default:
    the cores this process may run on) the fastest cluster's on a CPU of unequal
    cores (big.LITTLE: the little cores only hold a run back), no more than
    :func:`_usable_cpus` (a container's quota), at most ``default_threads.max``
    (a very large host: more threads than that only wait on each other).
    ``fastest=False``: every core of ``cpus`` counts (``mnn`` with
    ``cpus="all"`` or a list: the cores were chosen).
    Native: ``engines/cpu_clusters.hpp`` ``default_threads``."""
    from . import model_base as _mb
    cap = int(_mb._db.ENGINES["default_threads"]["max"])
    mine = _affinity() & set(cpus) if cpus is not None else _affinity()
    if fastest:
        groups = _cpu_clusters(mine, sysfs)
        n = len(groups[0]) if groups else 1
    else:
        n = len(mine)
    return max(1, min(n, _usable_cpus(root=root, proc_cgroup=proc_cgroup), cap))
