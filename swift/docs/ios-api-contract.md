<!-- SPDX-License-Identifier: Apache-2.0 -->
# DepzCameraSdk on iPhone and iPad

What an app gets from the Swift package on iOS and iPadOS 17 or later. A camera there is an ordinary `CameraInfo`, and the
same code runs on both links, USB video and MIDI 2.0:

```swift
import DepzCameraSdk

guard await requestCameraAccess() else { ... }          // USB video only; MIDI needs no permission
for await _ in cameraChanges() {                        // the first element at once, then at every plug / unplug
    let cameras = try scanCameras()                     // may wait for the website for seconds: never on the main thread
}
let camera = try findCamera(serial)
let source = try CameraSource(camera, modeSlug: camera.mode()?.slug)
let model  = try buildInference("lite-any-stereo", "v2-s-320x192")   // the engine: the best for this device
let pipe   = try Pipeline(source: source, stages: [DepthStage(model)],
                          config: PipelineConfig(streams: [.rectified, .depth]))
try pipe.start()
while running { if let f = try pipe.get(timeout: .milliseconds(500)) { ... } }   // a thread of your own
try pipe.stop()
```

| Part | Notes |
|---|---|
| `scanCameras`, `findCamera`, `listCameras`, `CameraInfo`, `CaptureMode` | `CameraStatus.state` / `.code` say why a camera cannot be used (no calibration without network: `.unusable` + code) |
| `CameraSource`, `MkvSource`, `Pipeline`, `FramePacket`, `ImageView` | see `docs/api.md`; `Pipeline` has one consumer thread, is not `Sendable` |
| `pipe.recording.start(path)`, `.stop()`, `.captureStill(path)` | .mkv; the path is in your sandbox (Documents, to share it) |
| `MkvSource(path)`, `pipe.replay` (pause, seek, step) | |
| `pipe.controls(.camera)`, `.pipeline`, `.inference`, `.filter(slug)` | draw what `all()` lists, never a fixed set: which camera controls exist depends on the link |
| `AttachedCamera.link: CameraLink` (`.usbVideo`, `.midi`) | the link the camera is on |
| `requestCameraAccess() async -> Bool` | asks once; true when granted |
| `cameraChanges() -> AsyncStream<Void>` | ends when the task is cancelled |
| `ImageView.cgImage() -> CGImage?` | colour images only (BGR8, RGB8); copies |
| `ImageView.pixelBuffer() -> CVPixelBuffer?` | BGRA or 32-bit float, IOSurface backed, for Metal and `AVSampleBufferDisplayLayer`; copies |

## The two links

| | USB video (iPad with USB-C, iPadOS 17+) | MIDI 2.0 (iPhone and iPad; a camera whose firmware has it) |
|---|---|---|
| Modes | the family's modes the system offers | one: 1280x360, MJPG, about 25 pictures a second |
| Permission | camera | none |
| Controls | what iPadOS gives for an external camera | `auto_exposure`, `exposure`, `gain`, where the firmware takes them |
| Calibration | from the camera's name when it is packed there and the system gives the whole name, else by serial from the website | the same |
| Stored correction in the camera | not reachable (no vendor requests on iOS) | not reachable |

The calibration is looked for in this order: the camera's name; the camera's memory (iOS does not let an app read it); the
device's own copy; the camera's first pictures (for cameras that will send it there); the website. The copy is kept in
`Library/Application Support/depz/calibrations` for a camera whose name says which calibration it has, and is checked against that name at every
read; a camera calibrated again has another name, and its old copy is dropped. `CameraInfo.calibrationSource` is `.cache`
then; `Settings.calibrationCache = false` keeps and reads none. A correction the camera cannot take is kept on the device too
(`Settings.correctionLocalCopy`), in `corrections` beside it. Neither is in the cache folder, which the system may empty.

`Settings.calibrationWeb = false` (default true) switches the website off: nothing is read from it or sent to it.
`calibrationWebURL` is its address (an empty one is an error, not a switch); `calibrationWebTimeout` (2 s) is the longest
one request may take, all of it.

A camera that sends its calibration in its first pictures: those carry a strip and are given to nobody, not to the
pipeline, not to a recording. `SourceStats.framesSkippedAtStart` counts them.

A write of a MIDI control takes the app's audio session for about a second (other apps' sound stops for that time) and
gives it back with the category, mode and options the app had, but **not active**: an app that needs it active, for
picture in picture for example, calls `setActive(true)` again. The camera keeps the setting itself. When the camera's
microphone is not the input, the write is an error, never "ok".

Frame time: `frame.timing()` gives the time and its uncertainty; on iOS it is the arrival or the system's stamp, never the camera's own clock unless `timing` says so.

## Errors to expect

One type, `DepzError`. After start `pipe.lastError()`:

- `captureStopped`: unplugged, or **the app left the screen** (iOS stops both links; about 10 s after leaving the screen
  the app is suspended, with picture in picture it goes on). Stop the pipeline when the app is
  suspended, make a new one at `.active`.
- `cameraPermissionDenied`: send the person to Settings.
- `unavailable`: an engine that cannot run on the asked device. Nothing is replaced silently: offer another engine yourself.
- `downloadFailed`: the calibration or the model needs the network. `isModelCached(slug, variant)` says before the start whether
  the model needs it: true when any engine the start would try has its file on the device.

## Info.plist

`NSCameraUsageDescription` (USB video). `NSMicrophoneUsageDescription`: the gain way uses the audio session's input
gain; no permission is asked and nothing is recorded, the key only guards against a crash if iOS asks after all.
Minimum iOS 17.0.

## Without a device

- `MkvSource` with a bundled recording: works in the simulator.
- Stand-in camera (listed by `scanCameras`, live, with controls): before the first SDK call
  `setenv("DEPZ_TEST_STAND_IN_CAMERA", "<file.json>", 1)`; the file `{"recording": "clip.mkv"}` is enough.
- On macOS the same Swift API builds and runs.
