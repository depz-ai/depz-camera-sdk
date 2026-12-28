// SPDX-License-Identifier: Apache-2.0
// The engines: which ones this host runs (Python: list_engines / EngineInfo, probe), what a
// model's engine really runs as (InferenceBase.engine_info), the options an engine is built with
// (build_inference's engine_options), the model and engine caches (is_model_cached,
// engine_cache_status, clear_engine_caches) and the engine packs (the `depz engines` command:
// list, install, install from an archive, pack, verify, prune).

import CDepz

/// An engine's coarse hardware class (contracts/models/engines.json "engine_classes"; Python:
/// EngineInfo.engine_class).
public enum EngineClass: Sendable, Equatable, Hashable {
    /// Not named by the contract (a program's own engine is cpu).
    case unknown
    /// The CPU.
    case cpu
    /// An integrated GPU or an accelerator beside the CPU (CoreML, DirectML, OpenVINO GPU / NPU).
    case igpu
    /// An NVIDIA GPU.
    case nvidia

    init(native c: depz_engine_class_t) {
        switch Int(c) {
        case Int(DEPZ_ENGINE_CLASS_CPU.rawValue): self = .cpu
        case Int(DEPZ_ENGINE_CLASS_IGPU.rawValue): self = .igpu
        case Int(DEPZ_ENGINE_CLASS_NVIDIA.rawValue): self = .nvidia
        default: self = .unknown
        }
    }
}

/// One engine the SDK knows and whether this host runs it (Python: EngineInfo).
public struct EngineInfo: Sendable, Equatable {
    /// "onnx-cpu", "onnx-coreml", "openvino-GPU.0", "tensorrt-fp16".
    public let slug: String
    /// The runtime: "onnx", "openvino", "tensorrt", "rknn", "mnn".
    public let kind: String
    /// The slug's tail ("" for a bare slug: mnn).
    public let device: String
    /// This host can run it now.
    public let available: Bool
    /// nil when available, else why not as a code (`unavailable`).
    public let unavailableCode: ErrorCode?
    /// The precisions it computes in: ["fp32", "fp16"].
    public let precisions: [String]
    /// Runs only when asked for by name (the default rule never picks it).
    public let explicitOnly: Bool
    /// The engine options it takes (``EngineOptions``, its extras): ["cpus", "num_threads"].
    public let options: [String]
    /// Its plugin and its runtime's files are there (nothing loaded to say so).
    public let installed: Bool
    /// nil: not probed yet (``probeEngine(_:)`` or its first use); true: probed and runs here.
    public let usable: Bool?
    /// nil when available, else why, naming what installs the missing part.
    public let unavailableReason: String?
    /// The vendor runtime's version ("1.26.0"); nil when none.
    public let runtimeVersion: String?
    /// The runtime is newer than the newest version DEPZ tested.
    public let untested: Bool
    /// Left out of what the host offers (built when asked for by name).
    public let hidden: Bool
    /// Its hardware class.
    public let engineClass: EngineClass

    init(_ e: depz_engine_info_t) {
        func list(_ s: String) -> [String] { s.split(separator: ",").map(String.init) }
        slug = fixedString(e.slug)
        kind = fixedString(e.kind)
        device = fixedString(e.device)
        available = e.available != 0
        unavailableCode = e.unavailable_code == depzOK ? nil : (ErrorCode(rawValue: e.unavailable_code) ?? .internal)
        precisions = list(fixedString(e.precisions))
        explicitOnly = e.explicit_only != 0
        options = list(fixedString(e.options))
        installed = e.installed != 0
        usable = e.usable < 0 ? nil : e.usable != 0
        let reason = fixedString(e.unavailable_reason)
        unavailableReason = reason.isEmpty ? nil : reason
        let version = fixedString(e.runtime_version)
        runtimeVersion = version.isEmpty ? nil : version
        untested = e.untested != 0
        hidden = e.hidden != 0
        engineClass = EngineClass(native: e.engine_class)
    }

    static func empty() -> depz_engine_info_t {
        var e = depz_engine_info_t()
        e.struct_size = UInt32(MemoryLayout<depz_engine_info_t>.size)
        return e
    }
}

