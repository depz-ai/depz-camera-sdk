<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- generated from ../README.md: edit that page -->
# ROS 2 — examples

Commands to copy: one camera, a recording, several cameras, the point cloud here or on another computer,
a simulator's stereo pair, mounting on a robot, RViz. They need the package built and switched on
([Install](install.md)); each example names the [Guide](guide.md) section that has its details.

## Examples

The package is built and switched on ([Install](install.md#install)) and, unless an example says otherwise,
a camera is plugged in. `SERIAL` stands for the serial number of a camera; `ros2 run depz_camera list_cameras` lists the
cameras the SDK can use. Each example names the section that has its details.

### One camera

With one camera attached the node is `/depz/camera` and every topic starts with `/depz/` ([Topics](guide.md#topics-relative-to-the-namespace)):

```bash
ros2 launch depz_camera depz_cameras.launch.py
```

Look at it from a second terminal (`depth/image_rect` is 32FC1, metres: `rqt_image_view` draws 0 m black and the number of its range box white):

<!-- doc-check: skip — ROS tools of other packages on the user's own topic names -->
```bash
ros2 topic list
ros2 topic hz /depz/depth/image_rect
ros2 run rqt_image_view rqt_image_view /depz/left/image_rect
ros2 topic echo /diagnostics --field status
```

### Without a camera: a recording

A stereo `.mkv` recording of the SDK takes the camera's place (`clip.mkv` here); it plays in a loop. Everything else is as for a camera:

```bash
ros2 launch depz_camera depz_cameras.launch.py cameras:=demo=clip.mkv
ros2 run depz_camera camera_node --ros-args -r __ns:=/demo -p recording:=clip.mkv -p loop:=false    # once, then the node ends
```

It can be paused, and it jumps to a time from its beginning. The services have the types of `ros2 bag play`:

```bash
ros2 service call /demo/recording/pause rosbag2_interfaces/srv/Pause
ros2 service call /demo/recording/seek rosbag2_interfaces/srv/Seek "{time: {sec: 12, nanosec: 500000000}}"
ros2 service call /demo/recording/resume rosbag2_interfaces/srv/Resume
```

A paused recording that jumps stays paused and sends the one picture there. `recording/seek` answers `success: false` for a time the recording does not have; the log says why.
With `slam:=true` a jump begins a new walk, in the saved map when the walk before began in one, else in an empty map.
`/diagnostics` has `recording` (`playing`, `paused`), `recording_frame`, `recording_frames` and `recording_length_s`.

### SLAM

The rectified pair with short exposures and no depth; a stereo SLAM program reads `left/image_rect`, `right/image_rect` and the two
`camera_info` in the camera's namespace. The arguments of `depz_cameras.launch.py` work here too ([Exposure](guide.md#exposure)):

```bash
ros2 launch depz_camera depz_slam.launch.py cameras:=front=SERIAL
ros2 launch depz_camera depz_slam.launch.py exposure_max_ms:=5         # less blur, more noise
```

A SLAM program that models the rolling shutter takes the time of each keypoint `(u, v)` of `left/image_rect` from
`left/time_offset`: `stamp + time_offset[v, u]` ([The time of a pixel](guide.md#the-time-of-a-pixel)). One that reads a cloud with the
time of each point: `depth_model:=default cloud_time:=true`.

The SDK's own SLAM needs no other program ([Path and map](guide.md#path-and-map)):

```bash
ros2 launch depz_camera depz_path_and_map.launch.py cameras:=front=SERIAL
```

### Several cameras

A name before the serial is the camera's namespace and the prefix of its frames: `front` gives `/front/left/image_rect`,
`front_link`, `front_left_optical_frame`. `all` starts a node for every camera the SDK can use, named after its family and
serial. `container:=true` puts all the nodes into one process, so the images pass between them without a copy
(a camera that goes is looked for again in either case: [Reliability](guide.md#reliability)).

```bash
ros2 launch depz_camera depz_cameras.launch.py cameras:=front=SERIAL1,rear=SERIAL2
ros2 launch depz_camera depz_cameras.launch.py cameras:=all container:=true
```

### The point cloud

A program on the camera's computer subscribes to `points`; the node builds the cloud only while somebody does.
`cloud_decimation:=4` makes it 160 x 90 points, `cloud_max_rate_hz:=10` at most ten a second ([Point cloud](guide.md#point-cloud)):

```bash
ros2 launch depz_camera depz_cameras.launch.py cloud_decimation:=4 cloud_max_rate_hz:=10
ros2 topic hz /depz/points
```

### The cloud on another computer

A program on another computer does better with the depth, 4 times less to send than the cloud, and builds the cloud itself with
`depth_image_proc`. The computers must be on one network (and share `ROS_DOMAIN_ID`). On the camera's computer run the
node as in [One camera](#one-camera), and nothing subscribes to `points`; on the other:

```bash
ros2 launch depz_camera depz_cloud.launch.py
```

The cloud is **`/depz/depth/points`**, not `points`: a subscriber to `points` would make the node on the camera's computer build and send it.
Over Wi-Fi send the depth as 16 bit PNG and the colour as JPEG (12 times less than the raw depth), with
[the compression plugins](install.md#optional-compressed-topics) installed on both computers. `namespace:=front` is for a camera named `front`:

```bash
ros2 launch depz_camera depz_cloud.launch.py depth_transport:=compressedDepth color_transport:=compressed
ros2 launch depz_camera depz_cloud.launch.py namespace:=front
```

### A simulator instead of a camera

A simulator that sends `/sim/left/image_raw`, `/sim/left/camera_info`, `/sim/right/image_raw` and `/sim/right/camera_info` gets the
rectified pair, `camera_info` and depth of a DEPZ camera from the SDK's own depth. The node's namespace differs from the sender's
(`stereo`, not `sim`): both publish `left/camera_info` ([Input from ROS](guide.md#input-from-ros)):

```bash
ros2 launch depz_camera depz_cameras.launch.py cameras:=stereo=ros:/sim depth_model:=sgbm depth_variant:=360x640
```

### Mount the camera on a robot

The node can place the camera in the robot's TF tree. `base_link` is a frame of the robot's own description; the camera's link hangs on it
10 cm forward and 20 cm up, and `/tf_static` has the rest of the chain ([On a robot](guide.md#on-a-robot)):

```bash
ros2 launch depz_camera depz_cameras.launch.py cameras:=front=SERIAL parent_frame:=base_link mount_xyz:=0.10,0,0.20 mount_rpy:=0,0,0
```

From the robot's own launch file, the same, with the launch arguments of the file:

<!-- doc-check: skip — a ROS launch file: launch and launch_ros are not on the host that runs this check -->
```python
import os

from ament_index_python.packages import get_package_share_directory
from launch import LaunchDescription
from launch.actions import IncludeLaunchDescription
from launch.launch_description_sources import PythonLaunchDescriptionSource

def generate_launch_description():
    camera = IncludeLaunchDescription(
        PythonLaunchDescriptionSource(os.path.join(get_package_share_directory("depz_camera"), "launch", "depz_cameras.launch.py")),
        launch_arguments={"cameras": "front=SERIAL", "parent_frame": "base_link", "mount_xyz": "0.10,0,0.20", "mount_rpy": "0,0,0"}.items())
    return LaunchDescription([camera])
```

### The URDF places the camera

When the robot's URDF owns every frame, `publish_tf:=false` keeps the node out of TF, and `robot_state_publisher` publishes all three.
In the URDF, `front` is the camera's namespace and B the baseline in metres: `-P[0,3] / P[0,0]` of `right/camera_info`
(`ros2 topic echo --once /front/right/camera_info --field p` prints P):

<!-- doc-check: skip — a part of a URDF: B is the camera's own baseline, to be written in -->
```xml
<link name="front_link"/>
<joint name="front_mount" type="fixed">
  <parent link="base_link"/><child link="front_link"/><origin xyz="0.10 0 0.20" rpy="0 0 0"/>
</joint>
<link name="front_left_optical_frame"/>
<joint name="front_left_optical" type="fixed">
  <parent link="front_link"/><child link="front_left_optical_frame"/><origin xyz="0 0 0" rpy="-1.5707963 0 -1.5707963"/>
</joint>
<link name="front_right_optical_frame"/>
<joint name="front_right_optical" type="fixed">
  <parent link="front_left_optical_frame"/><child link="front_right_optical_frame"/><origin xyz="B 0 0" rpy="0 0 0"/>
</joint>
```

```bash
ros2 launch depz_camera depz_cameras.launch.py cameras:=front=SERIAL publish_tf:=false
```

### RViz for any namespace

The package's layout shows the left image, the depth image and `points` for a camera in `/depz` ([RViz](guide.md#rviz)). For a camera named `front`,
make a copy for its namespace and frame:

<!-- doc-check: skip — RViz 2, a ROS tool of another package, on the user's own namespace -->
```bash
rviz2 -d $(ros2 pkg prefix depz_camera)/share/depz_camera/rviz/depz.rviz
sed -e 's#/depz/#/front/#' -e 's/depz_link/front_link/' $(ros2 pkg prefix depz_camera)/share/depz_camera/rviz/depz.rviz > ~/front.rviz
rviz2 -d ~/front.rviz
```
