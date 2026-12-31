#!/usr/bin/env python3

# Copyright 2026 DEPZ
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

"""
Cut the package's site pages out of its README.

README.md (in `packages/depz-camera-ros2/`, beside the package's folder, where the sensors' ROS 2
package keeps it) is the one full guide of `depz_camera`. The documentation on depz.ai has four
pages for it, as for the sensors' ROS 2 package: intro, install, guide, examples. `docs/intro.md`
is written by hand; the other three are the README's `## ` sections, dealt out by PAGES below,
with their links made to work from the new place:

    #anchor of a section that went to another page     ->  <page>.md#anchor
    a file or folder (depz_camera/launch/..., packaging)  ->  its URL in the public repository

A `<!-- doc-check: skip — reason -->` line above a code block is copied as it is. `--check` holds
more than the pages: every `ros2 launch depz_camera FILE.launch.py name:=value` of the README (and
`ros2 launch depz_description ...`) must name a launch file of that package and an argument it
declares, every `ros2 run depz_camera PROGRAM`
a program it builds, and every `-p name:=value` of such a line a parameter the node declares; every
link of the four pages must reach a page, a heading or a file; and no inline code span of the
README or of intro.md may run over a line break (the site's Markdown renderer breaks on it). The
site's own rules hold for the four pages too (site_problems): one `# ` title, on the first line; a
language on every code block; no picture; nothing private, comments included (they reach the site's
.md copies and llms-full.txt); and install.md names the SDK version the package needs, its own
(package.xml).

    python3 scripts/gen_docs.py   # write ../docs/install.md, ../docs/guide.md, ../docs/examples.md
    # exit 1 when a page is stale or something above does not hold
    python3 scripts/gen_docs.py --check

Standard library only: no ROS, no SDK. CTest runs it as `docs_current` (test/test_gen_docs.py tests
it).
"""

from __future__ import annotations

import argparse
import ast
from collections.abc import Iterator
from pathlib import Path
import posixpath
import re
import shlex
import sys

PACKAGE = Path(__file__).resolve().parent.parent
ROOT = PACKAGE.parent  # packages/depz-camera-ros2: the README, docs/ and the package's folder
README, DOCS = ROOT / 'README.md', ROOT / 'docs'
PUBLIC_URL = 'https://github.com/depz-ai/depz-camera-sdk'
ROOT_IN_PUBLIC_REPOSITORY = 'ros2'  # scripts/mirror_public_sources.py ROS2_OUT
HEADER = (
    '<!-- SPDX-License-Identifier: Apache-2.0 -->\n'
    '<!-- generated from ../README.md: edit that page -->\n'
)

# page -> (title, the lead under it, the README's `## ` sections it carries, in the page's order)
PAGES: dict[str, tuple[str, str, tuple[str, ...]]] = {
    'install.md': (
        'ROS 2 — install',
        'From an empty Ubuntu to depth from the camera in five steps: ROS 2 (Humble or Jazzy), '
        "the package's `.deb`,\n"
        'the camera, `doctor` and the first depth; then the optional GPU engine pack, the '
        'compression plugins and the build\n'
        'from source.',
        ('Install',),
    ),
    'guide.md': (
        'ROS 2 — guide',
        'The guide to the `depz_camera` node: starting it, its parameters, the topics, depth on '
        'the CPU and the GPU,\n'
        "the point cloud, mounting the camera on a robot, stopping it with Nav2's Collision "
        'Monitor, RViz,\n'
        'taking the stereo pair from ROS, QoS, reliability and\n'
        '`/diagnostics`, and what to do when something goes wrong (troubleshooting) and what the '
        'package does not do yet\n'
        '(limitations). To get the package onto a machine first, see [Install](install.md).',
        (
            'Run',
            'One node, one camera',
            'Topics (relative to the namespace)',
            'Depth on the GPU',
            'Point cloud',
            'On a robot',
            'Path and map',
            'With Nav2 Collision Monitor',
            'RViz',
            'Input from ROS',
            'QoS',
            'Reliability',
            'Troubleshooting',
            'Limitations',
        ),
    ),
    'examples.md': (
        'ROS 2 — examples',
        'Commands to copy: one camera, a recording, several cameras, the point cloud here or on '
        'another computer,\n'
        "a simulator's stereo pair, mounting on a robot, RViz. They need the package built and "
        'switched on\n'
        '([Install](install.md)); each example names the [Guide](guide.md) section that has its '
        'details.',
        ('Examples',),
    ),
}
# the README's own: how it is tested, and its links to the package's files
LEFT_OUT = ('Test', 'More')

