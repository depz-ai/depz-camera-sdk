// SPDX-License-Identifier: Apache-2.0
// The SDK's settings (Python: Settings, configure, current_settings; C: depz_config_t) and the
// native context made of them.

import CDepz
#if canImport(Glibc)
import Glibc
#elseif canImport(Musl)
import Musl
#elseif canImport(Android)
import Android
#elseif canImport(Darwin)
import Darwin
#elseif canImport(ucrt)
import ucrt
#endif

/// What recalibration does while the pipeline runs (Python: RecalibrationMode).
public enum RecalibrationMode: Sendable, Equatable, Hashable {
    /// Keeps the stored correction in force and does not change it; only watches (status misalignment, every few seconds).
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

/// How the SDK reaches cameras on Linux (``Settings/linuxBackend``; other systems ignore it)
/// (Python: Settings.linux_backend).
public enum LinuxBackend: String, Sendable, Equatable, Hashable, CaseIterable {
    /// The uvcvideo driver's video nodes (the default).
    case v4l2
    /// The USB device itself (/dev/bus/usb) with the SDK's own UVC code; read only: nothing is
    /// written into a camera, no stored correction is read or written.
    case usbfs

    var native: depz_linux_backend {
        depz_linux_backend(self == .usbfs ? DEPZ_LINUX_BACKEND_USBFS : DEPZ_LINUX_BACKEND_V4L2)
    }

    static func of(native b: depz_linux_backend) -> LinuxBackend {
        Int(b) == Int(DEPZ_LINUX_BACKEND_USBFS) ? .usbfs : .v4l2
    }
}

/// The SDK's settings (contracts/settings.json). Put in force by ``configure(_:)``.
public struct Settings: Sendable, Equatable {
    /// Root folder of the models and the engines' caches; nil: the platform's cache folder.
    public var cacheDir: String?
    /// Root folder of what this device keeps of the cameras: calibrations (calibrations/) and corrections
    /// (corrections/), which may exist nowhere else. Emptying the cache folder does not delete
    /// it; nil: the platform's data folder (Library/Application Support/depz).
    public var dataDir: String?
    /// Use the calibration website: read a camera's calibration and correction there when the camera itself
    /// does not give them, and send it a copy of a new correction. false: nothing is read from it or sent to
    /// it (DEPZ_CALIBRATION_WEB).
    public var calibrationWeb: Bool
    /// Address of the calibration website, http or https; empty or no such address makes every call that
    /// needs the settings throw `invalid_argument`, also while the website is off (DEPZ_CALIBRATION_WEB_URL).
    public var calibrationWebURL: String
    /// Seconds one request to the website may take, all of it: name lookup, connection, answer; also what one
    /// look at the attached cameras waits for the website in all. Above 0 (DEPZ_CALIBRATION_WEB_TIMEOUT_S).
    public var calibrationWebTimeout: Double
    /// Keep a calibration that came from the camera's first pictures or the website on this device (data
    /// folder, calibrations/) and read it there while the camera's name says it is the same one
    /// (DEPZ_CALIBRATION_CACHE).
    public var calibrationCache: Bool
    /// Keep the camera's correction on this device too (data folder, corrections/) and read it there when the
    /// camera holds none (DEPZ_CORRECTION_LOCAL_COPY).
    public var correctionLocalCopy: Bool
    /// Read and write the calibration correction in the camera.
    public var correctionStore: Bool
    /// The recalibration mode of a pipeline given no recalibration config; nil: continuous for
    /// a live camera, off for a recording.
    public var recalibration: RecalibrationMode?
    /// DEPZ_TERM_* bits auto-recalibration may not change (0: none held).
    public var recalibrationHeldTerms: UInt32
    /// How the SDK reaches cameras on Linux (DEPZ_LINUX_BACKEND; other systems ignore it).
    public var linuxBackend: LinuxBackend
    /// Time a live camera's frames by its own clock (``FrameTiming/timeSource`` "device_clock"); false:
    /// every frame by its arrival, with a larger uncertainty; nil: on on Linux; on macOS, where the
    /// clock is read by command, for a Clarity only: about 80 % of its frames have the camera's time, the others say
    /// "arrival" (DEPZ_CAMERA_CLOCK).
    public var cameraClock: Bool?
    /// How the SDK's own progress line is shown (DEPZ_PROGRESS).
    public var progress: ProgressMode

    /// Settings; every argument has the SDK's default.
    public init(cacheDir: String? = nil, dataDir: String? = nil, calibrationWeb: Bool = true,
                calibrationWebURL: String = "https://depz.ai", calibrationWebTimeout: Double = 2.0,
                calibrationCache: Bool = true, correctionLocalCopy: Bool = true, correctionStore: Bool = true,
                recalibration: RecalibrationMode? = nil, recalibrationHeldTerms: UInt32 = 0,
                linuxBackend: LinuxBackend = .v4l2, cameraClock: Bool? = nil,
                progress: ProgressMode = .auto) {
        self.progress = progress
        self.cameraClock = cameraClock
        self.linuxBackend = linuxBackend
        self.cacheDir = cacheDir
        self.dataDir = dataDir
        self.calibrationWeb = calibrationWeb
        self.calibrationWebURL = calibrationWebURL
        self.calibrationWebTimeout = calibrationWebTimeout
        self.calibrationCache = calibrationCache
        self.correctionLocalCopy = correctionLocalCopy
        self.correctionStore = correctionStore
        self.recalibration = recalibration
        self.recalibrationHeldTerms = recalibrationHeldTerms
    }

