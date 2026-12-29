// SPDX-License-Identifier: Apache-2.0
// Model files on engines, and a program's own engine (Python: depz_camera_sdk_inference.engines:
// InferenceEngine, make_engine; C: depz_engine_open / _session_*, depz_engine_register).

import CDepz

/// A tensor's element type (Python: the array's dtype).
public enum TensorType: Sendable, Equatable, Hashable, CaseIterable {
    /// float32
    case f32
    /// float16
    case f16
    /// uint8
    case u8
    /// int32
    case i32
    /// int64
    case i64

    /// The bytes of one element.
    public var bytes: Int {
        switch self {
        case .f32, .i32: return 4
        case .f16: return 2
        case .u8: return 1
        case .i64: return 8
        }
    }

    var native: depz_tensor_type {
        switch self {
        case .f32: return depz_tensor_type(DEPZ_TENSOR_F32)
        case .f16: return depz_tensor_type(DEPZ_TENSOR_F16)
        case .u8: return depz_tensor_type(DEPZ_TENSOR_U8)
        case .i32: return depz_tensor_type(DEPZ_TENSOR_I32)
        case .i64: return depz_tensor_type(DEPZ_TENSOR_I64)
        }
    }

    init(native t: depz_tensor_type) throws(DepzError) {
        guard let v = TensorType.allCases.first(where: { $0.native == t }) else {
            throw DepzError(.internal, "an unknown tensor type \(t)")
        }
        self = v
    }
}

/// A dense, row-major tensor: `shape` -1 for a dimension of any size (a description); `data`
/// its bytes in the native byte order, nil for a shape only.
public struct Tensor: Sendable, Equatable, CustomStringConvertible {
    /// The element type.
    public var type: TensorType
    /// The dimensions (at most 8); -1: any size.
    public var shape: [Int64]
    /// The elements' bytes; nil: a shape only.
    public var data: [UInt8]?

    /// A tensor of these bytes (nil: a shape only).
    public init(_ type: TensorType, shape: [Int64], data: [UInt8]? = nil) {
        self.type = type
        self.shape = shape
        self.data = data
    }

    /// A float32 tensor of these values.
    public init(floats: [Float], shape: [Int64]) {
        self.init(.f32, shape: shape, data: floats.withUnsafeBytes { Array($0) })
    }

    /// Its elements as float32 values; nil for another type or no data.
    public func floats() -> [Float]? {
        guard type == .f32, let data else { return nil }
        var out = [Float](repeating: 0, count: data.count / 4)
        out.withUnsafeMutableBytes { o in data.withUnsafeBytes { o.copyMemory(from: UnsafeRawBufferPointer(rebasing: $0.prefix(o.count))) } }
        return out
    }

    /// The bytes of a tensor of this shape; nil when a dimension is free.
    public var byteCount: Int? {
        guard shape.allSatisfy({ $0 >= 0 }) else { return nil }
        return Int(shape.reduce(1, *)) * type.bytes
    }

    public var description: String {
        "Tensor(\(type), \(shape)\(data.map { ", \($0.count) bytes" } ?? ""))"
    }

    static let maxRank = 8

    /// A depz_tensor_t's type and shape, and its data when asked.
    static func read(_ t: depz_tensor_t, withData: Bool) throws(DepzError) -> Tensor {
        let type = try TensorType(native: t.type)
        let rank = Int(t.rank)
        guard rank >= 0 && rank <= maxRank else { throw DepzError(.internal, "a tensor of rank \(rank)") }
        let shape = withUnsafeBytes(of: t.shape) { Array($0.bindMemory(to: Int64.self).prefix(rank)) }
        var data: [UInt8]?
        if withData, let p = t.data {
            data = t.size_bytes == 0 ? [] : Array(UnsafeRawBufferPointer(start: p, count: t.size_bytes))
        }
        return Tensor(type, shape: shape, data: data)
    }

