// SPDX-License-Identifier: Apache-2.0
// A program's own pipeline stage (Python: Stage, StageGeometry, CanvasRequest; C:
// depz_stage_create), and what a stage writes into its frame (depz_frame_put_image).

import CDepz

/// Where the rectified eye sits in a canvas (Python: CanvasLayout): the canvas scale, the valid
/// region and its padding, the whole rectified frame at this scale when the canvas shows a part
/// of it, the right eye's shift and the eye.
public struct CanvasLayout: Sendable, Equatable {
    /// Canvas pixels per rectified-frame pixel.
    public let scale: Double
    /// Width of the valid region, px.
    public let validW: Int32
    /// Height of the valid region, px.
    public let validH: Int32
    /// Left padding of the valid region, px.
    public let padX: Int32
    /// Top padding of the valid region, px.
    public let padY: Int32
    /// Width of one eye at this scale, px.
    public let eyeW: Int32
    /// Height of one eye at this scale, px.
    public let eyeH: Int32
    /// Column of the valid region's left edge inside the whole rectified frame at this scale; 0
    /// when the canvas shows the whole frame.
    public let frameX: Int32
    /// Row of the valid region's top edge inside the whole rectified frame.
    public let frameY: Int32
    /// Width of the whole rectified frame at this scale; 0 when the canvas shows the whole frame.
    public let frameW: Int32
    /// Height of the whole rectified frame; 0 when the canvas shows the whole frame.
    public let frameH: Int32
    /// How far the right eye's window is moved to the left of the left eye's, px.
    public let rightShiftPx: Int32
    /// The eye a monocular model sees, and depth and the point cloud are in.
    public let eye: Eye
    /// The canvas, px.
    public let canvasWidth: Int32
    /// The canvas, px.
    public let canvasHeight: Int32
    /// A wide-angle calibration's view window (C: is_view); else a pinhole canvas.
    public let isView: Bool
    /// The border is replicated, not black.
    public let isBorderReplicate: Bool

    /// The part of the rectified frame the valid region covers, fractions of the frame (x, y, w,
    /// h); nil when it is the whole frame.
    public var roi: (x: Double, y: Double, w: Double, h: Double)? {
        guard frameW != 0, frameH != 0 else { return nil }
        return (Double(frameX) / Double(frameW), Double(frameY) / Double(frameH),
                Double(validW) / Double(frameW), Double(validH) / Double(frameH))
    }
}

/// What the pipeline tells its stages before the first frame and after each change of geometry
/// (Python: StageGeometry).
public struct StageGeometry: Sendable, Equatable {
    /// Width of the canvases a stage gets, px.
    public let canvasWidth: Int32
    /// Height of the canvases a stage gets, px.
    public let canvasHeight: Int32
    /// The canvas's focal length along x, px, of ``eye``; NaN when not known.
    public let fx: Double
    /// Focal length along y, px; NaN as fx.
    public let fy: Double
    /// Principal point x, px; NaN as fx.
    public let cx: Double
    /// Principal point y, px; NaN as fx.
    public let cy: Double
    /// The stereo baseline, metres; NaN for one eye or when not known.
    public let baselineM: Double
    /// How the source turned the left and the right eye (a Varius V); [0, 0] otherwise.
    public let eyeRotationsDeg: [Int32]
    /// The source took the eyes from swapped halves (the Ultra Short Varius V).
    public let eyesSwapped: Bool
    /// Two eyes.
    public let isStereo: Bool
    /// The eyes are rectified (false: as captured).
    public let isRectified: Bool
    /// The eye the intrinsics, depth and the point cloud are in.
    public let eye: Eye
    /// Where the rectified eye sits in the canvas; nil when the pipeline does not rectify.
    public let layout: CanvasLayout?
    /// On a latitude-longitude canvas, its pixels per radian of longitude; NaN on a pinhole one.
    public let pxPerRadX: Double
    /// On a latitude-longitude canvas, its pixels per radian of latitude; NaN on a pinhole one.
    public let pxPerRadY: Double

    /// fx, fy, cx and cy are known.
    public var hasIntrinsics: Bool { fx.isFinite && fy.isFinite && cx.isFinite && cy.isFinite }