    /// The defaults with the DEPZ_* variables of the environment applied (depz_config_from_env).
    public static func fromEnv() throws(DepzError) -> Settings {
        var cfg = depz_config_t()
        depz_config_init(&cfg)
        try check(depz_config_from_env(&cfg))
        var s = Settings()
        if let p = cfg.cache_dir { s.cacheDir = String(cString: p) }
        if let p = cfg.data_dir { s.dataDir = String(cString: p) }
        s.calibrationWeb = Int(cfg.calibration_web) != Int(DEPZ_SWITCH_OFF)
        if let p = cfg.calibration_web_url { s.calibrationWebURL = String(cString: p) }
        s.calibrationWebTimeout = cfg.calibration_web_timeout_s
        s.calibrationCache = Int(cfg.calibration_cache) != Int(DEPZ_SWITCH_OFF)
        s.correctionLocalCopy = Int(cfg.correction_local_copy) != Int(DEPZ_SWITCH_OFF)
        s.correctionStore = Int(cfg.correction_store) != Int(DEPZ_SWITCH_OFF)
        s.recalibration = RecalibrationMode.of(native: cfg.recalibration)
        s.recalibrationHeldTerms = cfg.recalibration_held_terms
        s.linuxBackend = LinuxBackend.of(native: cfg.linux_backend)
        if Int(cfg.camera_clock) != Int(DEPZ_SWITCH_DEFAULT) { s.cameraClock = Int(cfg.camera_clock) == Int(DEPZ_SWITCH_ON) }
        s.progress = ProgressMode.of(native: cfg.progress)
        return s
    }
}

/// The inference library's settings (contracts/settings.json "inference_settings"; Python:
/// depz_camera_sdk_inference.InferenceSettings). Put in force by ``configureInference(_:)``.
public struct InferenceSettings: Sendable, Equatable {
    /// TensorRT's builder optimisation level, 0...5.
    public var tensorrtOptLevel: Int32
    /// A mirror of the model files: a base URL (https://, file://) serving each at
    /// <base>/<registry slug>, asked instead of the depz.ai resolver; nil: the resolver.
    public var modelIndex: String?
    /// A mirror of the engine packs' files for ``installEngines(_:progress:options:)`` (a base URL
    /// https://, http://, file://, or a folder serving each pinned file by its name; the options'
    /// ``EngineInstallOptions/indexMirror`` wins); nil: the manifest's URLs. The files are checked
    /// by the same sizes and hashes (Python: engine_index, DEPZ_ENGINE_INDEX).
    public var engineIndex: String?

    /// Settings; every argument has the SDK's default.
    public init(tensorrtOptLevel: Int32 = 1, modelIndex: String? = nil, engineIndex: String? = nil) {
        self.tensorrtOptLevel = tensorrtOptLevel
        self.modelIndex = modelIndex
        self.engineIndex = engineIndex
    }

