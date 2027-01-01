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

    var native: depz_pixel_format {
        switch self {
        case .bgr8: return depz_pixel_format(DEPZ_PIX_BGR8)
        case .f32: return depz_pixel_format(DEPZ_PIX_F32)
        case .xyzF32: return depz_pixel_format(DEPZ_PIX_XYZ_F32)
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
    /// The whole canvas a stage works on, its border included, BGR8: inside an ``OwnStage``'s
    /// process only, nil elsewhere, and its pixels hold until process returns (the next frames are
    /// rectified into them); it is not put (Python: StageFrame.left).
    case canvasLeft
    /// The same of the right eye (Python: StageFrame.right).
    case canvasRight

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
        case .canvasLeft: return depz_image_kind(DEPZ_IMAGE_CANVAS_LEFT)
        case .canvasRight: return depz_image_kind(DEPZ_IMAGE_CANVAS_RIGHT)
        }
    }
}

/// An image of a frame, read in place: it keeps its frame alive, and its bytes are never
/// written again (a stage's canvas, ``ImageKind/canvasLeft``: until the stage's process returns).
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
    return view(of: frame, img)
}

/// An image the library gave of this frame; nil when it is empty.
func view(of frame: FrameRef, _ img: depz_image_t) -> ImageView? {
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

    /// (x, y, w, h) in pixels of a frame frameWidth wide and frameH high, clipped to it (Python:
    /// InferenceRoi.pixel_rect; halves round to even, as there).
    public func pixelRect(frameH: Int32) -> (x: Int32, y: Int32, w: Int32, h: Int32) {
        let fw = Double(frameWidth), fh = Double(frameH)
        func r(_ v: Double) -> Double { v.rounded(.toNearestOrEven) }
        let x = min(max(r(self.x * fw), 0), fw - 1)
        let y = min(max(r(self.y * fh), 0), fh - 1)
        let w = min(max(r(self.w * fw), 1), fw - x)
        let h = min(max(r(self.h * fh), 1), fh - y)
        return (Int32(x), Int32(y), Int32(w), Int32(h))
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

/// Where a frame's times come from (Python: TimeSource).
public enum TimeSource: Sendable, Equatable, Hashable {
    /// The camera's own clock, put on the host's.
    case deviceClock
    /// When the frame arrived at the host.
    case arrival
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
    /// Where the times come from (Python: FrameTiming.time_source).
    public let timeSource: TimeSource
    /// The camera's gain control the frame was taken with (its value, not a factor); nil: not known
    /// (the camera's own automatic runs, or the frame lies around a change of it). A Varius
    /// from firmware 6 on, a Varius V from 7, a Minima from 5, a Clarity from 4
    /// say it in their MJPG pictures once a change has settled, in their own automatic too.
    public let gain: Double?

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
                           utcOffsetNs: t.has_utc_offset != 0 ? t.utc_offset_ns : nil, rows: t.rows,
                           timeSource: Int(t.time_source) == Int(DEPZ_TIME_ARRIVAL) ? .arrival : .deviceClock,
                           gain: t.has_gain != 0 ? t.gain : nil)
    }

    /// When captured sensor row y was exposed: (start, end), ns. For a point of a picture use
    /// ``FramePacket``.pointTimeNs.
    public func rowExposureNs(_ y: Int32) -> (start: Int64, end: Int64) {
        let s = exposureStartNs + Int64(y) * rowTimeNs
        return (s, s + exposureNs)
    }
}

/// An eye of a stereo camera: the one depth and the point cloud are in, the one a monocular model
/// sees (``PipelineConfig/monoEye``). Its raw value is the C ABI's depz_eye, so any value can be
/// given, as in every other language: one the SDK does not know is refused when the pipeline is
/// made (`invalid_argument`).
public struct Eye: RawRepresentable, Sendable, Equatable, Hashable, CustomStringConvertible {
    /// depz_eye.
    public let rawValue: Int32

    /// An eye by its C value.
    public init(rawValue: Int32) { self.rawValue = rawValue }

    /// The left eye.
    public static let left = Eye(rawValue: Int32(DEPZ_EYE_LEFT))
    /// The right eye.
    public static let right = Eye(rawValue: Int32(DEPZ_EYE_RIGHT))

    /// "left", "right", or "eye <raw value>".
    public var description: String {
        switch self {
        case .left: return "left"
        case .right: return "right"
        default: return "eye \(rawValue)"
        }
    }
}

/// What the UVC payload headers of one frame say about its time (Python:
/// timing.uvc_meta.UvcFrameTime): raw camera clock values (ticks, u32) and host times (ns).
public struct UvcFrameTime: Sendable, Equatable, Hashable {
    /// The driver's buffer sequence number (counts frames, gaps = lost).
    public let sequence: Int64
    /// The driver's buffer timestamp (host clock, ns).
    public let bufferNs: Int64
    /// Payload headers recorded for the frame.
    public let headers: Int64
    /// false when the metadata buffer overflowed (the frame's last headers, with its EOF, are missing).
    public let complete: Bool
    /// The PTS the frame's data carries.
    public let pts: Int64?
    /// STC of the first header carrying pts after headers that carried another PTS; nil when
    /// the buffer carries one PTS only.
    public let firstDataStc: Int64?
    /// STC of the header with the EOF flag (the frame's last data).
    public let eofStc: Int64?
    /// The STC of the frame's least late header: the sample the clock sync takes.
    public let syncStc: Int64?
    /// Host time of that header, ns.
    public let syncHostNs: Int64?

