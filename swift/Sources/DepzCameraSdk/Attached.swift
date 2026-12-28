// SPDX-License-Identifier: Apache-2.0
//
// What an app needs around the cameras: the person's permission, and word of a camera that comes or goes.
#if canImport(AVFoundation)
import AVFoundation
#endif

/// The way a camera's pictures reach this device.
public enum CameraLink: Sendable, Equatable, Hashable {
    /// The system's video capture of a USB camera (on an iPad: one with USB-C).
    case usbVideo
    /// USB MIDI 2.0 (iPhone and iPad, a camera with the firmware for it): one mode, no permission needed.
    case midi
}

extension AttachedCamera {
    /// The way its pictures come.
    public var link: CameraLink { osId.hasPrefix("midi:") ? .midi : .usbVideo }
}

#if canImport(AVFoundation)
/// Whether this app may use a USB camera; asks the person the first time. A camera of ``CameraLink/midi``
/// needs no permission. The app's Info.plist names the reason (NSCameraUsageDescription), or the system ends the app.
public func requestCameraAccess() async -> Bool {
    await AVCaptureDevice.requestAccess(for: .video)
}
#endif

/// An element at once, then one whenever a camera came or went (looked for once a second, nothing is opened).
/// Ends when the task that reads it is cancelled.
public func cameraChanges() -> AsyncStream<Void> {
    AsyncStream(bufferingPolicy: .bufferingNewest(1)) { continuation in
        let task = Task.detached(priority: .utility) {
            var known: [AttachedCamera]?
            while !Task.isCancelled {
                if let now = try? listCameras(), now != known {
                    known = now
                    continuation.yield()
                } else if known == nil {  // the first element comes whatever the listing says
                    known = []
                    continuation.yield()
                }
                try? await Task.sleep(for: .seconds(1))
            }
            continuation.finish()
        }
        continuation.onTermination = { _ in task.cancel() }
    }
}
