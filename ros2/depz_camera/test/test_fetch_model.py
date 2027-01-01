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
Run `fetch_model` as a user runs it, with a home of its own (nothing goes into the user's cache).

What needs no network: the classical matcher (no files), `none`, the usage. Negative controls: a
model the SDK does not know and too many words fail with the program's own line. A neural model's
download is the SDK's own (its tests), not repeated here.

    python3 test/test_fetch_model.py FETCH_MODEL      # CTest runs it as fetch_model
"""

import os
import subprocess
import sys
import tempfile
import unittest

FETCH_MODEL = sys.argv.pop(1)


def fetch(*words) -> tuple[int, str, str]:
    """Return (exit code, stdout, stderr) of one run in a home of its own."""
    with tempfile.TemporaryDirectory() as home:
        environment = dict(os.environ, HOME=home, XDG_CACHE_HOME=f'{home}/.cache')
        run = subprocess.run(
            [FETCH_MODEL, *words], env=environment, capture_output=True, text=True, timeout=60
        )
    return run.returncode, run.stdout, run.stderr


class FetchModel(unittest.TestCase):

    def test_the_classical_matcher_has_no_files(self):
        code, out, err = fetch('sgbm', '360x640')
        self.assertEqual(code, 0, err)
        self.assertRegex(out, r'^sgbm 360x640: 0 file\(s\) in the cache')

    def test_none_downloads_nothing(self):
        code, out, err = fetch('none')
        self.assertEqual(code, 0, err)
        self.assertIn('nothing to download', out)

    def test_an_unknown_model_fails(self):
        code, out, err = fetch('no-such-model', 'v1')
        self.assertEqual(code, 1, out)
        self.assertRegex(err, r'^fetch_model: ')

    def test_an_unknown_model_without_a_variant_is_named(self):
        code, out, err = fetch('lite-any-sterio')
        self.assertEqual(code, 1, out)
        self.assertIn('no depth_model lite-any-sterio (one of: ', err)
        self.assertIn('lite-any-stereo', err)

    def test_prepare_of_the_classical_matcher_needs_nothing(self):
        code, out, err = fetch('--prepare', 'sgbm', '360x640')
        self.assertEqual(code, 0, err)
        self.assertRegex(out, r'^sgbm 360x640: 0 file\(s\) in the cache')

    def test_prepare_of_an_unknown_model_fails(self):
        code, out, err = fetch('--prepare', 'no-such-model', 'v1')
        self.assertEqual(code, 1, out)
        self.assertRegex(err, r'^fetch_model: ')

    def test_usage(self):
        self.assertEqual(fetch('--help')[0], 0)
        code, _, err = fetch('a', 'b', 'c', 'd')
        self.assertEqual(code, 2)
        self.assertIn('usage: fetch_model', err)
        self.assertEqual(fetch('--prepar')[0], 2)


if __name__ == '__main__':
    unittest.main()
