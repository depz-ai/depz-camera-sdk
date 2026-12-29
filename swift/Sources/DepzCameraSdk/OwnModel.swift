// SPDX-License-Identifier: Apache-2.0
// A program's own depth model (Python: depz_camera_sdk_depth.DepthInferenceBase; C:
// depz_inference_create_custom), and what any inference runs once (depz_inference_infer,
// _warmup, _set_intrinsics).

import CDepz
import Dispatch

/// Pinhole intrinsics, px (Python: Intrinsics).
public struct Intrinsics: Sendable, Equatable {
    /// The focal length along x.
    public var fx: Double
    /// The focal length along y.
    public var fy: Double
    /// The principal point's x.
    public var cx: Double
    /// The principal point's y.
    public var cy: Double

    public init(fx: Double, fy: Double, cx: Double, cy: Double) {
        self.fx = fx
        self.fy = fy
        self.cx = cx
        self.cy = cy
    }
}

/// A depth model of the program's (Python: DepthInferenceBase): ``build()`` makes it an
/// ``Inference`` like one of the catalog, which a ``DepthStage`` runs. Give it a slug and
/// ``infer(left:right:width:height:)``; the rest has defaults. What a method throws fails that
/// call (the frame, under a pipeline): a ``DepzError`` with its code, another error as
/// `internal` naming its type in the details' "exception_type".
///
/// Under a pipeline ``infer(left:right:width:height:)`` runs on the model's own threads
/// (``parallelRuns`` of them), never on the pipeline's: the pipeline submits a frame and waits
/// for it between its other work, so a stop does not wait for a model call under way (its late
/// result is dropped), and the model is released once its last call has returned. An
/// ``Inference/infer(left:right:width:height:)`` of the program's calls it on the caller's
/// thread.
public protocol DepthInferenceBase: AnyObject, Sendable {
    /// The model's name.
    var slug: String { get }
    /// Its variant; "" by default.
    var variant: String { get }
    /// The engine it runs on, for information; "" by default.
    var engine: String { get }
    /// Its input size; nil (the default): any size.
    var inputSize: ModelSize? { get }
    /// A monocular model: infer gets right = nil. False by default.
    var mono: Bool { get }
    /// infer gives depth in metres, not disparity. False by default.
    var outputsDepth: Bool { get }
    /// What that depth is: metres (the default), or an affine function of the inverse depth. A slug
    /// of the catalog takes the catalog's.
    var depthOutput: DepthOutput { get }
    /// Its depth is metres only with the canvas's focal length (``setIntrinsics(_:)``): on a canvas
    /// without one it is relative. False by default.
    var metricNeedsIntrinsics: Bool { get }
    /// Its disparity ceiling, input px; nil (the default): none or not known.
    var maxDisparityPx: Double? { get }
    /// Its display name; nil (the default): the SDK's rule.
    var label: String? { get }
    /// The runs its engine computes at once; 1 by default.
    var parallelRuns: Int32 { get }
    /// Once before the first frame; never at the same time as infer. Nothing by default.
    func warmup() throws
    /// The canvas intrinsics, when they change; never at the same time as infer. Nothing by
    /// default.
    func setIntrinsics(_ intrinsics: Intrinsics) throws
    /// Its controls with their values now (Python: the model's ControlOwner controls): the inference
    /// scope of a pipeline that runs it (``ControlSet``), ``Inference/getControl(_:)`` and
    /// ``Inference/setControl(_:_:)``. What they are (all but the value) is taken once, at
    /// ``build()``; the values are read again between the model's calls, never waiting for one: while
    /// infer runs, a program reads the values before it. Empty (the default): none. A monocular model
    /// with numbers named "depth_scale" and "depth_offset", with defaults, can be scaled by
    /// ``DepthStage/fitDepthScale(_:)``.
    var controls: [Control] { get }
    /// A value set by the program, after the library's coercion (the declaration's range, step,
    /// members): a number, or a text for an enum of words. What it throws refuses the value.
    /// Never at the same time as infer: the call that sets it waits for a run under way (after
    /// 10 s: `timeout`, not set), so a value lands between two runs. Refused (read-only) by default.
    func setControl(_ name: String, _ value: ControlValue) throws
    /// One run on a canvas pair: BGR8 pictures, rows packed, width x height (the input size);
    /// right nil for a mono model. The disparity in input px (or depth in metres),
    /// width x height values row by row.
    func infer(left: [UInt8], right: [UInt8]?, width: Int, height: Int) throws -> [Float]
}

