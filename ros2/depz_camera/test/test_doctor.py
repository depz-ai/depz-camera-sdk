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
Run the `doctor` program as a user runs it, on a computer with no camera.

DEPZ_TEST_NO_DEVICES (the SDK's own switch for tests) makes the SDK list no real camera and touch
no device, so the cases are the same where a camera is plugged in. The SDK's stand-in camera plays
a recording as a camera for the one case that has one. A negative control for each thing the
program reports on: an empty ROS package index, and a package index that has one of the packages. A
version that disagrees with the SDK library cannot be made here (there is one SDK), so that line is
read by eye.

    python3 test/test_doctor.py DOCTOR [RECORDING]      # CTest runs it as doctor
"""

import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

PACKAGE = Path(__file__).resolve().parent.parent
DOCTOR = sys.argv.pop(1)
RECORDING = Path(
    sys.argv.pop(1)
    if len(sys.argv) > 1
    else PACKAGE.parents[2] / 'contracts' / 'recording' / 'tiny_stereo.mkv'
)
VERSION = PACKAGE.joinpath('package.xml').read_text().split('<version>')[1].split('</version>')[0]


def doctor(*, ros_distro='humble', ament_prefix_path='', **more) -> tuple[int, list[str]]:
    """
    Return (exit code, lines) of one run: no real camera.

    ROS_DISTRO and the package index are as given (None: unset).
    """
    environment = {
        name: value
        for name, value in os.environ.items()
        if name not in ('ROS_DISTRO', 'DEPZ_RECALIBRATION')
    }
    environment.update(DEPZ_TEST_NO_DEVICES='1', AMENT_PREFIX_PATH=ament_prefix_path, **more)
    if ros_distro:
        environment['ROS_DISTRO'] = ros_distro
    run = subprocess.run([DOCTOR], env=environment, capture_output=True, text=True, timeout=60)
    return run.returncode, run.stdout.splitlines()


def starting(lines: list[str], text: str) -> list[str]:
    return [line for line in lines if line.startswith(text)]


class Doctor(unittest.TestCase):
    def test_no_camera_is_the_one_fail(self):
        code, lines = doctor()
        self.assertEqual(code, 1)
        self.assertEqual(
            lines[0], f'OK    versions: package {VERSION}, SDK library {VERSION}, ROS humble'
        )
        failed = [line.split('  ')[1] for line in starting(lines, 'FAIL')]
        self.assertEqual(failed[0], 'no camera: the SDK sees none')
        # a plugged-in camera's node this user may not open: the machine's, not the test's
        self.assertTrue(all(what.startswith('/dev/video') for what in failed[1:]), failed)
        self.assertIn('doctor: ', lines[-1])
        self.assertIn('1 FAIL', lines[-1])
        self.assertTrue(
            any(
                line.startswith('OK    releases')
                and 'https://github.com/depz-ai/depz-camera-sdk/releases' in line
                for line in lines
            )
        )

    def test_the_engines_line_says_what_the_default_runs(self):
        _, lines = doctor()
        line = ''.join(starting(lines, 'OK    depth engines the SDK runs: '))
        self.assertRegex(
            line, r'depth_model:=default is (\S+ \S+ on \S+|the classical matcher sgbm)'
        )

    def test_optional_packages_warn_with_the_apt_line_and_never_fail(self):
        code, lines = doctor(ros_distro='jazzy')
        warned = starting(lines, 'WARN  ')
        for apt in (
            'ros-jazzy-image-transport-plugins',
            'ros-jazzy-depth-image-proc',
            'ros-jazzy-rviz2',
        ):
            self.assertTrue(any(f'sudo apt install {apt}' in line for line in warned), apt)
        self.assertEqual(len([line for line in warned if 'sudo apt install' in line]), 4)
        self.assertEqual(code, 1)  # the camera's FAIL, not these

    def test_an_installed_optional_package_is_reported_with_its_version(self):
        with tempfile.TemporaryDirectory() as prefix:
            index = Path(prefix, 'share', 'ament_index', 'resource_index', 'packages')
            index.mkdir(parents=True)
            (index / 'compressed_image_transport').touch()
            Path(prefix, 'share', 'compressed_image_transport').mkdir()
            Path(prefix, 'share', 'compressed_image_transport', 'package.xml').write_text(
                '<package><version>9.8.7</version></package>'
            )
            _, lines = doctor(ament_prefix_path=prefix)
        self.assertIn('OK    compressed_image_transport 9.8.7', lines)
        self.assertEqual(len(starting(lines, 'WARN  compressed_image_transport')), 0)
        self.assertEqual(len(starting(lines, 'WARN  compressed_depth_image_transport')), 1)

    def test_ros_not_switched_on_is_a_warn_on_the_version_line(self):
        _, lines = doctor(ros_distro=None)
        self.assertTrue(lines[0].startswith('WARN  versions: package'))
        self.assertIn('source /opt/ros/<distro>/setup.bash', lines[0])

    def test_recalibration_is_the_nodes_parameter(self):
        _, lines = doctor(DEPZ_RECALIBRATION='off')
        self.assertEqual(
            len(starting(lines, 'WARN  DEPZ_RECALIBRATION=off is not read by the node')), 1
        )
        _, lines = doctor()
        self.assertEqual(
            len(starting(lines, "OK    recalibration: the node's parameter recalibration")), 1
        )

    @unittest.skipUnless(
        RECORDING.exists(),
        'no stereo recording to play as a camera (give one: the second argument)',
    )
    def test_a_camera_the_sdk_can_use_leaves_no_fail(self):
        with tempfile.TemporaryDirectory() as folder:
            stand_in = Path(folder, 'stand_in.json')
            stand_in.write_text(json.dumps({'recording': str(RECORDING)}))
            code, lines = doctor(DEPZ_TEST_STAND_IN_CAMERA=str(stand_in))
        self.assertEqual(starting(lines, 'FAIL'), [])
        self.assertEqual(code, 0)
        self.assertEqual(len(starting(lines, 'OK    cameras the SDK can use: ')), 1)


if __name__ == '__main__':
    unittest.main()
