// SPDX-License-Identifier: Apache-2.0
// Lists the attached DEPZ cameras, what each can be used for, and the usable ones' capture
// modes; with --open, also opens the first usable camera and prints the depth of a few frames
// (SGBM; on a camera of one eye, an Odin, the catalog's mono model). Reads only: it writes nothing to a camera. tools/run_tests.sh runs it (without --open)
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
        // docs:end camera
    }
} catch {
    print("error: \(error)")
    exit(1)
}
