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
                             outputsDepth: i.outputs_depth != 0, maxDisparityPx: i.max_disparity_px)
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

/// Fetches the files a model runs into the cache (Python: download_model), so that
/// buildInference needs no network; the files' paths, the entry point first ([] for a classical
/// matcher). A failed download: `download_failed`, nothing cached.
@discardableResult
public func downloadModel(_ slug: String, _ variant: String, engine: String? = nil) throws(DepzError) -> [String] {
    let ctx = try context()
    let t: String = try withCString(slug, "slug") { (s) throws(DepzError) in
        try withCString(variant, "variant") { (v) throws(DepzError) in
            try withOptionalCString(engine, "engine") { (e) throws(DepzError) in
                try check(depz_model_download(ctx.raw, s, v, e, 0, 0, nil, nil))
                return try text { depz_model_files(ctx.raw, s, v, e, 0, 0, $0, $1, $2) }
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
}

/// A model of the catalog (contracts/models.json: slug "sgbm", "lightstereo", ...; its variant)
/// on an engine (nil: the SDK's choice) at an input size (nil: the variant's own; a classical
/// matcher takes any). Downloads it on first use (Python: build_inference).
public func buildInference(_ slug: String, _ variant: String, engine: String? = nil,
                           inputSize: (width: Int32, height: Int32)? = nil) throws(DepzError) -> Inference {
    let ctx = try context()
    var raw: OpaquePointer?
    try withCString(slug, "slug") { (s) throws(DepzError) in
        try withCString(variant, "variant") { (v) throws(DepzError) in
            try withOptionalCString(engine, "engine") { (e) throws(DepzError) in
                try check(depz_inference_create(ctx.raw, s, v, e, inputSize?.width ?? 0, inputSize?.height ?? 0, nil, nil, &raw))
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

private func nonEmpty(_ s: String) -> String? { s.isEmpty ? nil : s }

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
/// when there is no default for it here (Python: default_model). A recommendation only.
public func defaultModel(engine: String?) throws(DepzError) -> (family: String, variant: String)? {
    let ctx = try context()
    var d = depz_model_default_t()
    d.struct_size = UInt32(MemoryLayout<depz_model_default_t>.size)
    try withOptionalCString(engine, "engine") { (e) throws(DepzError) in try check(depz_model_default(ctx.raw, e, &d)) }
    return d.has_default != 0 ? (fixedString(d.family), fixedString(d.variant)) : nil
}
