// SPDX-License-Identifier: Apache-2.0
// What a source's capture thread counts and hands on, its decode of its own bytes and its
// camera controls (Python: FrameSource.stats, get_pump_stats, t0_monotonic_ns / t0_utc_ns,
// add_fanout / remove_fanout, decode_to_bgr / decode_to_gray, active_calibration,
// camera_controls; C: depz_source_stats, _pump_stats, _anchors, _add_fanout, _decode_bgr,
// _decode_gray, _control_get / _set_number).

import CDepz

/// A source's counters (Python: SourceStats). All zero for a recording and a program's own
/// source, and for a camera never opened.
public struct SourceStats: Sendable, Equatable {
    /// A camera: frames read from the device since the source was made (across a reopen).
    public let framesCaptured: Int64
    /// A camera: frames lost in the current stream (gaps in the driver's sequence; Linux only).
    public let framesLost: Int64
    /// A camera: packets without a timestamp (skipped).
    public let packetsWithoutTime: Int64
    /// A camera: pictures of the current stream that carried the camera's calibration as a strip
    /// over the first lines (a Varius from firmware 8 on, a Varius V from 7 on, a Clarity from 2 on, a Minima from 5 on; else 0). Nobody gets them; they
    /// count in `framesCaptured`, not in `framesLost`.
    public let framesSkippedAtStart: Int64
}

/// A grayscale picture, rows packed (Python: decode_to_gray's array).
public struct GrayImage: Sendable, Equatable {
    /// Pixels.
    public let width: Int32
    /// Rows.
    public let height: Int32
    /// width x height bytes, row after row.
    public let pixels: [UInt8]
}

/// A function a source calls for every frame its capture thread reads (``FrameSource/addFanout(_:)``);
/// give it to ``FrameSource/removeFanout(_:)`` to take it off.
public final class Fanout: @unchecked Sendable {
    let fn: @Sendable (RawFrame) -> Void
    /// The source really calls it: it has a capture thread of its own (a camera, a realtime
    /// recording). False: registered, never called (an every-frame recording, a program's own
    /// source).
    public let fansOut: Bool

    init(_ fn: @escaping @Sendable (RawFrame) -> Void, fansOut: Bool) {
        self.fn = fn
        self.fansOut = fansOut
    }
}

/// The one C function every fan-out goes through (its user: the Fanout), so that a removal
/// names the same function.
nonisolated(unsafe) let fanoutCall: depz_source_fanout_fn = { user, frame in
    guard let user, let frame else { return depzOK }
    let fanout = Unmanaged<Fanout>.fromOpaque(user).takeUnretainedValue()
    guard let f = try? RawFrame(owning: depz_frame_retain(frame)) else { return depzOK }
    fanout.fn(f)
    return depzOK
}

extension FrameSource {
    /// The source's counters now (Python: FrameSource.stats()).
    public func stats() throws(DepzError) -> SourceStats {
        var s = depz_source_stats_t()
        s.struct_size = UInt32(MemoryLayout<depz_source_stats_t>.size)
        try check(depz_source_stats(source.raw, &s))
        return SourceStats(framesCaptured: s.frames_captured, framesLost: s.frames_lost,
                           packetsWithoutTime: s.packets_without_time,
                           framesSkippedAtStart: s.frames_skipped_at_start)
    }

    /// The frames its capture thread read and dropped (drop-to-latest) since the last call; both
    /// reset on read (Python: get_pump_stats). A source without a capture thread of its own (an
    /// every-frame recording, a program's own source) gives (1, 0) per call.
    public func pumpStats() throws(DepzError) -> (grabbed: Int64, dropped: Int64) {
        var grabbed: Int64 = 0
        var dropped: Int64 = 0
        try check(depz_source_pump_stats(source.raw, &grabbed, &dropped))
        return (grabbed, dropped)
    }

    private func anchors() throws(DepzError) -> depz_source_anchors_t {
        var a = depz_source_anchors_t()
        a.struct_size = UInt32(MemoryLayout<depz_source_anchors_t>.size)
        try check(depz_source_anchors(source.raw, &a))
        return a
    }

    /// The host clock's time of pts_us = 0, ns, on ``SourceInfo/clockDomain``'s clock (Python:
    /// t0_monotonic_ns); nil: not known yet (a camera before its first frame).
    public func t0MonotonicNs() throws(DepzError) -> Int64? {
        let a = try anchors()
        return a.has_t0_monotonic != 0 ? a.t0_monotonic_ns : nil
    }

    /// The UTC time (Unix epoch, ns) of pts_us = 0 (Python: t0_utc_ns); nil: not known yet.
    public func t0UtcNs() throws(DepzError) -> Int64? {
        let a = try anchors()
        return a.has_t0_utc != 0 ? a.t0_utc_ns : nil
    }

