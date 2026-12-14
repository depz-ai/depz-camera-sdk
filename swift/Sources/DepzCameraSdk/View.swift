// SPDX-License-Identifier: Apache-2.0
// The view window of a wide-angle camera (Python: depz_camera_sdk.ViewGeometry, ViewRequest and the
// view module's Window; C: depz/base/view.h, contracts/view): a frame's or a calibration's window,
// its mask and outline, and the window's formulas (depz_view_pixel_to_ray, _ray_to_pixel,
// _disparity_to_range).

import CDepz

/// The view window asked of a wide-angle calibration (Python: ViewRequest; the pipeline's scope
/// "view"): its size `coverage` (0 the smallest window, a 40 degree diagonal; 1 the lens's whole
/// common field; clamped to 0 ... 1), its centre's `azimuthDeg` and `elevationDeg`, and the
/// `projection` ("auto", "plane", "cylinder", "sphere" (stereo), "stereographic" (mono)). A number
/// that is not finite or another projection: `invalid_argument`. ``Calibration/withCanvas(width:height:eyeSize:roi:rightShiftPx:eye:view:)``
/// solves it.
public struct ViewRequest: Sendable, Equatable {
    /// The size asked for, clamped to 0 ... 1.
    public let coverage: Double
    /// The window centre's azimuth, degrees (towards +X).
    public let azimuthDeg: Double
    /// The window centre's elevation, degrees (up is +).
    public let elevationDeg: Double
    /// "auto" or one of ``ViewGeometry/projections``.
    public let projection: String

    /// A window request; the defaults are the whole field straight ahead, the projection the camera's.
    public init(coverage: Double = 1.0, azimuthDeg: Double = 0.0, elevationDeg: Double = 0.0,
                projection: String = "auto") throws(DepzError) {
        for (name, v) in [("coverage", coverage), ("azimuth_deg", azimuthDeg), ("elevation_deg", elevationDeg)]
        where !v.isFinite {
            throw DepzError(.invalidArgument, "view \(name) must be a number")
        }
        guard projection == "auto" || ViewGeometry.projections.contains(projection) else {
            throw DepzError(.invalidArgument,
                            "view projection must be one of auto, \(ViewGeometry.projections.joined(separator: ", ")), got '\(projection)'")
        }
        self.coverage = min(1.0, max(0.0, coverage))
        self.azimuthDeg = azimuthDeg
        self.elevationDeg = elevationDeg
        self.projection = projection
    }

    var nativeProjection: Int32 {
        projection == "auto" ? Int32(DEPZ_VIEW_AUTO) : Int32(ViewGeometry.projections.firstIndex(of: projection)! + 1)
    }
}

/// A solved view window (Python: the view module's Window): what maps its pixels to rays. Its
/// `projection`, whether it is a stereo pair's, the canvas size, its centre's angles `theta0` and
/// `phi0` (radians), the angular `pitch` at the centre (radians per pixel, both axes), the
/// `coverage` and its angles through the centre `hRad` and `vRad`; the whole window's size
/// `frameWidth` x `frameHeight` and the images' top-left pixel in it `x0`, `y0` (a region of the
/// window; else the images' size and 0, 0).
public struct ViewWindow: Sendable, Equatable {
    /// "plane", "cylinder", "sphere" or "stereographic".
    public let projection: String
    /// A stereo pair's window (rows are epipolar planes).
    public let stereo: Bool
    /// Canvas width, pixels.
    public let width: Int32
    /// Canvas height, pixels.
    public let height: Int32
    /// The centre's azimuth, radians (stereo: clamped).
    public let theta0: Double
    /// The centre's elevation, radians, in (-pi, pi].
    public let phi0: Double
    /// Radians per pixel at the centre, both axes.
    public let pitch: Double
    /// The size asked for, 0 ... 1.
    public let coverage: Double
    /// The window's angle across, through its centre, radians.
    public let hRad: Double
    /// The window's angle up-down, through its centre, radians.
    public let vRad: Double
    /// The whole window's width, pixels (a region's whole frame; else the canvas's).
    public let frameWidth: Int32
    /// The whole window's height, pixels.
    public let frameHeight: Int32
    /// The images' left column in the whole window (a region's; else 0).
    public let x0: Int32
    /// The images' top row in the whole window.
    public let y0: Int32

