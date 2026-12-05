// SPDX-License-Identifier: Apache-2.0
// The pipeline: a source and its stages, run on the SDK's threads, frames pulled (Python:
// Pipeline, PipelineConfig, PipelineInfo, ErrorInfo, Stream).

import CDepz

/// Streams of a pipeline (Python: Stream). Enabling one enables what it needs.
public struct Streams: OptionSet, Sendable, Hashable {
    /// The DEPZ_STREAM_* bits.
    public let rawValue: UInt32
    /// Streams from their bits (DEPZ_STREAM_*).
    public init(rawValue: UInt32) { self.rawValue = rawValue }

    /// The decoded frame and the raw eyes.
    public static let raw = Streams(rawValue: UInt32(DEPZ_STREAM_RAW))
    /// The rectified eyes on the canvas.
    public static let rectified = Streams(rawValue: UInt32(DEPZ_STREAM_RECTIFIED))
    /// Disparity, canvas pixels (a stereo model).
    public static let disparity = Streams(rawValue: UInt32(DEPZ_STREAM_DISPARITY))
    /// Metric depth.
    public static let depth = Streams(rawValue: UInt32(DEPZ_STREAM_DEPTH))
    /// The point cloud.
    public static let cloud = Streams(rawValue: UInt32(DEPZ_STREAM_CLOUD))
}

/// What a full output queue does.
public enum DropPolicy: Sendable, Equatable, Hashable {
    /// Drops its oldest frame.
    case oldest
    /// The pipeline waits for the consumer.
    case block
}

/// Recalibration settings of a pipeline (Python: RecalibrationConfig).
public struct RecalibrationConfig: Sendable, Equatable {
    /// nil: continuous for a live camera, off for a recording.
    public var mode: RecalibrationMode?
    /// The correction is written to the camera.
    public var persist: Bool
    /// With persist: a copy of the correction on the web.
    public var webCopy: Bool
    /// DEPZ_TERM_* bits auto-recalibration may not change.
    public var heldTerms: UInt32

    /// The defaults: the settings' mode, the correction kept in the camera with a web copy.
    public init(mode: RecalibrationMode? = nil, persist: Bool = true, webCopy: Bool = true, heldTerms: UInt32 = 0) {
        self.mode = mode
        self.persist = persist
        self.webCopy = webCopy
        self.heldTerms = heldTerms
    }
}

/// How a pipeline runs (Python: PipelineConfig). The defaults are the C ABI's. A value the
/// reference refuses is refused by the native SDK when the pipeline is made (`invalid_argument`,
/// the reference's message).
public struct PipelineConfig: Sendable, Equatable {
    /// nil: depth with stages, rectified without.
    public var streams: Streams?
    /// Frames the output queue holds before the drop policy applies.
    public var maxOutputQueue: Int32
    /// Frames in flight; nil: the SDK's rule.
    public var pipelineDepth: Int32?
    /// nil: the source's (block for an every-frame replay, oldest otherwise).
    public var outputDropPolicy: DropPolicy?
    /// Frames only on request (Python: photo_mode).
    public var photoMode: Bool
    /// nil: the settings' defaults.
    public var recalibration: RecalibrationConfig?
    /// nil: the whole frame.
    public var roi: InferenceRoi?
    /// Pixels the right eye is shifted before matching (a near scene).
    public var disparityOffsetPx: Int32
    /// Report no_frames after this many seconds; nil: never.
    public var noFramesAfterS: Double?
    /// The canvas when no stage asks for one (width, height); nil: the eye's capture size.
    public var canvasSize: (width: Int32, height: Int32)?
    /// The eye a mono model sees; nil: left (a recording: the eye it recorded).
    public var monoEye: Eye?

