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
Start the DEPZ cameras in ROS 2: one node for each camera, each in a namespace of its own.

    # the only camera attached
    ros2 launch depz_camera depz_cameras.launch.py
    # every camera the SDK can use
    ros2 launch depz_camera depz_cameras.launch.py cameras:=all
    # one camera by its serial
    ros2 launch depz_camera depz_cameras.launch.py cameras:=SERIAL
    ros2 launch depz_camera depz_cameras.launch.py \
        cameras:=front=SERIAL1,rear=SERIAL2,test=clip.mkv
    # the pair a simulator sends on /sim/left/...
    ros2 launch depz_camera depz_cameras.launch.py cameras:=sim=ros:/sim

cameras is "all", or a comma separated list of [name=]serial, [name=]recording.mkv or
[name=]ros:BASE; a camera with no name is in the namespace depz (the only entry), depz_<i> (the
i-th entry of a list, from 0) or its family and number (all: varius_0, varius_1, by serial): never
the serial, which a topic name would copy into bags and logs. The name is also the prefix of its
frames: front_link, front_left_optical_frame, front_right_optical_frame. ros:BASE takes the stereo
pair from ROS, not from a camera: BASE/left/image_raw, BASE/left/camera_info and the same for right
(BASE empty: in/... in the node's namespace); the frames are the sender's. rectified:=true says the
images of the ros entries are rectified already; approx_sync:=true matches their stamps within 10
ms. container:=true loads the nodes into one process (a component container, intra-process: no
copies between the nodes in it); depth_model, depth_variant, depth_engine and depth_threads are the
depth parameters of every node (depth_model:=none: the pair only). cloud_decimation (1, 2 or 4),
cloud_max_rate_hz (0: every frame), cloud_min_range_m, cloud_max_range_m (0: no bound) and
cloud_color, cloud_time are the parameters of the nodes' `points` (README, Point cloud);
blind_range_m (0: off) and blind_texture make `blind/points` a wall that far ahead of a covered
lens, of a lost camera and while the last cloud is older than stall_timeout_s, for the robot's
Collision Monitor (README, With Nav2 Collision Monitor);
depz_cloud.launch.py builds the cloud from the depth on another computer. parent_frame, mount_xyz
(m, "x,y,z") and mount_rpy (rad, "roll,pitch,yaw") hang every camera of the launch on a frame of
the robot (README, On a robot); publish_tf:=false leaves all the camera's frames to the robot's
URDF. Cameras with mounts of their own: one launch each (cameras:=SERIAL), or publish_tf:=false and
the URDF. A camera that goes (a cable, a silent stream) is looked for again by its node, whatever
it does to the others: the parameters reconnect_timeout_s, stall_timeout_s and exit_on_failure are
those of the node (README, Reliability). respawn:=true starts a process again 2 s after it exits
(the container's with container:=true): for a crash, or a node run alone that exits on a failure it
cannot mend. recalibration (off | memory | store) and recalibration_web_copy are those of the
camera entries (README, Recalibration); calibration:=FILE gives the only camera of the launch its
calibration from a file (save_calibration writes one), several cameras take theirs from
params_file, one block per node (README, A calibration from a file). auto_exposure,
exposure_priority, exposure_min_ms, exposure_max_ms, gain_min, gain_max, exposure_ms, gain,
white_balance_lock and power_line_frequency are the exposure parameters of the camera entries
(README, Exposure); one not given stays as the camera has it, and all of them change while a node
runs. slam:=true gives the only camera of the launch its path and the map of the place (README,
Path and map; depz_path_and_map.launch.py is made for it), with slam_map_file, slam_base_frame,
slam_publish_tf and slam_library. frame_rate is the camera's frames a second, where it has them (0:
its default; README, Frame rate). params_file is a ROS parameters file for every node (README, QoS:
the QoS of the plain publishers is set there).
"""

from pathlib import Path
import subprocess
import sys

from ament_index_python.packages import get_package_prefix
from launch import LaunchDescription
from launch.actions import DeclareLaunchArgument, OpaqueFunction
from launch.substitutions import LaunchConfiguration as Arg
from launch_ros.actions import ComposableNodeContainer, Node
from launch_ros.descriptions import ComposableNode
from launch_ros.parameter_descriptions import ParameterValue

ARGS = {
    'cameras': (
        '',
        'all | [name=]serial | [name=]recording.mkv, comma separated (empty: the only camera)',
    ),
    'container': ('false', 'one component container for all the nodes'),
    'rectified': ('false', 'ros: entries: the pair is rectified already (K = P, D = 0)'),
    'approx_sync': ('false', 'ros: entries: stamps of the two images within 10 ms, not equal'),
    'depth_model': (
        'default',
        "this computer's GPU or NPU model (else sgbm 360x640), a model's name, or none",
    ),
    'depth_variant': ('', "the model's variant (empty: the SDK's)"),
    'depth_engine': ('', 'inference engine, e.g. tensorrt-fp16, onnx-cpu (empty: the SDK picks)'),
    'depth_threads': ('0', "the depth model's CPU threads (0: the engine's own number)"),
    'parent_frame': ('', "the robot's frame the camera hangs on (empty: <name>_link is a root)"),
    'mount_xyz': ('0,0,0', "the camera's link in parent_frame, metres: x,y,z"),
    'mount_rpy': ('0,0,0', "the camera's link in parent_frame, radians: roll,pitch,yaw"),
    'publish_tf': (
        'true',
        "false: no /tf_static from the nodes, the robot's URDF owns every camera frame",
    ),
    'cloud_decimation': ('1', 'points: every n-th pixel of every n-th row, 1, 2 or 4'),
    'cloud_max_rate_hz': ('0', 'points: at most this many clouds a second (0: every frame)'),
    'cloud_min_range_m': ('0', 'points: nearer than this (z) is no point (0: no bound)'),
    'cloud_max_range_m': ('0', 'points: farther than this (z) is no point (0: no bound)'),
    'cloud_color': ('true', 'points: carry rgb (false: x y z only, 12 bytes a point)'),
    'cloud_time': ('false', "points: a field time, each point's exposure in s from the stamp"),
    'blind_range_m': (
        '0',
        'blind/points: a covered lens, a late or a lost camera is a wall this far ahead (0: off)',
    ),
    'blind_texture': ('4.0', 'grey levels of texture below which the picture is blind'),
    'recalibration': (
        'memory',
        'camera entries: off | memory (corrected, never stored) | store (stored in the camera)',
    ),
    'recalibration_web_copy': (
        'true',
        'with recalibration:=store: a copy of the correction on the website too (false: none)',
    ),
    'calibration': (
        '',
        "one camera: its calibration from a file (save_calibration's; several: params_file)",
    ),
    'auto_exposure': ('', 'true | false (then exposure_ms and gain); empty: as the camera has it'),
    'exposure_priority': (
        '',
        'low_noise | low_blur: what the automatic exposure prefers (low_blur: SLAM, robots)',
    ),
    'exposure_min_ms': ('', "the automatic's shortest exposure, ms (0: the camera's)"),
    'exposure_max_ms': ('', "the automatic's longest exposure, ms (0: what fits the frame)"),
    'gain_min': ('', "the automatic's smallest gain (0: none; as gain_max: locked)"),
    'gain_max': ('', "the automatic's largest gain"),
    'exposure_ms': ('', 'with auto_exposure:=false: the exposure, ms'),
    'gain': ('', 'with auto_exposure:=false: the gain'),
    'white_balance_lock': ('', 'true: the automatic white balance is off'),
    'power_line_frequency': ('', "the lamps' mains: 50 | 60 | 0 (off)"),
    'slam': ('false', 'one camera: its path and the map of the place (README, Path and map)'),
    'slam_map_file': ('', "slam: the map's file, gone on in when it is there (empty: a new map)"),
    'slam_base_frame': (
        '',
        "slam: the robot's frame the path is of (empty: parent_frame, or <name>_link)",
    ),
    'slam_publish_tf': ('true', 'slam: map -> odom -> base on /tf (false: another node does)'),
    'slam_library': ('', "slam: the SDK's SLAM library, a file (empty: the installed one)"),
    'frame_rate': (
        '0',
        "camera entries: frames a second, one of the camera's rates, e.g. 60 (0: its default)",
    ),
    'loop': ('true', 'recordings: again at their end (false: once, then the node ends)'),
    'camera_clock': (
        'true',
        "camera entries: time the frames by the camera's own clock (false: by their arrival)",
    ),
    'reconnect_timeout_s': (
        '0',
        'seconds a lost camera is looked for before its node fails (0: for ever)',
    ),
    'stall_timeout_s': ('3.0', 'seconds without a frame after which a camera counts as lost'),
    'exit_on_failure': (
        'true',
        'a node run alone exits with 1 when it fails for good; in a container it only reports '
        'FAILED',
    ),
    'respawn': ('false', 'start a process again, 2 s after it exits'),
    'params_file': (
        '',
        'a ROS parameters file for every node (e.g. qos_overrides of the plain publishers)',
    ),
}

EXPOSURE = (
    'auto_exposure',
    'exposure_priority',
    'exposure_min_ms',
    'exposure_max_ms',
    'gain_min',
    'gain_max',
    'exposure_ms',
    'gain',
    'white_balance_lock',
    'power_line_frequency',
)


def attached_cameras():
    """Return [(namespace, serial)] of the cameras the SDK sees, from list_cameras (public API)."""
    tool = Path(get_package_prefix('depz_camera')) / 'lib' / 'depz_camera' / 'list_cameras'
    run = subprocess.run([str(tool)], capture_output=True, text=True)
    if run.returncode:
        raise RuntimeError(f'cameras:=all: {run.stderr.strip()}')
    sys.stderr.write(run.stderr)  # a camera it skipped, and why
    return [tuple(line.split()) for line in run.stdout.splitlines() if line.strip()]


def listed(spec):
    """[(namespace, parameters, remappings)] of a cameras argument."""
    if spec == 'all':
        return [(ns, {'serial': serial}, []) for ns, serial in attached_cameras()]
    if not spec:
        return [('depz', {}, [])]
    out = []
    entries = spec.split(',')
    for index, entry in enumerate(entries):
        name, _, what = entry.strip().rpartition('=')
        base = what[4:].rstrip('/') if what.startswith('ros:') else ''
        recording = what if what.endswith('.mkv') else ''
        serial = '' if recording or what.startswith('ros:') else what
        params = (
            {'input': 'ros'}
            if what.startswith('ros:')
            else {'serial': serial, 'recording': recording}
        )
        maps = (
            [
                (f'in/{eye}/{topic}', f'{base}/{eye}/{topic}')
                for eye in ('left', 'right')
                for topic in ('image_raw', 'camera_info')
            ]
            if base
            else []
        )
        out.append(
            (
                name or ('depz' if len(entries) == 1 else f'depz_{index}'),
                params,
                maps,
            )
        )
    return out


def cameras(context):
    cameras = listed(context.perform_substitution(Arg('cameras')).strip())
    names = [ns for ns, _, _ in cameras]
    params_file = context.perform_substitution(Arg('params_file'))
    # after the node's own values: a file has the last word
    files = [params_file] if params_file else []
    if len(set(names)) != len(names):
        raise RuntimeError(f'two cameras in one namespace: {names}')
    shared = {
        n: context.perform_substitution(Arg(n))
        for n in ('depth_model', 'depth_variant', 'depth_engine')
    }
    shared['depth_threads'] = int(context.perform_substitution(Arg('depth_threads')))
    from_ros = {
        n: context.perform_substitution(Arg(n)) == 'true' for n in ('rectified', 'approx_sync')
    }
    reliability = {
        'reconnect_timeout_s': float(context.perform_substitution(Arg('reconnect_timeout_s'))),
        'stall_timeout_s': float(context.perform_substitution(Arg('stall_timeout_s'))),
        'exit_on_failure': context.perform_substitution(Arg('exit_on_failure')) == 'true',
    }
    cloud = {
        'cloud_decimation': int(context.perform_substitution(Arg('cloud_decimation'))),
        **{
            n: float(context.perform_substitution(Arg(n)))
            for n in (
                'cloud_max_rate_hz',
                'cloud_min_range_m',
                'cloud_max_range_m',
                'blind_range_m',
                'blind_texture',
            )
        },
        'cloud_color': context.perform_substitution(Arg('cloud_color')) == 'true',
        'cloud_time': context.perform_substitution(Arg('cloud_time')) == 'true',
    }
    mount = {
        'parent_frame': context.perform_substitution(Arg('parent_frame')),
        **{
            n: [float(v) for v in context.perform_substitution(Arg(n)).split(',')]
            for n in ('mount_xyz', 'mount_rpy')
        },
        'publish_tf': context.perform_substitution(Arg('publish_tf')) == 'true',
    }
    respawn = {
        'respawn': context.perform_substitution(Arg('respawn')) == 'true',
        'respawn_delay': 2.0,
    }
    calibration = context.perform_substitution(Arg('calibration'))
    if calibration and len(cameras) != 1:
        raise RuntimeError(
            'calibration:= is the file of one camera: with several, give each node its own '
            'in params_file (README, A calibration from a file)'
        )
    if all(p.get('input') == 'ros' for _, p, _ in cameras):
        for name, value in (('calibration', calibration), ('parent_frame', mount['parent_frame'])):
            if value:
                raise RuntimeError(
                    f'{name}:= is for a camera or a recording: with ros: the calibration and the '
                    'frames are those of the node that sends the pictures'
                )
    slam = {}
    if context.perform_substitution(Arg('slam')) == 'true':
        if len(cameras) != 1:
            raise RuntimeError(
                'slam:=true is for one camera, map and odom are one pair of frames: with several, '
                'name the one (and its frames) in params_file (README, Path and map)'
            )
        slam = {
            'slam': True,
            'slam_publish_tf': context.perform_substitution(Arg('slam_publish_tf')) == 'true',
            **{
                n: ParameterValue(Arg(n), value_type=str)
                for n in ('slam_map_file', 'slam_base_frame', 'slam_library')
            },
        }
    live = {
        **mount,
        # one not given is not set; launch_ros reads the type of a substitution as YAML
        **{n: Arg(n) for n in EXPOSURE if context.perform_substitution(Arg(n))},
        **({'calibration': calibration} if calibration else {}),
        'recalibration': context.perform_substitution(Arg('recalibration')),
        'recalibration_web_copy': (
            context.perform_substitution(Arg('recalibration_web_copy')) == 'true'
        ),
        'frame_rate': float(context.perform_substitution(Arg('frame_rate'))),
        'loop': context.perform_substitution(Arg('loop')) == 'true',
        'camera_clock': context.perform_substitution(Arg('camera_clock')) == 'true',
    }
    params = [
        {
            **p,
            **shared,
            **cloud,
            **reliability,
            **slam,
            **(from_ros if p.get('input') == 'ros' else live),
        }
        for _, p, _ in cameras
    ]
    remaps = [maps for _, _, maps in cameras]
    if context.perform_substitution(Arg('container')) == 'true':
        return [
            ComposableNodeContainer(
                name='depz_cameras',
                namespace='',
                package='rclcpp_components',
                executable='component_container_mt',
                output='screen',
                **respawn,
                composable_node_descriptions=[
                    ComposableNode(
                        package='depz_camera',
                        plugin='depz_ros2::CameraNode',
                        name='camera',
                        namespace=ns,
                        parameters=[p, *files],
                        remappings=m,
                        extra_arguments=[{'use_intra_process_comms': True}],
                    )
                    for ns, p, m in zip(names, params, remaps)
                ],
            )
        ]
    return [
        Node(
            package='depz_camera',
            executable='camera_node',
            name='camera',
            namespace=ns,
            parameters=[p, *files],
            remappings=m,
            output='screen',
            **respawn,
        )
        for ns, p, m in zip(names, params, remaps)
    ]


def generate_launch_description():
    return LaunchDescription(
        [
            *[
                DeclareLaunchArgument(n, default_value=v, description=d)
                for n, (v, d) in ARGS.items()
            ],
            OpaqueFunction(function=cameras),
        ]
    )
