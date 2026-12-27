// SPDX-License-Identifier: Apache-2.0
// The time of a point of a picture (Python: FramePacket.point_time_ns, point_time_offsets_ns; the rule:
// contracts/point-time/README.md).

import CDepz

/// A picture of a frame, for the time of its points. The caller always says which: the same pixel has
/// another time in each (Python: picture="raw" / "rectified" / "depth").
public enum Picture: Sendable, Equatable, Hashable, CaseIterable {
    /// An eye as delivered (``FramePacket/left()``, ``FramePacket/right()``).
    case raw
    /// ``FramePacket/rectifiedLeft()``, ``FramePacket/rectifiedRight()``.
    case rectified
    /// The grid of disparity, depth and the point cloud.
    case depth

    var native: depz_picture {
        switch self {
        case .raw: return depz_picture(DEPZ_PICTURE_RAW)
        case .rectified: return depz_picture(DEPZ_PICTURE_RECTIFIED)
        case .depth: return depz_picture(DEPZ_PICTURE_DEPTH)
        }
    }
}

/// When a point of a picture was exposed, on the host clock of the frame's ``FrameTiming``, ns
/// (Python: PointTime).
public struct PointTime: Sendable, Equatable, Hashable {
    /// What the times of a point without one hold.
    public static let noTimeNs = Int64.min

    /// Start of the point's exposure; ``noTimeNs`` without a time.
    public let startNs: Int64
    /// Its middle: the one to use for a moving camera.
    public let middleNs: Int64
    /// Its end, the readout of its row.
    public let endNs: Int64
    /// How far middleNs may be off: mostly common to all points of a frame.
    public let uncertaintyNs: Int64

    /// The point has a time.
    public var valid: Bool { startNs != PointTime.noTimeNs }
}

/// The same for many points, one entry each: a point without a time holds ``PointTime/noTimeNs`` in
/// all three.
public struct PointTimes: Sendable, Equatable {
    /// The starts of the points' exposures.
    public let startNs: [Int64]
    /// Their middles.
    public let middleNs: [Int64]
    /// Their ends.
    public let endNs: [Int64]
    /// How far a middle may be off: mostly common to all points of a frame.
    public let uncertaintyNs: Int64

    /// How many points.
    public var count: Int { startNs.count }

    /// Point i has a time.
    public func valid(_ i: Int) -> Bool { startNs[i] != PointTime.noTimeNs }
}

extension FramePacket {
    /// When the point (x, y) of a picture of this frame was exposed: a rolling shutter gives every row of
    /// the sensor its own time, and after the turn of the eyes and the rectification a pixel's row in the
    /// picture is not its row in the sensor. Pixel centres are at whole numbers, fractions are allowed.
    /// Not valid: outside the picture, a rectified pixel that shows nothing of the eye, no disparity
    /// there. `.depth` in the other eye than ``eye``: when that eye saw the same point (needs the frame's
    /// disparity). A frame without timing: `unavailable`.
    public func pointTimeNs(x: Double, y: Double, picture: Picture, eye: Eye = .left) throws(DepzError) -> PointTime {
        let t = try pointTimeNs(x: [x], y: [y], picture: picture, eye: eye)
        return PointTime(startNs: t.startNs[0], middleNs: t.middleNs[0], endNs: t.endNs[0], uncertaintyNs: t.uncertaintyNs)
    }

    /// The same for many points at once: x and y of one length.
    public func pointTimeNs(x: [Double], y: [Double], picture: Picture, eye: Eye = .left) throws(DepzError) -> PointTimes {
        guard x.count == y.count else { throw DepzError(.invalidArgument, "x and y must be of one length") }
        var start = [Int64](repeating: 0, count: x.count), middle = start, end = start
        try check(depz_frame_point_time(frame.raw, picture.native, eye.rawValue, x, y, x.count, &start, &middle, &end))
        let t = try timing()
        return PointTimes(startNs: start, middleNs: middle, endNs: end,
                          uncertaintyNs: t.map { $0.timestampUncertaintyNs + $0.exposureUncertaintyNs / 2 } ?? 0)
    }

    /// The start of every pixel's exposure as Float ns after ``FrameTiming/exposureStartNs``, NaN: no
    /// time. Offsets, not times: add them to the start as Double or Int64. They stay the same while the
    /// rectification and the camera mode do.
    public func pointTimeOffsetsNs(picture: Picture, eye: Eye = .left) throws(DepzError) -> ImageView {
        var img = depz_image_t()
        img.struct_size = UInt32(MemoryLayout<depz_image_t>.size)
        try check(depz_frame_point_time_offsets(frame.raw, picture.native, eye.rawValue, &img))
        guard let v = DepzCameraSdk.view(of: frame, img) else { throw DepzError(.internal, "the offsets are no image") }
        return v
    }
}
