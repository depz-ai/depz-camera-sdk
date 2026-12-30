#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Run the native SDK's parity harness on the contract vectors and report each family.

    python3 tests/run_parity.py --build <cmake build dir> [--contracts <contracts dir>] [--reports]

The harness (tests/parity/parity.cpp, built as <build>/tests/parity) runs the vectors of
contracts/ - made by the Python reference - against the native library. This driver runs
it - or, with --reports, takes what the parity.* tests of the ctest run just made wrote into
<build>/parity-reports/: one part per family, every one of them there and newer than the harness -
and prints one line per vector family with the largest error per quantity. A family another test
compares says which ("compared elsewhere", with the place in brackets; "compared by <program>" when
ctest ran it, run_family_elsewhere.cmake); those not compared in this run are counted and named in the
last line, like the vectors of closed code in a build without the closed part ("closed part not in
this build: skipped") and of an engine that is not on this host. It fails when the harness fails, when
nothing compares a family ("not implemented"), when a file of contracts/ belongs to no family, or when a file that looks like vectors (*vectors*.json, *cases*.json,
manifest.json) is filed as data, as the C API or as not ported. Standard library only.
Without contracts it reports "contracts not found: skipped".
"""
from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
DEFAULT_CONTRACTS = HERE.parents[2] / "contracts"
VECTOR_NAME = re.compile(r"(^|/)([^/]*vectors[^/]*|[^/]*cases[^/]*|manifest)\.json$")


def merged_reports(folder: Path, exe: Path) -> tuple[dict | None, list[str]]:
    """The whole report from the parts ctest's parity.* entries wrote (tests/CMakeLists.txt), as
    one run of the harness writes it, and what is wrong with the parts."""
    names = (folder / "families.txt").read_text(encoding="utf-8").split()
    parts, problems = {}, []
    for part in ["unit"] + [f"family-{n}" for n in names]:
        path = folder / f"{part}.json"
        if not path.exists():
            problems.append(f"{path} is missing: ctest did not run parity.{part.removeprefix('family-')}")
        elif path.stat().st_mtime < exe.stat().st_mtime:
            problems.append(f"{path} is older than the harness: run ctest again")
        else:
            parts[part] = json.loads(path.read_text(encoding="utf-8"))
    if problems:
        return None, problems
    report = dict(parts["unit"])                # unknown, ambiguous: its own test case
    report["families"] = [f for n in names for f in parts[f"family-{n}"]["families"]]
    if len(report["families"]) != len(names) and report["state"] != "contracts not found: skipped":
        problems.append(f"{len(report['families'])} families reported, {len(names)} expected")
    problems += [f"parity.{k.removeprefix('family-')} failed" for k, r in parts.items() if r["state"] == "failed"]
    return report, problems


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(allow_abbrev=False, description=__doc__.split("\n\n")[0])
    ap.add_argument("--build", required=True, type=Path, help="the CMake build directory")
    ap.add_argument("--contracts", type=Path, default=DEFAULT_CONTRACTS, help="contracts/ of the reference")
    ap.add_argument("--reports", action="store_true",
                    help="the report of the ctest run just made (<build>/parity-reports/) instead of a run of the harness")
    args = ap.parse_args(argv)

    exe = args.build / "tests" / ("parity.exe" if os.name == "nt" else "parity")
    if not exe.exists():
        print(f"no harness at {exe}: build first (make native)", file=sys.stderr)
        return 2
    if args.reports:
        report, problems = merged_reports(args.build / "parity-reports", exe)
        if report is None:
            print("\n".join(f"FAIL: {p}" for p in problems))
            return 1
        return print_report(report, problems, args.contracts)
    with tempfile.TemporaryDirectory() as tmp:
        report_path = Path(tmp) / "parity_report.json"
        env = None
        if os.name == "nt":  # no RPATH on Windows: the libraries' DLLs (the build folder) on PATH
            env = dict(os.environ, PATH=str(args.build.resolve()) + os.pathsep + os.environ.get("PATH", ""))
        run = subprocess.run([str(exe), "--contracts", str(args.contracts), "--report", str(report_path),
                              "--no-intro"], capture_output=True, text=True, env=env)
        if not report_path.exists():
            print(run.stdout + run.stderr, file=sys.stderr)
            return run.returncode or 1
        report = json.loads(report_path.read_text(encoding="utf-8"))
    problems = []
    if run.returncode != 0:
        print(run.stdout[-4000:])
        problems.append(f"the harness exited with {run.returncode}")
    return print_report(report, problems, args.contracts)


def print_report(report: dict, problems: list[str], contracts: Path) -> int:
    if report["state"] == "contracts not found: skipped":
        print(f"parity: contracts not found: skipped ({contracts})")
        return 0

    problems = problems + [f"no family for {p}" for p in report["unknown"]]
    problems += [f"two families for {p}" for p in report["ambiguous"]]
    for fam in report["families"]:
        if fam["kind"] in ("data", "api", "not_ported"):
            problems += [f"{p} looks like vectors but is in the {fam['kind']} family {fam['name']}"
                         for p in fam["paths"] if VECTOR_NAME.search(p)]

    problems += [f"nothing compares the family {f['name']} ({f['vectors']} vectors)" for f in report["families"]
                 if f["kind"] == "vectors" and f["status"].startswith("not implemented: skipped")]
    uncompared: list[str] = []
    totals = {"passed": 0, "failed": 0, "xfail": 0}
    print(f"parity of the native SDK against {report['contracts']}")
    print(f"{'family':22} {'port':6} {'vectors':>8}  result")
    for fam in report["families"]:
        if fam["kind"] != "vectors":
            continue
        if fam["status"].startswith(("not implemented: skipped", "compared elsewhere: skipped", "closed part not in this build: skipped")):
            result = f"xfail {fam['vectors']} ({fam['status']})"
            totals["xfail"] += fam["vectors"]
            uncompared.append(fam["name"])
        else:
            result = f"passed {fam['passed']}, failed {fam['failed']}"
            if fam["status"].startswith("compared by "):
                result += f" ({fam['status'].rsplit(':', 1)[0]})"
            if fam.get("not_ported"):
                result += f", not ported {fam['not_ported']} (tools: {'; '.join(fam.get('notes', []))})"
            if fam.get("skipped"):
                why = fam.get("skipped_why") or "see the report's notes"
                result += f", xfail {fam['skipped']} ({why}: skipped)"
                totals["xfail"] += fam["skipped"]
                if not fam["passed"] and not fam["failed"]:
                    uncompared.append(fam["name"])
            totals["passed"] += fam["passed"]
            totals["failed"] += fam["failed"]
        print(f"{fam['name']:22} {fam['milestone']:6} {fam['vectors']:>8}  {result}")
        for quantity, err in sorted(fam.get("max_error", {}).items()):
            print(f"{'':31} max error {quantity}: {err:.3g}")
    others = [f"{f['name']} ({f['kind']}, {f['files']} files)" for f in report["families"] if f["kind"] != "vectors"]
    print("not vectors: " + ", ".join(others))
    print(f"total: {totals['passed']} passed, {totals['failed']} failed, {totals['xfail']} xfail")
    if uncompared:
        print(f"NOT COMPARED in this run, {len(uncompared)} families: {', '.join(uncompared)}")
    for p in problems:
        print(f"FAIL: {p}")
    return 1 if (problems or totals["failed"]) else 0


if __name__ == "__main__":
    sys.exit(main())
