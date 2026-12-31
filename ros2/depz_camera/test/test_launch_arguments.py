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
Test the launch files: what a launch argument says reaches the nodes.

ros2 launch says nothing about an argument no launch file declares, nor about one that is declared
and not passed on: the value is ignored without a word. So every launch file of the package runs
here with every argument it declares (those of a file it includes too), alone and in a container,
with stand-ins for launch_ros's nodes that only keep what they are given: nothing is started. An
argument with the name of a parameter must be that parameter, value and type; any other one must
change something. A parameter of the node is an argument of depz_cameras.launch.py, or one of
PARAMS_FILE_ONLY. Exit 77 (CTest: skipped) without launch_ros.

    # CTest runs it as launch_arguments; source /opt/ros/<distro>/setup.bash first
    python3 test/test_launch_arguments.py
"""

from pathlib import Path
import re
import shutil
import sys
import tempfile
import unittest

try:
    from launch import LaunchContext
    from launch.launch_description_sources import PythonLaunchDescriptionSource
    import launch_ros.actions
    import launch_ros.descriptions
    from launch_ros.utilities import evaluate_parameters, normalize_parameters
except ImportError:
    print('SKIP: no launch_ros (source /opt/ros/<distro>/setup.bash)')
    sys.exit(77)

PACKAGE = Path(__file__).resolve().parent.parent
LAUNCH, SOURCES = PACKAGE / 'launch', PACKAGE / 'src'

ONE = {'cameras': 'cam=SERIAL'}
CLIP = {'cameras': 'cam=clip.mkv'}
ROS = {'cameras': 'cam=ros:/sim'}
SLAM = {**ONE, 'slam': 'true'}
MANUAL = {**ONE, 'auto_exposure': 'false'}

# argument -> (a value that is no launch file's default, the node's parameter of the same name as
# the node must get it, the other arguments it needs)
PARAMETERS = {
    'rectified': ('true', True, ROS),
    'approx_sync': ('true', True, ROS),
    'depth_model': ('sgbm', 'sgbm', ONE),
    'depth_variant': ('small', 'small', ONE),
    'depth_engine': ('onnx-cpu', 'onnx-cpu', ONE),
    'depth_threads': ('3', 3, ONE),
    'parent_frame': ('base_link', 'base_link', ONE),
    'mount_xyz': ('1,0,0.5', (1.0, 0.0, 0.5), ONE),
    'mount_rpy': ('0,0,1.5', (0.0, 0.0, 1.5), ONE),
    'publish_tf': ('false', False, ONE),
    'cloud_decimation': ('2', 2, ONE),
    'cloud_max_rate_hz': ('5', 5.0, ONE),
    'cloud_min_range_m': ('1', 1.0, ONE),
    'cloud_max_range_m': ('9', 9.0, ONE),
    'cloud_color': ('false', False, ONE),
    'cloud_time': ('true', True, ONE),
    'blind_range_m': ('2', 2.0, ONE),
    'blind_texture': ('6', 6.0, ONE),
    'recalibration': ('off', 'off', ONE),
    'recalibration_web_copy': ('false', False, ONE),
    'calibration': ('cal.json', 'cal.json', ONE),
    'auto_exposure': ('false', False, ONE),
    'exposure_priority': ('low_noise', 'low_noise', ONE),
    'exposure_min_ms': ('0.5', 0.5, ONE),
    'exposure_max_ms': ('5.5', 5.5, ONE),
    'gain_min': ('2.5', 2.5, ONE),
    'gain_max': ('20.5', 20.5, ONE),
    'exposure_ms': ('4.5', 4.5, MANUAL),
    'gain': ('7.5', 7.5, MANUAL),
    'white_balance_lock': ('true', True, ONE),
    'power_line_frequency': ('60', 60, ONE),
    'slam': ('true', True, ONE),
    # text that YAML reads as a number stays text
    'slam_map_file': ('12', '12', SLAM),
    'slam_base_frame': ('robot', 'robot', SLAM),
    'slam_publish_tf': ('false', False, SLAM),
    'slam_library': ('lib.so', 'lib.so', SLAM),
    'frame_rate': ('60', 60.0, ONE),
    'loop': ('false', False, CLIP),
    'camera_clock': ('false', False, ONE),
    'reconnect_timeout_s': ('7', 7.0, ONE),
    'stall_timeout_s': ('8', 8.0, ONE),
    'exit_on_failure': ('false', False, ONE),
}
# argument -> (a value that is no default, the other arguments): it is no parameter, and changes
# the nodes that are started
OTHERS = {
    'cameras': ('a=SERIAL', {}),
    'container': ('true', ONE),
    'respawn': ('true', ONE),
    'params_file': ('qos.yaml', ONE),
    'namespace': ('front', {}),
    'depth_transport': ('compressedDepth', {}),
    'color_transport': ('compressed', {}),
    'queue_size': ('9', {}),
}
# the node's parameters no launch argument gives, on purpose: a params_file does
PARAMS_FILE_ONLY = {
    'depth_max',
    'depth_quantization',
    'exposure_lock',
    'frame_prefix',
    'input_reliable',
    'png_level',
    'reconnect_period_s',
    'slam_map_frame',
    'slam_odom_frame',
    'sync_slop',
}
FROM_CAMERAS = {'input', 'serial', 'recording'}  # the entries of cameras:=


class Started:
    """The stand-in of a node or a container: what the launch file gave it."""

    def __init__(self, **given):
        self.given = given

    def resolved(self, context):
        """Return [what was given], the parameters as the node would get them, nodes inside too."""
        given = dict(self.given)
        inside = given.pop('composable_node_descriptions', [])
        given['parameters'] = evaluate_parameters(
            context, normalize_parameters(given.get('parameters', []))
        )
        return [given, *(one for node in inside for one in node.resolved(context))]


def start(file, arguments):
    """Return what the launch file starts with these arguments: [the keywords of each node]."""
    real = [
        (module, name, getattr(module, name))
        for module, name in (
            (launch_ros.actions, 'Node'),
            (launch_ros.actions, 'ComposableNodeContainer'),
            (launch_ros.descriptions, 'ComposableNode'),
        )
    ]
    context = LaunchContext()
    context.launch_configurations.update(arguments)
    out = []

    def walk(entities):
        for entity in entities or []:
            if isinstance(entity, Started):
                out.extend(entity.resolved(context))
            else:
                walk(entity.visit(context))

    for module, name, _ in real:
        setattr(module, name, Started)
    try:
        walk([PythonLaunchDescriptionSource(str(file)).get_launch_description(context)])
    finally:
        for module, name, value in real:
            setattr(module, name, value)
    return out


def declared(file):
    """Return the arguments of the launch file, those of the files it includes too."""
    source = PythonLaunchDescriptionSource(str(file))
    description = source.get_launch_description(LaunchContext())
    return {argument.name for argument in description.get_launch_arguments()}


def camera_parameters(started):
    """Return the parameters of each camera node, one dict each."""
    return [
        {name: value for part in node['parameters'] if isinstance(part, dict)
         for name, value in part.items()}
        for node in started
        if node.get('name') == 'camera'
    ]


def ignored(folder):
    """Return every argument of the folder's launch files that does not arrive: ['file: what']."""
    out = []
    for file in sorted(folder.glob('*.launch.py')):
        for name in sorted(declared(file)):
            if name in PARAMETERS:
                value, expected, others = PARAMETERS[name]
                for container in ('false', 'true'):
                    arguments = {**others, 'container': container, name: value}
                    nodes = camera_parameters(start(file, arguments))
                    got = [node.get(name) for node in nodes]
                    if [repr(g) for g in got] != [repr(expected)]:
                        out.append(
                            f'{file.name}: {name}:={value} (container:={container}) gives the '
                            f'node {got}, not {expected!r}'
                        )
            elif name in OTHERS:
                value, others = OTHERS[name]
                if start(file, {**others, name: value}) == start(file, others):
                    out.append(f'{file.name}: {name}:={value} changes nothing')
            else:
                out.append(f'{file.name}: {name} has no value in this test: give it one')
    return out


