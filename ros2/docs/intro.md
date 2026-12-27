<!-- SPDX-License-Identifier: Apache-2.0 -->
# ROS 2

`depz_camera` is the **ROS 2 package** for DEPZ stereo cameras: one node for each camera, which publishes the
rectified stereo pair, `camera_info`, metric depth, a point cloud, TF and `/diagnostics` as standard ROS 2
messages. It runs on **ROS 2 Humble** (Ubuntu 22.04) or **Jazzy** (Ubuntu 24.04) and is built on the C++ SDK, which does the camera,
calibration and depth work: you write no C++ to use it.

```bash
ros2 launch depz_camera depz_cameras.launch.py
```

The camera gets topics in a namespace of its own (`/depz` for the only camera, or a name you give it), and every
frame starts with the same name, so several cameras share nothing but `/tf_static`:

<!-- doc-check: skip — topic names, not code -->
```text
/depz/left/image_rect       /depz/depth/image_rect       /depz/points
/depz/left/camera_info      /depz/depth/camera_info /diagnostics
/depz/right/image_rect      /depz/right/camera_info /tf_static
```

## What the node publishes

Topics are relative to the camera's namespace.

| Topic | Message | What |
|---|---|---|
| `left/image_rect`, `right/image_rect` | `sensor_msgs/msg/Image`, `mono8` | the rectified pair, ready for `stereo_image_proc` |
| `left/image_rect_color`, `right/image_rect_color` | `sensor_msgs/msg/Image`, `bgr8` | the same in colour |
| `left/camera_info`, `right/camera_info` | `sensor_msgs/msg/CameraInfo` | the pinhole of those pixels; the right `P[0,3] = -fx * baseline` (REP 104) |
| `left_raw/image_raw`, `right_raw/image_raw` | `sensor_msgs/msg/Image`, `bgr8` | each eye as the camera sends it, with its `camera_info` |
| `depth/image_rect`, `depth/camera_info` | `sensor_msgs/msg/Image`, `32FC1` | metres, `NaN` for no depth (REP 118), aligned to `left/image_rect` |
| `points` | `sensor_msgs/msg/PointCloud2` | the depth as an organized cloud, `x y z rgb`; built only while somebody subscribes |
| `/tf_static` | `tf2_msgs/msg/TFMessage` | `<name>_link`, then the left and the right optical frame |
| `/diagnostics` | `diagnostic_msgs/msg/DiagnosticArray` | one status for each camera: `STREAMING`, `LOST`, `FAILED` |

Frames follow REP 103 (the camera's link is x forward, y left, z up; the optical frames x right, y down, z
forward). The publishers are reliable with a depth of 5; a subscriber with sensor-data QoS connects to them too.

## Quick start

1. Install ROS 2 (Humble or Jazzy) and the package's `.deb`: `sudo apt install ./ros-humble-depz-camera_<version>-1jammy_amd64.deb`
   (`_arm64.deb` on ARM64; [Install](install.md): five steps, about 20 minutes, and the GPU engine pack for neural depth).
2. Start the node, look at the depth from a second terminal, or see the image, the depth and the cloud in RViz 2,
   the 3D viewer of ROS:

   <!-- doc-check: skip — ROS tools on the user's own topic names -->
   ```bash
   ros2 launch depz_camera depz_cameras.launch.py
   ros2 topic hz /depz/depth/image_rect
   rviz2 -d $(ros2 pkg prefix depz_camera)/share/depz_camera/rviz/depz.rviz
   ```

## More than one camera, and no camera

`cameras:=` takes `all` (every camera the SDK can use), a list of `[name=]serial`, a `[name=]recording.mkv` in place of
a camera, or `[name=]ros:BASE`, a stereo pair that a simulator sends:

<!-- doc-check: skip — SERIAL stands for the serial number of a camera -->
```bash
ros2 launch depz_camera depz_cameras.launch.py cameras:=front=SERIAL1,rear=SERIAL2
ros2 launch depz_camera depz_cameras.launch.py cameras:=stereo=ros:/sim
```

A camera that goes away (a cable pulled, a hub that resets) does not end its node: the node looks for the camera by
its serial and goes on when it is back, whatever it does to the other cameras.

## Depth

The node runs the SDK's recommended neural model on an NVIDIA GPU where an engine pack for it is installed, and the
classical matcher `sgbm` where it is not, so the first launch works on any computer. `depth_model:=none` publishes the
pair alone. The point cloud is built by the node, or from `depth/image_rect` on another computer with
`depz_cloud.launch.py`, which is 4 times less to send.

## Where to next

- **[Install](install.md)**: five steps: ROS 2 (Humble or Jazzy), the `.deb`, the camera, `doctor`, the first depth;
  then the GPU engine pack, the compression plugins and the build from source.
- **[Guide](guide.md)**: running the node, its parameters and topics, depth on the CPU and the GPU, the point cloud,
  mounting the camera on a robot, RViz, taking the stereo pair from ROS, QoS, reliability and `/diagnostics`;
  [troubleshooting](guide.md#troubleshooting) (the log lines to look for, and what to do) and the
  [limitations](guide.md#limitations).
- **[Examples](examples.md)**: commands to copy, from one camera to a camera on a robot with its URDF.
- **C++ SDK**: the library under the node, for programs that talk to a camera directly (the C++ tab of these docs).
- **Source & license**: the packages are open source (Apache-2.0); their sources are the folder
  `ros2/` of [github.com/depz-ai/depz-camera-sdk](https://github.com/depz-ai/depz-camera-sdk). The SDK libraries it links are under the DEPZ Camera Software License Agreement.
