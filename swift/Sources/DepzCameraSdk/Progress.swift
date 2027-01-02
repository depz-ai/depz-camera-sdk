// SPDX-License-Identifier: Apache-2.0
//
// What a start or an install does now, as events (contracts/sdk/progress.json: the words and the rules).
import CDepz
import Foundation
#if canImport(os)
import os
#endif

/// What a call is at.
public enum ProgressStep: Sendable, Hashable, CaseIterable {
    /// `Pipeline.start` opens the source; name: the camera's serial.
    case camera
    /// A model's files; name: the file.
    case download
    /// The model on its engine; name: the engine's slug.
    case prepare
    /// Waiting for a pipeline's first picture.
    case picture
    /// An engine pack's files; name: the component.
    case engines

    /// A number this SDK has no word for: a later library's.
    case unknown(Int32)

    /// Those with a word, in the order of their numbers.
    public static let allCases: [Self] = [.camera, .download, .prepare, .picture, .engines]
    /// Its word in contracts/sdk/progress.json; "unknown" for a number without one.
    public var rawValue: String {
        switch self {
        case .camera: return "camera"
        case .download: return "download"
        case .prepare: return "prepare"
        case .picture: return "picture"
        case .engines: return "engines"
        case .unknown: return "unknown"
        }
    }

    static func of(native v: Int32) -> Self { allCases.indices.contains(Int(v)) ? allCases[Int(v)] : .unknown(v) }
}

/// Where a step is.
public enum ProgressState: Sendable, Hashable, CaseIterable {
    /// It begins.
    case begin
    /// It goes on: told at least once a second.
    case going
    /// It did what it is for.
    case end
    /// It did not: the call says why, or goes on with another engine.
    case stopped

    /// A number this SDK has no word for: a later library's.
    case unknown(Int32)

    /// Those with a word, in the order of their numbers.
    public static let allCases: [Self] = [.begin, .going, .end, .stopped]
    /// Its word in contracts/sdk/progress.json; "unknown" for a number without one.
    public var rawValue: String {
        switch self {
        case .begin: return "begin"
        case .going: return "going"
        case .end: return "end"
        case .stopped: return "stopped"
        case .unknown: return "unknown"
        }
    }

    static func of(native v: Int32) -> Self { allCases.indices.contains(Int(v)) ? allCases[Int(v)] : .unknown(v) }
}

/// What a step is doing when that is not its plain work.
public enum ProgressDetail: Sendable, Hashable, CaseIterable {
    /// Its plain work.
    case none
    /// Another program downloads or installs the same.
    case waitingForOther
    /// The size and the hash of what is there.
    case checking
    /// An archive is unpacked.
    case unpacking
    /// TensorRT makes the model's plan: minutes, once per model, size and GPU.
    case building
    /// The engine's first run.
    case warmup
    /// One eye of the camera sent no picture: its stream is started again.
    case startingAgain

    /// A number this SDK has no word for: a later library's.
    case unknown(Int32)

    /// Those with a word, in the order of their numbers.
    public static let allCases: [Self] = [.none, .waitingForOther, .checking, .unpacking, .building, .warmup, .startingAgain]
    /// Its word in contracts/sdk/progress.json; "unknown" for a number without one.
    public var rawValue: String {
        switch self {
        case .none: return ""
        case .waitingForOther: return "waiting_for_other"
        case .checking: return "checking"
        case .unpacking: return "unpacking"
        case .building: return "building"
        case .warmup: return "warmup"
        case .startingAgain: return "starting_again"
        case .unknown: return "unknown"
        }
    }

    static func of(native v: Int32) -> Self { allCases.indices.contains(Int(v)) ? allCases[Int(v)] : .unknown(v) }
}

/// How the SDK's own progress line is shown (``Settings/progress``, DEPZ_PROGRESS).
public enum ProgressMode: String, Sendable, Equatable, Hashable, CaseIterable {
    /// One line of a terminal; nothing where there is none.
    case auto = "auto"
    /// Nothing.
    case off = "off"
    /// Lines of their own, one every 10 seconds.
    case plain = "plain"
    /// One JSON document a line.
    case json = "json"

    static func of(native v: Int32) -> Self { allCases.indices.contains(Int(v)) ? allCases[Int(v)] : .auto }
    var native: Int32 { Int32(Self.allCases.firstIndex(of: self)!) }
}

