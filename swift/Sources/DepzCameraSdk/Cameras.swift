// SPDX-License-Identifier: Apache-2.0
// Cameras: identity is the serial (Python: scan_cameras, find_camera, CameraStatus, CameraInfo,
// CaptureMode, camera_model_of_serial, CameraModel).

import CDepz

/// What an attached camera can be used for (Python: CameraStatus's state).
public enum CameraState: Sendable, Equatable, Hashable {
    /// The SDK opens it.
    case usable
    /// Old firmware (legacy_camera): usable after an update.
    case needsUpdate
    /// No update helps; the code says why.
    case unusable
    /// Another program is writing the camera now (its firmware, name, calibration or a correction:
    /// it holds the camera's write lock); nothing of it was read. Not broken, and not to be updated:
    /// look again when the write is over (code `cameraBusy`).
    case busy

    /// The C ABI's DEPZ_CAMERA_* value; an unknown value is `.unusable`.
    init(cState: Int) {
        switch cState {
        case Int(DEPZ_CAMERA_USABLE): self = .usable
        case Int(DEPZ_CAMERA_NEEDS_UPDATE): self = .needsUpdate
        case Int(DEPZ_CAMERA_BUSY): self = .busy
        default: self = .unusable
        }
    }
}

/// Where a camera's calibration came from (Python: CameraInfo.calibration_source).
public enum CalibrationSource: Sendable, Equatable, Hashable {
    /// The word in the camera's USB name (schemes 5 and 8).
    case name
    /// The camera's flash record (schemes 51, 81, 30, ...).
    case flash
    /// The web copy, by serial and calibration number.
    case web
    /// The camera's first pictures (a Varius from firmware 8 on, a Varius V from 7 on, a Clarity from 2 on, a Minima from 5 on).
    case frames
    /// This computer's copy of a calibration the first pictures or the web gave before (``Settings/calibrationCache``).
    case cache

    init?(native s: Int32) {
        switch Int(s) {
        case Int(DEPZ_CALIBRATION_SOURCE_NAME): self = .name
        case Int(DEPZ_CALIBRATION_SOURCE_FLASH): self = .flash
        case Int(DEPZ_CALIBRATION_SOURCE_WEB): self = .web
        case Int(DEPZ_CALIBRATION_SOURCE_FRAMES): self = .frames
        case Int(DEPZ_CALIBRATION_SOURCE_CACHE): self = .cache
        default: return nil
        }
    }
}

/// One attached camera and what it can be used for (Python: CameraStatus).
public struct CameraStatus: Sendable {
    /// "" for a unit that shows none.
    public let serial: String
    /// "DEPZ Varius"; "" when it names none.
    public let name: String
    /// What it can be used for.
    public let state: CameraState
    /// nil for a usable camera, else why not.
    public let code: ErrorCode?
    /// The resolved camera, when usable.
    public let camera: CameraInfo?
}

/// One capture mode the SDK offers (Python: CaptureMode with its ModeGeometry).
public struct CaptureMode: Sendable, Equatable {
    /// "640x360@30/MJPG/stereo": a stable key.
    public let slug: String
    /// The raw frame (side by side for stereo).
    public let width: Int32
    /// The raw frame, px.
    public let height: Int32
    /// One eye, px.
    public let eyeWidth: Int32
    /// One eye, px.
    public let eyeHeight: Int32
    /// The rate asked for, not the rate delivered.
    public let fps: Double
    /// "MJPG", "YUYV".
    public let fourcc: String
    /// Two eyes side by side.
    public let stereo: Bool
    /// The camera's default mode.
    public let isDefault: Bool
    /// Sensor pixels per frame pixel.
    public let scaleX: Double
    /// Sensor rows per frame row.
    public let scaleY: Double
    /// The part shown, in sensor pixels.
    public let cropX: Double
    /// The first sensor row shown.
    public let cropY: Double
    /// A single-eye mode of a two-eye camera: "left", "right"; "" otherwise.
    public let eye: String
    /// "native", "scale" (a removed mode's "anisotropic", "crop", "crop_anisotropic").
    public let kind: String

    /// A single-eye (mono) mode.
    public var mono: Bool { !stereo }