    /// The centre column on the images (pixel centres at whole numbers).
    public var cx: Double { Double(frameWidth - 1) / 2 - Double(x0) }
    /// The centre row on the images.
    public var cy: Double { Double(frameHeight - 1) / 2 - Double(y0) }
    /// sqrt(H^2 + V^2), radians.
    public var dRad: Double { (hRad * hRad + vRad * vRad).squareRoot() }
    /// "z" on a plane, else "range".
    public var depthKind: String { projection == "plane" ? "z" : "range" }
}

/// The view window of a packet (``FramePacket/view``) or a calibration's canvas
/// (``Calibration/view()``) on a wide-angle camera (fisheye, EUCM, splined; Python: ViewGeometry):
/// which part of the lens's field the rectified images, the disparity, the depth and the point
/// cloud cover, and how their pixels map to directions. nil on a pinhole calibration (no window).
///
/// Directions are rays of the camera frame, which the window does not move: a stereo pair's
/// rectified frame (the left camera's centre, X along the baseline towards the right camera, Y
/// down, Z forward), a mono camera's own frame. Canvas pixel centres at whole numbers.
public struct ViewGeometry: Sendable {
    /// The projections a window can be: plane, cylinder, sphere (stereo), stereographic (mono),
    /// in the C ABI's order (DEPZ_VIEW_PLANE = 1 ...).
    public static let projections = ["plane", "cylinder", "sphere", "stereographic"]

    /// What the canvas is.
    public let projection: String
    /// The window centre's azimuth, degrees (towards +X).
    public let azimuthDeg: Double
    /// The window centre's elevation, degrees (up is +).
    public let elevationDeg: Double
    /// The size asked for: 0 the smallest window, 1 the lens's whole common field.
    public let coverage: Double
    /// Canvas width, pixels.
    public let width: Int32
    /// Canvas height, pixels.
    public let height: Int32
    /// The window's angle across, through its centre, degrees.
    public let hFovDeg: Double
    /// The window's angle up-down, through its centre, degrees.
    public let vFovDeg: Double
    /// sqrt(H^2 + V^2), degrees: the size the coverage is linear in.
    public let dFovDeg: Double
    /// Canvas pixels per degree at the window centre (both axes).
    public let pxPerDeg: Double
    /// The left eye's raw pixels per degree in the same direction (NaN: not seen); above
    /// ``pxPerDeg`` the window magnifies beyond what the sensor resolves.
    public let lensPxPerDeg: Double
    /// The share of the window's pixels every eye sees (``mask``).
    public let validFraction: Double
    /// Stereo: the depth accuracy at the window's worst seen pixel as a share of straight ahead's;
    /// nil for a mono camera.
    public let edgeAccuracy: Double?
    /// The edge accuracy is below edge_accuracy_warn of contracts/view/view.json.
    public let edgeWarning: Bool
    /// "z": the distance along the window's axis (a plane); "range": from the eye's centre along
    /// the pixel's ray.
    public let depthKind: String
    /// A stereo pair's window.
    public let isStereo: Bool
    /// The baseline, metres (NaN for a mono camera).
    public let baselineM: Double
    /// The disparity offset the right eye's window was moved by (0 without).
    public let rightShiftPx: Int32
    /// height x width, row by row: 1 where every eye sees the pixel (no depth outside), else 0.
    public let mask: [UInt8]
    /// The solved window.
    public let window: ViewWindow
    /// The window's border in the raw left eye, pixels, NaN where the eye does not see it: what a
    /// mini map draws.
    public let outlineLeftPx: [(x: Float, y: Float)]
    /// The raw eye the outline is in.
    public let eyeSize: (width: Int32, height: Int32)
    /// Where the window's centre can be turned to in azimuth, degrees: the lens's common field at
    /// elevation 0 (a stereo pair's within +-89); what an Azimuth slider spans (Python: azimuth_range_deg).
    public let azimuthRangeDeg: (min: Double, max: Double)
    /// Where the window's centre can be turned to in elevation, degrees, at azimuth 0 (Python: elevation_range_deg).
    public let elevationRangeDeg: (min: Double, max: Double)
    /// The smallest off-axis angle (degrees, over the eyes) at which a lens model of the calibration
    /// turns back (a fit extrapolated past the corners its calibration saw); nil when none does within
    /// 179.5 degrees (Python: model_reach_deg).
    public let modelReachDeg: Double?
    /// The window shows directions past `modelReachDeg` in that eye: its picture there is not mapped
    /// by the lens model (a viewer warns; Python: past_model_reach).
    public let pastModelReach: Bool

    let g: depz_view_geometry_t