/// Every engine, in the order of contracts/models/engines.json (order_arm on ARM), and whether
/// this host runs it: a snapshot that reads files only (Python: list_engines("all")).
public func describeEngines() throws(DepzError) -> [EngineInfo] {
    let ctx = try context()
    var list: OpaquePointer?
    try check(depz_describe_engines(ctx.raw, &list))
    guard let list else { throw DepzError(.internal, "depz_describe_engines: a NULL list with DEPZ_OK") }
    defer { depz_engine_list_release(list) }
    var n = 0
    try check(depz_engine_list_count(list, &n))
    var out: [EngineInfo] = []
    out.reserveCapacity(n)
    for i in 0..<n {
        var e = EngineInfo.empty()
        try check(depz_engine_list_at(list, i, &e))
        out.append(EngineInfo(e))
    }
    return out
}

/// Whether an engine runs here: loads its runtime and checks the device and its driver (the
/// "usable" level; ``describeEngines()`` only looks at files). Cached per process. An engine
/// the SDK does not know: `invalid_argument`.
public func probeEngine(_ slug: String) throws(DepzError) -> EngineInfo {
    var e = EngineInfo.empty()
    try withCString(slug, "slug") { (s) throws(DepzError) in try check(depz_engine_probe(s, &e)) }
    return EngineInfo(e)
}

/// One more folder the engines' runtimes are looked for in, before DEPZ_ENGINE_PATH and the
/// shared engines folder (the engine plugins come only from the SDK's own folder).
public func addEngineSearchPath(_ dir: String) throws(DepzError) {
    try withCString(dir, "dir") { (d) throws(DepzError) in try check(depz_engine_add_search_path(d)) }
}

/// What a model's engine really runs as (Python: RunningEngineInfo): the precision a TensorRT
/// plan was built in, its layers kept in FP32, its optimization level.
public struct RunningEngineInfo: Sendable, Equatable {
    /// The engine's slug: "tensorrt-fp16", "onnx-coreml".
    public let slug: String
    /// "fp16" / "fp32"; nil: the runtime's default for the device.
    public let precision: String?
    /// TensorRT: the layers an FP16 build kept in FP32; nil for other engines.
    public let fp32Layers: Int32?
    /// TensorRT: the plan's layers; nil for other engines.
    public let totalLayers: Int32?
    /// TensorRT: the builder optimization level (0-5); nil for other engines.
    public let optLevel: Int32?
    /// The runs in flight at once.
    public let maxConcurrentRuns: Int32
}

extension Inference {
    /// What its engine really runs as; nil for a model without an engine (a classical matcher)
    /// (Python: InferenceBase.engine_info()).
    public func engineInfo() throws(DepzError) -> RunningEngineInfo? {
        var i = depz_running_engine_info_t()
        i.struct_size = UInt32(MemoryLayout<depz_running_engine_info_t>.size)
        try check(depz_inference_engine_info(raw, &i))
        guard i.has_engine != 0 else { return nil }
        let precision = fixedString(i.precision)
        return RunningEngineInfo(slug: fixedString(i.slug), precision: precision.isEmpty ? nil : precision,
                                 fp32Layers: i.fp32_layers >= 0 ? i.fp32_layers : nil,
                                 totalLayers: i.total_layers >= 0 ? i.total_layers : nil,
                                 optLevel: i.opt_level >= 0 ? i.opt_level : nil,
                                 maxConcurrentRuns: i.max_concurrent_runs)
    }
}

/// The CPU cores an engine runs on (mnn; Python: engine_options cpus).
public enum EngineCpus: Sendable, Equatable, Hashable {
    /// The fast cores of a big.LITTLE CPU.
    case big
    /// The slow cores.
    case little
    /// Every core the process may use.
    case all
    /// These cores, by number (at most 64).
    case list([Int32])
}

/// Options of the engine a model is built on (Python: build_inference's engine_options; the
/// names an engine takes: ``EngineInfo/options``). nil: the engine's default. An option the
/// engine does not take, or a wrong value: `invalid_argument` naming it, before any download.
public struct EngineOptions: Sendable, Equatable {
    /// The threads inside one run (onnx, openvino, mnn), 1-1024; nil: the CPUs this process may use.
    public var numThreads: Int32?
    /// The runs in flight at once (onnx, openvino, rknn), 1-64; nil: the engine's default.
    public var maxConcurrentRuns: Int32?
    /// The cores (mnn); nil: the engine's default.
    public var cpus: EngineCpus?
    /// The engine's own options by name, each value as JSON text ("true", "3"): openvino
    /// do_models_cache, tensorrt builder_optimization_level. A field's name here passes a value
    /// its type cannot ("cpus": "\"middle\""), which the engine refuses naming it.
    public var extras: [String: String]