    /// Writes the type, rank and shape into t (data and size_bytes left as they are).
    func writeShape(into t: inout depz_tensor_t) throws(DepzError) {
        guard shape.count <= Tensor.maxRank else {
            throw DepzError(.invalidArgument, "a tensor of rank \(shape.count) (at most \(Tensor.maxRank))",
                            details: ["rank": .int(Int64(shape.count))])
        }
        t.type = type.native
        t.rank = Int32(shape.count)
        let dims = shape
        withUnsafeMutableBytes(of: &t.shape) { b in
            for (k, d) in dims.enumerated() { b.storeBytes(of: d, toByteOffset: 8 * k, as: Int64.self) }
        }
    }
}

/// An array of depz_tensor_t with its data in memory of its own: what the library reads and
/// writes for one call, or for as long as a slot is bound.
final class NativeTensors: @unchecked Sendable {
    let array: UnsafeMutablePointer<depz_tensor_t>
    let count: Int
    private var buffers: [UnsafeMutableRawPointer] = []
    private var freed = false

    /// `sized`: each gets a zeroed buffer of its shape's size (outputs); else each its data.
    init(_ ts: [Tensor], sized: Bool) throws(DepzError) {
        count = ts.count
        array = .allocate(capacity: max(ts.count, 1))
        array.initialize(repeating: depz_tensor_t(), count: max(ts.count, 1))
        for (i, t) in ts.enumerated() {
            var n = depz_tensor_t()
            n.struct_size = UInt32(MemoryLayout<depz_tensor_t>.size)
            do throws(DepzError) {
                try t.writeShape(into: &n)
                let bytes: Int
                if sized {
                    guard let b = t.byteCount else {
                        throw DepzError(.invalidArgument, "an output of a free dimension: \(t.shape)")
                    }
                    bytes = b
                } else {
                    bytes = t.data?.count ?? 0
                }
                if sized || t.data != nil {
                    let p = UnsafeMutableRawPointer.allocate(byteCount: max(bytes, 1), alignment: 16)
                    buffers.append(p)
                    p.initializeMemory(as: UInt8.self, repeating: 0, count: max(bytes, 1))
                    if !sized, let d = t.data, !d.isEmpty { d.withUnsafeBytes { p.copyMemory(from: $0.baseAddress!, byteCount: d.count) } }
                    n.data = p
                    n.size_bytes = bytes
                }
            } catch {
                free()
                throw error
            }
            array[i] = n
        }
    }

    deinit { free() }

    private func free() {
        guard !freed else { return }
        freed = true
        for b in buffers { b.deallocate() }
        buffers = []
        array.deinitialize(count: max(count, 1))
        array.deallocate()
    }

    /// Tensor i with its data.
    func tensor(_ i: Int) throws(DepzError) -> Tensor { try Tensor.read(array[i], withData: true) }
}

// MARK: - A model file on an engine

/// A model file loaded on an engine (Python: make_engine's InferenceEngine): `engine` an
/// engine's slug ("onnx-cpu", or a registered one's), `options` the engine's options (nil:
/// none). A session runs from several threads at once; it is released with its last
/// reference.
public final class EngineSession: @unchecked Sendable {
    let raw: OpaquePointer
    /// The engine's slug.
    public let engine: String
    /// The model file.
    public let modelPath: String
    /// Each slot's latest binding, the one the library runs: its buffers live as long.
    private let bound = Locked<[Int32: SlotBinding]>([:])

    /// Opens modelPath on engine. An unknown engine: `invalid_argument`.
    public init(engine: String, modelPath: String, options: [String: JSONValue]? = nil) throws(DepzError) {
        var out: OpaquePointer?
        try withCString(engine, "engine") { (e) throws(DepzError) in
            try withCString(modelPath, "model_path") { (m) throws(DepzError) in
                if let options {
                    try withCString(JSONValue.object(options).description, "options") { (o) throws(DepzError) in
                        try check(depz_engine_open_with_options(e, m, o, &out))
                    }
                } else {
                    try check(depz_engine_open(e, m, &out))
                }
            }
        }
        guard let out else { throw DepzError(.internal, "depz_engine_open: a NULL handle with DEPZ_OK") }
        raw = out
        self.engine = engine
        self.modelPath = modelPath
    }