    init(_ g: depz_stage_geometry_t) {
        canvasWidth = g.canvas_width
        canvasHeight = g.canvas_height
        fx = g.fx
        fy = g.fy
        cx = g.cx
        cy = g.cy
        baselineM = g.baseline_m
        eyeRotationsDeg = [g.eye_rotations_deg.0, g.eye_rotations_deg.1]
        eyesSwapped = g.eyes_swapped != 0
        isStereo = g.is_stereo != 0
        isRectified = g.is_rectified != 0
        eye = Eye(rawValue: Int32(g.eye))
        layout = g.has_layout == 0 ? nil : CanvasLayout(
            scale: g.layout_scale, validW: g.layout_valid_w, validH: g.layout_valid_h, padX: g.layout_pad_x,
            padY: g.layout_pad_y, eyeW: g.layout_eye_w, eyeH: g.layout_eye_h, frameX: g.layout_frame_x,
            frameY: g.layout_frame_y, frameW: g.layout_frame_w, frameH: g.layout_frame_h,
            rightShiftPx: g.layout_right_shift_px, eye: Eye(rawValue: Int32(g.layout_eye)),
            canvasWidth: g.layout_canvas_width, canvasHeight: g.layout_canvas_height,
            isView: g.layout_is_view != 0, isBorderReplicate: g.layout_is_border_replicate != 0)
        pxPerRadX = g.px_per_rad_x
        pxPerRadY = g.px_per_rad_y
    }
}

/// The canvas a stage asks the pipeline to rectify onto (Python: CanvasRequest): the stages of
/// one pipeline must agree on size, region and shift (start fails with `invalid_argument`
/// otherwise); the eyes are their union.
public struct CanvasRequest: Sendable, Equatable {
    /// The canvas, px (a model's input).
    public let width: Int32
    /// The canvas, px.
    public let height: Int32
    /// The eyes: left, right or both (only the right: a monocular model, depth and the point
    /// cloud then in that eye's rectified frame).
    public let eyes: Set<Eye>
    /// A region of the rectified frame; nil: all of it.
    public let region: InferenceRoi?
    /// Both eyes only: the right eye's window this many px to the left.
    public let rightShiftPx: Int32

    /// A request; refused as the reference refuses it (`invalid_argument`): a side below 1, no
    /// eye or an unknown one, a negative shift, a shift without both eyes.
    public init(width: Int32, height: Int32, eyes: Set<Eye> = [.left, .right], region: InferenceRoi? = nil,
                rightShiftPx: Int32 = 0) throws(DepzError) {
        for (name, v) in [("width", width), ("height", height)] where v < 1 {
            throw DepzError(.invalidArgument, "\(name) must be a whole number >= 1, got \(v)")
        }
        if eyes.isEmpty || !eyes.isSubset(of: [.left, .right]) {
            throw DepzError(.invalidArgument, "eyes must be one or both of ('left', 'right'), got \(eyes.map(\.description).sorted())")
        }
        if rightShiftPx < 0 {
            throw DepzError(.invalidArgument, "right_shift_px must be a whole number >= 0, got \(rightShiftPx)")
        }
        if rightShiftPx != 0 && eyes.count != 2 { throw DepzError(.invalidArgument, "right_shift_px needs both eyes") }
        self.width = width
        self.height = height
        self.eyes = eyes
        self.region = region
        self.rightShiftPx = rightShiftPx
    }

    /// The eye of the request: right when it asks for the right eye alone, else left.
    public var eye: Eye { eyes == [.right] ? .right : .left }
}

/// A program's own pipeline stage (Python: a Stage subclass): wrapped in a ``CustomStage`` it is
/// given to a ``Pipeline`` as any stage. The library calls it from the pipeline's threads, one
/// call at a time. What it throws fails that call: a ``DepzError`` with its code, another error
/// as `internal` naming its type; a failing process drops that frame only.
public protocol OwnStage: AnyObject, Sendable {
    /// Unique within a pipeline.
    var name: String { get }
    /// The streams it adds: it runs on a frame only while one of them is on.
    var streams: Streams { get }
    /// Before the first frame and after each change of geometry. Nothing by default.
    func prepare(_ geometry: StageGeometry) throws
    /// Every frame: reads it (its images) and adds to it (``FramePacket/putImage(_:bytes:width:height:format:)``).
    func process(_ frame: FramePacket) throws
    /// What it is, a JSON object; nil (the default): {"name": ...}.
    func info() throws -> JSONValue?
    /// The frames lost their continuity (a replay's seek): forget per-frame state. Nothing by
    /// default.
    func reset()
    /// The canvas it needs; nil (the default): no wish. Called at start, never per frame.
    func requestedCanvas() throws -> CanvasRequest?
    /// Once, at start, while the source opens. Nothing by default.
    func warmup() throws
    /// Its controls with their values now (Python: Stage.controls): the pipeline's scope
    /// ``ControlScope/stage(_:)`` with its name. Empty (the default): none.
    var controls: [Control] { get }
    /// A value set by the program, as given: the stage limits it to the control's range itself
    /// (a model's is limited by the library). A number, or a text for an enum of words (Python:
    /// Stage.control_set). What it throws refuses the value: `not_found` for a name it has not
    /// (the default for every name).
    func setControl(_ name: String, _ value: ControlValue) throws
}

