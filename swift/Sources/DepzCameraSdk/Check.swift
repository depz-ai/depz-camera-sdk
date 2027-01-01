// SPDX-License-Identifier: Apache-2.0
import CDepz

/// How one line of the self-check came out.
public enum CheckStatus: String, Sendable, CaseIterable {
    /// It is in order.
    case ok
    /// A fact, neither good nor bad.
    case info
    /// Something does not work or may not; the rest does.
    case warn
    /// The SDK cannot do its work here until this is repaired.
    case fail
}

/// One line of the self-check.
public struct CheckItem: Sendable, Equatable {
    /// What was looked at: "engines", "cameras", "camera_access", "model_cache", "disk", ...
    public let id: String
    /// How it came out.
    public let status: CheckStatus
    /// Which case of it, for programs; "" when there is one only.
    public let code: String
    /// A sentence for people.
    public let message: String
    /// The one command that repairs it, or what to do; "" when nothing is wrong.
    public let fix: String
}

/// What `check(expectEngine:cameraScan:)` found.
public struct CheckReport: Sendable, Equatable {
    /// Each thing it looked at.
    public let checks: [CheckItem]
    /// The whole report, as `depz-camera check --json` prints it (schema depz.check/1): also the versions, the
    /// computer, the engines, the cameras and the model folder.
    public let json: String
    /// No check failed.
    public var ok: Bool { !checks.contains { $0.status == .fail } }
}

/// Looks at this computer (Python: check): what is installed for the SDK, what is missing and the one command that
/// repairs it. Writes nothing, uses no network, opens no camera's stream. Blocks a few seconds at most. expectEngine: the
/// engine this installation is for ("cpu", "coreml", "cuda", "tensorrt", ...): not there is a failure; nil: the
/// board's own, else any. cameraScan false: the cameras are listed only.
public func check(expectEngine: String? = nil, cameraScan: Bool = true) throws(DepzError) -> CheckReport {
    let ctx = try context()
    var report: OpaquePointer?
    try withOptionalCString(expectEngine, "expectEngine") { (engine) throws(DepzError) in
        var o = depz_check_options_t()
        depz_check_options_init(&o)
        o.expect_engine = engine
        o.camera_scan = depz_switch(cameraScan ? DEPZ_SWITCH_ON : DEPZ_SWITCH_OFF)
        try check(depz_check(ctx.raw, &o, &report))
    }
    defer { depz_check_report_release(report) }
    var n = 0
    try check(depz_check_report_count(report, &n))
    var checks: [CheckItem] = []
    for i in 0..<n {
        var c = depz_check_item_t()
        c.struct_size = UInt32(MemoryLayout<depz_check_item_t>.size)
        try check(depz_check_report_at(report, i, &c))
        let status = CheckStatus.allCases.indices.contains(Int(c.status)) ? CheckStatus.allCases[Int(c.status)] : .info
        checks.append(CheckItem(id: String(cString: c.id), status: status, code: String(cString: c.code),
                                message: String(cString: c.message), fix: String(cString: c.fix)))
    }
    return CheckReport(checks: checks, json: try text { depz_check_report_json(report, $0, $1, $2) })
}
