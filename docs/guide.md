# depz-camera-sdk — guide

A hand-written explanation of how the SDK is shaped and how to use it.
For exact signatures, read the docstrings in `depz_camera_sdk/`,
`depz_camera_sdk_inference/` and `depz_camera_sdk_depth/` — they are the
source of truth.

## Contents

- [What it is](#what-it-is)
- [Installation](#installation)
  - [Windows: USB power saving](#windows-usb-power-saving)
- [Mental model](#mental-model)
- [Hello-world (the shortest thing that runs)](#hello-world-the-shortest-thing-that-runs)
- [I want to…](#i-want-to)
- [The first start](#the-first-start)
- [Using the SDK](#using-the-sdk)
  - [Sources](#sources)
  - [Models — the inference / variant catalog](#models--the-inference--variant-catalog)
  - [Inference engines](#inference-engines)
  - [NVIDIA Jetson (TensorRT)](#nvidia-jetson-tensorrt)
  - [Rockchip NPU (RKNN)](#rockchip-npu-rknn)
  - [One-eye cameras (Odin) and monocular depth](#one-eye-cameras-odin-and-monocular-depth)
  - [Calibration](#calibration)
  - [Recalibration](#recalibration)
  - [Recording](#recording)
  - [Camera controls (live only)](#camera-controls-live-only)
  - [Stream toggling](#stream-toggling)
  - [Region of interest](#region-of-interest)
  - [Depth quality: range and unreliable pixels](#depth-quality-range-and-unreliable-pixels)
  - [Filters](#filters)
  - [Seek (replay only)](#seek-replay-only)
  - [Pipeline-level controls](#pipeline-level-controls)
  - [Metrics](#metrics)
  - [Errors](#errors)
- [Extending the SDK](#extending-the-sdk)
  - [Running your own stereo / mono depth model](#running-your-own-stereo--mono-depth-model)
  - [Custom sources](#custom-sources)
  - [A filter of your own](#a-filter-of-your-own)
  - [Adding a new lens model](#adding-a-new-lens-model)
- [Appendix](#appendix)
  - [The camera's name and calibration](#the-cameras-name-and-calibration)
  - [Calibration wire format](#calibration-wire-format)
- [Common pitfalls](#common-pitfalls)
- [Class reference](#class-reference)

---

## What it is

The DEPZ camera SDK turns a stereo (side-by-side) or mono
DEPZ camera — or a previously-recorded MKV file — into a stream of
`FramePacket`s, frame-numbered bundles of raw eyes, rectified eyes,
disparity, depth, and a 3D point cloud. It is three packages:
`depz_camera_sdk` (`depz-camera-sdk-base`: sources, calibration,
the pipeline, recording, recalibration), `depz_camera_sdk_inference`
(`depz-camera-sdk-inference`: the model catalog, `build_inference`, the
engines) and `depz_camera_sdk_depth` (`depz-camera-sdk-depth`: the depth
models, `DepthStage`, the region of interest, the filters).

Four collaborators do the heavy lifting; you build them and hand them
to a `Pipeline`:

1. **`FrameSource`** — yields raw camera packets (MJPG / YUYV; on macOS an MJPG mode's frames come decoded, as NV12).
   Two built-ins: `CameraSource` (live UVC) and `MkvSource` (replay).
2. **`Calibration`** — rectifies the eye pair onto the inference
   canvas and projects disparity → depth → point cloud. Always comes
   from the source.
3. **`DepthInferenceBase`** (`depz_camera_sdk_depth`) — the
   disparity-or-depth solver, run by the pipeline's `DepthStage`. One ABC,
   three intermediate bases (`NeuralStereoInferenceBase`,
   `NeuralMonoInferenceBase`, `ClassicStereoInferenceBase`), and the
   catalog's models, which `build_inference(slug, variant)` builds (their
   classes are internal; `list_models()` names them):
   - `lite-any-stereo` / `lite-any-stereo-m` (the default model is Lite Any Stereo V2 S),
     `lightstereo`, `crestereo-initial`, `crestereo-combined`,
     `c-fast-foundationstereo` —
     neural stereo nets producing canvas-pixel **disparity**
     (preprocess + postprocess + the `.onnx` weights + the runtime
     engine).
   - `depth-anything-v2-small`, `metric3d-v2-vit-small` —
     neural monocular nets producing **depth**. Metric3D gives metres
     (scaled by the focal length); its two runtime controls
     (`depth_scale` / `depth_offset`) apply `scale·depth + offset`.
     Depth Anything V2 Small is the *relative* model: the network gives
     inverse depth up to an unknown scale and shift, and the depth is
     `1 / (depth_scale·raw + depth_offset)` (0 where that is not
     positive, and 0 beyond `max_range`: the catalog's `max_range_m`,
     20 m) — the output is relative, the right order but not metres,
     until the two controls (in 1/m) are set from two reference
     distances.
   - `sgbm` / `stereo-bm` (`SgbmInference` / `StereoBMInference`) — classical cv2 block
     matchers. Eleven runtime controls each, mutable via
     `pipeline.controls("inference").set(name, value)`.
4. **`Pipeline`** — orchestrator. Single worker thread + a
   thread-safe command queue for runtime mutations. Build it from a
   source and its stages (`[DepthStage(inference)]`), call `start()`,
   pull packets off `get()`. With no stage it gives rectified frames
   (plus recording and recalibration) and runs no model.

You don't normally touch the inner stages — pick a source, pick an
inference, hand both to a pipeline.

---

## Installation

The SDK ships on PyPI as three packages — `depz-camera-sdk-base`,
`depz-camera-sdk-inference` and `depz-camera-sdk-depth`, always of the same
version, and `depz-camera-sdk`, which installs the three — for Windows 10+ x64, Windows 11
ARM64 (since 0.4.0), Linux x86_64
and ARM64 (aarch64) with glibc 2.28+ (desktops: Ubuntu 24.04 or newer;
boards: JetPack 6, ubuntu-rockchip 22.04, Raspberry Pi OS
Bookworm, Ubuntu 24.04 on the Arduino VENTUNO Q), and macOS 15 Sequoia or newer on Apple
Silicon (macOS: a preview), for any Python ≥ 3.10 (Windows ARM64: 3.11 or newer)
(wheels for Python 3.10 and 3.11, and one stable-ABI wheel for 3.12 and newer). Install
`depz-camera-sdk`; `depz-camera-sdk-base` alone is the SDK without
models and engines. A bare install is
"pure" — no inference engines at all;
add extras for your hardware (passed on to the
inference package). `[openvino]` covers Intel CPU/iGPU/NPU and
AMD CPU (Windows/Linux x86_64 only). The ONNX Runtime extras are mutually
exclusive — pick at most one:

```bash
pip install "depz-camera-sdk-base"                     # the base: capture, rectify, record; no models, no engines
pip install "depz-camera-sdk[openvino]"           # the x86_64 default
pip install "depz-camera-sdk[openvino,cuda12-bundled]" # + NVIDIA GPU, CUDA 12, self-contained (~1.5 GB)
pip install "depz-camera-sdk[openvino,cuda12]"    # + NVIDIA GPU, you provide the CUDA 12 runtime
pip install "depz-camera-sdk[openvino,cuda13-bundled]" # + NVIDIA GPU, CUDA 13, self-contained (~1.5 GB)
pip install "depz-camera-sdk[openvino,cuda13]"    # + NVIDIA GPU, you provide the CUDA 13 runtime
pip install "depz-camera-sdk[openvino,dml]"       # + AMD GPU on Windows (any DX12 GPU)
pip install "depz-camera-sdk[openvino,migraphx]"  # + AMD GPU on Linux (system ROCm + MIGraphX)
pip install "depz-camera-sdk[cpu]"                # Linux ARM64 / Windows ARM64 / macOS baseline (Linux ARM64: MNN included)
pip install "depz-camera-sdk[cpu,rknn]"           # Rockchip boards: + the NPU (RKNN2 runtime)
pip install "depz-camera-sdk[cpu,qnn]"            # Windows on Snapdragon: + the Adreno GPU (QNN)
pip install "depz-camera-sdk[openvino,cuda12-bundled,tensorrt12]"  # + NVIDIA TensorRT: 3-4x faster (multi-GB download)
pip install "depz-camera-sdk[openvino,cuda13-bundled,tensorrt13]"  # the same on the CUDA 13 line (Python 3.11+)
```

(The quotes matter in zsh, the default macOS shell, where bare `[...]`
is a glob pattern.)

NVIDIA has two CUDA lines; an environment is on exactly one of them.
`cuda12*` (ONNX Runtime 1.19–1.26) runs on every supported GPU — GTX
10-series and newer, driver 525.60+ on Linux / 527.41+ on Windows.
`cuda13*` (ONNX Runtime 1.28–1.32) needs a GTX 16-series / RTX 20-series or
newer GPU, driver 580+ and Python 3.11+. `-bundled` ships the CUDA + cuDNN
libraries (~1.5 GB); without it you provide that CUDA's Toolkit and cuDNN 9,
found where the system loader looks (Linux: ldconfig or `LD_LIBRARY_PATH`;
Windows: `PATH` - NVIDIA's cuDNN installer adds none of its folders, so add its
`bin\<CUDA version>` folder yourself; until then `describe_engines()` gives
onnx-cuda unavailable with a reason that names the folders it found).
The SDK reads the line off the installed ONNX Runtime — there is nothing to
configure. To switch lines, recreate the environment.

Two ARM64 board families have their own accelerator and their own
section below: [NVIDIA Jetson](#nvidia-jetson-tensorrt) (a preview: JetPack 6 and 7, GPU
through JetPack's own TensorRT — `[cpu]`, in any
environment) and [Rockchip](#rockchip-npu-rknn) (NPU through RKNN2 —
`[cpu,rknn]`). The Raspberry Pi 4 and 5 and the Arduino VENTUNO Q have no accelerator the SDK
uses: `[cpu]`, and depth runs on the CPU with MNN (their default engine). Measured with Lite
Any Stereo S at 320x192, the boards' default model: a Pi 4 about 2.7 depth frames per second;
a Pi 5 54 ms per frame (MNN in FP16, the Pi 5's default; ONNX Runtime FP32 133 ms); a VENTUNO Q
112.6 ms (MNN FP32, 8.9 depth frames per second).

On macOS there is no CUDA/DirectML/OpenVINO: `[cpu]` installs the stock
ONNX Runtime wheel, which on Apple Silicon includes the CoreML EP
(GPU/ANE) — and everything else in this guide (live capture, recording,
replay, all inferences) is meant to work the same as on Linux and Windows
(macOS: a preview).

Windows 11 ARM64 (since 0.4.0): a native ARM64 Python 3.11 or newer (ONNX Runtime has no
win_arm64 wheel for 3.10). PyPI has no `opencv-python-headless` 4.x for win_arm64: install
the `opencv_python_headless-…-win_arm64.whl` that the
[GitHub release](https://github.com/depz-ai/depz-camera-sdk/releases/latest) carries first,
then `[cpu]`. On a Snapdragon (X Elite and the like), `[cpu,qnn]` (since 0.4.3) adds
`onnx-qnn-gpu`: Lite Any Stereo S and M up to 640x384 on the Adreno GPU through ONNX
Runtime's QNN provider, the same depth as the CPU and about 25 times faster; every other model
runs on `onnx-cpu`. The Snapdragon NPU is not used: it computes these networks in FP16, out of
tolerance. The viewer's installer does all of this by itself (`--hardware qnn`).

### Windows: USB power saving

Windows can power down USB devices it considers idle (USB selective suspend). As a general
precaution for a USB camera that streams continuously, you can turn it off, in the power plan
and for the USB hubs:

- **Power plan.** Control Panel > Power Options > *Change plan settings* (of the plan in use) >
  *Change advanced power settings* > USB settings > *USB selective suspend setting*: Disabled
  (both "On battery" and "Plugged in"). The same in a terminal opened as administrator:

  <!-- doc-check: skip — Windows power settings (powercfg / CIM, an administrator terminal): not run by the check -->
  ```powershell
  powercfg /setacvalueindex SCHEME_CURRENT 2a737441-1930-4402-8d77-b2bebba308a3 48e6b7a6-50f5-4782-a5d4-53bb8f07e226 0
  powercfg /setdcvalueindex SCHEME_CURRENT 2a737441-1930-4402-8d77-b2bebba308a3 48e6b7a6-50f5-4782-a5d4-53bb8f07e226 0
  powercfg /setactive SCHEME_CURRENT
  ```

- **Each USB hub.** Device Manager > Universal Serial Bus controllers > each *USB Root Hub* and
  *Generic USB Hub* (and the camera's entry, where it has the tab) > Properties > Power
  Management: clear *Allow the computer to turn off this device to save power*.

To check (reads only; the per-device list needs a terminal opened as administrator):

<!-- doc-check: skip — Windows power settings (powercfg / CIM, an administrator terminal): not run by the check -->
```powershell
powercfg /query SCHEME_CURRENT 2a737441-1930-4402-8d77-b2bebba308a3 48e6b7a6-50f5-4782-a5d4-53bb8f07e226
# "Current AC Power Setting Index: 0x00000000" (and DC): selective suspend is off
Get-CimInstance -Namespace root\wmi -ClassName MSPower_DeviceEnable |
  Where-Object InstanceName -match 'USB' | Select-Object InstanceName, Enable
# Enable False: "Allow the computer to turn off this device" is cleared for that device
```

If you want the browser viewer rather than the raw SDK, either
`pip install "depz-camera-viewer[cpu]"` (same extras) or use the no-Python
one-click installers from
[depz-camera-sdk](https://github.com/depz-ai/depz-camera-sdk/releases/latest).

---

## Mental model

### Stage flow

The pipeline is a single worker thread that drives one frame per
iteration through five stages:

```
                     Pipeline (worker thread) with a DepthStage
   ┌───────────────────────────────────────────────────────────────────────┐
   │  (1) grab         (2) decode/rectify    (3) inference    (4) post-    │
   │     │                 │                     │                process  │
   │     ▼                 ▼                     ▼                  ▼      │
   │  FrameSource ──► Calibration ──► DepthInferenceBase ──► post-process  │
   │  (jpeg+pts_us)   (canvas pair)   (disp / depth)         (filters,     │
   │                                                          depth,       │
   │                                                          cloud)       │
   │                                                               │       │
   │                                                               ▼       │
   │                                                          FramePacket ─┼─► output queue
   └───────────────────────────────────────────────────────────────────────┘
                                     ▲
                            ┌────────┴────────┐
                            │ MkvRecorder     │   (optional, attached
                            │ (writer thread) │    via pipeline.recording)
                            └─────────────────┘
```

Stage by stage:

- ① **`FrameSource.grab()`** — produces a `RawFrame` (jpeg/yuyv
  bytes + `pts_us` source-relative microseconds). Live cameras run a
  pump thread internally; replay paces from disk.
- ② **`FrameSource.decode_to_bgr()` + `Calibration.canvas_remap()`**
  — decodes wire bytes to BGR, splits SBS halves (stereo) or passes
  through (mono), then rectifies onto the inference canvas in one
  `cv2.remap` per eye.
- ③ **`DepthInferenceBase.submit()`** — for neural backends, composes
  architecture-specific preprocess (BGR → NCHW float32) with the
  engine's async `submit` and returns a future. The worker
  preprocesses the next frame while N−1 inferences are in flight
  (`pipeline_depth` defaults to 2). Classical backends compute
  synchronously and hand back a pre-completed `EventFuture` — the
  polling loop is uniform.
- ④ **Post-processing** — `inference.postprocess` (squeeze
  + crop) → optional disparity filters → `disparity_to_depth` (only
  on the disparity branch) → depth filters → `depth_to_point_cloud`
  → cloud filters → `FramePacket`.
- The `FramePacket` lands on a bounded output queue;
  `pipeline.get(timeout=...)` is the consumer side.

**Branch on `inference.OUTPUTS_DEPTH`.** Stereo backends emit
disparity in canvas pixels; mono backends emit depth (× scale +
offset). The post-processing takes the disparity → depth conversion
out of the path on the depth branch — and `FramePacket.disparity` is
`None`.

**Filters live in the post-processing**, not in the inference. Each
filter declares `OPERATES_ON ∈ {"disparity", "depth", "point_cloud"}`
and the depth stage partitions them around the projection steps.

### Threading

The worker thread is the **only** writer of pipeline state
(calibration, filter config, stream-enable map, source position,
pipeline controls). RPC / GUI threads mutate by enqueuing `_Command`
objects; the worker drains them between iterations. Public methods
like `controls(scope).set(...)`, `stage("depth").set_region`, `replay.seek`, `replay.pause`
are safe to call from any thread without explicit locking; `get()` has
one consumer.

A camera's JPEG is decoded on up to four threads. The picture is ready
earlier for a little more processor time: at 2560x720 on an Orange Pi 5B
the decode takes 5 ms instead of 17, and a program that takes only the raw
pictures uses 24 ms of processor time per frame instead of 20.

Every setter returns once the worker has applied the change, and says
so when it could not: if the worker does not pick the command up in
time (2 s for cheap controls, 10 s for calibration rebuilds and seeks)
the command is withdrawn and `DepzError` (`timeout`) is raised — it will not be
applied later behind your back. On a pipeline that is not running the
setters apply directly, so you can configure filters, streams and
calibration controls before `start()`; `replay.seek` / `replay.step` need
a running pipeline and raise `DepzError` (`invalid_state`) otherwise.

The constructor does no I/O: the source and the inference are objects
you built (`CameraSource(find_camera(serial), mode)` / `MkvSource(path)`,
`build_inference(...)`), and `PipelineConfig` says how it runs. `start()`
opens the source and warms the engine up; it either succeeds or leaves
nothing behind (source closed, engine shut down). If the worker dies — a
camera that stops delivering makes `grab()` raise — `is_running` turns
False and `last_error` (an `ErrorInfo`: `code`, `message`, `detail`)
holds the reason; call `stop()` to release the device. A camera whose
stream is open but delivers nothing for `no_frames_after_s` (10 s) is
reported (`last_error`, code `no_frames`) and reopened in place once; if
that does not bring frames back within another `no_frames_after_s`, the
pipeline gives up on it: `get()` without a timeout and `for packet in
pipeline` raise `DepzError` (`no_frames`) instead of waiting for ever
(`get(timeout=...)` still returns `None`). An inference engine that has
not finished a run for `engine_stall_after_s` (30 s), or for 20 times
its measured run time if that is longer (a GPU driver hang, a device
that stopped answering), ends the pipeline with `last_error` code
`engine_stalled`: the stuck run is cancelled once and left behind, no
other device is tried; stop it and start a new pipeline. `stop()` is the
thread boundary: once it returns no SDK thread touches the pipeline. A
pipeline is single-shot: `start()` after `stop()` raises `DepzError`
(`invalid_state`); build a new one.

Camera-control writes (`controls("camera").set`) bypass the command
queue intentionally — they hit a separate fd / ioctl, no race.
Recording fanout runs on the source's pump thread.

---

## Hello-world (the shortest thing that runs)

```python
from depz_camera_sdk import CameraSource, Pipeline, find_camera
from depz_camera_sdk_depth import DepthStage
from depz_camera_sdk_inference import build_inference

source = CameraSource(find_camera())                          # the first usable camera
model = build_inference("lite-any-stereo", "v2-s-640x384")    # downloads it the first time
with Pipeline(source, [DepthStage(model)]) as pipeline:       # start() … stop()
    for frame in pipeline:
        print(f"frame {frame.frame_number}, depth shape {frame.depth.shape}")
```

The model is always named: the SDK has no default model. Lite Any
Stereo V2 S at 640×384 (MIT-licensed, runs on a CPU) is the catalog's
recommended stereo model — `list_models()` marks it with
`default_for == "stereo"` (and a monocular one, for a camera with one
eye, with `"mono"`). `build_inference` downloads the model on first use
and loads it ([The first start](#the-first-start) shows it; `engine=` chooses the engine); the
pipeline itself opens nothing until `start()`. Iterating a pipeline does
not start it: `with` (or `start()`) does.

The same with the recommendation read from the catalog:

```python
from depz_camera_sdk_inference import build_inference, list_models

m = next(m for m in list_models() if m.default_for == "stereo")
model = build_inference(m.slug, m.default_variant)
```

### Five-minute, fully-explicit form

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

`PipelineConfig` holds the pipeline's settings of a run: `streams`,
`max_output_queue`, `pipeline_depth`, `output_drop_policy`
(`"drop_oldest"` / `"block"`; not given: the source's — `"block"` for an
`every_frame` replay, `"drop_oldest"` otherwise), `photo_mode`, `recalibration`
(a `RecalibrationConfig`), `no_frames_after_s`, `engine_stall_after_s` and `canvas_size` (the
canvas when no stage asks for one). The depth model's own
settings — its region, `disparity_offset_px` and `mono_eye` — are the
depth stage's (`DepthStage(inference, region=...,
disparity_offset_px=..., mono_eye=...)`). `pipeline.info()`
(`PipelineInfo`) says what runs: the source (`SourceInfo`), the stages
(`info().stages`, each one's `Stage.info()`), the model and its engine
and input size, the region, the streams, the filters and the canvas fit.

#### Pipeline and stages

The pipeline (source, calibration and rectification, recalibration,
recording, the output queue) runs its stages on every frame, and the
depth model is one stage, `DepthStage` (`pipeline.stage("depth")`: its
`inference`, `set_region`, its controls in scope `"stage:depth"`).
`Pipeline(source)` with no stage is the capture-only pipeline (raw and
rectified frames, recalibration, recording); it rectifies onto
`PipelineConfig.canvas_size`, `(height, width)`, or without one onto the
eye's capture size:

```python
rectified = Pipeline(camera_source, config=PipelineConfig(
    canvas_size=(384, 640), streams={Stream.RECTIFIED}))
```

A pipeline can also be built from a description, as data
(`contracts/sdk/pipeline_description.schema.json`); `build_pipeline`
builds the model too (and downloads it the first time):

```python
from depz_camera_sdk import build_pipeline
pipeline = build_pipeline(camera_source, {"stages": [
    {"kind": "depth", "model": "lite-any-stereo", "variant": "v2-s-640x384",
     "engine": "openvino-CPU"}]}, config)
```

A stage runs only on the frames that want one of its streams (the depth
stage: disparity, depth, cloud): with them all off the model does not
run, while rectified frames, recalibration and recording go on. The
stage interface (`Stage`, `CanvasRequest`, `StageGeometry`):
`contracts/sdk/pipeline.md`.

### Classical (no GPU/NPU, no model file)

`build_inference` works for classical inferences too — they set
`NEURAL = False`, declare no files, and `build_inference` constructs
the matcher with the variant's `canvas_size`.

```python
inference = build_inference("sgbm", "360x640")   # returns SgbmInference

with Pipeline(src, [DepthStage(inference)]) as pipe:
    model = pipe.controls("inference")
    model.set("num_disparities", 128)
    model.set("block_size", 7)
    # ... pull packets ...
```

If you'd rather construct the classical inference directly (no
catalog), the bare `SgbmInference(canvas_size=(360, 640))` /
`StereoBMInference(canvas_size=(360, 640))` form (from
`depz_camera_sdk_depth`) still works.

### Monocular depth (single-eye / stereo run on left eye)

```python
inference = build_inference("depth-anything-v2-small", "518x518")   # Depth Anything V2 Small

with Pipeline(src, [DepthStage(inference)]) as pipe:
    # depth = 1 / (depth_scale·raw + depth_offset): the controls are in the
    # inverse domain (1/m). Two references fix them: a surface at 0.5 m that
    # reads raw 7.5 and one at 4 m that reads raw 0.5 give
    # 7.5·s + o = 1/0.5 and 0.5·s + o = 1/4, so s = 0.25, o = 0.125.
    pipe.controls("inference").set_many({"depth_scale": 0.25,
                                         "depth_offset": 0.125})
```

Depth Anything V2 Small is the relative model: its network output is
inverse depth (larger = nearer) up to an unknown scale and shift, so with
the default controls (1, 0) the depth `1 / raw` is relative — the right
order, not metres — until two reference distances set the controls. The
farthest pixels, where the network outputs 0, have no depth, and neither
has a pixel beyond the `max_range` control (metres; its default is the
catalog's `max_range_m` of the model, 20 m). The raw value of a pixel is
`1 / depth` at the defaults. For metres without references use Metric3D V2.

`build_inference` constructs the concrete inference class registered
for the variant's slug — no need for the caller to pick stereo vs mono.
The class itself carries `OUTPUTS_DEPTH` so the depth stage routes the
output correctly; on a stereo camera `DepthStage(inference, mono_eye="right")`
picks the eye it sees.

### Recording, in two lines

```python
pipe.recording.start("/tmp/session.mkv")
# ... let it run ...
result = pipe.recording.stop()
print(f"{result.frames} frames, {result.bytes} bytes, {result.duration_s:.1f}s")
```

The pipeline writes the embedded camera record (`camera.json`)
from `source.camera_info` (live) or the input MKV's record (when
re-recording from replay). No sidecar files — the calibration and its
changes, the recalibration's state, the camera's controls, every
frame's timing and the counters of lost frames all travel inside the
MKV (recording schema 6, `contracts/recording/FORMAT.md`).

The SDK opens recordings of schema 6 only. One of schema 3 (it carried
the product SKU, and its serial may not be valid) is not opened: a
`DepzError` with code `recording_needs_migration`. The SDK does not
migrate recordings: the DEPZ Camera Viewer does, once and in place, when
you open such a file in it (or `python -m depz_camera_tools.migrate
PATH...`: frames as they were; the serial becomes the recording SKU's
serial prefix + the first 8 letters and digits of the old serial). Any
other schema (1, 2, 4, 5) is refused with `recording_unsupported`.

## I want to…

| I want to… | Read |
| --- | --- |
| Read depth from a live camera | [Hello-world](#hello-world-the-shortest-thing-that-runs), [Sources](#sources) |
| Replay a recording, seek, step frame-by-frame | [Sources → MkvSource](#mkvsource--replay), [Seek](#seek-replay-only) |
| Record to MKV (and replay it later) | [Recording](#recording) |
| Pick / download a neural model | [Models](#models--the-inference--variant-catalog) |
| Show what the first start waits for, prepare a model ahead | [The first start](#the-first-start) |
| Run on GPU / choose the runtime | [Inference engines](#inference-engines) |
| Use my own `.onnx` file | [Bring your own .onnx](#bring-your-own-onnx-file) |
| Use a one-eye camera (Odin), or one eye of a stereo camera; make relative depth metres | [One-eye cameras](#one-eye-cameras-odin-and-monocular-depth) |
| Run my own stereo / mono depth model | [Running your own model](#running-your-own-stereo--mono-depth-model) |
| Tune SGBM / filters / streams at runtime | [Filters](#filters), [Stream toggling](#stream-toggling), [Pipeline-level controls](#pipeline-level-controls) |
| Drive camera exposure / gain / white balance | [Camera controls](#camera-controls-live-only) |
| Keep depth right as the camera ages; check or fix the depth scale | [Recalibration](#recalibration), [recalibration.md](recalibration.md) |
| Run faster on a weak device, or see far detail | [Region of interest](#region-of-interest) |
| Measure objects closer than the model's limit, drop doubtful pixels | [Depth quality](#depth-quality-range-and-unreliable-pixels) |
| See where time is going | [Metrics](#metrics) |
| Plug in my own source / filter / lens model | [Extending the SDK](#extending-the-sdk) |
| Look up an exact signature | [api.md](api.md) |

---

## The first start

The first start of a model on a computer takes longer than every later one: the model is
downloaded, and on some engines it is prepared for the hardware. TensorRT needs minutes for
that, once per model, size and GPU. Later starts take seconds.

**In a terminal you need to do nothing.** A step that takes more than a second shows itself in
one line on standard error, with what the SDK knows: the bytes, their speed, the time left at
that speed, how long the same took on this computer before. Where standard error is no terminal
(a service, a pipe, a notebook) nothing is printed. `DEPZ_PROGRESS`, or
`configure(Settings(progress=...))`, changes it: `off`, `plain` (whole lines, one every 10 s),
`json` (one document a line, for a program that runs yours).

**A program with its own display** gives a function once, for all its calls:

```python
from depz_camera_sdk import CameraSource, Pipeline, find_camera, set_progress
from depz_camera_sdk_depth import DepthStage
from depz_camera_sdk_inference import build_inference

def show(e):                                 # a ProgressEvent
    if e.step == "download" and e.total:
        left = "" if e.seconds_left is None else f", {e.seconds_left:.0f} s left"
        print(f"{e.name}: {e.done / 1e6:.0f} of {e.total / 1e6:.0f} MB{left}")
    else:
        print(f"{e.step} {e.detail} {e.name} {e.state}: {e.elapsed_s:.0f} s")
    # return True to cancel: the call raises DepzError (code "aborted")

set_progress(show)
model = build_inference("lite-any-stereo", "v2-s-640x384")                # download, prepare
with Pipeline(CameraSource(find_camera()), [DepthStage(model)]) as p:     # camera, prepare (warmup)
    frame = p.get()                                                       # picture
```

| `step` | What it is | `name` |
| --- | --- | --- |
| `"camera"` | the start opens the camera | its serial |
| `"download"` | the model's files that are not there | the file |
| `"prepare"` | the engine is made for the model; `detail` `"building"`: TensorRT makes its plan; `"warmup"`: the first run | the engine |
| `"picture"` | the wait for the first frame | |
| `"engines"` | `install_engines` fetches an engine pack | the component |

- Each step has a `state`: `"begin"`, `"going"` at least once a second, then `"end"`, or
  `"stopped"` when it did not do what it is for. A step that is not needed is not told.
- A number that is not known is `None`. There is no percentage but of bytes, and no guess:
  `earlier_s` is how long the same preparation took here before.
- The function is called on the thread of the call, inside it. An exception in it cancels the
  call and comes out of it; at the end of a step it is logged and the finished result stays. Ctrl+C
  ends a download, a preparation or the wait for the first picture with `KeyboardInterrupt`.
- `progress=` of `build_inference`, `download_model`, `prepare_model`, `install_engines` and
  `Pipeline.start` is for that one call and wins over `set_progress`. The first picture is told to
  the function of `set_progress` only.
- What was downloaded before a cut or a cancel stays, and the next call goes on from there.

**Do it ahead**, in an installer or on a "prepare" button, with the engine and the size the
program will use:

```python
from depz_camera_sdk_inference import prepare_model

prepare_model("lite-any-stereo", "v2-s-640x384")      # download, build, let go; the next start is a later one
```

In a terminal the same is `depz-camera prepare lite-any-stereo v2-s-640x384`; `depz-camera prepare` alone takes the
model recommended for this computer. It also installs the engine pack when that is missing.

`download_model` fetches the files alone.

**What is missing on this computer**: `check()` looks at the engines, the cameras and their
permissions, the model folder and the disk, and names the one command that repairs each. It writes
nothing and opens no camera's stream.

```python
from depz_camera_sdk_inference import check

for c in check()["checks"]:
    if c["status"] in ("warn", "fail"):
        print(c["message"], "->", c.get("fix", ""))
```

In a terminal: `depz-camera check`.

---

## Using the SDK

Task-oriented sections, one per subsystem. Each stands alone —
jump to what you need.

### Sources

#### `CameraSource` — live capture

```python
from depz_camera_sdk import CameraSource, find_camera

cam  = find_camera()                                   # or find_camera("RRX6L1PSJ4")

src  = CameraSource(cam)                                # the camera's default mode (omit `mode=`)
src  = CameraSource(cam, cam.mode(                      # pick a specific slug of cam.modes
            "1280x720@30/MJPG/stereo"))                 # "{eye_w}x{eye_h}@{fps}/{FOURCC}[/stereo]"
src  = CameraSource(cam, cam.mode("1280x720@30/MJPG/stereo"),
                    output_eye=(320, 180))              # capture that mode, deliver eyes shrunk to 320x180
src.stats()                                             # SourceStats: frames_captured, frames_lost, packets_without_time, frames_skipped_at_start

# What the camera is: cam.serial, cam.name, cam.camera_model (the catalog's
# CameraModel), cam.modes, cam.controls, cam.base_calibration,
# cam.calibration_number, cam.calibration_source (name / flash / web).
```

`CameraSource` requires a resolved `CameraInfo` — the SDK
doesn't drive raw / unrecognized USB cameras. Capture modes,
controls, and calibration must all be known up front, which is
exactly what `CameraInfo` carries. Resolve via
`find_camera(serial)` / `scan_cameras()` — the camera's identity is read
from its USB name and USB serial number, its calibration from the
name, the camera's flash record or, where neither gives it, this computer's cache or depz.ai (see
[The camera's name and calibration](#the-cameras-name-and-calibration)) — or build
one yourself with `CameraInfo.from_dict(payload, os_id=...)` when
you want a calibration of your own. A camera whose firmware is too old
raises `DepzError` (`legacy_camera`): it has to be
[updated](#updating-the-cameras-firmware) first.

Internally runs a **pump thread** that reads from V4L2 / DirectShow /
AVFoundation at full rate and hands the latest frame to the pipeline
(drop-to-latest — older frames inference didn't pick up are
discarded). `grab()` blocks on a condition variable, so there's no
wasteful polling; it returns `None` on a timeout and raises
`DepzError` (`capture_stopped`) once the pump thread has died (device
unplugged, stream ended), so a dead camera is an error rather than an
endless silence.

`CameraSource(cam, output_eye=(w, h))` delivers frames downscaled to
that per-eye size while capturing at the mode's size;
`src.capture_size` is the captured `(width, height)` — the size
recordings are made at.

The bound `CameraInfo` lets `pipeline.recording.start`
write the `camera.json` MKV attachment automatically.

#### `MkvSource` — replay

```python
from depz_camera_sdk import MkvSource

src = MkvSource("/path/to/recording.mkv",
                replay_mode="realtime",    # "every_frame" = block on consumer
                loop=False,
                build_frame_index=True)    # default; needed for step API
src.open()
src.frame_count                            # exact, from the frame index
src.loop = True                            # can be switched while playing
src.embedded_camera_info                   # the camera.json record
src.recording_tracks()                     # every track, for analysis
src.pause(); src.resume()
src.seek_relative_us(5_000_000)            # 5 s into the file
src.step_one_forward()                     # exact ±1 frame (paused only)
```

A pipeline on a recording has `pipeline.replay` (`None` for a live
camera): `pause()` / `resume()` / `is_paused` / `seek(pts_us=… | frame=…)`
/ `step(+1 | -1)` / `at_eof` — so application code rarely needs to touch
the source directly.

**End of file.** Without `loop=True` a replay is finite: `for frame in
pipeline:` ends after the last recorded frame, and a blocking
`pipeline.get()` returns `None`. `pipeline.replay.at_eof` tells
"finished" apart from "nothing yet" when you poll with a timeout. The
pipeline itself keeps running at EOF, so you can seek back and continue.

**Every frame.** `replay_mode="every_frame"` delivers each recorded frame
once, to a reader of any speed: the source hands a frame over only when the
pipeline takes it, and the pipeline's output policy is then `"block"` by
itself — a full output queue holds the pipeline back until you take a packet
instead of dropping the oldest one. Name a policy in the config
(`PipelineConfig(output_drop_policy="drop_oldest")`) and it is kept: the
replay then runs on and a slow reader gets the newest packets only. A
program that never takes the packets (it only records, or only waits for
`at_eof`) must name `"drop_oldest"`: with `"block"` the replay waits for a
reader once the output queue is full.


```python
pipeline = Pipeline(MkvSource(path, replay_mode="every_frame"), [DepthStage(inference)])
with pipeline:
    while (frame := pipeline.get()) is not None:   # every frame, once
        ...
    pipeline.replay.seek(frame=0)                  # rewind — frames flow again
```

`MkvSource` extracts calibration + camera-props snapshot embedded by
the recorder. The `active_calibration` property is **stateful**: it
returns the live `Calibration` for the currently-active replay
timestamp, so online-recal patches stored in the recording's
`calibration_history.jsonl` attachment are honoured during playback.

The `Pipeline` constructor takes a built source — see
[The camera's name and calibration](#the-cameras-name-and-calibration). To plug in your own
source class, see [Custom sources](#custom-sources).

### Models — the inference / variant catalog

Neural inferences need an `.onnx` file on disk. The inference package
(`depz_camera_sdk_inference`) holds a **catalog**: every concrete
inference class (the depth package's models among them) is registered via
`@register_inference("slug")`; each class advertises one or more
`InferenceVariant`s (size × dataset × resolution × iter-count). The
catalog handles:

- listing what's available without hitting the network,
- resolving variant slugs to download URLs (one tiny HTTP call,
  cached per process),
- downloading weights into a local cache — with a socket timeout, the
  byte count checked against what the server announced, and the
  declared size / sha256 verified where the catalog has them,
- atomic writes (no half-downloaded files on Ctrl-C) and a per-file
  lock, so several processes can ask for the same model at once,
- handing back a ready-to-use `DepthInferenceBase` for the pipeline.

**No models are bundled in the wheel.** First use fetches on demand.

#### Where models live on disk

Models cache under `<cache>/models/<inference>/<variant>/<file>`, where
`<cache>` is the per-user cache directory:

| OS | Default cache root |
| --- | --- |
| Linux | `$XDG_CACHE_HOME/depz`, else `~/.cache/depz` |
| macOS | `~/Library/Caches/depz` |
| Windows | `%LOCALAPPDATA%\depz\Cache` |

It does not depend on the working directory. To keep everything
somewhere else (a data volume, a read-only image), redirect it once at
startup — before building any inference — through the SDK's settings:

```python
from dataclasses import replace
from depz_camera_sdk import configure, current_settings, get_cache_dir

configure(replace(current_settings(), cache_dir="/data/depz-cache"))   # ~ is expanded
print(get_cache_dir())                # always an absolute path
```

#### Settings

Everything the SDK would take from its environment is one record,
`Settings` (`contracts/settings.json`; C: `depz_config_t`): the cache root,
whether the calibration website is used at all (`calibration_web`, true or
false), its address and the longest a request to it may take
(`calibration_web_url`, `calibration_web_timeout_s`: 2 s), what is kept on
this computer (`calibration_cache`, `correction_local_copy`),
whether corrections are read and written in the camera
(`correction_store`), the recalibration mode and held terms of a pipeline
given no `RecalibrationConfig`, the log folder. What only the engines
need — the TensorRT level, the RKNN runtime — is the inference package's
own record, `InferenceSettings` (`configure_inference`,
`current_inference_settings`). The SDK reads its `DEPZ_*` variables once, at import
(`Settings.from_env()`), and never again: change a setting with
`configure(settings)`, not by changing `os.environ`. A child process gets
the settings it is given (the record is picklable) — call `configure` there.

```python
from depz_camera_sdk import Settings, configure

configure(Settings(calibration_web=False, correction_store=False))   # an offline test rig
configure(Settings.from_env())          # the environment as it is now
```

Every component (model downloader, engine caches) writes under that
root. Files the SDK prepared there to start faster (view tables of
wide-angle lenses; optimized graphs and plans made for another version of
an engine) are deleted by themselves once nobody has used them for 30
days; downloaded models stay. To empty the engines' caches by hand call
`clear_engine_caches()`; the whole folder may be deleted while no DEPZ
program runs (the models are then downloaded again). Nothing about a camera is kept there: a camera carries its
calibration, and the correction of it, itself. Next to each downloaded
file sits `<file>.meta.json` (size, sha256, source slug) — the cache
check uses it to notice a damaged file — and `<file>.lock`.

#### Walking the catalog

```python
from depz_camera_sdk_inference import is_model_cached, list_models

for m in list_models():
    domain = "depth" if m.outputs_depth else "disparity"
    print(f"{m.slug} — {m.label} ({domain})")
    for v in m.variants:
        mark = "✓ cached" if is_model_cached(m.slug, v.slug) else "  needs download"
        h, w = v.input_size
        print(f"   {v.slug:<32} {v.label:<32} {w}×{h}   {mark}")
```

`list_models()` returns `ModelInfo` records (frozen; the C form is
`depz_model_info_t`): `slug`, `label`, `neural`, `mono` (a monocular
model), `outputs_depth`, `licence` / `licence_url`, `default_for` /
`default_variant` (the recommended model for two eyes / one eye) and
`variants` — `ModelVariantInfo` with `slug`, `label`, `input_size`
(H, W). A model's inference class (`depz_camera_sdk_inference.get_inference(slug)`,
the extension surface) has more: each `InferenceVariant`'s
`files_to_download` and `configurations["selector_meta"]` — the facts
the viewer's model picker shows (speed / accuracy tier, measured
disparity range, …).

Typical printout (truncated — CREStereo Combined alone has 20 variants):

```
c-fast-foundationstereo — C-Fast-FoundationStereo (disparity)
   iters4-640x384                   iters 4 / 640×384                  needs download
   iters4-1920x1088                 iters 4 / 1920×1088                needs download
   ...
crestereo-combined — CREStereo Combined (disparity)
   iter2-240x320                    iter 2 / 240×320                   needs download
   iter2-320x480                    iter 2 / 320×480                   needs download
   ...
crestereo-initial — CREStereo Initial (disparity)
   iter2-160x240                    iter 2 / 160×240                   needs download
   ...
depth-anything-v2-small — Depth Anything V2 Small (depth)
   518x518                          518×518 (default)                  needs download
lightstereo — LightStereo (disparity)
   s-sceneflow-opt-256x512          S / SceneFlow / 256×512 (opt)      needs download
   s-sceneflow-opt-576x960          S / SceneFlow / 576×960 (opt)      needs download
lite-any-stereo — Lite Any Stereo (disparity)
   v2-s-320x192                     V2 S / 320×192                     needs download
   v2-s-640x384                     V2 S / 640×384                   ✓ cached
   ...
lite-any-stereo-m — Lite Any Stereo M (disparity)
   v2-m-640x384                     V2 M / 640×384                     needs download
   v2-m-1920x1088                   V2 M / 1920×1088                   needs download
   ...
metric3d-v2-vit-small — Metric3D V2 (ViT-Small) (depth)
   vit-small-504x504                ViT-Small / 504×504                needs download
sgbm — SGBM (classical, CPU) (disparity)
   256x512                          256×512 (fast)                   ✓ cached  (no download)
   360x640                          360×640 (balanced)               ✓ cached  (no download)
   480x720                          480×720 (detailed)               ✓ cached  (no download)
stereo-bm — StereoBM (classical, CPU, fastest) (disparity)
   256x512                          256×512 (fast)                   ✓ cached  (no download)
   ...
```

Licences differ per model — `ModelInfo.licence` says which.
Lite Any Stereo (MIT) is the recommended stereo model; LightStereo's
upstream is academic-use-only.

#### Building an inference from a catalog variant

The one-liner. `build_inference` walks the steps below internally —
this is what the hello-world uses.

```python
from depz_camera_sdk_inference import build_inference

inference = build_inference("lite-any-stereo", "v2-s-640x384")
```

What it downloads and prepares shows itself in a terminal; `progress=` gives it to your
function: [The first start](#the-first-start).

To fetch a model's files without loading it (an installer, a "download"
button) use `download_model` — the same checks as `build_inference`
(a model the engine may not run is refused before any byte is fetched),
the same `progress`, and the paths it fetched:

```python
from depz_camera_sdk_inference import download_model

files = download_model("lite-any-stereo", "v2-s-640x384",
                       progress=lambda p: print(p.name, p.done, p.total))
```

If you want to do it by hand (testing one stage in isolation):

```python
from depz_camera_sdk_inference import get_inference
from depz_camera_sdk_inference.engines import make_engine

cls     = get_inference("lite-any-stereo")
variant = cls.get_variant("v2-s-640x384")

# 1. Ensure cached + return the absolute paths of every declared
#    file. files[0] is the entry-point (model.onnx); siblings
#    (model.onnx_data for ONNX with external data) follow in
#    declaration order.
files = variant.resolve_files()

# 2. Build the engine around the entry-point file. This is where
#    engine options go (cache_dir=..., num_threads=..., see "Inference
#    engines" below). A network whose export has dynamic dimensions
#    declares INPUT_SIZE on its class and needs
#    input_shape=(1, 3, *cls.INPUT_SIZE) here — build_inference does
#    that for you.
engine = make_engine("onnx-cpu", str(files[0]))   # any available slug of describe_engines()

# 3. Construct the inference. ``inference_kwargs`` on the variant
#    carry per-variant ctor args (empty for neural networks;
#    canvas_size for SGBM/StereoBM).
inference = cls(engine=engine, **variant.inference_kwargs)
```

Classical inferences (`sgbm`, `stereo-bm`) set
`NEURAL = False`; `build_inference` then skips file resolution +
engine building entirely and just calls `cls(**variant.inference_kwargs)`.
You can construct them directly too: `SgbmInference(canvas_size=(360, 640))`.

#### Bring your own .onnx file

If you already have a `.onnx` on disk (training output, custom
fine-tune, hand-downloaded asset), skip the catalog: take the
catalog model's class by its slug (`get_inference`) and construct it
with a built engine:

```python
from depz_camera_sdk_inference import get_inference
from depz_camera_sdk_inference.engines import make_engine

# Stereo (disparity).
inf = get_inference("lightstereo")(
    engine=make_engine("openvino-CPU", "/abs/path/to/my-model.onnx"),
)

# Mono (depth). The model's class is the source of truth for
# preprocess/postprocess + OUTPUTS_DEPTH; pick the one that matches
# your .onnx export.
inf = get_inference("depth-anything-v2-small")(
    engine=make_engine("onnx-cuda", "/abs/path/to/some-model.onnx"),
)
```

No filename-based architecture detection, no slug-driven dispatch
fallback — the caller picks the inference class explicitly and builds
the engine themselves.

#### Pre-warming the cache (CI, offline machines, kiosks)

```python
from depz_camera_sdk_inference import download_model, list_models

for m in list_models():
    if not m.neural:
        continue
    for v in m.variants:
        download_model(m.slug, v.slug)   # downloads + verifies (for the engine
                                         # build_inference would take here)
```

Set `Settings.cache_dir` (`configure`) first to fill a directory you then ship as a
read-only image / squashfs / NFS share. (A read-only cache serves
models fine; the engines' own compile caches are simply skipped when
they cannot be written.)

### Inference engines

Six backends with the same async interface, identified by **slug
strings** — `<backend>-<device>`:

| Backend | Slugs | Hardware |
|---|---|---|
| OpenVINO | `openvino-CPU`, `openvino-GPU`, `openvino-NPU` | Intel CPU / GPU / NPU, AMD CPU |
| ONNX Runtime | `onnx-cuda`, `onnx-dml`, `onnx-migraphx`, `onnx-coreml`, `onnx-coreml-npu`, `onnx-qnn-gpu`, `onnx-cpu` | NVIDIA / AMD / Apple GPU, the Apple Neural Engine (`onnx-coreml-npu`), Qualcomm Adreno GPU (Windows on Snapdragon: Lite Any Stereo S and M up to 640x384), any CPU |
| TensorRT (used directly) | `tensorrt-fp16`, `tensorrt-fp32` | NVIDIA Jetson (JetPack's system TensorRT; a preview); NVIDIA desktop GPUs with the `[tensorrt12]` / `[tensorrt13]` extra |
| RKNN2 | `rknn-npu` | Rockchip NPU |
| MNN | `mnn` | ARM64 Linux CPUs: the default on the Raspberry Pi 4 / 5 and the Arduino VENTUNO Q |
| LiteRT | `litert-gpu` | ARM GPUs through OpenCL: the Mali GPU of a Rockchip RK3588 board (Linux ARM64: `install_engines(["litert"])` installs its runtime) and the Adreno or Mali GPU of an Android phone (since 0.4.5) |

```python
import depz_camera_sdk_inference as dz

for e in dz.describe_engines():        # every engine, in the fixed order
    print(e.slug, e.available, e.unavailable_reason or "")
# tensorrt-fp16 False TensorRT is not installed
# ...
# onnx-cuda True
# openvino-GPU True
# openvino-CPU True
# onnx-cpu True

[e.slug for e in dz.describe_engines() if e.unavailable_reason is None]   # the available slugs, same order
s = dz.model_support("metric3d-v2-vit-small", "vit-small-504x504", "tensorrt-fp16")
s.ok, s.code, s.precision              # (False, 'precision_not_verified', 'fp32')
```

Where an engine runs: an engine runs on the device it names or not at all (no fallback). After
each compile the OpenVINO engine logs the devices OpenVINO compiled the model for, at DEBUG on the
logger `depz_camera_sdk_inference.engines.openvino`:

```python
import logging
logging.basicConfig()
logging.getLogger("depz_camera_sdk_inference.engines.openvino").setLevel(logging.DEBUG)
# DEBUG:depz_camera_sdk_inference.engines.openvino:OpenVINO compiled model.onnx for GPU: EXECUTION_DEVICES GPU.0
```

The SDK reports facts and makes no recommendation. `describe_engines()` lists
every engine as an `EngineInfo` (`slug`, `kind`, `device`, `available`,
`unavailable_reason`, `precisions`, `explicit_only`) in the fixed order of
`contracts/models/engines.json` (`order`): TensorRT, CUDA, CoreML, the
Intel GPU and NPU, DirectML, MIGraphX, QNN (the Snapdragon's GPU), the Rockchip NPU, the CPU.
`model_support(family, variant, engine, input_size=None)` says whether
an engine may run a model at a size (`ok`, or a `code` and a `reason`;
the precision it is verified in; `verified`). `build_inference(...,
engine=X)` runs exactly `X` or raises `DepzError` with code
`model_not_offered` — or `unavailable` (naming the extra to install) when this host lacks `X`'s runtime; without an
engine it takes the first engine of the order that the host has, that
is not `explicit_only` and for which `model_support` is ok and verified.
A preference of your own ("CUDA first for an instant start") is yours to
apply: pass the engine you chose.

You normally pass the slug straight into a neural inference
constructor. To construct a raw engine object (rare — testing,
custom pipelines), use the lower-level factory:

```python
from depz_camera_sdk_inference.engines import make_engine, parse_engine_slug
engine = make_engine("openvino-CPU", "model.onnx",
                     cache_dir=None, do_models_cache=True, max_concurrent_runs=2)
parse_engine_slug("openvino-CPU")   # → ("openvino", "CPU")
```

**Engine options** are keyword arguments of `make_engine` (to use them
with a catalog model, build the engine yourself as shown in "Building
an inference from a catalog variant"). `make_engine` refuses an option
the chosen engine kind does not have (`DepzError` `invalid_argument`, naming it):

- `cache_dir` (every kind) — override the SDK-wide cache root
  (`get_cache_dir()`) for this engine's on-disk cache:
  `<cache_dir>/openvino/` compiled blobs, `<cache_dir>/onnx-opt/`
  optimized graphs, `<cache_dir>/tensorrt/` TensorRT plans (the RKNN
  engine keeps no cache).
- `input_shape` (every kind) — pin a `(1, 3, H, W)` shape on a model
  exported with dynamic dimensions; required for such models (Metric3D
  V2, Depth Anything V2 — their classes declare `INPUT_SIZE` and
  `build_inference` passes it).
- `output_name` (every kind) — which output to read on a multi-head
  model.
- `do_models_cache` (OpenVINO) — set False to disable the compiled-
  model cache entirely (read-only filesystems / one-shot scripts).
- `num_threads` (ONNX Runtime, OpenVINO, MNN) — the threads inside one
  run. Default: the CPUs this process may use — a container's CPU quota
  and the process's affinity, not the host's core count; the fast cores
  of a big.LITTLE CPU — at most 16 (`engines.json` `default_threads`).
  A GPU or NPU run ignores it (OpenVINO: the CPU device only).
- `max_concurrent_runs` (ONNX Runtime, OpenVINO, RKNN) — how many runs
  of the model are in flight at once: ONNX Runtime's dispatch threads
  (default 1), OpenVINO's inference requests (default 2), RKNN's
  contexts, one per NPU core (default: the processor's NPU cores). A
  pipeline keeps one frame more than this in flight.
- `builder_optimization_level` (TensorRT) — 0–5, how long a plan build
  searches for the fastest kernels (default 1, or
  `$DEPZ_TENSORRT_OPT_LEVEL`). Only used when a plan is built; a cached
  plan keeps the level it was built with.

  How long a build takes: the first start of a model on TensorRT builds
  its plan, mostly on one CPU core (thousands of layer timings and kernel
  compiles). Measured with Lite Any Stereo S and M at level 1: about 15 s
  on an RTX 5070 Ti laptop, 80–120 s on an RTX 3090 (Linux), 105–200 s on
  an RTX 3090 with an older Xeon (Windows) — so 1–3 minutes on
  Ampere-class GPUs and older CPUs. Level 0 builds 3–4x faster and runs
  20–34 % slower. Every build also keeps a timing cache next to the plans
  (`<cache_dir>/tensorrt/timing-trt<version>-<gpu>-<sm>.cache`, one per
  TensorRT version and GPU, shared by every model): a later build of the
  same layers (a plan cleared, a model downloaded again) takes a fraction
  of the time (RTX 3090: 10–20 s instead of 80–150 s). A damaged or
  foreign timing cache is ignored and rewritten. `clear_engine_caches(["tensorrt"])`
  removes it with the plans; clearing one model variant keeps it.
  On Windows the NVIDIA driver's power management can keep the GPU at
  idle clocks (P8) between the short kernels of a build, which also slows
  inference (seen on an RTX 3090 workstation, where locking the clocks made
  the build about 23 % faster). If builds or inference are slow there, set
  the NVIDIA Control Panel's power management mode to "Prefer maximum
  performance" for the program (its python.exe).
- `soc` (RKNN) — the processor the `.rknn` file was converted for
  (`"rk3576"`); read from the device tree when not given.

TensorRT takes neither `num_threads` (a run is the GPU's) nor
`max_concurrent_runs` (one run at a time); RKNN takes no `num_threads`;
MNN no `max_concurrent_runs` (its CPU thread pool is the process's).
`contracts/models/engines.json` lists every option per engine.

OpenVINO uses `AsyncInferQueue`; ONNX Runtime uses a small thread
pool plus `session.run()`. Either way, the pipeline never blocks on
inference — it submits and pulls completed futures FIFO. First GPU
compile is ~30–60 s; subsequent loads are sub-second thanks to the
on-disk cache.

### NVIDIA Jetson (TensorRT)

**A preview**, for **JetPack 6** (Ubuntu 22.04, Python 3.10, TensorRT 10.3) and
**JetPack 7** (Ubuntu 24.04, Python 3.12, TensorRT 10.x) — the Orin
family, and Thor on JetPack 7. JetPack 7.2.2 brings TensorRT 11, on which
`tensorrt-fp16` runs Lite Any Stereo S and M. The GPU is driven through TensorRT
directly, in half precision (FP16); the engine slug is `tensorrt-fp16`.
No ONNX Runtime GPU build is involved. A Jetson's default model on TensorRT is Lite Any
Stereo S at 640x384 (on the CPU, the catalog's default).

The SDK loads JetPack's system TensorRT library itself
(`/usr/lib/aarch64-linux-gnu/libnvinfer.so.10`, or `.so.11` on JetPack 7.2.2). It
needs no TensorRT Python package, so an ordinary virtual environment will do,
without `--system-site-packages`:

```bash
sudo apt install nvidia-jetpack            # TensorRT's libraries; already there on a full JetPack install
python3 -m venv .venv && source .venv/bin/activate
pip install "depz-camera-sdk[cpu]"
python -c "import depz_camera_sdk_inference as d; print([e.slug for e in d.describe_engines() if e.unavailable_reason is None])"
# the list starts with 'tensorrt-fp16'; 'mnn' and 'onnx-cpu' (the CPU) follow
```

`[cpu]` adds ONNX Runtime for the CPU device. The viewer's one-line installer
finds a Jetson on its own and checks for TensorRT.

What to expect:

- **The first start of each model takes minutes** (about 5 on
  a Jetson); the SDK logs one warning when it begins. TensorRT compiles the
  ONNX file into a *plan* for this exact GPU and TensorRT version and
  stores it in `<cache_dir>/tensorrt/`. Later starts load the plan in
  about a second. A plan is not portable: after a JetPack upgrade, or on
  another module, it is rebuilt automatically.
- **Precision.** Almost every layer runs in FP16. Layers around
  constants half precision cannot represent (an epsilon of `1e-12` in a
  normalisation becomes zero) are kept in FP32 automatically, and a
  freshly built plan is checked for NaN / infinity; a model that still
  fails that check is rebuilt in FP32. `tensorrt-fp32` forces full
  precision for one model: `make_engine("tensorrt-fp32", path)`.
- The same engine runs on x86_64 desktops — see the next section.

### NVIDIA desktops: TensorRT next to CUDA

On Windows and Linux x86_64 an NVIDIA GPU has two engines. `onnx-cuda`
runs every model, exactly, and starts at once. TensorRT needs three to
four times less GPU time per frame — higher frame rates, a cooler and
quieter GPU, less power — at the price of a large install and a build
step the first time each model is used.

```bash
pip install "depz-camera-sdk[openvino,cuda12-bundled,tensorrt12]"   # CUDA 12 line
pip install "depz-camera-sdk[openvino,cuda13-bundled,tensorrt13]"   # CUDA 13 line (Python 3.11+)
```

- **Install the TensorRT extra of the same CUDA line as the CUDA
  extra**, and never without one: some models
  keep running on `onnx-cuda`.
- **Size.** The TensorRT libraries are a 4.3 GB download on Linux
  (2.2 GB on Windows) and 6.2 GB on disk — one package for every GPU
  generation. The viewer's standalone installer deletes the parts for
  other generations afterwards (about 1.5 GB stays); a pip install
  keeps everything.
- **GPU.** RTX 20-series / GTX 16-series or newer.
- **Python.** The extras install TensorRT's libraries alone (the SDK talks
  to them itself, not through TensorRT's Python bindings), so they work on
  every Python the SDK supports; `tensorrt13` needs Python 3.11+, like
  `cuda13*`.
- **Which model may run where** is decided per model family in
  `contracts/models/compat.json`, from measurements (`model_support`
  reads it):

  | Family | On an NVIDIA GPU with TensorRT |
  |---|---|
  | Lite Any Stereo V2 (S, M), LightStereo, CREStereo, C-Fast-FoundationStereo | `tensorrt-fp16` |
  | Metric3D V2 | `tensorrt-fp32` (FP16 costs accuracy) |
  | Depth Anything V2, your own models | `onnx-cuda` |

  `build_inference(family, variant)` with no `engine` takes the first
  engine of the fixed order that may run the model — TensorRT where
  the model may use it, CUDA otherwise; an explicit `engine` is used as given, never
  swapped. The viewer's NVIDIA card applies the same table itself (its
  "CUDA" setting, or `DEPZ_DISABLE_TENSORRT=1` for the viewer, keeps
  every model on CUDA).
- **First start of each model and size**: 40–120 s to build the plan
  (C-Fast-FoundationStereo up to a few minutes), then about a second.
- If TensorRT fails for a model, the viewer runs that model on
  `onnx-cuda` for the rest of the session.

### Rockchip NPU (RKNN)

Supported: Rockchip processors served by the **RKNN2** runtime —
RK3588, RK3588S, RK3582, RK3576, RK3568 and RK3566. There are model files
for the RK3562 too. Not
supported: the INT8-only NPUs (RV1126B, RV1106, RV1103) and the older RK1808 / RK3399Pro /
RV1109 / RV1126, which use the previous-generation RKNN. The engine slug is `rknn-npu`.

```bash
python3 -m venv .venv && source .venv/bin/activate
pip install "depz-camera-sdk[cpu,rknn]"     # Python 3.10 or newer
python -c "import depz_camera_sdk_inference as d; print([e.slug for e in d.describe_engines() if e.unavailable_reason is None])"
# ['rknn-npu', 'mnn', 'onnx-cpu']
```

The board's Linux image must provide the NPU kernel driver (images from
the board vendors and ubuntu-rockchip do). The RKNN runtime library comes
from the image (`/usr/lib/librknnrt.so`, RKNN runtime 2.5.0 or newer) or, on
an image without it (Armbian, ubuntu-rockchip 22.04) or with an older one (Radxa OS has 2.3.0), from the `rknn`
engine pack: the `[rknn]` extra installs nothing, so install the pack once
per machine (you accept Rockchip's RKNN SDK licence):

```bash
python -c "from depz_camera_sdk_inference import EngineInstallOptions, install_engines; \
install_engines(['rknn'], options=EngineInstallOptions(accept_licenses=('rockchip',)))"
```

Without either, `rknn-npu` is unavailable and the error names that call
(`install_engines(['rknn'])`).

An NPU does not run ONNX files. Each model is converted once into an
`.rknn` file **for one processor family** — an RK3576 file does not load
on an RK3588. Models are converted without quantization, so the NPU
computes in FP16 and no calibration images are needed. The conversion
uses Rockchip's `rknn-toolkit2`; DEPZ's converter is not published with
the SDK yet, so ask DEPZ for the converted files of your processor.

The engine looks next to each model's `model.onnx` (in the SDK's model
cache, see `Settings.cache_dir`) for `model.<platform>.fp16.rknn` and its
small `.json` description (the input and output shapes):

```bash
# where the model lives (download it with the SDK, any engine, e.g. on the board)
python -c "from depz_camera_sdk import Settings, configure; \
from depz_camera_sdk_inference import get_inference; \
configure(Settings(cache_dir='~/.cache/depz')); \
print(get_inference('lite-any-stereo').get_variant('v2-s-640x384').resolve_files())"
# put model.rk3576.fp16.rknn and model.rk3576.fp16.rknn.json next to the model.onnx it prints
```

Starting a model that has not been converted fails with an error that
names the file it looked for.

### One-eye cameras (Odin) and monocular depth

A DEPZ Odin (camera family `odin`) has one eye: there is no second
picture to match, so its depth comes from a **monocular** model. The
camera's record says so — `camera_model_of_serial(serial).mono`, also
`find_camera().camera_model.mono` — and a source in a one-eye mode
reports `src.is_mono`. A stereo model on a one-eyed source is refused
when the pipeline is built (`model_needs_stereo`); the catalog's
recommended monocular model is the one with `default_for == "mono"`
(also `default_model(mono=True)`):

```python
from depz_camera_sdk import CameraSource, Pipeline, find_camera
from depz_camera_sdk_depth import DepthStage
from depz_camera_sdk_inference import build_inference, list_models

camera_info = find_camera(serial)                 # an Odin
assert camera_info.camera_model is not None and camera_info.camera_model.mono
m = next(m for m in list_models() if m.default_for == "mono")
depth = DepthStage(build_inference(m.slug, m.default_variant))
with Pipeline(CameraSource(camera_info), [depth]) as pipe:
    print(pipe.info().depth_scale_kind)            # "metric" (Metric3D) or "relative"
```

**Metric or relative.** A monocular model's family says what its
output is (`ModelInfo.depth_output`):

- `"metric"` — **Metric3D V2** gives metres. It needs the focal length
  of the picture it sees, which the depth stage takes from the camera's
  calibration (and on a recording from the calibration recorded with
  it). On a canvas without a focal length its depth is only relative:
  `info().depth_scale_kind` is then `"relative"` and the depth stage
  logs one warning (`reason` `no_intrinsics`).
- `"relative_inverse"` — **Depth Anything V2** gives inverse depth up to
  an unknown scale and shift: the right order (near / far), not metres
  ([Monocular depth](#monocular-depth-single-eye--stereo-run-on-left-eye)
  has the arithmetic).

What a run delivers right now is `pipe.info().depth_scale_kind`:
`"metric"`, `"relative"`, or `"user_scaled"` once its scale was set.

**Setting the scale from known distances.** `fit_depth_scale` takes
points of the last result's depth map — `(x, y, distance_m)`, pixels of
`frame.depth` and the true distance there — and sets the model's
`depth_scale` / `depth_offset` controls (scope `"inference"`) so the
depth matches them. A relative model needs 2 points or more at
different depths (a least-squares fit in inverse depth); a metric model
takes 1 point or more (a trim of `depth_scale`, the offset back to 0).
`reset_depth_scale()` puts the model's defaults back:

```python
depth = pipe.stage("depth")                     # the run's DepthStage
assert isinstance(depth, DepthStage)
frame = pipe.get(timeout=5.0)                    # fit on a result
controls = depth.fit_depth_scale([(320, 180, 1.20), (500, 300, 2.75)])
print(controls, pipe.info().depth_scale_kind)    # {'depth_scale': …, 'depth_offset': …} user_scaled
depth.reset_depth_scale()                        # back to "relative" / "metric"
```

A fit that cannot hold changes nothing and raises `DepzError`
`invalid_argument` with `details["reason"]`: `too_few_points`,
`invalid_point`, `point_outside`, `no_depth_at_point`,
`fit_out_of_range` (the distances contradict the model's depth, e.g.
the nearer point given the larger distance) or `stereo_model` (a stereo
model's depth is metres from the calibration); `invalid_state` before
the first result. The scale is a control of the run, not recorded: a
replay starts at the model's defaults.

**One eye of a stereo camera.** A monocular model also runs on a stereo
camera; it sees one eye, the depth stage's `mono_eye` (`"left"`, the
default, or `"right"`): `DepthStage(inference, mono_eye="right")`, or
live through the scope `stage:depth` ([Pipeline-level
controls](#pipeline-level-controls)). The depth map is in that eye's
frame. `info().mono_eye_applies` says whether the choice means anything:
false on a one-eye source (an Odin, a one-eye recording), where
`mono_eye` is kept but ignored. Recording such a run keeps **both** eyes
and the `mono_eye` in the recording's pipeline track, so a replay can run
a stereo model or the other eye; a recording of an Odin has one eye
and replays as a one-eye source (`src.is_mono`).

**Odin Mini (preview).** The smaller one-eye camera (family
`odin_mini`) is supported as a preview:
its capture modes and controls are a copy of the Odin's and its frame
timing the Odin's with a wider uncertainty.

**Writing an Odin's calibration is Linux-only.** The SDK reads an Odin's
flash on Linux; on Windows and macOS its calibration comes from its name
(when the calibration is packed in it) or from the DEPZ calibration site. Writing a base calibration into
an Odin (the DEPZ tools' flasher, which the viewer's calibration and the
production program use; the SDK itself writes no calibration) talks to
its Sonix controller and runs on Linux only — elsewhere it is refused
with `unsupported_platform`.

Speeds of the monocular models measured on real hardware (GPUs, CPUs,
the Mac) are in `contracts/models/hardware_measurements.json`
(`tools/model_eval/mono_bench.py` makes them).

### Calibration

A calibration is a `Calibration` of one of four lens models
(`Calibration.lens_model`, the string enum `LensModel`): `opencv5` /
`opencv8` (pinhole + radial-tangential distortion), `kb4`
(Kannala–Brandt fisheye), `eucm` (the Enhanced Unified Camera Model) and
`splined` (mrcal's splined stereographic model); the wide ones are
rectified into a view window (below). All read and write the same JSON
(`contracts/calibration/sdk_json.md`).

You normally don't construct calibrations yourself — the camera
(`CameraInfo.base_calibration`) or the recording hands one to the
pipeline. To read or save one:

```python
from depz_camera_sdk import Calibration

calib = Calibration.from_json(text)       # the SDK's calibration JSON (str)
calib.lens_model                          # "opencv5", "opencv8", "kb4", "eucm" or "splined"
calib.is_stereo, calib.image_size, calib.baseline_m
small = calib.rescaled(640, 360)          # a new calibration for 640 x 360 eyes
text = calib.to_json()                    # what from_json reads back
```

`Calibration.from_json` picks the lens model by the first camera's
`polymorphic_name`; text that is not such a calibration raises
`DepzError` with the code `calibration_malformed`. The calibration's
runtime controls (`rectify_alpha`, `canvas_fit_mode`, the field of
view of a wide lens) are set through the pipeline:
`pipeline.controls("calibration")`.

What a camera model is (`CameraModel`: family, lens class, nominal
baseline, mono) comes from its serial: `camera_model_of_serial(serial)`
or `CameraInfo.camera_model`.

Members of `Calibration` that the pipeline uses to rectify (the canvas
remap, the in-place update, the dict forms of records) are internal:
they are listed in `Calibration._INTERNAL`, left out of the API
reference, and may change without notice.

#### Rescaling

`Calibration.rescaled(width, height)` gives the calibration for
another eye size of the same aspect ratio (`f' = f·s`,
`c' = (c + 0.5)·s − 0.5`; the distortion does not change); another
aspect ratio raises `invalid_argument`. The pipeline rescales its
calibration the same way when the capture eye size is a uniform scale
of the calibration's (e.g. 2× or 0.5×). Non-uniform rescale is
rejected — re-calibrate.

#### Wide-angle cameras: the view window

A wide-angle calibration (`kb4` fisheye, `eucm`, `splined`) is not
rectified onto a pinhole canvas: the pipeline shows a **view window** on
the lens's field, like a PTZ camera, in the canvas's size. Its controls
are the scope `"view"` (a pinhole calibration has none: `not_found`; it
shows a region of interest instead):

```python
view = pipe.controls("view")
view.set_many({"coverage": 0.4,          # 0: a 40° diagonal … 1: the whole field across
               "azimuth_deg": 30.0,      # right is +
               "elevation_deg": -10.0})  # up is +
view.set("projection", "auto")           # stereo: plane | cylinder | sphere; mono: plane | stereographic
```

A change rebuilds the rectification maps only (the model keeps running).
`auto` takes a plane while the window is at most 110° wide and high,
then a sphere (mono: the stereographic projection); a cylinder about
the baseline is there to be chosen. Rows stay epipolar in every stereo
projection, so the depth models work as usual.

Every packet carries the window: `packet.view` (`ViewGeometry`) — the
angles, the projection, the pixel density against the lens's own
(`px_per_deg`, `lens_px_per_deg`), the share both eyes see
(`valid_fraction`, `mask`), `edge_accuracy` (the depth accuracy at the
window's worst pixel against straight ahead; `edge_warning` below 50 %),
`pixel_to_ray`, `ray_to_pixel`, `disparity_to_range`, and `depth_kind`:
`"z"` on a plane window, `"range"` (the distance from the left camera
along the pixel's ray) otherwise. `packet.point_cloud` is always in the
camera's frame (X along the baseline, Y down, Z forward): moving the
window does not move the scene. `packet.intrinsics` is NaN on a view
window. The formulas: `contracts/view/README.md`.

The full JSON wire format lives in the appendix under
[Calibration wire format](#calibration-wire-format); adding a new
lens model is covered in
[Extending the SDK](#adding-a-new-lens-model).

### Recalibration

The factory calibration goes stale as the camera's base and glue settle.
For a live pinhole stereo camera the pipeline measures that from the
frames, corrects it and stores the correction in the camera — on by
default, nothing to set up:

```python
pipe = Pipeline(CameraSource(find_camera()),
                [DepthStage(build_inference("lite-any-stereo", "v2-s-640x384"))])  # live camera: continuous, stored
r = pipe.recalibration
st = r.status()
st.shape_grade, st.row_misalignment_px        # the shape - how well the rows of the two eyes meet:
                                              # RecalibrationGrade.GOOD, 0.12 (pixels of the model input)
st.distance, st.distance_shift_px             # the distance - what the depth scale rests on, and how far
                                              # the tracker sees it off: RecalibrationDistance.UNVERIFIED, None

from dataclasses import replace
r.configure(replace(r.config, mode=RecalibrationMode.MANUAL))   # measure, correct only on a trigger
r.trigger(wait=True)
r.set_reference_distance(true_m=3.00, measured_m=3.21)   # fix the depth scale
r.reset_correction()                          # back to factory
```

Only the extrinsics are corrected — how the right eye is turned and
placed against the left; the intrinsics stay the factory ones. Pitch and
roll are corrected within a second or two of the first frame; an eye that
moved up or down and a large toe-in follow within about half a minute. A
small toe-in barely shows in a stereo pair and needs the known distance.
[recalibration.md](recalibration.md) has the whole story: what each term
is, the status fields, the limits.

A calibration or a correction of your own goes into a pipeline (running or
not) with `pipe.set_calibration(calibration)` (a whole `Calibration`) or
`pipe.apply_correction(Correction(pitch=..., roll=..., yaw=..., ty=...))`
(the eyes turned against the source's calibration, absolute). Either is
what recalibration corrects from afterwards; neither is stored in the
camera.

### Recording

Records the wire bytes verbatim — no re-encode. Output is a
Matroska file (recording schema 6, `contracts/recording/FORMAT.md`)
with the camera record and its calibration as the `camera.json`
attachment and seven tracks (no sidecar files): `calibration` (the
calibration in force and what changed it: the start, a recalibration
correction with its event, the user), `recalibration` (its settings and
state), `camera_controls`, `pipeline` (`mono_eye`), `frame_timing`
(every frame's exposure times, ns), `stats` (frames lost by the camera
apart from frames the writer dropped) and `recording` (pauses):

```python
pipe.recording.start("/tmp/session.mkv")
# ... let it run ...
result = pipe.recording.stop()
print(result.frames, result.bytes, result.duration_s, result.dropped)
```

The `camera.json` attachment that goes into the MKV is sourced
automatically:

| Source kind | Where the payload comes from |
| --- | --- |
| `CameraSource` | `source.camera_info.to_dict()` — the camera's serial, name, firmware, the calibration's number, scheme, crc and source, and the decoded base calibration. The stored correction is not in it: the correction in force travels in the recording's `calibration` packets, the first one at the start. |
| `MkvSource` (re-recording from replay) | The `camera.json` of the input MKV. |
| Custom source / mock | The source's calibration plus identity off `pipeline.info().source`; nothing known of firmware or storage (`null`). |

The recorded serial names the model. Older recordings: see
[Recording, in two lines](#recording-in-two-lines) for the migration.

A live camera fans out **every** captured frame to the recorder via
the source's pump thread (so you don't lose frames if inference
can't keep up); so does a `realtime` replay. An `every_frame` replay
has no pump thread and is recorded at worker rate — every frame the
pipeline consumes, which in that mode is every frame.

The file is recorded at the size the camera **captures**
(`source.capture_size`), also when the source delivers downscaled
frames (`CameraSource(output_eye=...)`).

If the recorder's writer fails (disk full, …) `recording.status().error`
says so and `recording.stop()` still returns — its
`RecordingResult.error` carries the reason and the partial file is
left at `result.path`. `recording.start(path, RecordingOptions(camera_controls={...}))`
sets the camera-control values the file starts with (default: what the
camera reports then).

`pipe.recording.capture_still("/tmp/still.mkv")` saves just the next raw
frame as a one-frame MKV — a still that keeps its calibration and can
be replayed through the pipeline like any recording.

YUYV captures are written as `rawvideo` (FOURCC tag `YUY2`). MJPG
is remuxed as-is (on macOS, where an MJPG mode's frames arrive decoded as
NV12, each frame is encoded to JPEG). The tracks are muxed live alongside the video (the
camera's controls at the start and after each change made through
`controls("camera")`; the calibration on each change), so the file is
written in a single pass — no re-mux, no external `ffmpeg`. A
calibration entry holds the whole calibration in force from the first
frame after the one the pipeline last grabbed when it changed; it is
stamped one millisecond after that frame, and a replay uses the latest
entry whose time is at or before a frame's.

A recording can also be paused and resumed without closing the
file: `pipe.recording.pause()` stops writing frames while keeping
the output open, `pipe.recording.resume()` continues into the same
MKV. Both are no-ops when nothing is being recorded. The `recording`
track notes them; a replay skips the paused gap in its pacing.

### Camera controls (live only)

The camera's controls are the pipeline's `camera` scope:

```python
camera = pipe.controls("camera")
camera.set("exposure", 312)                       # V4L2 100us units; returns the value read back
v = camera.get("exposure")                        # → 312.0

for c in camera.list():                           # → list[Control]
    print(c.name, c.label, c.type, c.value, c.min, c.max,
          c.unit, c.auto_companion, c.updatable_by_auto)

refused = camera.set_many({"auto_exposure": 1, "exposure": 312})   # the automatic switches first
refused = camera.reset()                          # every control back to its default
```

`camera.set` raises `DepzError` (`unavailable`) when the camera refuses
a value or the source is a recording; `set_many` and `reset` return the
names not applied (`[]`: all were). Without a camera attached,
`camera_family_controls(camera_family)` gives a family's controls.

`list()` returns a snapshot of every control the
underlying camera actually exposes (`CameraInfo.controls` with the
values read now). Each entry is a `Control` — the one control record
of the SDK; internal V4L2 / Win32 IDs are stripped. A replay gives
the values recorded at the current frame.

**What's in each `Control`:**

- **Identity**: `name` (canonical id), `label` (a short English name).
- **Type**: `type ∈ {"int", "float", "bool", "enum"}`, `enum_values`
  (for enums), `unit` (`"100us"`, `"K"`, `"%"`, …). How a program
  shows a control (slider, switch, list) follows from its type.
- **State**: `value` (as read now), `min`, `max`, `step`, `default`.
- **Gating**: `auto_companion` — name of the AUTO/MANUAL toggle that
  controls whether *this* ctrl is currently writable. `None` for
  ungated controls. `updatable_by_auto` — whether readback is
  meaningful while gated.
- **Writability**: `writable` — `False` for read-only telemetry
  (rare).

The control fd is parallel to the streaming fd, so writes don't
block the pipeline. A camera write bypasses the command
queue intentionally — different fd, different ioctl, no race.

The other scopes work the same way — `controls("pipeline")`,
`controls("stage:depth")`, `controls("inference")`, `controls("calibration")` and
`controls("filter:<slug>")`: `list()` / `get` / `set` / `set_many` /
`reset()`. Their changes go through the worker and apply between frames.

### Stream toggling

By default the pipeline computes a depth-only output. To save CPU
or expose more streams, flip them on/off at runtime:

```python
from depz_camera_sdk import Stream

pipe.set_stream_enabled(Stream.CLOUD,     True)    # back-projection on
pipe.set_stream_enabled(Stream.DISPARITY, True)    # expose raw disparity
pipe.set_stream_enabled(Stream.RAW,       False)   # skip eye .copy()
```

Dependencies are enforced. `cloud` depends on `depth` which depends
on `disparity`. Enabling `cloud` cascades upstream automatically.
Disabling `disparity` while `depth`/`cloud` are still on **fails**
with a descriptive reason — caller must disable downstream first.

```python
applied, reason = pipe.set_stream_enabled(Stream.DISPARITY, False)
if not applied:
    print("refused:", reason)        # "depended on by: depth"
```

### Region of interest

The model does not have to see the whole frame. Give the pipeline a
region and it rectifies, infers and returns depth for that part only.
Inference time of the catalog's networks is close to proportional to
the number of input pixels, so a quarter of the frame costs about a
quarter of the time.

```python
from depz_camera_sdk import InferenceRoi, Pipeline
from depz_camera_sdk_depth import DepthStage, plan_region
from depz_camera_sdk_inference import build_inference

# The middle half of the frame, as detailed as a 1280-wide full frame.
roi = InferenceRoi(x=0.25, y=0.25, w=0.5, h=0.5, frame_width=1280)
plan = plan_region(roi, inference="lite-any-stereo", variant="v2-s-1280x736",
                   eye_size=(1280, 720))
inference = build_inference("lite-any-stereo", "v2-s-1280x736",
                            input_size=plan.model_input)   # → (384, 640)
with Pipeline(src, [DepthStage(inference, region=plan.region)]) as pipe:
    for packet in pipe:
        packet.depth        # 360×640, the region only
        packet.roi          # (0.25, 0.25, 0.5, 0.5)
```

- **`x, y, w, h`** are fractions of the rectified frame.
  **`frame_width`** is the pixel density: the width the whole frame
  would have at the scale the region is fed to the model — the same
  number as the width of a full-frame model size. The region is a crop
  of that full-frame image (identical pixels), not a resampled one, so
  everything measured for a model size holds for a region at that
  `frame_width`: working distance, accuracy, verified or not.
- **Two uses.** Same `frame_width` as before, smaller region: the same
  detail, faster. Higher `frame_width`, region small enough to keep the
  input size: more depth detail on far objects for the same time.
- **The model input** must hold the region. `plan_region` rounds the
  region up to the sizes the networks accept (multiples of 32): pass its
  `model_input` as `input_size`. The variant still names the model and the density.
  What is left over in the input is filled with the real scene around
  the region — to its left first — and cut off after inference.
- **Which sizes a model takes**: `input_size_support(family, engine)`
  (`depz_camera_sdk_inference`).
  `"any"` — Lite Any Stereo S / M and C-Fast-FoundationStereo on ONNX
  Runtime, OpenVINO and TensorRT (one extra file with free input size
  is downloaded on first use), and the classical matchers. `"listed"` —
  only the catalog sizes (other networks; the Rockchip NPU, which runs
  converted fixed-size files): `plan_region` for that engine gives a
  region of such a size. On TensorRT every new input size builds
  its own plan (tens of seconds, cached afterwards).
- **Moving a region** is cheap: `pipe.stage("depth").set_region(InferenceRoi(...))`
  rebuilds the rectification maps, not the model. A region that does not
  fit the current input raises `DepzError` (`invalid_argument`); `set_region(None)` goes
  back to the whole frame. Changing the size means a new inference and
  a new pipeline.
- **Outputs.** Depth, disparity, the rectified images and the point
  cloud cover the region only. The cloud stays in the camera's
  coordinates, so clouds of different regions line up.
- **The left edge.** A left-eye pixel with disparity `d` has its match
  `d` columns further left in the right eye. In the first `d` columns
  of a region that is outside the region, so near objects there are
  guessed. Spare columns of the model input are filled with the real
  scene to the region's left first, which gives those pixels their
  matches; the [`reliability` filter](#filters) drops what is still
  unmatched.
- **How small.** Measured on Middlebury 2014, the same pixels in a
  640×384 window and in a smaller one, share of pixels off by more than
  5 %:

  | Window | Lite Any Stereo S | Lite Any Stereo M |
  |---|---|---|
  | 640×384 (reference) | 4.4 % | 2.6 % |
  | 640×192 | 4.3 % | 3.4 % |
  | 640×96 | 5.0 % | 3.9 % |
  | 640×64 | 5.5 % | 5.2 % |
  | 640×32 | 8.2 % | 8.0 % |
  | 320×192 | 5.5 % | 4.5 % |
  | 192×192 | 8.2 % | 6.6 % |

  Keep a region at least 96 rows high and 320 columns wide
  (`ROI_GOOD_HEIGHT_PX`, `ROI_GOOD_WIDTH_PX` in
  `depz_camera_sdk_depth.region`); a wide strip loses little, a narrow
  window loses its left side. In strips thinner than 96 rows M is no
  better than S.

On a wide-angle camera (a `kb4` fisheye, `eucm` or `splined` calibration) a region is a part of
its [view window](#wide-angle-cameras-the-view-window) (since 0.4.0): a rectangle of the
window's rectified image, the window solved for its whole frame at the region's density, so
moving the window moves the region with it.

### Depth quality: range and unreliable pixels

A stereo network outputs disparities up to a fixed ceiling in pixels
(`inference.max_disparity_px`: 188 for Lite Any Stereo, 320 for
C-Fast-FoundationStereo). Anything nearer than the matching distance
comes out wrong, and so does everything the right eye cannot see. Three
tools deal with that; all are off by default.

**Drop what could not have been measured — free.**

```python
pipe.controls("filter:reliability").set("enabled", True)
```

The filter zeroes pixels whose match lies outside the picture, and
pixels within `range_margin` (8 px) of the ceiling. On Middlebury crops
it removes a third to two thirds of all wrong pixels and well under
0.1 % of the correct ones whose match was in view. It cannot find every
too-near pixel: about half of them (Lite Any Stereo) come out as
ordinary-looking depth.

**Left-right check — a second inference per frame.**

```python
pipe.controls("inference").set("consistency_check", True)
```

The network runs again on the mirrored pair and every pixel the two
passes disagree on by more than `consistency_tolerance` (1 px) is
dropped. Measured: 77–95 % of the wrong pixels go, together with
12–25 % of the correct ones — mostly what one eye cannot see. Wrong
pixels among those kept: 27.6 % → 4.8 % (Lite Any Stereo S, full
resolution crops), 10.3 % → 0.7 % (C-Fast-FoundationStereo).

**Bring near objects into range — `disparity_offset_px`.**

```python
frame_width = 1280                      # the whole frame's width at the model's pixel density
farthest_m = 0.8                        # nothing in the scene is farther than this
focal_baseline = pipe.active_calibration.range_factor_m() * frame_width   # pixels · metres
offset = max(0, int(focal_baseline / farthest_m) - 16)   # 16 px of margin
pipe.controls("stage:depth").set("disparity_offset_px", offset)
nearest_m = focal_baseline / (188 + offset)   # 188: the model's max_disparity_px
```

The right eye's window is taken `offset` pixels to the left, so the
network measures disparities `[offset, offset + ceiling]` instead of
`[0, ceiling]`: the nearest measurable distance shrinks. Measured for
Lite Any Stereo on full-resolution Middlebury crops: too-near pixels go
from about 90 % wrong to 1–2 %; pixels that were in range lose at most
about one point.

> **Everything farther than the distance of `offset` is then outside
> the range and comes out as wrong depth that looks real** — more than
> 99 % of those pixels, and no single-pass check separates them (a
> threshold on the output catches 8–20 %). Use an offset only for scenes
> known to end before that distance: a table, a bin, a conveyor.

`Calibration.range_factor_m()` is `focal_px · baseline_m / frame_width_px`
of the camera (`None` for a one-eyed one). Use an offset with Lite Any Stereo only
(`inference.DISPARITY_OFFSET_VERIFIED`); C-Fast-FoundationStereo loses
accuracy with an offset and rarely needs one.

### When the two eyes find no common points

A covered lens, a dark room or something nearer than the camera can
measure: a stereo network still draws a full depth picture, and all of it
is a guess. The pipeline looks at the pair once a second beside the depth
and says so:

```python
info = pipe.info()
if info.eyes_view == "no_common_points":
    print("no real depth now; this camera measures from", info.nearest_m, "m")
```

`eyes_view` is `"common"`, `"no_common_points"` or `"unknown"`: the first
four seconds, a one-eyed camera, a pipeline without a stereo depth stage, a
bare lit wall, a pattern that repeats along the rows. It is a word about the
last four seconds, changes no depth value and stops nothing. With things just
within the nearest distance it can say `"no_common_points"` wrongly for 2 to 3
seconds after the start. `nearest_m` is
the nearest distance the running model can measure with this camera at its
present settings (`None` where the model has no ceiling).

### Filters

Seven standard filters run in the depth stage, each addressed by its
slug only: its controls are `pipe.controls("filter:<slug>")` and
`pipe.info().filters` lists them (the native library's `depz_filter_*`).
The pipeline applies them in this order, by the domain each operates on:

| Order | Slug | Domain | Stateful? |
|---|---|---|---|
| 1 | `reliability`   | disparity   | no |
| 2 | `speckle`       | disparity   | no |
| — | *disparity → depth* (cal.) | — | — |
| 3 | `zclip`         | depth       | no |
| 4 | `edge`          | depth       | scratch buffers |
| 5 | `temporal_ema`  | depth       | prev frame |
| — | *depth → cloud* (cal.) | — | — |
| 6 | `bbox`          | point_cloud | no |
| 7 | `stat_outlier`  | point_cloud | no |

RPC and UI route by the slug.

**Mutating parameters:** address each filter by its slug.

```python
pipe.controls("filter:speckle").set_many({"enabled": True, "max_size": 80})   # clamped
pipe.controls("filter:temporal_ema").set("enabled", True)
pipe.controls("filter:temporal_ema").set("alpha", 0.7)                     # clamped
pipe.controls("filter:stat_outlier").set_many({"enabled": True, "std_ratio": 1.5})
```

`set` returns the value actually stored after coercion + clamping;
`set_many` the names not applied. Goes through the worker's command queue.

**Introspection** (drives the web viewer's UI panel without any
hardcoded control list):

```python
pipe.info().filters
# → (FilterInfo(slug="speckle", label="Speckle (disparity)", operates_on="disparity"),
#    ...)
pipe.controls("filter:speckle").list()
# → [Control(name="enabled", type="bool", default=False, value=True, ...),
#    Control(name="max_size", type="int", default=50, min=1, max=2000, step=1,
#            value=80, ...),
#    ...]
```

Each parameter descriptor carries a `type` — what its value is:
`int` / `float` / `bool`, or `enum` (one of `enum_values`, numbers or
strings). How a program shows it follows from the type.

**Reset semantics.** Every filter's `reset()` is called by the
pipeline on `replay.seek()`, a `controls("calibration")` change
(including `canvas_fit_mode`), `set_calibration()` /
`apply_correction()`, and on a
disable→enable flip. Stateless filters use the inherited no-op
default.

`zclip` vs the web viewer's render-side `min_depth` /
`max_depth`: zclip is **destructive** (zeroes pixels server-side,
before depth → cloud projection); render-side min/max only changes
colormap normalization and cloud render culling. Both useful,
distinct.

Writing your own filter is covered in
[A filter of your own](#a-filter-of-your-own).

### Seek (replay only)

```python
pipe.replay.seek(pts_us=10_000_000)                          # 10 s in
pipe.replay.seek(pts_us=pipe.source.duration_us // 2)          # half way
pipe.replay.seek(frame=120)                                    # the 121st frame
pipe.replay.step(+1)                                           # exactly one frame on (pause first)
```

`seek()` is **synchronous**. Internally it drains all in-flight
inference, flushes the output queue, resets all stateful filters,
then asks the source to seek. When it returns, the system is in a
clean state — no half-rendered frame from the old position will
appear.

Frame numbers reset to 0 after a seek; `pkt.pts_us` continues to
reflect microseconds since stream start (source-local) — when the driver
handled the frame, not when it was exposed: `pts_us` is the recording's
time scale. When a frame was exposed, on a host clock, is its `timing`
(below).

### Automatic exposure

On Linux, with a Varius, a Minima or a Clarity, the SDK runs the automatic exposure itself
(`auto_exposure` 3): it measures the frames the program decodes and writes the
exposure and the gain, so both are known for every frame (`pkt.timing.exposure_ns`,
`pkt.timing.gain`). Three ready sets, for `set_many`:

```python
from depz_camera_sdk import EXPOSURE_LOW_BLUR, EXPOSURE_LOW_LIGHT, EXPOSURE_LOW_NOISE

camera = pipe.controls("camera")
camera.set_many(EXPOSURE_LOW_BLUR)     # motion, robots, SLAM: short exposures, more gain
camera.set_many(EXPOSURE_LOW_NOISE)    # a camera that stands still: long exposures, less gain (default)
camera.set_many(EXPOSURE_LOW_LIGHT)    # the same in dark rooms: up to about 60 ms, fewer frames per second

camera.set("exposure_max_ms", 5)       # returns the step in force: 4.99
camera.set("exposure_lock", 1)         # keep the exposure and the gain as they are now
```

A set only writes these controls; change any of them afterwards:

- `exposure_min_ms`, `exposure_max_ms`: the exposures it may take. The camera
  has steps (halves and multiples of half a mains period; the control's
  `enum_values`), the value is rounded to one and read back as it is in force. 0:
  no limit, that is the longest that keeps the frame rate. When the picture
  stays dark at the largest gain, a maximum above the frame time (40, 50, 60 ms)
  brings more light at a lower frame rate, in the dark only; one shorter than half a mains period (10 ms at 50 Hz,
  8.3 ms at 60 Hz) can show bands under lamps. `EXPOSURE_LOW_BLUR` ends there.
- `gain_max`: the largest value of the `gain` control it may take. `gain` itself goes on to 130, but
  the light does not: a Varius and a Minima have their most at 62 (63 is half of it), a
  Clarity at 48. Keep to that with a manual gain too.
- `gain_min`: the smallest value of `gain` it may take, 0 for none. The same value as `gain_max` locks the
  gain: only the exposure follows the light. Its steps are up to a stop apart, so the picture is right to within
  half a step; at the longest exposure it gets dark, at the shortest bright, and the gain stays. A `gain_min` above
  `gain_max` is refused; `set_many({"gain_min": 20, "gain_max": 20})` writes both in the order that works.
- `exposure_priority`: 0 a longer exposure first, 1 more gain first.
- `exposure_lock`: 1 holds both.

For a fixed exposure switch it off: `set("auto_exposure", 1)` keeps the exposure
and the gain in force, then `set("exposure_ms", 5)` and `set("gain", 20)`.
`exposure_ms` is the real time; the camera's own `exposure` value is not one on
these cameras. While the automatic runs, both are refused.

After a change of the light the picture is right again in about 0.2 to 0.7 s at
30 fps (about 1.2 s from an almost black one), without swinging; in steady light nothing is written. When the source is
closed, the camera gets the settings back it was found with. So close it: after a program that was
killed, or a C or C++ one that ended without closing, the camera stays in manual exposure, for other
programs too, until the SDK opens it again on this computer. An Odin, and every camera on
Windows and macOS, keeps the automatic exposure in the camera: it has `auto_exposure`, `exposure` and `gain`, and none of these limits.

### Locked colours

`set("white_balance_auto", 0)` holds the colours as they are at that moment, 1 lets the
camera choose them again. A lock stays in the camera, also for the next start.

On a Varius, a Minima and a Clarity every stream starts in automatic and is locked
again after 90 frames, 3 s at 30 fps: with older firmware a lock from the start gave their right eye other
colours, and the SDK still does it this way. So the locked colours are those of the light at the last start, and in its first 90 frames the
picture may still change them, though the control reads 0 already. A program that is killed, or a camera
that is unplugged, in those frames leaves the camera in automatic: set the lock again.
Opening one of these cameras while another program uses it fails (`camera_busy`), but can still switch a lock of that
program off and on again for a moment. The SDK has no
colour temperature to set (`white_balance`) for these three: with older firmware one gave the two eyes different colours. The firmware that
SDK 0.9.6 needs gives both eyes the same, for programs that use the camera as a webcam, without this SDK; the SDK does not offer it yet. Windows always writes one with
the lock, so there the three have no `white_balance_auto` either: a camera found locked is put in automatic.
An Odin has both.

### Frame timing: when a frame was exposed

To line frames up with other sensors (IMU, a second camera) use
`pkt.timing` (also `RawFrame.timing`), a `FrameTiming`:

```python
t = pkt.timing
t.exposure_start_ns, t.exposure_end_ns   # first row's start, last row's end (host clock, ns)
t.exposure_ns, t.row_time_ns             # rolling shutter: from one sensor row to the next
t.timestamp_uncertainty_ns               # how far a row's readout time may be off
t.exposure_uncertainty_ns                # how far exposure_ns may be off
t.gain                                   # the gain control's value of this frame; None: not certain
t.clock_domain                           # "linux_monotonic" | "windows_qpc" | "macos_mach"
t.exposure_end_ns + t.utc_offset_ns      # ... in UTC
depz_camera_sdk.host_clock_ns()          # now, on the same host clock
```

On Linux the camera's own clock is read beside the stream (the UVC
metadata node, no root needed) and put on the host clock: tens of
microseconds (measured: frame times on a line within 36 µs rms, the USB
packet grid). On Windows and macOS it is read by command for some cameras
(below); every other frame is timed by its arrival, with milliseconds of uncertainty. Several constants are provisional until
the LED calibration (`contracts/camera-timing/timing.json`): the reported
uncertainty counts them. Compare with `host_clock_ns()`, never with
`time.monotonic_ns()` on Windows (15.6 ms steps on Python ≤ 3.12). The
exposure in force is followed from the exposure controls (written through
`camera_controls`, read back every `exposure_poll_s`, in force 2 to 4 frames
later, by the camera and the mode); a frame that may have the old value or the
new one has `gain` None and says so in `exposure_uncertainty_ns`. A Varius from firmware 6 on, a Varius V from 7, a Minima from 5 and a Clarity from 4 write
the exposure and the gain of each MJPG picture into the picture itself. The SDK takes them from there, on every system, in a
replay too, also when the camera's own automatic sets them. `exposure_uncertainty_ns` is then about 20 microseconds at
30 fps (from the controls: 190). For about 7 frames after a change, up to 16 after a start, the camera says "not known"; such a
frame, and one whose data is missing or damaged, is timed from the controls as before. Under auto exposure an Odin's control does not read back the
exposure: it comes from the camera's own frame records when it has them,
else from a frame period longer than the sensor's own, but only one the
camera clock measured. A frame timed by its arrival measures no period
(the gaps between arrivals are the host's jitter), so there the exposure
is unknown: `exposure_ns` is half the longest exposure that fits a frame,
`exposure_uncertainty_ns` the same. A recording keeps every frame's timing (its `frame_timing` track,
with the camera-clock record it was made from and the `TIMING_MODEL` tag
naming the constants used, so the frames can be timed again later).

The setting `camera_clock` switches the camera's clock on or off for the sources made after it:

```python
from dataclasses import replace
depz_camera_sdk.configure(replace(depz_camera_sdk.current_settings(), camera_clock=False))   # or DEPZ_CAMERA_CLOCK=off
```

`False`: every frame is timed by its arrival, and says so (`time_source` `"arrival"`, a larger
`timestamp_uncertainty_ns`). `None`, the default: on on Linux; on Windows on for a
Minima, a Varius and a Clarity, off for a Varius V; on macOS on for a Clarity, off for
a Varius and a Minima.

On a Mac about 80 % of a Clarity's frames have the camera's time at 30 fps.
The others are timed by their arrival and say so: those of the first seconds of a stream and a few after each change of the
exposure. While the clock is read, setting the exposure takes 4 ms as a rule, one time in twenty more than 7.5 ms, and the
longest took about 17 ms (without the clock 8). `camera_clock=False` turns it off.

On Windows the clock of a Varius, a Minima or a Clarity is read by command beside the stream, while
the camera delivers up to 40 frames a second (a 60 fps mode slowed down by a long exposure too): by default, for a Varius V only with `camera_clock=True` (`DEPZ_CAMERA_CLOCK=on`).
`time_source` of each frame says which clock was used: the first second or two of a stream (and some 4 seconds after a fast mode slows down), a frame that Windows hands
over a whole frame late, and about three seconds after a lost frame are timed by arrival. With a Varius so are some
frames after a change of exposure or gain, and many while a program changes them several times a second. If the camera
answers too late, the log says so once and frames are timed by their arrival until the stream is opened again. If it does not answer at all, reading or changing one of its settings
(exposure, gain) may wait up to 5 seconds, once: the program then reads no camera clock on that USB port again. After an
answer that is only very late (up to 2 seconds), such a wait can happen once each time the stream is opened.
The clock of a Varius V is off by default on Windows: its frames are timed by arrival.

### When a point of the picture was exposed

A rolling shutter gives every sensor row its own time: between the top and the bottom of a frame lie up to about
30 ms. A moving camera (SLAM, visual odometry) needs the time of each point. Ask the frame, with pixels of the
picture you hold:

```python
x, y = 320, 180
t = pkt.point_time_ns(x, y, picture="rectified")     # a pixel of rectified_left; numbers or arrays
t.start_ns, t.middle_ns, t.end_ns                    # host clock, ns; use the middle
t.valid                                              # False: no time (outside the picture or the lens circle)
pkt.point_time_ns(x, y, "right", picture="rectified")   # a pixel of rectified_right
pkt.point_time_ns(x, y, picture="raw")               # a pixel of pkt.left
pkt.point_time_ns(x, y, picture="depth")             # a pixel of depth, disparity or point_cloud
pkt.point_time_ns(x, y, "right", picture="depth")    # when the right eye saw that same point
```

`picture` has no default: the same pixel has another time in each. Scaling, the turned eyes of a Varius V, the
rectification with the correction in force, a region and the view window are taken from the frame. A point outside
the picture gets `valid` False; the others keep their times.

For SLAM with a depth map, give every point the camera's pose at its own time:

<!-- doc-check: skip — pose_at is the reader's own function -->
```python
import numpy as np

v, u = np.nonzero(pkt.depth > 0)
points = pkt.point_cloud[v, u]                       # stream "cloud"
times = pkt.point_time_ns(u, v, picture="depth")
good = times.valid
world = [pose_at(ns) @ p for ns, p in zip(times.middle_ns[good], points[good])]   # pose_at: yours, from an IMU for example
```

For a whole picture at once there are the offsets of its pixels from `timing.exposure_start_ns`, computed once and
the same array while the rectification and the camera mode stay:

```python
import numpy as np

offsets = pkt.point_time_offsets_ns(picture="rectified")                     # float32, H x W; NaN: no time
starts = pkt.timing.exposure_start_ns + offsets.astype(np.float64)           # float32 cannot hold a host time
```

`t.uncertainty_ns` says how far the times may be off; most of it is common to the whole frame, so differences
between points are much better, also when the frame is timed by its arrival.

### Pipeline-level controls

Mirroring the filter / inference / calibration scopes, the pipeline has
a small set of pipeline-wide runtime controls, the `pipeline` scope (the
ones of `PipelineConfig` set their starting values); the depth stage's
are in scope `stage:depth`:

```python
pc = pipe.controls("pipeline")
{c.name: c.value for c in pc.list()}
# → {"photo_mode": False, "output_drop_policy": "drop_oldest",
#    "replay_calibration_mode": "all"}     (a live camera)
{c.name: c.value for c in pipe.controls("stage:depth").list()}
# → {"disparity_offset_px": 0, "mono_eye": "left"}

pc.set("photo_mode", True)
pc.set("output_drop_policy", "block")
```

Built-ins:

- **`photo_mode`** (boolean) — bypass inference every frame; only
  run it on `pipe.request_photo()`. The resulting packet has
  `is_snapshot=True` and is what `pipe.wait_photo(timeout)` returns.
  Useful for capture stations where the live preview shouldn't burn
  GPU.
- **`output_drop_policy`** (enum: `drop_oldest` | `block`) — overflow
  behaviour of the output queue. `drop_oldest` for live UI
  (freshness > completeness), `block` for offline replay analysis
  (lossless). It starts as the config's value; when the config names
  none, as `block` on an `every_frame` replay and `drop_oldest` on a
  live camera and a `realtime` replay.
- **`replay_calibration_mode`** (enum: `all` | `exclude_controls` |
  `none`) — replay-only. Controls how recorded calibration patches
  apply during playback. `all` = honour every patch verbatim;
  `exclude_controls` = apply patches but preserve the user's current
  `rectify_alpha` / `canvas_fit_mode` / FoVs; `none` = ignore the
  history entirely.

The depth stage's (`stage:depth`):

- **`disparity_offset_px`** (integer, stereo only) — moves the range
  of disparities the model can measure towards near objects; see
  [Depth quality](#depth-quality-range-and-unreliable-pixels).
- **`mono_eye`** (enum: `left` | `right`) — the eye a monocular model
  sees on a stereo camera (`info().mono_eye_applies`).

The region of interest is not a control either — it has its own
`pipe.stage("depth").set_region()` ([Region of interest](#region-of-interest)).

Stream-graph gates (`raw` / `rectified` / `disparity` / `depth` /
`cloud`) are NOT on this list — their cascade semantics live in
`set_stream_enabled()`. The `PipelineConfig` fields `pipeline_depth`
and `max_output_queue` are also not here — they're allocation
parameters, fixed at start.

### Metrics

```python
m = pipe.metrics
print(f"camera {m.camera_fps:.1f} / inference {m.inference_fps:.1f} fps")
print(f"worker p50 {m.worker_loop_p50_us/1000:.1f} ms / "
      f"p95 {m.worker_loop_p95_us/1000:.1f} ms")
print(f"camera drops {m.camera_drops} (rate {m.camera_drops_per_s:.1f}/s), "
      f"output drops {m.output_drops} (rate {m.output_drops_per_s:.1f}/s)")
print(f"in flight: {m.inference_in_flight}")
```

`PipelineMetrics` is a frozen dataclass — cheap to snapshot from
any thread. Counters reset on `seek()`. Includes per-stage p50
breakdowns (`decode_p50_us`, `rectify_p50_us`, `inference_p50_us`,
`postprocess_p50_us`) so you can localise where time is going.

### Errors

Every failure is one exception, `DepzError`: `e.code` (an `ErrorCode`, also a string such as
`"camera_busy"`; `e.code.number` is its frozen integer, the C status), `e.message` (a short
English line for a log — not a text for people, and never parsed) and `e.details` (a dict of
the facts: a serial, a mode, a package, the engines on offer). A program words the failure for
its users by the code. No other exception type leaves a public call of the SDK or of
depz-camera-tools: a wrong argument is `invalid_argument`, an unknown name (a stage, a control,
a scope, a mode) `not_found`, a call that does not finish in time `timeout`; any other exception
is a bug (`contracts/sdk/error_cases.json` lists calls with bad inputs and the code each gives).

```python
from depz_camera_sdk import DepzError, ErrorCode

try:
    src = CameraSource(serial)
except DepzError as e:
    log.warning("camera: %s: %s %s", e.code, e.message, e.details)
    if e.code is ErrorCode.CAMERA_BUSY:
        ...                     # ask the user to close the other camera program
```

What each code means and what a program usually does about it (the list is
`contracts/errors.json`):

| Code | What happened | What a program can do |
| --- | --- | --- |
| `aborted` | cancelled on request (a stop, a progress callback) | nothing: not a fault |
| `download_failed` | a model download failed (`details.status`, size, hash) | retry when online |
| `legacy_camera` | the camera's firmware is too old (`details.firmware`, `details.min_firmware`) | [update the camera](#updating-the-cameras-firmware) |
| `invalid_serial` | not a valid DEPZ serial, or the wrong USB product id | contact DEPZ |
| `unrecognised_camera` | a DEPZ name or USB serial of no known form | contact DEPZ |
| `camera_not_found` | no DEPZ camera, or none with that serial | ask for the camera to be plugged in |
| `camera_busy` | the camera did not open: another program holds it, or USB is stuck | close the other program; replug |
| `camera_permission_denied` | the system refused access | Linux: the `video` group / udev rule; Windows: camera privacy setting; macOS: allow the program (the terminal, the app) in System Settings > Privacy & Security > Camera - the first open shows macOS's prompt and waits up to 30 s for an answer |
| `no_calibration` | no readable calibration | replug; contact DEPZ if it stays |
| `unsupported_scheme` / `unknown_camera_family` | newer than this SDK | update the SDK |
| `usb_bandwidth` | not enough USB bandwidth for the mode | one camera at a time, or each at a port of another USB controller without a hub (`details["shares_bus_with"]`: who is on the bus; Raspberry Pi 5: one in each of the two blue ports; Raspberry Pi 4: one camera only) |
| `no_frames` | an open stream delivers nothing (`Pipeline.last_error`; the pipeline reopens the camera once, then `get()` without a timeout raises it) | check the cable; stop and start (Windows: see also [USB power saving](#windows-usb-power-saving)) |
| `capture_stopped` | the stream stopped (unplugged, failed) | plug in again and start |
| `recording_needs_migration` | a recording of an older schema | `python -m depz_camera_tools.migrate` |
| `recording_unsupported` | a schema that is neither read nor migrated | — |
| `recalibration_deferred` | a correction could not be applied now | nothing: retried |
| `model_needs_stereo` | a stereo model on a one-eyed source | choose a monocular model |
| `model_not_offered` | the model (at this size) is not offered on the engine (`ModelSupport`) | another engine or size |
| `mode_not_offered` | a capture mode the SDK does not offer (`details.offered`) | one of `details.offered` |
| `calibration_malformed` / `calibration_web` | a calibration that does not follow its format / the calibration API | report it / retry online |
| `flash_device` / `firmware_image` / `flash_aborted` / `unsupported_platform` | firmware writing (depz-camera-tools) | see `details` |
| `unavailable` | not on this system: `details.package` not installed (`pip install "depz-camera-sdk[cpu]"`, `[openvino]`, `[cuda12-bundled]`, `[cuda13-bundled]`, `[dml]`, `[tensorrt12]`, `[tensorrt13]`; Jetson: JetPack's TensorRT libraries (`sudo apt install nvidia-jetpack`); Rockchip: `librknnrt.so` from the board's NPU support), `details.missing` CUDA libraries, an engine that fell back to the CPU | install what `details` names |
| `invalid_argument` / `not_found` / `io_error` / `timeout` | a wrong argument, a missing file or key, the OS refused, too slow | fix the call / retry |
| `invalid_state` | not allowed now (a pipeline started twice, a source read while a pipeline owns it) | fix the order of calls |
| `busy` | another job holds what is needed (a flash, an update) | retry when it ends |
| `not_implemented` | part of the interface, not carried out by this build yet (the native SDK while it is ported) | use a build that has it |
| `unsupported_version` | the program and the SDK library disagree on the interface (built for a newer API, or a C struct whose `struct_size` is too small) | build and run with the same SDK version |
| `end_of_stream` | a recording that does not loop has given its last frame (the C interface's code; in Python `grab()` / `get()` give `None` with `at_eof` set, iterating stops) | seek or step back, or open it again; with `loop` it never ends |
| `engine_build_failed` | an engine could not build or compile the model for this GPU (a TensorRT plan; `details`: `gpu`, `sm`, `precision`, `cause`, and `suggestion` after an fp16 build) | use the engine in `details["suggestion"]` (`tensorrt-fp32`), else `onnx-cuda` |
| `invalid_data` | a file or record the call reads is not in its format (an acceptance file, a `.cameramodel`, a JSON file of the wrong shape) | fix or replace the file |
| `calibration_failed` | a calibration or correction could not be computed (too few usable board views, the cameras never see the board together, a correction larger than a camera can drift); nothing changed | capture more and more varied views, or check the reference distances |
| `engine_wrong_device` | the engine's runtime would run the model, or part of it, on another device than the engine's (ONNX Runtime nodes on the CPU, DirectML on the software adapter, OpenVINO compiled for another device, an RKNN layer on the board's CPU); nothing runs, nothing falls back. `details` say what would have run where (`actual`, `cpu_nodes`, `cpu_ops`) | choose another engine (`describe_engines()`), or the CPU engine knowingly; with no engine named it is raised too (the SDK does not go on to the next engine) |
| `engine_stalled` | an engine has not finished a run for `engine_stall_after_s` (30 s) or 20 times its measured run time, whichever is longer (a GPU driver hang, a device that stopped answering): the pipeline ends (`Pipeline.last_error`, `is_running` False); an OpenVINO engine also fails the run itself and every later one | stop the pipeline and start a new one (it builds a new engine); if it comes back, update the GPU driver or run on another device |
| `engine_out_of_memory` | the device has too little free memory for the model at this input size: the engine could not be made, or a run failed for want of memory. No other engine or size is taken | choose a smaller input size or a lighter model, or free the device's memory; an engine that was made may run again |
| `engine_device_lost` | the device under an engine failed during a run or while it was made (a DirectML device removed or reset, a CUDA illegal address); the engine is dead and every later run of it fails the same | make a new engine (`build_inference` again) when you choose to, on the same device or another |
| `internal` | a bug | report it with the log |

The SDK logs under `depz_camera_sdk.<module>` (`logging`; nothing is configured at import —
`enable_default_logging()` or `configure_logging()` for a console and a session log file).
Hot paths are throttled: a failure that repeats every frame is logged once, then summarised
every 10 s.

---

## Extending the SDK

Every extension point follows the same shape: subclass a base,
declare yourself, register (or append to a chain) — the pipeline,
RPC layer, and web UI pick the new piece up without further wiring.

### Running your own stereo / mono depth model

Two situations, one decision point — does your `.onnx` match the
preprocess/postprocess contract of an architecture the SDK already
ships?

**Same architecture (a fine-tune / re-export).** No subclassing:
construct the shipped inference class around your file and hand it to
a pipeline — see [Bring your own .onnx file](#bring-your-own-onnx-file).

**New architecture.** Subclass one of the two neural bases —
`NeuralStereoInferenceBase` (two eyes in, **disparity** out) or
`NeuralMonoInferenceBase` (left eye in, **depth** out; inherits the
`depth_scale` / `depth_offset` affine controls). The bases already do
the usual pre- and post-processing, driven by class attributes:

- `BLOB_MEAN` / `BLOB_SCALE` — input normalisation,
  `(RGB - mean) * scale` per channel. The default feeds raw RGB in
  [0, 255] (for exports that normalise inside the graph); set both to
  `IMAGENET_BLOB_MEAN` / `IMAGENET_BLOB_SCALE` for ImageNet-normalised
  input.
- `OUTPUT_CHANNEL` — for a `(1, C, H, W)` output, which channel is the
  map (default `None`: the output squeezes to one 2-D map).
- `INPUT_SIZE` — `(H, W)` to pin an export with dynamic dimensions.
- `OUTPUT_NAME` — which output to read on a multi-head model.

So a network with a standard interface is a class with no methods:

```python
from depz_camera_sdk import Pipeline, PipelineConfig, Stream
from depz_camera_sdk_depth import (
    IMAGENET_BLOB_MEAN, IMAGENET_BLOB_SCALE, DepthStage, NeuralStereoInferenceBase,
)
from depz_camera_sdk_inference.engines import make_engine


class MyStereoNet(NeuralStereoInferenceBase):
    SLUG = "my-stereo-net"
    BLOB_MEAN = IMAGENET_BLOB_MEAN
    BLOB_SCALE = IMAGENET_BLOB_SCALE


inf = MyStereoNet(engine=make_engine("onnx-cpu", "/abs/path/to/my-model.onnx"))

with Pipeline(src, [DepthStage(inf)], PipelineConfig(streams={Stream.DEPTH, Stream.CLOUD})) as pipe:
    pkt = pipe.get(timeout=10.0)
    print(pkt.depth.shape, pkt.point_cloud.shape)
```

The depth stage takes the instance as-is — rectification onto the
model's input canvas, disparity → depth → point-cloud projection,
filters, recording, and the web-viewer wiring all come for free.
Override a method only where the network really differs:

- `preprocess(canvas_l, canvas_r)` — BGR uint8 canvases → tuple of
  NCHW float32 blobs, in the order the model declares its inputs
  (`self._to_blob(canvas)` applies the class recipe to one canvas).
  Mono networks receive `canvas_r=None`.
- `postprocess(raw_output, canvas_layout)` — raw engine output → 2-D
  float32 map of the canvas's valid region
  (`self._extract_map(raw_output, canvas_layout)` does the squeeze /
  channel pick / cast / crop). Stereo returns disparity in canvas
  pixels; mono returns depth.

Registering in the catalog is only needed if you also want the model
listed / downloadable via `build_inference`: decorate the class with
`@register_inference("slug")` (from `depz_camera_sdk_inference`) (which sets `SLUG`) and declare its
variants in a `_variants()` classmethod, one `InferenceVariant` each
(a single ONNX file: `files_to_download=(ModelFile(slug=..., filename="model.onnx", ...),)`).
A direct instance like above skips that entirely.

### Custom sources

Both built-ins extend `FrameSource`. To plug in your own (e.g. a
network stream): inherit `FrameSource`, implement
`open()` / `grab()` / `close()` plus the relevant capability
properties. Defaults already cover most things — sane no-ops for
`add_fanout`, `camera_controls`, `seek_relative_us`, etc. If your bytes
are MJPG, YUYV or NV12, the default `decode_to_bgr` works. `grab()` returns
`None` when there is nothing right now and raises when the source can
never deliver again. Give each frame a `pts_us` later than the last one's. A recording writes a frame of the same
time 1 ms after the last one; an earlier one it takes as a jump back in time, marks a pause there and moves the
later frames on. On Windows stamp with
`time.perf_counter()`: `time.monotonic()` up to Python 3.12 may repeat a value for 16 ms. A source with its own capture thread returns
`True` from `add_fanout(cb)` and calls `cb` for every frame; otherwise
the pipeline feeds the recorder itself.

### A filter of your own

The filters inside the depth stage are the SDK's: a program switches and sets them by their slug
(`pipe.controls("filter:<slug>").set(...)`) and cannot add one. Your own runs on the frames you
take: subclass `DisparityFilter`, `DepthFilter` or `PointCloudFilter`
(`depz_camera_sdk_depth.filters`), set `SLUG`, declare the controls as class attributes (the first
one is `enabled`), implement `apply()` and call it on the frame's array:

```python
import numpy as np
from depz_camera_sdk import BoolControl, FloatControl
from depz_camera_sdk_depth.filters import DepthFilter

class FarCut(DepthFilter):
    """Depth beyond the limit is no measurement."""
    SLUG = "far_cut"
    enabled = BoolControl(default=True, label="Enable")
    limit_m = FloatControl(default=4.0, min=0.5, max=20.0, step=0.1, label="Limit, m")

    def apply(self, frame):
        if not self.enabled:              # each control is a read-only property
            return frame
        return np.where(frame > self.limit_m, 0.0, frame)

far_cut = FarCut()
far_cut.control_set("limit_m", 3.0)       # checked against min, max and step
depth = far_cut.apply(packet.depth)
```

### Lens models are the SDK's own

The lens models (`LensModel`, `contracts/calibration/lens_models.json`)
are not an extension point: a new one is a change of the SDK (a
`Calibration` subclass in `depz_camera_sdk/calibration/` with its
`_POLYMORPHIC_NAME`, `_LENS_MODEL`, controls and rectification, a value of
`LensModel` and a row of the contract).

---

## Appendix

### The camera's name and calibration

The pipeline takes a built source, nothing else: `CameraSource(find_camera(serial))`
(or `find_camera()` for the first usable camera; `CameraSource(cam, cam.mode(slug))`
for another mode), `MkvSource(path)` for a recording, or a `FrameSource`
of your own. A calibration of your own goes in with
`pipeline.set_calibration(calibration)`.

A camera's identity is read from the camera itself: its USB name is
`DEPZ <Model> <serial>-<F>-<N>-<V>-<crc>` (model, serial, firmware
version, calibration number, record format number and a crc —
`DEPZ Varius RRX6L1PSJ4-3-1-81-ec99`), and its USB serial number is that
name's third word. The model is the one the serial's prefix names.

Where the calibration is depends on its record format V:

| V | Calibration | Where |
| --- | --- | --- |
| 0 | none | — |
| 51, 81 | OpenCV-5 / OpenCV-8 as CBOR, the numbers exactly as given (the default) | the camera's flash record |
| 5, 8 | OpenCV-5 / OpenCV-8 packed (24 bits a number) | a word in the name itself, after the crc |
| 30 | mrcal splined model | the flash record; this SDK does not use it (`unsupported_scheme`) |

Every calibration is also on depz.ai under the serial and the calibration
number. It is taken from the first source that gives the camera's crc; one
that does not is not the camera's and is not used:

1. the name's word,
2. the camera's flash record,
3. the copy this computer kept of source 4 or 5 (`calibrations/` in the data folder;
   `calibration_cache=False` keeps none),
4. the camera's first frames, for a camera that sends its calibration in them (a Varius from firmware 8 on, a Varius V from 7 on, a Clarity from 2 on, a Minima from 5 on),
5. the website, for a camera without source 4.

For source 4 the camera is opened for a moment while it is looked up, 4 s at most; when another program has it, the error is `camera_busy`.

`CameraInfo.calibration_source` says which one it was. Where the flash record cannot be read, the first look at a
camera makes one request to depz.ai; the next ones find the copy. The website is asked for at most
`calibration_web_timeout_s` (2 s, for the name lookup, the connection and the answer of all cameras of one
`find_camera` or `scan_cameras` together).

#### Without the website

```python
from dataclasses import replace
from depz_camera_sdk import configure, current_settings

configure(replace(current_settings(), calibration_web=False))   # or DEPZ_CALIBRATION_WEB=off
```

Nothing is then read from the website or sent to it, neither calibrations nor corrections. Where no other source
gives the calibration, `no_calibration` says so. `DEPZ_CALIBRATION_WEB_URL` names another server,
`DEPZ_CALIBRATION_WEB_TIMEOUT_S` another limit. `DEPZ_CALIBRATION_API` of the versions before 0.8 is gone: when it is set,
the SDK refuses to start (`invalid_argument`) and names these.

A device the SDK does not open says why (a `DepzError`; its `code`):

| Code | The device |
| --- | --- |
| `legacy_camera` | has old firmware (a name `DEPZ <Model> v<version> <serial>`, or a number F below the first its model is used from): [update it](#updating-the-cameras-firmware) |
| `unrecognised_camera` | has any other DEPZ name or USB serial number: no update helps |
| `invalid_serial` | is a camera of the scheme whose serial is not a valid DEPZ serial, or whose USB product id is not the one of its serial's variant |
| `no_calibration` | has no calibration (number 0), or none that gives its crc could be read; `details["tried"]` lists every source that was tried, and `details["reason"]` is `first_frames_damaged` when the camera sends its calibration in its first frames and they did not arrive whole, `first_frames_missing` when none came at all: open it again |

### Updating the camera's firmware

A camera model is used from a certain firmware number on; an older camera is refused (`legacy_camera`) until it is
updated. SDK 0.7.3 needs firmware 4 on a DEPZ Varius (it brings 60 frames per second at 1280×720 and 90 at
640×360 per eye), 3 on a Varius V, 3 on a Minima (the same rates) and 1 on a Clarity. SDK 0.7.5 needs firmware 5 on a Varius V: it brings
60 frames per second at 1280×720 per eye there too. SDK 0.8.1 needs firmware 8 on a Varius and 7 on a Varius V: the camera sends its
calibration in the first pictures (a Varius with firmware 8 leaves no line in the pictures between), and a web page in Firefox on Linux gets both eyes. SDK 0.8.2 needs firmware 2 on a Clarity: it sends its
calibration in the first pictures too. SDK 0.9.6 needs firmware 12 on a Varius, 13 on a Varius V, 5 on a Minima and 4 on a Clarity: the camera
gives live video on an iPhone, gives both eyes the same colours when another program sets the white balance by hand (the SDK has no such control, [Locked colours](#locked-colours)), and no longer has the 4:3 sizes (640×480 and others, which the SDK never offered); a Clarity also has 640×360 per eye, at up to 30 frames per second. Its firmware names 60 there too, which the SDK does not offer: the right eye's picture can be wrong after a start, so do not choose it in a program that uses the camera without the SDK. SDK 0.9.9 needs firmware 28 on a Varius, 29 on a Varius V and 5 on a Clarity: on an iPhone these cameras no longer miss the beginning of a picture after near darkness. SDK 0.9.10 needs firmware 6 on a Minima, for the same. Recordings made with an older firmware still
play. A camera that cannot be updated now goes on working with SDK 0.7.2, which opens the older firmware.

One update takes about half a minute. It keeps the camera's serial, calibration and correction; picture settings saved
in the camera (exposure, white balance ...) return to their defaults. A backup of the camera is stored on the computer
first. **Do not unplug the camera and do not switch the computer off while it runs.**

**In a DEPZ Camera program (Viewer or SLAM)** on Linux, Windows or macOS: plug the camera in, open the program and take **Update**.

**Without such a program** - a board without a screen, a server, a script (Python 3.10 or newer; the package has wheels for
Linux x86_64 and ARM64, Windows and macOS):

<!-- doc-check: skip — writes a camera's firmware -->
```bash
pip install -U depz-camera-tools
python -m depz_camera_tools.update_firmware            # one camera attached
python -m depz_camera_tools.update_firmware SERIAL     # a certain one
```

Stop every program that uses the camera first. Run the command on the computer itself, not in a Docker container: the camera
leaves the USB bus and comes back during the update. On Linux the user needs access to `/dev/video*`, as for reading
frames (over SSH: the group `video`). The command shows what the camera runs and asks before it writes; for a
script add `--yes`. Without a terminal and without `--yes` it writes nothing. Its exit status:

| Status | Meaning |
| --- | --- |
| 0 | the camera runs the current firmware: updated now, or nothing to update |
| 1 | the update failed; the text says what to do with the camera |
| 2 | wrong command line |
| 3 | not confirmed; nothing was written |
| 4 | not possible (no such camera, several and none named, in use, no update for it); nothing was written |

If an update was interrupted, leave the camera plugged in and run `python -m depz_camera_tools.update_firmware --restore`
on the same computer: it puts the previous firmware back from the backup.

**Android**: this command does not run there. The DEPZ Camera Viewer app and the DEPZ Camera SLAM app (both version 0.9.9 or later) update a camera; or plug the camera
into a computer once and update it there.

### Calibration wire format

Single canonical shape — what `Calibration.to_json()` writes and `Calibration.from_json()`
reads (`contracts/calibration/sdk_json.md`, schema `sdk_json.schema.json`), what gets embedded
in MKV recordings (there inside a camera record, as below):

<!-- doc-check: skip — abridged example, the distortion values elided as ... -->
```json
{
  "calibration": {
    "rectify_alpha": 0.0,
    "canvas_fit_mode": "letterbox",
    "cameras": [
      {
        "role": "left",
        "camera_index": 0,
        "model": {
          "polymorphic_name": "LENSMODEL_OPENCV8",
          "ptr_wrapper": {
            "data": {
              "parameters": {
                "f": 760.1, "ar": 1.0, "cx": 640, "cy": 360,
                "k1": ..., "k2": ..., "k3": ..., "k4": ...,
                "k5": ..., "k6": ..., "p1": ..., "p2": ...
              },
              "CameraModelCRT": { "CameraModelBase": {
                "imageSize": { "width": 1280, "height": 720 } } }
            },
            "valid": 1
          }
        },
        "transform": {
          "rotation":    { "rx": 0, "ry": 0, "rz": 0 },
          "translation": { "x":  0, "y":  0, "z":  0 }
        }
      },
      { "role": "right", "camera_index": 1,
        "model": { /* polymorphic_name omitted by cereal tag-once */ },
        "transform": { /* right cam pose in left frame */ } }
    ]
  }
}
```

Top-level is the camera record (`serial_number`, `sku` — the model
key, `model_name` siblings); the calibration itself is the object under
`calibration` (`Calibration.from_json` takes that object, not the
record), dispatched purely on `cameras[i].model.polymorphic_name`.

The `kb4` (fisheye) model uses the same shape with
`polymorphic_name = "LENSMODEL_OPENCV_FISHEYE"`, four distortion
coefficients (`k1..k4`, no `p1`/`p2`/`k5`/`k6`), and the SDK param
`canvas_fit_mode` without `rectify_alpha`; what part of its field the
pipeline shows is the view window (`pipeline.controls("view")`), not a
calibration setting.

---

## Common pitfalls

### Buffer aliasing

`Calibration.disparity_to_depth()` and `depth_to_point_cloud()`
intentionally **do** return fresh arrays — `FramePacket`s sit in the
output queue and aliasing them would corrupt earlier frames.

### Calibration scale mismatch

If you record at 2560×720 SBS but calibration was at 1280×360 SBS,
the pipeline auto-rescales (uniform 2× / 0.5× factor; `Calibration.rescaled`
does the same for your own use). Non-uniform
mismatch (e.g. 1280×480 vs 1280×360) **fails** at `start()`.
Re-calibrate at the target resolution.

### Stream-disable refused

You can't disable a stream that something else depends on. The
pipeline won't silently let your `cloud` consumer break because
someone unset `disparity`. Disable downstream first, or pass
`cascade=True` if you really mean it.

### YUYV is bigger

YUYV at 2560×720@30 is ~110 MB/s on the wire. The recorder writes it
as rawvideo (no compression). MJPG at the same resolution is ~15
MB/s. Pick YUYV when you need bit-exact pixels (calibration capture,
low-light sensor characterization); MJPG for ordinary recording.

### Seek + paused replay

When the source is paused, `seek()` still emits exactly **one**
frame so the UI can preview the new position. After that the
pipeline goes back to idle until you resume.

---

## Class reference

The full public API — every class, method, and field in the
`__all__` of `depz_camera_sdk`, `depz_camera_sdk_inference` and
`depz_camera_sdk_depth` — lives in [`api.md`](api.md), generated from
the source docstrings (the single source of truth, so it never drifts
from the code). Regenerate with `make docs`.

The conceptual sections above cover *how* the pieces fit together; the
API reference covers the *exact* signatures, fields, and defaults.
