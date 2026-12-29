// SPDX-License-Identifier: Apache-2.0
// The standard depth filters as standalone objects (depz_filter_*; C++: depz::Filter): one by its
// slug, its own controls, run on a program's own maps.

import CDepz

/// The slugs of the standard filter chain in its order (Python: FILTER_SLUGS; depz_filter_slugs).
public func filterSlugs() throws(DepzError) -> [String] {
    let v = try JSONValue.parse(try text { depz_filter_slugs($0, $1, $2) })
    guard let a = v.arrayValue else { throw DepzError(.internal, "depz_filter_slugs: not a JSON array") }
    return a.compactMap(\.stringValue)
}

/// What the maps a filter is given are (Python: FilterContext): the columns of scene the model
/// saw left of the map's first column, and the range of disparities it can give (ceiling nil:
/// none).
public struct FilterContext: Sendable, Equatable {
    /// Columns of real scene left of the map's first column.
    public var leftRoomPx: Int32
    /// The smallest disparity the model gives (the pipeline's disparity offset), px.
    public var disparityFloorPx: Double
    /// The largest; nil: the model declares none.
    public var disparityCeilingPx: Double?

    public init(leftRoomPx: Int32 = 0, disparityFloorPx: Double = 0, disparityCeilingPx: Double? = nil) {
        self.leftRoomPx = leftRoomPx
        self.disparityFloorPx = disparityFloorPx
        self.disparityCeilingPx = disparityCeilingPx
    }
}

/// A standard depth filter on its own (depz_filter_create; C++: depz::Filter; Python: the filter
/// classes of depz_camera_sdk_depth.filters), its controls at their defaults (enabled false). An
/// unknown slug: `not_found`. The filters of a pipeline's depth stage are other objects: their
/// controls are the pipeline's ``ControlScope/filter(_:)``. Not thread-safe: one thread at a time.
public final class Filter {
    let raw: OpaquePointer
    /// Its id: "reliability", "speckle", ... (Python: Filter.SLUG).
    public let slug: String
    /// A short English name (Python: Filter.LABEL).
    public let label: String
    /// What its maps hold (Python: Filter.OPERATES_ON).
    public let operatesOn: FilterDomain

    /// The filter of this slug (``filterSlugs()``).
    public init(_ slug: String) throws(DepzError) {
        let ctx = try context()
        var out: OpaquePointer?
        try withCString(slug, "slug") { (s) throws(DepzError) in try check(depz_filter_create(ctx.raw, s, &out)) }
        guard let out else { throw DepzError(.internal, "depz_filter_create: NULL with DEPZ_OK") }
        raw = out
        self.slug = slug
        var d = depz_filter_domain(0)
        let info: JSONValue
        do throws(DepzError) {
            try check(depz_filter_domain_of(out, &d))
            info = try JSONValue.parse(try text { depz_filter_info(out, $0, $1, $2) })
        } catch {
            depz_filter_release(out)
            throw error
        }
        operatesOn = d == depz_filter_domain(DEPZ_FILTER_POINT_CLOUD) ? .pointCloud
            : d == depz_filter_domain(DEPZ_FILTER_DEPTH) ? .depth : .disparity
        label = info["label"]?.stringValue ?? slug
    }

    deinit { depz_filter_release(raw) }

    /// {"slug", "label", "operates_on", "controls": [{"name", "type", "label", "unit", "min",
    /// "max", "step", "default", "value"}]} (depz_filter_info).
    public func info() throws(DepzError) -> JSONValue {
        try JSONValue.parse(try text { depz_filter_info(raw, $0, $1, $2) })
    }

    /// What the maps it runs on are (Python: Filter.set_context).
    public func setContext(_ context: FilterContext) throws(DepzError) {
        var c = depz_filter_context_t()
        c.struct_size = UInt32(MemoryLayout<depz_filter_context_t>.size)
        c.left_room_px = context.leftRoomPx
        c.disparity_floor_px = context.disparityFloorPx
        c.disparity_ceiling_px = context.disparityCeilingPx ?? .nan
        try check(depz_filter_set_context(raw, &c))
    }

    /// The values a map's pixel has: 3 for the point cloud (x, y, z), else 1.
    public var channels: Int { operatesOn == .pointCloud ? 3 : 1 }

    /// Runs the filter on data in place (Python: Filter.apply): height rows of width values (the
    /// point cloud: width points of 3 floats), strideValues floats apart (nil: packed rows); what
    /// lies between the rows stays. A dropped value becomes 0. A disabled filter leaves the map as
    /// it is. data too short for the rows: `invalid_argument`.
    public func apply(_ data: inout [Float], width: Int32, height: Int32, strideValues: Int? = nil) throws(DepzError) {
        let row = Int(width) * channels
        let stride = strideValues ?? row
        guard width >= 0, height >= 0, stride >= row else {
            throw DepzError(.invalidArgument, "a row of \(width) x \(channels) values in a stride of \(stride)",
                            details: ["width": .int(Int64(width)), "height": .int(Int64(height)),
                                      "stride": .int(Int64(stride))])
        }
        // height - 1 whole strides and a row, without a product that may not fit an Int
        guard height == 0 || (data.count >= row && (height == 1 || (data.count - row) / (Int(height) - 1) >= stride)) else {
            throw DepzError(.invalidArgument, "\(data.count) values for \(height) rows of \(row) in a stride of \(stride)",
                            details: ["values": .int(Int64(data.count)), "height": .int(Int64(height)),
                                      "stride": .int(Int64(stride))])
        }
        let strideBytes = Int64((height > 1 ? stride : row) * MemoryLayout<Float>.size)
        let st = data.withUnsafeMutableBufferPointer { b in
            depz_filter_apply(raw, b.baseAddress, width, height, strideBytes)
        }
        try check(st)
    }

    /// Forgets what it keeps between frames: a new scene, a new size (Python: Filter.reset).
    public func reset() throws(DepzError) { try check(depz_filter_reset(raw)) }

    /// Its controls, each with the value in force (Python: Filter.controls).
    public func controls() throws(DepzError) -> [Control] {
        var n: Int32 = 0
        try check(depz_filter_controls_count(raw, &n))
        var out: [Control] = []
        for i in 0..<n {
            var c = newControl()
            try check(depz_filter_controls_at(raw, i, &c))
            out.append(Control(c, members: []))
        }
        return out
    }

    /// The control of name, its value the one in force; none of that name: `not_found`.
    public func control(_ name: String) throws(DepzError) -> Control {
        var c = newControl()
        try withCString(name, "name") { (n) throws(DepzError) in try check(depz_filter_control_get(raw, n, &c)) }
        return Control(c, members: [])
    }

    /// The value of the control of name (Python: Filter.control_get); a bool: 0 / 1.
    public func controlGet(_ name: String) throws(DepzError) -> ControlValue? { try control(name).value }

    /// Sets a control, coerced as the reference coerces it (clamped, snapped, an int rounded; a
    /// bool: nonzero true) (Python: Filter.control_set); the value stored. A value the coercion
    /// refuses (NaN to an int): `invalid_argument`, the value in force kept.
    @discardableResult
    public func controlSet(_ name: String, _ value: Double) throws(DepzError) -> ControlValue? {
        try withCString(name, "name") { (n) throws(DepzError) in try check(depz_filter_control_set_number(raw, n, value)) }
        return try controlGet(name)
    }

    /// Every control's value, {name: value} (Python: Filter.controls_to_dict).
    public func controlsToDict() throws(DepzError) -> [String: ControlValue] {
        var out: [String: ControlValue] = [:]
        for c in try controls() { if let v = c.value { out[c.name] = v } }
        return out
    }
}
