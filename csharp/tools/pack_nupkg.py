#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pack the NuGet package Depz.Camera.Sdk from the native SDK's release archives.

The native libraries are the ones the native SDK ships (W11's archives,
depz-sdk-native-<version>-<platform>.tar.gz, .zip on Windows): one shared build per
platform, never built here. Each archive's libraries (lib/, bin/ on Windows) and their
engine plugins (depz-engines/) go to runtimes/<rid>/native/ of the package, under the
libraries' own file names (libdepz.so.1, libdepz.1.dylib, depz.dll): the binding's
resolver loads them by those names (src/Depz.Camera.Sdk/Interop/NativeLoader.cs). On
Windows every DLL of the archive's bin/ goes there: the three libraries and the Microsoft
Visual C++ runtime DLLs the archive carries beside them (tools/native/make_dist.py
bundle_vc_runtime; Windows takes them from depz.dll's folder, or the app's when a build for
one runtime copies the native assets beside it); their notice is the archive's NOTICE.

    python packages/depz-camera-sdk-csharp/tools/pack_nupkg.py --archives <dir> --version 0.3.0 \
        [--out build/csharp/nupkg] [--allow-missing]

Every platform of PLATFORMS must have its archive (windows-arm64 is optional) unless
--allow-missing; the package is checked after packing (both frameworks, every RID's three
libraries). Nothing is published.

Licences: the native libraries carry closed parts, so the package's licence is the native SDK's
EULA (the nuspec's <license type="file">licenses/EULA</license>, as the published Python wheels
declare LicenseRef-Proprietary with the EULA as their licence file); the managed sources stay
Apache-2.0 in the repository and the mirror. The package carries the licence documents of the archives' own
share/doc/depz/ (EULA, LICENSE, NOTICE, third_party/; not its API docs), unchanged, under licenses/: one source for both packers, no copy
of those texts in this package. Every archive's share/doc/depz/ must be the same (byte for byte);
the packed files are checked against it.

