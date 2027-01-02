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

r"""
Start a DEPZ camera that says where it is and builds the map of the place: slam:=true.

    ros2 launch depz_camera depz_path_and_map.launch.py
    ros2 launch depz_camera depz_path_and_map.launch.py cameras:=front=SERIAL
    # on a robot: map -> odom -> base_link
    ros2 launch depz_camera depz_path_and_map.launch.py \
        parent_frame:=base_link mount_xyz:=0.1,0,0.2
    # a map that is kept: gone on in when the file is there, written by slam/save_map
    ros2 launch depz_camera depz_path_and_map.launch.py slam_map_file:=$HOME/home.map
    ros2 service call /depz/slam/save_map std_srvs/srv/Trigger
    # an empty map again, the file stays as it is
    ros2 service call /depz/slam/clear_map std_srvs/srv/Trigger
    # a correction of the calibration is due (the log says so): taken, and a new walk in the map
    ros2 service call /depz/slam/recalibrate std_srvs/srv/Trigger
    # depth and the cloud beside it
    ros2 launch depz_camera depz_path_and_map.launch.py depth_model:=default

It needs the SDK's SLAM library, which is not a part of the driver (README, Path and map). For a
SLAM program of your own: depz_slam.launch.py. The node takes the exposure for a camera that moves
by itself: automatic, gain before time, 10 ms at most; an exposure argument you give stays yours.
Every other argument of depz_cameras.launch.py works here too (exposure_max_ms:=5, frame_rate:=60).
"""

from pathlib import Path

from launch import LaunchDescription
from launch.actions import DeclareLaunchArgument, IncludeLaunchDescription
from launch.launch_description_sources import PythonLaunchDescriptionSource

ARGS = {
    'cameras': ('', '[name=]serial | [name=]recording.mkv (empty: the only camera)'),
    'slam': ('true', 'the path and the map'),
    'slam_map_file': ('', "the map's file, gone on in when it is there (empty: a new map)"),
    'slam_library': ('', "the SDK's SLAM library, a file (empty: the installed one)"),
    'parent_frame': ('', "the robot's frame the camera hangs on; the path is of this frame"),
    'mount_xyz': ('0,0,0', "the camera's link in parent_frame, metres: x,y,z"),
    'mount_rpy': ('0,0,0', "the camera's link in parent_frame, radians: roll,pitch,yaw"),
    'depth_model': ('none', 'none: no depth; default: depth and the cloud too'),
    'frame_rate': ('0', "frames a second, one of the camera's rates, e.g. 60 (0: its default)"),
    'auto_exposure': ('', 'true | false (then exposure_ms and gain); empty: true'),
    'exposure_priority': ('', 'low_blur | low_noise; empty: low_blur, gain before time'),
    'exposure_max_ms': ('', 'the longest exposure, ms; empty: 10, no bands under lamps'),
}


def generate_launch_description():
    cameras = Path(__file__).resolve().parent / 'depz_cameras.launch.py'
    return LaunchDescription(
        [
            *[
                DeclareLaunchArgument(n, default_value=v, description=d)
                for n, (v, d) in ARGS.items()
            ],
            IncludeLaunchDescription(PythonLaunchDescriptionSource(str(cameras))),
        ]
    )
