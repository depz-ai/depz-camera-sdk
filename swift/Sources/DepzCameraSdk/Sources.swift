// SPDX-License-Identifier: Apache-2.0
// Frame sources: a live camera, a recording (Python: FrameSource, CameraSource, MkvSource,
// SourceInfo).

import CDepz

/// What an opened source delivers (Python: SourceInfo).
public struct SourceInfo: Sendable, Equatable {
    /// The camera's serial (a recording: its camera's).
    public let serial: String
    /// The camera's name.
    public let name: String
    /// "" when unknown.
    public let cameraFamily: String
    /// The frame as delivered.
    public let width: Int32
    /// The frame as delivered, px.
    public let height: Int32
    /// The rate asked for.
    public let fps: Double
    /// A live camera (else a recording).
    public let isLive: Bool
    /// Two eyes side by side.
    public let isStereo: Bool
    /// "linux_monotonic", "windows_qpc", "macos_mach", a recording's tag; "unknown".
    public let clockDomain: String
    /// "MJPG", "YUYV"; "" = no payload.
    public let fourcc: String

    init(_ i: depz_source_info_t) {
        serial = fixedString(i.serial)
        name = fixedString(i.name)
        cameraFamily = fixedString(i.camera_family)
        width = i.width
        height = i.height
        fps = i.fps
        isLive = i.is_live != 0
        isStereo = i.is_stereo != 0
        clockDomain = fixedString(i.clock_domain)
        fourcc = fixedString(i.fourcc)
    }

    static func empty() -> depz_source_info_t {
        var i = depz_source_info_t()
        i.struct_size = UInt32(MemoryLayout<depz_source_info_t>.size)
        return i
    }
}

/// An owned reference of a depz_source.
final class SourceRef: @unchecked Sendable {
    let raw: OpaquePointer

    init(owning raw: OpaquePointer?) throws(DepzError) {
        guard let raw else { throw DepzError(.internal, "depz_source: a NULL handle with DEPZ_OK") }
        self.raw = raw
    }

    deinit { depz_source_release(raw) }
}

/// A source of frames a pipeline runs on (Python: FrameSource). The SDK's own: ``MkvSource``,
/// ``CameraSource``. One consumer at a time: not shared between threads.
public class FrameSource {
    let source: SourceRef
    /// The end of a finite source was reached (a recording that does not loop).
    public internal(set) var atEOF = false

    init(_ source: SourceRef) { self.source = source }

    /// A live camera (else a recording).
    public var isLive: Bool { false }

    /// Opens it.
    @discardableResult
    public func open() throws(DepzError) -> SourceInfo {
        try check(depz_source_open(source.raw))
        return try info()
    }

    /// What it delivers; before open: `invalid_state`.
    public func info() throws(DepzError) -> SourceInfo {
        var i = SourceInfo.empty()
        try check(depz_source_info(source.raw, &i))
        return SourceInfo(i)
    }

    /// One raw frame, waiting up to timeout (nil: no limit). nil: nothing in time, or the end of
    /// a finite source (``atEOF``). While a pipeline runs on it: `busy`.
    public func grab(timeout: Duration? = nil) throws(DepzError) -> RawFrame? {
        var f: OpaquePointer?
        let st = depz_source_grab(source.raw, timeoutMs(timeout), &f)
        if st == ErrorCode.endOfStream.rawValue {
            atEOF = true
            return nil
        }
        if st == ErrorCode.timeout.rawValue { return nil }
        try check(st)
        return try RawFrame(owning: f)
    }

    /// Closes it; it may be opened again.
    public func close() throws(DepzError) {
        try check(depz_source_close(source.raw))
    }
}

/// How a recording is replayed.
public enum ReplayMode: Sendable, Equatable, Hashable {
    /// As the camera delivered: late frames are dropped.
    case realtime
    /// Every frame, none dropped.
    case everyFrame
}

/// A recording (contracts/recording/FORMAT.md, schema 6; Python: MkvSource).
public final class MkvSource: FrameSource {
    /// The recording's file.
    public let path: String

    /// A recording to replay; opens nothing yet. Schema 3: `recording_needs_migration`, another
    /// schema: `recording_unsupported`, a missing file: `not_found` (at open).
    public init(_ path: String, replayMode: ReplayMode = .realtime, loop: Bool = false,
                pacePlayback: Bool = true) throws(DepzError) {
        let ctx = try context()
        var o = depz_replay_options_t()
        depz_replay_options_init(&o)
        o.replay_mode = depz_replay_mode(replayMode == .everyFrame ? DEPZ_REPLAY_EVERY_FRAME : DEPZ_REPLAY_REALTIME)
        o.loop = nativeSwitch(loop)
        o.pace_playback = nativeSwitch(pacePlayback)
        var raw: OpaquePointer?
        try withCString(path, "path") { (p) throws(DepzError) in
            try check(depz_source_create_recording(ctx.raw, p, &o, &raw))
        }
        self.path = path
        super.init(try SourceRef(owning: raw))
    }

