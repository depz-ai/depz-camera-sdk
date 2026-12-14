// SPDX-License-Identifier: Apache-2.0
// A program's own frame source (Python: a FrameSource subclass; C: depz_source_create_custom).

import CDepz
import Synchronization

/// A picture a program's own source gives: BGR8 (both eyes side by side for a stereo source),
/// rows strideBytes apart, and its time ptsUs (source-local, microseconds).
public struct SourceImage: Sendable, Equatable {
    /// The pixels.
    public let bgr: [UInt8]
    /// Pixels.
    public let width: Int32
    /// Rows.
    public let height: Int32
    /// Source-local time, us.
    public let ptsUs: Int64
    /// Bytes from one row to the next.
    public let strideBytes: Int32

    /// strideBytes nil: width x 3. bgr, width, height and stride that do not describe the
    /// picture: `invalid_argument`.
    public init(bgr: [UInt8], width: Int32, height: Int32, ptsUs: Int64, strideBytes: Int32? = nil) throws(DepzError) {
        let stride = strideBytes ?? width * 3
        guard width > 0, height > 0, stride >= width * 3,
              bgr.count >= Int(stride) * Int(height - 1) + Int(width) * 3 else {
            throw DepzError(.invalidArgument, "bgr, width, height and stride do not describe the picture",
                            details: ["width": .int(Int64(width)), "height": .int(Int64(height)),
                                      "stride_bytes": .int(Int64(stride)), "bytes": .int(Int64(bgr.count))])
        }
        self.bgr = bgr
        self.width = width
        self.height = height
        self.ptsUs = ptsUs
        self.strideBytes = stride
    }
}

/// A program's own frame source (Python: a FrameSource subclass): wrapped in a
/// ``CustomFrameSource`` it is used like any source, opened and grabbed, or under a pipeline.
/// The library calls it on the thread that grabs (the pipeline's, under a pipeline), one call
/// at a time. What it throws fails that call: a ``DepzError`` with its code, another error as
/// `internal` naming its type.
public protocol OwnSource: AnyObject, Sendable {
    /// Opens it and says what it delivers.
    func open() throws -> SourceInfo
    /// The next picture within timeoutMs (-1: no limit); nil: nothing in time. The end of a
    /// finite source: throw `DepzError(.endOfStream)`.
    func grab(timeoutMs: Int32) throws -> SourceImage?
    /// Closes it; it may be opened again. Nothing by default.
    func close() throws
    /// Its calibration when it changed since the last call (after each open and grab; Python:
    /// active_calibration), nil: unchanged (the default: none ever). The first one given is the
    /// source's base calibration, the latest its active one; a pipeline on it rectifies with it.
    func calibration() throws -> Calibration?
}

extension OwnSource {
    public func close() throws {}
    public func calibration() throws -> Calibration? { nil }
}

/// A program's ``OwnSource`` as a ``FrameSource`` (C: depz_source_create_custom).
public final class CustomFrameSource: FrameSource {
    /// The program's source.
    public let own: any OwnSource

    public init(_ own: any OwnSource) throws(DepzError) {
        let ctx = try context()
        var vt = depz_source_vtable_t()
        vt.struct_size = UInt32(MemoryLayout<depz_source_vtable_t>.size)
        vt.open = { user, info in OwnSourceBox.of(user).open(info) }
        vt.grab = { user, timeout, image, pts in OwnSourceBox.of(user).grab(timeout, image, pts) }
        vt.close = { user in OwnSourceBox.of(user).close() }
        vt.calibration = { user, out in OwnSourceBox.of(user).calibration(out) }
        vt.release = { user in
            guard let user else { return }
            Unmanaged<OwnSourceBox>.fromOpaque(user).release()
        }
        let user = Unmanaged.passRetained(OwnSourceBox(own)).toOpaque()
        vt.user = user
        var raw: OpaquePointer?
        let status = depz_source_create_custom(ctx.raw, &vt, &raw)
        if status != depzOK {
            Unmanaged<OwnSourceBox>.fromOpaque(user).release()  // a create that fails does not call release
            throw DepzError.of(status: status)
        }
        self.own = own
        super.init(try SourceRef(owning: raw))
    }
}

/// Copies s into a fixed C char array (cut at a character boundary to fit with its NUL).
func setFixed<T>(_ field: inout T, _ s: String) {
    withUnsafeMutableBytes(of: &field) { b in
        guard b.count > 0 else { return }
        var bytes = Array(s.utf8.prefix(b.count - 1))
        while !bytes.isEmpty && String(validating: bytes, as: UTF8.self) == nil { bytes.removeLast() }
        b.initializeMemory(as: UInt8.self, repeating: 0)
        b.copyBytes(from: bytes)
    }
}

/// What the C callbacks reach of a program's source, and the picture handed out last (the
/// library copies it before its next call).
final class OwnSourceBox: @unchecked Sendable {
    let own: any OwnSource
    private let picture = Mutex<UInt>(0)   // the address of the picture handed out last; 0: none

