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
    /// The exposures come from the camera's own record of each frame (a DEPZ Odin with the
    /// firmware feature, on Linux; a Varius that writes it into its pictures; Python: CameraSource.frame_records_active).
    public let frameRecordsActive: Bool

    /// What a program's own source delivers (``OwnSource/open()``).
    public init(serial: String = "", name: String = "", cameraFamily: String = "", width: Int32, height: Int32,
                fps: Double, isLive: Bool = false, isStereo: Bool, clockDomain: String = "unknown",
                fourcc: String = "") {
        self.serial = serial
        self.name = name
        self.cameraFamily = cameraFamily
        self.width = width
        self.height = height
        self.fps = fps
        self.isLive = isLive
        self.isStereo = isStereo
        self.clockDomain = clockDomain
        self.fourcc = fourcc
        frameRecordsActive = false
    }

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
        frameRecordsActive = i.is_frame_records_active != 0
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
    private let context: Context   // the one it was made in, kept: setProgress reaches it
    /// The fan-outs registered (the Fanout given back, the one the C side holds): alive until
    /// removed or the source released.
    let fanouts = Locked<[ObjectIdentifier: (Fanout, Fanout)]>([:])

    init(owning raw: OpaquePointer?, in context: Context) throws(DepzError) {
        guard let raw else { throw DepzError(.internal, "depz_source: a NULL handle with DEPZ_OK") }
        self.raw = raw
        self.context = context
    }

    deinit {
        // a pipeline whose last reference went inside one of its own calls still reads the source
        // for a while: its capture thread must not call what goes away here
        for (_, probe) in fanouts.withLock({ $0 }).values {
            _ = depz_source_remove_fanout(raw, fanoutCall, Unmanaged.passUnretained(probe).toOpaque())
        }
        depz_source_release(raw)
    }
}

/// A source of frames a pipeline runs on (Python: FrameSource). The SDK's own: ``MkvSource``,
/// ``CameraSource``. One consumer at a time: not shared between threads.
public class FrameSource {
    let source: SourceRef
    /// The last grab reached the end of a finite source (a recording that does not loop); false
    /// again after a seek, a step or ``open()``.
    public internal(set) var atEOF = false

    init(_ source: SourceRef) { self.source = source }

    /// A live camera (else a recording).
    public var isLive: Bool { false }
    /// It can seek (Python: is_seekable): a recording.
    public var isSeekable: Bool { false }
    /// It can pause (Python: is_pausable): a recording.
    public var isPausable: Bool { false }

    /// Opens it.
    @discardableResult
    public func open() throws(DepzError) -> SourceInfo {
        try check(depz_source_open(source.raw))
        atEOF = false
        return try info()
    }

    /// What it delivers; before open: `invalid_state`.
    public func info() throws(DepzError) -> SourceInfo {
        var i = SourceInfo.empty()
        try check(depz_source_info(source.raw, &i))
        return SourceInfo(i)
    }

    /// The size of the frames in a raw frame's payload, what a recorder declares for the stream
    /// (Python: FrameSource.capture_size), where it is not the delivered size of ``info()``; nil
    /// otherwise, and for a source that does not say. A live camera says nothing yet: the C ABI has
    /// no streamed size for it (depz_source_info_t gives the delivered one), so nil.
    public func captureSize() throws(DepzError) -> (width: Int32, height: Int32)? { nil }

    /// One raw frame, waiting up to timeout (nil: no limit). nil: nothing in time, or the end of
    /// a finite source (``atEOF``). While a pipeline runs on it: `busy`.
    public func grab(timeout: Duration? = nil) throws(DepzError) -> RawFrame? {
        var f: OpaquePointer?
        let st = depz_source_grab(source.raw, timeoutMs(timeout), &f)
        atEOF = st == ErrorCode.endOfStream.rawValue
        if atEOF { return nil }
        if st == ErrorCode.timeout.rawValue { return nil }
        try check(st)
        return try RawFrame(owning: f, grabbedFrom: source.raw)
    }

    /// Closes it; it may be opened again.
    public func close() throws(DepzError) {
        try check(depz_source_close(source.raw))
    }

    /// Every camera control of the source with its value now, in the camera family's order
    /// (Python: list_camera_controls): a live camera's read from the device; a recording's, the
    /// values recorded at the frame played last. Empty while the source is not open, or a live
    /// camera gave no control handle, or the recording names no camera family the SDK knows.
    public func listCameraControls() throws(DepzError) -> [Control] {
        var n = 0
        try check(depz_source_controls_count(source.raw, &n))
        var out: [Control] = []
        for i in 0..<n {
            var c = newControl()
            let st = depz_source_controls_at(source.raw, i, &c)
            if st == ErrorCode.invalidArgument.rawValue { break }   // the handle went away meanwhile
            try check(st)
            out.append(Control(c, members: try controlMembers(c)))
        }
        return out
    }

