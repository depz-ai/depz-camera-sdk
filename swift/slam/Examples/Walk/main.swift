// SPDX-License-Identifier: Apache-2.0
// Follows a camera, or runs a recording through SLAM, and saves the map.
//   swift run Walk [recording.mkv | -] [save.map] [go-on-in.map]      "-" or nothing: the attached camera, until Enter
import DepzCameraSdk
import DepzCameraSdkSlam
import Foundation

func tell(_ slam: SlamSession) throws(DepzError) {
    let s = try slam.status()
    let m = s.cameraFromWorld
    let at = (0..<3).map { k in     // the camera in the world
        String(format: "%7.2f", -(m[k] * m[3] + m[4 + k] * m[7] + m[8 + k] * m[11]))
    }
    print("\(s.state)  x \(at[0])  y \(at[1])  z \(at[2]) m   \(s.pathCount) poses, \(s.mapPointsCount) map points, "
        + "\(s.framesSkipped) frames skipped")
}

func argument(_ k: Int) -> String? {
    CommandLine.arguments.count > k && CommandLine.arguments[k] != "-" ? CommandLine.arguments[k] : nil
}

do throws(DepzError) {
    let source: FrameSource
    if let recording = argument(1) {
        source = try MkvSource(recording, replayMode: .everyFrame)
    } else {
        source = try CameraSource(findCamera())
    }
    let slam = try SlamSession(source, mapPath: argument(3))
    try source.open()
    if source.isLive {
        let enter = DispatchSemaphore(value: 0)
        Thread.detachNewThread {
            _ = readLine()
            enter.signal()
        }
        while enter.wait(timeout: .now() + 0.5) == .timedOut, try slam.status().state != .failed { try tell(slam) }
    } else {
        while let raw = try source.grab() { try slam.feed(raw) }
    }
    try slam.stop()
    if let error = slam.error { throw error }
    try tell(slam)
    if let map = argument(2) { try slam.saveMap(map) }
} catch {
    FileHandle.standardError.write(Data("\(error.code.name): \(error.message)\n".utf8))
    exit(1)
}