--version is the release's (PEP 440, as the archives are named: 0.3.0rc1); the package's NuGet
version is its SemVer form (0.3.0-rc.1): nuget_version().
"""
from __future__ import annotations

import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile
from pathlib import Path, PurePosixPath

PACKAGE = Path(__file__).resolve().parents[1]
REPO = PACKAGE.parents[1]
PROJECT = PACKAGE / "src" / "Depz.Camera.Sdk" / "Depz.Camera.Sdk.csproj"

# the native SDK's platform ids (contracts/models/engines.json) -> .NET runtime ids
PLATFORMS = {
    "linux-x86_64": "linux-x64",
    "linux-aarch64": "linux-arm64",
    "windows-amd64": "win-x64",
    "windows-arm64": "win-arm64",
    "macos-arm64": "osx-arm64",
}
# platforms the package never carries (an archive of one is refused, not skipped)
REFUSED = {
    "macos-x86_64": "Intel Macs are not supported (owner, 2026-12-04): macOS 15 Sequoia or newer on Apple Silicon only",
}
OPTIONAL = {"windows-arm64"}   # built, not run-tested (cross-compiled on the x64 VM)
REGISTRY = REPO / "installer" / "platforms.json"


def absentable_platforms(registry: Path = REGISTRY) -> "set[str]":
    """The platforms installer/platforms.json marks nonblocking (macos-arm64) or optional (macOS,
    Windows ARM64, Linux ARM64: built only when the release run asks for them): packed when their
    archive is there, left out (with a note) when the run built none."""
    data = json.loads(registry.read_text(encoding="utf-8"))
    return {k for k, v in data.items() if not k.startswith("_") and isinstance(v, dict)
            and v.get("kind") != "app" and v.get("enabled") and (v.get("nonblocking") or v.get("optional"))}
LIBS = ("depz", "depz_inference", "depz_depth")
DOCS = PurePosixPath("share/doc/depz")
LICENCE_FILES = ("EULA", "LICENSE", "NOTICE", "THIRD_PARTY_NOTICES-models.txt")
# one fixed time for every staged file (a reproducible package; the archives carry 1970, which
# the zip format cannot hold)
STAGED_MTIME = 315_619_200   # 1980-01-02 00:00 UTC
_PEP440 = re.compile(r"^(\d+\.\d+\.\d+)(?:(a|b|rc)(\d+))?(?:\.dev(\d+))?$")


def nuget_version(pep440: str) -> str:
    """The NuGet (SemVer 2) form of a release version: 0.3.0 -> 0.3.0, 0.3.0rc1 -> 0.3.0-rc.1,
    0.3.0b2 -> 0.3.0-beta.2, 0.3.0a1 -> 0.3.0-alpha.1, 0.3.0.dev4 -> 0.3.0-dev.4 (SemVer orders the
    numeric parts as numbers: rc.10 after rc.9)."""
    m = _PEP440.match(pep440)
    if not m:
        raise SystemExit(f"not a release version (X.Y.Z[a|b|rcN][.devN]): {pep440}")
    base, kind, n, dev = m.groups()
    pre = []
    if kind:
        pre += [{"a": "alpha", "b": "beta", "rc": "rc"}[kind], n]
    if dev is not None:
        pre += ["dev", dev]
    return base + ("-" + ".".join(pre) if pre else "")
ARCHIVE = re.compile(r"^depz-sdk-native-(?P<version>[^-]+(?:-[^-]+)*?)-(?P<platform>" +
                     "|".join(map(re.escape, [*PLATFORMS, *REFUSED])) + r")\.(?:tar\.gz|zip)$")


MACOS_MIN = (15, 0)   # owner, 2026-12-04: macOS 15 Sequoia or newer on Apple Silicon; every Mach-O of osx-arm64 says so
_LC_BUILD_VERSION, _LC_VERSION_MIN_MACOSX, _MH_MAGIC_64, _CPU_ARM64 = 0x32, 0x24, 0xFEEDFACF, 0x0100000C


def macho_minos(data: bytes, name: str) -> "tuple[int, int]":
    """A thin arm64 Mach-O's minimum macOS (LC_BUILD_VERSION, or LC_VERSION_MIN_MACOSX)."""
    import struct  # noqa: PLC0415
    if len(data) < 32 or struct.unpack_from("<I", data, 0)[0] != _MH_MAGIC_64:
        raise SystemExit(f"{name}: not a thin 64-bit Mach-O (Apple Silicon only: no universal or x86_64)")
    cputype, _, _, ncmds = struct.unpack_from("<iiII", data, 4)
    if cputype != _CPU_ARM64:
        raise SystemExit(f"{name}: CPU type {cputype:#x}, not arm64 (Intel Macs are not supported)")
    off = 32
    for _ in range(ncmds):
        cmd, size = struct.unpack_from("<II", data, off)
        if cmd == _LC_BUILD_VERSION:
            v = struct.unpack_from("<I", data, off + 12)[0]
            return v >> 16, (v >> 8) & 0xFF
        if cmd == _LC_VERSION_MIN_MACOSX:
            v = struct.unpack_from("<I", data, off + 8)[0]
            return v >> 16, (v >> 8) & 0xFF
        off += size
    raise SystemExit(f"{name}: no minimum macOS version in its load commands")


def check_macos_minimum(native: Path) -> None:
    for p in sorted(native.rglob("*")):
        if p.is_file() and (p.suffix == ".dylib" or ".dylib" in p.name or p.suffix == ".so"):
            minos = macho_minos(p.read_bytes(), p.name)
            if minos != MACOS_MIN:
                raise SystemExit(f"{p.name}: built for macOS {minos[0]}.{minos[1]}, the package's minimum is "
                                 f"{MACOS_MIN[0]}.{MACOS_MIN[1]} (MACOSX_DEPLOYMENT_TARGET=15.0)")


