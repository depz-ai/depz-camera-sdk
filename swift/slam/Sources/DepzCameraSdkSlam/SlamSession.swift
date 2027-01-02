// SPDX-License-Identifier: Apache-2.0
// The session (depz_slam_session_* of slam.h; Python: SlamSession).

import CDepzSlam
@_spi(DepzModule) import DepzCameraSdk

#if canImport(Darwin)
import Darwin
#else
import Glibc
#endif

/// One walk with one camera or recording: the pose, the path and the map (Python: SlamSession).
///
/// It takes every frame the source reads, on threads of its own, beside a `Pipeline` or without one, and changes
/// nothing there. A new walk is a new session; with a map path it goes on in a saved map. Every method may be called
/// from any thread. ``stop()`` ends the walk and leaves the path and the map readable; when the session goes away it
/// is stopped, and its path and map are freed.
public final class SlamSession: @unchecked Sendable {
    private let library: UnsafePointer<depz_slam_library>
    private let raw: OpaquePointer
    /// The source's handle, to compare: the native session keeps the source.
    private let source: OpaquePointer

    /// Starts a session on a source, which may be opened before or after. Errors: `unavailable` (details "reason":
    /// "slam_not_installed", there is no native library), `unsupportedPlatform` (the
    /// processor lacks AVX2, FMA or BMI2; x86 only), `ioError` (the map cannot be read), `invalidData`
    /// ("not_a_map", "damaged"), `unsupportedVersion` ("newer_version"), `invalidArgument` ("other_camera",
    /// "other_lens": the map belongs to another camera), `modelNeedsStereo`, `noCalibration`. What is only known once the source is open is checked at the first frame: the session then
    /// ends by itself (``error``).
    ///
    /// - Parameters:
    ///   - source: a `CameraSource` or a `MkvSource`.
    ///   - mapPath: a saved map to go on in; nil: a new one.
    ///   - calibration: what to rectify with, for the whole session. nil: a live camera's with the correction stored
    ///     in the camera, a recording's own. `Pipeline.activeCalibration()` has what a running pipeline's
    ///     recalibration has found since.
    public init(_ source: FrameSource, mapPath: String? = nil, calibration: Calibration? = nil) throws(DepzError) {
        guard source is CameraSource || source is MkvSource else {
            throw invalid("source", "source must be a CameraSource or a MkvSource")
        }
        library = try loadedLibrary()
        let handle = ModuleSupport.handle(source)
        self.source = handle
        var options = depz_slam_session_options_t()
        depz_slam_session_options_init(&options)
        if let calibration { options.calibration = ModuleSupport.handle(calibration) }
        let map = try mapPath.map { (p) throws(DepzError) in try cString(p, "mapPath") }
        let create = library.pointee.depz_slam_session_create!
        var out: OpaquePointer?
        let status: Int32
        if let map {
            status = map.withUnsafeBufferPointer { p in
                options.map_path = p.baseAddress
                return create(handle, &options, &out)
            }
        } else {
            status = create(handle, &options, &out)
        }
        withExtendedLifetime((source, calibration)) {}
        try ModuleSupport.check(status)
        guard let out else { throw DepzError(.internal, "depz_slam_session_create: a NULL handle with DEPZ_OK") }
        raw = out
        stopTheRunningAtExit(library, out)
    }

    deinit {
        _ = running.withLock { $0.remove(UInt(bitPattern: raw)) }
        library.pointee.depz_slam_session_release(raw)
    }

    /// Takes no more frames and waits until those taken are worked through. The path and the map can still be read
    /// and saved. A second stop does nothing.
    public func stop() throws(DepzError) {
        try ModuleSupport.check(library.pointee.depz_slam_session_stop(raw))
    }

    /// What ended the session by itself (``SlamState/failed``), or nil.
    public var error: DepzError? {
        do throws(DepzError) {
            try ModuleSupport.check(library.pointee.depz_slam_session_check(raw))
            return nil
        } catch {
            return error
        }
    }

    /// The last frame worked through: the pose, the state, the counts.
    public func status() throws(DepzError) -> SlamStatus {
        var s = depz_slam_session_status_t()
        s.struct_size = UInt32(MemoryLayout<depz_slam_session_status_t>.size)
        try ModuleSupport.check(library.pointee.depz_slam_session_status(raw, &s))
        guard let state = SlamState(rawValue: s.state) else { throw DepzError(.internal, "unknown SLAM state \(s.state)") }
        let pose = withUnsafeBytes(of: s.camera_from_world) { Array($0.bindMemory(to: Double.self)) }
        return SlamStatus(state: state, ptsUs: s.pts_us, timeNs: s.time_ns, cameraFromWorld: pose,
                          agreedPoints: Int(s.agreed_points), pathCount: Int(s.path_count), pathVersion: s.path_version,
                          mapPointsCount: Int(s.map_points_count), mapVersion: s.map_version,
                          framesTaken: s.frames_taken, framesSkipped: s.frames_skipped, frameMs: s.frame_ms,
                          nearestM: s.nearest_m, framesAtStart: s.frames_at_start)
    }

    /// The rectified pair the session works on. Before the first frame: `invalidState`.
    public func lens() throws(DepzError) -> SlamLens {
        var l = depz_slam_lens_t()
        l.struct_size = UInt32(MemoryLayout<depz_slam_lens_t>.size)
        try ModuleSupport.check(library.pointee.depz_slam_session_lens(raw, &l))
        return SlamLens(width: l.width, height: l.height, fx: l.fx, fy: l.fy, cx: l.cx, cy: l.cy,
                        baselineM: l.baseline_m, readoutS: l.readout_s, exposureS: l.exposure_s,
                        serial: ModuleSupport.fixedString(l.serial))
    }