    /// No option: every one the engine's default.
    public init(numThreads: Int32? = nil, maxConcurrentRuns: Int32? = nil, cpus: EngineCpus? = nil,
                extras: [String: String] = [:]) {
        self.numThreads = numThreads
        self.maxConcurrentRuns = maxConcurrentRuns
        self.cpus = cpus
        self.extras = extras
    }

    /// Calls body with the C options (their strings held for the call).
    func withNative<R>(_ body: (UnsafePointer<depz_engine_options_t>) throws(DepzError) -> R) throws(DepzError) -> R {
        var o = depz_engine_options_t()
        o.struct_size = UInt32(MemoryLayout<depz_engine_options_t>.size)
        // a value the field cannot hold (0 or less: the field's 0 is "not given") goes as an item
        // of the option's name, which the library refuses naming it (the reference's error)
        var wrong: [(String, String)] = []
        if let n = numThreads { if n > 0 { o.num_threads = n } else { wrong.append(("num_threads", "\(n)")) } }
        if let n = maxConcurrentRuns { if n > 0 { o.max_concurrent_runs = n } else { wrong.append(("max_concurrent_runs", "\(n)")) } }
        switch cpus {
        case nil: o.cpus = Int32(DEPZ_CPUS_DEFAULT)
        case .big?: o.cpus = Int32(DEPZ_CPUS_BIG)
        case .little?: o.cpus = Int32(DEPZ_CPUS_LITTLE)
        case .all?: o.cpus = Int32(DEPZ_CPUS_ALL)
        case .list(let cores)?:
            let capacity = MemoryLayout.size(ofValue: o.cpu_list) / MemoryLayout<Int32>.size
            guard cores.count <= capacity else {
                throw DepzError(.invalidArgument, "cpus: at most \(capacity) cores", details: ["option": .string("cpus")])
            }
            o.cpus = Int32(DEPZ_CPUS_LIST)
            withUnsafeMutableBytes(of: &o.cpu_list) { raw in
                for (i, c) in cores.enumerated() { raw.storeBytes(of: c, toByteOffset: 4 * i, as: Int32.self) }
            }
            o.cpu_list_count = Int32(cores.count)
        }
        let strings = CStrings()
        var items: [depz_engine_option_t] = []
        for (name, value) in wrong + extras.sorted(by: { $0.key < $1.key }).map({ ($0.key, $0.value) }) {
            var item = depz_engine_option_t()
            item.struct_size = UInt32(MemoryLayout<depz_engine_option_t>.size)
            item.name = try strings.add(name, "option name")
            item.value = try strings.add(value, "option \(name)")
            items.append(item)
        }
        return try withExtendedLifetime(strings) { () throws(DepzError) -> R in
            try items.withUnsafeBufferPointer { (b) throws(DepzError) -> R in
                o.items = b.isEmpty ? nil : b.baseAddress
                o.count = b.count
                return try body(&o)
            }
        }
    }
}

/// buildInference with engine options (Python: build_inference(..., engine_options=)).
public func buildInference(_ slug: String, _ variant: String, engine: String? = nil,
                           inputSize: (width: Int32, height: Int32)? = nil,
                           options: EngineOptions) throws(DepzError) -> Inference {
    let ctx = try context()
    var raw: OpaquePointer?
    try withCString(slug, "slug") { (s) throws(DepzError) in
        try withCString(variant, "variant") { (v) throws(DepzError) in
            try withOptionalCString(engine, "engine") { (e) throws(DepzError) in
                try options.withNative { (o) throws(DepzError) in
                    try check(depz_inference_create_with_options(ctx.raw, s, v, e, inputSize?.width ?? 0,
                                                                 inputSize?.height ?? 0, o, nil, nil, &raw))
                }
            }
        }
    }
    return try Inference(owning: raw)
}

/// Whether buildInference with these arguments starts from the cache, without the network, for
/// offline preparation (Python: is_model_cached). Engine nil: the files of any engine the default
/// rule would try are enough, as one whose file cannot be had gives way to the next.
public func isModelCached(_ slug: String, _ variant: String, engine: String? = nil,
                          inputSize: (width: Int32, height: Int32)? = nil) throws(DepzError) -> Bool {
    let ctx = try context()
    var cached: Int32 = 0
    try withCString(slug, "slug") { (s) throws(DepzError) in
        try withCString(variant, "variant") { (v) throws(DepzError) in
            try withOptionalCString(engine, "engine") { (e) throws(DepzError) in
                try check(depz_model_is_cached(ctx.raw, s, v, e, inputSize?.width ?? 0, inputSize?.height ?? 0, &cached))
            }
        }
    }
    return cached != 0
}

