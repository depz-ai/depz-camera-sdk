// SPDX-License-Identifier: Apache-2.0
// The first start with a line of the program's own: the model's download, its engine, the camera, the first picture.
//   swift run FirstStart [recording.mkv] [model] [variant] [engine] [sdk]
// Without a recording (or with ""): the first camera. sdk: the SDK's own line instead of this program's (only in a
// terminal; DEPZ_PROGRESS=json for programs). Ctrl+C cancels, with sdk it ends the program: either way a download goes on from
// there the next time.
import DepzCameraSdk
import Foundation

// docs:begin show
/// One line for a person: what the start is at.
func line(_ e: ProgressEvent) -> String {
    func mb(_ bytes: Int64) -> String { String(format: "%.1f", Double(bytes) / 1e6) }
    let time = "\(Int(e.elapsed)) s"
    switch e.step {
    case .camera: return "opening the camera \(e.name)"
    case .download where e.detail == .checking: return "\(e.name): checking"
    case .download:
        guard let done = e.done, let total = e.total else { return "\(e.name): connecting" }
        return "\(e.name): \(mb(done)) of \(mb(total)) MB"
    case .prepare where e.detail == .building: return "\(e.name): building, once, \(time)"
    case .prepare: return "\(e.name): preparing the model, \(time)"
    case .picture: return "waiting for the first picture, \(time)"
    case .engines: return "engine files: \(e.name)"
    case .unknown: return e.name   // a later library's
    }
}
// docs:end show

// docs:begin interrupt
nonisolated(unsafe) var interrupted: sig_atomic_t = 0
// docs:end interrupt

func arg(_ i: Int) -> String? { CommandLine.arguments.count > i && !CommandLine.arguments[i].isEmpty ? CommandLine.arguments[i] : nil }
let (model, variant, engine) = (arg(2) ?? "lite-any-stereo", arg(3) ?? "v2-s-320x192", arg(4))
do throws(DepzError) {
    if arg(5) != "sdk" {
        // docs:begin handler
        // Ctrl+C: the handler only notes it, the next event (within a second) cancels the call
        signal(SIGINT) { _ in interrupted = 1 }
        // docs:end handler
        // docs:begin set
        try setProgress { e in
            let end = e.state == .end || e.state == .stopped ? "\n" : ""
            FileHandle.standardError.write(Data("\r\(line(e).padding(toLength: 70, withPad: " ", startingAt: 0))\(end)".utf8))
            return interrupted == 0   // false cancels: the call throws aborted
        }
        // docs:end set
    }
    let source: FrameSource
    if let recording = arg(1) {
        source = try MkvSource(recording, replayMode: .everyFrame, pacePlayback: false)
    } else {
        source = try CameraSource(findCamera())
    }
    // docs:begin start
    try prepareModel(model, variant, engine: engine)   // ahead of the start: an installer, a first screen
    let inference = try buildInference(model, variant, engine: engine)
    let pipeline = try Pipeline(source: source, stages: [DepthStage(inference)])
    try pipeline.start()
    let frame = try pipeline.get(timeout: .seconds(60))
    // docs:end start
    print("first picture: frame \(frame?.frameNumber ?? -1)")
    try pipeline.stop()
} catch {
    print("\n\(error.code.name): \(error.message)")
    exit(error.code == .aborted ? 130 : 1)
}
