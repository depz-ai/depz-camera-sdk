// SPDX-License-Identifier: Apache-2.0
// Models on engines and the depth stage (Python: depz_camera_sdk_inference.build_inference,
// model_support, input_size_support, parse_engine_slug; depz_camera_sdk_depth.DepthStage).

import CDepz

/// A model loaded on an engine (Python: an InferenceBase); give it to a ``DepthStage``. Its
/// functions may be called from any thread (c_api.md section 5).
public final class Inference: @unchecked Sendable {
    let raw: OpaquePointer

    init(owning raw: OpaquePointer?) throws(DepzError) {
        guard let raw else { throw DepzError(.internal, "depz_inference: a NULL handle with DEPZ_OK") }
        self.raw = raw
    }

    deinit { depz_inference_release(raw) }

    /// What it runs.
    public func info() throws(DepzError) -> InferenceInfo {
        var i = depz_inference_info_t()
        i.struct_size = UInt32(MemoryLayout<depz_inference_info_t>.size)
        try check(depz_inference_info(raw, &i))
        return InferenceInfo(model: fixedString(i.model), variant: fixedString(i.variant), engine: fixedString(i.engine),
                             inputWidth: i.input_width, inputHeight: i.input_height, mono: i.mono != 0,
                             outputsDepth: i.outputs_depth != 0, maxDisparityPx: i.max_disparity_px,
                             disparityOffsetVerified: i.disparity_offset_verified != 0)
    }
}

extension Inference {
    /// Sets one of the model's controls (Python: the inference's control_set): a number, or a
    /// text for an enum of words. An unknown control: `not_found`; a value it does not take:
    /// `invalid_argument`.
    public func setControl(_ name: String, _ value: ControlValue) throws(DepzError) {
        try withCString(name, "name") { (n) throws(DepzError) in
            switch value {
            case .number(let d): try check(depz_inference_control_set_number(raw, n, d))
            case .text(let t):
                try withCString(t, "value") { (v) throws(DepzError) in try check(depz_inference_control_set_text(raw, n, v)) }
            }
        }
    }
}

extension Inference {
    /// One of the model's controls with the value in force (Python: the inference's control_get),
    /// also after a pipeline's inference controls or ``DepthStage/fitDepthScale(_:)`` changed it. An
    /// unknown one: `not_found`. The members of an enum are not in it (members empty): the
    /// pipeline's inference controls (``Pipeline/controls(_:)``) give them.
    public func getControl(_ name: String) throws(DepzError) -> Control {
        var c = newControl()
        try withCString(name, "name") { (n) throws(DepzError) in try check(depz_inference_control_get(raw, n, &c)) }
        return Control(c, members: [])
    }
}

/// Fetches the files a model runs into the cache (Python: download_model), so that
/// buildInference needs no network; the files' paths, the entry point first ([] for a classical
/// matcher). A failed download: `download_failed`, nothing cached. progress: the step
/// ``ProgressStep/download``, which of how many files, its bytes, the speed, the time left; nothing when all is
/// there. A cancel keeps what came, and the next call goes on from it. nil: the function of ``setProgress(_:)``.
@discardableResult
public func downloadModel(_ slug: String, _ variant: String, engine: String? = nil,
                          inputSize: (width: Int32, height: Int32)? = nil,
                          progress: ProgressFunction? = nil) throws(DepzError) -> [String] {
    let (w, h) = (inputSize?.width ?? 0, inputSize?.height ?? 0)
    let ctx = try context()
    let t: String = try withCString(slug, "slug") { (s) throws(DepzError) in
        try withCString(variant, "variant") { (v) throws(DepzError) in
            try withOptionalCString(engine, "engine") { (e) throws(DepzError) in
                try withProgress(progress) { depz_model_download(ctx.raw, s, v, e, w, h, $0, $1) }
                return try text { depz_model_files(ctx.raw, s, v, e, w, h, $0, $1, $2) }
            }
        }
    }
    return (try JSONValue.parse(t).arrayValue ?? []).compactMap(\.stringValue)
}