/// What the engine caches hold for one model variant (Python: EngineCacheStatus).
public struct EngineCacheStatus: Sendable, Equatable {
    /// Its TensorRT plans (any precision, TensorRT version or GPU).
    public let tensorrtPlans: Int32
    /// Their bytes, with their descriptions.
    public let tensorrtBytes: Int64
    /// The optimization level the newest was built with; nil without a plan.
    public let tensorrtOptLevel: Int32?
}

/// What the engine caches under the cache folder hold for a model variant (Python:
/// engine_cache_status). Reads file names and the plans' descriptions only. An unknown family or
/// variant: `not_found`.
public func engineCacheStatus(_ family: String, _ variant: String) throws(DepzError) -> EngineCacheStatus {
    let ctx = try context()
    var s = depz_engine_cache_status_t()
    s.struct_size = UInt32(MemoryLayout<depz_engine_cache_status_t>.size)
    try withCString(family, "family") { (f) throws(DepzError) in
        try withCString(variant, "variant") { (v) throws(DepzError) in
            try check(depz_engine_cache_status(ctx.raw, f, v, &s))
        }
    }
    return EngineCacheStatus(tensorrtPlans: s.tensorrt_plans, tensorrtBytes: s.tensorrt_bytes,
                             tensorrtOptLevel: s.tensorrt_opt_level >= 0 ? s.tensorrt_opt_level : nil)
}

/// Deletes what engines compiled into the cache folder, the downloaded models kept (Python:
/// clear_engine_caches): kinds nil = every kind ("openvino", "onnx", "tensorrt", "mnn",
/// "coreml", "migraphx"); family and variant (both or neither): only that variant's TensorRT
/// plans. What was deleted. Call it with no engine running.
@discardableResult
public func clearEngineCaches(kinds: [String]? = nil, family: String? = nil,
                              variant: String? = nil) throws(DepzError) -> [String] {
    let ctx = try context()
    let joined = kinds?.joined(separator: ",")
    let t: String = try withOptionalCString(joined, "kinds") { (k) throws(DepzError) in
        try withOptionalCString(family, "family") { (f) throws(DepzError) in
            try withOptionalCString(variant, "variant") { (v) throws(DepzError) in
                try clearedList { depz_engine_caches_clear(ctx.raw, k, f, v, $0, $1, $2) }
            }
        }
    }
    return (try JSONValue.parse(t.isEmpty ? "[]" : t).arrayValue ?? []).compactMap(\.stringValue)
}

/// depz_engine_caches_clear's list: the caches are cleared by the first call, so it is made with
/// a buffer large enough at once (never asked for its size first).
private func clearedList(_ call: (UnsafeMutablePointer<CChar>?, Int, UnsafeMutablePointer<Int>) -> depz_status) throws(DepzError) -> String {
    let cap = 1 << 20
    var buf = [CChar](repeating: 0, count: cap)
    var needed = 0
    let st = buf.withUnsafeMutableBufferPointer { call($0.baseAddress, cap, &needed) }
    try check(st)
    let bytes = buf.prefix { $0 != 0 }.map { UInt8(bitPattern: $0) }
    return String(decoding: bytes, as: UTF8.self)
}

/// Where the engine packs go and come from (Python: EngineInstallOptions; depz_engines_options_t;
/// the `depz engines` options).
public struct EngineInstallOptions: Sendable, Equatable {
    /// nil: the shared engines folder the library searches ($XDG_DATA_HOME/depz/engines or
    /// ~/.local/share/depz/engines; ~/Library/Application Support/depz/engines;
    /// %LOCALAPPDATA%\depz\engines). Packs installed elsewhere are found only through
    /// ``addEngineSearchPath(_:)``.
    public var enginesDir: String?
    /// nil: the inference settings' ``InferenceSettings/engineIndex`` (DEPZ_ENGINE_INDEX), else
    /// the manifest's URLs; a base URL (https://, file://) or a folder that serves the pinned files
    /// by name.
    public var indexMirror: String?
    /// nil: this host; another host's ("linux-x86_64", "macos-arm64", ...) for
    /// ``packEngines(_:to:progress:options:)`` and ``listEnginePacks(options:)``; ignored by
    /// ``verifyEngines(options:)`` and ``pruneEngines(options:)`` (this host's packs); the
    /// installers refuse one (`invalid_argument`).
    public var platform: String?
    /// The licences accepted: ["nvidia", "rockchip"].
    public var acceptLicenses: [String]

