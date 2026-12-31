// SPDX-License-Identifier: Apache-2.0
// Controls: the settings a pipeline, its stages, a calibration and a camera expose by name
// (Python: Control, ControlSet, pipeline.controls(scope), Calibration.controls).

import CDepz

/// What a control holds (Python: Control.type).
public enum ControlType: Sendable, Equatable, Hashable {
    case int
    case float
    case bool
    /// One of its members (``Control/members``).
    case enumeration
}

/// A control's value: a number (int, float, bool as 0 / 1, a numeric enum) or a text (an enum of
/// words).
public enum ControlValue: Sendable, Equatable, CustomStringConvertible {
    case number(Double)
    case text(String)

    /// A short text for logs (what `print` shows).
    public var description: String {
        switch self {
        case .number(let d): return "\(d)"
        case .text(let s): return s
        }
    }
}

/// One member of an enum control.
public struct EnumMember: Sendable, Equatable {
    /// The value a program sets.
    public let value: ControlValue
    /// Its name for people.
    public let label: String

    public init(value: ControlValue, label: String) {
        self.value = value
        self.label = label
    }
}

/// A control: its description and current value (Python: Control).
public struct Control: Sendable, Equatable {
    /// The identifier within its owner.
    public let name: String
    /// Its name for people.
    public let label: String
    /// "px", "m", "%"; "" unitless.
    public let unit: String
    /// What it holds.
    public let type: ControlType
    /// nil when not bounded or not stepped.
    public let min: Double?
    /// nil when not bounded.
    public let max: Double?
    /// nil when not stepped.
    public let step: Double?
    /// nil: unknown (a camera control that could not be read, a description without a camera).
    public let value: ControlValue?
    /// nil: no default.
    public let defaultValue: ControlValue?
    /// An enum control's members.
    public let members: [EnumMember]
    /// It may be set.
    public let writable: Bool
    /// The automatic switch that gates it; nil none.
    public let autoCompanion: String?
    /// Its value moves while that switch is on.
    public let updatableByAuto: Bool

    /// A control's declaration, for a program's own model or stage (``DepthInferenceBase/controls``,
    /// ``OwnStage/controls``): the library coerces a value set to a model's range, step and members
    /// first; a stage gets it as given.
    public init(name: String, label: String = "", unit: String = "", type: ControlType, min: Double? = nil,
                max: Double? = nil, step: Double? = nil, value: ControlValue?, defaultValue: ControlValue? = nil,
                members: [EnumMember] = [], writable: Bool = true) {
        self.name = name
        self.label = label.isEmpty ? name : label
        self.unit = unit
        self.type = type
        self.min = min
        self.max = max
        self.step = step
        self.value = value
        self.defaultValue = defaultValue
        self.members = members
        self.writable = writable
        autoCompanion = nil
        updatableByAuto = false
    }

    /// The control as the C ABI reports it (its members apart).
    var native: depz_control_t {
        var c = newControl()
        putFixed(name, &c.name)
        putFixed(label, &c.label)
        putFixed(unit, &c.unit)
        switch type {
        case .int: c.type = depz_control_type(DEPZ_CONTROL_INT)
        case .bool: c.type = depz_control_type(DEPZ_CONTROL_BOOL)
        case .enumeration: c.type = depz_control_type(DEPZ_CONTROL_ENUM)
        case .float: c.type = depz_control_type(DEPZ_CONTROL_FLOAT)
        }
        let isText = members.contains { if case .text = $0.value { return true } else { return false } }
            || { if case .text? = value { return true } else { return false } }()
        c.is_text = isText ? 1 : 0
        c.min = min ?? .nan
        c.max = max ?? .nan
        c.step = step ?? .nan
        switch value {
        case .number(let d)?: c.value = d; c.has_value = 1
        case .text(let t)?: putFixed(t, &c.value_text); c.has_value = 1
        case nil: c.has_value = 0
        }
        switch defaultValue {
        case .number(let d)?: c.default_value = d; c.has_default = 1
        case .text(let t)?: putFixed(t, &c.default_text); c.has_default = 1
        case nil: c.has_default = 0
        }
        c.enum_count = Int32(members.count)
        c.writable = writable ? 1 : 0
        return c
    }

