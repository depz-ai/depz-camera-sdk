// SPDX-License-Identifier: Apache-2.0
// Frames: pulled, reference counted, read in place (Python: FramePacket, RawFrame, FrameTiming,
// InferenceRoi).

import CDepz

/// An owned reference of a depz_frame (released by depz_frame_release). Frames are never
/// written again once handed out (c_api.md section 4): shared freely between threads.
final class FrameRef: @unchecked Sendable {
    let raw: OpaquePointer

    init(owning raw: OpaquePointer?) throws(DepzError) {
        guard let raw else { throw DepzError(.internal, "depz_frame: a NULL handle with DEPZ_OK") }
        self.raw = raw
    }

    deinit { depz_frame_release(raw) }

    func info() throws(DepzError) -> depz_frame_info_t {
        var i = depz_frame_info_t()
        i.struct_size = UInt32(MemoryLayout<depz_frame_info_t>.size)
        try check(depz_frame_info(raw, &i))
        return i
    }
}

/// The pixel format of an image.
public enum PixelFormat: Sendable, Equatable, Hashable {
    /// 3 x UInt8.
    case bgr8
    /// 1 x Float.
    case f32
    /// 3 x Float.
    case xyzF32

    init?(native f: depz_pixel_format) {
        switch Int(f) {
        case Int(DEPZ_PIX_BGR8): self = .bgr8
        case Int(DEPZ_PIX_F32): self = .f32
        case Int(DEPZ_PIX_XYZ_F32): self = .xyzF32
        default: return nil
        }
    }

    /// Bytes per pixel.
    public var bytesPerPixel: Int {
        switch self {
        case .bgr8: return 3
        case .f32: return 4
        case .xyzF32: return 12
        }
    }

    /// Values per pixel.
    public var channels: Int { self == .f32 ? 1 : 3 }
}

/// The images of a frame.
public enum ImageKind: Sendable, Equatable, Hashable, CaseIterable {
    /// A grabbed frame decoded (side by side for stereo).
    case raw
    case left
    case right
    case rectifiedLeft
    case rectifiedRight
    /// Canvas pixels, Float; valid above 0.1 px.
    case disparity
    /// Metres, Float; 0 = no depth.
    case depth
    /// Metres, XYZ Float.
    case pointCloud

    var native: depz_image_kind {
        switch self {
        case .raw: return depz_image_kind(DEPZ_IMAGE_RAW)
        case .left: return depz_image_kind(DEPZ_IMAGE_LEFT)
        case .right: return depz_image_kind(DEPZ_IMAGE_RIGHT)
        case .rectifiedLeft: return depz_image_kind(DEPZ_IMAGE_RECTIFIED_LEFT)
        case .rectifiedRight: return depz_image_kind(DEPZ_IMAGE_RECTIFIED_RIGHT)
        case .disparity: return depz_image_kind(DEPZ_IMAGE_DISPARITY)
        case .depth: return depz_image_kind(DEPZ_IMAGE_DEPTH)
        case .pointCloud: return depz_image_kind(DEPZ_IMAGE_POINT_CLOUD)
        }
    }
}

/// An image of a frame, read in place: it keeps its frame alive, and its bytes are never
/// written again.
public struct ImageView: @unchecked Sendable {
    /// Pixels.
    public let width: Int32
    /// Rows.
    public let height: Int32
    /// Bytes from one row to the next.
    public let strideBytes: Int32
    /// The pixel format.
    public let format: PixelFormat
    private let frame: FrameRef
    private let data: UnsafeRawPointer

    fileprivate init(width: Int32, height: Int32, strideBytes: Int32, format: PixelFormat, frame: FrameRef,
                     data: UnsafeRawPointer) {
        self.width = width
        self.height = height
        self.strideBytes = strideBytes
        self.format = format
        self.frame = frame
        self.data = data
    }

    /// All rows with their stride (height x strideBytes bytes), valid inside body.
    public func withUnsafeBytes<R, E: Error>(_ body: (UnsafeRawBufferPointer) throws(E) -> R) throws(E) -> R {
        let r = try body(UnsafeRawBufferPointer(start: data, count: Int(height) * Int(strideBytes)))
        withExtendedLifetime(frame) {}
        return r
    }

    /// Row y's pixels (width x bytesPerPixel bytes), copied.
    public func row(_ y: Int) -> [UInt8] {
        precondition(y >= 0 && y < Int(height), "row \(y) of \(height)")
        let start = data + y * Int(strideBytes)
        let r = Array(UnsafeRawBufferPointer(start: start, count: Int(width) * format.bytesPerPixel))
        withExtendedLifetime(frame) {}
        return r
    }

