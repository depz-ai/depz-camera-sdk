// SPDX-License-Identifier: Apache-2.0
// A calibration's canvas: the rectified eyes as a model sees them (Python: the canvas of a
// pipeline, CanvasLayout, Calibration.disparity_to_depth / depth_to_point_cloud; C: canvas.h,
// contracts/rectification/README.md).

import CDepz

extension CanvasLayout {
    init(_ l: depz_canvas_layout_t) {
        self.init(scale: l.scale, validW: l.valid_w, validH: l.valid_h, padX: l.pad_x, padY: l.pad_y, eyeW: l.eye_w,
                  eyeH: l.eye_h, frameX: l.frame_x, frameY: l.frame_y, frameW: l.frame_w, frameH: l.frame_h,
                  rightShiftPx: l.right_shift_px, eye: Eye(rawValue: Int32(l.eye)), canvasWidth: l.canvas_width,
                  canvasHeight: l.canvas_height, isView: l.is_view != 0,
                  isBorderReplicate: l.is_border_replicate != 0)
    }
}

/// The canvas's remap of an eye in OpenCV's fixed point (CV_16SC2 + CV_16UC1): canvas pixel k
/// (row by row) reads the raw eye at (xy[2k] + (index[k] & 31) / 32, xy[2k+1] + (index[k] >> 5) /
/// 32); (-1, -1, 0) where the lens model does not cover it.
public struct CanvasMap: Sendable, Equatable {
    /// Two values per canvas pixel: the whole raw-eye column and row.
    public let xy: [Int16]
    /// One value per canvas pixel: the 1/32 fractions (x in bits 0-4, y in bits 5-9).
    public let index: [UInt16]
}

/// A pinhole eye as OpenCV names its calibration (Python: EyeRectification; C: depz_eye_rectification_t):
/// the raw eye's camera matrix and distortion, the rectifying rotation, the rectified projection. The
/// matrices are row major.
public struct EyeRectification: Sendable, Equatable {
    /// The raw eye's 3 x 3 camera matrix (9 numbers).
    public let k: [Double]
    /// The raw eye's 8 distortion coefficients: k1 k2 p1 p2 k3 k4 k5 k6.
    public let d: [Double]
    /// The 3 x 3 rotation that rectifies the eye (9 numbers).
    public let r: [Double]
    /// The eye's 3 x 4 projection after rectification (12 numbers).
    public let p: [Double]
    /// The raw eye's width, px.
    public let width: Int32
    /// The raw eye's height, px.
    public let height: Int32
}

private func eyeArg(_ eye: Eye?) -> depz_eye { depz_eye(eye?.rawValue ?? Int32(DEPZ_EYE_DEFAULT)) }

extension FramePacket {
    /// The calibration the frame was rectified with, its canvas on it (Python: FramePacket.calibration;
    /// C: depz_frame_calibration): not changed by what the pipeline does after (a correction, a control,
    /// a recording's next calibration), so it describes this frame's images where
    /// ``Pipeline/activeCalibration()`` may already be the next one. nil for a frame that was not
    /// rectified.
    public var calibration: Calibration? {
        get throws(DepzError) {
            var out: OpaquePointer?
            let st = depz_frame_calibration(frame.raw, &out)
            if st == ErrorCode.unavailable.rawValue { return nil }
            try check(st)
            return try Calibration(owning: out)
        }
    }
}

