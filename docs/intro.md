# Python SDK

The DEPZ camera SDK turns a stereo (side-by-side) or mono DEPZ camera — or a
previously-recorded MKV file — into a stream of frame-numbered packets carrying
raw eyes, rectified eyes, disparity, metric depth, and a 3D point cloud.

It comes in three packages, each on the one before: `depz-camera-sdk-base`
(`depz_camera_sdk`: cameras, recordings, calibration and recalibration, the
pipeline), `depz-camera-sdk-inference` (`depz_camera_sdk_inference`: the model
catalog and the inference engines) and `depz-camera-sdk-depth`
(`depz_camera_sdk_depth`: the depth models and the pipeline's depth stage).
Install `depz-camera-sdk`: it installs the three at one version.

- **Cross-platform** — Windows 10+ x64, Windows 11 ARM64 (since 0.4.0), Linux x86_64 and
  ARM64 (aarch64, glibc 2.28+; desktops: Ubuntu 24.04 or newer; boards: JetPack 6,
  ubuntu-rockchip 22.04, Raspberry Pi OS Bookworm, Ubuntu 24.04 on the Arduino VENTUNO Q), and
  macOS 15 Sequoia or newer on Apple Silicon, shipped as pre-built wheels for Python 3.10 or
  newer (Windows ARM64: 3.11 or newer). macOS and the NVIDIA Jetson are a preview: published as
  they are, not re-checked at every release.
  On ARM64 boards: NVIDIA Jetson (the GPU: TensorRT FP16 through JetPack's system TensorRT,
  measured on a Jetson AGX Orin with JetPack 6), Rockchip (RK3588, RK3576, RK3568, RK3566,
  RK3562, …: the NPU through RKNN2, or the Mali GPU through LiteRT), Raspberry Pi 4 and 5 and
  the Arduino VENTUNO Q (the CPU, with MNN). On Windows on Snapdragon the Adreno GPU runs
  Lite Any Stereo through ONNX Runtime's QNN provider (`[cpu,qnn]`, since 0.4.3).
- **Neural & classical stereo, and mono** — Lite Any Stereo,
  C-Fast-FoundationStereo, LightStereo and CREStereo ONNX nets, OpenCV SGBM /
  StereoBM block matchers, plus monocular depth (Depth Anything V2,
  Metric3D V2) — also for the mono DEPZ Odin and Odin Mini cameras (since 0.4.0).
- **Your hardware, your backend** — OpenVINO and ONNX Runtime engines with CPU,
  CUDA, DirectML, CoreML, MIGraphX and QNN (the Snapdragon's Adreno GPU) execution, TensorRT on NVIDIA
  desktop GPUs and the Jetson, RKNN2 on Rockchip NPUs, MNN on ARM CPUs and LiteRT on ARM GPUs
  (Linux ARM64 boards and Android); the model catalog downloads and caches weights on
  first use.
- **Record & replay** — capture the raw camera stream to MKV and re-run the
  exact same frames through any pipeline configuration later.

## Install

Needs Python 3.10 or newer. Install into a virtual environment — current
Debian / Ubuntu and Homebrew Pythons refuse a system-wide `pip install`:

```bash
python3 -m venv .venv && source .venv/bin/activate   # Windows: python -m venv .venv; .venv\Scripts\Activate.ps1
pip install "depz-camera-sdk[openvino]"   # Windows / Linux x86_64 default (Intel & AMD CPU, Intel iGPU/NPU)
pip install "depz-camera-sdk[cpu]"        # macOS (preview; CoreML on Apple Silicon), Windows ARM64, Linux ARM64 (MNN included: Raspberry Pi, VENTUNO Q)
pip install "depz-camera-sdk[cpu,rknn]"   # Rockchip boards — adds the NPU (RKNN2)
pip install "depz-camera-sdk[cpu,qnn]"    # Windows on Snapdragon — adds the Adreno GPU (QNN)
```

Windows 11 ARM64 (since 0.4.0): a native ARM64 Python 3.11 or newer. PyPI has no
`opencv-python-headless` 4.x for win_arm64: install the
`opencv_python_headless-…-win_arm64.whl` that the
[GitHub release](https://github.com/depz-ai/depz-camera-sdk/releases/latest) carries first, then
`[cpu]` (or `[cpu,qnn]` on a Snapdragon: Lite Any Stereo S and M up to 640x384 on the Adreno
GPU, about 25 times faster than its CPU; the Snapdragon NPU is not used, its FP16 arithmetic
is out of tolerance). The viewer's installer does all of this by itself.

NVIDIA Jetson (preview). `"depz-camera-sdk[cpu]"`
runs `tensorrt-fp16` there through JetPack's system TensorRT (`libnvinfer.so.10`;
no Python package and no `--system-site-packages` needed), with `onnx-cpu`
beside it; the board's default model on TensorRT is Lite Any Stereo S at
640x384 (on the CPU the catalog's default). Both board families have their own section in
the guide.

A bare `pip install depz-camera-sdk` is "pure" — no inference engines
at all, so it runs only the classical matchers until you add an engine. Add an ONNX
Runtime extra for a GPU: `cuda12-bundled` (NVIDIA, CUDA 12, self-contained),
`cuda12` (NVIDIA, you provide the CUDA 12 runtime), `cuda13-bundled` /
`cuda13` (the same on CUDA 13 — newer GPUs and drivers, Python 3.11+), `dml`
(Windows, any DX12 GPU) or `migraphx` (Linux AMD, system ROCm). The ONNX
Runtime extras are mutually exclusive — pick at most one; `openvino`
combines with any of them, e.g. `[openvino,cuda12-bundled]`. For NVIDIA
TensorRT (three to four times less GPU time per frame) add `tensorrt12`
next to a `cuda12` extra or `tensorrt13` next to a `cuda13` one, e.g.
`[openvino,cuda12-bundled,tensorrt12]` — a multi-GB download, Python
3.10–3.13. See all options
in the [install selector](/developers/sdk) and the
[guide](guide.md#installation).

Check the install — this prints the engines the SDK can use (an empty list
means no engine extra is installed):

```bash
python -c "import depz_camera_sdk_inference as d; print([e.slug for e in d.describe_engines() if e.unavailable_reason is None])"
```

Just want the viewer app, no Python? One command installs it into a private
environment ([more platforms & details](guide.md#installation)):

```sh
# macOS 15 Sequoia or newer, Apple Silicon (preview)
curl -fsSL https://github.com/depz-ai/depz-camera-sdk/releases/latest/download/Install-CameraViewer-macOS.sh -o depz.sh && sh depz.sh --add-to-path
```

## Quickstart

Plug in a DEPZ camera and run:

```python
from depz_camera_sdk import CameraSource, Pipeline, find_camera
from depz_camera_sdk_depth import DepthStage
from depz_camera_sdk_inference import build_inference

source = CameraSource(find_camera())                          # the first usable camera
model = build_inference("lite-any-stereo", "v2-s-640x384")    # downloads it the first time
with Pipeline(source, [DepthStage(model)]) as pipeline:
    for frame in pipeline:
        print(f"frame {frame.frame_number}, depth shape {frame.depth.shape}")
```

That's the whole hello-world: find the first connected DEPZ camera, load the
model you name — here Lite Any Stereo V2 S at 640×384, the catalog's
recommended stereo model (`list_models()`: `default_for`; the SDK has no
default model of its own) — and run it as the pipeline's depth stage. Only
the inference engine is picked automatically, from the engines you installed —
so a neural model needs an engine extra such as `[openvino]` or `[cpu]`. Building the pipeline does no
I/O: the camera opens and the engine warms up in `start()` (`with` calls it).

## A fuller example

Everything the hello-world left to defaults can be made explicit — pick the
camera, the capture mode, the model, the inference engine and what each frame
carries:

```python
from depz_camera_sdk import CameraSource, Pipeline, PipelineConfig, Stream, find_camera
from depz_camera_sdk_depth import DepthStage
from depz_camera_sdk_inference import build_inference

camera_info  = find_camera()            # the first usable camera; find_camera(serial)
capture_mode = camera_info.mode("1280x720@30/MJPG/stereo")   # one of camera_info.modes
camera_source = CameraSource(camera_info, capture_mode)

inference = build_inference("lite-any-stereo", "v2-s-640x384",
                            engine="openvino-CPU")

config = PipelineConfig(streams={
    Stream.RAW,               # frame.left / frame.right
    Stream.RECTIFIED,         # frame.rectified_left / .rectified_right
    Stream.DISPARITY,         # frame.disparity
    Stream.DEPTH,             # frame.depth (the default: depth only)
    Stream.CLOUD,             # frame.point_cloud
})
pipeline = Pipeline(camera_source, [DepthStage(inference)], config)
pipeline.start()
try:
    while (frame := pipeline.get(timeout=5.0)) is not None:
        ...
finally:
    pipeline.stop()
```

## Where to next

- **[Guide](guide.md)** — the hand-written walkthrough: recording and replay,
  the model catalog, engines, calibration, camera controls, filters, and
  common pitfalls.
- **[API Reference](api.md)** — every public class and function, generated
  from the SDK's docstrings.
- **Docs for LLMs** — this documentation as one raw-Markdown file:
  [/llms-full.txt](/llms-full.txt).