    /// The pixels without the stride's padding, row after row.
    public func bytes() -> [UInt8] {
        let rowBytes = Int(width) * format.bytesPerPixel
        var out = [UInt8]()
        out.reserveCapacity(rowBytes * Int(height))
        for y in 0..<Int(height) {
            out.append(contentsOf: UnsafeRawBufferPointer(start: data + y * Int(strideBytes), count: rowBytes))
        }
        withExtendedLifetime(frame) {}
        return out
    }

    /// The values of a Float image (f32, xyzF32), row after row; nil for bgr8.
    public func floats() -> [Float]? {
        guard format != .bgr8 else { return nil }
        let perRow = Int(width) * format.channels
        var out = [Float]()
        out.reserveCapacity(perRow * Int(height))
        for y in 0..<Int(height) {
            let row = UnsafeRawBufferPointer(start: data + y * Int(strideBytes), count: perRow * 4)
            for k in 0..<perRow { out.append(row.loadUnaligned(fromByteOffset: k * 4, as: Float.self)) }
        }
        withExtendedLifetime(frame) {}
        return out
    }
}

func image(of frame: FrameRef, _ kind: ImageKind) throws(DepzError) -> ImageView? {
    var img = depz_image_t()
    img.struct_size = UInt32(MemoryLayout<depz_image_t>.size)
    let st = depz_frame_image(frame.raw, kind.native, &img)
    if st == ErrorCode.unavailable.rawValue { return nil }
    try check(st)
    guard let format = PixelFormat(native: img.format), let data = img.data, img.height > 0, img.stride_bytes > 0 else {
        return nil
    }
    return ImageView(width: img.width, height: img.height, strideBytes: img.stride_bytes, format: format,
                     frame: frame, data: data)
}

/// Region of the rectified frame the model runs on (Python: InferenceRoi).
public struct InferenceRoi: Sendable, Equatable {
    /// Fractions of the rectified frame.
    public let x: Double
    /// Top, a fraction of the frame's height.
    public let y: Double
    /// Width, a fraction of the frame's width.
    public let w: Double
    /// Height, a fraction of the frame's height.
    public let h: Double
    /// Width of the whole frame at the model's scale, px.
    public let frameWidth: Int32

    /// A region; the native SDK refuses one the reference refuses (not finite, w or h not above 0,
    /// outside the frame, frameWidth below 32) when a pipeline is made with it: `invalid_argument`
    /// with the reference's message.
    public init(x: Double, y: Double, w: Double, h: Double, frameWidth: Int32) {
        self.init(unchecked: x, y, w, h, frameWidth)
    }

    /// A region the library reports (a frame's): taken as it is.
    init(unchecked x: Double, _ y: Double, _ w: Double, _ h: Double, _ frameWidth: Int32) {
        self.x = x
        self.y = y
        self.w = w
        self.h = h
        self.frameWidth = frameWidth
    }
}

/// When the frame's rows were exposed, on the host clock, ns (Python: FrameTiming).
public struct FrameTiming: Sendable, Equatable {
    /// Start of the first row's exposure.
    public let exposureStartNs: Int64
    /// End of the last row's exposure (its readout).
    public let exposureEndNs: Int64
    /// (start + end) / 2.
    public let midExposureNs: Int64
    /// One row's exposure time.
    public let exposureNs: Int64
    /// From one row's start to the next.
    public let rowTimeNs: Int64
    /// How far the times may be off.
    public let timestampUncertaintyNs: Int64
    /// How far the exposure may be off.
    public let exposureUncertaintyNs: Int64
    /// UTC (Unix epoch ns) = host time + this, when known.
    public let utcOffsetNs: Int64?
    /// Rows per eye of the captured frame; 0 when not known.
    public let rows: Int32

    static func of(_ f: FrameRef) throws(DepzError) -> FrameTiming? {
        var t = depz_frame_timing_t()
        t.struct_size = UInt32(MemoryLayout<depz_frame_timing_t>.size)
        let st = depz_frame_timing(f.raw, &t)
        if st == ErrorCode.unavailable.rawValue { return nil }
        try check(st)
        return FrameTiming(exposureStartNs: t.exposure_start_ns, exposureEndNs: t.exposure_end_ns,
                           midExposureNs: t.mid_exposure_ns, exposureNs: t.exposure_ns, rowTimeNs: t.row_time_ns,
                           timestampUncertaintyNs: t.timestamp_uncertainty_ns,
                           exposureUncertaintyNs: t.exposure_uncertainty_ns,
                           utcOffsetNs: t.has_utc_offset != 0 ? t.utc_offset_ns : nil, rows: t.rows)
    }