extension DepthInferenceBase {
    public var variant: String { "" }
    public var engine: String { "" }
    public var inputSize: ModelSize? { nil }
    public var mono: Bool { false }
    public var outputsDepth: Bool { false }
    public var depthOutput: DepthOutput { .metric }
    public var metricNeedsIntrinsics: Bool { false }
    public var maxDisparityPx: Double? { nil }
    public var label: String? { nil }
    public var parallelRuns: Int32 { 1 }
    public func warmup() throws {}
    public func setIntrinsics(_ intrinsics: Intrinsics) throws {}
    public var controls: [Control] { [] }
    public func setControl(_ name: String, _ value: ControlValue) throws {
        throw DepzError(.invalidArgument, "\(name) is read-only", details: ["control": .string(name)])
    }

    /// The model as an ``Inference`` (a new one each call; Python: register_inference, then
    /// build_inference of its slug).
    public func build() throws(DepzError) -> Inference {
        let ctx = try context()
        let strings = CStrings()
        var vt = depz_model_vtable_t()
        vt.struct_size = UInt32(MemoryLayout<depz_model_vtable_t>.size)
        vt.slug = try strings.add(slug, "slug")
        vt.variant = try strings.add(variant, "variant")
        vt.engine = try strings.add(engine, "engine")
        if let label { vt.label = try strings.add(label, "label") }
        vt.input_width = inputSize?.width ?? 0
        vt.input_height = inputSize?.height ?? 0
        vt.mono = mono ? 1 : 0
        vt.outputs_depth = outputsDepth ? 1 : 0
        vt.depth_output = depz_depth_output(
            depthOutput == .relativeInverse ? DEPZ_DEPTH_OUTPUT_RELATIVE_INVERSE : DEPZ_DEPTH_OUTPUT_METRIC)
        vt.metric_needs_intrinsics = metricNeedsIntrinsics ? 1 : 0
        vt.max_disparity_px = maxDisparityPx ?? 0
        vt.max_concurrent_runs = parallelRuns
        vt.warmup = { user in
            let box = ModelBox.of(user)
            return callbackStatus { try box.exclusive { try box.model.warmup() } }
        }
        vt.set_intrinsics = { user, fx, fy, cx, cy in
            let box = ModelBox.of(user)
            return callbackStatus { try box.exclusive { try box.model.setIntrinsics(Intrinsics(fx: fx, fy: fy, cx: cx, cy: cy)) } }
        }
        vt.infer = { user, left, right, out, stride in ModelBox.of(user).infer(left, right, out, stride) }
        vt.submit = { user, left, right, run in ModelBox.of(user).submit(left, right, run) }
        vt.wait = { _, run, timeoutMs in ModelRun.of(run).wait(timeoutMs) }
        vt.complete = { _, run, out, stride in
            let r = Unmanaged<ModelRun>.fromOpaque(run!).takeRetainedValue()  // the run ends here
            return r.complete(out, stride)
        }
        vt.cancel = { _, run in
            guard let run else { return }
            Unmanaged<ModelRun>.fromOpaque(run).takeRetainedValue().cancel()  // the run ends here
        }
        let box = ModelBox(self)
        if box.hasControls {
            vt.control_count = { user in
                callbackCount { ModelBox.of(user).controls().count }
            }
            vt.control_at = { user, i, out in
                callbackStatus { try writeControl(ModelBox.of(user).controls(), i, out) }
            }
            vt.control_enum_member = { user, name, i, out in
                callbackStatus { try writeEnumMember(ModelBox.of(user).controls(), name, i, out) }
            }
            vt.control_set_number = { user, name, value in
                callbackStatus {
                    try ModelBox.of(user).setControl(name.map { String(cString: $0) } ?? "", .number(value))
                }
            }
            vt.control_set_text = { user, name, value in
                callbackStatus {
                    try ModelBox.of(user).setControl(name.map { String(cString: $0) } ?? "",
                                                     .text(value.map { String(cString: $0) } ?? ""))
                }
            }
        }
        vt.release = { user in
            guard let user else { return }
            Unmanaged<ModelBox>.fromOpaque(user).release()
        }
        let user = Unmanaged.passRetained(box).toOpaque()
        vt.user = user
        var raw: OpaquePointer?
        let status = withExtendedLifetime(strings) { depz_inference_create_custom(ctx.raw, &vt, &raw) }
        if status != depzOK {
            Unmanaged<ModelBox>.fromOpaque(user).release()  // a create that fails does not call release
            throw DepzError.of(status: status)
        }
        return try Inference(owning: raw)
    }
}