def command_name(rid: str) -> str:
    """The SDK's command (depz-camera prepare, check) in runtimes/<rid>/native/."""
    return "depz-camera.exe" if rid.startswith("win") else "depz-camera"


def lib_names(rid: str) -> list[str]:
    if rid.startswith("win"):
        return [f"{n}.dll" for n in LIBS]
    if rid.startswith("osx"):
        return [f"lib{n}.1.dylib" for n in LIBS]
    return [f"lib{n}.so.1" for n in LIBS]


def safe_members(names: list[str]) -> None:
    for n in names:
        p = PurePosixPath(n.replace("\\", "/"))
        if p.is_absolute() or ".." in p.parts:
            raise SystemExit(f"refusing an archive entry outside its folder: {n}")


def extract(archive: Path, into: Path) -> None:
    if archive.name.endswith(".zip"):
        with zipfile.ZipFile(archive) as z:
            safe_members(z.namelist())
            z.extractall(into)
    else:
        with tarfile.open(archive) as t:
            members = t.getmembers()
            safe_members([m.name for m in members])
            for m in members:
                if m.issym() or m.islnk():
                    target = PurePosixPath(m.linkname)
                    if target.is_absolute() or ".." in target.parts:
                        raise SystemExit(f"refusing a link outside the archive: {m.name} -> {m.linkname}")
            t.extractall(into, **({"filter": "data"} if hasattr(tarfile, "data_filter") else {}))


def docs_of(root: Path, archive_name: str) -> dict[str, bytes]:
    """The archive's share/doc/depz/ files (relative path -> bytes)."""
    found = [p for p in root.rglob("depz") if p.is_dir() and p.as_posix().endswith(DOCS.as_posix())]
    if len(found) != 1:
        raise SystemExit(f"{archive_name}: {len(found)} {DOCS}/ folders, one expected")
    # the licence documents only (the folder also holds the C and C++ docs: c/, cpp/)
    docs = {rel: p.read_bytes() for p in sorted(found[0].rglob("*")) if p.is_file()
            for rel in [p.relative_to(found[0]).as_posix()]
            if rel in LICENCE_FILES or rel.startswith("third_party/")}
    for need in LICENCE_FILES:
        if need not in docs:
            raise SystemExit(f"{archive_name}: no {DOCS}/{need}")
    return docs


def stage(archive: Path, rid: str, runtimes: Path) -> "tuple[list[str], dict[str, bytes]]":
    """The archive's libraries and plugins into runtimes/<rid>/native; the files staged and the
    archive's licence documents."""
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        extract(archive, root)
        docs = docs_of(root, archive.name)
        want = lib_names(rid)
        found = {p.name: p for p in root.rglob("*") if p.name in want and p.is_file()}
        missing = [n for n in want if n not in found]
        if missing:
            raise SystemExit(f"{archive.name}: no {', '.join(missing)}")
        libdir = found[want[0]].parent
        dst = runtimes / rid / "native"
        dst.mkdir(parents=True, exist_ok=True)
        for n in want:
            shutil.copy2(found[n].resolve(), dst / n)   # a link's target under the link's name
        if rid.startswith("win"):   # the VC++ runtime app-local beside depz.dll (the archive's bin/)
            for f in sorted(libdir.glob("*.dll")):
                if f.name not in want:
                    shutil.copy2(f, dst / f.name)
        command = command_name(rid)
        program = next(iter(sorted(root.glob(f"*/bin/{command}"))), None)
        if program is None:
            raise SystemExit(f"{archive.name}: no bin/{command}")
        shutil.copy2(program, dst / command)   # tools/depz-camera.* start it
        engines = libdir / "depz-engines"
        if engines.is_dir():
            shutil.copytree(engines, dst / "depz-engines", symlinks=False, dirs_exist_ok=True)
        return sorted(p.relative_to(dst).as_posix() for p in dst.rglob("*") if p.is_file()), docs


