<!-- SPDX-License-Identifier: Apache-2.0 -->
# Install the SDK for iPhone and iPad

You need a Mac with Xcode 16 or newer.

1. Download `DepzCameraSdk-ios-<version>.zip` from the
   [release](https://github.com/depz-ai/depz-camera-sdk/releases/latest) and unpack it. You get the folder `DepzCameraSdk`, a Swift package.
2. In Xcode choose **File > Add Package Dependencies... > Add Local...** and take the folder.
3. Add the library `DepzCameraSdk` to your app's target.
4. Give the reason for the camera in the target's **Info**: `NSCameraUsageDescription` ("Privacy - Camera Usage Description").
   iPadOS ends an app that opens a camera without it.

The package holds the native libraries for a device and for the simulator (arm64), with ONNX Runtime, the engine of the depth models.
Nothing else is installed on the device. A depth model is downloaded at its first use.

In a package of your own:

<!-- doc-check: skip — a fragment of an app's Package.swift (a SwiftPM manifest), not SDK code -->
```swift
// Package.swift
platforms: [.iOS(.v17)],
dependencies: [.package(path: "../DepzCameraSdk")],
targets: [.target(name: "MyFeature", dependencies: ["DepzCameraSdk"])]
```

## The simulator

The simulator has no camera. Recordings play there, with depth, so most of an app can be written without a device.