/// What the C callbacks reach of an own model.
final class ModelBox: @unchecked Sendable {
    let model: any DepthInferenceBase
    /// The model's threads for the pipeline's runs: one serial queue per run it computes at
    /// once, taken in turn (the library waits for the runs in submit order).
    private let queues: [DispatchQueue]
    /// The model's gate: a run holds one of parallelRuns permits (runs overlap as the model
    /// declares); warmup, setIntrinsics and a direct infer hold them all, so they never overlap
    /// a run or each other (the library's promise to the model, which its own exclusion no
    /// longer covers once the runs are on the model's threads). The waits are first come, first
    /// served: a waiting exclusive call goes before runs queued after it.
    private let permits: DispatchSemaphore
    private let permitCount: Int
    private let writer = DispatchSemaphore(value: 1)

    /// The controls as last read. The library asks for them on the pipeline's worker, under its
    /// lock: the answer never waits for a model call under way.
    private let listed: Locked<[Control]>

    /// The model has controls (asked once: a model's list does not change).
    let hasControls: Bool

    /// How long a value to set waits for the model's call: the library's lock is held meanwhile, and
    /// a model that never returns must not hold the pipeline's stop.
    private static let setWaitS = 10

    /// The controls now; during a model call that holds the gate: as before it.
    func controls() -> [Control] {
        if hasControls, permits.wait(timeout: .now()) == .success {
            defer { permits.signal() }
            let now = model.controls
            listed.withLock { $0 = now }
        }
        return listed.withLock { $0 }
    }

    /// One value set between two model calls.
    func setControl(_ name: String, _ value: ControlValue) throws {
        let until = DispatchTime.now() + .seconds(ModelBox.setWaitS)
        let late = DepzError(.timeout, "\(name) was not set: the model's call has not returned for \(ModelBox.setWaitS) s",
                             details: ["control": .string(name)])
        guard writer.wait(timeout: until) == .success else { throw late }
        var held = 0
        defer {
            for _ in 0..<held { permits.signal() }
            writer.signal()
        }
        while held < permitCount {
            guard permits.wait(timeout: until) == .success else { throw late }
            held += 1
        }
        try model.setControl(name, value)
        let now = model.controls
        listed.withLock { $0 = now }
    }

    func shared<T>(_ body: () throws -> T) rethrows -> T {
        permits.wait()
        defer { permits.signal() }
        return try body()
    }

    func exclusive<T>(_ body: () throws -> T) rethrows -> T {
        writer.wait()
        for _ in 0..<permitCount { permits.wait() }
        defer {
            for _ in 0..<permitCount { permits.signal() }
            writer.signal()
        }
        return try body()
    }
    private let next = Locked(0)

    /// How the runs of each model ended (by the model's identity; debug builds only, read by the
    /// tests, which keep the model alive: every run that submit started ends exactly once, by
    /// complete or by cancel).
    struct RunCounts: Equatable {
        var started = 0, completed = 0, cancelled = 0, endedTwice = 0
    }
    static let runCounts = Locked<[ObjectIdentifier: RunCounts]>([:])
    let id: ObjectIdentifier

    /// Counted in debug builds only (the tests'): a release build takes no lock for it.
    @inline(__always)
    func count(_ change: (inout RunCounts) -> Void) {
        #if DEBUG
        ModelBox.runCounts.withLock { change(&$0[id, default: RunCounts()]) }
        #endif
    }

    init(_ model: any DepthInferenceBase) {
        self.model = model
        id = ObjectIdentifier(model)
        let first = model.controls
        listed = Locked(first)
        hasControls = !first.isEmpty
        let n = max(1, Int(model.parallelRuns))
        queues = (0..<n).map { DispatchQueue(label: "depz-own-model-\($0)") }
        permits = DispatchSemaphore(value: n)
        permitCount = n
    }

    static func of(_ user: UnsafeMutableRawPointer?) -> ModelBox {
        Unmanaged<ModelBox>.fromOpaque(user!).takeUnretainedValue()
    }