/// What an inference runs (Python: the inference's model, variant, engine, input size).
public struct InferenceInfo: Sendable, Equatable {
    /// The model slug.
    public let model: String
    /// Its variant.
    public let variant: String
    /// "" for an own model that names none.
    public let engine: String
    /// 0, 0: any size (a classical matcher).
    public let inputWidth: Int32
    /// The model input, px.
    public let inputHeight: Int32
    /// A monocular depth model.
    public let mono: Bool
    /// Gives depth itself, not disparity.
    public let outputsDepth: Bool
    /// The largest disparity the model gives, px.
    public let maxDisparityPx: Double
    /// A disparity offset was measured to work with the model (the catalog's; false for an own
    /// model) (Python: DepthInferenceBase.disparity_offset_verified).
    public let disparityOffsetVerified: Bool
}

/// A model of the catalog (contracts/models.json: slug "sgbm", "lightstereo", ...; its variant)
/// on an engine (nil: the SDK's choice) at an input size (nil: the variant's own; a classical
/// matcher takes any). Downloads it on first use (Python: build_inference). progress: the step
/// ``ProgressStep/download`` for the files that are not there, then ``ProgressStep/prepare`` while the engine is made;
/// return false to cancel (`aborted`, nothing created). nil: the function of ``setProgress(_:)``.
public func buildInference(_ slug: String, _ variant: String, engine: String? = nil,
                           inputSize: (width: Int32, height: Int32)? = nil,
                           progress: ProgressFunction? = nil) throws(DepzError) -> Inference {
    let ctx = try context()
    var raw: OpaquePointer?
    try withCString(slug, "slug") { (s) throws(DepzError) in
        try withCString(variant, "variant") { (v) throws(DepzError) in
            try withOptionalCString(engine, "engine") { (e) throws(DepzError) in
                try withProgress(progress) {
                    depz_inference_create(ctx.raw, s, v, e, inputSize?.width ?? 0, inputSize?.height ?? 0, $0, $1, &raw)
                }
            }
        }
    }
    return try Inference(owning: raw)
}

/// An owned reference of a depz_stage.
final class StageRef: @unchecked Sendable {
    let raw: OpaquePointer

    init(owning raw: OpaquePointer?) throws(DepzError) {
        guard let raw else { throw DepzError(.internal, "depz_stage: a NULL handle with DEPZ_OK") }
        self.raw = raw
    }

    deinit { depz_stage_release(raw) }
}

/// A stage of a pipeline (Python: Stage). The SDK's own: ``DepthStage``.
public class Stage: @unchecked Sendable {
    let stage: StageRef

    init(_ stage: StageRef) { self.stage = stage }
}

/// The depth stage: runs a depth model on the rectified eyes (Python: DepthStage).
public final class DepthStage: Stage, @unchecked Sendable {
    /// The stage holds its own reference of the inference.
    public init(_ inference: Inference) throws(DepzError) {
        var raw: OpaquePointer?
        try check(depz_depth_stage_create(inference.raw, &raw))
        super.init(try StageRef(owning: raw))
    }

    /// Makes a monocular model's depth metres from known distances, on the depth map of the
    /// stage's last result (Python: DepthStage.fit_depth_scale): a relative model
    /// (``DepthOutput/relativeInverse``) gets depth_scale and depth_offset by least squares in
    /// inverse depth (2 points or more at different depths), a metric one a trim of depth_scale
    /// (1 point or more; the offset back to 0). They are set as the model's controls between two
    /// of its runs (frames in flight keep the values they were submitted with); not recorded (a
    /// replay starts at the defaults). A pipeline running the stage then reports
    /// ``DepthScaleKind/userScaled``. Returns the values set. Refused, nothing changed: `invalid_argument` with
    /// details["reason"] "stereo_model", "too_few_points", "invalid_point", "point_outside",
    /// "no_depth_at_point" or "fit_out_of_range"; `invalid_state` before the stage's first
    /// result; `unavailable` for a model without the two controls (an own model that lists none); `internal`
    /// when the model refuses a value (both put back).
    @discardableResult
    public func fitDepthScale(_ points: [ScalePoint]) throws(DepzError) -> DepthScale {
        var out = depz_depth_scale_t()
        out.struct_size = UInt32(MemoryLayout<depz_depth_scale_t>.size)
        let pts = points.map { p in
            var c = depz_scale_point_t()
            c.struct_size = UInt32(MemoryLayout<depz_scale_point_t>.stride)
            c.x = p.x
            c.y = p.y
            c.distance_m = p.distanceM
            return c
        }
        let st = pts.withUnsafeBufferPointer { b in depz_depth_stage_fit_scale(stage.raw, b.baseAddress, b.count, &out) }
        try check(st)
        return DepthScale(depthScale: out.depth_scale, depthOffset: out.depth_offset)
    }

