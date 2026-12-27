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
Start the DEPZ cameras for stereo SLAM: depz_cameras.launch.py with short exposures and no depth.

    ros2 launch depz_camera depz_slam.launch.py
    ros2 launch depz_camera depz_slam.launch.py cameras:=front=SERIAL
    # less blur still, where there are no lamps
    ros2 launch depz_camera depz_slam.launch.py exposure_max_ms:=5
    # a SLAM program that takes depth too
    ros2 launch depz_camera depz_slam.launch.py depth_model:=default
    # one that reads a cloud with the time of each point
    ros2 launch depz_camera depz_slam.launch.py depth_model:=default cloud_time:=true

The SLAM program reads left/image_rect, right/image_rect and their camera_info in the camera's
namespace (depz, or the name before the serial); left/time_offset and right/time_offset say when
each pixel was exposed (rolling shutter: README, The time of a pixel). The exposure is automatic,
takes gain before time (low_blur) and is never longer than 10 ms: README, Exposure. Every other
argument of depz_cameras.launch.py works here too (container:=true, parent_frame:=base_link, ...).
"""

from pathlib import Path

from launch import LaunchDescription
from launch.actions import DeclareLaunchArgument, IncludeLaunchDescription
from launch.launch_description_sources import PythonLaunchDescriptionSource

ARGS = {
    'cameras': (
        '',
        'all | [name=]serial | [name=]recording.mkv, comma separated (empty: the only camera)',
    ),
    'depth_model': ('none', 'none: the pair only, at its full size; default: depth too'),
    'auto_exposure': ('true', 'true | false (then exposure_ms and gain)'),
    'exposure_priority': ('low_blur', 'low_blur: gain before time; low_noise: time before gain'),
    'exposure_max_ms': ('10', 'the longest exposure, ms; 10: no bands under lamps'),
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