    init(_ c: depz_control_t, members: [EnumMember]) {
        func finite(_ d: Double) -> Double? { d.isNaN ? nil : d }
        let isText = c.is_text != 0
        name = fixedString(c.name)
        label = fixedString(c.label)
        unit = fixedString(c.unit)
        switch Int(c.type) {
        case Int(DEPZ_CONTROL_INT): type = .int
        case Int(DEPZ_CONTROL_BOOL): type = .bool
        case Int(DEPZ_CONTROL_ENUM): type = .enumeration
        default: type = .float
        }
        min = finite(c.min)
        max = finite(c.max)
        step = finite(c.step)
        value = c.has_value == 0 ? nil : isText ? .text(fixedString(c.value_text)) : .number(c.value)
        defaultValue = c.has_default == 0 ? nil : isText ? .text(fixedString(c.default_text)) : .number(c.default_value)
        self.members = members
        writable = c.writable != 0
        let companion = fixedString(c.auto_companion)
        autoCompanion = companion.isEmpty ? nil : companion
        updatableByAuto = c.updatable_by_auto != 0
    }
}

/// A text into a fixed char array of a struct: UTF-8, cut at a character boundary to leave the
/// terminating NUL.
func putFixed<T>(_ text: String, _ tuple: inout T) {
    withUnsafeMutableBytes(of: &tuple) { raw in
        raw.initializeMemory(as: UInt8.self, repeating: 0)
        var n = 0
        for ch in text.unicodeScalars {
            let bytes = Array(String(ch).utf8)
            guard n + bytes.count < raw.count else { break }
            for b in bytes { raw[n] = b; n += 1 }
        }
    }
}

/// Control i of a program's own model or stage, for the library.
func writeControl(_ all: [Control], _ i: Int, _ out: UnsafeMutablePointer<depz_control_t>?) throws(DepzError) {
    guard let out, i < all.count else { throw DepzError(.invalidArgument, "no control \(i)") }
    out.pointee = all[i].native
}

/// Member i of the enum control name of a program's own model or stage, for the library.
func writeEnumMember(_ all: [Control], _ name: UnsafePointer<CChar>?, _ i: Int,
                     _ out: UnsafeMutablePointer<depz_enum_member_t>?) throws(DepzError) {
    let n = name.map { String(cString: $0) } ?? ""
    guard let c = all.first(where: { $0.name == n }), let out, i < c.members.count else {
        throw DepzError(.invalidArgument, "no member \(i) of \(n)")
    }
    var m = newEnumMember()
    switch c.members[i].value {
    case .number(let d): m.value = d
    case .text(let t): putFixed(t, &m.value_text)
    }
    putFixed(c.members[i].label, &m.label)
    out.pointee = m
}

func newControl() -> depz_control_t {
    var c = depz_control_t()
    c.struct_size = UInt32(MemoryLayout<depz_control_t>.size)
    return c
}

func enumMember(_ m: depz_enum_member_t, isText: Bool) -> EnumMember {
    EnumMember(value: isText ? .text(fixedString(m.value_text)) : .number(m.value), label: fixedString(m.label))
}

func newEnumMember() -> depz_enum_member_t {
    var m = depz_enum_member_t()
    m.struct_size = UInt32(MemoryLayout<depz_enum_member_t>.size)
    return m
}

/// The controls one owner of a pipeline has (Python: the scope of pipeline.controls(scope)).
public enum ControlScope: Sendable, Equatable, Hashable, CustomStringConvertible {
    case pipeline
    case calibration
    /// A wide-angle calibration's view window (coverage, azimuth_deg, elevation_deg, projection).
    case view
    case camera
    /// The depth stage's model.
    case inference
    /// A filter of the depth stage, by its slug.
    case filter(String)
    /// A program's own stage, by its name.
    case stage(String)