    init(_ m: depz_mode_t) {
        slug = fixedString(m.slug)
        width = m.width
        height = m.height
        eyeWidth = m.eye_width
        eyeHeight = m.eye_height
        fps = m.fps
        fourcc = fixedString(m.fourcc)
        stereo = m.stereo != 0
        isDefault = m.is_default != 0
        scaleX = m.scale_x
        scaleY = m.scale_y
        cropX = m.crop_x
        cropY = m.crop_y
        eye = fixedString(m.eye)
        kind = fixedString(m.kind)
    }
}

func newMode() -> depz_mode_t {
    var m = depz_mode_t()
    m.struct_size = UInt32(MemoryLayout<depz_mode_t>.size)
    return m
}

/// A resolved camera: identity, capture modes, calibration. A value: holds no device open
/// (Python: CameraInfo).
public final class CameraInfo: @unchecked Sendable, CustomStringConvertible {
    let raw: OpaquePointer
    let context: Context   // the one it was found in, which its source runs in
    private let info: depz_camera_info_t

    init(owning raw: OpaquePointer?, in context: Context) throws(DepzError) {
        guard let raw else { throw DepzError(.internal, "depz_camera: a NULL handle with DEPZ_OK") }
        self.raw = raw
        self.context = context
        var i = depz_camera_info_t()
        i.struct_size = UInt32(MemoryLayout<depz_camera_info_t>.size)
        let st = depz_camera_info(raw, &i)
        if st != depzOK {
            depz_camera_release(raw)
            throw DepzError.of(status: st)
        }
        info = i
    }

    deinit { depz_camera_release(raw) }

    /// The bare serial ("VRX6L1PSJ4"): the camera's identity.
    public var serial: String { fixedString(info.serial) }
    /// The camera's USB name.
    public var name: String { fixedString(info.name) }
    /// "varius", "minima", "clarity", "odin", "odin_mini".
    public var cameraFamily: String { fixedString(info.camera_family) }
    /// The left and the right eye's turn: 0, 90, -90 (a Varius V: the SDK turns its eyes), by the
    /// camera's model and its firmware.
    public var eyeRotationsDeg: [Int32] { [info.eye_rotations_deg.0, info.eye_rotations_deg.1] }
    /// The camera sends its left eye in the right half of the frame (the Ultra Short Varius V).
    public var eyesSwapped: Bool { info.eyes_swapped != 0 }
    /// Two eyes.
    public var isStereo: Bool { info.is_stereo != 0 }
    /// F of the name's "<serial>-<F>-<N>-<V>"; nil when not known.
    public var firmware: Int32? { info.has_firmware != 0 ? info.firmware : nil }
    /// N: 1 the factory's, then counting up; nil when not known.
    public var calibrationNumber: Int32? { info.has_calibration_number != 0 ? info.calibration_number : nil }
    /// V: 5, 8, 51, 81, ...; nil when not known.
    public var calibrationScheme: Int32? { info.has_calibration_scheme != 0 ? info.calibration_scheme : nil }
    /// The calibration record's CRC as read, 4 hexadecimal digits in lower case; nil when not
    /// known (Python: CameraInfo.calibration_crc).
    public var calibrationCrc: String? { let c = fixedString(info.calibration_crc); return c.isEmpty ? nil : c }
    /// Where the calibration came from; nil when not known (Python: CameraInfo.calibration_source).
    public var calibrationSource: CalibrationSource? { CalibrationSource(native: info.calibration_source) }

    /// The capture modes the SDK offers.
    public func modes() throws(DepzError) -> [CaptureMode] {
        var n = 0
        try check(depz_camera_mode_count(raw, &n))
        var out: [CaptureMode] = []
        for i in 0..<n {
            var m = newMode()
            try check(depz_camera_mode_at(raw, i, &m))
            out.append(CaptureMode(m))
        }
        return out
    }

    /// The default capture mode.
    public func mode() throws(DepzError) -> CaptureMode? {
        try modes().first { $0.isDefault }
    }