    /// A configuration; every field has the C ABI's default.
    public init(streams: Streams? = nil, maxOutputQueue: Int32 = 4, pipelineDepth: Int32? = nil, outputDropPolicy: DropPolicy? = nil,
                photoMode: Bool = false, recalibration: RecalibrationConfig? = nil, roi: InferenceRoi? = nil,
                disparityOffsetPx: Int32 = 0, noFramesAfterS: Double? = 10.0,
                canvasSize: (width: Int32, height: Int32)? = nil, monoEye: Eye? = nil) {
        self.streams = streams
        self.maxOutputQueue = maxOutputQueue
        self.pipelineDepth = pipelineDepth
        self.outputDropPolicy = outputDropPolicy
        self.photoMode = photoMode
        self.recalibration = recalibration
        self.roi = roi
        self.disparityOffsetPx = disparityOffsetPx
        self.noFramesAfterS = noFramesAfterS
        self.canvasSize = canvasSize
        self.monoEye = monoEye
    }

    public static func == (a: PipelineConfig, b: PipelineConfig) -> Bool {
        a.streams == b.streams && a.maxOutputQueue == b.maxOutputQueue && a.pipelineDepth == b.pipelineDepth && a.outputDropPolicy == b.outputDropPolicy
            && a.photoMode == b.photoMode && a.recalibration == b.recalibration && a.roi == b.roi
            && a.disparityOffsetPx == b.disparityOffsetPx && a.noFramesAfterS == b.noFramesAfterS
            && a.canvasSize?.width == b.canvasSize?.width && a.canvasSize?.height == b.canvasSize?.height
            && a.monoEye == b.monoEye
    }
}

/// A problem of a running pipeline (Python: ErrorInfo).
public struct ErrorInfo: Sendable, Equatable {
    /// What went wrong.
    public let code: ErrorCode
    /// A short English line for logs.
    public let message: String
}

/// What a pipeline runs (Python: PipelineInfo).
public struct PipelineInfo: Sendable, Equatable {
    /// Started and not stopped.
    public let isRunning: Bool
    /// The model slug of the depth stage; "" without one.
    public let model: String
    /// Its variant.
    public let variant: String
    /// The engine it runs on.
    public let engine: String
    /// The model input, px.
    public let inputWidth: Int32
    /// The model input, px.
    public let inputHeight: Int32
    /// The streams in force.
    public let streams: Streams
}

/// A source and its stages (Python: Pipeline). Frames are pulled with ``get(timeout:)``. One
/// consumer: not shared between threads.
public final class Pipeline {
    let raw: OpaquePointer
    private let isReplay: Bool
    private var started = false
    private var stopped = false
    /// A replay played to its end and every frame of it taken.
    public private(set) var atEOF = false

