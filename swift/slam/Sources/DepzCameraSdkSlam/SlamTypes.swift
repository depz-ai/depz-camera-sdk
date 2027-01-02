// SPDX-License-Identifier: Apache-2.0
// What a session tells (Python: depz_camera_sdk_slam).

import DepzCameraSdk

/// What a session is doing (Python: SlamState).
public enum SlamState: Int32, Sendable, CaseIterable {
    /// No frame yet.
    case waiting = 0
    /// A map is loaded and its place not recognised yet: the poses are in the first frame's axes, the map's
    /// points in the map's.
    case looking = 1
    /// The pose is known.
    case tracking = 2
    /// Too few points agree (dark, a plain wall, a jolt): the pose is a guess.
    case lost = 3
    /// For some seconds the two eyes have found no common points: a lens is covered, it is too dark, the wall is
    /// bare, or things are nearer than ``SlamStatus/nearestM``. The pose stands still and nothing goes into the map. It
    /// ends by itself; the walk goes on from the same pose, and recognising a place puts it right.
    case noDepth = 4
    /// After ``SlamSession/stop()``.
    case stopped = 5
    /// The session ended by itself; ``SlamSession/error`` says why.
    case failed = 6
}

/// The last frame a session worked through, all of one moment (Python: SlamStatus).
public struct SlamStatus: Sendable, Equatable {
    /// What the session is doing.
    public let state: SlamState
    /// The frame's `RawFrame.ptsUs`: a pipeline's packet of the same frame has the same. -1: no frame yet.
    public let ptsUs: Int64
    /// The middle of its exposure on the host clock; ptsUs * 1000 for a frame without timing.
    public let timeNs: Int64
    /// The pose, 4 x 4, 16 numbers row by row: it takes a point of the world into the camera's axes (x right, y
    /// down, z forward; metres). The identity before the first frame.
    public let cameraFromWorld: [Double]
    /// How many points agree with the pose.
    public let agreedPoints: Int
    /// Poses in the path.
    public let pathCount: Int
    /// Grows when earlier poses moved (a place was recognised): read the whole path again. While it stays the
    /// same, `path(from: the last pathCount)` has all that is new.
    public let pathVersion: Int64
    /// Points in the map.
    public let mapPointsCount: Int
    /// Grows when the map's points changed: read them again.
    public let mapVersion: Int64
    /// Frames worked through.
    public let framesTaken: Int64
    /// Frames left out since the first answer because this computer is not fast enough for all of them.
    public let framesSkipped: Int64
    /// The time one frame takes, smoothed.
    public let frameMs: Double
    /// Nearer than this the two eyes of this camera find no distance, metres. 0: no frame yet.
    public let nearestM: Double
    /// Frames that passed while SLAM was starting, before its first answer: no sign of a slow computer.
    public let framesAtStart: Int64
}

/// The rectified pair a session works on: draws a point of the world into the picture of
/// ``SlamSession/view()`` (Python: SlamLens).
public struct SlamLens: Sendable, Equatable {
    /// One eye, px.
    public let width: Int32, height: Int32
    /// Focal lengths, px.
    public let fx: Double, fy: Double
    /// The centre, px.
    public let cx: Double, cy: Double
    /// Between the eyes, metres.
    public let baselineM: Double
    /// From the first row's exposure to the last row's, seconds.
    public let readoutS: Double
    /// The exposure the algorithm reckons with, seconds.
    public let exposureS: Double
    /// The camera's serial; empty when the source does not know it.
    public let serial: String
}

/// Poses of a path and the times of their frames (Python: SlamPath).
public struct SlamPath: Sendable, Equatable {
    /// The poses one after another, 16 numbers each (``SlamStatus/cameraFromWorld``).
    public let cameraFromWorld: [Double]
    /// Their times, as ``SlamStatus/timeNs``.
    public let timesNs: [Int64]

    /// How many poses.
    public var count: Int { timesNs.count }

    /// Pose number i: its 16 numbers.
    public func pose(_ i: Int) -> [Double] { Array(cameraFromWorld[(16 * i)..<(16 * i + 16)]) }
}

/// A point followed in the last picture.
public struct SlamPoint: Sendable, Equatable {
    /// Column and row, px.
    public let x: Float, y: Float
    /// Its depth, metres; 0: rejected.
    public let depthM: Float
    /// How many eyes see it: 1 or 2; 0: rejected.
    public let eyes: Int
}

/// The last frame as a session saw it (Python: SlamView).
public struct SlamView: Sendable, Equatable {
    /// The left eye, rectified.
    public let picture: GrayImage
    /// The points followed in it.
    public let points: [SlamPoint]
    /// The frame's time, as ``SlamStatus/ptsUs``.
    public let ptsUs: Int64
}