extension OwnStage {
    public func prepare(_ geometry: StageGeometry) throws {}
    public func info() throws -> JSONValue? { nil }
    public func reset() {}
    public func requestedCanvas() throws -> CanvasRequest? { nil }
    public func warmup() throws {}
    public var controls: [Control] { [] }
    public func setControl(_ name: String, _ value: ControlValue) throws {
        throw DepzError(.notFound, "no control \(name)", details: ["name": .string(name)])
    }
}

extension Stage {
    /// What the stage is, its info() JSON as the library gives it (Python: Stage.info()).
    public func info() throws(DepzError) -> JSONValue {
        try JSONValue.parse(text { buf, cap, needed in depz_stage_info(stage.raw, buf, cap, needed) })
    }
}

/// A program's ``OwnStage`` as a ``Stage`` (C: depz_stage_create).
public final class CustomStage: Stage, @unchecked Sendable {
    /// The program's stage.
    public let own: any OwnStage

    public init(_ own: any OwnStage) throws(DepzError) {
        let strings = CStrings()
        var vt = depz_stage_vtable_t()
        vt.struct_size = UInt32(MemoryLayout<depz_stage_vtable_t>.size)
        vt.name = try strings.add(own.name, "name")
        vt.streams = own.streams.rawValue
        vt.prepare = { user, g in OwnStageBox.of(user).prepare(g) }
        vt.process = { user, f in OwnStageBox.of(user).process(f) }
        vt.info = { user, buf, cap, needed in OwnStageBox.of(user).info(buf, cap, needed) }
        vt.reset = { user in OwnStageBox.of(user).own.reset() }
        vt.requested_canvas = { user, req, wanted in OwnStageBox.of(user).requestedCanvas(req, wanted) }
        vt.warmup = { user in OwnStageBox.of(user).warmup() }
        vt.control_count = { user in callbackCount { OwnStageBox.of(user).own.controls.count } }
        vt.control_at = { user, i, out in callbackStatus { try writeControl(OwnStageBox.of(user).own.controls, i, out) } }
        vt.control_enum_member = { user, name, i, out in
            callbackStatus { try writeEnumMember(OwnStageBox.of(user).own.controls, name, i, out) }
        }
        vt.control_set_number = { user, name, value in
            callbackStatus { try OwnStageBox.of(user).own.setControl(name.map { String(cString: $0) } ?? "", .number(value)) }
        }
        vt.control_set_text = { user, name, value in
            callbackStatus {
                try OwnStageBox.of(user).own.setControl(name.map { String(cString: $0) } ?? "",
                                                        .text(value.map { String(cString: $0) } ?? ""))
            }
        }
        vt.release = { user in
            guard let user else { return }
            Unmanaged<OwnStageBox>.fromOpaque(user).release()
        }
        let user = Unmanaged.passRetained(OwnStageBox(own)).toOpaque()
        vt.user = user
        var raw: OpaquePointer?
        let status = depz_stage_create(&vt, &raw)
        withExtendedLifetime(strings) {}
        if status != depzOK {
            Unmanaged<OwnStageBox>.fromOpaque(user).release()  // a create that fails does not call release
            throw DepzError.of(status: status)
        }
        self.own = own
        super.init(try StageRef(owning: raw))
    }
}

/// What the C callbacks reach of a program's stage.
final class OwnStageBox: @unchecked Sendable {
    let own: any OwnStage

    init(_ own: any OwnStage) { self.own = own }

    static func of(_ user: UnsafeMutableRawPointer?) -> OwnStageBox {
        Unmanaged<OwnStageBox>.fromOpaque(user!).takeUnretainedValue()
    }