    /// A pipeline on a source with its stages, run in this order on every frame. The pipeline
    /// holds its own references: the source and the stages may go. No I/O.
    public init(source: FrameSource, stages: [Stage] = [], config: PipelineConfig = PipelineConfig()) throws(DepzError) {
        var c = depz_pipeline_config_t()
        depz_pipeline_config_init(&c)
        c.streams = config.streams?.rawValue ?? 0
        c.max_output_queue = config.maxOutputQueue
        c.pipeline_depth = config.pipelineDepth ?? 0
        switch config.outputDropPolicy {
        case nil: c.output_drop_policy = depz_drop_policy(DEPZ_DROP_SOURCE_DEFAULT)
        case .oldest?: c.output_drop_policy = depz_drop_policy(DEPZ_DROP_OLDEST)
        case .block?: c.output_drop_policy = depz_drop_policy(DEPZ_DROP_BLOCK)
        }
        c.photo_mode = nativeSwitch(config.photoMode)
        c.disparity_offset_px = config.disparityOffsetPx
        c.no_frames_after_s = config.noFramesAfterS ?? -1.0
        switch config.monoEye {
        case nil: c.mono_eye = depz_eye(DEPZ_EYE_DEFAULT)
        case .left?: c.mono_eye = depz_eye(DEPZ_EYE_LEFT)
        case .right?: c.mono_eye = depz_eye(DEPZ_EYE_RIGHT)
        }
        if let s = config.canvasSize {
            c.canvas_width = s.width
            c.canvas_height = s.height
        }
        var recal = depz_recal_config_t()
        depz_recal_config_init(&recal)
        if let r = config.recalibration {
            recal.mode = RecalibrationMode.native(r.mode)
            recal.persist = nativeSwitch(r.persist)
            recal.web_copy = nativeSwitch(r.webCopy)
            recal.held_terms = r.heldTerms
        }
        var roi = depz_roi_t()
        roi.struct_size = UInt32(MemoryLayout<depz_roi_t>.size)
        if let r = config.roi {
            roi.x = r.x
            roi.y = r.y
            roi.w = r.w
            roi.h = r.h
            roi.frame_width = r.frameWidth
        }
        var stageRaws: [OpaquePointer?] = stages.map { $0.stage.raw }
        var out: OpaquePointer?
        let st: depz_status = withUnsafePointer(to: &recal) { recalP in
            withUnsafePointer(to: &roi) { roiP in
                c.recalibration = config.recalibration == nil ? nil : recalP
                c.roi = config.roi == nil ? nil : roiP
                return stageRaws.withUnsafeMutableBufferPointer { b in
                    depz_pipeline_create(source.source.raw, b.baseAddress, b.count, &c, &out)
                }
            }
        }
        withExtendedLifetime(stages) {}
        try check(st)
        guard let out else { throw DepzError(.internal, "depz_pipeline_create: NULL with DEPZ_OK") }
        raw = out
        isReplay = !source.isLive
    }

    deinit {
        if started && !stopped { _ = depz_pipeline_stop(raw) }
        depz_pipeline_release(raw)
    }

    /// Opens the source and prepares the stages (the depth stage warms its engine up). Blocks.
    /// Once per pipeline.
    public func start() throws(DepzError) {
        try check(depz_pipeline_start(raw, nil, nil))
        started = true
    }

    /// The next frame, waiting up to timeout (nil: no limit). nil: nothing in time, not running,
    /// or a finite source at its end with every frame taken (``atEOF``).
    public func get(timeout: Duration? = nil) throws(DepzError) -> FramePacket? {
        if !started || stopped { return nil }
        var f: OpaquePointer?
        let st = depz_pipeline_get(raw, timeoutMs(timeout), &f)
        switch st {
        case ErrorCode.endOfStream.rawValue:
            atEOF = true
            return nil
        case ErrorCode.timeout.rawValue, ErrorCode.invalidState.rawValue:
            return nil
        default:
            try check(st)
            return try FramePacket(owning: f)
        }
    }

    /// Closes the source and stops the SDK's threads of this pipeline. Frames still held stay
    /// valid.
    public func stop() throws(DepzError) {
        if stopped { return }
        stopped = true
        try check(depz_pipeline_stop(raw))
    }

    /// The last problem of a running pipeline (no_frames, capture_stopped, ...); nil: none.
    public func lastError() throws(DepzError) -> ErrorInfo? {
        var e = depz_error_t()
        e.struct_size = UInt32(MemoryLayout<depz_error_t>.size)
        try check(depz_pipeline_last_error(raw, &e))
        guard let code = ErrorCode(rawValue: e.code) else { return nil }
        return ErrorInfo(code: code, message: fixedString(e.message))
    }

    /// What the pipeline runs (Python: Pipeline.info).
    public func info() throws(DepzError) -> PipelineInfo {
        var i = depz_pipeline_info_t()
        i.struct_size = UInt32(MemoryLayout<depz_pipeline_info_t>.size)
        try check(depz_pipeline_info(raw, &i))
        return PipelineInfo(isRunning: i.is_running != 0, model: fixedString(i.model), variant: fixedString(i.variant),
                            engine: fixedString(i.engine), inputWidth: i.input_width, inputHeight: i.input_height,
                            streams: Streams(rawValue: i.streams))
    }

