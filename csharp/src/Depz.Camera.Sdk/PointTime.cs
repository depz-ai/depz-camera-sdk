// SPDX-License-Identifier: Apache-2.0
using System;
using Depz.Camera.Sdk.Interop;
using Depz.Camera.Sdk.Native;

namespace Depz.Camera.Sdk
{
    /// <summary>A picture of a frame, for the time of its points. The caller always says which: the same
    /// pixel has another time in each (Python: picture="raw" / "rectified" / "depth").</summary>
    public enum Picture
    {
        /// <summary>An eye as delivered: <see cref="FramePacket.Left"/>, <see cref="FramePacket.Right"/>.</summary>
        Raw = NativeMethods.DEPZ_PICTURE_RAW,
        /// <summary><see cref="FramePacket.RectifiedLeft"/>, <see cref="FramePacket.RectifiedRight"/>.</summary>
        Rectified = NativeMethods.DEPZ_PICTURE_RECTIFIED,
        /// <summary>The grid of disparity, depth and the point cloud.</summary>
        Depth = NativeMethods.DEPZ_PICTURE_DEPTH,
    }

    /// <summary>When a point of a picture was exposed, on the host clock of the frame's
    /// <see cref="FrameTiming"/>, ns (Python: PointTime).</summary>
    /// <param name="StartNs">Start of the point's exposure; <see cref="NoTimeNs"/> without a time.</param>
    /// <param name="MiddleNs">Its middle: the one to use for a moving camera.</param>
    /// <param name="EndNs">Its end, the readout of its row.</param>
    /// <param name="UncertaintyNs">How far MiddleNs may be off: mostly common to all points of a frame.</param>
    public readonly record struct PointTime(long StartNs, long MiddleNs, long EndNs, long UncertaintyNs)
    {
        /// <summary>What the times of a point without one hold.</summary>
        public const long NoTimeNs = long.MinValue;

        /// <summary>The point has a time.</summary>
        public bool Valid => StartNs != NoTimeNs;
    }

    /// <summary>The same for many points, one entry each: a point without a time holds
    /// <see cref="PointTime.NoTimeNs"/> in all three.</summary>
    public sealed record PointTimes(long[] StartNs, long[] MiddleNs, long[] EndNs, long UncertaintyNs)
    {
        /// <summary>How many points.</summary>
        public int Count => StartNs.Length;

        /// <summary>Point i has a time.</summary>
        public bool Valid(int i) => StartNs[i] != PointTime.NoTimeNs;
    }

    public sealed unsafe partial class FramePacket
    {
        /// <summary>When the point (x, y) of a picture of this frame was exposed: a rolling shutter gives
        /// every row of the sensor its own time, and after the turn of the eyes and the rectification a
        /// pixel's row in the picture is not its row in the sensor. Pixel centres are at whole numbers,
        /// fractions are allowed. Not valid: outside the picture, a rectified pixel that shows nothing of
        /// the eye, no disparity there. <see cref="Picture.Depth"/> in the other eye than <see cref="Eye"/>:
        /// when that eye saw the same point (needs the frame's disparity). ErrorCode.Unavailable: a frame
        /// without timing (Python: FramePacket.point_time_ns).</summary>
        public PointTime PointTimeNs(double x, double y, Picture picture, Eye eye = Eye.Left)
        {
            long start, middle, end;
            Status.Check(NativeMethods.depz_frame_point_time(_f.Handle, (int)picture, (int)eye, &x, &y, 1, &start, &middle, &end));
            return new PointTime(start, middle, end, PointUncertaintyNs());
        }

        /// <summary>The same for many points at once: x and y of one length.</summary>
        public PointTimes PointTimeNs(ReadOnlySpan<double> x, ReadOnlySpan<double> y, Picture picture, Eye eye = Eye.Left)
        {
            if (x.Length != y.Length) throw new DepzException(ErrorCode.InvalidArgument, "x and y must be of one length");
            var n = x.Length;
            var t = new PointTimes(new long[n], new long[n], new long[n], PointUncertaintyNs());
            fixed (double* px = x, py = y)
            fixed (long* start = t.StartNs, middle = t.MiddleNs, end = t.EndNs)
                Status.Check(NativeMethods.depz_frame_point_time(_f.Handle, (int)picture, (int)eye, px, py, (nuint)n, start, middle, end));
            return t;
        }

        /// <summary>The start of every pixel's exposure as float32 ns after
        /// <see cref="FrameTiming.ExposureStartNs"/>, NaN: no time. Offsets, not times: add them to the start
        /// as double or long. They stay the same while the rectification and the camera mode do. Valid until
        /// this packet is disposed (Python: FramePacket.point_time_offsets_ns).</summary>
        public ImageView PointTimeOffsetsNs(Picture picture, Eye eye = Eye.Left)
        {
            depz_image_t img;
            img.struct_size = (uint)sizeof(depz_image_t);
            Status.Check(NativeMethods.depz_frame_point_time_offsets(_f.Handle, (int)picture, (int)eye, &img));
            return new ImageView(_f, img);
        }

        private long PointUncertaintyNs() =>
            Timing == null ? 0 : Timing.TimestampUncertaintyNs + Timing.ExposureUncertaintyNs / 2;
    }
}
