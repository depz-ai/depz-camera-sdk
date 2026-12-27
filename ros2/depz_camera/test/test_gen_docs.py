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
Test scripts/gen_docs.py: the pages follow the README, and --check refuses what does not hold.

Every case runs the script on a copy of packages/depz-camera-ros2 (the README, docs/ and the
package) in a temporary folder, with the README changed
by one edit, so the real pages are never touched.

    python3 test/test_gen_docs.py          # CTest runs it as docs_generator
"""

from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

PACKAGE = Path(__file__).resolve().parent.parent
ROOT = PACKAGE.parent  # the README and docs/ are beside the package's folder
RUN_SECTION = '## Run\n'


def check(edit=lambda readme: readme, edit_intro=lambda intro: intro) -> tuple[int, str]:
    """
    Return (exit code, output) of `gen_docs.py --check` on a copy of the package.

    The copy's README went through `edit`, its intro.md through `edit_intro`.
    """
    with tempfile.TemporaryDirectory() as folder:
        copy = Path(folder) / ROOT.name
        shutil.copytree(ROOT, copy, ignore=shutil.ignore_patterns('__pycache__'))
        readme, intro = copy / 'README.md', copy / 'docs' / 'intro.md'
        readme.write_text(edit(readme.read_text(encoding='utf-8')), encoding='utf-8')
        intro.write_text(edit_intro(intro.read_text(encoding='utf-8')), encoding='utf-8')
        run = subprocess.run(
            [sys.executable, '-B', str(copy / PACKAGE.name / 'scripts/gen_docs.py'), '--check'],
            capture_output=True,
            text=True,
        )
        return run.returncode, run.stdout


def in_run(text: str):
    """Return an edit that adds `text` right under the README's `## Run`."""
    return lambda readme: readme.replace(RUN_SECTION, RUN_SECTION + '\n' + text + '\n', 1)


class GenDocsCheck(unittest.TestCase):
    def test_the_committed_pages_are_what_the_readme_makes(self):
        self.assertEqual(check(), (0, 'ros2 docs up to date\n'))

    def test_an_edited_readme_makes_its_page_stale(self):
        code, output = check(in_run('A new sentence.'))
        self.assertEqual(code, 1)
        self.assertIn('guide.md', output)
        self.assertNotIn('install.md', output)

    def test_a_link_to_no_heading_is_refused(self):
        code, output = check(in_run('See [nothing](#no-such-heading).'))
        self.assertEqual(code, 1)
        self.assertIn('#no-such-heading', output)

    def test_a_link_to_no_file_is_refused(self):
        code, output = check(in_run('See [nothing](launch/no_such.launch.py).'))
        self.assertEqual(code, 1)
        self.assertIn('launch/no_such.launch.py', output)

    def test_a_launch_argument_the_file_does_not_declare_is_refused(self):
        code, output = check(
            in_run(
                '```bash\nros2 launch depz_camera depz_cameras.launch.py no_such_argument:=1\n```'
            )
        )
        self.assertEqual(code, 1)
        self.assertIn('no_such_argument', output)

    def test_a_parameter_the_node_does_not_declare_is_refused(self):
        code, output = check(
            in_run(
                '```bash\nros2 run depz_camera camera_node --ros-args -p no_such_parameter:=1\n```'
            )
        )
        self.assertEqual(code, 1)
        self.assertIn('no_such_parameter', output)

    def test_a_code_span_over_a_line_break_in_the_readme_is_refused(self):
        code, output = check(
            in_run('The node says `points: somebody\nlistens` and the span runs over the break.')
        )
        self.assertEqual(code, 1)
        self.assertIn('README.md:', output)
        self.assertIn('runs over a line break', output)

    def test_a_code_span_over_a_line_break_in_the_intro_is_refused(self):
        code, output = check(edit_intro=lambda intro: intro + '\nA span `over\nthe break`.\n')
        self.assertEqual(code, 1)
        self.assertIn('docs/intro.md:', output)

    def test_code_spans_that_stay_on_their_lines_are_not_refused(self):
        spans = (
            'Two spans `one` and ``two with ` inside`` on a line, then\n`another` on the next.\n\n'
            '```bash\necho `date` `\n```\n\n- `a`\n- `b`'
        )
        # stale (the guide page is not rewritten), but no span is wrong
        _, output = check(in_run(spans))
        self.assertNotIn('line break', output)

    def test_troubleshooting_and_limitations_are_on_the_guide_page_alone(self):
        pages = {
            name: (ROOT / 'docs' / name).read_text(encoding='utf-8')
            for name in ('install.md', 'guide.md', 'examples.md')
        }
        for heading in ('## Troubleshooting', '## Limitations'):
            self.assertEqual(
                [name for name, text in pages.items() if heading in text.splitlines()],
                ['guide.md'],
            )

    def test_a_section_that_goes_to_no_page_is_refused(self):
        code, output = check(lambda readme: readme + '\n## Changelog\n\nNothing yet.\n')
        self.assertEqual(code, 1)
        self.assertIn('## Changelog', output)

    def test_the_site_rules_refuse_what_the_site_cannot_show(self):
        cases = {  # an edit of the README -> what the output must name
            'A log:\n\n```\n[INFO] no language\n```': 'a code block without a language',
            'A picture: ![rviz](rviz.png)': 'a picture',
            '# A second title': 'one `# ` title',
            'Built in /home/someone/ws.': '`/home/` is not for the public',
            '<!-- the unit QX7R4K2M9P was used -->': '`QX7R4K2M9P` is not for the public',
            'See native-private for it.': '`native-private` is not for the public',
        }
        for text, said in cases.items():
            with self.subTest(text=text):
                code, output = check(in_run(text))
                self.assertEqual(code, 1)
                self.assertIn(said, output)

    def test_install_must_name_the_sdk_version(self):
        xml = (PACKAGE / 'package.xml').read_text(encoding='utf-8')
        version = re.search(r'<version>([^<]+)</version>', xml).group(1)

        def unnamed(readme):
            self.assertIn(f'**{version}**', readme)  # set_version.py writes it at every release
            return readme.replace(f'**{version}**', '**the same**')

        code, output = check(unnamed)
        self.assertEqual(code, 1)
        self.assertIn('does not name the SDK version', output)

    def test_a_private_word_in_the_intro_is_refused(self):
        code, output = check(edit_intro=lambda intro: intro + '\nTODO: write more.\n')
        self.assertEqual(code, 1)
        self.assertIn('intro.md:', output)


if __name__ == '__main__':
    unittest.main()