    /// The model's depth_scale and depth_offset back to their defaults (the pipeline's
    /// ``DepthScaleKind`` back to metric / relative) (Python: DepthStage.reset_depth_scale).
    /// Returns the values set. A stereo model: `invalid_argument` (details["reason"]
    /// "stereo_model").
    @discardableResult
    public func resetDepthScale() throws(DepzError) -> DepthScale {
        var out = depz_depth_scale_t()
        out.struct_size = UInt32(MemoryLayout<depz_depth_scale_t>.size)
        try check(depz_depth_stage_reset_scale(stage.raw, &out))
        return DepthScale(depthScale: out.depth_scale, depthOffset: out.depth_offset)
    }
}

/// A point of known distance for ``DepthStage/fitDepthScale(_:)``: pixel coordinates in the
/// depth map of the last result (``FramePacket/depth()``: the canvas's valid region; a point is
/// in the pixel floor(x + 0.5), floor(y + 0.5)) and the true distance there, metres (> 0).
public struct ScalePoint: Sendable, Equatable {
    /// Column, depth-map pixels.
    public var x: Double
    /// Row, depth-map pixels.
    public var y: Double
    /// The true distance, metres.
    public var distanceM: Double

    /// A point of known distance.
    public init(x: Double, y: Double, distanceM: Double) {
        self.x = x
        self.y = y
        self.distanceM = distanceM
    }
}

/// A monocular model's depth scale: its controls depth_scale and depth_offset (Python: the
/// controls dict fit_depth_scale / reset_depth_scale return).
public struct DepthScale: Sendable, Equatable {
    /// The control depth_scale.
    public let depthScale: Double
    /// The control depth_offset.
    public let depthOffset: Double
}

/// What a model's depth is (contracts/models.json depth_output; Python: ModelInfo.depth_output).
public enum DepthOutput: Sendable, Equatable, Hashable {
    /// Metres (a stereo model; Metric3D).
    case metric
    /// An affine function of the inverse depth (Depth Anything): metres only after a scale fit.
    case relativeInverse

    init(native v: depz_depth_output) {
        self = Int(v) == Int(DEPZ_DEPTH_OUTPUT_RELATIVE_INVERSE) ? .relativeInverse : .metric
    }
}

/// The kind of source a model is the catalog's recommendation for (Python: ModelInfo.default_for,
/// "stereo" / "mono").
public enum DefaultFor: Sendable, Equatable, Hashable {
    /// A source with two eyes.
    case stereo
    /// A source with one eye.
    case mono
}

/// One variant of a model (Python: ModelVariantInfo).
public struct ModelVariantInfo: Sendable, Equatable {
    /// The variant slug, "v2-s-640x384"; never changes.
    public let slug: String
    /// A short display name (data, English).
    public let label: String
    /// The variant's own model input (buildInference's default); nil when it pins none (a
    /// classical matcher).
    public let inputSize: ModelSize?
    /// A stereo model's typical disparity error at this size, input pixels; nil: not measured.
    public let disparityErrorPx: Double?
}