/// One event of what takes time. A number that is not known is nil; none is a guess: `secondsLeft` is what is
/// left of the bytes at the speed of the last seconds.
public struct ProgressEvent: Sendable, Equatable {
    /// What the call is at.
    public let step: ProgressStep
    /// Where that is.
    public let state: ProgressState
    /// What it is doing.
    public let detail: ProgressDetail
    /// The file, the engine, the component or the camera's serial; "" when there is none.
    public let name: String
    /// Which of ``items`` files, from 1.
    public let item: Int
    /// How many files.
    public let items: Int
    /// Bytes of this file so far.
    public let done: Int64?
    /// Bytes of this file.
    public let total: Int64?
    /// Over the last 5 seconds.
    public let bytesPerSecond: Double?
    /// Only while bytes arrive.
    public let secondsLeft: Double?
    /// How long no byte has come, while some are awaited, in seconds.
    public let quiet: Double?
    /// Seconds since the step began.
    public let elapsed: Double
    /// How many seconds the same preparation took on this machine before.
    public let earlier: Double?
    /// ``earlier`` is another model's on this engine.
    public let earlierOtherModel: Bool

    init(_ e: depz_progress_event_t) {
        func known(_ v: Double) -> Double? { v < 0 ? nil : v }
        step = .of(native: e.step)
        state = .of(native: e.state)
        detail = .of(native: e.detail)
        name = staticString(e.name)
        item = Int(e.item)
        items = Int(e.items)
        done = e.done < 0 ? nil : e.done
        total = e.total < 0 ? nil : e.total
        bytesPerSecond = known(e.bytes_per_s)
        secondsLeft = known(e.seconds_left)
        quiet = known(e.quiet_s)
        elapsed = e.elapsed_s
        earlier = known(e.earlier_s)
        earlierOtherModel = e.earlier_other_model != 0
    }
}

/// The progress of a blocking call, on its thread, at least once a second. Return false to cancel
/// (`aborted`); an error it throws cancels too and is what the call throws. At a step's last event
/// (``ProgressState/end``, ``ProgressState/stopped``) there is nothing to cancel: an error thrown there is only logged
/// (the system's log; on Linux, standard error), and the call keeps its result.
public typealias ProgressFunction = (_ event: ProgressEvent) throws(DepzError) -> Bool

/// A function with a typed error, in a struct: inside a generic type (``Locked``) the bare function needs iOS 18.
private struct ProgramFunction: Sendable {
    let call: @Sendable (ProgressEvent) throws(DepzError) -> Bool
}

/// The program's function (``setProgress(_:)``), and what it threw while the first picture was awaited, by thread.
private let program = Locked<(function: ProgramFunction?, thrown: [ObjectIdentifier: DepzError])>((nil, [:]))

/// The program's progress function: told what ``downloadModel(_:_:engine:inputSize:progress:)``,
/// ``buildInference(_:_:engine:inputSize:progress:)``, ``prepareModel(_:_:engine:inputSize:options:progress:)``,
/// ``installEngines(_:progress:options:)`` and ``Pipeline/start(progress:)`` do when the call has no function of its
/// own, and of a pipeline's wait for its first picture (``ProgressStep/picture``, in ``Pipeline/get(timeout:)`` and
/// ``Pipeline/waitPhoto(timeout:)``). It runs on the thread of the call: an app hands the event to its main actor.
/// Return false to cancel: the call throws `aborted` (a pipeline whose first picture was awaited runs on); an error
/// it throws is what the call throws, but at a step's last event it is only logged (``ProgressFunction``). Kept across a
/// later ``configure(_:)``, in force for everything made before too; a call that runs meanwhile tells the new one from its
/// next event on (one that began with the SDK's own line keeps the line).
///
/// nil, as at the start: the platform's default. On macOS and Linux that is the SDK's own line, shown only where
/// standard error is a terminal and a step takes longer than a second; on an iPhone and iPad nothing is ever printed.
/// nil is not silence: that is ``Settings/progress`` = ``ProgressMode/off``, or DEPZ_PROGRESS=off.
public func setProgress(_ function: (@Sendable (_ event: ProgressEvent) throws(DepzError) -> Bool)?) throws(DepzError) {
    var kept: ProgramFunction?
    if let function { kept = ProgramFunction(call: function) }
    program.withLock { [kept] in $0.function = kept }
    for ctx in liveContexts() { try listen(ctx) }
}