FENCE = re.compile(r'^\s*(`{3,}|~{3,})')
# a line that opens a block of its own: no span goes over it
BLOCK_START = re.compile(r'^\s*(#{1,6}\s|[-*+]\s|\d+[.)]\s|\||<!--)')
# a run of backticks, the same run closes it
CODE_SPAN = re.compile(r'(?<!`)(`+)(?!`)(.+?)(?<!`)\1(?!`)', re.S)
HEADING = re.compile(r'^(#{2,6})\s+(.+?)\s*$')
LINK = re.compile(r'(\]\()([^)\s]+)(\))')
URL = re.compile(r'[a-z][a-z0-9+.-]*:')  # https:, mailto:
# a work machine, closed code, notes
PRIVATE = re.compile(
    r'/home/|~/GIT\b|native-private|cameras-sdk-dev|\bTODO\b|\bFIXME\b'
    r'|\b(?=[A-Z0-9]*\d[A-Z0-9]*\d[A-Z0-9]*\d)'
    r'(?=[A-Z0-9]*[A-Z][A-Z0-9]*[A-Z][A-Z0-9]*[A-Z])[A-Z0-9]{10}\b'
)  # a unit's serial


def slug(heading: str) -> str:
    """Return the anchor GitHub gives a heading: the README's own `#links` are written with it."""
    text = re.sub(r'[^\w\s-]', '', heading.lower().replace('`', ''))
    return re.sub(r'\s', '-', text.strip())


def prose(lines: list[str]) -> Iterator[tuple[int, str]]:
    """Return the lines outside code blocks, with their index: a `## ` in a block is code."""
    inside = False
    for index, line in enumerate(lines):
        if FENCE.match(line):
            inside = not inside
        elif not inside:
            yield index, line


def sections(text: str) -> dict[str, list[str]]:
    """{`## ` title: its lines, heading included} of a page, in order."""
    lines, found, current = text.splitlines(), {}, None
    headings = {
        index: match.group(2)
        for index, line in prose(lines)
        if (match := HEADING.match(line)) and match.group(1) == '##'
    }
    for index, line in enumerate(lines):
        if index in headings:
            current = found.setdefault(headings[index], [])
        if current is not None:
            current.append(line)
    return found


def broken_spans(name: str, text: str) -> list[str]:
    """
    Return the inline code spans of a page that run over a line break, as `name:line: span`.

    The site's renderer breaks on them.
    """
    paragraphs: list[list[tuple[int, str]]] = [[]]
    previous = -2
    for index, line in prose(text.splitlines()):
        # a blank line, a new block, or a code block between
        if not line.strip() or BLOCK_START.match(line) or index != previous + 1:
            paragraphs.append([])
        if line.strip():
            paragraphs[-1].append((index, line))
        previous = index
    found = []
    for paragraph in paragraphs:
        joined = '\n'.join(line for _, line in paragraph)
        for span in CODE_SPAN.finditer(joined):
            if '\n' in span.group(2):
                found.append(
                    f'{name}:{paragraph[joined[: span.start()].count(chr(10))][0] + 1}: the code '
                    f'span {span.group(0)!r} runs over a line break'
                )
    return found


def anchors(lines: list[str]) -> list[str]:
    """
    Return the anchors of the headings of every depth in the lines, repeats kept.

    GitHub would number the repeats: a problem here.
    """
    return [slug(match.group(2)) for _, line in prose(lines) if (match := HEADING.match(line))]


def repository_link(target: str) -> str | None:
    """Return the public repository's URL of a file or folder beside the README, or None."""
    path, hash_, fragment = target.partition('#')
    relative = posixpath.normpath(path)
    if relative.startswith('..') or not (ROOT / relative).exists():
        return None
    kind = 'tree' if (ROOT / relative).is_dir() else 'blob'
    return f'{PUBLIC_URL}/{kind}/main/{ROOT_IN_PUBLIC_REPOSITORY}/{relative}{hash_}{fragment}'