    /// What its source delivers (Python: Pipeline.source_info).
    public func sourceInfo() throws(DepzError) -> SourceInfo {
        var i = SourceInfo.empty()
        try check(depz_pipeline_source_info(raw, &i))
        return SourceInfo(i)
    }

    /// The controls of one scope (Python: pipeline.controls(scope)).
    public func controls(_ scope: ControlScope) -> ControlSet { ControlSet(pipeline: self, scope: scope) }

    /// Recording what the source delivers (Python: pipeline.recording).
    public var recording: Recording { Recording(pipeline: self) }

    /// Moving through a recording (Python: pipeline.replay); nil for a live camera.
    public var replay: Replay? { isReplay ? Replay(pipeline: self) : nil }

    /// Puts a calibration of the program's in force instead of the source's (Python:
    /// Pipeline.set_calibration): a running pipeline between two frames, one not running at once.
    /// A mono calibration on a stereo source: `invalid_argument`; a stereo one of another size is
    /// scaled to the source.
    public func setCalibration(_ calibration: Calibration) throws(DepzError) {
        try check(depz_pipeline_set_calibration(raw, calibration.raw))
    }

    /// The calibration in force now, with its correction (Python: active_calibration); nil when
    /// the source has none.
    public func activeCalibration() throws(DepzError) -> Calibration? {
        var out: OpaquePointer?
        let st = depz_pipeline_calibration(raw, &out)
        if st == ErrorCode.unavailable.rawValue { return nil }
        try check(st)
        return try Calibration(owning: out)
    }
}

/// What a recording ended with (Python: RecordingResult).
public struct RecordingResult: Sendable, Equatable {
    /// The file.
    public let path: String
    /// Frames written.
    public let frames: Int64
    /// The camera's frames' bytes (not the file's size).
    public let bytes: Int64
    /// Recorded time, first to last frame, by their times.
    public let durationS: Double
    /// Frames the writer could not keep up with.
    public let dropped: Int64
    /// The frame as recorded, px.
    public let width: Int32
    /// The frame as recorded, px.
    public let height: Int32
    /// The capture mode's slug.
    public let captureMode: String
    /// The writer's failure; nil none.
    public let error: String?

    init(_ r: depz_recording_result_t) {
        path = fixedString(r.path)
        frames = r.frames
        bytes = r.bytes
        durationS = r.duration_s
        dropped = r.dropped
        width = r.width
        height = r.height
        captureMode = fixedString(r.capture_mode)
        error = r.has_error != 0 ? fixedString(r.error) : nil
    }
}

/// A recording under way (Python: RecordingStatus).
public struct RecordingStatus: Sendable, Equatable {
    /// The file being written.
    public let path: String
    /// Frames written so far.
    public let framesWritten: Int64
    /// The camera's frames' bytes so far.
    public let bytesWritten: Int64
    /// Frames the writer could not keep up with.
    public let dropped: Int64
    /// First frame to the latest, by their times.
    public let durationS: Double
    /// Paused: frames are not written.
    public let isPaused: Bool
    /// The frame as recorded, px.
    public let width: Int32
    /// The frame as recorded, px.
    public let height: Int32
    /// The capture mode's slug.
    public let captureMode: String
    /// The writer's failure; nil none.
    public let error: String?
}

/// Recording the pipeline's source, the camera's own bytes, to an MKV file (Python:
/// pipeline.recording). One recording per pipeline at a time.
public struct Recording {
    let pipeline: Pipeline

    /// Starts recording on the running pipeline; cameraControls: the controls the file starts
    /// with (nil: as the camera reports them).
    public func start(_ path: String, cameraControls: [String: JSONValue]? = nil) throws(DepzError) {
        var o = depz_recording_options_t()
        depz_recording_options_init(&o)
        let strings = CStrings()
        if let c = cameraControls { o.camera_controls_json = try strings.add(JSONValue.object(c).description, "camera_controls") }
        try withExtendedLifetime(strings) { () throws(DepzError) in
            try withCString(path, "path") { (p) throws(DepzError) in try check(depz_recording_start(pipeline.raw, p, &o)) }
        }
    }