    /// The enum members of a control of the source.
    func controlMembers(_ c: depz_control_t) throws(DepzError) -> [EnumMember] {
        var members: [EnumMember] = []
        let name = fixedString(c.name)
        for k in 0..<Int(max(c.enum_count, 0)) {
            var m = newEnumMember()
            try withCString(name, "name") { (p) throws(DepzError) in
                try check(depz_source_control_enum_member(source.raw, p, k, &m))
            }
            members.append(enumMember(m, isText: c.is_text != 0))
        }
        return members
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
    /// True: a recording seeks.
    public override var isSeekable: Bool { true }
    /// True: a recording pauses.
    public override var isPausable: Bool { true }

    /// Its tracks, as the recording's schema describes them (Python: MkvSource.recording_tracks).
    public func recordingTracks() throws(DepzError) -> JSONValue {
        try JSONValue.parse(try text { depz_source_recording_tracks_json(source.raw, $0, $1, $2) })
    }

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
        super.init(try SourceRef(owning: raw, in: ctx))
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
                          atEOF: i.at_eof != 0, modeSlug: nonEmpty(fixedString(i.mode_slug)))
    }

    /// The frames as the file stores them, when the camera's eyes are turned (the file holds them
    /// unturned; Python: MkvSource.capture_size); else nil. Before open: `invalid_state`.
    public override func captureSize() throws(DepzError) -> (width: Int32, height: Int32)? {
        var i = depz_replay_info_t()
        i.struct_size = UInt32(MemoryLayout<depz_replay_info_t>.size)
        try check(depz_source_replay_info(source.raw, &i))
        if (i.eye_rotations_deg.0 == 0 && i.eye_rotations_deg.1 == 0) || i.stream_width <= 0 { return nil }
        return (i.stream_width, i.stream_height)
    }

    /// Pauses the replay of an opened recording: no new frames until resume (a seek or a step
    /// still delivers the frame it lands on). While a pipeline runs on it: its replay control.
    public func pause() throws(DepzError) { try check(depz_source_replay_pause(source.raw)) }

    /// Plays on from where it is.
    public func resume() throws(DepzError) { try check(depz_source_replay_resume(source.raw)) }

    /// Exactly one frame forward (+1) or back (-1).
    public func step(_ direction: Int32) throws(DepzError) {
        try check(depz_source_replay_step(source.raw, direction))
        atEOF = false
    }

    /// To a time: microseconds from the first frame.
    public func seek(ptsUs: Int64) throws(DepzError) {
        try check(depz_source_replay_seek_us(source.raw, ptsUs))
        atEOF = false
    }

    /// To a frame by its index (0-based); outside the recording: `invalid_argument`.
    public func seek(frame: Int64) throws(DepzError) {
        try check(depz_source_replay_seek_frame(source.raw, frame))
        atEOF = false
    }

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

    /// The camera controls recorded at its position (the frame handed out last, or a seek's or a
    /// step's target): {name: value}; empty before the first packet and before open (Python:
    /// MkvSource.recorded_camera_controls).
    public func recordedCameraControls() throws(DepzError) -> [String: JSONValue] {
        try JSONValue.parse(try text { depz_source_recorded_camera_controls_json(source.raw, $0, $1, $2) }).objectValue ?? [:]
    }

    /// The pipeline settings recorded at its position ("mono_eye": "left" / "right" when a
    /// monocular model saw one eye of a stereo camera); empty before the first packet and before
    /// open (Python: MkvSource.recorded_pipeline).
    public func recordedPipeline() throws(DepzError) -> [String: JSONValue] {
        try JSONValue.parse(try text { depz_source_recorded_pipeline_json(source.raw, $0, $1, $2) }).objectValue ?? [:]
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
    /// initialControls: {name: value} written at every open right after the control handle
    /// opens, in order (one that cannot be written is skipped); exposurePollS: how often the
    /// timing controls are read back, seconds (0: only at open; nil: 1 s) (Python:
    /// CameraSource(initial_controls=, exposure_poll_s=)).
    public init(_ camera: CameraInfo, modeSlug: String? = nil,
                eyeSize: (width: Int32, height: Int32)? = nil, initialControls: [String: JSONValue]? = nil,
                exposurePollS: Double? = nil) throws(DepzError) {
        var raw: OpaquePointer?
        try withOptionalCString(modeSlug, "mode_slug") { (m) throws(DepzError) in
            try check(depz_source_create_camera(camera.raw, m, eyeSize?.width ?? 0, eyeSize?.height ?? 0, &raw))
        }
        let ref = try SourceRef(owning: raw, in: camera.context)
        if let initialControls {
            try withCString(JSONValue.object(initialControls).description, "initial_controls") { (j) throws(DepzError) in
                try check(depz_source_set_initial_controls_json(ref.raw, j))
            }
        }
        if let exposurePollS {
            guard exposurePollS.isFinite else {
                throw DepzError(.invalidArgument, "exposure_poll_s is not a number", details: ["exposure_poll_s": .double(exposurePollS)])
            }
            try check(depz_source_set_exposure_poll_ns(ref.raw, Int64(min(max(0, exposurePollS), 1e9) * 1e9)))
        }
        super.init(ref)
    }

    /// Puts a calibration of the program's in place of the camera's own: the source's base
    /// calibration and, for every pipeline made on it afterwards, the calibration before any
    /// recalibration (Python: a CameraInfo whose base_calibration the program set). Kept across
    /// a close and an open. A calibration of another eye size is scaled to the capture's. A mono
    /// calibration makes the source of a stereo camera deliver one eye; a stereo one on a mono
    /// camera leaves it mono. nil: the camera's own again, with its correction store.
    /// hasCorrectionStore: recalibration reads and writes the camera's stored correction - only
    /// when the calibration is the camera's own (an equal copy), else the corrections stored
    /// would be relative to the wrong base. An open source, or one a pipeline runs on:
    /// `invalid_state`.
    public func setBaseCalibration(_ calibration: Calibration?, hasCorrectionStore: Bool = false) throws(DepzError) {
        try check(depz_source_set_base_calibration(source.raw, calibration?.raw, hasCorrectionStore ? 1 : 0))
        withExtendedLifetime(calibration) {}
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
    /// The recorded capture mode's slug ("64x36@30/MJPG/stereo"); nil without one or before
    /// open (Python: MkvSource.mode_slug).
    public let modeSlug: String?
}