def render(readme: str) -> tuple[dict[str, str], list[str]]:
    """{page name: its text} and what is wrong with the README for this split."""
    parts = sections(readme)
    dealt = {section for _, _, wanted in PAGES.values() for section in wanted}
    problems = [
        f'the README has no section `## {section}` (PAGES)'
        for section in sorted(dealt - parts.keys())
    ]
    problems += [
        f"the README's section `## {section}` goes to no page: add it to PAGES or LEFT_OUT"
        for section in parts
        if section not in dealt | set(LEFT_OUT)
    ]
    if problems:
        return {}, problems
    page_of: dict[str, str] = {}
    for page, (_, _, wanted) in PAGES.items():
        for section in wanted:
            for anchor in anchors(parts[section]):
                if anchor in page_of:
                    problems.append(
                        f'two headings make the anchor `#{anchor}` ({page_of[anchor]}, {page})'
                    )
                page_of[anchor] = page

    def rewrite(target: str, page: str) -> str:
        """
        Return a link target of the README as it must read on `page`.

        What leads nowhere is a problem.
        """
        if URL.match(target):
            return target
        if target.startswith('#'):
            if target[1:] not in page_of:
                problems.append(
                    f'{page}: `{target}` is no heading of a section that goes to a page'
                )
                return target
            return target if page_of[target[1:]] == page else page_of[target[1:]] + target
        url = repository_link(target)
        if url is None:
            problems.append(f'{page}: `{target}` is no file or folder of the package')
        return url or target

    pages = {}
    for page, (title, lead, wanted) in PAGES.items():
        body: list[str] = []
        for section in wanted:
            lines = parts[section]
            on_prose = {index for index, _ in prose(lines)}
            body += [
                LINK.sub(
                    lambda match: match.group(1) + rewrite(match.group(2), page) + match.group(3),
                    line,
                )
                if index in on_prose
                else line
                for index, line in enumerate(lines)
            ]
            while body and not body[-1]:
                body.pop()
            body.append('')
        pages[page] = f'{HEADER}# {title}\n\n{lead}\n\n' + '\n'.join(body)
    return pages, problems


def dead_links(pages: dict[str, str]) -> list[str]:
    """
    Return the links of the pages that reach nothing.

    A page of the four, or a heading of it, is all a relative link may name.
    """
    known = {name: set(anchors(text.splitlines())) for name, text in pages.items()}
    problems = []
    for name, text in pages.items():
        for _, line in prose(text.splitlines()):
            for target in (match.group(2) for match in LINK.finditer(line)):
                if URL.match(target):
                    continue
                page, _, fragment = target.partition('#')
                if (page or name) not in known or (
                    fragment and fragment not in known[page or name]
                ):
                    problems.append(f'{name}: the link `{target}` reaches no page or heading')
    return problems


def site_problems(pages: dict[str, str], version: str) -> list[str]:
    """
    Return what breaks the site's rules for its four pages.

    The site copies them byte for byte, comments and all.
    """
    problems = []
    for name, text in pages.items():
        lines = text.splitlines()
        titles = [index for index, line in prose(lines) if line.startswith('# ')]
        first = next(
            index
            for index, line in enumerate(lines)
            if line.strip() and not line.startswith('<!--')
        )
        if titles != [first]:
            problems.append(
                f'{name}: the page needs one `# ` title, on its first line (found on lines '
                f'{[index + 1 for index in titles]})'
            )
        opening, inside = [], False
        for index, line in enumerate(lines):
            if FENCE.match(line):
                if not inside:
                    opening.append(index)
                inside = not inside
        problems += [
            f'{name}:{index + 1}: a code block without a language'
            for index in opening
            if lines[index].strip().strip('`~') == ''
        ]
        problems += [
            f"{name}:{index + 1}: a picture (the site does not carry the package's pictures)"
            for index, line in prose(lines)
            if '![' in line
        ]
        problems += [
            f'{name}:{index + 1}: `{match.group(0)}` is not for the public'
            for index, line in enumerate(lines)
            for match in PRIVATE.finditer(line)
        ]
    if version not in pages.get('install.md', version):
        problems.append(
            f'install.md does not name the SDK version the package needs ({version}, package.xml)'
        )
    return problems