    /// The defaults with the DEPZ_* variables of the environment applied
    /// (depz_inference_config_from_env).
    public static func fromEnv() throws(DepzError) -> InferenceSettings {
        var cfg = depz_inference_config_t()
        depz_inference_config_init(&cfg)
        try check(depz_inference_config_from_env(&cfg))
        // the native library reads DEPZ_ENGINE_INDEX itself (depz_engines_options_t.index_mirror NULL):
        // depz_inference_config_t has no engine index, so the binding reads the variable for the value
        let engineIndex = getenv("DEPZ_ENGINE_INDEX").map { String(cString: $0) }
            .map { String($0.drop(while: \.isWhitespace).reversed().drop(while: \.isWhitespace).reversed()) }
        return InferenceSettings(tensorrtOptLevel: cfg.tensorrt_opt_level,
                                 modelIndex: cfg.model_index.map { String(cString: $0) },
                                 engineIndex: engineIndex?.isEmpty == false ? engineIndex : nil)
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

struct WeakContext {
    weak var context: Context?
}

struct State {
    var settings: Settings
    var inference: InferenceSettings
    /// What was wrong in the environment (``Settings/fromEnv()``): every call that needs the
    /// settings throws it until they are configured.
    var settingsError: DepzError?
    var made: Context?
    /// Every context something still holds: a source and its pipeline keep theirs after a configure.
    var contexts: [WeakContext] = []

    /// The environment's settings; where a variable cannot be read, the defaults and the error.
    static func ofEnvironment() -> State {
        var st = State(settings: Settings(), inference: InferenceSettings())
        do throws(DepzError) { st.settings = try Settings.fromEnv() } catch { st.settingsError = error }
        // the engines' variables have no wrong value (contracts/settings.json: the default instead)
        if let i = try? InferenceSettings.fromEnv() { st.inference = i }
        return st
    }

    mutating func configure(_ s: Settings) {
        settingsError = nil
        if settings != s {
            settings = s
            made = nil
        }
    }

    mutating func configure(_ i: InferenceSettings) {
        if inference != i {
            inference = i
            made = nil
        }
    }

    mutating func context() throws(DepzError) -> Context {
        if let e = settingsError { throw e }
        if let c = made { return c }
        let c = try makeContext(settings, inference)
        made = c
        contexts.removeAll { $0.context == nil }
        contexts.append(WeakContext(context: c))
        return c
    }
}

private let state = Locked(State.ofEnvironment())

/// Puts the settings in force for what is made from now on (Python: configure). What was made
/// before keeps the context it was made with. A value the SDK refuses (an empty
/// ``Settings/calibrationWebURL``, a time that is not above 0): the calls that need the settings
/// throw `invalid_argument` until the next configure.
public func configure(_ settings: Settings) {
    state.withLock { $0.configure(settings) }
}

/// The settings in force (Python: current_settings). A DEPZ_* variable the SDK cannot read: the
/// defaults, and every call that needs the settings throws `invalid_argument` until ``configure(_:)``.
public func currentSettings() -> Settings {
    state.withLock { $0.settings }
}

/// Puts the inference settings in force for the models built from now on (Python:
/// configure_inference). A model built before keeps the ones it was built with.
public func configureInference(_ settings: InferenceSettings) {
    state.withLock { $0.configure(settings) }
}

/// The inference settings in force (Python: current_inference_settings).
public func currentInferenceSettings() -> InferenceSettings {
    state.withLock { $0.inference }
}

/// The native context of the settings in force.
func context() throws(DepzError) -> Context {
    let result: Result<Context, DepzError> = state.withLock { st in
        do throws(DepzError) { return .success(try st.context()) } catch { return .failure(error) }
    }
    return try result.get()
}

/// Every native context in use: the one of the settings in force, and those of what was made before them.
func liveContexts() -> [Context] { state.withLock { $0.contexts.compactMap(\.context) } }

private func makeContext(_ s: Settings, _ inference: InferenceSettings) throws(DepzError) -> Context {
    let strings = CStrings()
    var cfg = depz_config_t()
    depz_config_init(&cfg)
    if let d = s.cacheDir { cfg.cache_dir = try strings.add(d, "cache_dir") }
    if let d = s.dataDir { cfg.data_dir = try strings.add(d, "data_dir") }
    cfg.calibration_web = nativeSwitch(s.calibrationWeb)
    cfg.calibration_web_url = try strings.add(s.calibrationWebURL, "calibration_web_url")
    cfg.calibration_web_timeout_s = s.calibrationWebTimeout
    cfg.calibration_cache = nativeSwitch(s.calibrationCache)
    cfg.correction_local_copy = nativeSwitch(s.correctionLocalCopy)
    cfg.correction_store = nativeSwitch(s.correctionStore)
    cfg.recalibration = RecalibrationMode.native(s.recalibration)
    cfg.recalibration_held_terms = s.recalibrationHeldTerms
    cfg.linux_backend = s.linuxBackend.native
    if let on = s.cameraClock { cfg.camera_clock = nativeSwitch(on) }
    cfg.progress = s.progress.native
    var raw: OpaquePointer?
    try withExtendedLifetime(strings) { () throws(DepzError) in try check(depz_context_create(&cfg, &raw)) }
    guard let raw else { throw DepzError(.internal, "depz_context_create: NULL with DEPZ_OK") }
    let ctx = Context(raw)
    var icfg = depz_inference_config_t()
    depz_inference_config_init(&icfg)
    icfg.tensorrt_opt_level = inference.tensorrtOptLevel
    if let m = inference.modelIndex { icfg.model_index = try strings.add(m, "model_index") }
    try withExtendedLifetime(strings) { () throws(DepzError) in try check(depz_inference_configure(ctx.raw, &icfg)) }
    try listen(ctx)
    return ctx
}

/// The native library's version (semver).
public func version() -> String { staticString(depz_version()) }

/// The C ABI version this binding was built for.
public let apiVersion: Int32 = Int32(DEPZ_API_VERSION)

/// The host clock frame times are on, ns (Python: host_clock_ns).
public func hostClockNs() -> Int64 { depz_host_clock_ns() }

/// The name of the host clock frame times are on (Python: timing.HOST_CLOCK_DOMAIN;
/// ``SourceInfo/clockDomain`` of a live source): "linux_monotonic", "windows_qpc" or "macos_mach"
/// (contracts/camera-timing/timing.json host_clock for this platform).
#if os(Windows)
public let hostClockDomain = "windows_qpc"
#elseif canImport(Darwin)
public let hostClockDomain = "macos_mach"
#else
public let hostClockDomain = "linux_monotonic"
#endif

/// The SDK's cache root (Python: get_cache_dir).
public func cacheDir() throws(DepzError) -> String {
    let ctx = try context()
    return try text { depz_context_cache_dir(ctx.raw, $0, $1, $2) }
}
