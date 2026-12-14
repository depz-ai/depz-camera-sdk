// SPDX-License-Identifier: Apache-2.0
// Recalibration of a running pipeline (Python: Pipeline.recalibration -> Recalibration:
// status, configure, trigger, reset_correction, set_reference_distance, history, samples;
// Pipeline.apply_correction(Correction)) and the board this runs on (system_info().board).

import CDepz

/// How much recalibration measures (Python: RecalibrationProfile). nil in a config: this
/// computer's (light on a Raspberry Pi 4, else normal: ``boardInfo()``).
public enum RecalibrationProfile: Sendable, Equatable, Hashable {
    /// Every measurement the matcher can afford.
    case normal
    /// Fewer, cheaper measurements (a small computer).
    case light

    static func native(_ p: RecalibrationProfile?) -> depz_recal_profile {
        switch p {
        case nil: return depz_recal_profile(DEPZ_PROFILE_DEFAULT)
        case .normal?: return depz_recal_profile(DEPZ_PROFILE_NORMAL)
        case .light?: return depz_recal_profile(DEPZ_PROFILE_LIGHT)
        }
    }

    static func of(native p: depz_recal_profile) -> RecalibrationProfile {
        Int(p) == Int(DEPZ_PROFILE_LIGHT) ? .light : .normal
    }
}

/// The terms of a correction (DEPZ_TERM_* bits; Python: the term names "pitch", "roll", "yaw",
/// "ty").
public struct CorrectionTerms: OptionSet, Sendable, Hashable {
    public let rawValue: UInt32
    public init(rawValue: UInt32) { self.rawValue = rawValue }
    public static let pitch = CorrectionTerms(rawValue: UInt32(DEPZ_TERM_PITCH))
    public static let roll = CorrectionTerms(rawValue: UInt32(DEPZ_TERM_ROLL))
    public static let yaw = CorrectionTerms(rawValue: UInt32(DEPZ_TERM_YAW))
    public static let ty = CorrectionTerms(rawValue: UInt32(DEPZ_TERM_TY))
}

/// A correction of the stereo calibration's extrinsics (Python: Correction): the turns of the
/// right eye and its move up or down (as an angle of the baseline), radians; all 0 is the base
/// calibration.
public struct Correction: Sendable, Equatable, Hashable {
    public var pitch: Double
    public var roll: Double
    public var yaw: Double
    public var ty: Double

    public init(pitch: Double = 0, roll: Double = 0, yaw: Double = 0, ty: Double = 0) {
        self.pitch = pitch
        self.roll = roll
        self.yaw = yaw
        self.ty = ty
    }

    /// Every term a finite number.
    public var isFinite: Bool { pitch.isFinite && roll.isFinite && yaw.isFinite && ty.isFinite }
    /// No correction (the base calibration).
    public var isZero: Bool { pitch == 0 && roll == 0 && yaw == 0 && ty == 0 }

    /// The terms in the order pitch, roll, yaw, ty (Python: as_array).
    public var asArray: [Double] { [pitch, roll, yaw, ty] }

    /// From the four terms in the order of ``asArray``; another count: `invalid_argument`
    /// (Python: from_array).
    public init(fromArray a: [Double]) throws(DepzError) {
        guard a.count == 4 else {
            throw DepzError(.invalidArgument, "a correction has four terms (pitch, roll, yaw, ty)",
                            details: ["count": .int(Int64(a.count))])
        }
        self.init(pitch: a[0], roll: a[1], yaw: a[2], ty: a[3])
    }

    /// The row offset at the image centre, / focal length (Python: vertical).
    public var vertical: Double { -pitch }

    /// The disparity offset at the image centre, / focal length: what moves the depth scale
    /// (Python: offset).
    public var offset: Double { yaw }
}

