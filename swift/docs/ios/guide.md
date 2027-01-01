<!-- SPDX-License-Identifier: Apache-2.0 -->
# SDK for iPhone and iPad: guide

Every type and function: [API reference of the Swift SDK](https://github.com/depz-ai/depz-camera-sdk/blob/main/swift/docs/api.md).

## A camera on an iPad

```swift
import DepzCameraSdk

func watchCameras() async {
    guard await requestCameraAccess() else { return }     // false: send the person to Settings
    for await _ in cameraChanges() {                      // at once, then whenever a camera comes or goes
        let found = await Task.detached { try? scanCameras() }.value ?? []
        for status in found { print(status.serial, status.name, status.state) }
    }
}
```

`scanCameras()` and `findCamera()` may wait for the network, up to 2 seconds. Never call them on the main thread.
`CameraStatus.state` and `.code` say why a camera cannot be used.

A camera with an old firmware is refused (`legacyCamera`). Update it once in a DEPZ Camera program (Viewer or SLAM) on a computer or in the Android app; an iPad or iPhone cannot do it.

## Threads

- A `Pipeline` has one reader and stays on one thread. Make it, read it and stop it on a `Thread` of your own, not on the main thread.
- `FramePacket`, `ImageView`, `CameraInfo` and `Inference` may be handed to other threads.
- `ImageView.cgImage()` gives a colour picture for the screen. `ImageView.pixelBuffer()` gives a colour or depth picture for Metal. Both copy.
  `floats()` gives the depth in metres, row after row.

## When the app leaves the screen

iOS stops the camera of an app that is not in front, and it refuses the GPU to it. Stop the pipeline when the scene goes to the background, and make
a new one when it is active again. A pipeline that was not stopped ends with `captureStopped`; `pipeline.lastError()` tells it.

## Models

| Model | Call | |
|---|---|---|
| Fast | `buildInference("lite-any-stereo", "v2-s-320x192")` | for every device |
| Balanced | `buildInference("lite-any-stereo-m", "v2-m-640x384")` | finer; on the iPad Pro with M5 and on the iPhone 17 (`iPhone18,3`) it takes the Neural Engine by itself, on other devices the GPU |

Without an engine's name the SDK takes the first that fits the device. `engine:` names one, and then no other is taken:

| Engine | Runs on |
|---|---|
| `onnx-coreml` | the GPU, in full precision |
| `onnx-coreml-npu` | the Neural Engine, in half precision: Lite Any Stereo M up to 960x544, Lite Any Stereo S up to 480x288. The disparity differs by 0.1 to 0.3 px on average |
| `onnx-cpu` | the processor |

A few small operations run on the processor with both Core ML engines. `isModelCached(_:_:)` says before a start whether the model is on the
device already; `prepareModel(_:_:)` downloads it and makes its engine ahead, on the app's first screen, and tells how far it is:
[the first start](../first-start.md#in-an-app-on-a-mac-an-iphone-or-an-ipad).

## A recording

```swift
import DepzCameraSdk

func play(_ path: String) throws {
    let model = try buildInference("lite-any-stereo", "v2-s-320x192")
    let pipeline = try Pipeline(source: MkvSource(path, loop: true), stages: [DepthStage(model)],
                                config: PipelineConfig(streams: [.rectified, .depth]))
    try pipeline.start()
    while let frame = try pipeline.get(timeout: .seconds(2)) { print(frame.ptsUs) }
    try pipeline.stop()
}
```

`pipeline.recording.start(path)` records a camera into a new `.mkv`. The path must be in the app's own folders, for example Documents.

## Calibration

The SDK looks for a camera's calibration in this order: the camera's name; the copy on this device; on an iPad the camera's first
pictures; depz.ai, by the camera's serial. iOS lets
no app read the camera's memory. So the first start with a camera may need the network, and later starts do not.

| Setting | Default | |
|---|---|---|
| `calibrationWeb` | `true` | `false`: nothing is read from depz.ai or sent to it |
| `calibrationWebURL` | `https://depz.ai` | another address. An empty one is an error, not a switch |
| `calibrationWebTimeout` | 2 | the longest one request may take, in seconds |
| `calibrationCache` | `true` | `false`: no copy of a calibration is kept on the device or read |
| `correctionLocalCopy` | `true` | `false`: no copy of a correction is kept on the device or read |

```swift
import DepzCameraSdk

configure(Settings(calibrationWeb: false))     // before the first other call of the SDK
```

A recalibration's correction cannot be written into a camera from iOS. It is kept on the device and on depz.ai, and the newer one is used.

## Errors

Every call throws one type, `DepzError`, with a `code`, a `message` for a log and `details`.

| Code | What to do |
|---|---|
| `cameraPermissionDenied` | send the person to Settings |
| `cameraNotFound` | ask for the camera to be plugged in |
| `noCalibration` | connect the device to the network once |
| `captureStopped` | the cable was pulled, or the app left the screen: start again |
| `unavailable` | the named engine does not run on this device: choose another |
| `downloadFailed` | the model needs the network at its first use |