    deinit { depz_engine_session_release(raw) }

    /// Its inputs in declared order: type and shape (-1: any size), no data.
    public func inputs() throws(DepzError) -> [Tensor] {
        var n = 0
        try check(depz_engine_session_input_count(raw, &n))
        var out: [Tensor] = []
        for i in 0..<n {
            var t = depz_tensor_t()
            t.struct_size = UInt32(MemoryLayout<depz_tensor_t>.size)
            try check(depz_engine_session_input(raw, i, &t))
            out.append(try Tensor.read(t, withData: false))
        }
        return out
    }

    /// Its outputs in declared order: type and shape (-1: free until a run; rank 0: known only
    /// after a run); [] for an engine that lists none.
    public func outputs() throws(DepzError) -> [Tensor] {
        var n = 0
        try check(depz_engine_session_output_count(raw, &n))
        var out: [Tensor] = []
        for i in 0..<n {
            var t = depz_tensor_t()
            t.struct_size = UInt32(MemoryLayout<depz_tensor_t>.size)
            try check(depz_engine_session_output(raw, i, &t))
            out.append(try Tensor.read(t, withData: false))
        }
        return out
    }

    /// The runs worth making at once (the engine's slots), at least 1.
    public func parallelRuns() throws(DepzError) -> Int32 {
        var n: Int32 = 0
        try check(depz_engine_session_parallel_runs(raw, &n))
        return n
    }

    /// What it runs as (Python: InferenceEngine.engine_info).
    public func runningInfo() throws(DepzError) -> RunningEngineInfo {
        var i = depz_running_engine_info_t()
        i.struct_size = UInt32(MemoryLayout<depz_running_engine_info_t>.size)
        try check(depz_engine_session_running_info(raw, &i))
        return RunningEngineInfo(i)
    }

    /// One run on inputs (each with its data): the outputs of the shapes the run gave (Python:
    /// submit's arrays). Blocks.
    public func run(_ inputs: [Tensor]) throws(DepzError) -> [Tensor] {
        let ins = try NativeTensors(inputs, sized: false)
        var o: OpaquePointer?
        try check(depz_engine_session_run_outputs(raw, ins.array, ins.count, &o))
        guard let o else { throw DepzError(.internal, "depz_engine_session_run_outputs: NULL with DEPZ_OK") }
        defer { depz_engine_outputs_release(o) }
        var n = 0
        try check(depz_engine_outputs_count(o, &n))
        var out: [Tensor] = []
        for i in 0..<n {
            var t = depz_tensor_t()
            t.struct_size = UInt32(MemoryLayout<depz_tensor_t>.size)
            try check(depz_engine_outputs_at(o, i, &t))
            out.append(try Tensor.read(t, withData: true))
        }
        withExtendedLifetime(ins) {}
        return out
    }

    /// One run into outputs of the shapes the caller gives (`outputs`: type and shape, every
    /// dimension known; their data ignored): the outputs with their data.
    public func run(_ inputs: [Tensor], into outputs: [Tensor]) throws(DepzError) -> [Tensor] {
        let ins = try NativeTensors(inputs, sized: false)
        let outs = try NativeTensors(outputs, sized: true)
        try check(depz_engine_session_run(raw, ins.array, ins.count, outs.array, outs.count))
        withExtendedLifetime(ins) {}
        var result: [Tensor] = []
        for i in 0..<outs.count { result.append(try outs.tensor(i)) }
        return result
    }