/// One model of the catalog (Python: ModelInfo; contracts/models.json).
public struct ModelInfo: Sendable, Equatable {
    /// The model slug, "lite-any-stereo" (buildInference's first argument).
    public let slug: String
    /// A short display name (data, English).
    public let label: String
    /// A network on an inference engine (false: a classical matcher: no engine, no download).
    public let neural: Bool
    /// A monocular depth model: it sees one eye (the only kind a source with one eye runs).
    public let mono: Bool
    /// It gives depth itself (monocular models), not disparity.
    public let outputsDepth: Bool
    /// What its depth is: metres, or relative until a scale fit.
    public let depthOutput: DepthOutput
    /// The licence of the weights, "MIT", "non-commercial"; nil: none named.
    public let licence: String?
    /// Where the licence is written; nil: nowhere.
    public let licenceUrl: String?
    /// The catalog's recommended model for a source with two eyes / one eye; nil: neither.
    public let defaultFor: DefaultFor?
    /// With defaultFor: the recommended variant.
    public let defaultVariant: String?
    /// The variants, in the catalog's order.
    public let variants: [ModelVariantInfo]
    /// The largest disparity a stereo model outputs, input pixels; nil: no fixed ceiling or not
    /// known.
    public let maxDisparityPx: Double?
    /// A disparity offset was measured to work with this model.
    public let disparityOffsetVerified: Bool
    /// The model has the left-right consistency check (its control consistency_check).
    public let consistencyCheck: Bool
}

/// Every model of the catalog (contracts/models.json), sorted by slug (Python: list_models).
/// Pure: nothing is downloaded.
public func listModels() throws(DepzError) -> [ModelInfo] {
    let ctx = try context()
    var n = 0
    try check(depz_model_count(ctx.raw, &n))
    var out: [ModelInfo] = []
    for i in 0..<n {
        var m = depz_model_info_t()
        m.struct_size = UInt32(MemoryLayout<depz_model_info_t>.size)
        try check(depz_model_at(ctx.raw, i, &m))
        let slug = fixedString(m.slug)
        var variants: [ModelVariantInfo] = []
        for v in 0..<max(0, Int(m.variant_count)) {
            var mv = depz_model_variant_t()
            mv.struct_size = UInt32(MemoryLayout<depz_model_variant_t>.size)
            try withCString(slug, "slug") { (s) throws(DepzError) in try check(depz_model_variant_at(ctx.raw, s, v, &mv)) }
            variants.append(ModelVariantInfo(
                slug: fixedString(mv.slug), label: fixedString(mv.label),
                inputSize: mv.input_width > 0 && mv.input_height > 0 ? ModelSize(height: mv.input_height, width: mv.input_width) : nil,
                disparityErrorPx: mv.disparity_error_px > 0 ? mv.disparity_error_px : nil))
        }
        let defaultFor: DefaultFor?
        switch Int(m.default_for) {
        case Int(DEPZ_DEFAULT_FOR_STEREO): defaultFor = .stereo
        case Int(DEPZ_DEFAULT_FOR_MONO): defaultFor = .mono
        default: defaultFor = nil
        }
        out.append(ModelInfo(slug: slug, label: fixedString(m.label), neural: m.neural != 0, mono: m.mono != 0,
                             outputsDepth: m.outputs_depth != 0, depthOutput: DepthOutput(native: m.depth_output),
                             licence: nonEmpty(fixedString(m.licence)), licenceUrl: nonEmpty(fixedString(m.licence_url)),
                             defaultFor: defaultFor, defaultVariant: nonEmpty(fixedString(m.default_variant)),
                             variants: variants, maxDisparityPx: m.max_disparity_px > 0 ? m.max_disparity_px : nil,
                             disparityOffsetVerified: m.disparity_offset_verified != 0,
                             consistencyCheck: m.consistency_check != 0))
    }
    return out.sorted { $0.slug < $1.slug }
}

/// Which input sizes a model or a region may use (Python: "any" / "listed").
public enum InputSizeKind: Sendable, Equatable, Hashable {
    /// Only the sizes given.
    case listed
    /// Any size whose sides are multiples of the engine's input multiple.
    case any

    init(native k: depz_input_size_kind) {
        self = Int(k) == Int(DEPZ_INPUT_SIZE_ANY) ? .any : .listed
    }
}

/// A size of a model input or a region: (height, width), height first as Python's (H, W).
public struct ModelSize: Sendable, Equatable, Hashable {
    /// Pixels.
    public let height: Int32
    /// Pixels.
    public let width: Int32

    /// A size, height first.
    public init(height: Int32, width: Int32) {
        self.height = height
        self.width = width
    }
}