/// What recalibration is doing (Python: RecalibrationState).
public enum RecalibrationState: Sendable, Equatable, Hashable {
    case unavailable, off
    /// No measurement yet.
    case starting
    /// Too few matched points.
    case noTexture
    case aligned
    /// A correction is pending and will be applied.
    case adjusting
    /// A correction is pending and waits for a trigger.
    case drift
    /// Poor, nothing pending: see ``RecalibrationStatus/reason``.
    case misaligned
    /// Too few or too weak matches to judge the alignment (shape grade unknown): no evidence of a misalignment.
    case notEnoughData

    init(native s: depz_recal_state) {
        switch Int(s) {
        case Int(DEPZ_RECAL_STATE_OFF): self = .off
        case Int(DEPZ_RECAL_STATE_STARTING): self = .starting
        case Int(DEPZ_RECAL_STATE_NO_TEXTURE): self = .noTexture
        case Int(DEPZ_RECAL_STATE_ALIGNED): self = .aligned
        case Int(DEPZ_RECAL_STATE_ADJUSTING): self = .adjusting
        case Int(DEPZ_RECAL_STATE_DRIFT): self = .drift
        case Int(DEPZ_RECAL_STATE_MISALIGNED): self = .misaligned
        case Int(DEPZ_RECAL_STATE_NOT_ENOUGH_DATA): self = .notEnoughData
        default: self = .unavailable
        }
    }
}

/// How well the rows of the eyes line up (Python: RecalibrationGrade, the status's shape grade).
public enum RecalibrationGrade: Sendable, Equatable, Hashable {
    case unknown, good, fair, poor

    init(native g: depz_recal_grade) {
        switch Int(g) {
        case Int(DEPZ_GRADE_GOOD): self = .good
        case Int(DEPZ_GRADE_FAIR): self = .fair
        case Int(DEPZ_GRADE_POOR): self = .poor
        default: self = .unknown
        }
    }
}

/// What the depth scale rests on (Python: RecalibrationDistance). A stereo pair shows its rows
/// plainly and its depth scale hardly at all, so this is no grade.
public enum RecalibrationDistance: Sendable, Equatable, Hashable {
    /// Nothing checks the depth scale: the factory's, a stored one, or the tracker's own.
    case unverified
    /// The depth scale was set from a known distance in this run in this run.
    case verified
    /// The tracker sees the depth scale off by more than its bar, and it is not corrected.
    case shifted

    init(native d: depz_recal_distance) {
        switch Int(d) {
        case Int(DEPZ_DISTANCE_VERIFIED): self = .verified
        case Int(DEPZ_DISTANCE_SHIFTED): self = .shifted
        default: self = .unverified
        }
    }
}

/// The recalibration status of a pipeline (Python: RecalibrationStatus).
public struct RecalibrationStatus: Sendable, Equatable {
    /// false for a mono camera or a lens model without support.
    public let available: Bool
    /// status.json "unavailable" code; "" when available.
    public let code: String
    /// The mode in force.
    public let mode: RecalibrationMode
    /// The profile in force.
    public let profile: RecalibrationProfile
    public let state: RecalibrationState
    /// The shape: how well the rows of the two eyes meet, judged against what the active depth model
    /// tolerates (`.unknown` also with state `.notEnoughData`: the measurement cannot judge). It says
    /// nothing of the depth scale: that is `distance`.
    public let shapeGrade: RecalibrationGrade
    /// How far the rows of the two eyes miss each other under the calibration in use (rms over the
    /// image), in pixels of the depth model's input; NaN until measured. `shapeGrade` is given for
    /// this number with two of its sigmas.
    public let rowMisalignmentPx: Double
    /// One-sigma uncertainty of `rowMisalignmentPx`; NaN until measured.
    public let rowUncertaintyPx: Double
    /// The distance: what the depth scale rests on (`verified`: a known distance given in this run;
    /// `shifted`: the tracker sees an offset beyond its bar that is not corrected, see
    /// `distanceShiftPx`; `unverified`: neither). No grade: only a known distance verifies it.
    public let distance: RecalibrationDistance
    /// How far the depth scale is seen off: the disparity offset the tracker sees and has not
    /// corrected (signed), in pixels of the depth model's input at the image centre; NaN while it
    /// sees none it can vouch for (no proof of a right scale: `distance`).
    public let distanceShiftPx: Double
    /// One-sigma uncertainty of `distanceShiftPx` (NaN with it).
    public let distanceUncertaintyPx: Double
    /// `distanceShiftPx` as what it does to the distances: the share of its distance a point near
    /// the image centre is off by, for every metre the depth gives it (signed: positive, the depth
    /// reads too far); NaN with `distanceShiftPx`.
    public let distanceErrorPerM: Double
    public let points: Int32
    /// 0...1.
    public let coverage: Double
    /// The correction in force, in model pixels / degrees.
    public let verticalPx: Double
    public let rollDeg: Double
    public let offsetPx: Double
    /// The correction in force, term by term.
    public let correction: Correction
    /// status.json "reason" code; "" when unavailable.
    public let reason: String
    /// The terms the matches could not vouch for.
    public let unverifiedTerms: CorrectionTerms
    /// status.json "storage" value ("camera", ...), or "not stored: <code>".
    public let storage: String
    public let measurements: Int64
    public let correctionsApplied: Int64
    /// A triggered recalibration runs.
    public let busy: Bool
    public let measureMs: Double
    public let intervalS: Double
    /// Why the last correction could not be put in force (a log line); nil when it was (Python:
    /// RecalibrationStatus.error).
    public let error: String?
}

