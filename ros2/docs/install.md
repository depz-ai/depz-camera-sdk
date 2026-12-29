<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- generated from ../README.md: edit that page -->
# ROS 2 — install

From an empty Ubuntu to depth from the camera in five steps: ROS 2 (Humble or Jazzy), the package's `.deb`,
the camera, `doctor` and the first depth; then the optional GPU engine pack, the compression plugins and the build
from source.

## Install

Five steps, about 20 minutes, most of it the download of ROS 2. You need **Ubuntu 24.04 with ROS 2 Jazzy** (the first
choice) or **Ubuntu 22.04 with ROS 2 Humble**, on x86_64 or ARM64 (a Jetson with JetPack 6 is Ubuntu 22.04: Humble). The
commands name Jazzy: on Humble write `humble` for `jazzy` everywhere (`/opt/ros/humble`, `ros-humble-desktop`,
`ros-humble-depz-camera`, and `jammy` for `noble` in a `.deb`'s name), on ARM64 `arm64` for `amd64`.

### 1. ROS 2

Do "Set locale" and "Setup Sources" of the official page of your distribution
([Jazzy](https://docs.ros.org/en/jazzy/Installation/Ubuntu-Install-Debs.html),
[Humble](https://docs.ros.org/en/humble/Installation/Ubuntu-Install-Debs.html)): they switch on `universe` and add the
ROS package source to `apt`. Then:

<!-- doc-check: skip — apt packages of ROS itself, not a package of this repository -->
```bash
sudo apt install ros-jazzy-desktop ros-dev-tools
echo "source /opt/ros/jazzy/setup.bash" >> ~/.bashrc
source /opt/ros/jazzy/setup.bash
```

`ros-jazzy-desktop` brings RViz 2 and rqt; on a robot without a screen `ros-jazzy-ros-base` is enough. Every new
terminal now has ROS switched on.

### 2. From the .deb

Download the file of your distribution from the SDK's release, `ros-jazzy-depz-camera_<version>-1noble_amd64.deb`
(Ubuntu 24.04) or `ros-humble-depz-camera_<version>-1jammy_amd64.deb` (22.04); on ARM64 the `_arm64.deb` beside it,
`ros-jazzy-depz-camera_<version>-1noble_arm64.deb` or `ros-humble-depz-camera_<version>-1jammy_arm64.deb`;
this package is version **0.8.3**. Install it with `apt`, which also takes the few ROS packages it needs:

<!-- doc-check: skip — apt installs the file the user downloaded -->
```bash
sudo apt install ./ros-jazzy-depz-camera_<version>-1noble_amd64.deb
```

If a `.sha256` file is beside the `.deb`, check the download first with `sha256sum -c <the .sha256 file>`. The `.deb` holds
the node, its launch files, the SDK's libraries, the `depz` command and the camera's udev rule; not ROS 2, CUDA or the
depth models. To update, install the newer file the same way; `sudo apt remove ros-jazzy-depz-camera` takes it away.
The camera's body for a robot's URDF is a second, small package, `ros-jazzy-depz-description_<version>-1noble_all.deb`
(`ros-humble-...-1jammy_all.deb`), one file for x86_64 and ARM64, on the same release ([On a robot](guide.md#on-a-robot)); the
driver does not need it.
Each file is on the release also without its version, for a link that stays the same from release to release:
`https://github.com/depz-ai/depz-camera-sdk/releases/latest/download/ros-jazzy-depz-camera_amd64.deb` (and
`ros-jazzy-depz-camera_arm64.deb`, `ros-jazzy-depz-description_all.deb`, the `humble` ones alike, each with its `.sha256`).

The ARM64 files are added to a release a few hours after the others. While the newest release has none, take them from
the latest release that has them; at the time of writing that is [0.7.3](https://github.com/depz-ai/depz-camera-sdk/releases/tag/v0.7.3).

### 3. Find the camera

Plug the camera in and list it:

```bash
ros2 run depz_camera list_cameras
```

One line for each camera, `namespace serial`; with two cameras, for example:

<!-- doc-check: skip — the program's output, a sample -->
```text
varius_0 <SERIAL>        # the family and its number (by serial): the namespace
minima_0 <SERIAL>        # `cameras:=all` starts both, each in its namespace
```

No line: [Camera access](#camera-access), then
[The node does not find the camera](guide.md#the-node-does-not-find-the-camera).

### 4. Doctor

`doctor` checks the computer and says what is missing, one line each: `OK`, or `WARN` / `FAIL` with the command that
mends it. It starts no stream and calls no network address:

```bash
ros2 run depz_camera doctor
```

<!-- doc-check: skip — the program's output, a sample -->
```text
OK    versions: package <version>, SDK library <version>, ROS jazzy
OK    cameras the SDK can use: DEPZ Varius <serial>
OK    depth engines the SDK runs: onnx-cpu  — no GPU engine runs: depth_model:=default is the classical matcher sgbm (a neural model would run on the CPU, about 1 frame a second)
OK    recalibration: the node's parameter recalibration, default memory  — corrected while the node runs, never stored; README 'Recalibration'
WARN  compressed_image_transport is not installed (colour images as JPEG)  — sudo apt install ros-jazzy-image-transport-plugins
OK    releases: this is SDK <version>  — newer versions: https://github.com/depz-ai/depz-camera-sdk/releases (doctor makes no network call)
```

The line `depth engines` says what the node runs when you name no model: `sgbm`, or a neural model and its engine.
A `FAIL` stops the camera; a `WARN` only an optional part (compression, `depth_image_proc`, RViz, the GPU). The exit
code is 0 when nothing fails. With no camera found, `doctor` also says whether the udev rule and your access are in
place ([Camera access](#camera-access)).

### 5. Check

Start the node in one terminal:

```bash
ros2 launch depz_camera depz_cameras.launch.py cameras:=all
```

`cameras:=all` starts every camera `list_cameras` showed, each in the namespace it printed. With one camera you may
leave it out: that camera gets the namespace `/depz`. In a second terminal, with the namespace of step 3:

<!-- doc-check: skip — a ROS command on a running node; the namespace is the user's -->
```bash
ros2 topic hz /<namespace>/depth/image_rect      # a rate line every second: camera, SDK and node all work
```

On a computer without a GPU engine the node runs the classical matcher `sgbm` on the CPU, at about 24 depth frames a second
on a PC. With an NVIDIA GPU and its engine pack, or on a Rockchip board with an NPU, it runs a neural model there
([Depth on the GPU](guide.md#depth-on-the-gpu)); the log says which: `depth: <model> <variant> on <engine>`. Done: the
[Guide](guide.md#run) and the [Examples](examples.md#examples) go on from here. No rate line: [Troubleshooting](guide.md#troubleshooting).

### Camera access

`list_cameras` lists your camera: nothing to do here. The `.deb` installs this udev rule as
`/usr/lib/udev/rules.d/70-depz-camera.rules`; it applies to a camera plugged in after the install, so plug it in again.
A user logged in at the computer is allowed by the rule; a user who is not (a robot you log into over `ssh`) needs the
`video` group. Without the `.deb`, write the rule yourself:

<!-- doc-check: skip — system files and commands, nothing of this repository to check -->
```bash
sudo tee /etc/udev/rules.d/70-depz-camera.rules >/dev/null <<'EOF'
SUBSYSTEM=="video4linux", ATTRS{idVendor}=="1bcf", MODE="0660", GROUP="video", TAG+="uaccess"
SUBSYSTEM=="usb", ENV{DEVTYPE}=="usb_device", ATTR{idVendor}=="1bcf", MODE="0660", GROUP="video", TAG+="uaccess"
EOF
sudo udevadm control --reload-rules && sudo udevadm trigger
sudo usermod -aG video $USER      # then log in again
```

A node that is refused ends at once with `no permission to open the camera` or `no permission to use the USB device`.

### Optional: depth on the GPU

On an NVIDIA GPU (GTX 16-series or RTX 20-series and newer, **driver 580 or newer**: `nvidia-smi` shows it) the node runs
the SDK's neural depth model, which fills the plain surfaces `sgbm` leaves empty. It needs an *engine pack*, installed
once per machine: `cuda13-bundled`, 1.5 GB, the CUDA and cuDNN runtimes inside. They are NVIDIA's software, under NVIDIA's
licences ([CUDA](https://docs.nvidia.com/cuda/eula/index.html),
[cuDNN](https://docs.nvidia.com/deeplearning/cudnn/backend/latest/reference/eula.html)); `--accept-license nvidia` says
that you accept them:

<!-- doc-check: skip — downloads NVIDIA's runtimes (1.5 GB) onto the user's machine -->
```bash
depz engines list                                             # what is installed
depz engines install cuda13-bundled --accept-license nvidia
```

Start the node again: its log says `depth: lite-any-stereo … on onnx-cuda`. More: [Depth on the GPU](guide.md#depth-on-the-gpu).

On a Rockchip board nothing of this applies: [A Rockchip board](guide.md#a-rockchip-board).

### Optional: compressed topics

To send depth or colour compressed (over Wi-Fi: [Point cloud](guide.md#point-cloud)), install ROS's compression plugins on both
computers; for the point cloud built on another computer (`depz_cloud.launch.py`) that computer also needs
`depth_image_proc`:

<!-- doc-check: skip — apt packages of ROS itself, not a package of this repository -->
```bash
sudo apt install ros-jazzy-image-transport-plugins ros-jazzy-depth-image-proc
```

### From source

For developers of the package, and for a system without a `.deb` (another Ubuntu or ROS 2 distribution). The
package's sources are open (Apache-2.0) in the folder `ros2/` of the public SDK repository; they build against the SDK's
release archive of the same version, `depz-sdk-native-<version>-linux-x86_64.tar.gz` or `-linux-aarch64.tar.gz`, from
the same release. Unpack it where it can stay, then build with `colcon` (`ARCH` is `x86_64` or `aarch64`):

<!-- doc-check: skip — git, rosdep and colcon on the user's machine -->
```bash
ARCH=$(uname -m)
tar -xzf depz-sdk-native-<version>-linux-$ARCH.tar.gz -C ~
git clone --depth 1 --branch v<version> https://github.com/depz-ai/depz-camera-sdk.git ~/depz-camera-sdk
mkdir -p ~/depz_ws && cd ~/depz_ws
sudo rosdep init                     # once per machine; "already exists" is fine
rosdep update
rosdep install --from-paths ~/depz-camera-sdk/ros2 --ignore-src -y
colcon build --base-paths ~/depz-camera-sdk/ros2 \
  --cmake-args -Ddepz_DIR=$HOME/depz-sdk-native-<version>-linux-$ARCH/lib/cmake/depz
source ~/depz_ws/install/setup.bash  # in every terminal, after ROS itself
```

Then write the udev rule yourself ([Camera access](#camera-access)), and use
`~/depz-sdk-native-<version>-linux-$ARCH/bin/depz` where this page says `depz`.
