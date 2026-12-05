// SPDX-License-Identifier: Apache-2.0
// The SDK's settings (Python: Settings, configure, current_settings; C: depz_config_t) and the
// native context made of them.

import CDepz
import Synchronization

/// What recalibration does while the pipeline runs (Python: RecalibrationMode).
public enum RecalibrationMode: Sendable, Equatable, Hashable {
    /// Does not measure, correct or restore: the factory calibration.
    case off
    /// Measures; corrects only on a trigger.
    case manual
    /// Measures and corrects by itself.
    case continuous

    static func native(_ mode: RecalibrationMode?) -> depz_recal_mode {
        switch mode {
        case nil: return depz_recal_mode(DEPZ_RECAL_AUTO)
        case .off?: return depz_recal_mode(DEPZ_RECAL_OFF)
        case .manual?: return depz_recal_mode(DEPZ_RECAL_MANUAL)
        case .continuous?: return depz_recal_mode(DEPZ_RECAL_CONTINUOUS)
        }
    }

    static func of(native m: depz_recal_mode) -> RecalibrationMode? {
        switch Int(m) {
        case Int(DEPZ_RECAL_OFF): return .off
        case Int(DEPZ_RECAL_MANUAL): return .manual
        case Int(DEPZ_RECAL_CONTINUOUS): return .continuous
        default: return nil
        }
    }
}

func nativeSwitch(_ on: Bool) -> depz_switch {
    depz_switch(on ? DEPZ_SWITCH_ON : DEPZ_SWITCH_OFF)
}

/// The SDK's settings (contracts/settings.json). Put in force by ``configure(_:)``.
public struct Settings: Sendable, Equatable {
    /// Root folder of the models and the engines' caches; nil: the platform's cache folder.
    public var cacheDir: String?
    /// Server of the calibration web API; "": never ask the web.
    public var calibrationWeb: String
    /// Read and write the calibration correction in the camera.
    public var correctionStore: Bool
    /// The recalibration mode of a pipeline given no recalibration config; nil: continuous for
    /// a live camera, off for a recording.
    public var recalibration: RecalibrationMode?
    /// DEPZ_TERM_* bits auto-recalibration may not change (0: none held).
    public var recalibrationHeldTerms: UInt32

    /// Settings; every argument has the SDK's default.
    public init(cacheDir: String? = nil, calibrationWeb: String = "https://depz.ai", correctionStore: Bool = true,
                recalibration: RecalibrationMode? = nil, recalibrationHeldTerms: UInt32 = 0) {
        self.cacheDir = cacheDir
        self.calibrationWeb = calibrationWeb
        self.correctionStore = correctionStore
        self.recalibration = recalibration
        self.recalibrationHeldTerms = recalibrationHeldTerms
    }

    /// The defaults with the DEPZ_* variables of the environment applied (depz_config_from_env).
    public static func fromEnvironment() throws(DepzError) -> Settings {
        var cfg = depz_config_t()
        depz_config_init(&cfg)
        try check(depz_config_from_env(&cfg))
        var s = Settings()
        if let p = cfg.cache_dir { s.cacheDir = String(cString: p) }
        if let p = cfg.calibration_web { s.calibrationWeb = String(cString: p) }
        s.correctionStore = Int(cfg.correction_store) != Int(DEPZ_SWITCH_OFF)
        s.recalibration = RecalibrationMode.of(native: cfg.recalibration)
        s.recalibrationHeldTerms = cfg.recalibration_held_terms
        return s
    }
}

/// A native context (depz_context): made from one Settings value, shared by what uses it.
/// Every function on a handle may be called from any thread (c_api.md section 5, rule 5) and
/// the context never changes once made.
final class Context: @unchecked Sendable {
    let raw: OpaquePointer

    init(_ raw: OpaquePointer) { self.raw = raw }

    deinit { depz_context_release(raw) }
}

private struct State {
    var settings: Settings
    var made: Context?
}

private let state = Mutex(State(settings: (try? Settings.fromEnvironment()) ?? Settings(), made: nil))

/// Puts the settings in force for what is made from now on (Python: configure). What was made
/// before keeps the context it was made with.
public func configure(_ settings: Settings) {
    state.withLock { st in
        if st.settings != settings {
            st.settings = settings
            st.made = nil
        }
    }
}

/// The settings in force (Python: current_settings).
public func currentSettings() -> Settings {
    state.withLock { $0.settings }
}

/// The native context of the settings in force.
func context() throws(DepzError) -> Context {
    let result: Result<Context, DepzError> = state.withLock { st in
        if let c = st.made { return .success(c) }
        do throws(DepzError) {
            let c = try makeContext(st.settings)
            st.made = c
            return .success(c)
        } catch {
            return .failure(error)
        }
    }
    return try result.get()
}

private func makeContext(_ s: Settings) throws(DepzError) -> Context {
    let strings = CStrings()
    var cfg = depz_config_t()
    depz_config_init(&cfg)
    if let d = s.cacheDir { cfg.cache_dir = try strings.add(d, "cache_dir") }
    cfg.calibration_web = try strings.add(s.calibrationWeb, "calibration_web")
    cfg.correction_store = nativeSwitch(s.correctionStore)
    cfg.recalibration = RecalibrationMode.native(s.recalibration)
    cfg.recalibration_held_terms = s.recalibrationHeldTerms
    var raw: OpaquePointer?
    try withExtendedLifetime(strings) { () throws(DepzError) in try check(depz_context_create(&cfg, &raw)) }
    guard let raw else { throw DepzError(.internal, "depz_context_create: NULL with DEPZ_OK") }
    return Context(raw)
}

/// The native library's version (semver).
public func version() -> String { staticString(depz_version()) }

/// The C ABI version this binding was built for.
public let apiVersion: Int32 = Int32(DEPZ_API_VERSION)

/// The host clock frame times are on, ns (Python: host_clock_ns).
public func hostClockNs() -> Int64 { depz_host_clock_ns() }

/// The SDK's cache root (Python: get_cache_dir).
public func cacheDir() throws(DepzError) -> String {
    let ctx = try context()
    return try text { depz_context_cache_dir(ctx.raw, $0, $1, $2) }
}
