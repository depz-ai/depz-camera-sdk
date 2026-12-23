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
Run `save_calibration` with no camera (the SDK's test switch lists none).

It needs a camera to read, so here: the usage, and no camera is a failure in the program's own line
that writes no file. The file it writes is the node's calibration:= input, which
test_calibration_file.cpp checks with the same JSON (Calibration::to_json, the serial under depz).

    python3 test/test_save_calibration.py SAVE_CALIBRATION   # CTest runs it as save_calibration
"""

import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

SAVE_CALIBRATION = sys.argv.pop(1)


def save(*words) -> tuple[int, str]:
    """Return (exit code, stderr) of one run that sees no camera."""
    environment = dict(os.environ, DEPZ_TEST_NO_DEVICES='1')
    run = subprocess.run(
        [SAVE_CALIBRATION, *words], env=environment, capture_output=True, text=True, timeout=60
    )
    return run.returncode, run.stderr


class SaveCalibration(unittest.TestCase):

    def test_usage(self):
        self.assertEqual(save('--help')[0], 0)
        for words in ((), ('a', 'b', 'c'), ('--bogus', 'f.json')):
            code, err = save(*words)
            self.assertEqual(code, 2, words)
            self.assertIn('usage: save_calibration', err)

    def test_no_camera_writes_no_file(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'calibration.json'
            code, err = save(str(path))
            self.assertEqual(code, 1, err)
            self.assertRegex(err, r'^save_calibration: ')
            self.assertFalse(path.exists())


if __name__ == '__main__':
    unittest.main()