    /// A scope by its name: "pipeline", "calibration", "view", "camera", "inference", "filter:<slug>",
    /// "stage:<name>"; another: `not_found`.
    public init(_ name: String) throws(DepzError) {
        switch name {
        case "pipeline": self = .pipeline
        case "calibration": self = .calibration
        case "view": self = .view
        case "camera": self = .camera
        case "inference": self = .inference
        case _ where name.hasPrefix("filter:"): self = .filter(String(name.dropFirst("filter:".count)))
        case _ where name.hasPrefix("stage:"): self = .stage(String(name.dropFirst("stage:".count)))
        default:
            throw DepzError(.notFound, "unknown control scope '\(name)'; valid: pipeline, calibration, view, camera, "
                                + "stage:<name>, inference, filter:<slug>", details: ["scope": .string(name)])
        }
    }

    /// A short text for logs (what `print` shows).
    public var description: String {
        switch self {
        case .pipeline: return "pipeline"
        case .calibration: return "calibration"
        case .view: return "view"
        case .camera: return "camera"
        case .inference: return "inference"
        case .filter(let s): return "filter:" + s
        case .stage(let s): return "stage:" + s
        }
    }

    var native: (depz_scope, String?) {
        switch self {
        case .pipeline: return (depz_scope(DEPZ_SCOPE_PIPELINE), nil)
        case .calibration: return (depz_scope(DEPZ_SCOPE_CALIBRATION), nil)
        case .view: return (depz_scope(DEPZ_SCOPE_VIEW), nil)
        case .camera: return (depz_scope(DEPZ_SCOPE_CAMERA), nil)
        case .inference: return (depz_scope(DEPZ_SCOPE_INFERENCE), nil)
        case .filter(let s): return (depz_scope(DEPZ_SCOPE_FILTER), s)
        case .stage(let s): return (depz_scope(DEPZ_SCOPE_STAGE), s)
        }
    }
}

/// Automatic exposure for the cleanest picture, the defaults: exposure first, as long as the frame
/// allows, then gain: `pipeline.controls(.camera).setMany(exposureLowNoise)` (Python: EXPOSURE_LOW_NOISE).
public let exposureLowNoise: KeyValuePairs<String, ControlValue> = [
    "auto_exposure": .number(3), "exposure_min_ms": .number(0), "exposure_max_ms": .number(0),
    "gain_min": .number(0), "gain_max": .number(95), "exposure_priority": .number(0),
]

/// Automatic exposure for motion (SLAM, robots, a camera in the hand): gain first, and no exposure
/// longer than one half period of the mains. It only sets these values: change any of them
/// afterwards. Where the camera runs its own automatic, `setMany` returns the limits' names as not
/// applied (Python: EXPOSURE_LOW_BLUR).
public let exposureLowBlur: KeyValuePairs<String, ControlValue> = [
    "auto_exposure": .number(3), "exposure_min_ms": .number(0), "exposure_max_ms": .number(10),
    "gain_min": .number(0), "gain_max": .number(95), "exposure_priority": .number(1),
]

/// Automatic exposure for dark rooms and a camera that stands still: as `exposureLowNoise`, with the
/// longest exposure the camera has, longer than a frame: in the dark fewer frames per second
/// (Python: EXPOSURE_LOW_LIGHT).
public let exposureLowLight: KeyValuePairs<String, ControlValue> = [
    "auto_exposure": .number(3), "exposure_min_ms": .number(0), "exposure_max_ms": .number(80),
    "gain_min": .number(0), "gain_max": .number(95), "exposure_priority": .number(0),
]

/// The controls of one scope of a pipeline (Python: ControlSet): read, and set by name.
public struct ControlSet {
    let pipeline: Pipeline
    /// Whose controls these are.
    public let scope: ControlScope