    /// The recording's frames, rate and position (Python: MkvSource's frame_count, fps, ...);
    /// before open: `invalid_state`.
    public func replayInfo() throws(DepzError) -> ReplayInfo {
        var i = depz_replay_info_t()
        i.struct_size = UInt32(MemoryLayout<depz_replay_info_t>.size)
        try check(depz_source_replay_info(source.raw, &i))
        return ReplayInfo(loop: i.loop != 0, frameCount: i.frame_count, durationUs: i.duration_us,
                          fpsMeasured: i.fps_measured, fpsTarget: i.fps_target,
                          currentFrame: i.current_frame >= 0 ? i.current_frame : nil, isPaused: i.is_paused != 0,
                          atEOF: i.at_eof != 0)
    }

    /// Pauses the replay of an opened recording: no new frames until resume (a seek or a step
    /// still delivers the frame it lands on). While a pipeline runs on it: its replay control.
    public func pause() throws(DepzError) { try check(depz_source_replay_pause(source.raw)) }

    /// Plays on from where it is.
    public func resume() throws(DepzError) { try check(depz_source_replay_resume(source.raw)) }

    /// Exactly one frame forward (+1) or back (-1).
    public func step(_ direction: Int32) throws(DepzError) { try check(depz_source_replay_step(source.raw, direction)) }

    /// To a time: microseconds from the first frame.
    public func seek(ptsUs: Int64) throws(DepzError) { try check(depz_source_replay_seek_us(source.raw, ptsUs)) }

    /// To a frame by its index (0-based); outside the recording: `invalid_argument`.
    public func seek(frame: Int64) throws(DepzError) { try check(depz_source_replay_seek_frame(source.raw, frame)) }

    /// Rewinds at its end (true) or stops there.
    public func setLoop(_ loop: Bool) throws(DepzError) {
        try check(depz_source_replay_set_loop(source.raw, loop ? 1 : 0))
    }

    /// The calibration of the recording's camera.json record (Python: base_calibration); nil
    /// without one.
    public func baseCalibration() throws(DepzError) -> Calibration? {
        var out: OpaquePointer?
        let st = depz_source_base_calibration(source.raw, &out)
        if st == ErrorCode.unavailable.rawValue { return nil }
        try check(st)
        return try Calibration(owning: out)
    }

    /// The camera.json record it carries (Python: embedded_camera_info); nil without one.
    public func embeddedCameraInfo() throws(DepzError) -> JSONValue? {
        let t = try text { depz_source_embedded_camera_json(source.raw, $0, $1, $2) }
        let v = try JSONValue.parse(t)
        return v.isNull ? nil : v
    }
}

/// A live camera (Python: CameraSource). Opens nothing until ``open()`` or a pipeline's start.
public final class CameraSource: FrameSource {
    /// True: a live camera.
    public override var isLive: Bool { true }

    /// modeSlug: a ``CaptureMode`` slug, nil: the camera's default; eyeSize: the eye size
    /// delivered, nil: the camera's rule.
    public init(_ camera: CameraInfo, modeSlug: String? = nil,
                eyeSize: (width: Int32, height: Int32)? = nil) throws(DepzError) {
        var raw: OpaquePointer?
        try withOptionalCString(modeSlug, "mode_slug") { (m) throws(DepzError) in
            try check(depz_source_create_camera(camera.raw, m, eyeSize?.width ?? 0, eyeSize?.height ?? 0, &raw))
        }
        super.init(try SourceRef(owning: raw))
    }
}

/// A recording's frames, rate and position (depz_replay_info_t).
public struct ReplayInfo: Sendable, Equatable {
    /// Rewinds at its end.
    public let loop: Bool
    /// The frames of the file's frame index.
    public let frameCount: Int64
    /// The container's duration; 0 when it says none.
    public let durationUs: Int64
    /// The rate of the frame index; NaN with fewer than 2 frames.
    public let fpsMeasured: Double
    /// The rate the recorded capture mode declares.
    public let fpsTarget: Double
    /// The frame handed out last (or a seek's target); nil before the first.
    public let currentFrame: Int64?
    /// Paused, also when its end paused it.
    public let isPaused: Bool
    /// Played to its end without loop.
    public let atEOF: Bool
}
