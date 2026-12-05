// SPDX-License-Identifier: Apache-2.0
// Replays a recording through the depth pipeline and prints each frame's median depth.
//   swift run ReplayDepth <recording.mkv> [model] [variant] [engine]
// model / variant: a catalog model ("sgbm", "360x640" by default; "lightstereo",
// "s-sceneflow-opt-256x512" with engine "onnx-cpu" needs the cpu engine pack: depz engines
// install cpu). Offline: no calibration web, recalibration off.
import DepzCameraSdk
import Foundation

let args = CommandLine.arguments
guard args.count >= 2 else {
    print("usage: ReplayDepth <recording.mkv> [model] [variant] [engine]")
    exit(2)
}
let model = args.count > 2 ? args[2] : "sgbm"
let variant = args.count > 3 ? args[3] : "360x640"
let engine = args.count > 4 ? args[4] : nil

// docs:begin settings
configure(Settings(calibrationWeb: "", correctionStore: false, recalibration: .off))
// docs:end settings
do throws(DepzError) {
    // docs:begin replay
    let inference = try buildInference(model, variant, engine: engine)
    let source = try MkvSource(args[1], replayMode: .everyFrame, pacePlayback: false)
    let pipeline = try Pipeline(source: source, stages: [DepthStage(inference)],
                                config: PipelineConfig(streams: [.depth], outputDropPolicy: .block, noFramesAfterS: nil))
    try pipeline.start()
    let info = try inference.info()
    print("model \(info.model) \(info.variant) on \(info.engine.isEmpty ? "the CPU" : info.engine)")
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
