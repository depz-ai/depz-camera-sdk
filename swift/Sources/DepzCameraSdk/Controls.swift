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
    case camera
    /// The depth stage's model.
    case inference
    /// A filter of the depth stage, by its slug.
    case filter(String)
    /// A program's own stage, by its name.
    case stage(String)

    /// A scope by its name: "pipeline", "calibration", "camera", "inference", "filter:<slug>",
    /// "stage:<name>"; another: `not_found`.
    public init(_ name: String) throws(DepzError) {
        switch name {
        case "pipeline": self = .pipeline
        case "calibration": self = .calibration
        case "camera": self = .camera
        case "inference": self = .inference
        case _ where name.hasPrefix("filter:"): self = .filter(String(name.dropFirst("filter:".count)))
        case _ where name.hasPrefix("stage:"): self = .stage(String(name.dropFirst("stage:".count)))
        default:
            throw DepzError(.notFound, "unknown control scope '\(name)'; valid: pipeline, calibration, camera, "
                                + "stage:<name>, inference, filter:<slug>", details: ["scope": .string(name)])
        }
    }

    /// A short text for logs (what `print` shows).
    public var description: String {
        switch self {
        case .pipeline: return "pipeline"
        case .calibration: return "calibration"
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
        case .camera: return (depz_scope(DEPZ_SCOPE_CAMERA), nil)
        case .inference: return (depz_scope(DEPZ_SCOPE_INFERENCE), nil)
        case .filter(let s): return (depz_scope(DEPZ_SCOPE_FILTER), s)
        case .stage(let s): return (depz_scope(DEPZ_SCOPE_STAGE), s)
        }
    }
}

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