    /// Ends it: the file is complete.
    public func stop() throws(DepzError) -> RecordingResult {
        var r = depz_recording_result_t()
        r.struct_size = UInt32(MemoryLayout<depz_recording_result_t>.size)
        try check(depz_recording_stop(pipeline.raw, &r))
        return RecordingResult(r)
    }

    /// Stops writing frames until resume; the file stays open.
    public func pause() throws(DepzError) { try check(depz_recording_pause(pipeline.raw)) }

    /// Writes frames again.
    public func resume() throws(DepzError) { try check(depz_recording_resume(pipeline.raw)) }

    /// The recording under way; nil when idle.
    public func status() throws(DepzError) -> RecordingStatus? {
        var s = depz_recording_status_t()
        s.struct_size = UInt32(MemoryLayout<depz_recording_status_t>.size)
        try check(depz_recording_status(pipeline.raw, &s))
        let path = fixedString(s.path)
        if path.isEmpty { return nil }
        return RecordingStatus(path: path, framesWritten: s.frames_written, bytesWritten: s.bytes_written,
                               dropped: s.dropped, durationS: s.duration_s, isPaused: s.is_paused != 0, width: s.width,
                               height: s.height, captureMode: fixedString(s.capture_mode),
                               error: s.has_error != 0 ? fixedString(s.error) : nil)
    }

    /// One frame as a recording of its own (Python: capture_still).
    public func captureStill(_ path: String, timeout: Duration = .seconds(2)) throws(DepzError) -> RecordingResult {
        var r = depz_recording_result_t()
        r.struct_size = UInt32(MemoryLayout<depz_recording_result_t>.size)
        try withCString(path, "path") { (p) throws(DepzError) in
            try check(depz_recording_capture_still(pipeline.raw, p, timeoutMs(timeout), &r))
        }
        return RecordingResult(r)
    }
}

/// Moving through a recording on a running pipeline (Python: pipeline.replay): pause, seek,
/// step. Not running: `invalid_state`.
public struct Replay {
    let pipeline: Pipeline

    private func status() throws(DepzError) -> depz_replay_status_t {
        var s = depz_replay_status_t()
        s.struct_size = UInt32(MemoryLayout<depz_replay_status_t>.size)
        try check(depz_replay_status(pipeline.raw, &s))
        return s
    }

    /// Paused, also when it paused itself at its end.
    public var isPaused: Bool { get throws(DepzError) { try status().is_paused != 0 } }

    /// Played to its end (without loop) and every frame taken; false again after a seek or a step.
    public var atEOF: Bool { get throws(DepzError) { try status().at_eof != 0 } }

    /// No new frames until resume (a seek or a step still shows the frame it lands on).
    public func pause() throws(DepzError) { try check(depz_replay_pause(pipeline.raw)) }

    /// Plays on from where it is.
    public func resume() throws(DepzError) { try check(depz_replay_resume(pipeline.raw)) }

    /// To a time: microseconds from the first frame (FramePacket.ptsUs).
    public func seek(ptsUs: Int64) throws(DepzError) { try check(depz_replay_seek_us(pipeline.raw, max(0, ptsUs))) }

    /// To a frame by its index (0-based); outside the recording: `invalid_argument`.
    public func seek(frame: Int64) throws(DepzError) { try check(depz_replay_seek_frame(pipeline.raw, frame)) }

    /// Exactly one frame forward (+1) or back (-1); pause first.
    public func step(_ direction: Int32) throws(DepzError) {
        guard direction == 1 || direction == -1 else {
            throw DepzError(.invalidArgument, "step takes +1 or -1, got \(direction)")
        }
        try check(depz_replay_step(pipeline.raw, direction))
    }
}
