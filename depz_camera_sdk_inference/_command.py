# SPDX-License-Identifier: Apache-2.0
"""The console script ``depz-camera``: starts the native program of that name that lies beside this
file, with the folders of the engine runtimes pip installed (``DEPZ_ENGINE_PATH``), so that the
command sees the engines this Python environment has."""
from __future__ import annotations

import os
import subprocess
import sys
from pathlib import Path

import depz_camera_sdk

from . import _engine_paths


def _library_folders(base: Path) -> "list[Path]":
    """Where Windows finds the program's libraries: depz.dll in the base package's folder, the C++ runtime
    beside the packages (delvewheel's ``<distribution>.libs``), VCRUNTIME140.dll beside the interpreter."""
    return [base, *sorted(base.parent.glob("depz_camera_sdk_*.libs")), Path(sys.base_prefix)]


def _environment() -> "dict[str, str]":
    env = dict(os.environ)
    given = env.get("DEPZ_ENGINE_PATH")
    env["DEPZ_ENGINE_PATH"] = os.pathsep.join([*_engine_paths.runtime_dirs(), *([given] if given else [])])
    if sys.platform == "win32":
        env["PATH"] = os.pathsep.join([*map(str, _library_folders(Path(depz_camera_sdk.__file__).parent)), env.get("PATH", "")])
    return env


def main() -> int:
    program = Path(__file__).with_name("depz-camera.exe" if sys.platform == "win32" else "depz-camera")
    if not program.exists():
        print(f"depz-camera: {program} is missing; reinstall depz-camera-sdk-inference", file=sys.stderr)
        return 1
    command = [str(program), *sys.argv[1:]]
    if sys.platform != "win32":
        os.execve(command[0], command, _environment())
    process = subprocess.Popen(command, env=_environment())
    while True:
        try:
            return process.wait()
        except KeyboardInterrupt:   # Ctrl+C reached the program too: it says what it kept
            continue


if __name__ == "__main__":
    sys.exit(main())
