<!-- SPDX-License-Identifier: Apache-2.0 -->
<!-- GENERATED from scripts/docs/intro.md and Examples/. Do not edit. -->
# Swift SDK

`DepzCameraSdk` is the DEPZ camera SDK for Swift: a binding over the native SDK's C libraries
(`libdepz`, `libdepz_inference`, `libdepz_depth`), whose headers the Swift compiler reads
directly. It turns a DEPZ stereo or mono camera, or an MKV recording of one, into
frame-numbered packets of raw and rectified eyes, disparity, metric depth and a point cloud.
Its names follow the Python SDK's, in Swift's style.

| | |
|---|---|
| Platforms | macOS 15.0 (Sequoia) or newer on Apple Silicon (arm64): the minimum. iOS and iPadOS 17: [their own pages](ios/intro.md) |
| Swift | 6.0 or newer (Swift 6 language mode) |
| Licence | the Swift sources are Apache-2.0; the native libraries in the package's binary targets are under the DEPZ Camera Software License Agreement (EULA) |

## Install

After the release, add the package with SwiftPM: the SDK's public repository is the package, and
its release tags are the package's versions.

<!-- doc-check: skip — a fragment of the app's Package.swift (a SwiftPM manifest), not SDK code -->
```swift
// Package.swift
dependencies: [
    .package(url: "https://github.com/depz-ai/depz-camera-sdk.git", from: "0.8.0"),
],
targets: [
    .executableTarget(name: "MyApp", dependencies: [
        .product(name: "DepzCameraSdk", package: "depz-camera-sdk"),
    ]),
]
```

The package's native libraries for macOS arm64 are binary targets: xcframeworks attached to the
release, which SwiftPM downloads and checks by their checksums. There is nothing else to install. Neural models on the CPU also need the ONNX Runtime
engine pack, installed once per machine with `depz engines install cpu` (the `depz` command of
the native SDK archive or of the Python package).

## A first look

The attached cameras, with their capture modes:

```swift
for status in try scanCameras() {
    print(status.serial, status.name, status.state)
    if let code = status.code { print("  not usable: \(code.name): \(code.meaning)") }
    guard let camera = status.camera else { continue }
    print("  \(camera.cameraFamily), \(camera.isStereo ? "stereo" : "mono"), \(try camera.baseCalibration())")
    for mode in try camera.modes() {
        print("  \(mode.isDefault ? "*" : " ") \(mode.slug)  eye \(mode.eyeWidth)x\(mode.eyeHeight)")
    }
}
```

## Next

- [Guide](guide.md): a camera's depth, a recording, errors, lifetimes and threads.
- [API reference](api.md): every public type and member with its documentation.
- Each camera family: its models, capture modes and controls (`<family>/introduction.md`).
