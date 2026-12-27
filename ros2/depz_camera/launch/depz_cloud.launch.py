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
Build the point cloud of a DEPZ camera on another computer, from its depth.

depth_image_proc runs on <namespace>/depth/image_rect.

    # camera in /depz, a cable: raw depth
    ros2 launch depz_camera depz_cloud.launch.py
    # Wi-Fi: 16 bit PNG depth, JPEG colour
    ros2 launch depz_camera depz_cloud.launch.py depth_transport:=compressedDepth \
        color_transport:=compressed
    ros2 launch depz_camera depz_cloud.launch.py namespace:=front

The driver's own `points` is for a program on the camera's computer. Here the camera's computer
sends only depth/image_rect (raw or its compressedDepth) and left/image_rect_color (raw or
compressed); depth_image_proc builds the colour cloud and publishes it as
<namespace>/depth/points, not <namespace>/points: a program subscribed to `points` would make the
driver on the other computer build its cloud too, and send it.

compressedDepth and compressed need the packages of README, Point cloud, on both computers.
depth_image_proc (Humble) takes no transport parameter its container can see, so a compressed topic
is decoded first by image_transport's `republish`, into depth/image_rect_decoded and
left/image_rect_color_decoded (names the driver never publishes), and depth_image_proc reads those.
depth_image_proc takes K from left/camera_info: a pinhole camera only (a wide-angle camera has no
K; use its `points`).
"""

from launch import LaunchDescription
from launch.actions import DeclareLaunchArgument, OpaqueFunction
from launch.substitutions import LaunchConfiguration as Arg
from launch_ros.actions import ComposableNodeContainer, Node
from launch_ros.descriptions import ComposableNode

ARGS = {
    'namespace': ('depz', "the camera's namespace (the driver's node namespace)"),
    'depth_transport': (
        'raw',
        'raw: depth/image_rect; compressedDepth: depth/image_rect/compressedDepth',
    ),
    'color_transport': (
        'raw',
        'raw: left/image_rect_color; compressed: left/image_rect_color/compressed (JPEG)',
    ),
    'queue_size': ('5', "depth_image_proc's synchronizer queue"),
}


def decoder(base, name, transport, topic):
    """
    Return image_transport's republish: <base>/<topic>/<transport> in, <base>/<topic>_decoded out.

    The output is raw. The remap names the plugin's topic: Humble's republish does not resolve a
    remapped base topic.
    """
    return Node(
        package='image_transport',
        executable='republish',
        name=name,
        namespace=base or '/',
        output='screen',
        arguments=[transport, 'raw'],  # Humble; Jazzy and later: the parameters
        parameters=[{'in_transport': transport, 'out_transport': 'raw'}],
        remappings=[
            (f'in/{transport}', f'{base}/{topic}/{transport}'),
            ('out', f'{base}/{topic}_decoded'),
        ],
    )


def cloud(context):
    namespace = context.perform_substitution(Arg('namespace')).strip('/')
    base = f'/{namespace}' if namespace else ''
    depth, color = (
        context.perform_substitution(Arg(n)) for n in ('depth_transport', 'color_transport')
    )
    decoders = [
        decoder(base, name, t, topic)
        for name, t, topic in (
            ('depth_decoder', depth, 'depth/image_rect'),
            ('color_decoder', color, 'left/image_rect_color'),
        )
        if t != 'raw'
    ]
    node = ComposableNode(
        package='depth_image_proc',
        plugin='depth_image_proc::PointCloudXyzrgbNode',
        name='cloud',
        namespace=namespace,
        parameters=[{'queue_size': int(context.perform_substitution(Arg('queue_size')))}],
        remappings=[
            (
                'depth_registered/image_rect',
                'depth/image_rect' + ('' if depth == 'raw' else '_decoded'),
            ),
            (
                'rgb/image_rect_color',
                'left/image_rect_color' + ('' if color == 'raw' else '_decoded'),
            ),
            ('rgb/camera_info', 'left/camera_info'),
            ('points', 'depth/points'),
        ],
    )
    return [
        *decoders,
        ComposableNodeContainer(
            name='depz_cloud',
            namespace='',
            package='rclcpp_components',
            executable='component_container',
            output='screen',
            composable_node_descriptions=[node],
        ),
    ]


def generate_launch_description():
    return LaunchDescription(
        [
            *[
                DeclareLaunchArgument(n, default_value=v, description=d)
                for n, (v, d) in ARGS.items()
            ],
            OpaqueFunction(function=cloud),
        ]
    )
