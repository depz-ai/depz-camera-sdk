// SPDX-License-Identifier: Apache-2.0
// Replays a recording through the depth pipeline and prints each frame's median depth.
//   swift run ReplayDepth <recording.mkv> [model] [variant] [engine]
// model / variant: a catalog model ("lightstereo", "s-sceneflow-opt-256x512" with engine
// "onnx-cpu" needs the cpu engine pack: depz engines install cpu). None (or ""): one for the
// recording's eyes - two eyes "sgbm" "360x640", one eye (an Odin's) the catalog's mono model
// (defaultModel(mono: true)): a stereo model refuses one eye. Prints the model first. Offline:
// no calibration web, recalibration off.
import DepzCameraSdk
import Foundation

// docs:begin command-line
let args = CommandLine.arguments
// docs:end command-line
guard args.count >= 2 else {
    print("usage: ReplayDepth <recording.mkv> [model] [variant] [engine]")
    exit(2)
}
// docs:begin arguments
// ReplayDepth <recording.mkv> [model] [variant] [engine]
func arg(_ i: Int) -> String? { args.count > i && !args[i].isEmpty ? args[i] : nil }
let engine = arg(4)
// docs:end arguments

// docs:begin settings
configure(Settings(calibrationWeb: false, correctionStore: false, recalibration: .off))
// docs:end settings
do throws(DepzError) {
    // docs:begin replay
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
    // docs:end replay
    print("\(frames) frames")
} catch {
    print("error: \(error)")
    exit(1)
}
