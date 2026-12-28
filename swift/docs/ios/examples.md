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