    /// The camera's base calibration (Python: CameraInfo.base_calibration).
    public func baseCalibration() throws(DepzError) -> Calibration {
        var out: OpaquePointer?
        try check(depz_camera_calibration(raw, &out))
        return try Calibration(owning: out)
    }

    /// A short text for logs (what `print` shows).
    public var description: String { "CameraInfo(\(serial), \(name), \(cameraFamily))" }
}

func scanOptions(web: Bool) -> depz_scan_options_t {
    var o = depz_scan_options_t()
    depz_scan_options_init(&o)
    o.web = web ? 1 : 0
    return o
}

/// Every attached DEPZ camera, usable or not, with why not (Python: scan_cameras). web false: no
/// network for this call, the calibration from the camera alone (Python: web=False).
public func scanCameras(web: Bool = true) throws(DepzError) -> [CameraStatus] {
    let ctx = try context()
    var list: OpaquePointer?
    var options = scanOptions(web: web)
    try check(depz_scan_cameras_with_options(ctx.raw, &options, &list))
    guard let list else { throw DepzError(.internal, "depz_scan_cameras: NULL with DEPZ_OK") }
    defer { depz_camera_list_release(list) }
    var n = 0
    try check(depz_camera_list_count(list, &n))
    var out: [CameraStatus] = []
    for i in 0..<n {
        var s = depz_camera_status_t()
        s.struct_size = UInt32(MemoryLayout<depz_camera_status_t>.size)
        try check(depz_camera_list_status(list, i, &s))
        let state = CameraState(cState: Int(s.state))
        var camera: CameraInfo?
        if state == .usable {
            var c: OpaquePointer?
            try check(depz_camera_list_camera(list, i, &c))
            camera = try CameraInfo(owning: c, in: ctx)
        }
        out.append(CameraStatus(serial: fixedString(s.serial), name: fixedString(s.name), state: state,
                                code: ErrorCode(rawValue: s.code), camera: camera))
    }
    return out
}

/// One attached DEPZ camera as the system lists it, found without opening or reading it (Python:
/// AttachedCamera).
public struct AttachedCamera: Sendable, Equatable {
    /// As its USB descriptor gives it ("DEPZ Minima"); "" none.
    public let name: String
    /// As its USB descriptor gives it; "" none.
    public let serial: String
    /// The system's name of its capture device, for people (Linux /dev/videoN; Windows the
    /// DirectShow name; macOS the AVFoundation index).
    public let device: String
    /// The system's id of it.
    public let osId: String
    /// Linux: whether this user may open it; nil where the system does not tell without opening.
    public let accessible: Bool?
}

/// The attached DEPZ cameras as the system lists them, WITHOUT opening or reading any (no flash,
/// no web): enumeration and USB descriptors alone; whether the SDK can use one is
/// ``scanCameras()``'s answer. A system the library cannot list yet gives an empty list (Python:
/// system_info(list_cameras=True).cameras).
public func listCameras() throws(DepzError) -> [AttachedCamera] {
    let ctx = try context()
    var list: OpaquePointer?
    try check(depz_list_cameras(ctx.raw, &list))
    guard let list else { throw DepzError(.internal, "depz_list_cameras: NULL with DEPZ_OK") }
    defer { depz_attached_list_release(list) }
    var n = 0
    try check(depz_attached_list_count(list, &n))
    var out: [AttachedCamera] = []
    for i in 0..<n {
        var a = depz_attached_camera_t()
        a.struct_size = UInt32(MemoryLayout<depz_attached_camera_t>.size)
        try check(depz_attached_list_at(list, i, &a))
        out.append(AttachedCamera(name: fixedString(a.name), serial: fixedString(a.serial), device: fixedString(a.device),
                                  osId: fixedString(a.os_id), accessible: a.accessible < 0 ? nil : a.accessible != 0))
    }
    return out
}

/// The attached camera with this serial (letter case ignored); nil: the first usable one. None
/// found: `camera_not_found` (Python: find_camera).
public func findCamera(_ serial: String? = nil, web: Bool = true) throws(DepzError) -> CameraInfo {
    let ctx = try context()
    var raw: OpaquePointer?
    var options = scanOptions(web: web)
    try withOptionalCString(serial, "serial") { (s) throws(DepzError) in
        try check(depz_find_camera_with_options(ctx.raw, s, &options, &raw))
    }
    return try CameraInfo(owning: raw, in: ctx)
}

