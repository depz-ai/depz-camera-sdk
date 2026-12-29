#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Every function the installed headers export runs inside the exception guard.

c_api.md section 3: no C++ exception crosses the interface. The list of the
exported functions is generated from the headers (include/depz/*.h, their
DEPZ_API / DEPZ_INFERENCE_API / DEPZ_DEPTH_API declarations); each must have
a definition under src/, and the body of every one is one of:

  - ``return guarded(...)`` / ``return depz::detail::guarded(...)``
    (a status; common/abi.hpp maps every exception to one),
  - ``return engines_guarded(...)`` (the engines code: its EngineError, then
    guarded for the rest; engines/errors.hpp),
  - ``guarded_void(...)`` (a release: nothing to return),
  - ``return guarded_or(fallback, ...)`` (a value that is not a status),
  - ``DEPZ_CLOSED_CALL(...)`` (a closed entry point: guarded in the macro),
  - ``return depz_other(...)`` of another exported function (a forwarder: the
    arguments are plain values, the callee is guarded).

Usage: check_guarded.py <native package root>. Exit 1 with the list of the
functions that break the rule."""
import re
import sys
from pathlib import Path

API = r"DEPZ(?:_INFERENCE|_DEPTH)?_API"
DECL = re.compile(API + r"\s+[^;{()]*?\b(depz_\w+)\s*\(", re.S)
GUARDS = (
    re.compile(r"^return\s+(?:::)?(?:depz::detail::)?guarded\s*[(<]"),
    re.compile(r"^return\s+(?:::)?(?:depz::engines::)?engines_guarded\s*[(<]"),
    re.compile(r"^(?:::)?(?:depz::detail::)?guarded_void\s*\("),
    re.compile(r"^return\s+(?:::)?(?:depz::detail::)?guarded_or\s*[(<]"),
    re.compile(r"^DEPZ_CLOSED_CALL\s*\("),
)
FORWARD = re.compile(r"^return\s+(depz_\w+)\s*\(")


def strip_comments(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", lambda m: " " * len(m.group(0)), text, flags=re.S)
    return re.sub(r"//[^\n]*", "", text)


def exported(root: Path) -> list[str]:
    names = []
    for h in sorted((root / "include" / "depz").rglob("*.h")):
        names += DECL.findall(strip_comments(h.read_text(encoding="utf-8")))
    return sorted(set(names))


def body_at(text: str, brace: int) -> str:
    depth = 0
    for i in range(brace, len(text)):
        if text[i] == "{":
            depth += 1
        elif text[i] == "}":
            depth -= 1
            if depth == 0:
                return text[brace + 1:i]
    raise ValueError("unbalanced braces")


def definitions(root: Path) -> dict[str, list[tuple[str, str]]]:
    out: dict[str, list[tuple[str, str]]] = {}
    pattern = re.compile(API + r"\s+[^;{}()]*?\b(depz_\w+)\s*\(")
    for f in sorted((root / "src").rglob("*")):
        if f.suffix not in (".cpp", ".mm", ".cc"):
            continue
        text = strip_comments(f.read_text(encoding="utf-8"))
        for m in pattern.finditer(text):
            # the parameter list, then '{' (a definition) or ';' (a declaration)
            depth, i = 0, m.end() - 1
            while True:
                c = text[i]
                if c == "(":
                    depth += 1
                elif c == ")":
                    depth -= 1
                    if depth == 0:
                        break
                i += 1
            rest = text[i + 1:]
            j = len(rest) - len(rest.lstrip())
            if not rest[j:].startswith("{"):
                continue
            body = body_at(text, i + 1 + j).strip()
            line = text.count("\n", 0, m.start()) + 1
            out.setdefault(m.group(1), []).append((f"{f.relative_to(root)}:{line}", body))
    return out


def guarded(body: str, names: set) -> bool:
    if any(g.match(body) for g in GUARDS):
        return True
    m = FORWARD.match(body)
    if m and m.group(1) in names:
        # one statement only: return depz_x(...);
        return body.count(";") == 1
    return False


def main() -> int:
    root = Path(sys.argv[1] if len(sys.argv) > 1 else Path(__file__).resolve().parents[1])
    names = exported(root)
    defs = definitions(root)
    bad = []
    for name in names:
        found = defs.get(name, [])
        if not found:
            bad.append(f"{name}: no definition under src/")
            continue
        for where, body in found:
            if not guarded(body, set(names)):
                bad.append(f"{where}: {name} does not run inside the exception guard")
    if bad:
        print("\n".join(bad))
        print(f"{len(bad)} of {len(names)} exported functions break c_api.md section 3 "
              "(no C++ exception crosses the interface)")
        return 1
    print(f"all {len(names)} exported functions run inside the exception guard")
    return 0


if __name__ == "__main__":
    sys.exit(main())
