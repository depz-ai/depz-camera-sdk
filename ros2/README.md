# depz_camera

DEPZ stereo cameras in ROS 2 (Humble and Jazzy): one node for each camera, on the SDK's public API
(`depz/depz.hpp`) and nothing else. The SDK knows nothing of ROS; this package is built outside the
monorepo, against the SDK's release archive. The node publishes the rectified stereo pair, `camera_info`,
metric depth, an organized point cloud, TF and `/diagnostics`; it can also take the pair from ROS (a simulator)
in place of a camera.

```bash
ros2 launch depz_camera depz_cameras.launch.py
```

Contents: [Install](#install) · [Doctor](#4-doctor) · [Run](#run) · [One node, one camera](#one-node-one-camera) ·
[Topics](#topics-relative-to-the-namespace) · [Depth on the GPU](#depth-on-the-gpu) · [Point cloud](#point-cloud) ·
[On a robot](#on-a-robot) · [Path and map](#path-and-map) · [RViz](#rviz) · [Input from ROS](#input-from-ros) · [QoS](#qos) ·
[Reliability](#reliability) · [Examples](#examples) · [Troubleshooting](#troubleshooting) · [Limitations](#limitations)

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
this package is version **0.9.5**. Install it with `apt`, which also takes the few ROS packages it needs:

<!-- doc-check: skip — apt installs the file the user downloaded -->
```bash
sudo apt install ./ros-jazzy-depz-camera_<version>-1noble_amd64.deb
```

If a `.sha256` file is beside the `.deb`, check the download first with `sha256sum -c <the .sha256 file>`. The `.deb` holds
the node, its launch files, the SDK's libraries, the `depz` command and the camera's udev rule; not ROS 2, CUDA or the
depth models. To update, install the newer file the same way; `sudo apt remove ros-jazzy-depz-camera` takes it away.
The camera's body for a robot's URDF is a second, small package, `ros-jazzy-depz-description_<version>-1noble_all.deb`
(`ros-humble-...-1jammy_all.deb`), one file for x86_64 and ARM64, on the same release ([On a robot](#on-a-robot)); the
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
[The node does not find the camera](#the-node-does-not-find-the-camera).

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
([Depth on the GPU](#depth-on-the-gpu)); the log says which: `depth: <model> <variant> on <engine>`. Done: the
[Guide](#run) and the [Examples](#examples) go on from here. No rate line: [Troubleshooting](#troubleshooting).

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

Start the node again: its log says `depth: lite-any-stereo … on onnx-cuda`. More: [Depth on the GPU](#depth-on-the-gpu).

On a Rockchip board nothing of this applies: [A Rockchip board](#a-rockchip-board).

### Optional: compressed topics

To send depth or colour compressed (over Wi-Fi: [Point cloud](#point-cloud)), install ROS's compression plugins on both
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

## Test

```bash
colcon test --packages-select depz_camera && colcon test-result --verbose    # or: ctest, in the build directory after the install
```

`test/test_contract.cpp` (gtest) runs the node in its own process on the SDK's tiny stereo recording, no camera, with `depth_model:=sgbm depth_variant:=360x640`,
and a probe node reads the contract from what arrives: the topics of the [Topics](#topics-relative-to-the-namespace) table and their types; the `frame_id` of each; `left` and `right` `camera_info`
of one size, the right `P[0,3] = -fx * B < 0` (REP 104); `depth/image_rect` 32FC1, NaN or finite metres above 0, the size of `left/image_rect`; `points` organized,
`x y z rgb`; the `/tf_static` chain `<prefix>_link -> left -> right optical`; a `/diagnostics` status that is `OK`, `STREAMING`. It takes 2 s. In the monorepo it finds
`contracts/recording/tiny_stereo.mkv`; elsewhere pass a stereo recording (`colcon test --cmake-args -DDEPZ_TEST_RECORDING=<file.mkv>`); without one the tests
are skipped, saying so.

The standard ROS lint tests (`ament_lint_common`: copyright, cppcheck, cpplint, flake8, lint_cmake, pep257, uncrustify, xmllint) run with them on every file of
the package, and pass on Humble and on Jazzy (whose flake8 wants single quotes); `ament_uncrustify --reformat` fixes a style divergence of the C++. cppcheck
reads the node's sources, `src/` (the gtest macros of `test/` are syntax errors to it); the cppcheck of Ubuntu 22.04 (2.7) and 24.04 is refused by
`ament_cppcheck` unless `AMENT_CPPCHECK_ALLOW_SLOW_VERSIONS` is set. `-DDEPZ_CAMERA_WERROR=ON` makes a warning of the package's own code an error (its flags are the SDK's own:
`-Wall -Wextra -Wpedantic -Wshadow -Wconversion`).

The `.deb` is built and checked in containers (docker, or podman: `DOCKER=podman`; the folder `packaging/`, next to this package). `packaging/build_deb.sh SDK_DIR`
builds it from the SDK's unpacked release archive in the ROS image of the distribution (`humble`, the default, or `jazzy`), and refuses a package with a test build of the SDK in it, a version that
is not the SDK's, a missing licence or udev rule, a path of the build machine (a person's home), a RUNPATH that is not relative or dependencies it could not compute;
the SDK's libraries go into a folder of their own, `/opt/ros/<distro>/lib/depz_camera_sdk/`, off the `LD_LIBRARY_PATH` of a ROS shell, so a program
that links another copy of the SDK never loads this one;
`packaging/test_refusals.sh SDK_DIR` shows each refusal. `packaging/accept_deb.sh DEB SDK_DIR` installs the file on a bare Ubuntu with ROS from `apt`, launches it on the
tiny recording, measures the rates, removes it again and compares the files of the machine with those from before; `lintian` runs there too.

The site pages in `docs/` are cut from this file by `depz_camera/scripts/gen_docs.py` (`docs/intro.md` is written by hand): edit this README, then
`python3 depz_camera/scripts/gen_docs.py` writes the pages. CTest runs `scripts/gen_docs.py --check` as `docs_current` (plain Python, no ROS); it fails when
a page is stale, a link of a page reaches nothing, a `ros2 launch` / `ros2 run` line here names a launch argument, a program or a parameter
the package does not have, an inline code span of this README or of `docs/intro.md` runs over a line break (the site's renderer breaks on it),
or a page breaks a rule of the site: one `# ` title on the first line, a language on every code block, no picture, nothing private
(comments too: they reach the site's `.md` copies), and the SDK version in `install.md`.
`docs_generator` (`depz_camera/test/test_gen_docs.py`) tests that check on edited copies of this README.

## Run

```bash
ros2 launch depz_camera depz_cameras.launch.py                       # the only camera attached
ros2 launch depz_camera depz_cameras.launch.py cameras:=all          # a node for every camera the SDK can use
ros2 launch depz_camera depz_cameras.launch.py cameras:=SERIAL
ros2 launch depz_camera depz_cameras.launch.py cameras:=front=SERIAL1,rear=SERIAL2,test=clip.mkv
ros2 launch depz_camera depz_cameras.launch.py cameras:=stereo=ros:/sim   # the pair a simulator sends (Input from ROS)
ros2 launch depz_camera depz_cameras.launch.py container:=true ...   # all the nodes in one process
ros2 run depz_camera camera_node --ros-args -r __ns:=/front -p serial:=SERIAL
```

### Recalibration

A stereo camera's eyes move a little over time (a knock, heat); the SDK measures it on the picture and corrects the
calibration's rotation. The parameter `recalibration` (a launch argument too) says what the node lets it do:

| `recalibration` | |
|---|---|
| `memory` (default) | corrected while the node runs, never stored: each start begins from the correction stored in the camera |
| `off` | nothing is measured into a correction; the correction stored in the camera stays in force |
| `store` | corrected, and each correction stored in the camera, with a copy on the website unless `recalibration_web_copy:=false` |

On the command line `-p recalibration:=off` works as written. ROS reads a bare `on`, `off`, `yes`, `no` or a number as YAML, not as
text: for another text parameter write such a value in two pairs of quotes, `-p frame_prefix:="'on'"` (the node says so).

The driver's default is `memory`, not the SDK's `store`-like default for a live camera: a correction measured on a moving
robot has not been checked yet (Limitations). A recording plays with recalibration `off`, whatever is asked. A correction
changes the baseline a little: the right eye's frame on `/tf_static` is sent again when it moved by more than 10
micrometres. `/diagnostics` gives the mode, where corrections go and the state ([/diagnostics](#diagnostics)); the SDK's
log lines, in the node's log, say what it does.

### A calibration from a file

The node rectifies with the calibration stored in the camera. `calibration:=FILE` gives it another one, the SDK calibration
JSON: a copy you keep of the camera's own (from before a knock, from another computer), or what the viewer's and the production
program's "Save calibration to file" write. `save_calibration` writes the camera's (with its stored correction; `--uncorrected`:
the factory calibration alone), reading the camera and writing nothing to it:

<!-- doc-check: skip — SERIAL stands for the serial number of a camera; the file is the user's -->
```bash
ros2 run depz_camera save_calibration ~/front.json SERIAL
ros2 launch depz_camera depz_cameras.launch.py cameras:=front=SERIAL calibration:=$HOME/front.json
```

- The file names its camera (`depz.serial`, `serial_number` or `depz_calibration_report.serial`); the node checks it against
  the camera it opens and stops (exit 1) on another camera's file, never falling back to the camera's own calibration. A file
  that names no camera is used, with one WARN line that it is not checked. The lens model must be the camera's.
- Nothing is written to the camera, and the camera's stored correction does not apply to the file's calibration. The
  recalibration (`memory`, the default) corrects the file's calibration while the node runs and starts from zero at each start;
  `recalibration:=store` is refused with a file (it would store a correction of a calibration the camera does not have).
  `/diagnostics` says `calibration: file <path>` and, in `calibration_note`, that the recalibration starts from zero each run.
- `calibration:=` of the launch is for one camera. Several cameras take theirs from a parameters file, one block per node
  (`/<namespace>/camera`), given as `params_file:=`:

<!-- doc-check: skip — a parameters file of the user's; the serials and paths are theirs -->
```yaml
/front/camera:
  ros__parameters:
    calibration: /opt/robot/front.json
/rear/camera:
  ros__parameters:
    calibration: /opt/robot/rear.json
```

<!-- doc-check: skip — SERIAL1 and SERIAL2 stand for the serials of two cameras -->
```bash
ros2 launch depz_camera depz_cameras.launch.py cameras:=front=SERIAL1,rear=SERIAL2 params_file:=$HOME/calibrations.yaml
```

### Exposure

How long the camera collects light, and how much it amplifies it, decide between blur and noise. The defaults suit a camera
that stands still. For SLAM and on a robot take `low_blur`:

```bash
ros2 launch depz_camera depz_slam.launch.py                                   # low_blur, 10 ms at most, the pair without depth
ros2 launch depz_camera depz_cameras.launch.py auto_exposure:=true exposure_priority:=low_blur exposure_max_ms:=10
ros2 launch depz_camera depz_cameras.launch.py auto_exposure:=false exposure_ms:=5 gain:=20
```

These parameters change while the node runs. A parameter you give is written to the camera, and again when it comes back after an
unplug; one you do not give stays as the camera has it, so give `auto_exposure:=true` with the limits: another program may have left the
camera in manual exposure. The camera itself may keep what was written after the node ends. A node that was killed leaves the camera
in manual exposure; it is put right when the node, or any program with this SDK, opens the camera again.

| Parameter | Default | |
|---|---|---|
| `auto_exposure` | `true` | the exposure and the gain follow the light; `false`: they are `exposure_ms` and `gain` |
| `exposure_priority` | `low_noise` | what the automatic prefers: `low_noise`, a longer exposure before more gain; `low_blur`, more gain before a longer exposure |
| `exposure_min_ms` | `0` | the automatic's shortest exposure, 0 to 80 ms; 0: the camera's shortest |
| `exposure_max_ms` | `0` | the automatic's longest exposure, 0 to 80 ms; 0: as long as the frame allows |
| `gain_min` | `0` | the automatic's smallest gain, 0 to 95; 0: none. The same value as `gain_max` locks the gain. Above `gain_max` it is refused |
| `gain_max` | `95` | the automatic's largest gain, 0 to 95; it reads the camera's last useful one when that is lower |
| `exposure_lock` | `false` | `true`: the automatic holds the exposure and gain it has at that moment, after an unplug too. Lock it once the picture is good, not at the start |
| `exposure_ms` | `0` | with `auto_exposure` `false`: the exposure, up to 80 ms; 0: as it is |
| `gain` | `-1` | with `auto_exposure` `false`: the gain, a number of the camera's own scale; -1: as it is |
| `white_balance_lock` | `false` | `true`: the automatic white balance is off, the colours stay. At the start and after an unplug the automatic first finds those of the present light, for 90 frames (3 s at 30 frames a second; not on an Odin) |
| `power_line_frequency` | `50` | the lamps' mains: `50` or `60` Hz, `0` for none |

<!-- doc-check: skip — ROS's own parameter tool on a running node -->
```bash
ros2 param set /depz/camera exposure_max_ms 5.0
ros2 param get /depz/camera exposure_max_ms          # the step the camera took, a little less than 5
ros2 param set /depz/camera auto_exposure false      # first; then exposure_ms and gain
ros2 param set /depz/camera exposure_ms 5.0
```

**The viewer's modes** are these parameters. All of the automatic ones have `auto_exposure` `true`:

| Mode | `exposure_priority` | `exposure_min_ms` | `exposure_max_ms` | `gain_min` | `gain_max` | |
|---|---|---|---|---|---|---|
| Less noise | `low_noise` | 0 | 0 | 0 | 95 | longer exposures, for a camera that stands still |
| Less blur | `low_blur` | 0 | 10 | 0 | 95 | short exposures and more gain, for motion |
| Low light | `low_noise` | 0 | 80 | 0 | 95 | for a dark room and a camera that stands still: up to 60 ms, so fewer frames a second |
| Locked exposure | as it is | your ms | the same ms | 0 | 95 | the exposure stays, the gain follows the light |
| Locked gain | as it is | 0 | 0 | your gain, 1 or more | the same gain | the gain stays, the exposure follows the light |

A lock cannot follow every light: where the free one of the two is at its end, the picture gets dark or bright. With a locked gain the
picture is also a little off the wanted brightness, as the camera has only a few exposures. The exposure and the gain of now are in
[`metadata`](#topics-relative-to-the-namespace). Custom is `auto_exposure` `false` with your `exposure_ms` and `gain`.

To change the mode of a running node, load a file with its values, `auto_exposure` first:

<!-- doc-check: skip — a parameters file of the user's and ROS's own parameter tool on a running node -->
```bash
cat > low_light.yaml << 'END'
/depz/camera:
  ros__parameters: {auto_exposure: true, exposure_priority: low_noise, exposure_min_ms: 0.0, exposure_max_ms: 80.0, gain_min: 0, gain_max: 95}
END
ros2 param load /depz/camera low_light.yaml
```

`ros2 param load` and `ros2 param set` set one parameter after the other, and `gain_min` above `gain_max` is refused at each step. To move
a locked gain to another value with them, set `gain_min` to 0, then `gain_max`, then `gain_min`. A program that sets both in one
`set_parameters_atomically` call needs no order.

The camera has a few steps, not every exposure: about 0.6, 1.2, 2.5, 5, 10, 20 and 30 ms with the mains at 50 Hz, and
0.5, 1, 2.1, 4.2, 8.3, 16.6 and 25 ms at 60 Hz. `exposure_min_ms` is rounded up to one of them, the other times down.

- **What a parameter reads** is what is in force: a time is the camera's step, and a limit of 0 reads the shortest or the longest
  step the automatic takes. While the camera is away it reads what the camera will get. While the automatic runs, `exposure_ms`
  reads 0 and `gain` -1: what it chose is in [`metadata`](#topics-relative-to-the-namespace).
- **A refused value** changes nothing, and `ros2 param set` says why: out of range, refused by the camera, or `exposure_ms` and `gain`
  while the automatic runs.
- **Not on every camera.** `exposure_priority`, `exposure_min_ms`, `exposure_max_ms`, `gain_min`, `gain_max`, `exposure_lock` and
  `exposure_ms` come with the automatic exposure of the SDK, which runs on a Varius, a Minima and a Clarity on Linux. On an Odin
  the camera's own automatic runs: the node says so once in the log, goes on without them, and refuses to set them. The rest works
  on every camera.
- **A recording** and `input:=ros` have no camera to set: the parameters are not used there.

**Which settings for SLAM.** `low_blur` with `exposure_max_ms` 10. `depz_slam.launch.py` sets both, and a node with `slam:=true` takes
them by itself: the values of Less blur for each exposure parameter you did not give, none of them with `auto_exposure:=false`. If the picture still smears
when the robot turns, take 5; it gets noisier, or dark in a dim room. Leave the automatic on where the light changes. Fixed values
(`auto_exposure:=false`) are for a place whose light does not change.

**The stamp** of every image is the middle of its exposure: halfway between the start of the first row's and the end of the last row's. That
holds for every exposure: do not add or subtract any part of it. (A recording is stamped when it is played.)

**What slows the stream.** An exposure cannot be longer than its frame: 33 ms at 30 frames a second. `exposure_max_ms` or
`exposure_ms` above that makes the frames longer, and there are fewer of them. `exposure_max_ms` 0 never slows the stream where the
SDK's automatic runs; a camera's own automatic does in a dim room
([Few frames a second in a dim room](#few-frames-a-second-in-a-dim-room)).

**Bands under lamps.** Lamps flicker with the mains, and an exposure that does not hold whole flickers has bright and dark bands.
Set `power_line_frequency` to the country's mains. Exposures of 10, 20 or 30 ms have no bands at 50 Hz, and 8.3, 16.7 or 25 ms at
60 Hz: `exposure_max_ms` 10 becomes the right one of these. Any shorter exposure can have bands, also when the automatic takes it in bright
light. `exposure_min_ms` 10 prevents that, and may make a bright picture too bright.

### Frame rate

`frame_rate` is how many frames a second the camera is asked for; 0, the default, is the camera's default mode (30). It is read
when the node starts, for a camera alone (a recording and `input:=ros` have their own rate).

```bash
ros2 launch depz_camera depz_cameras.launch.py frame_rate:=60
ros2 launch depz_camera depz_path_and_map.launch.py frame_rate:=90
```

| Camera | Rates with both eyes | Its picture |
|---|---|---|
| Varius, Minima | 30, 25, 20, 15, 10, 7.5, 5; with a firmware that has the fast modes 60 and 90 too | 640 x 360, at 60: 1280 x 720 |
| Varius V | as a Varius, without 90 | the same |
| Clarity | 30, 25, 20, 15, 10, 7.5, 5 | 1280 x 720 |

A rate the camera does not have stops the node (exit 1); the message names those it has.

- **Depth slower than the camera.** The depth takes the newest picture each time it is free, and the pictures between are left out: the node
  then publishes the images and the depth together at the depth's rate, no older than before. In `/diagnostics` `camera_hz` is
  the camera's rate, `published_hz` and `depth_hz` the depth's, and `camera_drops` counts what was left out. That is not a fault. For every
  picture take `depth_model:=none`. SLAM reads the camera's pictures itself and does not wait for the depth; what the computer is too
  slow for is in `slam_skipped_share`, with a warning when it is too much ([Path and map](#path-and-map)).
- **Fewer frames than asked for in the dark.** An exposure longer than a frame makes the frame longer. With Low light
  (`exposure_max_ms` 80) a dark room gives about 16 frames a second whatever `frame_rate` says, and more light brings the rate back. At 60 a frame
  has room for about 16 ms and at 90 for 11 ms. With the mains at 50 Hz the longest exposure that fits is 10 ms at both, a third of the 30 ms at
  30 frames a second: a darker picture, or more gain (measured on a Minima).

### The time of a pixel

The sensor exposes its rows one after the other (rolling shutter). The stamp is the middle of the whole picture's exposure; the
first and the last row's are up to 15 ms before and after it. The node publishes when each pixel was exposed, as an image of the
same size as the picture beside it:

| Topic | The pixels of |
|---|---|
| `left/time_offset`, `right/time_offset` | `left/image_rect`, `right/image_rect` and their colour images; the left one also of `depth/image_rect` |
| `left_raw/time_offset`, `right_raw/time_offset` | `left_raw/image_raw`, `right_raw/image_raw` |

`32FC1`, seconds from the stamp of the picture to the middle of the pixel's exposure, negative before it; NaN for a pixel that shows
nothing of the lens. The scaling, the turned sensors of a Varius V and the rectification are in it already:

<!-- doc-check: skip — a formula: the values come from the program's topics -->
```python
time = stamp + time_offset[v, u]      # seconds; stamp: header.stamp of the picture, not of the offsets
```

The offsets do not depend on the exposure and are published once, and again when they change (a correction, another mode of the camera).
They are latched: subscribe with the durability `transient_local`, or nothing comes.

```bash
ros2 topic echo --once --no-arr --qos-durability transient_local --qos-reliability reliable /depz/left/time_offset
```

**In the cloud.** `cloud_time:=true` gives every point of `points` the field `time`: float32, seconds from the stamp of the cloud, the
name and the unit of the Velodyne driver's. The stamp is the middle of the picture, so half of the points have a negative time: a
program that takes the stamp for the first point's time needs its option for that, or a shift.

`metadata` says how exact it is, and what the times are made of:

| Value | |
|---|---|
| `timestamp_uncertainty_ms` | how far off the stamp can be: common to all rows of a picture |
| `time_source` | `device_clock`: timed by the camera's clock; `arrival`: by the frame's arrival at the computer, less exact |
| `row_time_us`, `rows` | from one captured row to the next; captured rows of one eye |
| `first_row_offset_ms` | the middle of the first captured row's exposure minus the stamp; negative |
| `rows_are`, `left_first_row_at`, `right_first_row_at` | `rows`, or `columns` for a Varius V, whose sensors are mounted turned; the side of each eye's picture the first captured row is at: `top`, `left`, `right` |

- **A recording** is stamped when it is played: there the offsets give the time within the picture, not when it was taken.
- **`input:=ros`** has no row times: none of this is published, and the field `time` is NaN.

### What goes to the network

The node itself sends nothing anywhere but ROS topics. The SDK under it reaches `depz.ai` for three things, each with its
switch:

| What | When | Off |
|---|---|---|
| a camera's calibration from the website | finding a camera whose own stored calibration cannot be read | `DEPZ_CALIBRATION_WEB=off` in the node's environment (it switches the copy of a correction off too) |
| a copy of a correction | `recalibration:=store` only | `recalibration_web_copy:=false`, or `recalibration:=memory` / `off` |
| a depth model's files | the first start with a neural model on that computer (then they are in the user's cache) | download them before with `fetch_model` ([A robot without network](#a-robot-without-network)), or `depth_model:=sgbm` |

## One node, one camera

The namespace names the camera and every frame starts with its own prefix (`frame_prefix`, default the
namespace): two nodes share nothing but `/tf_static`. A camera the launch names no namespace for is in `depz` (one camera),
`depz_<i>` (the i-th entry of `cameras:=`, from 0) or `<family>_<i>` (`cameras:=all`: `varius_0`, `varius_1`, `minima_0`, numbered in
the order of the serials). A default namespace never holds the serial: topic and frame names go into bags, logs and screenshots. The
serial is in the node's log and in [/diagnostics](#diagnostics). Give a name (`cameras:=front=SERIAL`) for a name that stays when a
camera is replaced. A camera that is not attached yet is waited for, and a
camera that goes is looked for again ([Reliability](#reliability)). A node whose camera has no usable firmware, or is one of
several with no `serial` named, says why and exits with 1; the others go on.

| Parameter | Default | |
|---|---|---|
| `serial` | `""` | the camera; empty: the only one attached (several: an error naming them) |
| `recording` | `""` | a `.mkv` recording in place of a camera; `loop` (default true) |
| `frame_prefix` | namespace | `<prefix>_link`, `<prefix>_left_optical_frame`, `<prefix>_right_optical_frame` |
| `depth_model` | `default` | the model the SDK recommends for this computer's GPU or NPU, else `sgbm` ([Depth on the GPU](#depth-on-the-gpu)); a model's name; `none`: no depth |
| `depth_variant`, `depth_engine` | `""` | the model's variant and the engine (empty: the SDK's choice) |
| `depth_threads` | `0` | how many CPU threads the depth model runs on (the engine option `num_threads`; an engine that runs on a GPU or an NPU may refuse it). 0: the engine's own number, and with `slam:=true` on a Raspberry Pi 5 it is 1. For `sgbm` and `stereo_bm` it is one number for every node of the process, picture decoding included |
| `input` | `camera` | `camera`: `serial` or `recording`; `ros`: a stereo pair from ROS ([Input from ROS](#input-from-ros)) |
| `recalibration`, `recalibration_web_copy` | `memory`, `true` | `off`, `memory`, `store`; with `store`, a copy on the website ([Recalibration](#recalibration)) |
| `calibration` | `""` | a file with the camera's calibration in place of the one it stores ([A calibration from a file](#a-calibration-from-a-file)) |
| `camera_clock` | `true` | the frames of a camera are timed by its own clock; `false`: by their arrival at the computer, less exact (`time_source` and `timestamp_uncertainty_ms` of [`metadata`](#topics-relative-to-the-namespace) say so) |
| `frame_rate` | `0` | the camera's frames a second; 0: its default mode ([Frame rate](#frame-rate)) |
| `parent_frame`, `mount_xyz`, `mount_rpy`, `publish_tf` | `""`, `[0,0,0]`, `[0,0,0]`, `true` | where the camera hangs on a robot ([On a robot](#on-a-robot)) |
| `slam` | `false` | the camera's path and the map of the place, with parameters of its own ([Path and map](#path-and-map)) |

The exposure parameters are in [Exposure](#exposure); they and `slam_map_file` change while the node runs, the others are fixed. The reliability parameters (`reconnect_period_s`, `reconnect_timeout_s`,
`stall_timeout_s`, `exit_on_failure`) are in [Reliability](#reliability).

## Reliability

A camera that goes away (a cable pulled, a hub that resets, a stream that falls silent) does not end its node. The
node drops the pipeline, looks for the camera by its serial, and builds a new pipeline on the same depth model when
it is back; topics, frame names and `/tf_static` stay, nothing is loaded again (a neural model warms up once more:
about a second on the CPU). The log says it once each way:

```text
[WARN] camera lost: the camera's stream stopped (...); looking for the camera every 1.0 s
[INFO] camera back after 3.0 s (attempt 2)
```

The SDK's own two ERROR lines about the stopped stream come first; they are the cause, not a second problem. A
camera that is not attached when the node starts is waited for the same way (`no camera yet: ...`).

| State | |
|---|---|
| `STARTING` | until the first frame (a depth model warms up) |
| `STREAMING` | frames flow |
| `LOST` | the camera is gone, or sent nothing for `stall_timeout_s`: it is looked for; also a camera not attached yet |
| `FAILED` | what no camera coming back mends (below), or `reconnect_timeout_s` is up: the node does no more and says so |
| `ENDED` | a recording with `loop:=false` has played to its end |

| Parameter | Default | |
|---|---|---|
| `reconnect_period_s` | `1.0` | how often a lost camera is looked for; one that is there but does not open or stream is tried again after twice the time each time, up to 10 s |
| `reconnect_timeout_s` | `0` | seconds a camera may stay away before the node fails; 0: for ever |
| `stall_timeout_s` | `3.0` | a camera that sends no frame this long is lost, as if unplugged; with `blind_range_m` also the age of the last cloud from which `blind/points` is a wall ([How late the depth may be](#how-late-the-depth-may-be)) |
| `exit_on_failure` | `true` | `FAILED` ends a program run alone (`ros2 run`) with exit code 1; a recording's end with 0 |

These are what no camera coming back mends, so they fail at once: no permission on the device, a camera with no usable
firmware, no calibration, a model that does not build, a recording that is missing, several cameras attached and no
`serial` named. Run alone, the node then exits with 1 (`exit_on_failure`); in a container
(`container:=true`, or any component loaded into another process) it never stops the process: it is `FAILED`, says
so in `/diagnostics`, and the other cameras go on. The launch file's `respawn:=true` starts a process again 2 s after it
exits, for a crash or a node that exited on a failure; a camera that goes needs no respawn.

A frame that cannot be published (a message that cannot be built or sent) is lost alone: the stream goes on, the log says
it the first time (then every hundredth), and `/diagnostics` counts it (`publish_errors`, `WARN`).

`input:=ros` has no camera to look for: no pair for `stall_timeout_s` is `LOST` (a WARN in `/diagnostics`, one line in
the log) and the node waits; when the pair comes back it says `input back after X s`.

### /diagnostics

Once a second, one status for each node: `<node's full name>: stream` (`/minima/camera: stream`), `hardware_id` the
serial. `OK` while frames flow; `ERROR` when the camera is `LOST` or `FAILED` or no frame came for more than 2 s;
`WARN` while starting and after a recording ended, on `input:=ros` for a quiet topic, and once a frame could not be
published.

| Value | |
|---|---|
| `state` | the table above |
| `camera_hz`, `published_hz`, `depth_hz` | what the camera sends; what the node published (a frame that does not decode is lost between the two); frames with a depth map |
| `camera_drops`, `output_drops`, `usb_frames_lost` | the SDK's counters, summed over every connection since the node started |
| `reconnects` | how many times a camera that had streamed came back |
| `seconds_since_last_frame`, `last_error` | the silence now; the last problem, in words (kept after it is mended) |
| `publish_errors`, `last_publish_error` | frames that could not be published since the start, and why the last one was not |
| `texture` | only with `blind_range_m`: the texture of the last picture a cloud was made of, in grey levels; the status is `ERROR` `blind: ...` below `blind_texture` |
| `cloud_age_s` | only with `blind_range_m`: how old the last cloud is now, from its stamp; the status is `ERROR` `late: ...` above `stall_timeout_s` |
| `calibration`, `calibration_note` | where the calibration comes from: `camera`, or `file <path>` with the note that the recalibration starts from zero each run (none for an input from ROS) |
| `recalibration`, `recalibration_stored`, `recalibration_state` | the SDK's recalibration mode in force (`off`, `continuous`; `unavailable` for a camera it cannot recalibrate); where corrections are stored (`no`, `camera`, `camera and website`); the state (`starting`, `aligned`, `adjusting`, `misaligned`, `not_enough_data`, `no_texture`, ...) |
| `recalibration_row_misalignment_px`, `recalibration_corrections` | how far apart the rows of the two eyes are (once measured), the corrections applied since the start; `recalibration_reason`, `recalibration_error` when there is one |

```bash
ros2 topic echo /diagnostics --field status      # or rqt_robot_monitor
ros2 run depz_camera camera_node --ros-args -r __ns:=/front -p serial:=SERIAL -p reconnect_timeout_s:=60.0
ros2 launch depz_camera depz_cameras.launch.py cameras:=all container:=true stall_timeout_s:=2.0 respawn:=true
```

Measured on the SDK's stand-in camera (a recording that streams as a camera and is unplugged on command): `/diagnostics`
is `ERROR` 1.0 s after the last frame (the SDK reports the stop at once; the rest is the 1 Hz report; 2.2 s at most with a
neural model on the CPU, whose worker ends its run first); frames are back 0.3 to 0.7 s after the camera is, with
the depth stage kept; 470 reconnects in 60 s leave the memory and the file descriptors where they were; in a container the
other camera's longest gap is the same, 130 ms, before and during an unplug.

## Topics (relative to the namespace)

| Topic | Type | |
|---|---|---|
| `left/image_rect`, `right/image_rect` | `Image` mono8 | the SDK's rectified pair, for `stereo_image_proc` |
| `left/image_rect_color`, `right/image_rect_color` | `Image` bgr8 | |
| `left/camera_info`, `right/camera_info` | `CameraInfo` | the pinhole of those pixels: D = 0, R = I, P = K \| (Tx 0 0), Tx = -fx * baseline on the right; none for a wide-angle lens (Limitations) |
| `left_raw/image_raw`, `right_raw/image_raw` | `Image` bgr8 | the eye as the camera sends it |
| `left_raw/camera_info`, `right_raw/camera_info` | `CameraInfo` | K, D, R, P of the raw eye (`Calibration::eye_rectification`); none for a wide-angle lens |
| `left/time_offset`, `right/time_offset`, `left_raw/time_offset`, `right_raw/time_offset` | `Image` 32FC1 | when each pixel of the picture beside it was exposed, seconds from its stamp ([The time of a pixel](#the-time-of-a-pixel)); latched, once per change. Not for `input:=ros` |
| `metadata` | `diagnostic_msgs/DiagnosticArray` | the exposure of the frame, with the stamp of its images: one status `exposure` with the values `exposure_ms`, `exposure_uncertainty_ms` and `gain` (the camera's own scale), and when each row was exposed ([The time of a pixel](#the-time-of-a-pixel)). A value that is not known is missing, as the gain under a camera's own automatic, and for a few frames after a change. Not for `input:=ros` |
| `depth/image_rect` | `Image` 32FC1 | metres, NaN for no depth (REP 118), aligned to `left/image_rect` |
| `depth/camera_info` | `CameraInfo` | that of the left rectified image; none for a wide-angle lens |
| `points` | `PointCloud2` | the cloud of that depth, organized, x y z rgb float32, NaN for no depth ([Point cloud](#point-cloud)) |
| `blind/points` | `PointCloud2` | only with `blind_range_m` above 0, ten times a second: empty while the camera sees; a wall of a few hundred points `blind_range_m` ahead of the lens while the picture is blind, the last cloud older than `stall_timeout_s`, the camera lost, or before its first frame ([A covered lens and a silent camera](#a-covered-lens-and-a-silent-camera)) |

`depth/image_rect` and `left|right/image_rect_color` are `image_transport` publishers: the topics above are unchanged, and with
the transport packages installed ([Point cloud](#point-cloud)) `depth/image_rect/compressedDepth` and `left/image_rect_color/compressed`
appear beside them. Only what somebody listens to is built; the raw eyes and the cloud are asked of the pipeline only then. With a depth model
the rectified images have the model's size (the canvas it runs on); `depth_model:=none` gives them at the
eye's own size. `/tf_static`: `<prefix>_link` -> `<prefix>_left_optical_frame` -> `<prefix>_right_optical_frame`
(one baseline along x).

```bash
ros2 run stereo_image_proc disparity_node --ros-args -r __ns:=/front     # a disparity image from the pair
```

## On a robot

The camera's three frames (`<prefix>` is the namespace; `frame_prefix` changes it) and what `/tf_static` says of them:

| Frame | |
|---|---|
| `<prefix>_link` | the camera's body: x forward, y left, z up (REP 103); the root of its tree |
| `<prefix>_left_optical_frame` | the left eye: x right, y down, z forward. The left images, `depth/image_rect` and `points` are in it. From the link: no translation, rotation rpy (-pi/2, 0, -pi/2), the quaternion (-0.5, 0.5, -0.5, 0.5) |
| `<prefix>_right_optical_frame` | the right eye, one baseline B along x of the left optical frame (B in metres: `-P[0,3] / P[0,0]` of `right/camera_info`) |

The node does not know the robot and publishes no `base_link` or `odom` (REP 105; with `slam:=true` it does: [Path and map](#path-and-map)). There are three ways to say where the camera is.

**The node places it.** `parent_frame` is a frame of the robot's URDF; `mount_xyz` (m) and `mount_rpy` (rad: roll, pitch, yaw about the
parent's fixed axes, as the `rpy` of a URDF `<origin>`) are the pose of `<prefix>_link` in it. `/tf_static` then also holds
`parent_frame -> <prefix>_link`. Without `parent_frame` (the default) there is no parent and `<prefix>_link` is a root; a mount without `parent_frame` is an error.

```bash
ros2 launch depz_camera depz_cameras.launch.py cameras:=front=SERIAL parent_frame:=base_link mount_xyz:=0.10,0,0.20 mount_rpy:=0,0,0
ros2 run depz_camera camera_node --ros-args -r __ns:=/front -p parent_frame:=base_link -p mount_xyz:="[0.10,0.0,0.20]"
```

The launch arguments go to every camera of the launch, so cameras with mounts of their own are one launch each (`cameras:=SERIAL`), or the URDF's.

**With the robot's URDF.** The package `depz_description` (a `.deb` of its own, `ros-<distro>-depz-description`, beside the driver's; no code,
neither the driver nor the SDK needed) carries the camera's body for the robot's description: `urdf/depz_camera.urdf.xacro`, a xacro macro
`depz_camera`. The robot's URDF includes it and calls it once for each camera. `robot_state_publisher` then publishes `parent -> <name>_link`,
and the node publishes the rest, `<name>_link -> <name>_left_optical_frame -> <name>_right_optical_frame`, from the camera's own calibration:
the URDF holds no baseline to copy, and no frame has two parents.

<!-- doc-check: skip — a part of a robot's URDF (xacro): the robot is the user's own -->
```xml
<xacro:include filename="$(find depz_description)/urdf/depz_camera.urdf.xacro"/>
<xacro:depz_camera name="front" parent="base_link" model="varius_regular">
  <origin xyz="0.20 0 0.10" rpy="0 0 0"/>
</xacro:depz_camera>
```

- `name` is the node's namespace, or its `frame_prefix`: the macro makes `front_link`, the node `front_left_optical_frame` and `front_right_optical_frame`.
  A different name leaves the node's frames without their link.
- `origin` is the pose of `<name>_link` in the parent: x forward, y left, z up. The link's origin is the left eye, and the right eye is one baseline
  to the right of it (`-y`), as in the table above.
- `model` is `minima` (the default), `clarity`, `varius_ultra_short`, `varius_v_ultra_short`, `varius_short`, `varius_regular` or `varius_long`;
  a Varius V of the same baseline takes the Varius' key. An unknown model stops `xacro` with a message that lists them.
  The body is a box of the housing behind the lenses with its inertia, no mesh, placed so that the left eye is the link's origin. The
  Minima's (16.9 x 82.3 x 21.0 mm, the lens axes 30.6 mm either side of the middle) and the Varius Regular's (23.4 x 139 x 33 mm, 52.5 mm) are
  measured; the other models' boxes (the baseline plus about 4 cm across, 3 cm deep and high) and every mass (0.1 kg) are approximations, not a
  datasheet. Put the measured ones in the table at the top of the file when you have them.
- `optical_frames` is `false` (the default). `true` adds `<name>_left_optical_frame` and `<name>_right_optical_frame` with the catalog's
  baseline, for a simulation without the driver; never with a node that publishes them (or run it with `publish_tf:=false`).

`depz_description.launch.py` (of `depz_description`) runs `robot_state_publisher` on a xacro file, with `name:=`, `model:=` and `optical_frames:=`
as the file's `xacro:arg`s (a file that declares none ignores them); without `urdf:=` it takes the package's `urdf/example_robot.urdf.xacro` (a `base_link` box and one camera, named `depz` as
the default launch does). The camera's node starts as before, with `parent_frame` empty (the default):

```bash
ros2 launch depz_description depz_description.launch.py name:=front model:=varius_regular urdf:=$HOME/my_robot.urdf.xacro
ros2 launch depz_camera depz_cameras.launch.py cameras:=front=SERIAL
ros2 run tf2_ros tf2_echo base_link front_right_optical_frame
```

Do not give `parent_frame` here: the node cannot see the URDF, and its own mount would publish `parent -> <name>_link` a second time, a second
parent of the same frame (the last transform tf2 receives wins). Nor `publish_tf:=false`: the macro has no optical frames, so there would be none.

**The URDF places it.** `publish_tf:=false`: the node publishes no TF at all (no `/tf_static` publisher), and `robot_state_publisher` has to
publish all three frames, or two parents of one frame would fight. The URDF to write is [in the examples](#the-urdf-places-the-camera).

`parent_frame` needs `publish_tf:=true` and a camera (for `input:=ros` the pair's sender owns the frames); the node says so and exits 1 otherwise.
Measured with `parent_frame:=base_link`, `mount_xyz` (0.10, -0.05, 0.20), `mount_rpy` (0.1, -0.2, 0.3): a tf2 lookup `base_link -> <prefix>_left_optical_frame`
and `-> <prefix>_right_optical_frame` equals the mount times the fixed chain (computed apart, in numpy) to 3e-16, also through the launch file and in a container.

## Path and map

With `slam:=true` the node says where the camera is and builds a map of the place, by the SDK's SLAM on the same camera, beside
the images and the depth and without slowing them. It is off by default: a node without it has none of the
topics, services and frames below.

```bash
ros2 launch depz_camera depz_path_and_map.launch.py
ros2 launch depz_camera depz_path_and_map.launch.py parent_frame:=base_link mount_xyz:=0.1,0,0.2 slam_map_file:=$HOME/home.map
```

**The library.** SLAM is a library of its own (`libdepz_slam.so.0`), not a part of this package. The node looks for it beside the
SDK's libraries and on the loader's path; `slam_library` names the file elsewhere. The Python package `depz-camera-sdk-slam` of the driver's own version
has it, and so has the archive `depz-slam-native-<version>-linux-x86_64.tar.gz` (`-linux-aarch64`) on the SDK's release. Without the library a node with `slam:=true` says so and exits; on x86_64 it needs a processor with AVX2, FMA and BMI2.

<!-- doc-check: skip — the library comes from PyPI into a folder of the user's -->
```bash
python3 -m venv ~/depz-slam && ~/depz-slam/bin/pip install --no-deps depz-camera-sdk-slam==<version>
ros2 launch depz_camera depz_path_and_map.launch.py slam_library:=$(find ~/depz-slam -name 'libdepz_slam.so.0')
```

| Topic or service | Type | |
|---|---|---|
| `slam/odom` | `nav_msgs/Odometry` | the place of the base in `odom`, and its speed in its own axes, once a frame; it never jumps, and drifts |
| `slam/pose` | `PoseStamped` | the place of the base in `map`; it jumps when a place is recognised and the drift is taken out |
| `slam/path` | `nav_msgs/Path` | the way so far in `map`, corrected, a pose every 2 cm; latched, once a second at most |
| `slam/points` | `PointCloud2` | the map's points in `map`, x y z float32; latched, once a second at most |
| `slam/save_map`, `slam/load_map` | `std_srvs/Trigger` | the map into the file of `slam_map_file`, or a new walk in the map of that file |
| `slam/clear_map` | `std_srvs/Trigger` | an empty map and a new walk in it from where the camera is; the file is not touched |

| Parameter | Default | |
|---|---|---|
| `slam` | `false` | |
| `slam_map_file` | `""` | the map's file (`ros2 param set` changes it). If it is there when the node starts, the walk goes on in it. Only `slam/save_map` writes it |
| `slam_map_frame`, `slam_odom_frame` | `map`, `odom` | |
| `slam_base_frame` | `""` | the robot's frame the path is of; empty: `parent_frame`, or `<prefix>_link` without one. A frame the node does not place itself is asked of `/tf` |
| `slam_publish_tf` | `true` | `false`: no `map -> odom -> base` on `/tf` |
| `slam_library` | `""` | the library's file; empty: the installed one |

**The frames** are those of REP 105, `map -> odom -> base`, x forward, y left, z up (REP 103). `map` and `odom` begin where the
base is at the first frame, with its axes: the camera has no sense of gravity, so `z` is up only as far as the base (or a camera without `parent_frame`) is level then.
In a loaded map they are the base's at the start of the walk that made the map, so the camera has to be mounted as it was.

- **On a robot whose URDF places the camera** give `slam_base_frame:=base_link`: without it the node would hang `<prefix>_link` on `odom`, a second parent.
- **On a robot with an odometry of its own** the frame `odom -> base_link` is already somebody's: `slam_publish_tf:=false`, and give `slam/odom` to the filter that joins them.
- **Several cameras**: one of them. Two would publish the same `map -> odom`.

**The covariance is not known.** The library does not estimate how sure it is, so the diagonal of both covariances of `slam/odom` is -1, the sign
`sensor_msgs/Imu` has for it. A filter such as `robot_localization` needs positive variances: put your own there first; none is measured for you here.

**The speed** in `slam/odom` is the step between two frames divided by their time, not smoothed: on rendered walks at 0.9 m/s it was off by 5 to 13 cm/s
(median), without a lean to any side. Smooth it before a controller uses it.

**Lost.** When too few points of the picture agree (dark, a plain wall, a jolt), the node publishes no pose and no transform until they do again: the last ones grow old.
`/diagnostics` has the state in `slam` (`WAITING`, `LOOKING`, `TRACKING`, `LOST`, `NO_DEPTH`, `FAILED`), and `slam_agreed_points`, `slam_map_points`, `slam_frames_skipped`, `slam_skipped_share`, `slam_frame_ms`, `slam_nearest_m`, `slam_error`.

**Too slow.** SLAM leaves out the pictures the computer has no time for, and the path gets worse. `slam_frames_skipped` is their number in this walk,
`slam_skipped_share` how many of 100 were left out in the last 5 s (empty in the first 2 s). At 20 and more the status in `/diagnostics` is `WARN`, until it is below 15, and the log says
so, at most every 30 s, and once when it is over:

```text
[WARN] slam: the computer cannot keep up: 35 of 100 frames left out in the last 5 s; lower frame_rate or depth load
[INFO] slam: the computer keeps up again
```

Ask for fewer frames ([Frame rate](#frame-rate)), take a lighter depth model or `depth_model:=none`, or close other programs.

**No depth** (`NO_DEPTH`): for some seconds the two eyes have found no common points: a lens is covered, it is too dark, the wall is bare, or things are nearer than
`slam_nearest_m` (metres, of this camera; 0 before the first frame). As when lost, no pose and no transform are published. It ends by itself, and the walk goes on from the same pose.

**A loaded map** counts once the camera recognises a place of it. Until then the state is `LOOKING`: `slam/odom` and `odom -> base` go on,
`slam/pose`, `slam/path` and `map -> odom` are not there, and `slam/save_map` refuses, so it does not write a new small map over the old one. The same after a camera that was
unplugged is back: the node keeps the map, `odom` goes on from the last place, and `map` is there again once the camera sees a place it knows.

```bash
ros2 service call /depz/slam/save_map std_srvs/srv/Trigger
ros2 param set /depz/camera slam_map_file $HOME/first_floor.map
ros2 service call /depz/slam/load_map std_srvs/srv/Trigger
ros2 service call /depz/slam/clear_map std_srvs/srv/Trigger
```

**A cleared map** begins where the base is, so `map` moves there; `odom` goes on, and `slam/path` and `slam/points` are emptied at once. The file of `slam_map_file`
stays as it was until you call `slam/save_map`, which then writes the new map over it. A node that starts again goes on in the file.

The exposure decides more than anything else: with `slam:=true` a camera gets the short automatic one of Less blur by itself, and what you give of the
exposure parameters stays yours ([Exposure](#exposure)). More frames a second: `frame_rate` ([Frame rate](#frame-rate)); whether they make the path better is not measured. A recording loops unless `loop:=false`,
and the jump at its end is a jolt to SLAM (`depz_path_and_map.launch.py cameras:=clip.mkv loop:=false`). For a pair from ROS (`input:=ros`) there is no SLAM. **Not tested:** SLAM on a robot that drives.
The tests run it on recordings. With a camera it was tried once: a Minima that stood still in poor light (`exposure_max_ms` 80) was tracked for 40 s, never more than 3 mm off its place, and its map was saved, cleared and loaded again.
On rendered walks of 10 s with a known truth the node's path was 2 cm off while every frame was taken in time, and up to 8 cm where a busy
computer skipped half of them (`slam_frames_skipped`). The stamps of a recording are the time of its playing: a pose and its picture agree to 0.1 or 0.2 s there. A camera has one clock for both (by the code; not measured).

## QoS

Every publisher is reliable and keeps the last 5 messages; a subscriber with sensor data QoS (best effort) connects to it too. A parameters file
changes the QoS of the plain publishers (`left|right/image_rect`, `left|right/camera_info`, `left_raw|right_raw/...`, `depth/camera_info`,
`points`): each declares `qos_overrides.<topic>.publisher.reliability`, `.depth` and `.history`, read when the node starts.

<!-- doc-check: skip — a ROS parameters file of the user's own node, read by rclcpp -->
```yaml
/front/camera:                 # the node's full name
  ros__parameters:
    qos_overrides:
      /front/points:
        publisher: {reliability: best_effort, depth: 1}
```

```bash
ros2 launch depz_camera depz_cameras.launch.py cameras:=front=SERIAL params_file:=qos.yaml      # every node reads it
ros2 run depz_camera camera_node --ros-args -r __ns:=/front --params-file qos.yaml
```

`left|right/image_rect_color` and `depth/image_rect` are `image_transport` publishers, and Humble's `image_transport::create_publisher` takes no options:
they stay reliable with a depth of 5 (a file entry for them is ignored). `ros2 topic info -v` shows the reliability; the depth is the parameter's value.

## Point cloud

`points` is the depth of the left rectified image as an organized `PointCloud2`: `height x width` of the depth (640 x 360),
fields `x y z rgb` float32 (16 bytes a point, rgb packed `0x00RRGGBB` from `left/image_rect_color` as ZED and `depth_image_proc` do),
NaN `x y z` for no depth, `is_dense` false, `frame_id` `<prefix>_left_optical_frame` (x right, y down, z forward), the stamp of the depth.
It comes from the SDK's own cloud, one pass: no depth, a point outside the range, a pixel the decimation skips, and the colour are
decided in the copy that makes the message. It is built only while somebody subscribes (the node's log says
`points: somebody listens ...`, within a second), also for `input:=ros`. Without a depth model there is no `points`.

| Parameter | Default | |
|---|---|---|
| `cloud_decimation` | `1` | 1, 2 or 4: every n-th pixel of every n-th row (the cloud is then 640/n x 360/n; the pixel at (n v, n u) is the point at (v, u)) |
| `cloud_max_rate_hz` | `0` | at most this many clouds a second; 0: every depth frame |
| `cloud_min_range_m`, `cloud_max_range_m` | `0` | a point nearer or farther (by z) is NaN; 0: no bound |
| `cloud_color` | `true` | `false`: `x y z` only, 12 bytes a point |
| `cloud_time` | `false` | `true`: a last field `time`, float32, when each point was exposed, seconds from the stamp ([The time of a pixel](#the-time-of-a-pixel)); 4 bytes more a point |
| `blind_range_m` | `0` | 0: off. Above 0 the topic `blind/points`, where a covered lens, a cloud older than `stall_timeout_s` and a lost camera are a wall of points this far ahead of the lens ([With Nav2 Collision Monitor](#with-nav2-collision-monitor)) |
| `blind_texture` | `4.0` | grey levels: a picture with less texture than this is blind (with `blind_range_m`) |

Where the robot's program runs decides who builds the cloud, and what crosses the wire:

| The program | The driver sends | The cloud is built by | One 640 x 360 frame, at 28.5 frames a second |
|---|---|---|---|
| on the camera's computer | `points` | the driver | 3.69 MB, 106 MB/s; `cloud_decimation:=2`: 0.92 MB, 26 MB/s; `:=4`: 0.23 MB, 6.6 MB/s |
| another computer, gigabit cable | `depth/image_rect` | `depth_image_proc` | 0.92 MB, 26 MB/s (4 times less than the cloud) |
| another computer, Wi-Fi | `depth/image_rect/compressedDepth` (16 bit PNG) | `depth_image_proc` | 75 kB, 2.1 MB/s (12 times less than `depth/image_rect`) |

```bash
ros2 launch depz_camera depz_cameras.launch.py cloud_decimation:=4 cloud_max_rate_hz:=10    # the driver's: points 160 x 90, 10 a second
ros2 launch depz_camera depz_cloud.launch.py                                                # the other computer, cable: depth/image_rect
ros2 launch depz_camera depz_cloud.launch.py depth_transport:=compressedDepth color_transport:=compressed   # Wi-Fi
```

`depz_cloud.launch.py` (`namespace` is the camera's, default `depz`) runs `depth_image_proc` on `depth/image_rect`, `left/image_rect_color`
and `left/camera_info`, and publishes **`depth/points`**, not `points`: a program that subscribed to `points` would make the
driver on the camera's computer build its cloud and send it. `depth_image_proc` makes 32 bytes a point (7.4 MB a cloud) and publishes
with sensor data QoS (best effort); its colour comes from the same pixel, so over a cable its xyz agree with `points` to 4e-6 m
(z identical) and its rgb exactly. It needs K, so a wide-angle camera (no K) is served by `points` alone.

The compression packages are separate ROS packages ([Install](#optional-compressed-topics)): `compressed` (JPEG) and `compressedDepth` (16 bit PNG) need them on both computers, the driver's and the one with the launch file.

Humble's `depth_image_proc` reads no transport parameter that a container can see, so the launch file decodes a compressed topic first
with `image_transport republish` (into `depth/image_rect_decoded`, `left/image_rect_color_decoded`). Two harmless lines of this
Humble snapshot: `republish` logs `SubscriberPlugin::subscribeImpl with five arguments has not been overridden` at start, and
it ends with a segmentation fault when stopped.

**compressedDepth drops everything beyond 10 m.** The plugin's `depth_max` is 10 m and it writes 0 (NaN) for any depth from there
on: on a scene with planes at 6 .. 40 m, 0 of 907 000 pixels beyond 10 m survived; on a room recording 0 of 272 000. The plugin reads
`depth_max`, `depth_quantization` and `png_level` from the node when the topic is made, so the driver declares them: `depth_max` 100 m,
`depth_quantization` 100, `png_level` 3 (read only). The step of the 16 bit quantisation is z / 10100 whatever `depth_max` is: the error
is 0.09 % at most below 10 m and 0.6 % at 76 m. Leave `depth_quantization` at 100: 1000 overflows 16 bits below 15 m and returns garbage.
Pass them as floats, `-p depth_max:=40.0`.

**Cost.** Parts, per frame at 640 x 360 (the whole node is 76 ms of CPU a frame with the classical matcher, and its run-to-run
spread, 6 ms, is above what the cloud adds, so the parts are measured one by one): the SDK's cloud 0.2 - 0.4 ms; the copy into the message
0.58 / 0.15 / 0.035 ms for `cloud_decimation` 1 / 2 / 4; handing it to DDS 1.5 / 0.6 / 0.25 ms; together 2.3 / 1.0 / 0.6 ms, that is 7 / 3 /
2 % of one core at 29 frames a second. Nobody subscribed: nothing is built, the pipeline's cloud stream is off. `cloud_max_rate_hz`
holds the rate: 5.00 and 9.98 clouds a second on a 28.5 Hz stream. Reliable QoS, as for the images; a subscriber with sensor data QoS connects too.

## With Nav2 Collision Monitor

The plugin does not stop a robot. Nav2's Collision Monitor does: it sits between the planner (`cmd_vel_raw`) and the
wheels (`cmd_vel`) and passes the velocity, a part of it, or zero, by how many points of `points` are inside two polygons
in front of the robot. [`config/collision_monitor.yaml`](depz_camera/config/collision_monitor.yaml), installed with the
package, is its parameter file for a DEPZ camera, written for the ROS distribution the package is built for (Humble takes a
polygon's points as a list of numbers, Jazzy as a string); every number in it has its reason in a comment (a 0.60 x 0.50 m robot,
0.5 m/s, the camera 0.25 m ahead of the centre and 0.20 m up: change them to yours).

**An aid to a driver or a program, not a certified protection of people.** Nothing here is a safety function: the camera
sees only what has texture and light, the node can stop, and a monitor drives on with no cloud (Limitations).

Install the monitor once (it is not a dependency of this package):

<!-- doc-check: skip — apt packages of ROS itself, not a package of this repository -->
```bash
sudo apt install ros-jazzy-nav2-collision-monitor ros-jazzy-nav2-lifecycle-manager     # Humble: ros-humble-...
```

Start the camera, then the monitor, each in a terminal of its own. `SERIAL` is the serial of the camera in front, from
`list_cameras`; `depz=` keeps its cloud on `/depz/points`, the topic of the file:

<!-- doc-check: skip — SERIAL stands for the serial number of a camera -->
```bash
ros2 launch depz_camera depz_cameras.launch.py cameras:=depz=SERIAL parent_frame:=base_link mount_xyz:=0.25,0,0.20 cloud_decimation:=4 stall_timeout_s:=1.0
```

```bash
ros2 launch nav2_collision_monitor collision_monitor_node.launch.py use_sim_time:=False params_file:=$(ros2 pkg prefix depz_camera)/share/depz_camera/config/collision_monitor.yaml
```

**The monitor needs `odom → base_link` in TF.** The file transforms the cloud through `odom` (`base_shift_correction`);
a robot's odometry publishes that transform, the camera node does not. On a desk, with no robot, publish it yourself:

<!-- doc-check: skip — a ROS tool, frames of the user's robot -->
```bash
ros2 run tf2_ros static_transform_publisher --frame-id odom --child-frame-id base_link
```

Without it the monitor is active, logs `"odom" passed to lookupTransform argument fixed_frame does not exist` ten times a
second, and **passes `cmd_vel_raw` unchanged: it does not see the cloud.** Check that it does, with nothing within 1 m of
the camera and then your hand 0.4 m in front of it:

<!-- doc-check: skip — ROS tools on the monitor's topics -->
```bash
ros2 topic pub -r 10 /cmd_vel_raw geometry_msgs/msg/Twist "{linear: {x: 0.3}}"
ros2 topic echo /cmd_vel --field linear.x      # 0.3 with the road clear, 0.0 with the hand there
```

### A covered lens and a silent camera

A covered lens gives a black or flat picture. The classical matcher makes no depth of it, so `points` is empty, and an
empty cloud is "nothing in the way" to the monitor; a depth network invents a depth wherever it likes. So the node says
it itself, on a topic of its own: with `blind_range_m` above 0 the node publishes `blind/points` ten times a second, an
empty cloud while the camera sees and a wall of a few hundred points `blind_range_m` ahead of the lens while the picture is
blind (`texture` below `blind_texture`, 4.0, measured on every frame), the last cloud is older than `stall_timeout_s`,
the camera is lost, or before its first frame;
`/diagnostics` says `ERROR blind: the picture has no texture …`. `points` stays what the depth says: a map built of it
keeps no wall that is not there. Give the monitor `blind/points` as a second source: the commented block in the file,
`observation_sources: ["depz_points", "depz_blind"]` (only with `blind_range_m`: a source that never comes stops the robot
on Jazzy). `blind_range_m` is not in the command above: `blind_texture` 4.0 is not measured on cameras yet, so set both
after reading yours, covered and open (below). Choose
`blind_range_m` inside the stop polygon (0.4 m < 0.8 m in the file). `texture` is the picture's mean contrast in grey
levels: about 0.1 with the lens covered, and in a plain room it can be as low as 6, so read yours, covered and open,
and set `blind_texture` between the two:

<!-- doc-check: skip — a ROS tool on the node's diagnostics -->
```bash
ros2 topic echo /diagnostics --field status     # the value `texture`
```

`blind_range_m` is 0 by default: then there is no `blind/points`, nothing is computed and every topic is byte for byte what it was.
**On Humble the robot is then let go `source_timeout` after the last cloud of a silent camera**, before a box too.

The monitor of ROS 2 Humble (nav2_collision_monitor 1.1.20) *ignores* a cloud older than `source_timeout`: a robot
stopped before a box drove on 0.5 s after the camera went silent. So the node, which is alive, sends the same wall
once its last cloud is older than `stall_timeout_s`, ten times a second, until a younger one is out. `source_timeout` in
the file is `stall_timeout_s` + 0.5 s: a stop before a box is held, and a clear road is driven blind for `stall_timeout_s`
(0.3 m at 0.3 m/s with 1.0 s). The monitor of Jazzy (1.3) stops the robot by itself when a cloud is older than `source_timeout`;
the file and the node's wall are the same there. What the node cannot do is in Limitations.

### How late the depth may be

Both times count from the cloud's stamp, the moment of the exposure, so the time the depth takes is in them. Whatever it
takes, the wall is there `stall_timeout_s` + 0.1 s after the stamp of the last cloud, 0.4 s before the monitor drops that
cloud. That holds while the node, the monitor and the computer run, and the computer's clock is not set. A computer that
stands still, or whose clock is set forward, by more than those 0.4 s at that moment, or a `source_timeout` nearer to
`stall_timeout_s` than 0.5 s, leaves a gap in which the monitor of Humble lets the robot go; after a clock was set it is at
most the 0.1 s until the next `blind/points`. Let the clock be corrected slowly while the robot drives (chrony without
`makestep` after the start).

A cloud is oldest just before the next one comes: its delay plus the time between two clouds. Keep that sum below
`stall_timeout_s`, with a margin, or the wall comes between the clouds and the robot stops and goes; with a delay above
`stall_timeout_s` it does not drive at all. Read the two on your computer, with the monitor running:

<!-- doc-check: skip — ROS tools on the node's topics -->
```bash
ros2 topic delay /depz/points     # the delay: average, max
ros2 topic hz /depz/points        # the time between two clouds: max
```

With `stall_timeout_s:=1.0` a neural model on the CPU, about 1 frame a second, is too slow: use the classical matcher or a
GPU ([Depth on the GPU](#depth-on-the-gpu)), or raise `stall_timeout_s` and `source_timeout` together, and make the stop
polygon longer by the way the robot drives in that time. `cloud_max_rate_hz` makes the time between two clouds longer too.

### Measured

On a live camera (2026-12-21: a DEPZ Varius, Humble, an RTX 3050, `lite-any-stereo` on `onnx-cuda`, the cloud 23 a
second, the camera 0.25 m ahead of the centre and 0.03 m up, `blind_range_m:=0.5`, the robot told 0.3 m/s): nothing
within 1 m gave 0.30 m/s; a box about 0.4 m away, a person or a forearm about 0.4 m away and both lenses covered by a hand
each gave 0, and 0.30 again once taken away. The covered lens with `blind_range_m:=0.5`: `/diagnostics` said ERROR
`blind: the picture has no texture (0.1 grey levels): the lens covered, or the dark` and the cloud was the wall (median
0.53 m); with `blind_range_m:=0` the network gave all 14 400 points at a median of 0.40 to 0.43 m and `/diagnostics`
said nothing: the robot stopped there by luck.

The test `collision_monitor` (ctest) runs the two commands above on a synthetic stereo pair given to a node on
`input:=ros` (random dots on planes at the disparity f * B / z), the robot told 0.3 m/s:

| In front of the lens | Command out | After the scene changed |
|---|---|---|
| a wall at 4 m | 0.30 m/s | |
| a box 0.4 m away (inside the stop polygon) | 0 | 0.05 to 0.10 s |
| a box 0.8 m away (slowdown polygon only) | 0.09 (0.3 of it) | 0.05 to 0.10 s |
| two legs 0.1 m wide, 0.25 m apart, 0.4 m away | 0 | 0.05 to 0.10 s |
| the same legs 2 m away | 0.30 | |
| the lens covered: black, black with sensor noise, a hand's blur | 0 | 0.05 to 0.10 s |
| the camera silent | 0 | 1.05 s (`stall_timeout_s` and a tick) |

What the depth stage makes of a covered lens without `blind_range_m` (the same pair of 640 x 360, 230 400 pixels):

| Picture | Classical matcher (`sgbm`) | Depth network (`lite-any-stereo`, GPU) |
|---|---|---|
| black | 0 valid points: the robot drives at full speed | 230 400 at a depth of its own: 0.09 m/s on the run |
| black, sensor noise +-3 | 9 562 (4 %), speckle at random depths: stops by luck | 230 400, stops by luck |
| a hand's blur, grey 110 +-2 | 13 653 (6 %), the same | 230 400 |

## Depth on the GPU

The SDK's neural models run on an engine pack; on the CPU the recommended model gives about 1 frame a second per
camera, so without a GPU or NPU engine the node runs the classical matcher `sgbm`. With an NVIDIA GPU, install a pack once
([Install](#optional-depth-on-the-gpu) has the command and NVIDIA's licence), then let `depth_model:=default` find it
(below), or name the engine:

```bash
ros2 launch depz_camera depz_cameras.launch.py depth_engine:=onnx-cuda
```

Measured on an RTX 3060 Laptop, two cameras at once: depth at the camera's own rate (16.6 frames a second in
a dim room) with every pixel filled, the GPU 53 % busy. Without a GPU, the classical matcher keeps the
camera's rate with holes on plain surfaces: `depth_model:=sgbm depth_variant:=360x640` (the variant named:
the matcher has several sizes).

**`depth_model:=default` asks the SDK.** With no model, variant or engine named, the node takes the first GPU or NPU engine this
computer runs (`describe_engines` lists the engines in the SDK's order; one the SDK keeps for a request by name is skipped, and
each is probed with `probe_engine`) and the model the SDK recommends for that engine (`model_default`): `lite-any-stereo` on an
NVIDIA GPU, `lite-any-stereo-m` on the NPU of an RK3588. If that engine does not open, the next one is taken, with one WARN
line. If only a CPU engine runs, or none, the node runs `sgbm 360x640` and says why in one INFO line; it never puts a neural
model on the CPU by itself:

```text
[INFO] depth: no GPU engine runs on this computer and the recommended neural model gives about 1 frame a second on the CPU: sgbm 360x640,
the classical matcher, runs instead. For the neural model install a GPU engine pack (depz engines install cuda13-bundled --accept-license nvidia) and start again.
```

Naming anything takes the user's word: `depth_model:=<name>`, `depth_variant` or `depth_engine` (e.g. `onnx-cpu`) run what they
name. An engine that is named runs or is an error; with a model named and no engine, the SDK picks the first engine that runs that
model, the CPU's too. The log says what runs: `depth: <model> <variant> on <engine>`; `ros2 run depz_camera doctor` says what the
default is, before a start.

**On a robot, name the model.** What `default` runs depends on the computer: the neural model where a GPU or NPU engine runs, `sgbm` where none
does, so the same launch gives different depth on a laptop and on the robot, or on the robot before and after an engine pack. On a robot,
write the model down: `depth_model:=sgbm depth_variant:=360x640`, or the neural model and its engine that `fetch_model` (below) printed.

### A Rockchip board

On a board with a Rockchip NPU (RK3588, RK3576, RK3566 and others) the node needs Rockchip's runtime, `librknnrt.so`, 8 MB. Many board images
have it (`/usr/lib/librknnrt.so`), and the node uses it from there. `doctor` says which case is yours: with it, the line
`depth engines the SDK runs` names `rknn-npu`. Without it, install the engine pack; `--accept-license rockchip` says that you accept
[Rockchip's licence](https://github.com/airockchip/rknn-toolkit2/blob/v2.5.0/LICENSE):

<!-- doc-check: skip — downloads Rockchip's runtime onto the user's board -->
```bash
depz engines install rknn --accept-license rockchip
```

(`depz engines list` lists the packs of the SDK only: it says `rknn   not installed` also where the system's library is used.)
Then nothing needs a name: the default is the NPU and the model made for it. Measured on an Orange Pi 5B (RK3588S, Ubuntu 22.04,
Humble) with a DEPZ Clarity at 1280x720, 30 frames a second:

| | Depth, frames a second | CPU of the node, one core = 100 % | Pixels with depth |
|---|---|---|---|
| the default: `lite-any-stereo-m v2-m-640x384` on `rknn-npu` | 10 | 113 % | 99 % |
| `depth_model:=sgbm depth_variant:=360x640` | 18 | 260 % | 72 % |
| `depth_model:=lite-any-stereo` (the SDK picks `mnn`, the CPU) | 2.5 | 410 % | 99 % |

The pictures come at the rate of the depth; `depth_model:=none` publishes them at the camera's own.

On a Jetson the first start of each neural model takes about 5 minutes, while TensorRT prepares it; later starts take seconds.

### A robot without network

A neural model's files are downloaded at the node's first start on a computer, into the cache of the user who runs it
(`~/.cache/depz`). A robot that will be offline gets them before, with the network, by `fetch_model`: the same words as the node's
`depth_model`, `depth_variant` and `depth_engine`, in that order, each optional (none: `default`, decided as the node decides it on this
computer):

```bash
ros2 run depz_camera fetch_model                                 # what depth_model:=default runs here
ros2 run depz_camera fetch_model sgbm 360x640                    # the classical matcher: no files, prints so
```

It prints the model, the variant and the files; then the node starts without network. The cache is per user: a node that runs as a
service under another user (systemd's `User=`) needs the files in that user's cache, so run `fetch_model` as that user
(`sudo -u <user> bash -c 'source /opt/ros/jazzy/setup.bash && ros2 run depz_camera fetch_model'`). Check the engine
pack ([Install](#optional-depth-on-the-gpu)) the same way, as that user: `depz engines list`.

## RViz

```bash
rviz2 -d $(ros2 pkg prefix depz_camera)/share/depz_camera/rviz/depz.rviz    # the camera in /depz
```

It shows the left image, the depth image (0.3 to 3 m) and `points` in the camera's own frame (`Points`, coloured). `Depth cloud`,
the same picture built by RViz from `depth/image_rect`, is off: it is for a computer that has no `points`. For another namespace,
change `/depz` and `depz_link` in a copy.

## Input from ROS

`input:=ros` takes the stereo pair from ROS in place of a camera and runs the SDK's depth on it, so a simulator or any
other stereo driver gets the same rectified pair, `camera_info` and depth as a DEPZ camera. The node subscribes to
(relative to its namespace, so every node can be remapped on its own):

| Topic | Type | |
|---|---|---|
| `in/left/image_raw`, `in/right/image_raw` | `Image` bgr8, rgb8 or mono8 | the two eyes, one size, matched by stamp |
| `in/left/camera_info`, `in/right/camera_info` | `CameraInfo` | K, D, R, P of each eye, with the stamp of its image (REP 104); an image is calibrated with the `camera_info` of its own stamp, so a change (K, D, R, P, size) rebuilds the calibration for the very image it came with |

It publishes exactly what a camera node does (`left|right/image_rect(_color)`, `left|right/camera_info`,
`depth/image_rect`, `depth/camera_info`), stamped and framed as the input is (the left outputs have the left image's
`frame_id`, the right ones the right image's). It publishes no raw eyes and no `/tf_static`: the sender owns the frames.

| Parameter | Default | |
|---|---|---|
| `rectified` | `false` | the images are rectified already: K = P[:3,:3], D = 0, R = I, the baseline from the right P |
| `approx_sync` | `false` | match the two images within `sync_slop` (default 0.01 s) instead of by equal stamp |
| `input_reliable` | `false` | reliable subscriptions in place of sensor data's best effort (below) |

A raw pair (`rectified:=false`) needs what `stereo_calibration` tools write: K and D (`plumb_bob` or
`rational_polynomial`, an empty D is none) of each eye, and R and P of the rectified pair (the SDK rectifies the images
itself, `R_rel = R2^T R1`, `T = R2^T (P2[0,3] / P2[0,0], 0, 0)`). Both modes need the right `P[0,3]`: `Tx = -fx * baseline`.
An image waits for the `camera_info` of its stamp, whichever of the two comes first (as `image_transport::CameraSubscriber`
pairs them), at most ten pairs deep; a pair whose `camera_info` was lost, or is stamped otherwise than its image, is dropped,
never calibrated with another's. A `camera_info` that cannot be used (a size other than its image, K zero, another distortion
model, no baseline) and two images of unequal sizes are named in the log, once in five seconds, and the pair is dropped; the node
does not stop. While nothing usable has come, the log says what is missing (`no publisher on ...`, `no camera_info yet on ...`).
The eyes keep the size of the first pair. The SDK's recalibration is off (there is no camera to correct).

```bash
# a simulator sends /sim/left/image_raw, /sim/left/camera_info, /sim/right/image_raw, /sim/right/camera_info
ros2 launch depz_camera depz_cameras.launch.py cameras:=stereo=ros:/sim depth_model:=sgbm depth_variant:=360x640
# the same node by hand, any topic names
ros2 run depz_camera camera_node --ros-args -r __ns:=/stereo -p input:=ros \
  -r in/left/image_raw:=/sim/left/image_raw -r in/left/camera_info:=/sim/left/camera_info \
  -r in/right/image_raw:=/sim/right/image_raw -r in/right/camera_info:=/sim/right/camera_info
```

Name the node's namespace differently from the sender's (`stereo`, not `sim`): both publish `left/camera_info`.
In the launch file `ros:BASE` maps the four topics from `BASE/left/...` and `BASE/right/...`; `rectified:=true` and
`approx_sync:=true` apply to the `ros:` entries.

The default subscriptions are best effort, as a camera driver publishes, so any sender connects. On one machine that
loses frames in DDS: a 640x360 bgr8 pair at 30 frames a second from a DEPZ node arrived at 0.71 to 0.81 of its rate,
whatever subscribed (a plain Python best-effort subscriber as well). `input_reliable:=true` gave 0.98 to 1.0 and
needs a reliable sender (a DEPZ node is one). If the depth is slower than the input, the oldest waiting pair is dropped
and the log says so; the node's last line gives the pairs it matched and dropped.

Not here yet: commands to the camera, and depth or a cloud as input.

## Examples

The package is built and switched on ([Install](#install)) and, unless an example says otherwise,
a camera is plugged in. `SERIAL` stands for the serial number of a camera; `ros2 run depz_camera list_cameras` lists the
cameras the SDK can use. Each example names the section that has its details.

### One camera

With one camera attached the node is `/depz/camera` and every topic starts with `/depz/` ([Topics](#topics-relative-to-the-namespace)):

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

### SLAM

The rectified pair with short exposures and no depth; a stereo SLAM program reads `left/image_rect`, `right/image_rect` and the two
`camera_info` in the camera's namespace. The arguments of `depz_cameras.launch.py` work here too ([Exposure](#exposure)):

```bash
ros2 launch depz_camera depz_slam.launch.py cameras:=front=SERIAL
ros2 launch depz_camera depz_slam.launch.py exposure_max_ms:=5         # less blur, more noise
```

A SLAM program that models the rolling shutter takes the time of each keypoint `(u, v)` of `left/image_rect` from
`left/time_offset`: `stamp + time_offset[v, u]` ([The time of a pixel](#the-time-of-a-pixel)). One that reads a cloud with the
time of each point: `depth_model:=default cloud_time:=true`.

The SDK's own SLAM needs no other program ([Path and map](#path-and-map)):

```bash
ros2 launch depz_camera depz_path_and_map.launch.py cameras:=front=SERIAL
```

### Several cameras

A name before the serial is the camera's namespace and the prefix of its frames: `front` gives `/front/left/image_rect`,
`front_link`, `front_left_optical_frame`. `all` starts a node for every camera the SDK can use, named after its family and
serial. `container:=true` puts all the nodes into one process, so the images pass between them without a copy
(a camera that goes is looked for again in either case: [Reliability](#reliability)).

```bash
ros2 launch depz_camera depz_cameras.launch.py cameras:=front=SERIAL1,rear=SERIAL2
ros2 launch depz_camera depz_cameras.launch.py cameras:=all container:=true
```

### The point cloud

A program on the camera's computer subscribes to `points`; the node builds the cloud only while somebody does.
`cloud_decimation:=4` makes it 160 x 90 points, `cloud_max_rate_hz:=10` at most ten a second ([Point cloud](#point-cloud)):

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
[the compression plugins](#optional-compressed-topics) installed on both computers. `namespace:=front` is for a camera named `front`:

```bash
ros2 launch depz_camera depz_cloud.launch.py depth_transport:=compressedDepth color_transport:=compressed
ros2 launch depz_camera depz_cloud.launch.py namespace:=front
```

### A simulator instead of a camera

A simulator that sends `/sim/left/image_raw`, `/sim/left/camera_info`, `/sim/right/image_raw` and `/sim/right/camera_info` gets the
rectified pair, `camera_info` and depth of a DEPZ camera from the SDK's own depth. The node's namespace differs from the sender's
(`stereo`, not `sim`): both publish `left/camera_info` ([Input from ROS](#input-from-ros)):

```bash
ros2 launch depz_camera depz_cameras.launch.py cameras:=stereo=ros:/sim depth_model:=sgbm depth_variant:=360x640
```

### Mount the camera on a robot

The node can place the camera in the robot's TF tree. `base_link` is a frame of the robot's own description; the camera's link hangs on it
10 cm forward and 20 cm up, and `/tf_static` has the rest of the chain ([On a robot](#on-a-robot)):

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

The package's layout shows the left image, the depth image and `points` for a camera in `/depz` ([RViz](#rviz)). For a camera named `front`,
make a copy for its namespace and frame:

<!-- doc-check: skip — RViz 2, a ROS tool of another package, on the user's own namespace -->
```bash
rviz2 -d $(ros2 pkg prefix depz_camera)/share/depz_camera/rviz/depz.rviz
sed -e 's#/depz/#/front/#' -e 's/depz_link/front_link/' $(ros2 pkg prefix depz_camera)/share/depz_camera/rviz/depz.rviz > ~/front.rviz
rviz2 -d ~/front.rviz
```

## Troubleshooting

The node says what is wrong in its log: the terminal where `ros2 launch` runs. Each case below starts with the line to look
for, as the node prints it (the level, then the message; serials, device names and sizes are examples). On the screen the
line has the process, the time and the node's name in front (`depz.camera` for the only camera, `front.camera` under
`-r __ns:=/front`):

<!-- doc-check: skip — the node's output, a whole line -->
```text
[camera_node-1] [WARN] [1797466029.287460758] [depz.camera]: no camera yet: no camera with serial SERIAL; attached: none; looking for the camera every 1.0 s
```

Before you paste a log, a `doctor` output or a bag's topic list into a public issue, replace the serials in it (`SERIAL`):
a serial is what the website's calibration of a camera is looked up by.

Run `ros2 run depz_camera doctor` first: it checks the computer and the package ([Doctor](#4-doctor)) and names what is missing. Which case is yours:

| What you see | Go to |
|---|---|
| `no camera yet: no camera with serial …` or `no usable camera` | [The node does not find the camera](#the-node-does-not-find-the-camera) |
| `2 DEPZ cameras are attached (…): name one with the serial parameter` | [Several cameras, and no serial named](#several-cameras-and-no-serial-named) |
| `no permission to open the camera` or `no permission to use the USB device` | [No permission to open the camera](#no-permission-to-open-the-camera) |
| `no camera yet: … Device or resource busy` | [The camera is open in another program](#the-camera-is-open-in-another-program) |
| `has firmware … it is used from firmware …` | [Update the camera's firmware](#update-the-cameras-firmware) |
| `has no calibration`, `names no model this SDK knows` | [The SDK refuses the camera](#the-sdk-refuses-the-camera) |
| Depth about 1 frame a second, or full of holes | [Depth is slow, or full of holes](#depth-is-slow-or-full-of-holes) |
| `engine pack not installed`, `depth_variant is needed` | [A depth model does not start](#a-depth-model-does-not-start) |
| About 16 frames a second from the camera | [Few frames a second in a dim room](#few-frames-a-second-in-a-dim-room) |
| `camera lost` | [The camera is lost](#the-camera-is-lost) |
| `input: waiting`, `the pair is dropped` | [No pair from ROS](#no-pair-from-ros) |
| Fewer pairs arrive than the simulator sends | [Pairs from ROS are lost](#pairs-from-ros-are-lost) |
| RViz is empty, or a display is black | [RViz shows nothing](#rviz-shows-nothing) |
| The cloud fills the network | [The cloud costs too much to send](#the-cloud-costs-too-much-to-send) |
| Depth beyond 10 m is gone on `compressedDepth` | [Far depth is missing on compressedDepth](#far-depth-is-missing-on-compresseddepth) |
| `republish` prints an ERROR or dies with exit code -11 | [`republish` prints an error](#republish-prints-an-error) |
| A `qos_overrides` entry changes nothing | [A QoS file entry is ignored](#a-qos-file-entry-is-ignored) |

### The node does not find the camera

<!-- doc-check: skip — the node's output, whole lines -->
```text
[WARN] no camera yet: no camera with serial SERIAL; attached: DEPZ Minima [OTHERSERIAL]; looking for the camera every 1.0 s
[WARN] no camera yet: no usable camera; attached: none; looking for the camera every 1.0 s
```

The node does not end: it looks for the camera every `reconnect_period_s` and takes it as soon as it appears, a camera
plugged in later too. It looks for ever unless `reconnect_timeout_s` is above 0; then it ends with
`[FATAL] the camera did not come back in 60 s: …` and, run alone, exit code 1 ([Reliability](#reliability)).

- `attached:` is what the SDK sees: the camera's name and, in brackets, its serial. `none`: nothing. Is the camera plugged in
  and seen by Linux? `lsusb -d 1bcf:` must list a device (1bcf is DEPZ's USB vendor id, the one of the udev rule in
  [Camera access](#camera-access)); no line: try another cable or port.
- A camera that is listed and refused is not "not found": the node says why and ends, [the SDK refuses the camera](#the-sdk-refuses-the-camera).
- The `serial` is matched whole, upper or lower case. Copy it from the `attached:` list or from `list_cameras`, which
  prints "namespace serial", one line for each camera the SDK can use. A longer string that goes on with dashes and digits after
  the serial (the USB serial string, as `lsusb -v` shows it) is not the serial and matches nothing.
- `list_cameras` also says on stderr which camera it left out and why (`list_cameras: skipped …`); `cameras:=all` starts no node for it.

<!-- doc-check: skip — system tools and a program of this package, to look at what the SDK sees -->
```bash
lsusb -d 1bcf:
ros2 run depz_camera list_cameras
```

### Several cameras, and no serial named

<!-- doc-check: skip — the node's output, a whole line -->
```text
[FATAL] 2 DEPZ cameras are attached (DEPZ Minima [SERIAL1]; DEPZ Varius [SERIAL2]): name one with the serial parameter
```

The node does not guess which camera you mean: with no `serial` it takes the only camera attached, and with several it
ends with exit code 1 (the other nodes of a launch go on). The launch with no `cameras:=` is that case. Name the cameras:

```bash
ros2 launch depz_camera depz_cameras.launch.py cameras:=SERIAL1                    # one of them, in /depz_serial1
ros2 launch depz_camera depz_cameras.launch.py cameras:=front=SERIAL1,rear=SERIAL2  # both, with names of your own
ros2 launch depz_camera depz_cameras.launch.py cameras:=all                        # a node for every camera the SDK can use
```

### No permission to open the camera

<!-- doc-check: skip — the node's output; the second line is the SDK's, for a camera it reaches through USB -->
```text
[FATAL] camera SERIAL: no permission to open the camera '/dev/video2' ([Errno 13] Permission denied)
[FATAL] camera SERIAL: no permission to use the USB device … ([Errno 13] …)
```

Linux did not let your user open the camera, and the node ends at once with exit code 1: waiting would not mend it. Do
[Camera access](#camera-access): the udev rule for a user logged in at the computer, the `video` group for one who is
not (a robot you reach over `ssh`), then plug the camera in again or log in again. Check with `ls -l /dev/video2`: the
group is `video`, and `groups` lists it (or `getfacl /dev/video2` lists your user: that is what the rule gives to the user at
the computer). `v4l2-ctl --list-devices` (`sudo apt install v4l-utils`) says which `/dev/videoN` is the camera.

A camera that has streamed and is plugged in again is not a failure: the device node appears a moment before udev sets
its rights, so the node tries again (a camera that never streamed is the final error above).

### The camera is open in another program

<!-- doc-check: skip — the node's output, whole lines; the second is the SDK's, from a program that writes the camera -->
```text
[WARN] no camera yet: camera SERIAL: the camera '/dev/video2' did not open after 1 attempt(s) ([Errno 16] Device or resource busy); looking for the camera every 1.0 s
[WARN] no camera yet: camera SERIAL is being written by another program (firmware, name or calibration); look again when it is done; looking for the camera every 1.0 s
```

A camera has one owner at a time. The DEPZ camera viewer, another program on the SDK, or a second node of your own on the same
camera keeps it, and this node cannot stream. It does not end: it tries again, at twice the interval each time up to 10 s,
and takes the camera when the other program lets go. Find the owner and close it:

<!-- doc-check: skip — system tools, nothing of this repository to check -->
```bash
sudo apt install v4l-utils     # v4l2-ctl
v4l2-ctl --list-devices        # which /dev/videoN is the camera
sudo lsof /dev/video2          # the programs that have it open
```

A program that writes the camera (a firmware update, a new name, a calibration) holds it for as long as it writes: the
second line says so, and the node goes on by itself when the write is done.

### The SDK refuses the camera

<!-- doc-check: skip — the SDK's own refusals, as the node prints them -->
```text
[FATAL] camera SERIAL has firmware 1; it is used from firmware 8 on: update it in the DEPZ viewer, or with 'python -m depz_camera_tools.update_firmware SERIAL' (pip install -U depz-camera-tools)
[FATAL] camera SERIAL has no calibration (number 0)
[FATAL] no calibration of camera SERIAL verifies against its crc [flash: …; web: …]
[FATAL] the serial of camera SERIAL names no model this SDK knows
```

The camera is there and the SDK will not use it; waiting would not change that, so the node says why and ends with exit
code 1 (`exit_on_failure`). In a container (`container:=true`) it does not end the process: its status in `/diagnostics` is
`ERROR`, `state` `FAILED`, `last_error` the same words, and the other cameras go on.

- `has firmware 1; it is used from firmware 8 on`: the camera needs a firmware update, once; the node never writes firmware.
  See [Update the camera's firmware](#update-the-cameras-firmware).
- `has no calibration`, or `no calibration … verifies against its crc`: the SDK reads the calibration from the camera
  and, when that copy cannot be used, asks depz.ai for it. The bracket lists each source it tried (the camera's flash, depz.ai) and what it said; a
  `web:` entry that says the server could not be reached is a computer with no way to depz.ai. If the bracket does not explain
  it, report the line to DEPZ.
- `names no model this SDK knows`: a camera model newer than the SDK release the package is built against. Take the latest
  release ([Install](#install)).

### Update the camera's firmware

From version 0.8.1 on a DEPZ Varius needs firmware 8 and a DEPZ Varius V firmware 7; a DEPZ Minima needs firmware 3; from 0.8.2 on a DEPZ Clarity needs firmware 2. An older one is not used until it is updated.
The update takes about half a minute and keeps the camera's serial, calibration and correction; picture settings saved in
the camera (exposure, white balance ...) return to their defaults. **Do not unplug the camera and do not switch the
computer off while it runs.**

On the robot, also without a screen (Python 3.10 or newer; x86_64 or ARM64):

1. Stop the node, and every other program that uses the camera. If the node runs in Docker, do the next steps on the
   computer itself, not in the Docker container: the camera leaves the USB bus and comes back during the update, and the container
   does not see it come back. The user needs the same camera access as the node (the group `video`).
2. Install the tools in a Python environment of their own, apart from ROS:

   <!-- doc-check: skip — writes a camera's firmware; needs the network -->
   ```bash
   sudo apt install python3-venv
   python3 -m venv ~/depz-tools
   ~/depz-tools/bin/pip install -U depz-camera-tools
   ```

3. Update the camera. It shows what the camera runs and asks before it writes:

   <!-- doc-check: skip — writes a camera's firmware -->
   ```bash
   ~/depz-tools/bin/python -m depz_camera_tools.update_firmware
   ```

   With several cameras add the serial of the one to update. In a script add `--yes`: without a terminal and without `--yes` it
   writes nothing. Exit status: 0 the firmware is current, 1 the update failed (the text says what to do), 2 wrong command
   line, 3 not confirmed, 4 not possible (no such camera, in use, ...); with 3 and 4 nothing was written.
4. Start the node again.

If the update was interrupted, leave the camera plugged in and run the same command with `--restore` on the same computer: it
puts the previous firmware back from the backup made before the update.

Or use another computer: plug the camera into one with the DEPZ viewer (Linux, Windows or macOS), take **Update** there, and
plug the camera back into the robot.

### Depth is slow, or full of holes

The classical matcher `sgbm` and a neural model fail in opposite ways.

- **About 1 frame a second.** A neural model runs on the CPU. `depth_model:=default` never does that by itself (without a GPU
  engine it takes `sgbm`, [Depth on the GPU](#depth-on-the-gpu)); a model or an engine named by hand does
  (`depth_model:=lite-any-stereo`, `depth_engine:=onnx-cpu`). The INFO line at the start says what runs:
  `depth: <model> <variant> on <engine>`. Measured with the neural model on the CPU: 1.0 to 1.2 frames a second for each of
  two cameras. Either install the GPU engine pack and name its engine, or take `sgbm`:

  <!-- doc-check: skip — downloads NVIDIA's runtimes (1.5 GB) onto the user's machine -->
  ```bash
  depz engines list
  depz engines install cuda13-bundled --accept-license nvidia
  ```

  ```bash
  ros2 launch depz_camera depz_cameras.launch.py depth_engine:=onnx-cuda
  ros2 launch depz_camera depz_cameras.launch.py depth_model:=sgbm depth_variant:=360x640
  ```

- **Holes on plain surfaces.** `sgbm` has no depth where the picture has no texture: on a live camera it filled
  67 % of the pixels of the frame, the neural model on the GPU all of them. If the INFO line says
  `depth: no GPU engine runs on this computer … sgbm 360x640, the classical matcher, runs instead`, the node chose `sgbm`
  for lack of a GPU engine: install the pack as above and start again. The line quotes the whole install command,
  `--accept-license nvidia` included: run it only if you accept NVIDIA's licences ([Install](#optional-depth-on-the-gpu)).
- The pack is there but the line still says no GPU engine runs: `depz engines list` must show `cuda13-bundled` as installed, and
  the GPU and its driver must be the ones of [Install](#optional-depth-on-the-gpu) (GTX 16-series or RTX 20-series and newer,
  driver 580 or newer).

### A depth model does not start

<!-- doc-check: skip — the node's output, whole lines (stderr: they come before the node runs) -->
```text
camera_node: engine pack not installed: depz engines install tensorrt12
camera_node: depth_variant is needed for the model sgbm (one of: 256x512, 360x640, 480x720)
camera_node: 'nosuch' is not an engine of this SDK; describe_engines() lists: tensorrt-fp16, tensorrt-fp32, onnx-cuda, …
```

The node ends with exit code 1 before it opens a camera, and the message says what to change.

- `engine pack not installed`: the engine you named needs a pack that is not on this computer. `depth_engine:=tensorrt-fp16`
  wants `tensorrt12` (a 4.3 GB download, NVIDIA's licence: `depz engines install tensorrt12 --accept-license nvidia`; the line
  leaves the licence out). `depth_engine:=onnx-cuda` runs on the `cuda13-bundled` pack of [Install](#optional-depth-on-the-gpu)
  and needs nothing else. `depz engines list` shows what is installed.
- `depth_variant is needed`: `sgbm` has three sizes, so the node asks which. `360x640` is the camera's own 640 x 360:
  `depth_model:=sgbm depth_variant:=360x640`. `depth_model:=default` needs no variant.
- `is not an engine of this SDK`: the engine's name is misspelt; the message lists the names the SDK has.

### Few frames a second in a dim room

`camera_hz` of `/diagnostics` is about 16.6 and the camera is well. In a dim room the camera's auto-exposure stretches the
frame to about 60 ms, and the frame rate follows the exposure: two cameras measured in a dim room sent 16.6 frames a second each,
with no frame lost (`camera_drops` and `usb_frames_lost` count the losses). In more light the exposure is shorter and the rate
higher. This is the camera's own automatic; where the SDK's runs, the rate stays unless `exposure_max_ms` allows more than a frame.
The node says at the start which of the two it is when an exposure limit is set ([Exposure](#exposure)).

<!-- doc-check: skip — a ROS tool of another package, on the user's own topic names -->
```bash
ros2 topic echo /diagnostics --field status      # camera_hz, published_hz, depth_hz, camera_drops, usb_frames_lost
```

### The camera is lost

<!-- doc-check: skip — the node's output, whole lines -->
```text
[WARN] camera lost: the camera's stream stopped (...); looking for the camera every 1.0 s
[WARN] camera lost: no frame for 3.4 s; looking for the camera every 1.0 s
[INFO] camera back after 3.0 s (attempt 2)
```

A cable pulled, a hub that resets, a stream that falls silent: the node does not end. It drops the pipeline, looks for the camera by
its serial and goes on when it is back, with the same topics and the depth model it had; `/diagnostics` is `ERROR` while the
camera is away and `reconnects` counts the returns. Nothing to do but fix the cable or the hub. Without a way back the node
stays on `LOST`: set `reconnect_timeout_s` to have it fail and exit instead ([Reliability](#reliability)).

### No pair from ROS

<!-- doc-check: skip — the node's output, whole lines; `…` stands for a topic name -->
```text
[WARN] input: waiting, no publisher on /stereo/in/left/image_raw; no camera_info yet on /stereo/in/left/camera_info; …
[WARN] input: waiting, no two images have the same stamp (approx_sync:=true takes a slop)
[ERROR] input: the left camera_info on … is not calibrated (K has no focal length); the pair is dropped
[ERROR] input: the left camera_info has the distortion model 'equidistant' with 4 coefficients: only plumb_bob and rational_polynomial (up to 8) are supported; the pair is dropped
```

With `input:=ros` the node publishes nothing until the first usable pair has come, and says what it still lacks, once in five
seconds.

- `no publisher on …`: the input topics are relative to the node's namespace. `in/left/image_raw` under `/stereo` is
  `/stereo/in/left/image_raw`. Map the four topics of the sender, either with `cameras:=stereo=ros:/sim` or with `-r` on a node run
  by hand (the commands are in [Input from ROS](#input-from-ros)), and look at `ros2 topic list` for what the sender publishes.
- `no camera_info yet`: the sender has not published it, or publishes it with another name.
- `no two images have the same stamp`: the two eyes carry different stamps. With `approx_sync:=true` the node matches them within
  `sync_slop` (0.01 s).
- A line that ends `the pair is dropped` names what is wrong with a `camera_info` or an image (a size that is not the image's, K
  zero, a distortion model other than `plumb_bob` and `rational_polynomial`, no baseline in the right `P[0,3]`, an encoding
  other than bgr8, rgb8 or mono8). The node does not stop: mend the sender.

### Pairs from ROS are lost

`ros2 topic hz` of the node's output, or the node's last line
(`input: N pairs matched, M dropped for a pipeline that was slower, K for want of a camera_info with their stamp`), says
fewer pairs than the simulator sends. Three causes:

- The subscriptions are best effort, as a camera driver publishes, and DDS loses frames on one machine: a 640 x 360 pair at 30
  frames a second arrived at 0.71 to 0.81, a 1280 x 720 pair at 10 a second 163 to 177 of 200. `input_reliable:=true`
  made it 0.98 to 1.0 and 200 of 200. It needs a reliable sender; a DEPZ node is one.
- The line `input: the pipeline is slower than the input: a waiting pair is dropped (N so far)`: the depth cannot keep up, the
  oldest waiting pair goes. Take a quicker depth ([Depth is slow](#depth-is-slow-or-full-of-holes)) or send fewer pairs.
- The line `input: no camera_info on … has the stamp … of its image (the latest has …): the pair is dropped`: the sender stamps
  its `camera_info` otherwise than its image (REP 104 asks for the same stamp), or a best-effort `camera_info` was lost. Stamp
  the `camera_info` as the image, or take `input_reliable:=true`.

`input_reliable` is a parameter of the node, not an argument of the launch file; by hand, with the topics of [Input from ROS](#input-from-ros):

```bash
ros2 run depz_camera camera_node --ros-args -r __ns:=/stereo -p input:=ros -p input_reliable:=true \
  -r in/left/image_raw:=/sim/left/image_raw -r in/left/camera_info:=/sim/left/camera_info \
  -r in/right/image_raw:=/sim/right/image_raw -r in/right/camera_info:=/sim/right/camera_info
```

### RViz shows nothing

The package's layout is made for a camera in `/depz`; start from it, and read the list below if a display is red or empty:

```bash
rviz2 -d $(ros2 pkg prefix depz_camera)/share/depz_camera/rviz/depz.rviz
```

- **Fixed Frame** (top of the *Displays* panel) must be a frame of the camera: `<prefix>_link`, `depz_link` for the
  only camera. The node publishes no `map` or `odom`; with another Fixed Frame RViz has no transform and the displays turn
  red. With `publish_tf:=false` the URDF has to publish the three frames ([On a robot](#on-a-robot)).
- **Another namespace.** The layout names `/depz/…` topics and `depz_link`. For a camera named `front` make a copy for it
  ([RViz for any namespace](#rviz-for-any-namespace)).
- **`Points` is empty.** The node builds the cloud only while somebody subscribes; its log says
  `points: somebody listens, the cloud is built` within a second of RViz's display. No line, and `ros2 topic list` has no
  `points`: the node runs with `depth_model:=none`, which has no cloud.
- **The depth image is black.** `depth/image_rect` is 32FC1 in metres, with NaN where there is no depth and outliers up to
  6 m, and with *Normalize Range* on it looked black. The layout sets *Normalize Range* off and 0.3 to 3 m; do the same in a
  display of your own.
- **A layout written by hand:** it needs a `Tools:` section, or the mouse does nothing. For a `DepthCloud` display the keys are
  `Depth Map Topic` and `Color Image Topic`; a nested `Topic:` there is ignored without a word.

### The cloud costs too much to send

`points` is 3.69 MB a frame, 106 MB/s at 28.5 frames a second, built on the camera's computer for a program that subscribes.
Over a network, do not subscribe to it from the other computer: send the depth and build the cloud there ([Point cloud](#point-cloud)).
On the camera's own computer, `cloud_decimation` and `cloud_max_rate_hz` make it smaller.

```bash
ros2 launch depz_camera depz_cloud.launch.py                                                # the other computer: depth_image_proc, on depth/image_rect
ros2 launch depz_camera depz_cloud.launch.py depth_transport:=compressedDepth color_transport:=compressed   # Wi-Fi
ros2 launch depz_camera depz_cameras.launch.py cloud_decimation:=4 cloud_max_rate_hz:=10    # the camera's computer: 160 x 90, 10 a second
```

The cloud of `depz_cloud.launch.py` is **`depth/points`**, not `points`: a subscriber to `points` makes the driver build and send its own.

### Far depth is missing on compressedDepth

The `compressedDepth` plugin of ROS has a `depth_max` of 10 m and writes 0 (NaN) for every depth from there on: 0 of 907 000
pixels beyond 10 m survived on a scene with planes at 6 to 40 m. The node declares `depth_max` as 100 m, `depth_quantization` as 100
and `png_level` as 3, so its own `depth/image_rect/compressedDepth` keeps the far depth; the far depth is missing when the publisher
is not this node, or when you lowered `depth_max`. Pass `depth_max` and `depth_quantization` as floats and leave
`depth_quantization` at 100 (1000 overflows 16 bits below 15 m and returns garbage). More in [Point cloud](#point-cloud).

```bash
ros2 run depz_camera camera_node --ros-args -r __ns:=/front -p serial:=SERIAL -p depth_max:=40.0
```

### `republish` prints an error

<!-- doc-check: skip — the output of another package's node (image_transport republish), as the launch shows it -->
```text
[republish-1] [ERROR] [1797470923.951276312] [front.depth_decoder]: SubscriberPlugin::subscribeImpl with five arguments has not been overridden
[ERROR] [republish-1]: process has died [pid 1535502, exit code -11, cmd '/opt/ros/humble/lib/image_transport/republish compressedDepth raw …'].
```

`depz_cloud.launch.py` with `depth_transport:=compressedDepth` or `color_transport:=compressed` decodes the topic with ROS's
`republish` first, and this Humble snapshot of `republish` prints the first line when it starts and ends with a segmentation
fault (exit code -11) when the launch stops. The cloud is right; the lines are harmless.

### A QoS file entry is ignored

`qos_overrides` of a parameters file (`params_file:=qos.yaml`) changes the plain publishers: `left|right/image_rect`,
`left|right/camera_info`, `left_raw|right_raw/…`, `depth/camera_info` and `points`. `left|right/image_rect_color` and `depth/image_rect` are
`image_transport` publishers, whose Humble `create_publisher` takes no options: they stay reliable with a depth of 5, and an entry
for them does nothing ([QoS](#qos)). The overrides are read when the node starts.

## Limitations

- **Ubuntu 24.04 with ROS 2 Jazzy, and Ubuntu 22.04 with ROS 2 Humble, on x86_64** are what the package is built and checked on: the
  `.deb` of each, installed on a clean Ubuntu and run on the SDK's tiny recording, and built from source with `colcon` against the SDK's release
  archive. A Varius and a Minima were tried live (Humble), and a camera with Jazzy. The ARM64 `.deb` of each is built and
  checked the same way in ARM64 containers (emulated on an x86_64 PC); Humble's was also run on an Orange Pi 5B with a Clarity, a few
  minutes in each depth mode, Jazzy's on no board with a camera; built from source
  ([From source](#from-source)), the package was tested on a Jetson AGX Orin (Ubuntu 22.04, Humble, the tiny recording), not with a camera. Other ROS 2 distributions and other platforms are not tested.
- **Not tested yet:** a run of 8 hours or more; the recalibration on a robot that moves; a Varius V live;
  the GPU memory of two or more cameras on one GPU with the neural model (two cameras ran at once on an RTX 3060 Laptop, not measured for
  memory).
- **No mount frame.** `<prefix>_link` is the left eye, not the housing's mounting hole: the hole's position in the housing is not measured,
  so there is no `<prefix>_mount_link`; measure from the left lens.
- **Stereo cameras only:** Varius, Varius V, Minima and Clarity. The mono cameras Odin and Odin Mini are not
  supported: the node needs two eyes for its depth.
- **No IMU and no confidence map.** The SDK has neither, so the node publishes no `imu` topic and no confidence map; a pixel
  with no depth is NaN in `depth/image_rect`.
- **Only the exposure settings of the camera are parameters** ([Exposure](#exposure)). Sharpness, contrast and the rest of its
  controls are not set from ROS.
- **Every other parameter is read when the node starts.** `ros2 param set` of one on a running node is refused
  (`parameter 'depth_model' cannot be set because it is read-only`): start the node again with the new value. The launch arguments (the depth model, the mount, the cloud, the
  QoS file) go to every camera of one launch; a camera with settings of its own is a launch of its own.
- **No RViz panel of its own.** The camera's state is the [/diagnostics](#diagnostics) status (`rqt_robot_monitor` shows it),
  the images, depth and cloud are RViz's own displays in the package's layout ([RViz](#rviz)), and `doctor` says what is missing.
- **One owner for a camera.** While the node runs, the DEPZ camera viewer, another SDK program or a second node cannot
  stream the same camera, and the other way round ([The camera is open in another program](#the-camera-is-open-in-another-program)).
- **Neural depth needs a GPU engine pack or a Rockchip NPU.** On the CPU it gives about 1 frame a second (2.5 on an RK3588), so without one
  `depth_model:=default` runs the classical matcher `sgbm`, with holes on plain surfaces ([Depth on the GPU](#depth-on-the-gpu)).
- **A Collision Monitor stops only what `points` tells it** ([With Nav2 Collision Monitor](#with-nav2-collision-monitor)): not a robot whose camera node is not running (the monitor of Humble drives on without a cloud,
  at the start too: before the first cloud; `respawn:=true`, and a velocity watchdog in the robot's base), not a picture that has texture and is wrong, not a cloud that `depth_image_proc` builds elsewhere from
  `depth/image_rect` (the wall is in the driver's `blind/points` only). `blind_texture` 4.0 is from synthetic noise, not measured on a camera; the test's scenes are synthetic pairs, not Kinetica or a real box.
- **The blind wall is not the world.** `blind/points` is a wall that is not there while the camera is blind or lost: give
  a map (octomap, nvblox, a costmap's obstacle layer) `points`, never `blind/points`.
- **A wide-angle lens has no `camera_info`.** A camera with a wide-angle (fisheye) calibration, lens model kb4, eucm or
  splined, gives its rectified images on a view window that has no pinhole, and its raw eyes have no OpenCV model: the
  node publishes no `left/camera_info`, `right/camera_info`, `depth/camera_info` nor `*_raw/camera_info` for it (it says
  so once in the log) and never a `camera_info` of NaN. The images, `depth/image_rect` and `points` are there.
- **The cloud is organized** (`height x width`, NaN where there is no point), with no dense variant. `depz_cloud.launch.py` builds the
  cloud from K, which a wide-angle camera does not have: such a camera has the node's `points` alone.
- **Input from ROS** takes a stereo pair and its `camera_info`, with `plumb_bob` or `rational_polynomial` distortion (up to 8
  coefficients): a fisheye `equidistant` model is refused. Depth or a cloud as input is not here yet, nor is a recalibration (there
  is no camera to correct).

## More

- The launch files: [`launch/depz_cameras.launch.py`](depz_camera/launch/depz_cameras.launch.py) (every launch argument is described in its docstring),
  [`launch/depz_slam.launch.py`](depz_camera/launch/depz_slam.launch.py),
  [`launch/depz_path_and_map.launch.py`](depz_camera/launch/depz_path_and_map.launch.py),
  [`launch/depz_cloud.launch.py`](depz_camera/launch/depz_cloud.launch.py).
- The RViz layout: [`rviz/depz.rviz`](depz_camera/rviz/depz.rviz).
- The node's sources: [`src/`](depz_camera/src).
- The C++ SDK under the node, and its engines: the C++ SDK's documentation.