/// The limits of a region and of a model input, px at the model's density (Python:
/// RegionLimits; contracts/models/engines.json region_limits).
public struct RegionLimits: Sendable, Equatable {
    /// The narrowest region the helpers produce.
    public let minWidth: Int32
    /// The lowest region the helpers produce.
    public let minHeight: Int32
    /// Below this width the networks measurably lose accuracy.
    public let goodWidth: Int32
    /// Below this height the networks measurably lose accuracy.
    public let goodHeight: Int32
    /// A network's input sides are multiples of it.
    public let inputMultiple: Int32
    /// Columns of real scene left of a region in the input, at most.
    public let leftMarginMaxPx: Int32
    /// The left margin is at most the region's width divided by this.
    public let leftMarginShare: Int32
}

/// Whether an engine may run a model at a size (Python: ModelSupport;
/// contracts/models/engines.json model_support). Pure: no download, says nothing about the host.
public struct ModelSupport: Sendable, Equatable {
    /// The engine may run the model at this size.
    public let ok: Bool
    /// nil when ok, else an engines.json model_support code: "not_offered",
    /// "precision_not_verified", ...
    public let code: String?
    /// nil when ok, else the sentence for people.
    public let reason: String?
    /// The precision the engine computes the model in ("fp32", "fp16", "tf32"); nil: the
    /// engine's own default.
    public let precision: String?
    /// DEPZ measured it on this engine.
    public let verified: Bool
    /// The inputs a region of the variant's whole frame may use.
    public let regionKind: InputSizeKind
    /// listed: the sizes, smallest first; empty with any.
    public let regionSizes: [ModelSize]
    /// The limits of a region and of a model input.
    public let regionLimits: RegionLimits
    /// The smallest model input the engine takes for this model (compat.json min_input); nil: no
    /// such floor. An input with a side below it is refused: below_min_input.
    public let minInput: ModelSize?
}

/// The first n (h, w) pairs of a C array int32_t [N][2] (imported as a tuple of tuples).
private func int32Pairs<T>(_ tuple: T, _ n: Int) -> [ModelSize] {
    withUnsafeBytes(of: tuple) { raw in
        (0..<n).map {
            ModelSize(height: raw.load(fromByteOffset: 8 * $0, as: Int32.self),
                      width: raw.load(fromByteOffset: 8 * $0 + 4, as: Int32.self))
        }
    }
}

func nonEmpty(_ s: String) -> String? { s.isEmpty ? nil : s }

/// Whether engine may run the model family's variant (nil: none, the family's rules) at inputSize
/// (nil: the variant's own size) (Python: model_support).
public func modelSupport(_ family: String, variant: String?, engine: String,
                         inputSize: (width: Int32, height: Int32)? = nil) throws(DepzError) -> ModelSupport {
    let ctx = try context()
    var s = depz_model_support_t()
    s.struct_size = UInt32(MemoryLayout<depz_model_support_t>.size)
    try withCString(family, "family") { (f) throws(DepzError) in
        try withOptionalCString(variant, "variant") { (v) throws(DepzError) in
            try withCString(engine, "engine") { (e) throws(DepzError) in
                try check(depz_model_support(ctx.raw, f, v, e, inputSize?.width ?? 0, inputSize?.height ?? 0, &s))
            }
        }
    }
    let n = Int(s.region_size_count)
    guard n >= 0 && n <= Int(DEPZ_MAX_REGION_SIZES) else {
        throw DepzError(.internal, "depz_model_support: region_size_count \(n)")
    }
    let sizes = int32Pairs(s.region_sizes, n)
    return ModelSupport(ok: s.ok != 0, code: nonEmpty(fixedString(s.code)), reason: nonEmpty(fixedString(s.reason)),
                        precision: nonEmpty(fixedString(s.precision)), verified: s.verified != 0,
                        regionKind: InputSizeKind(native: s.region_kind), regionSizes: sizes,
                        regionLimits: RegionLimits(minWidth: s.region_limits_min_width,
                                                   minHeight: s.region_limits_min_height,
                                                   goodWidth: s.region_limits_good_width,
                                                   goodHeight: s.region_limits_good_height,
                                                   inputMultiple: s.region_limits_input_multiple,
                                                   leftMarginMaxPx: s.region_limits_left_margin_max_px,
                                                   leftMarginShare: s.region_limits_left_margin_share),
                        minInput: s.min_input_height > 0 || s.min_input_width > 0
                            ? ModelSize(height: s.min_input_height, width: s.min_input_width) : nil)
}