    /// A record of these values (Python: UvcFrameTime(...)).
    public init(sequence: Int64, bufferNs: Int64, headers: Int64, complete: Bool, pts: Int64?, firstDataStc: Int64?,
                eofStc: Int64?, syncStc: Int64?, syncHostNs: Int64?) {
        self.sequence = sequence
        self.bufferNs = bufferNs
        self.headers = headers
        self.complete = complete
        self.pts = pts
        self.firstDataStc = firstDataStc
        self.eofStc = eofStc
        self.syncStc = syncStc
        self.syncHostNs = syncHostNs
    }
}

/// What a camera recorded itself about one frame of its sensor (Python: CameraFrameRecord;
/// contracts/frame-info: a DEPZ Odin with the firmware feature frame-info keeps it for every
/// frame): the exposure and the frame length in sensor lines.
public struct CameraFrameRecord: Sendable, Equatable, Hashable {
    /// The number of the stream's frame this record belongs to (the frame timer's sequence:
    /// the driver's, from 0 at the stream's start).
    public let frame: Int64
    /// The camera's frame counter of the record (frames since it started streaming after
    /// power-up; the low 16 bits kept on the camera, unwrapped by the reader).
    public let counter: Int64
    /// The exposure of that frame, sensor lines.
    public let exposureLines: Int64
    /// The frame length (VTS) of that frame, sensor lines.
    public let frameLengthLines: Int64

    /// A record of these values (Python: CameraFrameRecord(...)).
    public init(frame: Int64, counter: Int64, exposureLines: Int64, frameLengthLines: Int64) {
        self.frame = frame
        self.counter = counter
        self.exposureLines = exposureLines
        self.frameLengthLines = frameLengthLines
    }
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
    /// The pinhole intrinsics of its images (the rectified eyes, disparity, depth); nil for a
    /// source without a calibration (Python: FramePacket.intrinsics).
    public var intrinsics: Intrinsics? {
        info.has_intrinsics == 0 ? nil
            : Intrinsics(fx: info.intrinsics_fx, fy: info.intrinsics_fy, cx: info.intrinsics_cx, cy: info.intrinsics_cy)
    }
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

    /// The region the model ran on, when any (Python: FramePacket.roi).
    public var roi: FrameRect? {
        info.has_roi != 0 ? FrameRect(x: info.roi_x, y: info.roi_y, w: info.roi_w, h: info.roi_h) : nil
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
    /// The source whose grab gave it (nil: none): compared, never followed.
    let grabbedFrom: OpaquePointer?

    init(owning raw: OpaquePointer?, grabbedFrom: OpaquePointer? = nil) throws(DepzError) {
        self.grabbedFrom = grabbedFrom
        frame = try FrameRef(owning: raw)
        info = try frame.info()
    }

    /// Source-local time of the capture library.
    public var ptsUs: Int64 { info.pts_us }
    /// The source's frame counter, from 1, never reset. A camera: the frames captured, a gap is frames
    /// this program did not take or that came damaged. A recording: the grabs.
    public var sequence: Int64 { info.sequence }
    /// Index in a recording; nil live.
    public var sourceFrameIdx: Int64? { info.source_frame_index >= 0 ? info.source_frame_index : nil }

    /// When its rows were exposed; nil when not known.
    public func timing() throws(DepzError) -> FrameTiming? { try FrameTiming.of(frame) }

    /// The raw camera-clock record the frame's timing was made from (the frame's UVC payload
    /// headers summed up: Linux, a live camera with its metadata node, or a recording of one);
    /// nil when the system gave none (Python: RawFrame.device_time).
    public var deviceTime: UvcFrameTime? {
        guard info.has_device_time != 0 else { return nil }
        func tick(_ v: Int64) -> Int64? { v < 0 ? nil : v }
        return UvcFrameTime(sequence: info.device_time_sequence, bufferNs: info.device_time_buffer_ns,
                            headers: info.device_time_headers, complete: info.device_time_complete != 0,
                            pts: tick(info.device_time_pts), firstDataStc: tick(info.device_time_first_data_stc),
                            eofStc: tick(info.device_time_eof_stc), syncStc: tick(info.device_time_sync_stc),
                            syncHostNs: tick(info.device_time_sync_host_ns))
    }

    /// The camera's own record of this frame its exposure was taken from (a DEPZ Odin with
    /// frame records, a Varius that writes them into its pictures, live or recorded); nil when the exposure came from the controls
    /// (Python: RawFrame.frame_record).
    public var frameRecord: CameraFrameRecord? {
        guard info.has_frame_record != 0 else { return nil }
        return CameraFrameRecord(frame: info.frame_record_frame, counter: info.frame_record_counter,
                                 exposureLines: info.frame_record_exposure_lines,
                                 frameLengthLines: info.frame_record_frame_length_lines)
    }

    /// The bytes as the camera sent them (MJPEG or YUYV, by the mode's fourcc), copied.
    public func payload() throws(DepzError) -> [UInt8] {
        var data: UnsafeRawPointer?
        var size = 0
        try check(depz_frame_payload(frame.raw, &data, &size))
        guard let data, size > 0 else { return [] }
        return Array(UnsafeRawBufferPointer(start: data, count: size))
    }

    /// The decoded frame (side by side for stereo): decoded by the first call, on its thread; nil for a
    /// frame that does not decode (a damaged one).
    public func image() throws(DepzError) -> ImageView? { try DepzCameraSdk.image(of: frame, .raw) }
}
