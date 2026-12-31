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
Test the robot description (urdf/): the macro on every model, as a robot's URDF uses it.

xacro makes the URDF of the example robot for each model in the macro's table, and the URDF is held
to what the pairing with the node needs: the joint `parent -> <name>_link`, the link with its box
and inertia, no optical frame in it (the node owns those, from the camera's own calibration, so no
frame has two parents) unless optical_frames:=true (a simulation without the node), and
`check_urdf` (urdfdom, the parser robot_state_publisher uses) reads it.
Negative control: an unknown model stops xacro with a message that names it and lists the models.
In the monorepo the table's baselines are held to the SDK's camera catalog
(contracts/camera_models.json). Exit 77 (CTest: skipped) when xacro is not on PATH.

    # CTest runs it as description; source /opt/ros/<distro>/setup.bash first
    python3 test/test_description.py
"""

import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock
import xml.etree.ElementTree as ET

URDF = Path(__file__).resolve().parent.parent / 'urdf'
MACRO, EXAMPLE = URDF / 'depz_camera.urdf.xacro', URDF / 'example_robot.urdf.xacro'
LAUNCH = URDF.parent / 'launch' / 'depz_description.launch.py'
MODELS = {
    key: (float(baseline), float(width))
    for key, baseline, width in re.findall(
        r'(\w+)=dict\(baseline=([\d.]+), width=([\d.]+),', MACRO.read_text()
    )
}
CATALOG = next(
    (
        parent / 'contracts' / 'camera_models.json'
        for parent in MACRO.parents
        if (parent / 'contracts' / 'camera_models.json').exists()
    ),
    None,
)


def xacro(file: Path, *arguments: str) -> subprocess.CompletedProcess:
    return subprocess.run(
        ['xacro', str(file), *arguments], capture_output=True, text=True, timeout=60
    )


def check_urdf(urdf: str) -> str:
    """Run urdfdom's check_urdf on the URDF; the test fails if it will not parse."""
    if not shutil.which('check_urdf'):
        return ''
    with tempfile.NamedTemporaryFile('w', suffix='.urdf') as file:
        file.write(urdf)
        file.flush()
        run = subprocess.run(['check_urdf', file.name], capture_output=True, text=True, timeout=60)
    assert run.returncode == 0 and 'Successfully Parsed XML' in run.stdout, run.stdout + run.stderr
    return run.stdout