    init(_ own: any OwnSource) { self.own = own }

    deinit { drop() }

    static func of(_ user: UnsafeMutableRawPointer?) -> OwnSourceBox {
        Unmanaged<OwnSourceBox>.fromOpaque(user!).takeUnretainedValue()
    }

    private func drop() {
        let old = picture.withLock { p -> UInt in
            defer { p = 0 }
            return p
        }
        UnsafeMutableRawPointer(bitPattern: old)?.deallocate()
    }

    func open(_ out: UnsafeMutablePointer<depz_source_info_t>?) -> depz_status {
        callbackStatus {
            guard let out else { throw DepzError(.invalidArgument, "open without an info") }
            let i = try own.open()
            setFixed(&out.pointee.serial, i.serial)
            setFixed(&out.pointee.name, i.name)
            setFixed(&out.pointee.camera_family, i.cameraFamily)
            out.pointee.width = i.width
            out.pointee.height = i.height
            out.pointee.fps = i.fps
            out.pointee.is_live = i.isLive ? 1 : 0
            out.pointee.is_stereo = i.isStereo ? 1 : 0
            setFixed(&out.pointee.clock_domain, i.clockDomain)
            setFixed(&out.pointee.fourcc, i.fourcc)
        }
    }

    func grab(_ timeoutMs: Int32, _ image: UnsafeMutablePointer<depz_image_t>?,
              _ pts: UnsafeMutablePointer<Int64>?) -> depz_status {
        drop()
        return callbackStatus {
            guard let image, let pts else { throw DepzError(.invalidArgument, "grab without an image or a time") }
            guard let img = try own.grab(timeoutMs: timeoutMs) else { throw DepzError(.timeout, "nothing in time") }
            let n = Int(img.strideBytes) * Int(img.height - 1) + Int(img.width) * 3
            let p = UnsafeMutableRawPointer.allocate(byteCount: n, alignment: 16)
            img.bgr.withUnsafeBytes { p.copyMemory(from: $0.baseAddress!, byteCount: n) }
            picture.withLock { $0 = UInt(bitPattern: p) }
            image.pointee.data = UnsafeRawPointer(p)
            image.pointee.width = img.width
            image.pointee.height = img.height
            image.pointee.stride_bytes = img.strideBytes
            image.pointee.format = depz_pixel_format(DEPZ_PIX_BGR8)
            pts.pointee = img.ptsUs
        }
    }

    func close() -> depz_status {
        drop()
        return callbackStatus { try own.close() }
    }

    func calibration(_ out: UnsafeMutablePointer<OpaquePointer?>?) -> depz_status {
        callbackStatus {
            guard let out else { throw DepzError(.invalidArgument, "calibration without an out pointer") }
            out.pointee = nil
            guard let cal = try own.calibration() else { return }
            // a calibration of the library's own for it to keep: a copy
            let json = try cal.toJSON()
            var copy: OpaquePointer?
            try withCString(json, "calibration") { (j) throws(DepzError) in try check(depz_calibration_from_json(j, &copy)) }
            out.pointee = copy
        }
    }
}

/// A camera's bytes decoded as the SDK decodes a grabbed frame, for a program's own source
/// (Python: FrameSource.decode_to_bgr's default; depz_decode_bgr): YUYV (fourcc "YUYV" in any
/// case, width x height its size), else MJPEG (it reads its own size); then the eyes put
/// upright: eyeRotationsDeg (the left and the right eye's turn: 0, 90, -90; + = counter-clockwise),
/// eyesSwapped (the left eye is the frame's right half), both eyes side by side when isStereo
/// (else one picture, the left half's sensor). A frame holding only the raw picture
/// (`image(.raw)`, BGR8); nil when the bytes do not decode (a corrupt JPEG, empty bytes, a
/// short YUYV payload). Another rotation, two rotations not both 0 or both turned, or not two:
/// `invalid_argument`.
public func decodeBgr(_ data: [UInt8], fourcc: String, width: Int32 = 0, height: Int32 = 0,
                      eyeRotationsDeg: [Int32] = [0, 0], eyesSwapped: Bool = false,
                      isStereo: Bool = false) throws(DepzError) -> FramePacket? {
    guard eyeRotationsDeg.count == 2 else {
        throw DepzError(.invalidArgument, "eye rotations must be two, got \(eyeRotationsDeg.count)")
    }
    var o = depz_decode_options_t()
    depz_decode_options_init(&o)
    o.eye_rotations_deg = (eyeRotationsDeg[0], eyeRotationsDeg[1])
    o.eyes_swapped = eyesSwapped ? 1 : 0
    o.is_stereo = isStereo ? 1 : 0
    var out: OpaquePointer?
    let st = try withCString(fourcc, "fourcc") { (f) throws(DepzError) -> Int32 in
        data.withUnsafeBytes { buf in depz_decode_bgr(buf.baseAddress, buf.count, f, width, height, &o, &out) }
    }
    if st == ErrorCode.unavailable.rawValue { return nil }
    try check(st)
    return try FramePacket(owning: out)
}
