# DEPZ Camera SDK

SDK and browser viewer for [DEPZ](https://depz.ai) stereo depth cameras:
capture, recording and replay, calibration and rectification, and depth
inference (OpenVINO / ONNX Runtime / TensorRT engines: CPU, Intel iGPU/NPU,
NVIDIA CUDA, AMD, DirectML, CoreML).

- **Docs:** [depz.ai/developers/depth-cameras/docs](https://depz.ai/developers/depth-cameras/docs)
  · for LLMs/agents: [depz.ai/llms-full.txt](https://depz.ai/llms-full.txt)
- **Releases:** [wheels + one-command installers](https://github.com/depz-ai/depz-camera-sdk/releases/latest)
- **Issues:** bug reports and questions are welcome right here.

## Install

Viewer, no Python knowledge needed (installs into a private environment):

```powershell
# Windows x64 (normal PowerShell window, not "Run as Administrator")
irm https://github.com/depz-ai/depz-camera-sdk/releases/latest/download/Install-CameraViewer-Windows.ps1 | iex
```

```sh
# Linux x86_64
curl -fsSL https://github.com/depz-ai/depz-camera-sdk/releases/latest/download/Install-CameraViewer-Ubuntu-x86_64.sh | sh
# Linux ARM64 (aarch64; NVIDIA Jetson: preview, not fully verified in 0.3.0)
curl -fsSL https://github.com/depz-ai/depz-camera-sdk/releases/latest/download/Install-CameraViewer-Ubuntu-aarch64.sh | sh
# macOS 15 Sequoia or newer, Apple Silicon (preview, not fully verified in 0.3.0;
# Intel Macs are not supported)
curl -fsSL https://github.com/depz-ai/depz-camera-sdk/releases/latest/download/Install-CameraViewer-macOS.sh | sh
```

Developers, from PyPI (pick the extra of your hardware):

```bash
pip install "depz-camera-sdk[openvino]"       # the SDK
pip install "depz-camera-viewer[openvino]"    # the SDK and the browser viewer
```

`depz-camera-sdk` installs the SDK's three packages at one version:
`depz-camera-sdk-base` (cameras, calibration, the pipeline),
`depz-camera-sdk-inference` (models and engines) and `depz-camera-sdk-depth`
(the depth stage). **Upgrading from 0.2.x:** run `pip uninstall -y depz-camera-sdk`
first (a `pip install -U` over 0.2.x removes files of the new packages).

## What is in this repository

| Path | Contents |
|---|---|
| [Releases](https://github.com/depz-ai/depz-camera-sdk/releases) | Wheels for Linux, Windows and macOS, the end-user installers, the release manifest |
| `depz_camera_sdk/`, `depz_camera_sdk_inference/`, `depz_camera_sdk_depth/` | Read-only mirror of the Python SDK's open source: the extension surface you subclass and read (controls, filters, engine and model interfaces and registries, data types, the package API) |
| `depz_camera_metadata_codec/` | The open part of the metadata codec (`depz-camera-metadata-codec`): the lens projections (`lensmath/`: Kannala-Brandt, EUCM, mrcal's splined model) and the camera catalog |
| `examples/` | Python examples: `depth_frames.py` (find a camera, run a depth model, read frames with their timing, the recalibration status) |
| `native/` | The open part of the native SDK (C++20 inside, a C ABI outside); its own `README.md` says what is ported |
| `unity/` | The Unity package `com.depz.camera-sdk` as released, native libraries included (final releases): add `https://github.com/depz-ai/depz-camera-sdk.git?path=unity/com.depz.camera-sdk#v<version>` in Unity's Package Manager. A release candidate's package is the `.tgz` on its release |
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