extension Calibration {
    /// A new calibration ready to rectify onto a canvas of canvasWidth x canvasHeight (Python: the
    /// canvas of a pipeline): eyeSize one eye as the camera delivers it (nil: the calibration's
    /// image size), roi a region of the rectified frame (nil: all of it; a pinhole canvas only),
    /// rightShiftPx the right eye's window this far to the left, eye the eye depth and points are
    /// in (nil: left). A canvas not above 0, a region outside the frame or larger than the canvas,
    /// a region on a wide-angle calibration's view window, the right eye of a mono calibration, eye
    /// sizes of another aspect ratio: `invalid_argument`. view is a wide-angle calibration's view
    /// window (the pipeline's "view" scope; nil: the whole field straight ahead; a pinhole
    /// calibration ignores it; ``view()`` gives the solved one), a projection the camera does not
    /// take (a sphere on a mono one, stereographic on a stereo pair): `invalid_argument`.
    public func withCanvas(width canvasWidth: Int32, height canvasHeight: Int32,
                           eyeSize: (width: Int32, height: Int32)? = nil, roi: InferenceRoi? = nil,
                           rightShiftPx: Int32 = 0, eye: Eye? = nil,
                           view: ViewRequest? = nil) throws(DepzError) -> Calibration {
        var o = depz_canvas_options_t()
        depz_canvas_options_init(&o)
        o.canvas_width = canvasWidth
        o.canvas_height = canvasHeight
        o.eye_width = eyeSize?.width ?? 0
        o.eye_height = eyeSize?.height ?? 0
        o.right_shift_px = rightShiftPx
        o.eye = eyeArg(eye)
        if let view {
            o.view_set = 1
            o.view_projection = view.nativeProjection
            o.view_coverage = view.coverage
            o.view_azimuth_deg = view.azimuthDeg
            o.view_elevation_deg = view.elevationDeg
        }
        var r = depz_roi_t()
        r.struct_size = UInt32(MemoryLayout<depz_roi_t>.size)
        if let roi {
            r.x = roi.x
            r.y = roi.y
            r.w = roi.w
            r.h = roi.h
            r.frame_width = roi.frameWidth
        }
        var out: OpaquePointer?
        let st = withUnsafePointer(to: &r) { rp in
            o.roi = roi == nil ? nil : rp
            return depz_calibration_with_canvas(raw, &o, &out)
        }
        try check(st)
        return try Calibration(owning: out)
    }

    /// Where the rectified eye sits in the canvas (Python: CanvasLayout); a calibration without a
    /// canvas: `invalid_state`.
    public func canvasLayout() throws(DepzError) -> CanvasLayout {
        var l = depz_canvas_layout_t()
        l.struct_size = UInt32(MemoryLayout<depz_canvas_layout_t>.size)
        try check(depz_calibration_canvas_layout(raw, &l))
        return CanvasLayout(l)
    }

    /// A pinhole eye's camera matrix, distortion, rectifying rotation and projection, as OpenCV names
    /// them (nil: the left eye; Python: Calibration.eye_rectification). A wide-angle lens has no
    /// pinhole model of its raw eye: `unavailable`, whichever eye is named; an eye that is neither, the
    /// right eye of a mono calibration: `invalid_argument`.
    public func eyeRectification(_ eye: Eye? = nil) throws(DepzError) -> EyeRectification {
        var e = depz_eye_rectification_t()
        e.struct_size = UInt32(MemoryLayout<depz_eye_rectification_t>.size)
        try check(depz_calibration_eye_rectification(raw, eyeArg(eye), &e))
        return EyeRectification(
            k: withUnsafeBytes(of: e.K) { Array($0.bindMemory(to: Double.self)) },
            d: withUnsafeBytes(of: e.D) { Array($0.bindMemory(to: Double.self)) },
            r: withUnsafeBytes(of: e.R) { Array($0.bindMemory(to: Double.self)) },
            p: withUnsafeBytes(of: e.P) { Array($0.bindMemory(to: Double.self)) },
            width: e.width, height: e.height)
    }

    /// The 3 x 4 projection (row major) of an eye on a pinhole canvas (nil: the canvas's eye). A
    /// view window has none: `unavailable`; without a canvas: `invalid_state`.
    public func canvasProjection(_ eye: Eye? = nil) throws(DepzError) -> [Double] {
        var p = [Double](repeating: 0, count: 12)
        let st = p.withUnsafeMutableBufferPointer { b in depz_calibration_canvas_projection(raw, eyeArg(eye), b.baseAddress) }
        try check(st)
        return p
    }

    /// The canvas's remap of an eye (nil: left); without a canvas: `invalid_state`.
    public func canvasMap(_ eye: Eye? = nil) throws(DepzError) -> CanvasMap {
        let l = try canvasLayout()
        let n = Int(l.canvasWidth) * Int(l.canvasHeight)
        var xy = [Int16](repeating: 0, count: 2 * n)
        var index = [UInt16](repeating: 0, count: n)
        let st = xy.withUnsafeMutableBufferPointer { x in
            index.withUnsafeMutableBufferPointer { i in
                depz_calibration_canvas_map(raw, eyeArg(eye), x.baseAddress, i.baseAddress, n)
            }
        }
        try check(st)
        return CanvasMap(xy: xy, index: index)
    }