/// The calibration of the attached camera with this serial (nil: the first usable one), without
/// starting a pipeline. `corrected` (the default): the base calibration with the camera's stored
/// correction in force - the calibration a pipeline started on the camera rectifies with before its
/// first measurement; no stored correction (see `storedCorrection`) is no error: the base
/// calibration. `corrected` false: the base calibration. Only reads. Errors: `findCamera`'s
/// (Python: camera_calibration).
public func cameraCalibration(serial: String? = nil, corrected: Bool = true) throws(DepzError) -> Calibration {
    let camera = try findCamera(serial)
    if !corrected { return try camera.baseCalibration() }
    var out: OpaquePointer?
    try check(depz_camera_corrected_calibration(camera.raw, &out))
    return try Calibration(owning: out)
}

/// The correction stored for the attached camera with this serial (nil: the first usable one),
/// without a pipeline: the correction (radians) a started pipeline puts in force, or nil. Read as a
/// pipeline reads it: the camera's storage controls, the web copy only when they hold no valid
/// correction for this base. nil ("no correction"): never written, a stored zero (what
/// `clearCorrection` and a reset store), nothing valid in the camera nor on the web, a correction
/// too large to be real; also a camera that keeps none (mono, a lens model without
/// recalibration, usbfs, the correction store off). Only reads. Errors: `findCamera`'s
/// (Python: stored_correction).
public func storedCorrection(serial: String? = nil) throws(DepzError) -> Correction? {
    let camera = try findCamera(serial)
    var stored: Int32 = 0
    var t: (Double, Double, Double, Double) = (0, 0, 0, 0)
    let st = withUnsafeMutableBytes(of: &t) { buf in
        depz_camera_stored_correction(camera.raw, &stored, buf.baseAddress!.assumingMemoryBound(to: Double.self))
    }
    try check(st)
    if stored == 0 { return nil }
    return Correction(pitch: t.0, roll: t.1, yaw: t.2, ty: t.3)
}

/// Erases the correction stored for the attached camera with this serial (nil: the first usable
/// one), without a pipeline: stores "no correction" exactly as a reset of recalibration stores it
/// (the camera's storage controls during a short stream of its own, and its web copy, waited for
/// a few seconds). A camera that holds none is cleared all the same. Errors: `findCamera`'s;
/// `camera_busy`; `unavailable` where nothing can be stored (details reason "mono",
/// "lens_model", "no_store", "no_place"); `io_error` when the camera did not take the write
/// (Python: clear_correction).
public func clearCorrection(serial: String? = nil) throws(DepzError) {
    let camera = try findCamera(serial)
    try check(depz_camera_clear_correction(camera.raw))
}

/// One camera model of the product catalog (Python: CameraModel).
public struct CameraModel: Sendable, Equatable {
    /// The catalog's variant id: "v_BC6C".
    public let id: String
    /// The sku of today.
    public let sku: String
    /// The skus it had before.
    public let formerSkus: [String]
    /// A valid serial is this prefix and exactly 8 of A-Z 0-9.
    public let serialPrefix: String
    /// "varius", "minima", "clarity", "odin", "odin_mini".
    public let cameraFamily: String
    /// The family's firmware image (a Varius V: "varius").
    public let firmwareImage: String
    /// 4 lower-case hex digits.
    public let usbPid: String
    /// The left and the right eye's turn: 0, 90, -90 (a Varius V), both 0 or both turned; of sensors
    /// that send the picture as they are mounted. A firmware can turn one of them: a camera's own
    /// are its info's.
    public let eyeRotationsDeg: [Int32]
    /// The left eye arrives in the right half of the frame (the Ultra Short Varius V).
    public let eyesSwapped: Bool
    /// One eye.
    public let mono: Bool
    /// "narrow" ... "panoptic".
    public let lensClass: String
    /// NaN: mono, or none in the catalog.
    public let baselineM: Double
    /// The catalog's full model name.
    public let name: String
    /// The name without kind words and version.
    public let shortName: String