class Description(unittest.TestCase):
    def test_the_table_has_the_models_of_the_catalog(self):
        self.assertEqual(
            set(MODELS),
            {
                'minima',
                'clarity',
                'varius_ultra_short',
                'varius_v_ultra_short',
                'varius_short',
                'varius_regular',
                'varius_long',
            },
        )

    def test_every_model(self):
        for model, (baseline, width) in MODELS.items():
            with self.subTest(model=model):
                run = xacro(EXAMPLE, f'model:={model}', 'name:=cam')
                self.assertEqual(run.returncode, 0, run.stderr)
                self.assertNotIn('warning', run.stderr.lower())
                robot = ET.fromstring(run.stdout)
                links = {link.get('name'): link for link in robot.iter('link')}
                # the body only: no optical frame
                self.assertEqual(set(links), {'base_link', 'cam_link'})
                self.assertFalse(
                    [
                        n
                        for n in (*links, *(j.get('name') for j in robot.iter('joint')))
                        if 'optical' in n
                    ]
                )
                (joint,) = robot.iter('joint')
                self.assertEqual((joint.get('name'), joint.get('type')), ('cam_mount', 'fixed'))
                self.assertEqual(
                    (joint.find('parent').get('link'), joint.find('child').get('link')),
                    ('base_link', 'cam_link'),
                )
                body = links['cam_link']
                depth, box_width, height = map(
                    float, body.find('visual/geometry/box').get('size').split()
                )
                self.assertEqual(box_width, width)
                self.assertEqual(
                    body.find('visual/geometry/box').get('size'),
                    body.find('collision/geometry/box').get('size'),
                )
                # the left eye is the link's origin, the right one at y = -baseline
                x, y, z = map(float, body.find('visual/origin').get('xyz').split())
                # the box is behind the lenses
                self.assertLessEqual(x + depth / 2, 0)
                self.assertTrue(
                    y - box_width / 2 < -baseline < 0 < y + box_width / 2, (y, box_width, baseline)
                )
                self.assertGreater(float(body.find('inertial/mass').get('value')), 0)
                inertia = body.find('inertial/inertia')
                ixx, iyy, izz = (float(inertia.get(k)) for k in ('ixx', 'iyy', 'izz'))
                self.assertTrue(
                    0 < ixx
                    and 0 < iyy
                    and 0 < izz
                    and ixx < iyy + izz
                    and iyy < ixx + izz
                    and izz < ixx + iyy
                )  # physical
                check_urdf(run.stdout)

    def test_the_measured_housings(self):
        # (width, depth, height) of the housing and the left eye's axis from its middle, metres
        measured = {
            'minima': ((0.0823, 0.0169, 0.021), 0.0306),
            'varius_regular': ((0.139, 0.0234, 0.033), 0.0525),
        }
        for model, ((width, depth, height), eye_y) in measured.items():
            with self.subTest(model=model):
                run = xacro(EXAMPLE, f'model:={model}', 'name:=cam')
                self.assertEqual(run.returncode, 0, run.stderr)
                body = next(
                    link for link in ET.fromstring(run.stdout).iter('link')
                    if link.get('name') == 'cam_link'
                )
                size = tuple(map(float, body.find('visual/geometry/box').get('size').split()))
                self.assertEqual(size, (depth, width, height))
                x, y, z = map(float, body.find('visual/origin').get('xyz').split())
                self.assertAlmostEqual(x, -depth / 2)
                self.assertAlmostEqual(y, -eye_y)
                self.assertEqual(z, 0)

    def test_optical_frames_for_a_simulation(self):
        for model, (baseline, _) in MODELS.items():
            with self.subTest(model=model):
                run = xacro(EXAMPLE, f'model:={model}', 'name:=cam', 'optical_frames:=true')
                self.assertEqual(run.returncode, 0, run.stderr)
                robot = ET.fromstring(run.stdout)
                joints = {j.get('name'): j for j in robot.iter('joint')}
                left, right = joints['cam_left_optical_joint'], joints['cam_right_optical_joint']
                self.assertEqual(
                    (left.find('parent').get('link'), left.find('child').get('link')),
                    ('cam_link', 'cam_left_optical_frame'),
                )
                self.assertEqual(
                    (right.find('parent').get('link'), right.find('child').get('link')),
                    ('cam_left_optical_frame', 'cam_right_optical_frame'),
                )
                roll, pitch, yaw = map(float, left.find('origin').get('rpy').split())
                self.assertAlmostEqual(roll, -1.5707963, places=6)
                self.assertAlmostEqual(pitch, 0)
                self.assertAlmostEqual(yaw, -1.5707963, places=6)
                x, y, z = map(float, right.find('origin').get('xyz').split())
                self.assertEqual((x, y, z), (baseline, 0, 0))
                check_urdf(run.stdout)

    def test_two_cameras_in_one_robot(self):
        with tempfile.TemporaryDirectory() as folder:
            file = Path(folder) / 'robot.urdf.xacro'
            file.write_text(f"""<robot name="r" xmlns:xacro="http://www.ros.org/wiki/xacro">
  <xacro:include filename="{MACRO}"/>
  <link name="base_link"/>
  <xacro:depz_camera name="front" parent="base_link" model="minima">
    <origin xyz="0.2 0 0.1" rpy="0 0 0"/></xacro:depz_camera>
  <xacro:depz_camera name="rear" parent="base_link" model="varius_long">
    <origin xyz="-0.2 0 0.1" rpy="0 0 3.14159"/></xacro:depz_camera>
  <xacro:depz_camera name="top" parent="front_link">
    <origin xyz="0 0 0.05" rpy="0 0 0"/></xacro:depz_camera>
</robot>""")
            run = xacro(file)
            self.assertEqual(run.returncode, 0, run.stderr)
            self.assertEqual(
                {link.get('name') for link in ET.fromstring(run.stdout).iter('link')},
                {'base_link', 'front_link', 'rear_link', 'top_link'},
            )
            check_urdf(run.stdout)

    def test_an_unknown_model_stops_xacro(self):
        run = xacro(EXAMPLE, 'model:=bogus')
        self.assertNotEqual(run.returncode, 0)
        self.assertIn('unknown model bogus', run.stderr)
        self.assertTrue(all(model in run.stderr for model in MODELS), run.stderr)
        self.assertEqual(run.stdout, '')

    def test_every_launch_argument_reaches_the_description(self):
        try:
            from launch import LaunchContext
            from launch.launch_description_sources import PythonLaunchDescriptionSource
            from launch_ros.utilities import evaluate_parameters, normalize_parameters
        except ImportError:
            self.skipTest('no launch_ros')

        def urdf_of(**arguments):
            """Return the robot_description the launch file gives robot_state_publisher."""
            context = LaunchContext()
            context.launch_configurations.update(arguments)
            started = []
            # the launch file takes the stand-ins: no node starts, no installed package is needed
            with (
                mock.patch('launch_ros.actions.Node', lambda **given: started.append(given)),
                mock.patch(
                    'ament_index_python.packages.get_package_share_directory',
                    lambda _: str(URDF.parent),
                ),
            ):
                description = PythonLaunchDescriptionSource(str(LAUNCH)).get_launch_description(
                    context
                )
                declared.update(a.name for a in description.get_launch_arguments())
                for entity in description.entities:
                    entity.visit(context)
            ((parameters,),) = (
                evaluate_parameters(context, normalize_parameters(node['parameters']))
                for node in started
            )
            return parameters['robot_description']

        with tempfile.TemporaryDirectory() as folder:
            other = Path(folder) / 'other.urdf.xacro'
            other.write_text('<robot name="other"><link name="other_link"/></robot>')
            changed = {
                'name': 'front',
                'model': 'varius_long',
                'optical_frames': 'true',
                'urdf': str(other),
            }
            declared = set()
            default = urdf_of()
            self.assertEqual(declared, set(changed))
            for name, value in changed.items():
                with self.subTest(argument=name):
                    self.assertNotEqual(urdf_of(**{name: value}), default)

    @unittest.skipUnless(
        CATALOG,
        "the SDK's catalog (contracts/camera_models.json) is not here: not in the monorepo",
    )
    def test_the_baselines_are_the_catalogs(self):
        stereo = [
            model
            for model in json.loads(CATALOG.read_text())['camera_models']
            if model['camera_family'] in ('varius', 'minima', 'clarity')
        ]
        by_family = {
            family: {model['baseline_m'] for model in stereo if model['camera_family'] == family}
            for family in ('varius', 'minima', 'clarity')
        }
        table = {
            family: {
                baseline for key, (baseline, _) in MODELS.items() if key.split('_')[0] == family
            }
            for family in by_family
        }
        self.assertEqual(table, by_family)


if __name__ == '__main__':
    if not shutil.which('xacro'):
        print('SKIP: xacro is not on PATH (source /opt/ros/<distro>/setup.bash)')
        sys.exit(77)
    unittest.main()
