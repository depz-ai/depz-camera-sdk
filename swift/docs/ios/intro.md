<!-- SPDX-License-Identifier: Apache-2.0 -->
# SDK for iPhone and iPad

`DepzCameraSdk` is the DEPZ camera SDK in Swift for an app on an iPad or iPhone. It gives the straightened pictures of both eyes, the
disparity, the depth in metres and a point cloud, from a camera or from a recording. The depth is computed on the device.

| | |
|---|---|
| System | iOS 17 and iPadOS 17 or newer |
| Tools | Xcode 16 or newer, Swift 6 |
| Camera on an iPad | an iPad with USB-C: the camera's USB cable goes into the iPad |
| Camera on an iPhone | an iPhone with USB-C and a DEPZ Varius from firmware 12 on, a Varius V from 13, a Minima from 5 or a Clarity from 4: both eyes at 640x360, 30 pictures a second (fewer in the dark) |
| Recordings | iPad and iPhone: the `.mkv` files of the DEPZ viewer and of every DEPZ SDK |
| Depth runs on | the GPU and the Neural Engine through Core ML, or the processor |
| Licence | the Swift sources: Apache-2.0; the native libraries: the DEPZ Camera Software License Agreement |

**A camera at an iPhone** needs firmware that can send its pictures over USB MIDI 2.0, because iOS gives an app no USB video on an
iPhone. The SDK opens such a camera like any other ([example](examples.md)); with the other cameras an iPhone plays recordings only.
A browser on an iPhone cannot open a DEPZ camera either.

## A first program

```swift
import DepzCameraSdk
import Foundation

func readDepth() async throws {
    guard await requestCameraAccess() else { return }            // the system asks the person once
    let thread = Thread {
        do {
            let model = try buildInference("lite-any-stereo", "v2-s-320x192")
            let pipeline = try Pipeline(source: CameraSource(findCamera()), stages: [DepthStage(model)],
                                        config: PipelineConfig(streams: [.rectified, .depth]))
            try pipeline.start()
            while let frame = try pipeline.get(timeout: .seconds(5)) {
                guard let depth = try frame.depth(), let metres = depth.floats() else { continue }
                print(metres[metres.count / 2 + Int(depth.width) / 2], "m in the middle")   // 0: not measured
            }
            try pipeline.stop()
        } catch {
            print(error)
        }
    }
    thread.start()
}
```

## How far it was tried

- On an iPad Pro 11-inch with M5 (iPadOS 27.2.1): depth from USB video with both eyes at 2560x720, 60 frames per second, with the model
  Fast and without a lost frame. A board that plays a recorded camera took the camera's place. A real camera on an iPad
  has not been tried yet.
- Live video from a camera on an iPhone 17: a Minima and a Clarity, with depth from the model Fast. A Varius and a Varius V have not been
  tried at an iPhone yet: a Linux computer took the phone's place. An older iPhone has not been tried either.
  When the phone does not read for a moment, or while exposure or gain is being changed, some pictures are lost; the stream goes on by itself.
  On a warm iPhone 17 the model Fast gives about 18 to 24 depth pictures a second of the camera's 30. Rarely, a picture with very much
  detail right after near darkness may stop the video until the app is started again; seen only in a simulation of the camera.
- On an iPhone 17 (iOS 27.2.1): depth from a recording with the model Fast (320x192), 12.5 ms from one frame to the next at the median.
- On the same iPad the model Balanced (640x384) takes 16 ms a frame on the Neural Engine, and 42 ms on the GPU.
- On the iPhone 17 the same model on the Neural Engine keeps up with 30 pictures a second for 10 minutes and stays cool
  (24 ms a picture); on the GPU it reaches 12 a second. Measured with stored pictures, without a camera.

Measured in December 2026.

## Next

- [Install](install.md): the package, the app's Info.plist.
- [Guide](guide.md): cameras, threads, models, calibration, errors.
- [Examples](examples.md): a small app to build and run.
