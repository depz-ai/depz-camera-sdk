// SPDX-License-Identifier: Apache-2.0
using System;
using System.Collections.Generic;
using Depz.Camera.Sdk.Slam.Native;

namespace Depz.Camera.Sdk.Slam
{
    /// <summary>What a session is doing (Python: SlamState).</summary>
    public enum SlamState
    {
        /// <summary>No frame yet.</summary>
        Waiting = SlamNativeMethods.DEPZ_SLAM_WAITING,
        /// <summary>A map is loaded and its place not recognised yet: the poses are in the first frame's axes,
        /// the map's points in the map's.</summary>
        Looking = SlamNativeMethods.DEPZ_SLAM_LOOKING,
        /// <summary>The pose is known.</summary>
        Tracking = SlamNativeMethods.DEPZ_SLAM_TRACKING,
        /// <summary>Too few points agree (dark, a plain wall, a jolt): the pose is a guess.</summary>
        Lost = SlamNativeMethods.DEPZ_SLAM_LOST,
        /// <summary>For some seconds the two eyes have found no common points: a lens is covered, it is too dark, the wall is
        /// bare, or things are nearer than <see cref="SlamStatus.NearestM"/>. The pose stands still and nothing goes into the map. It
        /// ends by itself; the walk goes on from the same pose, and recognising a place puts it right.</summary>
        NoDepth = SlamNativeMethods.DEPZ_SLAM_NO_DEPTH,
        /// <summary>After <see cref="SlamSession.Stop"/>.</summary>
        Stopped = SlamNativeMethods.DEPZ_SLAM_STOPPED,
        /// <summary>The session ended by itself; <see cref="SlamSession.Error"/> says why.</summary>
        Failed = SlamNativeMethods.DEPZ_SLAM_FAILED,
    }

    /// <summary>The last frame a session worked through, all of one moment (Python: SlamStatus).</summary>
    /// <param name="State">What the session is doing.</param>
    /// <param name="PtsUs">The frame's <see cref="RawFrame.PtsUs"/>: a pipeline's packet of the same frame has the
    /// same. -1: no frame yet.</param>
    /// <param name="TimeNs">The middle of its exposure on the host clock; PtsUs * 1000 for a frame without timing.</param>
    /// <param name="CameraFromWorld">The pose, 4 x 4, 16 numbers row by row: it takes a point of the world into the camera's
    /// axes (x right, y down, z forward; metres). The identity before the first frame.</param>
    /// <param name="AgreedPoints">How many points agree with the pose.</param>
    /// <param name="PathCount">Poses in the path.</param>
    /// <param name="PathVersion">Grows when earlier poses moved (a place was recognised): read the whole path again.
    /// While it stays the same, Path(first: the last PathCount) has all that is new.</param>
    /// <param name="MapPointsCount">Points in the map.</param>
    /// <param name="MapVersion">Grows when the map's points changed: read them again.</param>
    /// <param name="FramesTaken">Frames worked through.</param>
    /// <param name="FramesSkipped">Frames left out since the first answer because this computer is not fast enough for all of them.</param>
    /// <param name="FrameMs">The time one frame takes, smoothed.</param>
    /// <param name="NearestM">Nearer than this the two eyes of this camera find no distance, metres. 0: no frame yet.</param>
    /// <param name="FramesAtStart">Frames that passed while SLAM was starting, before its first answer: no sign of a slow computer.</param>
    public sealed record SlamStatus(SlamState State, long PtsUs, long TimeNs, double[] CameraFromWorld, int AgreedPoints,
        long PathCount, long PathVersion, long MapPointsCount, long MapVersion, long FramesTaken, long FramesSkipped,
        double FrameMs, double NearestM, long FramesAtStart);

    /// <summary>The rectified pair a session works on: draws a point of the world into the picture of
    /// <see cref="SlamSession.View"/> (Python: SlamLens).</summary>
    /// <param name="Width">One eye's width, px.</param>
    /// <param name="Height">One eye's height, px.</param>
    /// <param name="Fx">Focal length, px.</param>
    /// <param name="Fy">Focal length, px.</param>
    /// <param name="Cx">Centre, px.</param>
    /// <param name="Cy">Centre, px.</param>
    /// <param name="BaselineM">Between the eyes, metres.</param>
    /// <param name="ReadoutS">From the first row's exposure to the last row's, seconds.</param>
    /// <param name="ExposureS">The exposure the algorithm reckons with, seconds.</param>
    /// <param name="Serial">The camera's serial; empty when the source does not know it.</param>
    public sealed record SlamLens(int Width, int Height, double Fx, double Fy, double Cx, double Cy, double BaselineM,
        double ReadoutS, double ExposureS, string Serial);

    /// <summary>Poses of a path and the times of their frames (Python: SlamPath).</summary>
    /// <param name="CameraFromWorld">The poses one after another, 16 numbers each (<see cref="SlamStatus.CameraFromWorld"/>).</param>
    /// <param name="TimesNs">N times, as <see cref="SlamStatus.TimeNs"/>.</param>
    public sealed record SlamPath(double[] CameraFromWorld, long[] TimesNs)
    {
        /// <summary>How many poses.</summary>
        public int Count => TimesNs.Length;

        /// <summary>Pose number <paramref name="i"/>, a view of its 16 numbers.</summary>
        public ReadOnlySpan<double> Pose(int i) => new ReadOnlySpan<double>(CameraFromWorld, 16 * i, 16);
    }

    /// <summary>A point followed in the last picture.</summary>
    /// <param name="X">Column, px.</param>
    /// <param name="Y">Row, px.</param>
    /// <param name="DepthM">Its depth, metres; 0: rejected.</param>
    /// <param name="Eyes">How many eyes see it: 1 or 2; 0: rejected.</param>
    public readonly record struct SlamPoint(float X, float Y, float DepthM, int Eyes);

    /// <summary>The last frame as a session saw it (Python: SlamView).</summary>
    /// <param name="Picture">The left eye, rectified.</param>
    /// <param name="Points">The points followed in it.</param>
    /// <param name="PtsUs">The frame's time, as <see cref="SlamStatus.PtsUs"/>.</param>
    public sealed record SlamView(GrayImage Picture, IReadOnlyList<SlamPoint> Points, long PtsUs);
}