def same_docs(per_archive: "dict[str, dict[str, bytes]]") -> dict[str, bytes]:
    """The one set of licence documents of all archives: they must agree byte for byte."""
    names = sorted(per_archive)
    first = per_archive[names[0]]
    for other in names[1:]:
        d = per_archive[other]
        diff = sorted(k for k in set(first) | set(d) if first.get(k) != d.get(k))
        if diff:
            raise SystemExit(f"share/doc/depz differs between {names[0]} and {other}: {', '.join(diff)}")
    return first


NUGET_LICENSE_URL_PLACEHOLDER = "https://aka.ms/deprecateLicenseUrl"


def nuspec_license_problem(nuspec: str) -> "str | None":
    """Why the nuspec's licence is not the EULA file (None: it is). The package ships the closed
    native libraries: its licence is the EULA, never an open licence expression."""
    import xml.etree.ElementTree as ET  # noqa: PLC0415, S405 - our own nuspec, just packed
    meta = next((e for e in ET.fromstring(nuspec).iter() if e.tag.endswith("metadata")), None)
    lic = [e for e in (meta if meta is not None else []) if e.tag.endswith("}license") or e.tag == "license"]
    if len(lic) != 1:
        return f"{len(lic)} <license> elements in the nuspec, one expected"
    if lic[0].get("type") != "file" or (lic[0].text or "").strip() != "licenses/EULA":
        return (f"the nuspec's licence is {lic[0].get('type')}:{(lic[0].text or '').strip()}, "
                "not the file licenses/EULA (the native SDK's EULA)")
    # NuGet writes its own placeholder licenseUrl beside a licence file (for old clients); any
    # other URL would be a second licence
    urls = [(e.text or "").strip() for e in meta if e.tag.endswith("licenseUrl")]
    if any(u != NUGET_LICENSE_URL_PLACEHOLDER for u in urls):
        return f"the nuspec has a licenseUrl besides its licence file: {urls}"
    return None


def check(nupkg: Path, rids: list[str], docs: dict[str, bytes],
          staged: "dict[str, list[str]] | None" = None) -> None:
    """The packed package: its assemblies, targets, README, licences, and every RID's libraries;
    with ``staged`` (rid -> the files stage() put in runtimes/<rid>/native/) each of those too
    (on Windows the VC++ runtime DLLs of the archive)."""
    with zipfile.ZipFile(nupkg) as z:
        names = set(z.namelist())
        # buildTransitive/: a build for one runtime keeps the plugins in depz-engines/
        need = {"lib/netstandard2.1/Depz.Camera.Sdk.dll", "lib/net8.0/Depz.Camera.Sdk.dll", "README.md",
                "buildTransitive/Depz.Camera.Sdk.targets", "tools/depz-camera.sh", "tools/depz-camera.cmd"}
        for rid in rids:
            need |= {f"runtimes/{rid}/native/{n}" for n in lib_names(rid)}
            need.add(f"runtimes/{rid}/native/{command_name(rid)}")
            need |= {f"runtimes/{rid}/native/{n}" for n in (staged or {}).get(rid, [])}
        need |= {f"licenses/{k}" for k in docs}
        missing = sorted(need - names)
        if missing:
            raise SystemExit(f"{nupkg.name} lacks: {', '.join(missing)}")
        unknown = sorted({n.split("/")[1] for n in names if n.startswith("runtimes/")} - set(PLATFORMS.values()))
        if unknown:
            raise SystemExit(f"{nupkg.name}: runtimes the package never carries: {', '.join(unknown)}")
        changed = sorted(k for k, b in docs.items() if z.read(f"licenses/{k}") != b)
        if changed:
            raise SystemExit(f"{nupkg.name}: licenses/ differ from the archives' share/doc/depz: {', '.join(changed)}")
        nuspec = [n for n in names if n.endswith(".nuspec") and "/" not in n]
        if len(nuspec) != 1:
            raise SystemExit(f"{nupkg.name}: {len(nuspec)} nuspec files at its root")
        license_problem = nuspec_license_problem(z.read(nuspec[0]).decode("utf-8"))
        if license_problem:
            raise SystemExit(f"{nupkg.name}: {license_problem}")
        extra = sorted(n for n in names if n.startswith("licenses/") and n[len("licenses/"):] not in docs)
        if extra:
            raise SystemExit(f"{nupkg.name}: licenses/ has files the archives do not: {', '.join(extra)}")
        # the managed assemblies carry no path of the packing machine (PathMap in
        # Directory.Build.props): the same bytes from any checkout
        leaks = sorted(n for n in names if n.startswith("lib/") and n.endswith(".dll")
                       and str(REPO).encode() in z.read(n))
        if leaks:
            raise SystemExit(f"{nupkg.name}: {', '.join(leaks)} embed the packing checkout's path {REPO}")


