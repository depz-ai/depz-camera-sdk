// SPDX-License-Identifier: Apache-2.0
// Lists the attached DEPZ cameras, what each can be used for, and the usable ones' capture
// modes; with --open, also opens the first usable camera and prints the depth of a few frames
// (SGBM). Reads only: it writes nothing to a camera. tools/run_tests.sh runs it (without --open)
// only on a Mac with no camera at all.
//   swift run ListCameras [--open]     (also from a package that depends on this one)
import DepzCameraSdk
import Foundation

do throws(DepzError) {
    print("DEPZ camera SDK \(version())")
    // docs:begin scan
    for status in try scanCameras() {
        print(status.serial, status.name, status.state)
        if let code = status.code { print("  not usable: \(code.name): \(code.meaning)") }
        guard let camera = status.camera else { continue }
        print("  \(camera.cameraFamily), \(camera.isStereo ? "stereo" : "mono"), \(try camera.baseCalibration())")
        for mode in try camera.modes() {
            print("  \(mode.isDefault ? "*" : " ") \(mode.slug)  eye \(mode.eyeWidth)x\(mode.eyeHeight)")
        }
    }
    // docs:end scan
    if CommandLine.arguments.contains("--open") {
        // docs:begin camera
        let model = try buildInference("sgbm", "360x640")
        let pipeline = try Pipeline(source: CameraSource(findCamera()), stages: [DepthStage(model)],
                                    config: PipelineConfig(streams: [.depth]))
        try pipeline.start()
        for _ in 0..<10 {
            guard let frame = try pipeline.get(timeout: .seconds(5)), let depth = try frame.depth() else { break }
            let metres = (depth.floats() ?? []).filter { $0 > 0 }.sorted()   // 0 = no depth
            print("frame \(frame.frameNumber): median \(metres.isEmpty ? 0 : metres[metres.count / 2]) m")
        }
        try pipeline.stop()
        // docs:end camera
    }
} catch {
    print("error: \(error)")
    exit(1)
}
