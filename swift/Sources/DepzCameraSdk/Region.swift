// SPDX-License-Identifier: Apache-2.0
// The model input and region that run a model on a rectangle of the frame (Python:
// depz_camera_sdk_depth.plan_region, RegionPlan, RegionStatus; C: depz_plan_region).

import CDepz

/// What a region plan made of the rectangle (Python: RegionStatus; contracts/region/
/// region_status.json). Every status but supported means the whole frame. Every calibration
/// shows a region (a wide-angle one: a part of its view window); the retired id 1
/// (refused_wide_angle, last produced by 0.3.4) is never given.
public enum RegionStatus: Sendable, Equatable, Hashable {
    /// The region runs (or the whole frame was asked for).
    case supported
    /// The model runs only at listed sizes, none smaller than the whole frame's.
    case noSmallerSize
    /// The model declares no input size.
    case noInputSize

    init(native s: depz_region_status) throws(DepzError) {
        switch Int(s) {
        case Int(DEPZ_REGION_SUPPORTED.rawValue): self = .supported
        case Int(DEPZ_REGION_NO_SMALLER_SIZE.rawValue): self = .noSmallerSize
        case Int(DEPZ_REGION_NO_INPUT_SIZE.rawValue): self = .noInputSize
        default: throw DepzError(.internal, "depz_plan_region: status \(s)")
        }
    }

    /// The reference's name: "supported", "no_smaller_size", "no_input_size".
    public var name: String {
        switch self {
        case .supported: return "supported"
        case .noSmallerSize: return "no_smaller_size"
        case .noInputSize: return "no_input_size"
        }
    }
}

/// What a pipeline is built with to run a model on a region (Python: RegionPlan): build the model
/// at modelInput (nil: the variant's own size) and give region to the pipeline
/// (``PipelineConfig/roi``; nil: the whole frame).
public struct RegionPlan: Sendable, Equatable {
    /// What the plan made of the rectangle.
    public let status: RegionStatus
    /// The region; nil: the whole frame.
    public let region: InferenceRoi?
    /// The model input that holds it; nil: the variant's own size.
    public let modelInput: ModelSize?
}

/// A rectangle of the rectified frame, fractions of it (origin top left).
public struct FrameRect: Sendable, Equatable {
    /// Left.
    public var x: Double
    /// Top.
    public var y: Double
    /// Width.
    public var w: Double
    /// Height.
    public var h: Double

    /// A rectangle.
    public init(x: Double, y: Double, w: Double, h: Double) {
        self.x = x
        self.y = y
        self.w = w
        self.h = h
    }
}

/// The model input and the region that run model / variant on rect of the frame, or on the whole
/// frame (rect nil: a portrait eye gets the portrait input) (Python: plan_region). Pure: no
/// download, no pipeline. eyeSize: one eye (width, height; only its aspect ratio matters);
/// engine nil: the one an inference would take; fullSize: the whole frame's model input (the
/// region's density; nil: the whole frame's own). A refusal is a status, never an error; an
/// unknown model or variant: `not_found`; a bad eye size, rectangle or full size:
/// `invalid_argument`.
public func planRegion(_ rect: FrameRect?, model: String, variant: String, eyeSize: (width: Int32, height: Int32),
                       engine: String? = nil, fullSize: ModelSize? = nil) throws(DepzError) -> RegionPlan {
    let ctx = try context()
    let strings = CStrings()
    var q = depz_region_query_t()
    depz_region_query_init(&q)
    q.model = try strings.add(model, "model")
    q.variant = try strings.add(variant, "variant")
    if let engine { q.engine = try strings.add(engine, "engine") }
    q.eye_width = eyeSize.width
    q.eye_height = eyeSize.height
    if let rect {
        q.has_rect = 1
        q.x = rect.x
        q.y = rect.y
        q.w = rect.w
        q.h = rect.h
    }
    if let fullSize {
        q.full_width = fullSize.width
        q.full_height = fullSize.height
    }
    var p = depz_region_plan_t()
    p.struct_size = UInt32(MemoryLayout<depz_region_plan_t>.size)
    let st = depz_plan_region(ctx.raw, &q, &p)
    withExtendedLifetime(strings) {}
    try check(st)
    return RegionPlan(
        status: try RegionStatus(native: p.status),
        region: p.has_region != 0 ? InferenceRoi(x: p.region_x, y: p.region_y, w: p.region_w, h: p.region_h,
                                                 frameWidth: p.region_frame_width) : nil,
        modelInput: p.has_input != 0 ? ModelSize(height: p.input_height, width: p.input_width) : nil)
}