def main(argv: "list[str] | None" = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0], allow_abbrev=False)
    ap.add_argument("--archives", type=Path, required=True, help="folder with the native release archives (searched recursively)")
    ap.add_argument("--version", required=True, help="the release's version as the archives name it (PEP 440: 0.3.0rc1)")
    ap.add_argument("--out", type=Path, default=REPO / "build" / "csharp" / "nupkg")
    ap.add_argument("--allow-missing", action="store_true", help="pack whatever platforms are there (development)")
    ap.add_argument("--dotnet", default="dotnet")
    args = ap.parse_args(argv)

    archives: dict[str, Path] = {}
    for p in sorted(args.archives.rglob("depz-sdk-native-*")):
        m = ARCHIVE.match(p.name)
        if m:
            if m["platform"] in REFUSED:
                raise SystemExit(f"{p.name}: {REFUSED[m['platform']]}")
            if m["version"] != args.version:
                raise SystemExit(f"{p.name}: version {m['version']}, packing {args.version}")
            archives[m["platform"]] = p
    absentable = absentable_platforms()
    for pl in sorted(absentable - set(archives)):
        print(f"{PLATFORMS[pl]}: no archive of {pl} (a nonblocking or optional platform: left out of the package)")
    missing = [pl for pl in PLATFORMS if pl not in archives and pl not in OPTIONAL and pl not in absentable]
    if missing and not args.allow_missing:
        raise SystemExit(f"no archive for {', '.join(missing)} in {args.archives}")
    if not archives:
        raise SystemExit(f"no native archive in {args.archives}")

    staging = REPO / "build" / "csharp" / "nupkg-staging"
    if staging.exists():
        shutil.rmtree(staging)
    runtimes = staging / "runtimes"
    per_archive, staged = {}, {}
    for platform, archive in archives.items():
        rid = PLATFORMS[platform]
        files, per_archive[archive.name] = stage(archive, rid, runtimes)
        staged[rid] = files
        if rid == "osx-arm64":
            check_macos_minimum(runtimes / rid / "native")
        print(f"{rid}: {len(files)} files from {archive.name}")
    docs = same_docs(per_archive)
    licenses = staging / "licenses"
    for rel, data in docs.items():
        (licenses / rel).parent.mkdir(parents=True, exist_ok=True)
        (licenses / rel).write_bytes(data)
    for f in staging.rglob("*"):
        if f.is_file():
            os.utime(f, (STAGED_MTIME, STAGED_MTIME))

    version = nuget_version(args.version)
    args.out.mkdir(parents=True, exist_ok=True)
    subprocess.run([args.dotnet, "pack", str(PROJECT), "-c", "Release", f"-p:Version={version}",
                    f"-p:DepzRuntimesDir={runtimes}", f"-p:DepzLicenseDir={licenses}", "-o", str(args.out)], check=True)
    nupkg = args.out / f"Depz.Camera.Sdk.{version}.nupkg"
    check(nupkg, [PLATFORMS[p] for p in archives], docs, staged)
    print(f"packed {nupkg}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