    private func call<R>(_ body: (depz_scope, UnsafePointer<CChar>?) throws(DepzError) -> R) throws(DepzError) -> R {
        let (sc, owner) = scope.native
        return try withOptionalCString(owner, "scope") { (o) throws(DepzError) -> R in try body(sc, o) }
    }

    private func members(_ c: depz_control_t) throws(DepzError) -> [EnumMember] {
        guard c.enum_count > 0 else { return [] }
        let name = fixedString(c.name)
        var out: [EnumMember] = []
        for i in 0..<Int(c.enum_count) {
            var m = newEnumMember()
            try call { (sc, o) throws(DepzError) in
                try withCString(name, "name") { (n) throws(DepzError) in
                    try check(depz_control_enum_member(pipeline.raw, sc, o, n, i, &m))
                }
            }
            out.append(enumMember(m, isText: c.is_text != 0))
        }
        return out
    }

    /// Every control of the scope, in its order.
    public func all() throws(DepzError) -> [Control] {
        var n = 0
        try call { (sc, o) throws(DepzError) in try check(depz_controls_count(pipeline.raw, sc, o, &n)) }
        var out: [Control] = []
        for i in 0..<n {
            var c = newControl()
            try call { (sc, o) throws(DepzError) in try check(depz_controls_at(pipeline.raw, sc, o, i, &c)) }
            out.append(Control(c, members: try members(c)))
        }
        return out
    }

    /// One control by its name; an unknown one: `not_found`.
    public func get(_ name: String) throws(DepzError) -> Control {
        var c = newControl()
        try call { (sc, o) throws(DepzError) in
            try withCString(name, "name") { (n) throws(DepzError) in try check(depz_control_get(pipeline.raw, sc, o, n, &c)) }
        }
        return Control(c, members: try members(c))
    }

    /// Sets a control (Python: control_set): a number, or a text for an enum of words.
    public func set(_ name: String, _ value: ControlValue) throws(DepzError) {
        try call { (sc, o) throws(DepzError) in
            try withCString(name, "name") { (n) throws(DepzError) in
                switch value {
                case .number(let d): try check(depz_control_set_number(pipeline.raw, sc, o, n, d))
                case .text(let t):
                    try withCString(t, "value") { (v) throws(DepzError) in
                        try check(depz_control_set_text(pipeline.raw, sc, o, n, v))
                    }
                }
            }
        }
    }

    /// Sets several controls, in the order given (Python: set_many); returns the names not
    /// applied (unknown, refused, a bad value), empty when all were. The model's, a filter's and
    /// the rectification's are applied in one step of a running pipeline: no frame shows some of
    /// them changed and the others not. The camera's go in the order a camera needs (the
    /// automatic switches first, then the camera's own order, unknown names last); one that
    /// already reads the value asked for is not written again.
    @discardableResult
    public func setMany(_ values: [(name: String, value: ControlValue)]) throws(DepzError) -> [String] {
        // an object in the order given (JSONValue.object would not keep it)
        let json = "{" + values.map { v in
            let value: JSONValue
            switch v.value {
            case .number(let d): value = .double(d)
            case .text(let t): value = .string(t)
            }
            return JSONValue.string(v.name).description + ":" + value.description
        }.joined(separator: ",") + "}"
        let refused = try call { (sc, o) throws(DepzError) -> String in
            try withCString(json, "values") { (j) throws(DepzError) -> String in
                try ControlSet.refusedOnce(ControlSet.refusedCap(values.map(\.name))) {
                    depz_controls_set_many_json(pipeline.raw, sc, o, j, $0, $1, $2)
                }
            }
        }
        return try ControlSet.names(refused)
    }

    /// ``setMany(_:)`` of a literal: `set.setMany(["mode": .number(2), "block_size": .number(7)])`.
    @discardableResult
    public func setMany(_ values: KeyValuePairs<String, ControlValue>) throws(DepzError) -> [String] {
        try setMany(values.map { (name: $0.key, value: $0.value) })
    }