    /// The path from pose number `first` on, with the map's corrections; beyond the end: no poses.
    ///
    /// - Parameter tracked: as the tracking alone went, without the corrections.
    public func path(from first: Int = 0, tracked: Bool = false) throws(DepzError) -> SlamPath {
        guard first >= 0 else { throw invalid("first", "first must be 0 or more") }
        let kind = Int32(tracked ? DEPZ_SLAM_PATH_TRACKED : DEPZ_SLAM_PATH_CORRECTED)
        var cap = max(try status().pathCount - first, 0) + 16
        while true {    // a few poses may have come since the count was read
            var poses = [Double](repeating: 0, count: cap * 16)
            var times = [Int64](repeating: 0, count: cap)
            var n = 0
            try ModuleSupport.check(library.pointee.depz_slam_session_path(raw, kind, first, &poses, &times, cap, &n))
            if n < cap {
                return SlamPath(cameraFromWorld: Array(poses.prefix(n * 16)), timesNs: Array(times.prefix(n)))
            }
            cap *= 2
        }
    }

    /// The map's points, metres, a loaded map's too. Their world is the map's: the first frame's axes, or the loaded
    /// map's.
    public func mapPoints() throws(DepzError) -> [SIMD3<Float>] {
        var cap = try status().mapPointsCount + 1024
        while true {
            var xyz = [Float](repeating: 0, count: cap * 3)
            var n = 0
            try ModuleSupport.check(library.pointee.depz_slam_session_map_points(raw, &xyz, cap, &n))
            if n < cap { return (0..<n).map { SIMD3(xyz[3 * $0], xyz[3 * $0 + 1], xyz[3 * $0 + 2]) } }
            cap *= 2
        }
    }

    /// The last frame's left picture and the points followed in it. Before the first frame: `invalidState`.
    public func view() throws(DepzError) -> SlamView {
        let lens = try lens()
        var grey = [UInt8](repeating: 0, count: Int(lens.width) * Int(lens.height))
        var cap = 4096
        while true {
            var rows = [Float](repeating: 0, count: cap * 4)
            var n = 0
            var pts: Int64 = 0
            let size = grey.count
            try ModuleSupport.check(library.pointee.depz_slam_session_view(raw, &grey, size, &rows, cap, &n, &pts))
            if n < cap {
                let points = (0..<n).map {
                    SlamPoint(x: rows[4 * $0], y: rows[4 * $0 + 1], depthM: rows[4 * $0 + 2], eyes: Int(rows[4 * $0 + 3]))
                }
                return SlamView(picture: ModuleSupport.grayImage(width: lens.width, height: lens.height, pixels: grey),
                                points: points, ptsUs: pts)
            }
            cap *= 2
        }
    }

    /// Saves the map, during the walk or after ``stop()``. While a loaded map is not recognised only the new walk
    /// is saved, and not over the file the map came from: `invalidState`, reason "not_recognised". No map yet: reason
    /// "empty", or "no_depth" when the two eyes found no common points.
    public func saveMap(_ path: String) throws(DepzError) {
        let p = try cString(path, "path")
        try ModuleSupport.check(library.pointee.depz_slam_session_save_map(raw, p))
    }

    /// Works through one frame of a recording opened with `ReplayMode.everyFrame` and waits for the map, so that the
    /// answer does not depend on the computer's speed. The frames in the order grab gave them. A camera and a
    /// realtime recording hand their frames over by themselves: `invalidState`.
    public func feed(_ frame: RawFrame) throws(DepzError) {
        guard ModuleSupport.grabbedFrom(frame) == source else {
            throw invalid("frame", "not a frame the session's source gave")
        }
        let status = library.pointee.depz_slam_session_feed(raw, ModuleSupport.handle(frame))
        withExtendedLifetime(frame) {}
        try ModuleSupport.check(status)
    }
}

private func invalid(_ argument: String, _ message: String) -> DepzError {
    DepzError(.invalidArgument, message, details: ["argument": .string(argument)])
}

private func cString(_ s: String, _ argument: String) throws(DepzError) -> [CChar] {
    guard !s.utf8.contains(0) else { throw invalid(argument, "the path holds a NUL character") }
    return Array(s.utf8CString)
}

private func loadedLibrary() throws(DepzError) -> UnsafePointer<depz_slam_library> {
    var cause: UnsafePointer<CChar>?
    if let l = depz_slam_library_load(&cause) { return l }
    let file = String(cString: depz_slam_library_file())
    throw DepzError(.unavailable,
                    "SLAM is not installed: its native library (\(file)) was not found beside the SDK's libraries or does not "
                        + "load; put it there or set DEPZ_LIB_DIR to their folder",
                    details: ["reason": .string("slam_not_installed"), "library": .string("depz_slam"),
                              "cause": .string(cause.map { String(cString: $0) } ?? "")])
}

/// The sessions of this process that are not released (their addresses), and how one is stopped.
private let running = Locked<Set<UInt>>([])
private let stopFunction = Locked<(@Sendable (UInt) -> Void)?>(nil)

/// The library's threads must not run on while the process takes it down. Registered after the library is
/// loaded, so it runs before the library's own end.
private func stopTheRunningAtExit(_ library: UnsafePointer<depz_slam_library>, _ session: OpaquePointer) {
    let stop = library.pointee.depz_slam_session_stop!
    let isFirst = stopFunction.withLock { f in
        defer { f = { _ = stop(OpaquePointer(bitPattern: $0)) } }
        return f == nil
    }
    _ = running.withLock { $0.insert(UInt(bitPattern: session)) }
    guard isFirst else { return }
    atexit {
        guard let stop = stopFunction.withLock({ $0 }) else { return }
        running.withLock { all in all.forEach(stop) }    // a session leaves the set before it is released
    }
}