    /// The defaults.
    public init(enginesDir: String? = nil, indexMirror: String? = nil, platform: String? = nil,
                acceptLicenses: [String] = []) {
        self.enginesDir = enginesDir
        self.indexMirror = indexMirror
        self.platform = platform
        self.acceptLicenses = acceptLicenses
    }

    /// Refuses a platform where the call installs on this host (a check of the binding, before
    /// the C call).
    func hostOnly(_ call: String) throws(DepzError) {
        if let p = platform {
            throw DepzError(.invalidArgument, "\(call) installs on this host: no platform",
                            details: ["option": .string("platform"), "platform": .string(p)])
        }
    }

    func withNative<R>(_ body: (UnsafePointer<depz_engines_options_t>) throws(DepzError) -> R) throws(DepzError) -> R {
        var o = depz_engines_options_t()
        o.struct_size = UInt32(MemoryLayout<depz_engines_options_t>.size)
        let strings = CStrings()
        if let d = enginesDir { o.engines_dir = try strings.add(d, "enginesDir") }
        // the options' mirror, else the settings' engine index (nil: DEPZ_ENGINE_INDEX, read by the library)
        if let m = indexMirror ?? currentInferenceSettings().engineIndex { o.index_mirror = try strings.add(m, "indexMirror") }
        if let p = platform { o.platform = try strings.add(p, "platform") }
        if !acceptLicenses.isEmpty { o.accept_licenses = try strings.add(acceptLicenses.joined(separator: ","), "acceptLicenses") }
        return try withExtendedLifetime(strings) { () throws(DepzError) -> R in try body(&o) }
    }
}

/// Every engine pack of the manifest for the platform (the `depz engines list` JSON:
/// {"engines_dir", "platform", "packs": [{"name", "engines", "offered", "installed",
/// "download_size", "disk_size", "components"}]}).
public func listEnginePacks(options: EngineInstallOptions = EngineInstallOptions()) throws(DepzError) -> JSONValue {
    let t = try options.withNative { (o) throws(DepzError) in try text { depz_engines_list(o, $0, $1, $2) } }
    return try JSONValue.parse(t)
}

/// The progress of an install or a pack: the stage ("download"), the bytes done of the current
/// file and its total (the pinned size). Return false to cancel (`aborted`); an error it throws
/// cancels too and is what the call throws.
public typealias EngineProgress = (_ stage: String, _ done: Int64, _ total: Int64) throws(DepzError) -> Bool

/// The callback's state across the C call: the closure, and the error it threw.
private final class ProgressBox {
    let body: EngineProgress
    var thrown: DepzError?
    init(_ body: @escaping EngineProgress) { self.body = body }
}

/// Runs call with the C progress callback and its user pointer (nil, nil without progress); the
/// callback's own error, if it threw one, is thrown instead of the library's `aborted`.
private func withProgress(_ progress: EngineProgress?,
                          _ call: (depz_progress_fn?, UnsafeMutableRawPointer?) -> depz_status) throws(DepzError) {
    guard let progress else { return try check(call(nil, nil)) }
    let box = ProgressBox(progress)
    let user = Unmanaged.passUnretained(box).toOpaque()
    let fn: depz_progress_fn = { user, stage, done, total in
        let box = Unmanaged<ProgressBox>.fromOpaque(user!).takeUnretainedValue()
        if box.thrown != nil { return 1 }
        do throws(DepzError) {
            return try box.body(staticString(stage), done, total) ? 0 : 1
        } catch {
            box.thrown = error
            return 1
        }
    }
    let st = withExtendedLifetime(box) { call(fn, user) }
    if let e = box.thrown { throw e }
    try check(st)
}

/// The packs as the C ABI's comma-separated list; an empty list, an empty name or one holding a
/// comma: `invalid_argument`, before anything is asked of the library.
private func packList(_ packs: [String]) throws(DepzError) -> String {
    if packs.isEmpty { throw DepzError(.invalidArgument, "no engine pack named", details: ["packs": .array([])]) }
    for pack in packs where pack.allSatisfy({ $0 == " " || $0 == "\t" }) || pack.contains(",") {
        throw DepzError(.invalidArgument, "a pack name is empty or holds a comma", details: ["pack": .string(pack)])
    }
    return packs.joined(separator: ",")
}