    /// When row y was exposed: (start, end), ns.
    public func rowExposureNs(_ y: Int32) -> (start: Int64, end: Int64) {
        let s = exposureStartNs + Int64(y) * rowTimeNs
        return (s, s + exposureNs)
    }
}

/// The eye depth and the point cloud are in.
public enum Eye: Sendable, Equatable, Hashable {
    case left
    case right
}

/// A frame of a pipeline (Python: FramePacket). Its images are views into it.
public final class FramePacket: @unchecked Sendable, CustomStringConvertible {
    let frame: FrameRef
    private let info: depz_frame_info_t

    init(owning raw: OpaquePointer?) throws(DepzError) {
        frame = try FrameRef(owning: raw)
        info = try frame.info()
    }

    /// The pipeline's counter.
    public var frameNumber: Int64 { info.frame_number }
    /// Source-local time of the capture library.
    public var ptsUs: Int64 { info.pts_us }
    /// Index in a recording; nil live.
    public var sourceFrameIdx: Int64? { info.source_frame_index >= 0 ? info.source_frame_index : nil }
    /// The pipeline's disparity offset.
    public var rightShiftPx: Int32 { info.right_shift_px }
    /// A frame taken on request (photo mode).
    public var isSnapshot: Bool { info.is_snapshot != 0 }
    /// The eye depth and the point cloud are in.
    public var eye: Eye { Int(info.eye) == Int(DEPZ_EYE_RIGHT) ? .right : .left }

    /// The region the model ran on, when any.
    public var roi: InferenceRoi? {
        info.has_roi != 0 ? InferenceRoi(unchecked: info.roi_x, info.roi_y, info.roi_w, info.roi_h, 0) : nil
    }

    /// When its rows were exposed; nil when not known.
    public func timing() throws(DepzError) -> FrameTiming? { try FrameTiming.of(frame) }

    /// The image of this kind; nil for a stream the frame does not carry.
    public func image(_ kind: ImageKind) throws(DepzError) -> ImageView? { try DepzCameraSdk.image(of: frame, kind) }

    /// The raw left eye (BGR8).
    public func left() throws(DepzError) -> ImageView? { try image(.left) }
    /// The raw right eye (BGR8).
    public func right() throws(DepzError) -> ImageView? { try image(.right) }
    /// The rectified left eye on the canvas (BGR8).
    public func rectifiedLeft() throws(DepzError) -> ImageView? { try image(.rectifiedLeft) }
    /// The rectified right eye on the canvas (BGR8).
    public func rectifiedRight() throws(DepzError) -> ImageView? { try image(.rectifiedRight) }
    /// Disparity, canvas pixels (Float); valid above 0.1.
    public func disparity() throws(DepzError) -> ImageView? { try image(.disparity) }
    /// Depth, metres (Float); 0 = no depth.
    public func depth() throws(DepzError) -> ImageView? { try image(.depth) }
    /// The point cloud, metres (XYZ Float).
    public func pointCloud() throws(DepzError) -> ImageView? { try image(.pointCloud) }

    /// A short text for logs (what `print` shows).
    public var description: String { "FramePacket(#\(frameNumber), pts \(ptsUs) us)" }
}

/// A frame grabbed from a source directly (Python: RawFrame).
public final class RawFrame: @unchecked Sendable {
    let frame: FrameRef
    private let info: depz_frame_info_t

    init(owning raw: OpaquePointer?) throws(DepzError) {
        frame = try FrameRef(owning: raw)
        info = try frame.info()
    }

    /// Source-local time of the capture library.
    public var ptsUs: Int64 { info.pts_us }
    /// The grab counter (1 for the first grab, never reset).
    public var sequence: Int64 { info.sequence }
    /// Index in a recording; nil live.
    public var sourceFrameIdx: Int64? { info.source_frame_index >= 0 ? info.source_frame_index : nil }

    /// When its rows were exposed; nil when not known.
    public func timing() throws(DepzError) -> FrameTiming? { try FrameTiming.of(frame) }

    /// The bytes as the camera sent them (MJPEG or YUYV, by the mode's fourcc), copied.
    public func payload() throws(DepzError) -> [UInt8] {
        var data: UnsafeRawPointer?
        var size = 0
        try check(depz_frame_payload(frame.raw, &data, &size))
        guard let data, size > 0 else { return [] }
        return Array(UnsafeRawBufferPointer(start: data, count: size))
    }

    /// The decoded frame (side by side for stereo).
    public func image() throws(DepzError) -> ImageView? { try DepzCameraSdk.image(of: frame, .raw) }
}