    /// A raw eye (BGR8, rows packed, width x height) rectified onto the canvas (nil eye: left):
    /// OpenCV's remap, bilinear, with the canvas's border; the canvas's BGR8 picture, rows packed.
    /// Bytes that are not such a picture: `invalid_argument`; without a canvas: `invalid_state`.
    public func rectify(_ bgr: [UInt8], width: Int32, height: Int32, eye: Eye? = nil) throws(DepzError) -> [UInt8] {
        guard width > 0, height > 0, bgr.count == 3 * Int(width) * Int(height) else {
            throw DepzError(.invalidArgument, "a BGR8 picture of \(width)x\(height) takes \(3 * Int(width) * Int(height)) bytes")
        }
        let l = try canvasLayout()
        var out = [UInt8](repeating: 0, count: 3 * Int(l.canvasWidth) * Int(l.canvasHeight))
        var img = depz_image_t()
        img.struct_size = UInt32(MemoryLayout<depz_image_t>.size)
        img.width = width
        img.height = height
        img.stride_bytes = 3 * width
        img.format = PixelFormat.bgr8.native
        let st = bgr.withUnsafeBytes { b in
            img.data = b.baseAddress
            return out.withUnsafeMutableBytes { o in
                depz_calibration_rectify(raw, eyeArg(eye), &img, o.baseAddress, 3 * l.canvasWidth)
            }
        }
        try check(st)
        return out
    }

    /// Disparity on the canvas (canvas px, width x height, row by row) to depth in metres: z = f *
    /// B / d on a pinhole canvas, on a view window its depth kind (z on a plane, else the range); 0 where d <= 0.1 px
    /// (Python: Calibration.disparity_to_depth). A mono calibration: `unavailable`.
    public func disparityToDepth(_ disparity: [Float], width: Int32, height: Int32) throws(DepzError) -> [Float] {
        try floats(disparity, width, height, 1) { d, o in depz_calibration_disparity_to_depth(raw, d, width, height, o) }
    }

    /// Depth (m, width x height) to points (x, y, z per pixel, row by row) in the rectified frame of
    /// the canvas eye; a map of the canvas's valid size is its valid region (Python:
    /// Calibration.depth_to_point_cloud). A pinhole canvas not made yet: `invalid_state`.
    public func depthToPointCloud(_ depth: [Float], width: Int32, height: Int32) throws(DepzError) -> [Float] {
        try floats(depth, width, height, 3) { d, o in depz_calibration_depth_to_point_cloud(raw, d, width, height, o) }
    }

    private func floats(_ data: [Float], _ width: Int32, _ height: Int32, _ per: Int,
                        _ call: (UnsafePointer<Float>?, UnsafeMutablePointer<Float>?) -> depz_status) throws(DepzError) -> [Float] {
        let n = Int(width) * Int(height)
        guard width > 0, height > 0, data.count == n else {
            throw DepzError(.invalidArgument, "\(data.count) values for a map of \(width)x\(height)")
        }
        var out = [Float](repeating: 0, count: n * per)
        let st = data.withUnsafeBufferPointer { d in
            out.withUnsafeMutableBufferPointer { o in call(d.baseAddress, o.baseAddress) }
        }
        try check(st)
        return out
    }
}

extension Pipeline {
    /// Depth (metres, 0 where none) from a disparity image of this pipeline's canvas, as the
    /// pipeline computes it (width x height of the disparity, row by row). A mono pipeline:
    /// `unavailable`.
    public func disparityToDepth(_ disparity: ImageView) throws(DepzError) -> [Float] {
        guard disparity.format == .f32 else { throw DepzError(.invalidArgument, "a disparity is an f32 image") }
        let w = Int(disparity.width)
        var out = [Float](repeating: 0, count: w * Int(disparity.height))
        let st = disparity.withUnsafeBytes { b in
            var img = depz_image_t()
            img.struct_size = UInt32(MemoryLayout<depz_image_t>.size)
            img.data = b.baseAddress
            img.width = disparity.width
            img.height = disparity.height
            img.stride_bytes = disparity.strideBytes
            img.format = PixelFormat.f32.native
            return out.withUnsafeMutableBufferPointer { o in
                depz_pipeline_disparity_to_depth(raw, &img, o.baseAddress, Int32(4 * w))
            }
        }
        try check(st)
        return out
    }
}