/// Installs engine packs (the runtimes the neural engines need: "cpu", "openvino",
/// "cuda12-bundled", ...; contracts/models/engines.json) once per machine, as `depz engines
/// install` does: downloads each pinned file (resuming an interrupted download), checks its sha256
/// and size, and unpacks it into the engines folder under its lock. Blocks; a pack already
/// installed is not downloaded again; a model on the pack's engine can be built right after, in
/// the same process. Errors: `invalid_argument` (no pack, a name with a comma, a platform, a
/// licence not accepted: details "licence"), `not_found` (no pack of that name: details "packs"),
/// `unsupported_platform`, `download_failed`, `io_error`, `aborted` (progress returned false; the
/// partial download stays and the next call resumes it). Another install into the same folder
/// (another process) holds its lock: this call waits for it.
public func installEngines(_ packs: [String], progress: EngineProgress? = nil,
                           options: EngineInstallOptions = EngineInstallOptions()) throws(DepzError) {
    try options.hostOnly("installEngines")
    let list = try packList(packs)
    try options.withNative { (o) throws(DepzError) in
        try withCString(list, "packs") { (p) throws(DepzError) in
            try withProgress(progress) { depz_engines_install(o, p, $0, $1) }
        }
    }
}

/// Installs the packs of an archive written by ``packEngines(_:to:progress:options:)`` (or `depz
/// engines pack`) for a machine without network: every file must be one this SDK pins for those
/// packs on this host; anything else is refused before anything is installed. Blocks.
public func installEngines(fromArchive archive: String, progress: EngineProgress? = nil,
                           options: EngineInstallOptions = EngineInstallOptions()) throws(DepzError) {
    try options.hostOnly("installEngines(fromArchive:)")
    try options.withNative { (o) throws(DepzError) in
        try withCString(archive, "archive") { (a) throws(DepzError) in
            try withProgress(progress) { depz_engines_install_from(o, a, $0, $1) }
        }
    }
}

/// Downloads the packs' pinned files for options.platform and writes them into an archive for a
/// host without network.
public func packEngines(_ packs: [String], to archivePath: String, progress: EngineProgress? = nil,
                       options: EngineInstallOptions = EngineInstallOptions()) throws(DepzError) {
    let list = try packList(packs)
    try options.withNative { (o) throws(DepzError) in
        try withCString(list, "packs") { (p) throws(DepzError) in
            try withCString(archivePath, "archivePath") { (a) throws(DepzError) in
                try withProgress(progress) { depz_engines_pack(o, p, a, $0, $1) }
            }
        }
    }
}

/// The library's "engine pack not installed: depz engines install X" names the native command; a
/// Swift program installs with ``installEngines(_:progress:options:)``, so the message names that
/// call (details "install" keep the command). The command is details "install" where the library
/// gives it (an engine opened), else the one the message names (depz_inference_create's details
/// carry the engine and the model only).
func nameInstallCall(_ message: String, _ details: [String: JSONValue]) -> String {
    let command = "depz engines install "
    let install: String
    if let given = details["install"]?.stringValue {
        guard given.hasPrefix(command) else { return message }
        install = given
    } else {
        guard let r = message.firstRange(of: command) else { return message }
        let tail = message[r.upperBound...].prefix { $0 != " " && $0 != ")" && $0 != ";" && $0 != "\"" }
        let packs = tail.hasSuffix(".") || tail.hasSuffix(",") ? tail.dropLast() : tail
        if packs.isEmpty { return message }
        install = command + packs
    }
    let packs = String(install.dropFirst(command.count).drop { $0 == " " }.reversed().drop { $0 == " " }.reversed())
    if packs.isEmpty || packs.contains(" ") { return message }
    let call = "installEngines([" + packs.split(separator: ",").map { "\"\($0)\"" }.joined(separator: ", ") + "])"
    return message.contains(install) ? message.replacing(install, with: call) : message + " (" + call + ")"
}

/// Hashes every installed file again; the files checked. A difference: `io_error` with
/// details {"mismatched": [...]}.
@discardableResult
public func verifyEngines(options: EngineInstallOptions = EngineInstallOptions()) throws(DepzError) -> Int {
    var n = 0
    try options.withNative { (o) throws(DepzError) in try check(depz_engines_verify(o, &n)) }
    return n
}

/// Removes the components no SDK install references any more, and the finished downloads; the
/// components removed.
@discardableResult
public func pruneEngines(options: EngineInstallOptions = EngineInstallOptions()) throws(DepzError) -> Int {
    var n = 0
    try options.withNative { (o) throws(DepzError) in try check(depz_engines_prune(o, &n)) }
    return n
}