    init(_ g: depz_view_geometry_t, mask: [UInt8], outline: [Float]) throws(DepzError) {
        let p = Int(g.projection)
        guard p >= 1 && p <= ViewGeometry.projections.count else {
            throw DepzError(.internal, "depz_view_geometry_t: not a view projection: \(p)")
        }
        let name = ViewGeometry.projections[p - 1]
        self.g = g
        projection = name
        azimuthDeg = g.azimuth_deg
        elevationDeg = g.elevation_deg
        coverage = g.coverage
        width = g.width
        height = g.height
        hFovDeg = g.h_fov_deg
        vFovDeg = g.v_fov_deg
        dFovDeg = g.d_fov_deg
        pxPerDeg = g.px_per_deg
        lensPxPerDeg = g.lens_px_per_deg
        validFraction = g.valid_fraction
        edgeAccuracy = g.edge_accuracy.isNaN ? nil : g.edge_accuracy
        edgeWarning = g.edge_warning != 0
        depthKind = Int(g.depth_kind) == Int(DEPZ_VIEW_DEPTH_Z) ? "z" : "range"
        isStereo = g.is_stereo != 0
        baselineM = g.baseline_m
        rightShiftPx = g.right_shift_px
        self.mask = mask
        window = ViewWindow(projection: name, stereo: g.is_stereo != 0, width: g.width, height: g.height,
                            theta0: g.theta0, phi0: g.phi0, pitch: g.pitch, coverage: g.coverage, hRad: g.h_rad,
                            vRad: g.v_rad, frameWidth: g.frame_width, frameHeight: g.frame_height, x0: g.x0, y0: g.y0)
        outlineLeftPx = stride(from: 0, to: outline.count - 1, by: 2).map { (x: outline[$0], y: outline[$0 + 1]) }
        eyeSize = (g.eye_w, g.eye_h)
        azimuthRangeDeg = (g.azimuth_min_deg, g.azimuth_max_deg)
        elevationRangeDeg = (g.elevation_min_deg, g.elevation_max_deg)
        modelReachDeg = g.model_reach_deg.isNaN ? nil : g.model_reach_deg
        pastModelReach = g.past_model_reach != 0
    }

    /// The unit ray (x, y, z) of canvas pixel (u, v), camera frame (Python: pixel_to_ray).
    public func pixelToRay(_ u: Double, _ v: Double) throws(DepzError) -> (x: Double, y: Double, z: Double) {
        var geometry = g
        var r: (Double, Double, Double) = (0, 0, 0)
        let st = withUnsafeMutablePointer(to: &r) { rp in
            rp.withMemoryRebound(to: Double.self, capacity: 3) { depz_view_pixel_to_ray(&geometry, u, v, $0) }
        }
        try check(st)
        return (r.0, r.1, r.2)
    }

    /// The canvas pixel (u, v) of a ray of the camera frame (any length); nil where the window's
    /// projection does not reach it (behind a plane, a stereo azimuth of 90 degrees or more, the
    /// stereographic antipode). It may lie outside the canvas: check 0 <= u < width (Python:
    /// ray_to_pixel, NaN there).
    public func rayToPixel(_ ray: (x: Double, y: Double, z: Double)) throws(DepzError) -> (u: Double, v: Double)? {
        var geometry = g
        var r: (Double, Double, Double) = (ray.x, ray.y, ray.z)
        var u = 0.0, v = 0.0
        var reached: Int32 = 0
        let st = withUnsafePointer(to: &r) { rp in
            rp.withMemoryRebound(to: Double.self, capacity: 3) { depz_view_ray_to_pixel(&geometry, $0, &u, &v, &reached) }
        }
        try check(st)
        return reached != 0 ? (u, v) : nil
    }

    /// The range in metres from the left eye's centre along the ray of pixel (u, v) for a
    /// disparity in canvas pixels (the true one); NaN where there is none (Python:
    /// disparity_to_range). A mono window: `unavailable`.
    public func disparityToRange(_ disparity: Double, _ u: Double, _ v: Double) throws(DepzError) -> Double {
        var geometry = g
        var range = 0.0
        try check(depz_view_disparity_to_range(&geometry, disparity, u, v, &range))
        return range
    }
}