def package_facts() -> tuple[dict[tuple[str, str], set[str]], set[str], set[str]]:
    """
    Return what the packages declare.

    {(package, launch file): arguments} of depz_camera and depz_description, depz_camera's programs
    and its node's parameters.
    """
    arguments = {}
    for package in (PACKAGE, ROOT / 'depz_description'):
        for launch_file in sorted((package / 'launch').glob('*.launch.py')):
            table = next(
                node.value
                for node in ast.parse(launch_file.read_text()).body
                if isinstance(node, ast.Assign)
                and any(getattr(name, 'id', '') == 'ARGS' for name in node.targets)
            )
            arguments[(package.name, launch_file.name)] = {key.value for key in table.keys}
    programs = set(re.findall(r'add_executable\((\w+)', (PACKAGE / 'CMakeLists.txt').read_text()))
    sources = ''.join(path.read_text() for path in sorted((PACKAGE / 'src').glob('*.cpp')))
    declared = r'(?:(?:fixed|declare_parameter)<[^(]*>|settable)\(\s*"(\w+)"'
    parameters = set(re.findall(declared, sources))
    return arguments, programs, parameters


def command_problems(readme: str) -> list[str]:
    """Return the README's `ros2 launch` and `ros2 run` lines that the package does not declare."""
    arguments, programs, parameters = package_facts()
    problems = []
    for line in readme.replace('\\\n', ' ').splitlines():
        try:
            words = shlex.split(line, comments=True)
        except ValueError:  # a quote that closes on another line: prose, not a command
            continue
        if (
            len(words) < 4
            or words[0] != 'ros2'
            or words[2] not in ('depz_camera', 'depz_description')
            or words[1] not in ('launch', 'run')
        ):
            continue
        if words[1] == 'launch':  # name:=value words are launch arguments
            kind, known = 'launch file', arguments.get((words[2], words[3]))
            used = [
                word.partition(':=')[0]
                for word in words[4:]
                if ':=' in word and not word.startswith('-')
            ]
        else:  # -p name:=value pairs are the node's parameters; -r remaps are not
            ours = words[2] == 'depz_camera' and words[3] in programs
            kind, known = 'program', parameters if ours else None
            used = [
                word.partition(':=')[0] for flag, word in zip(words[3:], words[4:]) if flag == '-p'
            ]
        if known is None:
            problems.append(f'`{line.strip()}`: the package has no {kind} `{words[3]}`')
        problems += [
            f'`{line.strip()}`: `{words[3]}` has no `{name}`'
            for name in used
            if known is not None and name not in known
        ]
    return problems


def main() -> int:
    """Write the pages the README makes; with --check, say if they are current (1: not)."""
    parser = argparse.ArgumentParser(allow_abbrev=False, description=__doc__.split('\n\n')[0])
    parser.add_argument(
        '--check',
        action='store_true',
        help='exit 1 when a page differs from what the README makes now',
    )
    args = parser.parse_args()
    readme = README.read_text(encoding='utf-8')
    pages, problems = render(readme)
    problems += command_problems(readme) + broken_spans('README.md', readme)
    intro = DOCS / 'intro.md'
    if not intro.exists():
        problems.append('docs/intro.md, the page written by hand, is missing')
    else:
        problems += broken_spans('docs/intro.md', intro.read_text(encoding='utf-8'))
        if pages:
            four = {**pages, 'intro.md': intro.read_text(encoding='utf-8')}
            version = re.search(
                r'<version>([^<]+)</version>', (PACKAGE / 'package.xml').read_text()
            ).group(1)
            problems += dead_links(four) + site_problems(four, version)
    if problems:
        print('ROS 2 DOCS cannot be made from the README:', *problems, sep='\n  ')
        return 1
    stale = [
        name
        for name, text in pages.items()
        if not (DOCS / name).exists() or (DOCS / name).read_text(encoding='utf-8') != text
    ]
    if args.check:
        print(
            f"STALE ROS 2 DOCS: run scripts/gen_docs.py to write {', '.join(stale)}"
            if stale
            else 'ros2 docs up to date'
        )
        return 1 if stale else 0
    for name in stale:
        (DOCS / name).write_text(pages[name], encoding='utf-8', newline='\n')
    print(f"ros2 docs written: {', '.join(stale) or 'nothing changed'}")
    return 0


if __name__ == '__main__':
    sys.exit(main())