/// What happened to the correction (Python: RecalibrationEvent.kind).
public enum RecalibrationEventKind: Sendable, Equatable, Hashable {
    /// Continuous mode.
    case auto
    /// A trigger.
    case manual
    /// The stored correction, applied at start.
    case restore
    /// A known distance.
    case reference
    case reset
    /// A correction that did not hold up, taken back.
    case rollback
    case unknown(Int32)

    init(native k: depz_recal_event_kind) {
        switch Int(k) {
        case Int(DEPZ_RECAL_EVENT_AUTO): self = .auto
        case Int(DEPZ_RECAL_EVENT_MANUAL): self = .manual
        case Int(DEPZ_RECAL_EVENT_RESTORE): self = .restore
        case Int(DEPZ_RECAL_EVENT_REFERENCE): self = .reference
        case Int(DEPZ_RECAL_EVENT_RESET): self = .reset
        case Int(DEPZ_RECAL_EVENT_ROLLBACK): self = .rollback
        default: self = .unknown(Int32(k))
        }
    }
}

/// One change of the correction (Python: RecalibrationEvent).
public struct RecalibrationEvent: Sendable, Equatable {
    /// Wall clock, seconds since the epoch.
    public let time: Double
    public let kind: RecalibrationEventKind
    /// NaN when not measured.
    public let beforePx: Double
    public let afterPx: Double
    public let verticalPx: Double
    public let rollDeg: Double
    public let offsetPx: Double
    /// In force after it.
    public let correction: Correction
}

/// One measurement (Python: RecalibrationSample).
public struct RecalibrationSample: Sendable, Equatable {
    /// Wall clock, seconds since the epoch.
    public let time: Double
    /// As `RecalibrationStatus.rowMisalignmentPx` at that time.
    public let rowMisalignmentPx: Double
    /// Its one-sigma uncertainty.
    public let rowUncertaintyPx: Double
    /// The grade given for it (never `.unknown`: only measurements with an estimate are kept).
    public let shapeGrade: RecalibrationGrade
    /// As `RecalibrationStatus.distanceShiftPx` at that time (NaN: no offset seen).
    public let distanceShiftPx: Double
    /// Matched points the estimate rested on.
    public let points: Int32
    /// Share of the image (0...1) that held matched points.
    public let coverage: Double
}

/// A wait as the C ABI's milliseconds (nil: 0, return at once and watch the status).
private func waitMs(_ t: Duration?) -> Int32 { t.map { timeoutMs($0) } ?? 0 }

/// The recalibration of a pipeline (Python: Pipeline.recalibration).
public struct Recalibration {
    let pipeline: Pipeline