    /// The canvas pair as the model takes it: pixels, rows packed, and their size.
    private static func eyes(_ left: UnsafePointer<depz_image_t>?, _ right: UnsafePointer<depz_image_t>?) throws
        -> ([UInt8], [UInt8]?, Int, Int) {
        guard let left else { throw DepzError(.invalidArgument, "a run without a left eye") }
        let (l, w, h) = try picture(left.pointee)
        var r: [UInt8]?
        if let right {
            let (rp, rw, rh) = try picture(right.pointee)
            guard rw == w && rh == h else { throw DepzError(.invalidArgument, "the eyes differ in size") }
            r = rp
        }
        return (l, r, w, h)
    }

    /// The model's call, its map checked.
    fileprivate func run(_ l: [UInt8], _ r: [UInt8]?, _ w: Int, _ h: Int) throws -> [Float] {
        let map = try model.infer(left: l, right: r, width: w, height: h)
        guard map.count == w * h else {
            throw DepzError(.internal, "infer gave \(map.count) values for a \(w)x\(h) input")
        }
        return map
    }

    func infer(_ left: UnsafePointer<depz_image_t>?, _ right: UnsafePointer<depz_image_t>?,
               _ out: UnsafeMutablePointer<Float>?, _ stride: Int32) -> depz_status {
        callbackStatus {
            guard let out else { throw DepzError(.invalidArgument, "infer without an output") }
            let (l, r, w, h) = try ModelBox.eyes(left, right)
            ModelRun.write(try exclusive { try run(l, r, w, h) }, w, h, out, stride)
        }
    }

    /// A run started: the canvases copied (the library's are not kept), the model's call queued
    /// on the model's threads; returns at once.
    func submit(_ left: UnsafePointer<depz_image_t>?, _ right: UnsafePointer<depz_image_t>?,
                _ handle: UnsafeMutablePointer<UnsafeMutableRawPointer?>?) -> depz_status {
        callbackStatus {
            guard let handle else { throw DepzError(.invalidArgument, "submit without a run handle") }
            let (l, r, w, h) = try ModelBox.eyes(left, right)
            let run = ModelRun(width: w, height: h, box: self)
            let q = next.withLock { k in
                defer { k = (k + 1) % queues.count }
                return queues[k]
            }
            q.async { [self] in
                if run.dropped { return run.finish(.failure(DepzError(.aborted, "the run was dropped"))) }
                let result: Result<[Float], any Error>
                do { result = .success(try self.shared { try self.run(l, r, w, h) }) } catch { result = .failure(error) }
                run.finish(result)
            }
            handle.pointee = Unmanaged.passRetained(run).toOpaque()  // complete or cancel releases it
            count { $0.started += 1 }
        }
    }

    /// A BGR8 image's pixels, rows packed, and its size.
    static func picture(_ img: depz_image_t) throws -> ([UInt8], Int, Int) {
        guard Int(img.format) == Int(DEPZ_PIX_BGR8) else { throw DepzError(.internal, "a canvas that is not BGR8") }
        let w = Int(img.width), h = Int(img.height), stride = Int(img.stride_bytes)
        guard w >= 0, h >= 0, let p = img.data else { throw DepzError(.internal, "an empty canvas") }
        var px = [UInt8](repeating: 0, count: 3 * w * h)
        px.withUnsafeMutableBytes { o in
            for y in 0..<h { (o.baseAddress! + 3 * w * y).copyMemory(from: p + stride * y, byteCount: 3 * w) }
        }
        return (px, w, h)
    }
}

/// One run of an own model under a pipeline (depz_model_vtable_t submit / wait / complete /
/// cancel): its result once the model's call has returned.
final class ModelRun: @unchecked Sendable {
    let width: Int, height: Int
    private let box: ModelBox
    private let state = Locked<(result: Result<[Float], any Error>?, dropped: Bool, ended: Bool)>((nil, false, false))
    private let done = DispatchSemaphore(value: 0)

    init(width: Int, height: Int, box: ModelBox) {
        self.width = width
        self.height = height
        self.box = box
    }

    /// The run's end (complete or cancel), counted.
    private func end(_ how: WritableKeyPath<ModelBox.RunCounts, Int>) {
        #if DEBUG
        let twice = state.withLock { s in
            defer { s.ended = true }
            return s.ended
        }
        #else
        let twice = false
        #endif
        box.count { c in
            if twice { c.endedTwice += 1 } else { c[keyPath: how] += 1 }
        }
    }

    static func of(_ run: UnsafeMutableRawPointer?) -> ModelRun {
        Unmanaged<ModelRun>.fromOpaque(run!).takeUnretainedValue()
    }