    /// Binds input and output buffers (of these types and shapes; the inputs' data written
    /// first) to slot (0 ..< parallelRuns()) once: ``BoundSlot/run()`` then runs it with no
    /// allocation. After the next bind of the slot, which waits for a run of it under way, the former
    /// BoundSlot runs no more (`invalid_state`).
    public func bind(slot: Int32, inputs: [Tensor], outputs: [Tensor]) throws(DepzError) -> BoundSlot {
        let new = SlotBinding(inputs: try NativeTensors(inputs, sized: false), outputs: try NativeTensors(outputs, sized: true))
        try bound.withLock { (b) throws(DepzError) in
            let bindNew = { () throws(DepzError) in
                try check(depz_engine_session_bind(self.raw, slot, new.ins.array, new.ins.count, new.outs.array, new.outs.count))
            }
            if let former = b[slot] {
                try former.replaced.withLock { (replaced) throws(DepzError) in
                    try bindNew()
                    replaced = true
                }
            } else {
                try bindNew()
            }
            b[slot] = new
        }
        return BoundSlot(session: self, slot: slot, binding: new)
    }
}

/// One bind of a slot: its buffers, and whether a later bind took the slot (locked during a run).
final class SlotBinding: Sendable {
    let ins: NativeTensors
    let outs: NativeTensors
    let replaced = Locked(false)

    init(inputs: NativeTensors, outputs: NativeTensors) {
        ins = inputs
        outs = outputs
    }
}

/// A slot of an ``EngineSession`` with its buffers bound: inputs written before, outputs read
/// after each run.
public final class BoundSlot: @unchecked Sendable {
    /// The session.
    public let session: EngineSession
    /// The slot.
    public let slot: Int32
    private let binding: SlotBinding
    private var ins: NativeTensors { binding.ins }
    private var outs: NativeTensors { binding.outs }

    init(session: EngineSession, slot: Int32, binding: SlotBinding) {
        self.session = session
        self.slot = slot
        self.binding = binding
    }

    /// Writes input i's bytes (the size it was bound with).
    public func setInput(_ i: Int, _ bytes: [UInt8]) throws(DepzError) {
        guard i >= 0 && i < ins.count else {
            throw DepzError(.invalidArgument, "input \(i) of \(ins.count)", details: ["index": .int(Int64(i))])
        }
        let t = ins.array[i]
        guard bytes.count == t.size_bytes, let p = t.data else {
            throw DepzError(.invalidArgument, "input \(i) takes \(t.size_bytes) bytes, not \(bytes.count)")
        }
        bytes.withUnsafeBytes { if let b = $0.baseAddress, !bytes.isEmpty { p.copyMemory(from: b, byteCount: bytes.count) } }
    }

    /// Runs the slot (no allocation in the library); slots may run at once. The slot bound again
    /// since: `invalid_state`.
    public func run() throws(DepzError) {
        try binding.replaced.withLock { (replaced) throws(DepzError) in
            if replaced { throw DepzError(.invalidState, "the slot \(slot) was bound again: run the new binding") }
            try check(depz_engine_session_run_bound(session.raw, slot))
        }
    }

    /// Output i after a run, with its data.
    public func output(_ i: Int) throws(DepzError) -> Tensor {
        guard i >= 0 && i < outs.count else {
            throw DepzError(.invalidArgument, "output \(i) of \(outs.count)", details: ["index": .int(Int64(i))])
        }
        return try outs.tensor(i)
    }
}

extension RunningEngineInfo {
    init(_ i: depz_running_engine_info_t) {
        let precision = fixedString(i.precision)
        self.init(slug: fixedString(i.slug), precision: precision.isEmpty ? nil : precision,
                  fp32Layers: i.fp32_layers >= 0 ? i.fp32_layers : nil,
                  totalLayers: i.total_layers >= 0 ? i.total_layers : nil,
                  optLevel: i.opt_level >= 0 ? i.opt_level : nil,
                  maxConcurrentRuns: i.max_concurrent_runs)
    }
}

// MARK: - A program's own engine

