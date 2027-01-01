<!-- SPDX-License-Identifier: Apache-2.0 -->
# SDK for iPhone and iPad: example

[github.com/depz-ai/depz-camera-examples, folder `ios`](https://github.com/depz-ai/depz-camera-examples/tree/main/ios) is a small
SwiftUI app. It shows the left eye, the depth map and the distance in the middle, from a camera on an iPad or from the sample recording in the
repository. The recording plays in the simulator too.

1. Clone the repository.
2. Put the folder `DepzCameraSdk` of the [release](install.md) into `ios/`, beside `DepthExample.xcodeproj`.
3. Open `DepthExample.xcodeproj` in Xcode, choose your team under **Signing & Capabilities**, choose a device or a simulator, and run.
4. Tap **Sample recording**. On an iPad with a camera, tap **Camera**.

`DepthReader.swift` holds everything that uses the SDK: one thread that opens the source, reads the frames and stops, and turns the depth into
colours. `DepthExampleApp.swift` is the screen.

## Live from a camera at an iPhone

A DEPZ camera whose firmware can send its pictures to an iPhone is opened like any other. The start takes about 3 seconds: the camera
changes from a webcam to a device an iPhone lets apps read. When the app leaves the screen the camera is a webcam again and the
pipeline ends, so make a new one when the app is back.

```swift
import DepzCameraSdk
import Foundation

final class LiveCamera: @unchecked Sendable {
    private let lock = NSLock()
    private var wanted = false, running = false
    private var on: Bool { lock.withLock { wanted } }

    /// Call it with true when the scene is .active and with false when it is .background.
    func run(_ on: Bool) {
        let start = lock.withLock { () -> Bool in
            wanted = on
            defer { running = running || on }
            return on && !running
        }
        if start { Thread { self.loop() }.start() }
    }

    private func loop() {
        while lock.withLock({ running = wanted; return running }) {
            do { try pictures() } catch { print(error) }        // unplugged, a call, the app left: once more
            Thread.sleep(forTimeInterval: 1)
        }
    }

    private func pictures() throws {
        let pipeline = try Pipeline(source: CameraSource(findCamera()), config: PipelineConfig(streams: [.rectified]))
        try pipeline.start()
        while on {
            guard let frame = try pipeline.get(timeout: .milliseconds(500)) else {
                if let e = try pipeline.lastError() { throw DepzError(e.code, e.message) }
                continue
            }
            if let left = try frame.rectifiedLeft() { print(frame.frameNumber, left.width, left.height) }
        }
        try pipeline.stop()                                      // 3 s later the camera is a webcam again
    }
}
```

The person is asked for no permission, and no sound is recorded. The SDK uses the app's audio session while the pictures run, so the app
cannot play sound then. The entries of the Info.plist are in [Install](install.md).