/// A buffer by the C ABI's rule (buf, cap, needed): asks for the size, then reads once. A size
/// that changes between the two calls (grows: the read is refused with the new size; shrinks)
/// is `internal`.
func viewBuffer<T: Numeric>(_ call: (UnsafeMutablePointer<T>?, Int, UnsafeMutablePointer<Int>) -> depz_status)
    throws(DepzError) -> [T] {
    var needed = 0
    let first = call(nil, 0, &needed)
    if first != depzOK && first != ErrorCode.invalidArgument.rawValue { try check(first) }
    if needed == 0 {
        try check(first)
        return []
    }
    var buf = [T](repeating: 0, count: needed)
    var got = 0
    let st = buf.withUnsafeMutableBufferPointer { call($0.baseAddress, needed, &got) }
    if st == ErrorCode.invalidArgument.rawValue && got > needed {
        throw DepzError(.internal, "a view buffer changed size: \(needed) then \(got)")
    }
    try check(st)
    if got != needed { throw DepzError(.internal, "a view buffer changed size: \(needed) then \(got)") }
    return buf
}

/// A frame's or a calibration's window; nil where there is none (`unavailable`: a pinhole one, a
/// frame not rectified).
func viewOf(geometry: (UnsafeMutablePointer<depz_view_geometry_t>) -> depz_status,
            mask: (UnsafeMutablePointer<UInt8>?, Int, UnsafeMutablePointer<Int>) -> depz_status,
            outline: (UnsafeMutablePointer<Float>?, Int, UnsafeMutablePointer<Int>) -> depz_status)
    throws(DepzError) -> ViewGeometry? {
    var g = depz_view_geometry_t()
    g.struct_size = UInt32(MemoryLayout<depz_view_geometry_t>.size)
    let st = geometry(&g)
    if st == ErrorCode.unavailable.rawValue { return nil }
    try check(st)
    return try ViewGeometry(g, mask: try viewBuffer(mask), outline: try viewBuffer(outline))
}

extension FramePacket {
    /// The view window of a wide-angle camera's canvas (fisheye, EUCM, splined) the frame was
    /// rectified onto, with its mask and outline; nil on a pinhole calibration or a frame not
    /// rectified (Python: FramePacket.view).
    public var view: ViewGeometry? {
        get throws(DepzError) {
            let f = frame.raw
            return try viewOf(geometry: { depz_frame_view(f, $0) },
                              mask: { depz_frame_view_mask(f, $0, $1, $2) },
                              outline: { depz_frame_view_outline(f, $0, $1, $2) })
        }
    }
}

extension Calibration {
    /// The view window of a wide-angle calibration's canvas (``withCanvas(width:height:eyeSize:roi:rightShiftPx:eye:view:)``;
    /// fisheye, EUCM, splined); nil on a pinhole calibration. Without a canvas: `invalid_state`.
    public func view() throws(DepzError) -> ViewGeometry? {
        let c = raw
        return try viewOf(geometry: { depz_calibration_view(c, $0) },
                          mask: { depz_calibration_view_mask(c, $0, $1, $2) },
                          outline: { depz_calibration_view_outline(c, $0, $1, $2) })
    }

    /// The coverage (0 to 1) of the view window that is `hFovDeg` degrees across through its centre
    /// (at `azimuthDeg` / `elevationDeg`) on a canvas of `width` x `height`: the largest window not
    /// wider, in the default projection; 1 when even the lens's whole field is not wider. nil on a
    /// pinhole calibration. Needs no canvas. An angle that is not a positive number or a canvas of
    /// no pixels: `invalid_argument` (Python: Calibration.view_coverage).
    public func viewCoverage(hFovDeg: Double, width: Int32, height: Int32, azimuthDeg: Double = 0,
                             elevationDeg: Double = 0) throws(DepzError) -> Double? {
        var coverage = 0.0
        let st = depz_calibration_view_coverage(raw, hFovDeg, width, height, azimuthDeg, elevationDeg, &coverage)
        if st == ErrorCode.unavailable.rawValue { return nil }
        try check(st)
        return coverage
    }

    /// `(azimuthDeg, elevationDeg)` of the view window pointed at what the raw pixel (`x`, `y`) of
    /// `eye` (nil: left) sees: the inverse of the lens model; both NaN where it sees nothing. nil on
    /// a pinhole calibration. Needs no canvas. A coordinate that is not finite or the right eye of a
    /// mono calibration: `invalid_argument` (Python: Calibration.view_direction_of_raw).
    public func viewDirectionOfRaw(x: Double, y: Double, eye: Eye? = nil) throws(DepzError)
        -> (azimuthDeg: Double, elevationDeg: Double)? {
        var az = 0.0, el = 0.0
        let st = depz_calibration_view_direction_of_raw(raw, x, y, depz_eye(eye?.rawValue ?? Int32(DEPZ_EYE_DEFAULT)),
                                                        &az, &el)
        if st == ErrorCode.unavailable.rawValue { return nil }
        try check(st)
        return (az, el)
    }
}