/// A program's own inference engine (Python: an InferenceEngine of the engine registry):
/// registered (``registerEngine(_:)``), it is one more engine of ``describeEngines()`` and of
/// ``EngineSession``, by its slug. Its sessions' calls may come from several threads; what they
/// throw fails that call (a ``DepzError`` with its code, another error as `internal` naming its
/// type in the details' "exception_type").
public protocol InferenceEngine: AnyObject, Sendable {
    /// "my-npu": unique among the engines.
    var slug: String { get }
    /// The runtime; "custom" by default.
    var kind: String { get }
    /// Comma-separated; "fp32" by default.
    var precisions: String { get }
    /// Whether this host can run it now; true by default.
    func isAvailable() -> Bool
    /// Loads a model file with the engine's options ([:] for none).
    func open(modelPath: String, options: [String: JSONValue]) throws -> any InferenceEngineSession
}

extension InferenceEngine {
    public var kind: String { "custom" }
    public var precisions: String { "fp32" }
    public func isAvailable() -> Bool { true }
}

/// A model file loaded on a program's own engine: what an ``EngineSession`` of it runs.
public protocol InferenceEngineSession: AnyObject, Sendable {
    /// Its inputs in declared order: type and shape (-1: any size), no data.
    func inputs() throws -> [Tensor]
    /// Its outputs in declared order (-1 where free until a run); nil (the default): it lists
    /// none.
    func outputs() throws -> [Tensor]?
    /// One run: the outputs (with their data) of inputs (with theirs), in declared order, of
    /// the sizes the caller's buffers have.
    func run(_ inputs: [Tensor]) throws -> [Tensor]
    /// Frees it; no call follows. Nothing by default.
    func close()
}

extension InferenceEngineSession {
    public func outputs() throws -> [Tensor]? { nil }
    public func close() {}
}

/// Registers a program's own engine (the process's registry). A slug that is taken:
/// `invalid_argument`.
public func registerEngine(_ engine: any InferenceEngine) throws(DepzError) {
    let strings = CStrings()
    var vt = depz_engine_vtable_t()
    vt.struct_size = UInt32(MemoryLayout<depz_engine_vtable_t>.size)
    vt.slug = try strings.add(engine.slug, "slug")
    vt.kind = try strings.add(engine.kind, "kind")
    vt.precisions = try strings.add(engine.precisions, "precisions")
    vt.is_available = { user in EngineBox.of(user).engine.isAvailable() ? 1 : 0 }
    vt.open = { user, path, session in EngineBox.of(user).open(path, nil, session) }
    vt.open_with_options = { user, path, options, session in EngineBox.of(user).open(path, options, session) }
    vt.input_count = { s in SessionBox.of(s).count(outputs: false) }
    vt.input_at = { s, i, out in SessionBox.of(s).shape(outputs: false, i, out) }
    vt.output_count = { s in SessionBox.of(s).count(outputs: true) }
    vt.output_at = { s, i, out in SessionBox.of(s).shape(outputs: true, i, out) }
    vt.run = { s, ins, nIn, outs, nOut in SessionBox.of(s).run(ins, nIn, outs, nOut) }
    vt.close = { s in
        guard let s else { return }
        Unmanaged<SessionBox>.fromOpaque(s).takeRetainedValue().session.close()
    }
    vt.release = { user in
        guard let user else { return }
        Unmanaged<EngineBox>.fromOpaque(user).release()
    }
    let user = Unmanaged.passRetained(EngineBox(engine)).toOpaque()
    vt.user = user
    let status = withExtendedLifetime(strings) { depz_engine_register(&vt) }
    if status != depzOK {
        Unmanaged<EngineBox>.fromOpaque(user).release()  // a register that fails does not call release
        throw DepzError.of(status: status)
    }
}

/// Takes an engine out of the registry; its open sessions stay valid. Unknown: `not_found`.
public func unregisterEngine(_ slug: String) throws(DepzError) {
    try withCString(slug, "slug") { (s) throws(DepzError) in try check(depz_engine_unregister(s)) }
}

/// What the C callbacks reach of a registered engine.
final class EngineBox: @unchecked Sendable {
    let engine: any InferenceEngine