    /// Every control of the scope back to its default (Python: reset); the names not applied,
    /// empty when all were.
    @discardableResult
    public func reset() throws(DepzError) -> [String] {
        // room for every name the scope lists; a list that cannot be read leaves 64 KiB, and the
        // reset itself says what is wrong (it is called once either way)
        let names = (try? all().map(\.name)) ?? []
        let cap = max(64 * 1024, ControlSet.refusedCap(names))
        let refused = try call { (sc, o) throws(DepzError) -> String in
            try ControlSet.refusedOnce(cap) { depz_controls_reset(pipeline.raw, sc, o, $0, $1, $2) }
        }
        return try ControlSet.names(refused)
    }

    /// Room for a JSON array of these names, each escaped at its longest (\\u00XX per byte),
    /// and the terminating NUL.
    static func refusedCap(_ names: [String]) -> Int {
        2 + names.reduce(0) { $0 + 6 * $1.utf8.count + 3 } + 1
    }

    /// One call of an action that writes the names it did not apply (set_many, reset): never
    /// asked twice, since each call applies the values again. A list longer than cap: the values
    /// are applied but the list is lost (`internal`).
    static func refusedOnce(_ cap: Int,
                            _ action: (UnsafeMutablePointer<CChar>?, Int, UnsafeMutablePointer<Int>) -> depz_status)
        throws(DepzError) -> String {
        var buf = [CChar](repeating: 0, count: cap)
        var needed = 0
        let st = buf.withUnsafeMutableBufferPointer { action($0.baseAddress, cap, &needed) }
        if st == ErrorCode.invalidArgument.rawValue && needed > cap {
            throw DepzError(.internal, "refused list lost: the controls were applied, their refused names need "
                                + "\(needed) bytes of \(cap)", details: ["needed": .int(Int64(needed)), "cap": .int(Int64(cap))])
        }
        try check(st)
        let bytes = buf.prefix { $0 != 0 }.map { UInt8(bitPattern: $0) }
        guard let text = utf8Text(bytes) else {
            throw DepzError(.invalidData, "a text of the library is not UTF-8")
        }
        return text
    }

    private static func names(_ json: String) throws(DepzError) -> [String] {
        guard !json.isEmpty else { return [] }
        return (try JSONValue.parse(json).arrayValue ?? []).map { $0.stringValue ?? $0.description }
    }
}

extension Calibration {
    /// Its controls (rectify_alpha, canvas_fit_mode, ...; Python: Calibration.controls).
    public func controls() throws(DepzError) -> [Control] {
        var n = 0
        try check(depz_calibration_control_count(raw, &n))
        var out: [Control] = []
        for i in 0..<n {
            var c = newControl()
            try check(depz_calibration_control_at(raw, i, &c))
            let name = fixedString(c.name)
            var members: [EnumMember] = []
            for k in 0..<Int(max(0, c.enum_count)) {
                var m = newEnumMember()
                try withCString(name, "name") { (p) throws(DepzError) in
                    try check(depz_calibration_control_enum_member(raw, p, k, &m))
                }
                members.append(enumMember(m, isText: c.is_text != 0))
            }
            out.append(Control(c, members: members))
        }
        return out
    }
}

/// A camera family's controls, without a camera (values unknown; Python: the family's controls).
public func cameraFamilyControls(_ cameraFamily: String) throws(DepzError) -> [Control] {
    try withCString(cameraFamily, "camera_family") { (f) throws(DepzError) in
        var n = 0
        try check(depz_camera_family_controls_count(f, &n))
        var out: [Control] = []
        for i in 0..<n {
            var c = newControl()
            try check(depz_camera_family_control_at(f, i, &c))
            let name = fixedString(c.name)
            var members: [EnumMember] = []
            for k in 0..<Int(max(0, c.enum_count)) {
                var m = newEnumMember()
                try withCString(name, "name") { (p) throws(DepzError) in
                    try check(depz_camera_family_control_enum_member(f, p, k, &m))
                }
                members.append(enumMember(m, isText: c.is_text != 0))
            }
            out.append(Control(c, members: members))
        }
        return out
    }
}