    var dropped: Bool { state.withLock { $0.dropped } }

    func finish(_ result: Result<[Float], any Error>) {
        state.withLock { $0.result = result }
        done.signal()
    }

    /// DEPZ_OK once the model's call has returned a map; DEPZ_E_TIMEOUT before; what it threw
    /// otherwise.
    func wait(_ timeoutMs: Int32) -> depz_status {
        guard done.wait(timeout: .now() + .milliseconds(Int(max(0, timeoutMs)))) == .success else {
            return ErrorCode.timeout.rawValue
        }
        done.signal()  // stays done for a later wait
        return callbackStatus {
            if case .failure(let error) = state.withLock({ $0.result }) { throw error }
        }
    }

    func complete(_ out: UnsafeMutablePointer<Float>?, _ stride: Int32) -> depz_status {
        end(\.completed)
        return callbackStatus {
            guard let out else { throw DepzError(.invalidArgument, "complete without an output") }
            guard case .success(let map) = state.withLock({ $0.result }) else {
                throw DepzError(.invalidState, "complete of a run that has no map")
            }
            ModelRun.write(map, width, height, out, stride)
        }
    }

    /// The frame was dropped: a call not begun is skipped, a late result is dropped.
    func cancel() {
        end(\.cancelled)
        state.withLock { $0.dropped = true }
    }

    static func write(_ map: [Float], _ w: Int, _ h: Int, _ out: UnsafeMutablePointer<Float>, _ stride: Int32) {
        map.withUnsafeBytes { m in
            for y in 0..<h {
                (UnsafeMutableRawPointer(out) + y * Int(stride)).copyMemory(from: m.baseAddress! + 4 * w * y, byteCount: 4 * w)
            }
        }
    }
}

extension Inference {
    /// The engine's first run (one run with every input zero: a GPU's or NPU's first compile
    /// happens here; Python: DepthInferenceBase.warmup). Blocks. What the depth stage calls
    /// before the first frame.
    public func warmup() throws(DepzError) {
        try check(depz_inference_warmup(raw))
    }

    /// The canvas intrinsics, px (Python: DepthInferenceBase.set_intrinsics): the models that
    /// use them (a metric monocular model) keep them; the others ignore them.
    public func setIntrinsics(_ intrinsics: Intrinsics) throws(DepzError) {
        try check(depz_inference_set_intrinsics(raw, intrinsics.fx, intrinsics.fy, intrinsics.cx, intrinsics.cy))
    }

    /// Runs the model once on a canvas pair: BGR8 pictures, rows packed, of width x height (the
    /// model's input size; any size when it has none); right nil for a mono model. The
    /// disparity in canvas px, or depth in metres when it outputs depth, width x height values
    /// row by row (Python: submit, then postprocess). Blocks.
    public func infer(left: [UInt8], right: [UInt8]?, width: Int32, height: Int32) throws(DepzError) -> [Float] {
        let w = Int(width), h = Int(height)
        guard w > 0, h > 0 else {
            throw DepzError(.invalidArgument, "a picture of \(width)x\(height)",
                            details: ["width": .int(Int64(width)), "height": .int(Int64(height))])
        }
        var eyes = [("left", left)]
        if let right { eyes.append(("right", right)) }
        for (name, px) in eyes where px.count != 3 * w * h {
            throw DepzError(.invalidArgument, "\(name): \(px.count) bytes for a BGR8 picture of \(w)x\(h)",
                            details: ["argument": .string(name)])
        }
        var out = [Float](repeating: 0, count: w * h)
        func image(_ p: UnsafeRawBufferPointer) -> depz_image_t {
            var i = depz_image_t()
            i.struct_size = UInt32(MemoryLayout<depz_image_t>.size)
            i.data = p.baseAddress
            i.width = width
            i.height = height
            i.stride_bytes = 3 * width
            i.format = depz_pixel_format(DEPZ_PIX_BGR8)
            return i
        }
        let status: depz_status = left.withUnsafeBytes { l in
            var li = image(l)
            return out.withUnsafeMutableBufferPointer { o in
                if let right {
                    return right.withUnsafeBytes { r in
                        var ri = image(r)
                        return depz_inference_infer(raw, &li, &ri, o.baseAddress, 4 * width)
                    }
                }
                return depz_inference_infer(raw, &li, nil, o.baseAddress, 4 * width)
            }
        }
        try check(status)
        return out
    }
}