    init(_ engine: any InferenceEngine) { self.engine = engine }

    static func of(_ user: UnsafeMutableRawPointer?) -> EngineBox {
        Unmanaged<EngineBox>.fromOpaque(user!).takeUnretainedValue()
    }

    func open(_ path: UnsafePointer<CChar>?, _ options: UnsafePointer<CChar>?,
              _ out: UnsafeMutablePointer<UnsafeMutableRawPointer?>?) -> depz_status {
        callbackStatus {
            guard let path, let out else { throw DepzError(.invalidArgument, "open without a path or an out pointer") }
            var opts: [String: JSONValue] = [:]
            if let options {
                guard let o = try JSONValue.parse(String(cString: options)).objectValue else {
                    throw DepzError(.invalidArgument, "the engine options are not a JSON object")
                }
                opts = o
            }
            let session = try engine.open(modelPath: String(cString: path), options: opts)
            let box = SessionBox(session)
            do {
                // the C calls that count them have no error to give: one of the program's is the open's
                try box.listAll()
            } catch {
                session.close()
                throw error
            }
            out.pointee = Unmanaged.passRetained(box).toOpaque()  // freed by close
        }
    }
}

/// What the C callbacks reach of one session of a registered engine.
final class SessionBox: @unchecked Sendable {
    let session: any InferenceEngineSession
    // what input_count / output_count listed, for the _at calls that follow
    private let listed = Locked<(inputs: [Tensor]?, outputs: [Tensor]?)>((nil, nil))

    init(_ session: any InferenceEngineSession) { self.session = session }

    static func of(_ s: UnsafeMutableRawPointer?) -> SessionBox {
        Unmanaged<SessionBox>.fromOpaque(s!).takeUnretainedValue()
    }

    private func list(outputs: Bool) throws -> [Tensor] {
        let l = try outputs ? (session.outputs() ?? []) : session.inputs()
        listed.withLock { if outputs { $0.outputs = l } else { $0.inputs = l } }
        return l
    }

    /// Both lists read once.
    func listAll() throws {
        _ = try list(outputs: false)
        _ = try list(outputs: true)
    }

    func count(outputs: Bool) -> Int {
        callbackCount { try list(outputs: outputs).count }
    }

    func shape(outputs: Bool, _ i: Int, _ out: UnsafeMutablePointer<depz_tensor_t>?) -> depz_status {
        callbackStatus {
            let cached = listed.withLock { outputs ? $0.outputs : $0.inputs }
            let l = try cached ?? list(outputs: outputs)
            guard i >= 0 && i < l.count, let out else {
                throw DepzError(.invalidArgument, "no tensor \(i) (\(l.count))", details: ["index": .int(Int64(i))])
            }
            try l[i].writeShape(into: &out.pointee)
            out.pointee.data = nil
            out.pointee.size_bytes = 0
        }
    }

    func run(_ ins: UnsafePointer<depz_tensor_t>?, _ nIn: Int, _ outs: UnsafeMutablePointer<depz_tensor_t>?,
             _ nOut: Int) -> depz_status {
        callbackStatus {
            var inputs: [Tensor] = []
            for i in 0..<nIn { inputs.append(try Tensor.read(ins![i], withData: true)) }
            let result = try session.run(inputs)
            guard result.count == nOut else {
                throw DepzError(.internal, "the run gave \(result.count) outputs, the caller has \(nOut)")
            }
            for (i, t) in result.enumerated() {
                let o = outs![i]
                guard let data = t.data else { throw DepzError(.internal, "output \(i) has no data") }
                guard data.count == o.size_bytes else {
                    throw DepzError(.internal, "output \(i): \(data.count) bytes, its buffer takes \(o.size_bytes)")
                }
                if let p = o.data, !data.isEmpty {
                    data.withUnsafeBytes { p.copyMemory(from: $0.baseAddress!, byteCount: data.count) }
                }
            }
        }
    }
}
