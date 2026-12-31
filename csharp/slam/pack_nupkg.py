#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pack the optional NuGet package Depz.Camera.Sdk.Slam: slam/'s assembly and libdepz_slam.

    python scripts/slam_natives.py --wheels <the release's SLAM wheels> --version 0.9.2 --out <natives>
    python packages/depz-camera-sdk-csharp/slam/pack_nupkg.py --natives <natives> --version 0.9.2 [--out <dir>]

It depends on exactly the same version of Depz.Camera.Sdk, whose internals it uses. The licence is the closed
library's, as pack_nupkg.py says. Nothing is published.
"""
from __future__ import annotations

import argparse
import importlib.util
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path

PACKAGE = Path(__file__).resolve().parents[1]
REPO = PACKAGE.parents[1]
NAME = "Depz.Camera.Sdk.Slam"
PROJECT = PACKAGE / "slam" / "src" / NAME / f"{NAME}.csproj"


def _pack_nupkg():
    spec = importlib.util.spec_from_file_location("depz_pack_nupkg", PACKAGE / "tools" / "pack_nupkg.py")
    mod = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = mod
    spec.loader.exec_module(mod)
    return mod


def main(argv: "list[str] | None" = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0], allow_abbrev=False)
    ap.add_argument("--natives", type=Path, required=True, help="what scripts/slam_natives.py wrote")
    ap.add_argument("--version", required=True, help="the release's version (PEP 440)")
    ap.add_argument("--out", type=Path, default=REPO / "build" / "csharp" / "nupkg")
    ap.add_argument("--dotnet", default="dotnet")
    a = ap.parse_args(argv)
    pack = _pack_nupkg()

    staging = REPO / "build" / "csharp" / "slam-nupkg-staging"
    if staging.exists():
        shutil.rmtree(staging)
    shutil.copytree(a.natives / "licenses", staging / "licenses")
    need = {"README.md", f"lib/net8.0/{NAME}.dll", f"lib/netstandard2.1/{NAME}.dll"}
    rids = [rid for platform, rid in pack.PLATFORMS.items() if (a.natives / platform).is_dir()]
    for platform, rid in pack.PLATFORMS.items():
        if rid in rids:
            shutil.copytree(a.natives / platform, staging / "runtimes" / rid / "native")
    if not {"linux-x64", "win-x64"} <= set(rids):
        print(f"note: not a whole package, only {', '.join(rids) or 'no platform'}", file=sys.stderr)
    need |= {p.relative_to(staging).as_posix() for p in staging.rglob("*") if p.is_file()}

    version = pack.nuget_version(a.version)
    a.out.mkdir(parents=True, exist_ok=True)
    subprocess.run([a.dotnet, "pack", str(PROJECT), "-c", "Release", f"-p:Version={version}",
                    f"-p:DepzSlamRuntimesDir={staging / 'runtimes'}", f"-p:DepzSlamLicenseDir={staging / 'licenses'}",
                    "-o", str(a.out)], check=True)
    nupkg = a.out / f"{NAME}.{version}.nupkg"
    with zipfile.ZipFile(nupkg) as z:
        if missing := sorted(need - set(z.namelist())):
            raise SystemExit(f"{nupkg.name} lacks: {', '.join(missing)}")
        nuspec = z.read(f"{NAME}.nuspec").decode("utf-8")
    if f'id="Depz.Camera.Sdk" version="[{version}]"' not in nuspec:
        raise SystemExit(f"{nupkg.name}: it must depend on exactly Depz.Camera.Sdk {version}")
    if problem := pack.nuspec_license_problem(nuspec):
        raise SystemExit(f"{nupkg.name}: {problem}")
    print(f"packed {nupkg} for {', '.join(rids)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
