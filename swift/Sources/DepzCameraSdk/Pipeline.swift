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

/// What a full output queue does (``PipelineConfig/outputDropPolicy``; nil there: the source's).
/// Its raw value is the C ABI's depz_drop_policy, so any value can be given, as in every other
/// language: one the SDK does not know is refused when the pipeline is made (`invalid_argument`).
public struct DropPolicy: RawRepresentable, Sendable, Equatable, Hashable, CustomStringConvertible {
    /// depz_drop_policy.
    public let rawValue: Int32

    /// A policy by its C value.
    public init(rawValue: Int32) { self.rawValue = rawValue }

    /// Drops its oldest frame.
    public static let oldest = DropPolicy(rawValue: Int32(DEPZ_DROP_OLDEST))
    /// The pipeline waits for the consumer.
    public static let block = DropPolicy(rawValue: Int32(DEPZ_DROP_BLOCK))

    /// "oldest", "block", or "policy N" for another value.
    public var description: String {
        switch self {
        case .oldest: return "oldest"
        case .block: return "block"
        default: return "policy \(rawValue)"
        }
    }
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
    /// nil: this computer's (``boardInfo()``: light on a Raspberry Pi 4, else normal).
    public var profile: RecalibrationProfile?

    /// The defaults: the settings' mode, the correction kept in the camera with a web copy.
    public init(mode: RecalibrationMode? = nil, persist: Bool = true, webCopy: Bool = true, heldTerms: UInt32 = 0,
                profile: RecalibrationProfile? = nil) {
        self.profile = profile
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
    /// An engine run unfinished for this many seconds, or 20 times the measured run if longer, ends
    /// the pipeline with engineStalled (a GPU driver hang); nil: never (0 or NaN: invalidArgument).
    public var engineStallAfterS: Double?
    /// The canvas when no stage asks for one (width, height); nil: the eye's capture size.
    public var canvasSize: (width: Int32, height: Int32)?
    /// The eye a mono model sees; nil: left (a recording: the eye it recorded).
    public var monoEye: Eye?

    /// The C config's default engineStallAfterS (30 s; the reference's ENGINE_STALL_AFTER_S).
    public static var defaultEngineStallAfterS: Double {
        var c = depz_pipeline_config_t()
        depz_pipeline_config_init(&c)
        return c.engine_stall_after_s
    }

    /// A configuration; every field has the C ABI's default.
    public init(streams: Streams? = nil, maxOutputQueue: Int32 = 4, pipelineDepth: Int32? = nil, outputDropPolicy: DropPolicy? = nil,
                photoMode: Bool = false, recalibration: RecalibrationConfig? = nil, roi: InferenceRoi? = nil,
                disparityOffsetPx: Int32 = 0, noFramesAfterS: Double? = 10.0,
                engineStallAfterS: Double? = PipelineConfig.defaultEngineStallAfterS,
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
        self.engineStallAfterS = engineStallAfterS
        self.canvasSize = canvasSize
        self.monoEye = monoEye
    }

    public static func == (a: PipelineConfig, b: PipelineConfig) -> Bool {
        a.streams == b.streams && a.maxOutputQueue == b.maxOutputQueue && a.pipelineDepth == b.pipelineDepth && a.outputDropPolicy == b.outputDropPolicy
            && a.photoMode == b.photoMode && a.recalibration == b.recalibration && a.roi == b.roi
            && a.disparityOffsetPx == b.disparityOffsetPx && a.noFramesAfterS == b.noFramesAfterS
            && a.engineStallAfterS == b.engineStallAfterS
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
    /// More about it (Python: ErrorInfo.detail); nil: none. The C ABI's depz_error_t carries no
    /// detail, so a running pipeline's errors have none.
    public let detail: String?

    public init(code: ErrorCode, message: String, detail: String? = nil) {
        self.code = code
        self.message = message
        self.detail = detail
    }
}

/// What a filter of the depth stage's chain works on (Python: FilterInfo.operates_on). Its raw
/// value is the C ABI's word, so a word this binding does not name is kept as it is.
public struct FilterDomain: RawRepresentable, Sendable, Equatable, Hashable, CustomStringConvertible {
    /// "disparity", "depth" or "point_cloud".
    public let rawValue: String
    /// A domain by its word.
    public init(rawValue: String) { self.rawValue = rawValue }

    /// Disparity, before depth.
    public static let disparity = FilterDomain(rawValue: "disparity")
    /// Depth, after it.
    public static let depth = FilterDomain(rawValue: "depth")
    /// The point cloud.
    public static let pointCloud = FilterDomain(rawValue: "point_cloud")

    /// The word.
    public var description: String { rawValue }
}

/// One filter of a pipeline's depth stage's chain (Python: FilterInfo); its controls are the
/// pipeline's scope "filter:<slug>".
public struct FilterInfo: Sendable, Equatable, Hashable {
    /// Its id: "reliability", "speckle", ...
    public let slug: String
    /// A short English name (the slug when it has none).
    public let label: String
    /// What it works on.
    public let operatesOn: FilterDomain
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
    /// The depth stage runs a monocular model on a source with two eyes, so ``PipelineConfig/monoEye``
    /// chooses the eye it sees; false otherwise (a stereo model, or a source of one eye, where
    /// monoEye is ignored) (Python: PipelineInfo.mono_eye_applies).
    public let monoEyeApplies: Bool
    /// What the depth it delivers is now (Python: PipelineInfo.depth_scale_kind).
    public let depthScaleKind: DepthScaleKind
    /// The model's display name ("SGBM (360x640)", "lite-any-stereo on onnx-cpu"); "" without a
    /// model (Python: PipelineInfo.model_label).
    public let modelLabel: String
    /// The region of the depth stage in force; nil: the whole frame (Python: PipelineInfo.roi).
    public let roi: InferenceRoi?
    /// The intrinsics of the images it delivers now; nil until the first frame, or for a source
    /// without a calibration (Python: PipelineInfo.canvas_intrinsics).
    public let canvasIntrinsics: Intrinsics?
    /// The depth model's disparity ceiling, in its input's pixels; nil: none (a model without a
    /// fixed ceiling: a monocular one, a classical matcher; or no depth stage) (Python:
    /// PipelineInfo.max_disparity_px).
    public let maxDisparityPx: Double?
    /// The depth model was verified with a disparity offset; false without a depth stage
    /// (Python: PipelineInfo.disparity_offset_verified).
    public let disparityOffsetVerified: Bool
    /// How the rectified frame is fitted into the canvas: the calibration in force's control
    /// canvas_fit_mode ("fit-with-padding-middle", ...); "" while the source has no calibration
    /// (Python: PipelineInfo.canvas_fit_mode).
    public let canvasFitMode: String
    /// The filters of the depth stage's chain, in its order; none without a depth stage (Python:
    /// PipelineInfo.filters).
    public let filters: [FilterInfo]
    /// Where the rectified eye sits in the canvas; nil until the pipeline has placed its first
    /// frame (Python: PipelineInfo.canvas_layout).
    public let canvasLayout: CanvasLayout?
    /// Whether the two eyes see anything in common, from a look once a second at the pictures a
    /// stereo model gets; the depth itself does not change with it (Python: PipelineInfo.eyes_view).
    public let eyesView: EyesView
    /// Nothing nearer than this has a depth, metres: the model's disparity ceiling at this camera's
    /// focal length and baseline; nil: not known (no ceiling, a wide-angle window, not started)
    /// (Python: PipelineInfo.nearest_m).
    public let nearestM: Double?
}

/// The live performance counters of a pipeline, a snapshot (Python: PipelineMetrics): rates
/// smoothed over a window, totals since start, and p50 / p95 timings, microseconds.
public struct PipelineMetrics: Sendable, Equatable {
    /// Frames grabbed per second.
    public let cameraFps: Double
    /// Frames through the stages per second.
    public let inferenceFps: Double
    /// Frames the source lost since start.
    public let cameraDrops: Int64
    /// Frames the output queue dropped since start.
    public let outputDrops: Int64
    /// Source losses per second now.
    public let cameraDropsPerS: Double
    /// Output drops per second now.
    public let outputDropsPerS: Double
    /// Decoding a frame, p50.
    public let decodeP50Us: Int64
    /// Rectifying a frame, p50.
    public let rectifyP50Us: Int64
    /// The model's run, p50.
    public let inferenceP50Us: Int64
    /// The model's run, p95.
    public let inferenceP95Us: Int64
    /// What follows the model (filters, depth, point cloud), p50.
    public let postprocessP50Us: Int64
    /// One turn of the pipeline's worker, p50.
    public let workerLoopP50Us: Int64
    /// One turn of the pipeline's worker, p95.
    public let workerLoopP95Us: Int64
    /// Engine runs under way.
    public let inferenceInFlight: Int64
}

/// What the depth a pipeline delivers is now (Python: PipelineInfo.depth_scale_kind).
public enum DepthScaleKind: Sendable, Equatable, Hashable {
    /// Metres: a stereo model, a metric monocular model with the canvas's focal length, or no
    /// depth stage.
    case metric
    /// The right order, no metres: Depth Anything at its defaults, Metric3D on a canvas without
    /// a focal length.
    case relative
    /// A monocular model whose depth_scale / depth_offset are not their defaults
    /// (``DepthStage/fitDepthScale(_:)``, or set).
    case userScaled

    init(native k: depz_depth_scale_kind) {
        switch Int(k) {
        case Int(DEPZ_DEPTH_SCALE_RELATIVE): self = .relative
        case Int(DEPZ_DEPTH_SCALE_USER_SCALED): self = .userScaled
        default: self = .metric
        }
    }
}

/// Whether the two eyes of a stereo pipeline see anything in common (Python: PipelineInfo.eyes_view).
public enum EyesView: Sendable, Equatable, Hashable {
    /// No stereo depth stage, too few looks yet, no fresh frame, or a scene that does not let it be
    /// judged (a bare wall, a pattern that repeats): depth may well be right there.
    case unknown
    /// They do.
    case common
    /// A lens is covered, it is dark, or everything is nearer than ``PipelineInfo/nearestM``: the
    /// depth shown now is a guess.
    case noCommonPoints

    init(native v: depz_eyes_view) {
        switch Int(v) {
        case Int(DEPZ_EYES_VIEW_COMMON): self = .common
        case Int(DEPZ_EYES_VIEW_NO_COMMON_POINTS): self = .noCommonPoints
        default: self = .unknown
        }
    }
}

/// A source and its stages (Python: Pipeline). Frames are pulled with ``get(timeout:)``. One
/// consumer: not shared between threads.
public final class Pipeline {
    let raw: OpaquePointer
    private let source: SourceRef   // its fan-outs are called for as long as the pipeline runs
    private let isReplay: Bool
    private var started = false
    private var stopped = false
    /// A replay played to its end and every frame of it taken; false again after a seek or a step.
    public internal(set) var atEOF = false

    /// A pipeline on a source with its stages, run in this order on every frame. The pipeline
    /// holds its own references: the source and the stages may go. No I/O.
    public init(source: FrameSource, stages: [Stage] = [], config: PipelineConfig = PipelineConfig()) throws(DepzError) {
        var c = depz_pipeline_config_t()
        depz_pipeline_config_init(&c)
        c.streams = config.streams?.rawValue ?? 0
        c.max_output_queue = config.maxOutputQueue
        c.pipeline_depth = config.pipelineDepth ?? 0
        c.output_drop_policy = depz_drop_policy(config.outputDropPolicy?.rawValue ?? Int32(DEPZ_DROP_SOURCE_DEFAULT))
        c.photo_mode = nativeSwitch(config.photoMode)
        c.disparity_offset_px = config.disparityOffsetPx
        c.no_frames_after_s = config.noFramesAfterS ?? -1.0
        c.engine_stall_after_s = config.engineStallAfterS ?? -1.0
        c.mono_eye = depz_eye(config.monoEye?.rawValue ?? Int32(DEPZ_EYE_DEFAULT))
        if let s = config.canvasSize {
            c.canvas_width = s.width
            c.canvas_height = s.height
        }
        var recal = (config.recalibration ?? RecalibrationConfig()).native()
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
        self.source = source.source
        isReplay = source.isSeekable
    }

    deinit {
        if started { _ = depz_pipeline_stop(raw) }
        depz_pipeline_release(raw)
    }

    /// Opens the source and prepares the stages (the depth stage warms its engine up). Blocks.
    /// Once per pipeline. progress: the step ``ProgressStep/camera`` while a camera opens (none for a recording),
    /// then ``ProgressStep/prepare`` while the model runs once; return false to cancel (`aborted`). nil: the function
    /// of ``setProgress(_:)``, which alone is told of the wait for the first picture, in ``get(timeout:)``.
    public func start(progress: ProgressFunction? = nil) throws(DepzError) {
        try withProgress(progress) { depz_pipeline_start(raw, $0, $1) }
        started = true
    }

    /// The next frame, waiting up to timeout (nil: no limit). nil: nothing in time, not running,
    /// or a finite source at its end with every frame taken (``atEOF``). A live camera that
    /// delivers no frames is reopened once; still none after that (`noFramesAfterS`), a get with
    /// no limit throws `noFrames` instead of waiting for ever.
    public func get(timeout: Duration? = nil) throws(DepzError) -> FramePacket? {
        if !started || stopped { return nil }
        atEOF = false
        var f: OpaquePointer?
        let st = try told { depz_pipeline_get(raw, timeoutMs(timeout), &f) }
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

    /// Closes and reopens a live camera source while the pipeline runs (a wedged camera; Python:
    /// reset_camera_source), waiting up to timeout (nil: no limit; then `timeout`, the reopen
    /// going on). True: the source was opened again; false: nothing to do (before start, after
    /// stop, a replay). A reopen that fails twice: its failure (`camera_not_found`, ...).
    @discardableResult
    public func resetCameraSource(timeout: Duration? = nil) throws(DepzError) -> Bool {
        var reopened: Int32 = 0
        try check(depz_pipeline_reset_camera_source(raw, timeoutMs(timeout), &reopened))
        return reopened != 0
    }

    /// Closes the source and stops the SDK's threads of this pipeline. Frames still held stay
    /// valid. In a stage's or a source's own call it returns at once; a later stop waits for the end.
    public func stop() throws(DepzError) {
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
                            streams: Streams(rawValue: i.streams), monoEyeApplies: i.mono_eye_applies != 0,
                            depthScaleKind: DepthScaleKind(native: i.depth_scale_kind),
                            modelLabel: fixedString(i.model_label),
                            roi: i.has_roi != 0 ? InferenceRoi(unchecked: i.roi_x, i.roi_y, i.roi_w, i.roi_h,
                                                               i.roi_frame_width) : nil,
                            canvasIntrinsics: i.has_canvas_intrinsics == 0 ? nil
                                : Intrinsics(fx: i.canvas_intrinsics_fx, fy: i.canvas_intrinsics_fy,
                                             cx: i.canvas_intrinsics_cx, cy: i.canvas_intrinsics_cy),
                            maxDisparityPx: i.max_disparity_px > 0 ? i.max_disparity_px : nil,
                            disparityOffsetVerified: i.disparity_offset_verified != 0,
                            canvasFitMode: fixedString(i.canvas_fit_mode), filters: try filters(i.filter_count),
                            canvasLayout: i.has_canvas_layout == 0 ? nil : CanvasLayout(
                                scale: i.canvas_layout_scale, validW: i.canvas_layout_valid_w,
                                validH: i.canvas_layout_valid_h, padX: i.canvas_layout_pad_x,
                                padY: i.canvas_layout_pad_y, eyeW: i.canvas_layout_eye_w,
                                eyeH: i.canvas_layout_eye_h, frameX: i.canvas_layout_frame_x,
                                frameY: i.canvas_layout_frame_y, frameW: i.canvas_layout_frame_w,
                                frameH: i.canvas_layout_frame_h, rightShiftPx: i.canvas_layout_right_shift_px,
                                eye: Eye(rawValue: Int32(i.canvas_layout_eye)),
                                canvasWidth: i.canvas_layout_canvas_width, canvasHeight: i.canvas_layout_canvas_height,
                                isView: i.canvas_layout_is_view != 0,
                                isBorderReplicate: i.canvas_layout_is_border_replicate != 0),
                            eyesView: EyesView(native: i.eyes_view),
                            nearestM: i.nearest_m > 0 ? i.nearest_m : nil)
    }

    /// The chain's filters 0..<count (depz_pipeline_filter_at), as of the call.
    private func filters(_ count: Int32) throws(DepzError) -> [FilterInfo] {
        var out: [FilterInfo] = []
        for k in 0..<max(count, 0) {
            var f = depz_pipeline_filter_t()
            f.struct_size = UInt32(MemoryLayout<depz_pipeline_filter_t>.size)
            try check(depz_pipeline_filter_at(raw, k, &f))
            out.append(FilterInfo(slug: fixedString(f.slug), label: fixedString(f.label),
                                  operatesOn: FilterDomain(rawValue: fixedString(f.operates_on))))
        }
        return out
    }

    /// The live performance counters, a snapshot (Python: Pipeline.metrics).
    public func metrics() throws(DepzError) -> PipelineMetrics {
        var m = depz_pipeline_metrics_t()
        m.struct_size = UInt32(MemoryLayout<depz_pipeline_metrics_t>.size)
        try check(depz_pipeline_metrics(raw, &m))
        return PipelineMetrics(cameraFps: m.camera_fps, inferenceFps: m.inference_fps, cameraDrops: m.camera_drops,
                               outputDrops: m.output_drops, cameraDropsPerS: m.camera_drops_per_s,
                               outputDropsPerS: m.output_drops_per_s, decodeP50Us: m.decode_p50_us,
                               rectifyP50Us: m.rectify_p50_us, inferenceP50Us: m.inference_p50_us,
                               inferenceP95Us: m.inference_p95_us, postprocessP50Us: m.postprocess_p50_us,
                               workerLoopP50Us: m.worker_loop_p50_us, workerLoopP95Us: m.worker_loop_p95_us,
                               inferenceInFlight: m.inference_in_flight)
    }

    /// Photo mode (``PipelineConfig/photoMode``, the pipeline control photo_mode): the stages run
    /// on the next frame, the photo (its ``FramePacket/isSnapshot`` set). Requests before the
    /// photo is taken ask for one photo; before start the first frame is the photo; outside photo
    /// mode nothing (Python: Pipeline.request_photo). Returns at once.
    public func requestPhoto() throws(DepzError) { try check(depz_pipeline_request_photo(raw)) }

    /// The photo ``requestPhoto()`` asked for: the next frame with isSnapshot, the frames before it
    /// dropped. nil when timeout passes (nil: no limit), at the end, or when the pipeline does not
    /// run (Python: Pipeline.wait_photo). Outside photo mode no frame is a photo: use ``get(timeout:)``.
    public func waitPhoto(timeout: Duration? = nil) throws(DepzError) -> FramePacket? {
        if !started || stopped { return nil }
        var f: OpaquePointer?
        let st = try told { depz_pipeline_wait_photo(raw, timeoutMs(timeout), &f) }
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

    /// The streams in force from now on, while it runs or before (C: depz_pipeline_set_streams).
    /// Turning a stream off is refused (`invalid_argument`) while a stream on depends on it,
    /// unless cascade (those go off with it).
    public func setStreams(_ streams: Streams, cascade: Bool = false) throws(DepzError) {
        try check(depz_pipeline_set_streams(raw, streams.rawValue, cascade ? 1 : 0))
    }

    /// One stream on or off (Python: Pipeline.set_stream_enabled): on also turns on what it needs
    /// (depth needs disparity); off is refused while a stream that needs it is on, unless cascade.
    /// Returns (true, "") when the change was made, (false, the reason) when it was refused;
    /// ``info()`` has the streams in force. stream not exactly one stream (none, or several):
    /// `invalid_argument` "unknown stream".
    @discardableResult
    public func setStreamEnabled(_ stream: Streams, _ enabled: Bool,
                                 cascade: Bool = false) throws(DepzError) -> (applied: Bool, reason: String) {
        let one: [Streams] = [.raw, .rectified, .disparity, .depth, .cloud]
        guard one.contains(stream) else {
            throw DepzError(.invalidArgument, "unknown stream", details: ["stream": .int(Int64(stream.rawValue))])
        }
        let now = try info().streams
        // what each stream needs (the reference's _STREAM_DEPS)
        let needs: [(stream: Streams, on: Streams)] = [(.depth, [.disparity]), (.cloud, [.disparity, .depth])]
        var want = now.union(stream).union(needs.first { $0.stream == stream }?.on ?? [])
        if !enabled {
            // the streams on that need it, whether or not it is on itself
            let downstream = needs.filter { $0.on.contains(stream) && now.contains($0.stream) }.map(\.stream)
            if !downstream.isEmpty && !cascade {
                return (false, "depended on by: " + downstream.map { $0 == .depth ? "depth" : "cloud" }.joined(separator: ", "))
            }
            want = downstream.reduce(now.subtracting(stream)) { $0.subtracting($1) }
        }
        do throws(DepzError) {
            try setStreams(want, cascade: cascade)
            return (true, "")
        } catch {
            if error.code == .invalidArgument { return (false, error.message) }
            throw error
        }
    }

    /// The depth stage's region from now on (Python: DepthStage.set_region; C:
    /// depz_pipeline_set_roi): a running pipeline applies it between two frames, one not running
    /// keeps it for start. A region that is not one of the frame or whose pixels do not fit the
    /// model input: `invalid_argument`, and the region in force stays.
    public func setRoi(_ roi: InferenceRoi) throws(DepzError) {
        var r = depz_roi_t()
        r.struct_size = UInt32(MemoryLayout<depz_roi_t>.size)
        r.x = roi.x
        r.y = roi.y
        r.w = roi.w
        r.h = roi.h
        r.frame_width = roi.frameWidth
        try check(depz_pipeline_set_roi(raw, &r))
    }

    /// The whole frame again (Python: DepthStage.set_region(None); C: depz_pipeline_clear_roi).
    public func clearRoi() throws(DepzError) { try check(depz_pipeline_clear_roi(raw)) }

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

/// A recording from its start until stop (Python: RecordingStatus); also after its writer failed
/// (``isRecording`` false, ``error`` set).
public struct RecordingStatus: Sendable, Equatable {
    /// True between ``Recording/start(_:options:)`` and ``Recording/stop()`` while the writer runs.
    public let isRecording: Bool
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

/// Options of ``Recording/start(_:options:)`` (Python: RecordingOptions).
public struct RecordingOptions: Sendable, Equatable {
    /// The camera controls the recording starts with (its first camera_controls packet,
    /// {name: value}); nil: the values the camera reports at that moment.
    public var cameraControls: [String: JSONValue]?

    public init(cameraControls: [String: JSONValue]? = nil) {
        self.cameraControls = cameraControls
    }
}

/// Recording the pipeline's source, the camera's own bytes, to an MKV file (Python:
/// pipeline.recording). One recording per pipeline at a time.
public struct Recording {
    let pipeline: Pipeline

    /// Starts recording on the running pipeline (one recording at a time); options nil: the
    /// defaults.
    public func start(_ path: String, options: RecordingOptions? = nil) throws(DepzError) {
        var o = depz_recording_options_t()
        depz_recording_options_init(&o)
        let strings = CStrings()
        if let c = options?.cameraControls { o.camera_controls_json = try strings.add(JSONValue.object(c).description, "camera_controls") }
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
        return RecordingStatus(isRecording: s.is_recording != 0, path: path, framesWritten: s.frames_written, bytesWritten: s.bytes_written,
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
    public func seek(ptsUs: Int64) throws(DepzError) {
        try check(depz_replay_seek_us(pipeline.raw, max(0, ptsUs)))
        pipeline.atEOF = false
    }

    /// To a frame by its index (0-based); outside the recording: `invalid_argument`.
    public func seek(frame: Int64) throws(DepzError) {
        try check(depz_replay_seek_frame(pipeline.raw, frame))
        pipeline.atEOF = false
    }

    /// Exactly one frame forward (+1) or back (-1); pause first.
    public func step(_ direction: Int32) throws(DepzError) {
        guard direction == 1 || direction == -1 else {
            throw DepzError(.invalidArgument, "step takes +1 or -1, got \(direction)")
        }
        try check(depz_replay_step(pipeline.raw, direction))
        pipeline.atEOF = false
    }
}
