// SPDX-License-Identifier: Apache-2.0
// A calibration: a value, never changed once made (Python: Calibration).

import CDepz

/// A camera's calibration (its base, the one in force, or one read from its JSON). A change
/// (another size, a control) makes a new one. Immutable, so it may be shared between threads.
public final class Calibration: @unchecked Sendable, CustomStringConvertible {
    let raw: OpaquePointer
    private let info: depz_calibration_info_t

    /// Takes ownership of a reference the library handed out.
    init(owning raw: OpaquePointer?) throws(DepzError) {
        guard let raw else { throw DepzError(.internal, "depz_calibration: a NULL handle with DEPZ_OK") }
        self.raw = raw
        var i = depz_calibration_info_t()
        i.struct_size = UInt32(MemoryLayout<depz_calibration_info_t>.size)
        let st = depz_calibration_info(raw, &i)
        if st != depzOK {
            depz_calibration_release(raw)
            throw DepzError.of(status: st)
        }
        info = i
    }

    deinit { depz_calibration_release(raw) }

    /// A calibration from the SDK calibration JSON (contracts/calibration/sdk_json.md); text that
    /// is not one: `calibration_malformed` (Python: Calibration.from_json).
    public static func fromJSON(_ json: String) throws(DepzError) -> Calibration {
        var raw: OpaquePointer?
        try withCString(json, "json") { (p) throws(DepzError) in try check(depz_calibration_from_json(p, &raw)) }
        return try Calibration(owning: raw)
    }

    /// The SDK calibration JSON (Python: Calibration.to_json).
    public func toJSON() throws(DepzError) -> String {
        try text { depz_calibration_to_json(raw, $0, $1, $2) }
    }

    /// The same calibration for eyes of width x height, the same aspect ratio (Python:
    /// Calibration.rescaled); another aspect ratio: `invalid_argument`.
    public func rescaled(width: Int32, height: Int32) throws(DepzError) -> Calibration {
        var out: OpaquePointer?
        try check(depz_calibration_rescaled(raw, width, height, &out))
        return try Calibration(owning: out)
    }

    /// A new calibration with one control set, coerced as the reference's control_set (Python:
    /// Calibration.control_set; this one is not changed). An unknown control: `not_found`.
    public func settingControl(_ name: String, to value: Double) throws(DepzError) -> Calibration {
        var out: OpaquePointer?
        try withCString(name, "name") { (n) throws(DepzError) in
            try check(depz_calibration_with_control_number(raw, n, value, &out))
        }
        return try Calibration(owning: out)
    }

    /// The same for a control given as text (an enum of words; a number given as text is read as
    /// a number, a text that is no number for a number: `invalid_argument`).
    public func settingControl(_ name: String, to value: String) throws(DepzError) -> Calibration {
        var out: OpaquePointer?
        try withCString(name, "name") { (n) throws(DepzError) in
            try withCString(value, "value") { (v) throws(DepzError) in
                try check(depz_calibration_with_control_text(raw, n, v, &out))
            }
        }
        return try Calibration(owning: out)
    }

    /// Two eyes (else one).
    public var isStereo: Bool { info.is_stereo != 0 }

    /// 0 for a mono calibration.
    public var baselineM: Double { info.baseline_m }

    /// The eye size the calibration is for (width, height).
    public var imageSize: (width: Int32, height: Int32) { (info.image_width, info.image_height) }

    /// "opencv5", "opencv8", "kb4", "eucm", "splined" (contracts/calibration/lens_models.json).
    public var lensModel: String { fixedString(info.lens_model) }

    /// The rectified focal length at the image size, px (a wide-angle model: the lens's px per radian on its axis).
    public var focalNativePx: Double { info.focal_native_px }

    /// The canvas's focal length; NaN without a canvas.
    public var focalCanvasPx: Double { info.focal_canvas_px }

    /// focal x baseline / image width, metres (Python: range_factor_m()): the number that turns a
    /// stereo model's disparity limits into distances at any frame size (depth = rangeFactorM x
    /// frame width / disparity), with the rectified focal length as this calibration is set; nil
    /// for a mono calibration or one without a usable geometry.
    public var rangeFactorM: Double? { info.range_factor_m.isNaN ? nil : info.range_factor_m }

    /// The factor a pipeline rectifying with rectifyAlpha will have (-1: automatic; Python:
    /// range_factor_m(rectify_alpha)); this calibration is not changed. nil as ``rangeFactorM``.
    public func rangeFactorM(rectifyAlpha: Double) throws(DepzError) -> Double? {
        try settingControl("rectify_alpha", to: rectifyAlpha).rangeFactorM
    }

    /// A short text for logs (what `print` shows).
    public var description: String {
        "Calibration(\(lensModel), \(isStereo ? "stereo" : "mono"), \(info.image_width)x\(info.image_height))"
    }
}