def node_parameters():
    """Return the names of the node's parameters, from its sources."""
    text = {f.name: f.read_text(encoding='utf-8') for f in SOURCES.glob('*.cpp')}
    names = set(re.findall(r'p\.fixed<.+?>\(\s*"(\w+)"', text['node_config.cpp']))
    names |= set(re.findall(r'p\.settable\(\s*"(\w+)"', text['exposure_parameters.cpp']))
    for source in text.values():
        names |= set(re.findall(r'declare_parameter<[^>]+>\(\s*"(\w+)"', source))
    return names


class LaunchArguments(unittest.TestCase):

    def test_every_argument_arrives(self):
        self.assertEqual(ignored(LAUNCH), [])

    def test_loop_false_in_every_launch_file_of_the_cameras(self):
        files = [f for f in LAUNCH.glob('*.launch.py') if 'loop' in declared(f)]
        self.assertEqual(
            {f.name for f in files},
            {'depz_cameras.launch.py', 'depz_path_and_map.launch.py', 'depz_slam.launch.py'},
        )
        for file in files:
            for value, expected in (('false', False), ('true', True)):
                with self.subTest(file=file.name, loop=value):
                    (node,) = camera_parameters(start(file, {**CLIP, 'loop': value}))
                    self.assertIs(node['loop'], expected)

    def test_every_parameter_of_the_node_is_an_argument_or_listed(self):
        names = node_parameters()
        self.assertGreater(len(names), 40)  # the sources are still read
        arguments = declared(LAUNCH / 'depz_cameras.launch.py')
        self.assertEqual(names - arguments - FROM_CAMERAS, PARAMS_FILE_ONLY)

    def test_an_argument_not_passed_on_is_found(self):
        """Negative control: launch files that forget one."""
        for line in (
            "        'loop': context.perform_substitution(Arg('loop')) == 'true',\n",
            "        'frame_rate': float(context.perform_substitution(Arg('frame_rate'))),\n",
        ):
            name = line.split("'")[1]
            with self.subTest(name=name), tempfile.TemporaryDirectory() as temporary:
                folder = Path(temporary) / 'launch'
                shutil.copytree(LAUNCH, folder, ignore=shutil.ignore_patterns('__pycache__'))
                cameras = folder / 'depz_cameras.launch.py'
                text = cameras.read_text(encoding='utf-8')
                self.assertEqual(text.count(line), 1)
                cameras.write_text(text.replace(line, ''), encoding='utf-8')
                found = ignored(folder)
                self.assertEqual(len(found), 6, found)  # three files, alone and in a container
                self.assertTrue(all(f' {name}:=' in one for one in found), found)


if __name__ == '__main__':
    unittest.main()