/// Gives a context the function that is in force: the program's, else the platform's default.
func listen(_ ctx: Context) throws(DepzError) {
    let (fn, user) = defaultListener(ctx)
    try check(depz_context_set_progress(ctx.raw, fn, user))
}

/// What a context is told by when a call has no function of its own: the program's, else the platform's default.
func defaultListener(_ ctx: Context?) -> (depz_progress_event_fn?, UnsafeMutableRawPointer?) {
    if program.withLock({ $0.function != nil }) { return (tellProgram, nil) }
    #if os(macOS) || os(Linux) || os(Windows)
    if let ctx { return (depz_progress_print, UnsafeMutableRawPointer(ctx.raw)) }
    #endif
    return (nil, nil)
}

/// Where an error goes that came too late to end a call.
let lateErrors = Locked<@Sendable (String) -> Void> { text in
    #if canImport(os)
    Logger(subsystem: "ai.depz.camera", category: "progress").warning("\(text, privacy: .public)")
    #else
    FileHandle.standardError.write(Data("\(text)\n".utf8))
    #endif
}

private func logLate(_ error: DepzError) {
    let log = lateErrors.withLock { $0 }
    log("depz_camera_sdk.progress: the progress function threw, the call goes on: \(error.code.name): \(error.message)")
}

/// What a function's answer is for the library. An error cancels and is kept for the caller; at a step's last event the
/// library takes no cancel, and the call may have its result: the error is only logged.
private func answer(_ function: ProgressFunction, _ event: ProgressEvent, keep: (DepzError) -> Void) -> Int32 {
    do throws(DepzError) {
        return try function(event) ? 0 : 1
    } catch {
        if event.state == .end || event.state == .stopped {
            logLate(error)
            return 0
        }
        keep(error)
        return 1
    }
}

/// The status of a call, once: what the function threw is thrown here when that ended the call.
private func ended(_ status: depz_status, _ thrown: DepzError?) throws(DepzError) -> depz_status {
    if let thrown {
        if status == ErrorCode.aborted.rawValue { throw thrown }
        logLate(thrown)   // the call ended otherwise: its own result counts
    }
    return status
}

private let tellProgram: depz_progress_event_fn = { _, event in
    guard let function = program.withLock({ $0.function }) else { return 0 }
    return answer(function.call, ProgressEvent(event!.pointee)) { error in
        let thread = ObjectIdentifier(Thread.current)
        program.withLock { $0.thrown[thread] = error }
    }
}

/// A call that may tell the program's function: an error that threw is thrown here.
func told(_ call: () -> depz_status) throws(DepzError) -> depz_status {
    let status = call()
    let thrown = program.withLock { $0.thrown.isEmpty ? nil : $0.thrown.removeValue(forKey: ObjectIdentifier(Thread.current)) }
    return try ended(status, thrown)
}

/// The callback's state across the C call: the closure, and the error it threw.
private final class ProgressBox {
    let body: ProgressFunction
    var thrown: DepzError?
    init(_ body: @escaping ProgressFunction) { self.body = body }
}

/// Runs call with the C progress callback and its user pointer; the callback's own error, if it threw one, is
/// thrown instead of the library's `aborted`. Without progress: nil, nil, and the context's function is told; an
/// engine install (`hasContext` false) has none, so it is given what a context has.
func withProgress(_ progress: ProgressFunction?, hasContext: Bool = true,
                  _ call: (depz_progress_event_fn?, UnsafeMutableRawPointer?) -> depz_status) throws(DepzError) {
    guard let progress else {
        if hasContext { return try check(told { call(nil, nil) }) }
        let ctx = try? context()   // settings that cannot be read do not stop an install
        let (fn, user) = defaultListener(ctx)
        return try withExtendedLifetime(ctx) { () throws(DepzError) in try check(told { call(fn, user) }) }
    }
    let box = ProgressBox(progress)
    let user = Unmanaged.passUnretained(box).toOpaque()
    let fn: depz_progress_event_fn = { user, event in
        let box = Unmanaged<ProgressBox>.fromOpaque(user!).takeUnretainedValue()
        if box.thrown != nil { return 1 }
        return answer(box.body, ProgressEvent(event!.pointee)) { box.thrown = $0 }
    }
    let st = withExtendedLifetime(box) { call(fn, user) }
    try check(ended(st, box.thrown))
}