/// Which model input sizes buildInference accepts for a model on engine (nil: the engine the
/// default rule takes on this host) (Python: input_size_support). An unknown model: `not_found`.
public func inputSizeSupport(_ model: String, engine: String? = nil) throws(DepzError) -> (kind: InputSizeKind, sizes: [ModelSize]) {
    let ctx = try context()
    var s = depz_input_sizes_t()
    s.struct_size = UInt32(MemoryLayout<depz_input_sizes_t>.size)
    try withCString(model, "slug") { (m) throws(DepzError) in
        try withOptionalCString(engine, "engine") { (e) throws(DepzError) in
            try check(depz_model_input_sizes(ctx.raw, m, e, &s))
        }
    }
    let n = Int(s.count)
    guard n >= 0 && n <= Int(DEPZ_MAX_INPUT_SIZES) else { throw DepzError(.internal, "depz_model_input_sizes: count \(n)") }
    let sizes = int32Pairs(s.sizes, n)
    return (InputSizeKind(native: s.kind), sizes)
}

/// An engine slug's two parts, split at the first "-": the kind lowercased, the tail as it is
/// ("openvino-GPU.0": ("openvino", "GPU.0")). Whether the engine exists is not asked (Python:
/// parse_engine_slug). No "-", or not ASCII: `invalid_argument`.
public func parseEngineSlug(_ slug: String) throws(DepzError) -> (kind: String, deviceOrEp: String) {
    let t = try withCString(slug, "slug") { (s) throws(DepzError) in
        try text { depz_engine_parse_slug(s, $0, $1, $2) }
    }
    let v = try JSONValue.parse(t)
    guard let kind = v["kind"]?.stringValue, let tail = v["device_or_ep"]?.stringValue else {
        throw DepzError(.internal, "depz_engine_parse_slug: \(t)")
    }
    return (kind, tail)
}

/// The files downloadModel fetches and buildInference runs for a model (absolute paths under the
/// settings' cache folder, the entry point first; [] for a classical matcher). Downloads nothing;
/// the request is checked as downloadModel checks it (`model_not_offered`, `not_found`, ...).
public func modelFiles(_ slug: String, _ variant: String, engine: String? = nil,
                       inputSize: (width: Int32, height: Int32)? = nil) throws(DepzError) -> [String] {
    let ctx = try context()
    let t: String = try withCString(slug, "slug") { (s) throws(DepzError) in
        try withCString(variant, "variant") { (v) throws(DepzError) in
            try withOptionalCString(engine, "engine") { (e) throws(DepzError) in
                try text { depz_model_files(ctx.raw, s, v, e, inputSize?.width ?? 0, inputSize?.height ?? 0, $0, $1, $2) }
            }
        }
    }
    return (try JSONValue.parse(t).arrayValue ?? []).compactMap(\.stringValue)
}

/// The model to run on engine when nobody chooses one, on this host: (family, variant), or nil
/// when the engine has no default of its own here (engine nil: nil) (Python: default_model).
/// mono: the model for a depth source of one eye (a mono camera, or a monocular model on one eye
/// of a stereo camera), the catalog's whatever the engine. A recommendation only.
public func defaultModel(engine: String? = nil, mono: Bool = false) throws(DepzError) -> (family: String, variant: String)? {
    let ctx = try context()
    var d = depz_model_default_t()
    d.struct_size = UInt32(MemoryLayout<depz_model_default_t>.size)
    if mono {
        try check(depz_model_default_mono(ctx.raw, &d))
    } else {
        try withOptionalCString(engine, "engine") { (e) throws(DepzError) in try check(depz_model_default(ctx.raw, e, &d)) }
    }
    return d.has_default != 0 ? (fixedString(d.family), fixedString(d.variant)) : nil
}
