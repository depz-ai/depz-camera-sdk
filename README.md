# DEPZ Camera SDK

SDK and browser viewer for [DEPZ](https://depz.ai/developers/depth-cameras/sdk?utm_source=github&utm_medium=readme&utm_campaign=camera-sdk&utm_content=intro) stereo and mono depth cameras
(Minima, Clarity, Varius, Varius V; the mono Odin and Odin Mini since 0.4.0):
capture, recording and replay, calibration and rectification (and a view window on
wide-angle lenses), and depth inference on the hardware you have: OpenVINO (Intel CPU,
iGPU, NPU), ONNX Runtime (CPU, NVIDIA CUDA, AMD MIGraphX, DirectML, CoreML, the Qualcomm
Adreno GPU through QNN), TensorRT (NVIDIA desktop GPUs and Jetson), RKNN2 (Rockchip NPU),
MNN (ARM CPUs) and LiteRT (ARM GPUs).

Python, C, C++, C# and Unity, Rust, Java, TypeScript / Node.js; the viewer for Windows,
Linux, macOS and Android.

- [Install](#install) · [Boards](#boards) · [Android app](#android-app) ·
  [What is in this repository](#what-is-in-this-repository) · [License](#license)

- **Docs:** [depz.ai/developers/depth-cameras/docs](https://depz.ai/developers/depth-cameras/docs?utm_source=github&utm_medium=readme&utm_campaign=camera-sdk&utm_content=docs)
  · for LLMs/agents: [depz.ai/llms-full.txt](https://depz.ai/llms-full.txt?utm_source=github&utm_medium=readme&utm_campaign=camera-sdk&utm_content=llms)
- **Releases:** [wheels + one-command installers](https://github.com/depz-ai/depz-camera-sdk/releases/latest)
- **Issues:** bug reports and questions are welcome right here.

## Install

Viewer, no Python knowledge needed (installs into a private environment):

```powershell
# Windows 10+ x64 and Windows 11 ARM64 (normal PowerShell window, not "Run as Administrator")
irm https://github.com/depz-ai/depz-camera-sdk/releases/latest/download/Install-CameraViewer-Windows.ps1 | iex
```

```sh
# Linux x86_64
curl -fsSL https://github.com/depz-ai/depz-camera-sdk/releases/latest/download/Install-CameraViewer-Ubuntu-x86_64.sh -o depz.sh && sh depz.sh
# Linux ARM64 (aarch64: desktops, Raspberry Pi 4 / 5, Rockchip boards, Arduino VENTUNO Q,
# NVIDIA Jetson; the board is detected)
curl -fsSL https://github.com/depz-ai/depz-camera-sdk/releases/latest/download/Install-CameraViewer-Ubuntu-aarch64.sh -o depz.sh && sh depz.sh
# macOS 15 Sequoia or newer, Apple Silicon (a preview; Intel Macs are not supported)
curl -fsSL https://github.com/depz-ai/depz-camera-sdk/releases/latest/download/Install-CameraViewer-macOS.sh -o depz.sh && sh depz.sh
```

Developers, from PyPI (pick the extra of your hardware):

```bash
pip install "depz-camera-sdk[openvino]"       # the SDK (Windows / Linux x86_64)
pip install "depz-camera-viewer[openvino]"    # the SDK and the browser viewer
pip install "depz-camera-sdk[openvino,cuda12-bundled]"   # + an NVIDIA GPU (CUDA 12, self-contained)
pip install "depz-camera-sdk[cpu]"            # ARM64 (Linux, Windows) and macOS; Linux ARM64 includes MNN
pip install "depz-camera-sdk[cpu,rknn]"       # Rockchip boards: + the NPU
pip install "depz-camera-sdk[cpu,qnn]"        # Windows on Snapdragon: + the Adreno GPU
```

All extras (DirectML, MIGraphX, CUDA 13, TensorRT, ...): the
[install selector](https://depz.ai/developers/depth-cameras/sdk?utm_source=github&utm_medium=readme&utm_campaign=camera-sdk&utm_content=selector) and the
[guide](https://depz.ai/developers/depth-cameras/docs/guide?utm_source=github&utm_medium=readme&utm_campaign=camera-sdk&utm_content=guide#installation).

**Windows 11 ARM64** (since 0.4.0) with `pip`: a native ARM64 Python 3.11 or newer; PyPI has
no `opencv-python-headless` 4.x for win_arm64, so install the
`opencv_python_headless-…-win_arm64.whl` from the
[release](https://github.com/depz-ai/depz-camera-sdk/releases/latest) first. On a Snapdragon,
`[cpu,qnn]` (the installer: `--hardware qnn`) runs Lite Any Stereo S and M on the Adreno GPU,
about 25 times faster than its CPU; the Snapdragon NPU is not used.

**C, C++:** `depz-sdk-native-<version>-<platform>` on the release, for `linux-x86_64`,
`linux-aarch64`, `windows-amd64`, `windows-arm64` and `macos-arm64`.
**C#:** `dotnet add package Depz.Camera.Sdk`. **Unity:** see `unity/` below.
**Rust:** `cargo add depz-camera-sdk`. **TypeScript / Node.js:** `npm install @depz/camera-sdk`.
**Web pages:** `npm install @depz/camera-sdk-web` (a live camera: Chrome and Edge on a computer).
**iPhone, iPad (iOS 17 or newer):** the Swift package `DepzCameraSdk-ios-<version>.zip` on the
[release](https://github.com/depz-ai/depz-camera-sdk/releases/latest); its folder is added to an Xcode project.
**DEPZ Camera SLAM**, the program (a walk, its map and your path): `pip install depz-camera-slam`, then `depz-camera-slam`.

**SLAM** in a program of your own (where the camera is and a map of the place): `pip install "depz-camera-sdk[slam]"`,
`dotnet add package Depz.Camera.Sdk.Slam`, `cargo add depz-camera-sdk-slam`; its library for C, C++ and Rust:
`depz-slam-native-<version>-<platform>` on the release.
**Java:** Maven Central `io.github.depz-ai:depz-camera-sdk` (0.3.5 until January 2027).

`depz-camera-sdk` installs the SDK's three packages at one version:
`depz-camera-sdk-base` (cameras, calibration, the pipeline),
`depz-camera-sdk-inference` (models and engines) and `depz-camera-sdk-depth`
(the depth stage). **Upgrading from 0.2.x:** run `pip uninstall -y depz-camera-sdk`
first (a `pip install -U` over 0.2.x removes files of the new packages).

## Boards

The Linux ARM64 installer detects the board (or `--device jetson|rpi4|rpi5|ventuno|rk3588|rockchip`):

| Board | Depth runs on | Notes |
|---|---|---|
| NVIDIA Jetson (JetPack 6, 7) | the GPU, TensorRT FP16 through JetPack's system TensorRT | a preview; the first start of a model and size builds its TensorRT plan (minutes, once) |
| Rockchip RK3588 / RK3576 / RK3568 / RK3566 / RK3562 | the NPU (RKNN2); on an RK3588 also the Mali GPU (LiteRT) | the vendor kernel with the rknpu driver, librknnrt 2.5.0+ |
| Raspberry Pi 5 | the CPU, MNN (FP16 by default) | Lite Any Stereo S 320x192 about 54 ms per frame |
| Raspberry Pi 4 | the CPU, MNN | Lite Any Stereo S 320x192 about 2.7 depth frames per second |
| Arduino VENTUNO Q (Ubuntu 24.04) | the CPU, MNN | Lite Any Stereo S 320x192 about 113 ms per frame; the NPU is not offered |

Boards are not re-checked at every release.

## Android app

The viewer for Android 12 or newer (a preview, since 0.4.5), for a camera on USB OTG: the signed
APKs on the [release](https://github.com/depz-ai/depz-camera-sdk/releases/latest),
`depz-camera-viewer-<version>-android-arm64-v8a.apk` (phones) and `-x86_64.apk` (the emulator),
each with its `.sha256`. Certificate SHA-256
`C8:E3:30:C9:2C:CF:3C:BA:F4:E9:EB:2B:88:86:AA:6A:4B:06:12:C5:8E:3F:90:92:86:AA:61:75:E0:B0:CE:02`.

## What is in this repository

| Path | Contents |
|---|---|
| [Releases](https://github.com/depz-ai/depz-camera-sdk/releases) | Wheels for Linux, Windows (x64, ARM64) and macOS, the end-user installers, the C / C++ archives, the NuGet and Unity packages, the Swift package for iPhone and iPad, the web SDK's npm package, the Android APKs, the release manifest |
| `depz_camera_sdk/`, `depz_camera_sdk_inference/`, `depz_camera_sdk_depth/` | Read-only mirror of the Python SDK's open source: the extension surface you subclass and read (controls, filters, engine and model interfaces and registries, data types, the package API) |
| `depz_camera_metadata_codec/` | The open part of the metadata codec (`depz-camera-metadata-codec`): the lens projections (`lensmath/`: Kannala-Brandt, EUCM, mrcal's splined model) and the camera catalog |
| `csharp/` | The C# binding's sources (`Depz.Camera.Sdk`, Apache-2.0); `csharp/slam/`: `Depz.Camera.Sdk.Slam` |
| `swift/` | The Swift binding's sources (macOS, iPhone and iPad, Apache-2.0); `swift/slam/`: SLAM (macOS; its package for iPhone and iPad is not released yet) |
| `web/` | The TypeScript sources of the SDK for web pages (`@depz/camera-sdk-web`, Apache-2.0). Its core comes compiled in the npm package; the package cannot be built from here |
| `ros2/` | The ROS 2 driver's sources (package `depz_camera`, Humble and Jazzy, Apache-2.0); its `.deb` files are on the releases |
| `examples/` | Python examples: `depth_frames.py` (find a camera, run a depth model, read frames with their timing, the recalibration status) |
| `native/` | The open part of the native SDK (C++20 inside, a C ABI outside); its own `README.md` says what is ported. `native/slam/`: the header of SLAM; its library is closed and comes compiled |
| `unity/` | The Unity package `com.depz.camera-sdk` as released, native libraries included (final releases): add `https://github.com/depz-ai/depz-camera-sdk.git?path=unity/com.depz.camera-sdk#v<version>` in Unity's Package Manager. SLAM for Unity is a second package beside it, `unity/com.depz.camera-sdk.slam`. A release candidate's packages are the `.tgz` files on its release |
| `docs/` | The SDK guide and the generated API reference |

The Python SDK ships as compiled wheels: the modules carrying the proprietary
implementation (camera drivers, calibration, model wrappers, the pipeline
core) are compiled and are **not** mirrored here. The mirrored `.py` files are
exactly the ones that ship as plain source inside the wheels, updated on each
release. This mirror is for reading and reference; apart from `unity/` it is not
an installable package. Install from PyPI or the releases above.

## License

- **The contents of this repository** (the mirrored sources, `native/` and the
  docs): [Apache License 2.0](LICENSE) (see also [NOTICE](NOTICE)).
- **The distributed software** (the wheels on PyPI and in the releases,
  including the compiled modules, the viewer, the tools and the installers, and
  the Unity package in `unity/` with its native libraries):
  the [DEPZ Camera Software License Agreement](EULA.txt).