    /// The status now.
    public func status() throws(DepzError) -> RecalibrationStatus {
        var s = depz_recal_status_t()
        s.struct_size = UInt32(MemoryLayout<depz_recal_status_t>.size)
        try check(depz_recal_status(pipeline.raw, &s))
        return RecalibrationStatus(
            available: s.available != 0, code: fixedString(s.code),
            mode: RecalibrationMode.of(native: s.mode) ?? .off, profile: RecalibrationProfile.of(native: s.profile),
            state: RecalibrationState(native: s.state), shapeGrade: RecalibrationGrade(native: s.shape_grade),
            rowMisalignmentPx: s.row_misalignment_px, rowUncertaintyPx: s.row_uncertainty_px,
            distance: RecalibrationDistance(native: s.distance), distanceShiftPx: s.distance_shift_px,
            distanceUncertaintyPx: s.distance_uncertainty_px, distanceErrorPerM: s.distance_error_per_m,
            points: s.points, coverage: s.coverage,
            verticalPx: s.vertical_px, rollDeg: s.roll_deg, offsetPx: s.offset_px,
            correction: Correction(pitch: s.correction_pitch, roll: s.correction_roll, yaw: s.correction_yaw, ty: s.correction_ty),
            reason: fixedString(s.reason),
            unverifiedTerms: CorrectionTerms(rawValue: s.unverified_terms), storage: fixedString(s.storage),
            measurements: s.measurements, correctionsApplied: s.corrections_applied, busy: s.busy != 0,
            measureMs: s.measure_ms, intervalS: s.interval_s, error: { let e = fixedString(s.error); return e.isEmpty ? nil : e }())
    }

    /// Why a term could not be vouched for (status.json "unverified" code); nil when it was.
    public func unverifiedReason(_ term: CorrectionTerms) throws(DepzError) -> String? {
        var buf = [CChar](repeating: 0, count: 64)
        let st = buf.withUnsafeMutableBufferPointer { depz_recal_unverified_reason(pipeline.raw, term.rawValue, $0.baseAddress, $0.count) }
        try check(st)
        let s = String(decoding: buf.prefix { $0 != 0 }.map { UInt8(bitPattern: $0) }, as: UTF8.self)
        return s.isEmpty ? nil : s
    }

    /// Changes the recalibration of the running pipeline.
    public func configure(_ config: RecalibrationConfig) throws(DepzError) {
        var c = config.native()
        try check(depz_recal_configure(pipeline.raw, &c))
    }

    /// Recalibrates now: measures a short burst and applies a significant correction, whatever
    /// the mode. wait nil: returns at once (watch the status); else waits up to it (`timeout`).
    /// Whether a correction was applied.
    @discardableResult
    public func trigger(wait: Duration? = nil) throws(DepzError) -> Bool {
        var applied: Int32 = 0
        try check(depz_recal_trigger(pipeline.raw, waitMs(wait), &applied))
        return applied != 0
    }

    /// Reset correction: back to the camera's base calibration, in force at once, and "no correction"
    /// stored in the camera (and its web copy when that is on) in every mode, whatever persist says;
    /// the mode stays (continuous starts over from the base calibration). A recording: `.unavailable`,
    /// details `{"source": "recording"}`.
    public func resetCorrection(wait: Duration? = nil) throws(DepzError) {
        try check(depz_recal_reset(pipeline.raw, waitMs(wait)))
    }

    /// A known distance, to correct the scale: the true one and the one the depth gave.
    public func setReferenceDistance(trueM: Double, measuredM: Double, wait: Duration? = nil) throws(DepzError) {
        try check(depz_recal_set_reference_distance(pipeline.raw, trueM, measuredM, waitMs(wait)))
    }