    func prepare(_ g: UnsafePointer<depz_stage_geometry_t>?) -> depz_status {
        callbackStatus {
            guard let g else { throw DepzError(.invalidArgument, "prepare without a geometry") }
            try own.prepare(StageGeometry(g.pointee))
        }
    }

    func process(_ f: OpaquePointer?) -> depz_status {
        callbackStatus {
            guard let f else { throw DepzError(.invalidArgument, "process without a frame") }
            // the frame is borrowed for the call: a reference of its own for the packet
            try own.process(try FramePacket(owning: depz_frame_retain(f)))
        }
    }

    func info(_ buf: UnsafeMutablePointer<CChar>?, _ cap: Int, _ needed: UnsafeMutablePointer<Int>?) -> depz_status {
        callbackStatus {
            var text = JSONValue.object(["name": .string(own.name)]).description
            if let j = try own.info() {
                guard case .object = j else { throw DepzError(.invalidData, "a stage's info must be a JSON object") }
                text = j.description
            }
            let bytes = Array(text.utf8CString)
            needed?.pointee = bytes.count
            guard let buf, cap >= bytes.count else {
                throw DepzError(.invalidArgument, "the buffer is too small",
                                details: ["needed": .int(Int64(bytes.count))])
            }
            bytes.withUnsafeBufferPointer { buf.update(from: $0.baseAddress!, count: bytes.count) }
        }
    }

    func requestedCanvas(_ req: UnsafeMutablePointer<depz_canvas_request_t>?,
                         _ wanted: UnsafeMutablePointer<Int32>?) -> depz_status {
        callbackStatus {
            guard let req, let wanted else { throw DepzError(.invalidArgument, "requested_canvas without its outs") }
            guard let r = try own.requestedCanvas() else { return }
            req.pointee.width = r.width
            req.pointee.height = r.height
            var eyes: UInt32 = 0
            if r.eyes.contains(.left) { eyes |= UInt32(DEPZ_CANVAS_EYE_LEFT) }
            if r.eyes.contains(.right) { eyes |= UInt32(DEPZ_CANVAS_EYE_RIGHT) }
            req.pointee.eyes = eyes
            if let g = r.region {
                req.pointee.has_region = 1
                req.pointee.region_x = g.x
                req.pointee.region_y = g.y
                req.pointee.region_w = g.w
                req.pointee.region_h = g.h
                req.pointee.region_frame_width = g.frameWidth
            }
            req.pointee.right_shift_px = r.rightShiftPx
            wanted.pointee = 1
        }
    }

    func warmup() -> depz_status { callbackStatus { try own.warmup() } }
}

extension FramePacket {
    /// Puts an image into a frame that is still being made: inside an ``OwnStage/process(_:)``,
    /// for the frame it got (a frame already handed out: `invalid_state`). bytes: rows packed,
    /// format's bytes per pixel; the pixels are copied. An image of this kind already in the
    /// frame is replaced. Bytes that are not a picture of that size: `invalid_argument`.
    public func putImage(_ kind: ImageKind, bytes: [UInt8], width: Int32, height: Int32,
                         format: PixelFormat) throws(DepzError) {
        guard width > 0, height > 0, bytes.count == Int(width) * Int(height) * format.bytesPerPixel else {
            throw DepzError(.invalidArgument, "\(bytes.count) bytes for a \(format) picture of \(width)x\(height)")
        }
        var img = depz_image_t()
        img.struct_size = UInt32(MemoryLayout<depz_image_t>.size)
        img.width = width
        img.height = height
        img.stride_bytes = width * Int32(format.bytesPerPixel)
        img.format = format.native
        let st = bytes.withUnsafeBytes { b in
            img.data = b.baseAddress
            return depz_frame_put_image(frame.raw, kind.native, &img)
        }
        try check(st)
    }

    /// The same for Float pixels (f32: one value per pixel, xyzF32: three).
    public func putImage(_ kind: ImageKind, floats: [Float], width: Int32, height: Int32,
                         format: PixelFormat) throws(DepzError) {
        guard format != .bgr8 else { throw DepzError(.invalidArgument, "Float pixels for a bgr8 picture") }
        let bytes = floats.withUnsafeBytes { Array($0) }
        try putImage(kind, bytes: bytes, width: width, height: height, format: format)
    }
}