    /// Calls fn for every frame the source's capture thread reads, at the full rate, before
    /// drop-to-latest (Python: add_fanout: the recorder's feed): on that thread, so it must be
    /// cheap (hand the frame on). The frames have their payload and timing, no pictures (decode
    /// them with ``decodeToBgr(_:)``). Kept across a reopen; ``Fanout/fansOut`` false: the source
    /// has no capture thread of its own and never calls it.
    @discardableResult
    public func addFanout(_ fn: @escaping @Sendable (RawFrame) -> Void) throws(DepzError) -> Fanout {
        let probe = Fanout(fn, fansOut: false)
        let user = Unmanaged.passUnretained(probe).toOpaque()
        var fans: Int32 = 0
        // registered under the probe's address; the Fanout given back also knows fansOut
        try check(depz_source_add_fanout(source.raw, fanoutCall, user, &fans))
        let fanout = Fanout(fn, fansOut: fans != 0)
        source.fanouts.withLock { $0[ObjectIdentifier(fanout)] = (fanout, probe) }
        return fanout
    }

    /// Takes a fan-out off: when this returns, its function is not running and is not called
    /// again. One already taken off: nothing.
    public func removeFanout(_ fanout: Fanout) throws(DepzError) {
        guard let (_, probe) = source.fanouts.withLock({ $0[ObjectIdentifier(fanout)] }) else { return }
        try check(depz_source_remove_fanout(source.raw, fanoutCall, Unmanaged.passUnretained(probe).toOpaque()))
        _ = source.fanouts.withLock { $0.removeValue(forKey: ObjectIdentifier(fanout)) }
    }

    /// A frame's bytes as this source gave them (``RawFrame/payload()``) decoded with its own
    /// geometry, BGR8, the whole frame (a stereo one both eyes side by side, each turned for a
    /// Varius V) (Python: decode_to_bgr). nil: the bytes do not decode (a dropped frame), or the
    /// source has no bytes (a program's own).
    public func decodeToBgr(_ payload: [UInt8]) throws(DepzError) -> ImageView? {
        var out: OpaquePointer?
        let st = payload.withUnsafeBytes { depz_source_decode_bgr(source.raw, $0.baseAddress, payload.count, &out) }
        if st == ErrorCode.unavailable.rawValue { return nil }
        try check(st)
        return try image(of: FrameRef(owning: out), .raw)
    }

    /// A frame's bytes as grayscale at the capture size divided by reduce (1, 2, 4 or 8), turned
    /// as ``decodeToBgr(_:)`` (Python: decode_to_gray). nil: the bytes do not decode.
    public func decodeToGray(_ payload: [UInt8], reduce: Int32 = 1) throws(DepzError) -> GrayImage? {
        var w: Int32 = 0
        var h: Int32 = 0
        let first = payload.withUnsafeBytes {
            depz_source_decode_gray(source.raw, $0.baseAddress, payload.count, reduce, nil, 0, &w, &h)
        }
        if first == ErrorCode.unavailable.rawValue { return nil }
        if first != depzOK && (first != ErrorCode.invalidArgument.rawValue || w <= 0 || h <= 0) { try check(first) }
        var pixels = [UInt8](repeating: 0, count: Int(w) * Int(h))
        let cap = pixels.count
        let st = payload.withUnsafeBytes { p in
            pixels.withUnsafeMutableBufferPointer {
                depz_source_decode_gray(source.raw, p.baseAddress, payload.count, reduce, $0.baseAddress, cap, &w, &h)
            }
        }
        if st == ErrorCode.unavailable.rawValue { return nil }
        try check(st)
        return GrayImage(width: w, height: h, pixels: pixels)
    }

    /// The calibration in force on the source (Python: active_calibration): a camera's or a
    /// recording's after open, a program's source's latest; nil before the first.
    public func activeCalibration() throws(DepzError) -> Calibration? {
        var out: OpaquePointer?
        let st = depz_source_active_calibration(source.raw, &out)
        if st == ErrorCode.unavailable.rawValue { return nil }
        try check(st)
        return try Calibration(owning: out)
    }

    /// One eye (Python: is_mono): an opened source's delivery.
    public func isMono() throws(DepzError) -> Bool { !(try info().isStereo) }

    /// The source's camera controls, read and written without a pipeline (Python: a
    /// CameraSource's camera_controls; a recording's are read-only).
    public var cameraControls: SourceControls { SourceControls(source: self) }
}

/// A source's camera controls (Python: the source's camera_controls handle).
public struct SourceControls {
    let source: FrameSource

    /// Every control with its value now (``FrameSource/listCameraControls()``).
    public func all() throws(DepzError) -> [Control] { try source.listCameraControls() }

    /// One control with its value now; an unknown one: `not_found`.
    public func get(_ name: String) throws(DepzError) -> Control {
        var c = newControl()
        try withCString(name, "name") { (n) throws(DepzError) in
            try check(depz_source_control_get(source.source.raw, n, &c))
        }
        return Control(c, members: try source.controlMembers(c))
    }

    /// Writes the device at once, the value as a whole number (the SDK's exposures in ms,
    /// exposure_ms, exposure_min_ms and exposure_max_ms: as given). No control handle, or the camera refused it: `unavailable`; a storage control (pan_absolute, ...): `invalid_argument`.
    public func set(_ name: String, _ value: Double) throws(DepzError) {
        try withCString(name, "name") { (n) throws(DepzError) in
            try check(depz_source_control_set_number(source.source.raw, n, value))
        }
    }
}