    public static func == (a: CameraModel, b: CameraModel) -> Bool {
        a.id == b.id && a.sku == b.sku && a.formerSkus == b.formerSkus && a.serialPrefix == b.serialPrefix
            && a.cameraFamily == b.cameraFamily && a.firmwareImage == b.firmwareImage && a.usbPid == b.usbPid
            && a.eyeRotationsDeg == b.eyeRotationsDeg && a.eyesSwapped == b.eyesSwapped && a.mono == b.mono && a.lensClass == b.lensClass
            && (a.baselineM == b.baselineM || (a.baselineM.isNaN && b.baselineM.isNaN))
            && a.name == b.name && a.shortName == b.shortName
    }
}

private func modelOf(_ call: (UnsafeMutablePointer<depz_camera_model_t>) -> depz_status) throws(DepzError) -> CameraModel? {
    var m = depz_camera_model_t()
    m.struct_size = UInt32(MemoryLayout<depz_camera_model_t>.size)
    let st = call(&m)
    if st == ErrorCode.notFound.rawValue { return nil }
    try check(st)
    let id = fixedString(m.id)
    var former: [String] = []
    for i in 0..<max(0, Int(m.former_sku_count)) {
        former.append(try withCString(id, "id") { (p) throws(DepzError) in
            try text { depz_camera_model_former_sku(p, i, $0, $1, $2) }
        })
    }
    return CameraModel(id: id, sku: fixedString(m.sku), formerSkus: former, serialPrefix: fixedString(m.serial_prefix),
                       cameraFamily: fixedString(m.camera_family), firmwareImage: fixedString(m.firmware_image),
                       usbPid: fixedString(m.usb_pid), eyeRotationsDeg: [m.eye_rotations_deg.0, m.eye_rotations_deg.1],
                       eyesSwapped: m.eyes_swapped != 0, mono: m.mono != 0,
                       lensClass: fixedString(m.lens_class), baselineM: m.baseline_m, name: fixedString(m.name),
                       shortName: fixedString(m.short_name))
}

/// The model a valid serial names; nil for a serial that is not valid (Python:
/// camera_model_of_serial).
public func cameraModel(ofSerial serial: String) throws(DepzError) -> CameraModel? {
    try withCString(serial, "serial") { (s) throws(DepzError) in try modelOf { depz_camera_model_of_serial(s, $0) } }
}

/// The model of a USB product id, 4 hex digits in any case (Python: camera_model_of_pid).
public func cameraModel(ofPid pid: String) throws(DepzError) -> CameraModel? {
    try withCString(pid, "pid") { (s) throws(DepzError) in try modelOf { depz_camera_model_of_pid(s, $0) } }
}

/// The model of a catalog sku, of today or a former one (Python: camera_model_of_sku).
public func cameraModel(ofSku sku: String) throws(DepzError) -> CameraModel? {
    try withCString(sku, "sku") { (s) throws(DepzError) in try modelOf { depz_camera_model_of_sku(s, $0) } }
}

/// A camera family's mode by its slug (Python: CameraSpec.get_mode). One the firmware advertises
/// that the SDK does not offer: `mode_not_offered`; a slug or family there is none of: `not_found`.
public func cameraFamilyMode(_ cameraFamily: String, _ slug: String) throws(DepzError) -> CaptureMode {
    var m = newMode()
    try withCString(cameraFamily, "camera_family") { (f) throws(DepzError) in
        try withCString(slug, "slug") { (s) throws(DepzError) in try check(depz_camera_family_mode(f, s, &m)) }
    }
    return CaptureMode(m)
}

/// A camera family's offered capture modes, without a camera (Python: camera_family_modes).
public func cameraFamilyModes(_ cameraFamily: String) throws(DepzError) -> [CaptureMode] {
    try withCString(cameraFamily, "camera_family") { (f) throws(DepzError) in
        var n = 0
        try check(depz_camera_family_modes_count(f, &n))
        var out: [CaptureMode] = []
        for i in 0..<n {
            var m = newMode()
            try check(depz_camera_family_mode_at(f, i, &m))
            out.append(CaptureMode(m))
        }
        return out
    }
}