    /// The changes of the correction since sinceS (seconds since the epoch; 0: all kept).
    public func history(since sinceS: Double = 0) throws(DepzError) -> [RecalibrationEvent] {
        var h: OpaquePointer?
        try check(depz_recal_history_get(pipeline.raw, sinceS, &h))
        guard let h else { return [] }
        defer { depz_recal_history_release(h) }
        var n = 0
        try check(depz_recal_history_count(h, &n))
        var out: [RecalibrationEvent] = []
        for i in 0..<n {
            var e = depz_recal_event_t()
            e.struct_size = UInt32(MemoryLayout<depz_recal_event_t>.size)
            try check(depz_recal_history_at(h, i, &e))
            out.append(RecalibrationEvent(
                time: e.time, kind: RecalibrationEventKind(native: e.kind), beforePx: e.before_px, afterPx: e.after_px,
                verticalPx: e.vertical_px, rollDeg: e.roll_deg, offsetPx: e.offset_px,
                correction: Correction(pitch: e.correction_pitch, roll: e.correction_roll, yaw: e.correction_yaw, ty: e.correction_ty)))
        }
        return out
    }

    /// The measurements since sinceS (seconds since the epoch; 0: all kept).
    public func samples(since sinceS: Double = 0) throws(DepzError) -> [RecalibrationSample] {
        var h: OpaquePointer?
        try check(depz_recal_samples_get(pipeline.raw, sinceS, &h))
        guard let h else { return [] }
        defer { depz_recal_samples_release(h) }
        var n = 0
        try check(depz_recal_samples_count(h, &n))
        var out: [RecalibrationSample] = []
        for i in 0..<n {
            var s = depz_recal_sample_t()
            s.struct_size = UInt32(MemoryLayout<depz_recal_sample_t>.size)
            try check(depz_recal_samples_at(h, i, &s))
            out.append(RecalibrationSample(time: s.time, rowMisalignmentPx: s.row_misalignment_px,
                                           rowUncertaintyPx: s.row_uncertainty_px, shapeGrade: RecalibrationGrade(native: s.shape_grade),
                                           distanceShiftPx: s.distance_shift_px, points: s.points, coverage: s.coverage))
        }
        return out
    }
}

extension RecalibrationConfig {
    func native() -> depz_recal_config_t {
        var c = depz_recal_config_t()
        depz_recal_config_init(&c)
        c.mode = RecalibrationMode.native(mode)
        c.profile = RecalibrationProfile.native(profile)
        c.persist = nativeSwitch(persist)
        c.web_copy = nativeSwitch(webCopy)
        c.held_terms = heldTerms
        return c
    }
}

extension Pipeline {
    /// Its recalibration (Python: Pipeline.recalibration).
    public var recalibration: Recalibration { Recalibration(pipeline: self) }

    /// Puts a correction in force, absolute against the source's calibration (Python:
    /// Pipeline.apply_correction). A term that is not finite: `invalid_argument`; no stereo
    /// calibration: `unavailable`.
    public func applyCorrection(_ c: Correction) throws(DepzError) {
        try check(depz_pipeline_apply_correction(raw, c.pitch, c.roll, c.yaw, c.ty))
    }
}

/// The single-board computer this is (contracts/boards.json; Python: system_info().board and
/// .recalibration_profile).
public struct BoardInfo: Sendable, Equatable {
    /// "rpi4", "rk3588", "jetson"; "" for none.
    public let board: String
    /// The recalibration profile it runs by default.
    public let recalibrationProfile: RecalibrationProfile
}

/// The board this runs on.
public func boardInfo() -> BoardInfo {
    var b = depz_board_info_t()
    b.struct_size = UInt32(MemoryLayout<depz_board_info_t>.size)
    _ = depz_board_info(&b)
    return BoardInfo(board: fixedString(b.board), recalibrationProfile: RecalibrationProfile.of(native: b.recalibration_profile))
}

extension RecalibrationStatus {
    /// ``reason`` as a ``RecalibrationReason``; nil when unavailable (or a code this binding does
    /// not know).
    public var reasonCode: RecalibrationReason? { RecalibrationReason(rawValue: reason) }

    /// ``code`` as a ``RecalibrationUnavailable``; nil when available.
    public var unavailableCode: RecalibrationUnavailable? { RecalibrationUnavailable(rawValue: code) }
}
