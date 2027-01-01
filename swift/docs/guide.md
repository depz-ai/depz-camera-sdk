<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- GENERATED from scripts/docs/guide.md and Examples/. Do not edit. -->
# Swift SDK: guide

The code on this page is cut from the package's examples (`Examples/ListCameras`,
`Examples/ReplayDepth`), which its tests build, and run with a recording.

## Depth from a camera

Open the first usable camera, run the classical matcher SGBM on it, and read the depth of a few
frames:

```swift
let source = try CameraSource(findCamera())
// the model for its eyes (open it to know them): a stereo model refuses one eye
var (family, variant) = ("sgbm", "360x640")
if !(try source.open().isStereo), let mono = try defaultModel(mono: true) { (family, variant) = (mono.family, mono.variant) }
print("model \(family) \(variant) on -")
let model = try buildInference(family, variant)
let pipeline = try Pipeline(source: source, stages: [DepthStage(model)],
                            config: PipelineConfig(streams: [.depth]))
try pipeline.start()
for _ in 0..<10 {
    guard let frame = try pipeline.get(timeout: .seconds(5)), let depth = try frame.depth() else { break }
    let metres = (depth.floats() ?? []).filter { $0 > 0 }.sorted()   // 0 = no depth
    print("frame \(frame.frameNumber): median \(metres.isEmpty ? 0 : metres[metres.count / 2]) m")
}
try pipeline.stop()
```

`sgbm` needs no download and no engine. A neural model, such as
`buildInference("lightstereo", "s-sceneflow-opt-256x512", engine: "onnx-cpu")`, is downloaded on
first use (`downloadModel` fetches it ahead) and runs on an engine whose runtime is installed
once per machine (`depz engines install cpu` for ONNX Runtime on the CPU).

## Depth from a recording

A recording replays through the same pipeline: every frame (`.everyFrame`), as fast as the
pipeline takes them (`pacePlayback: false`). The settings first, so that nothing reaches the
web and nothing recalibrates:

```swift
configure(Settings(calibrationWeb: false, correctionStore: false, recalibration: .off))
```

```swift
let args = CommandLine.arguments
// ReplayDepth <recording.mkv> [model] [variant] [engine]
func arg(_ i: Int) -> String? { args.count > i && !args[i].isEmpty ? args[i] : nil }
let engine = arg(4)
let source = try MkvSource(args[1], replayMode: .everyFrame, pacePlayback: false)
// no model given: one for the recording's eyes (open it to know them; the pipeline keeps it open)
var model = arg(2), variant = arg(3)
if model == nil, !(try source.open().isStereo) {
    guard let mono = try defaultModel(mono: true) else { throw DepzError(.notFound, "no mono model in the catalog: give a model") }
    model = mono.family
    variant = variant ?? mono.variant
}
let (family, size) = (model ?? "sgbm", variant ?? "360x640")
print("model \(family) \(size) on \(engine ?? "-")")
let inference = try buildInference(family, size, engine: engine)
let pipeline = try Pipeline(source: source, stages: [DepthStage(inference)],
                            config: PipelineConfig(streams: [.depth], outputDropPolicy: .block, noFramesAfterS: nil))
try pipeline.start()
var frames = 0
while let frame = try pipeline.get() {
    guard let depth = try frame.depth() else { continue }
    let values = (depth.floats() ?? []).filter { $0.isFinite && $0 > 0 }.sorted()
    let median = values.isEmpty ? "none" : String(values[values.count / 2])
    print("frame \(frame.sourceFrameIdx ?? -1) pts \(frame.ptsUs) us: \(depth.width)x\(depth.height), median depth \(median) m")
    frames += 1
}
if let problem = try pipeline.lastError() { print("stopped: \(problem.code.name): \(problem.message)") }
try pipeline.stop()
```

`pipeline.replay` pauses, seeks (by frame or by time) and steps a recording;
`pipeline.recording` records any source, the camera's own bytes, into a new MKV file that
replays like any other.

## The first start

A model is downloaded and its engine made the first time it is used; in a terminal the SDK shows a line meanwhile.
Your own display, preparing ahead, cancelling, and an app's first screen: [the first start](first-start.md).

## Errors

Every call throws one type, `DepzError`, with typed throws (`throws(DepzError)`), so a `catch`
gets a `DepzError`: its `code` (an `ErrorCode`, the frozen codes of the SDK: its raw value is
the C status), a short English `message` for logs, and `details` (a JSON object: a serial, a
path, ...). Switch on the code:

```swift
do throws(DepzError) {
    let source = try MkvSource("missing.mkv")
    try source.open()
} catch {
    if error.code == .notFound { print("no such file:", error.details["path"] ?? "") }
}
```

A value the SDK refuses (a region outside the frame, a pipeline option out of range) is
refused when the pipeline is made, with `invalid_argument` and the same message as the Python
SDK's.

## Lifetimes and threads

- Every native object is a class that releases its handle when it goes; they may go in any
  order (a pipeline keeps its source and stages alive).
- A frame's images are `ImageView`s over the native frame, with no copy: `withUnsafeBytes`
  reads them in place, `bytes()`, `floats()` and `row(_:)` copy them. An `ImageView` keeps its
  frame alive.
- `Calibration`, `CameraInfo`, `Inference`, `FramePacket`, `RawFrame` and `ImageView` are
  `Sendable`: the C ABI allows any thread on them and they never change. A `Pipeline` and a
  source have one consumer and are not `Sendable`.

## Settings

`configure(Settings(...))` puts settings in force for what is made from then on; the defaults
come from the `DEPZ_*` variables of the environment (`Settings.fromEnv()`): the cache
folder of models, the calibration website (`calibrationWeb: false`: never ask it; `calibrationWebURL` another address, `calibrationWebTimeout` the seconds one request may take), whether the correction
is read from and written to the camera, and what recalibration does.
