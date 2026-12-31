// SPDX-License-Identifier: Apache-2.0
// What the SDK's own optional packages (DepzCameraSdkSlam) need of the native handles. Not for
// programs: it changes without notice.

import CDepz

@_spi(DepzModule) public enum ModuleSupport {
    /// Nothing for DEPZ_OK, else the thread's last error.
    public static func check(_ status: Int32) throws(DepzError) { try DepzCameraSdk.check(status) }

    /// The handle of a source; valid while the source is.
    public static func handle(_ source: FrameSource) -> OpaquePointer { source.source.raw }

    /// The handle of a calibration; valid while the calibration is.
    public static func handle(_ calibration: Calibration) -> OpaquePointer { calibration.raw }

    /// The handle of a frame; valid while the frame is.
    public static func handle(_ frame: RawFrame) -> OpaquePointer { frame.frame.raw }

    /// The source whose grab gave the frame, to compare; nil: none.
    public static func grabbedFrom(_ frame: RawFrame) -> OpaquePointer? { frame.grabbedFrom }

    /// The text of a struct's `char name[N]`.
    public static func fixedString<T>(_ tuple: T) -> String { DepzCameraSdk.fixedString(tuple) }

    /// A grayscale picture.
    public static func grayImage(width: Int32, height: Int32, pixels: [UInt8]) -> GrayImage {
        GrayImage(width: width, height: height, pixels: pixels)
    }
}
