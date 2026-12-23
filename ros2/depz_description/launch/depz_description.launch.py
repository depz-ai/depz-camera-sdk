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
Publish the robot's description: robot_state_publisher on a URDF with the DEPZ camera's body.

    # the example robot, one camera: depz
    ros2 launch depz_description depz_description.launch.py
    # the camera's namespace and model
    ros2 launch depz_description depz_description.launch.py name:=front model:=varius_regular
    ros2 launch depz_description depz_description.launch.py \
        urdf:=/path/to/my_robot.urdf.xacro name:=front model:=minima

xacro runs on the file with `name:=<name> model:=<model> optical_frames:=<optical_frames>`; a
file that declares no such `<xacro:arg>` ignores it. The file includes depz_camera.urdf.xacro and
calls the `depz_camera` macro (README, On a robot). robot_state_publisher publishes the fixed
joints on /tf_static: `<parent> -> <name>_link`. The camera's node, started on its own
(depz_cameras.launch.py, parent_frame empty), publishes `<name>_link -> <name>_left_optical_frame
-> <name>_right_optical_frame`: the two never share a frame's parent. optical_frames:=true puts
the optical frames into the description (catalog baseline), for a simulation without the node.
"""

from ament_index_python.packages import get_package_share_directory
from launch import LaunchDescription
from launch.actions import DeclareLaunchArgument, OpaqueFunction
from launch.substitutions import Command, FindExecutable
from launch.substitutions import LaunchConfiguration as Arg
from launch_ros.actions import Node
from launch_ros.parameter_descriptions import ParameterValue

ARGS = {
    'name': (
        'depz',
        "the camera's name: its node's namespace (or frame_prefix); the macro makes <name>_link",
    ),
    'model': (
        'minima',
        "the camera's model, a key of urdf/depz_camera.urdf.xacro (an unknown one stops the "
        'launch)',
    ),
    'optical_frames': (
        'false',
        "true: the camera's optical frames too, catalog baseline (a simulation without the node)",
    ),
    'urdf': (
        '',
        "the robot's xacro (or URDF) file (empty: the package's urdf/example_robot.urdf.xacro)",
    ),
}


def description(context):
    name, model, optical, urdf = (context.perform_substitution(Arg(n)) for n in ARGS)
    share = get_package_share_directory('depz_description')
    urdf = urdf or f'{share}/urdf/example_robot.urdf.xacro'
    robot_description = Command(
        [
            FindExecutable(name='xacro'),
            f" '{urdf}' name:={name} model:={model} optical_frames:={optical}",
        ]
    )
    return [
        Node(
            package='robot_state_publisher',
            executable='robot_state_publisher',
            output='screen',
            parameters=[{'robot_description': ParameterValue(robot_description, value_type=str)}],
        )
    ]


def generate_launch_description():
    return LaunchDescription(
        [
            *[
                DeclareLaunchArgument(n, default_value=v, description=d)
                for n, (v, d) in ARGS.items()
            ],
            OpaqueFunction(function=description),
        ]
    )
